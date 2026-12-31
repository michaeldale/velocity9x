/*
 * The Radeon X1200 IGP's (RS690) command processor for V9XHAL.DLL: started
 * for the first Direct3D draw of a mode and left running, so vertices are
 * written to write-combined memory instead of one register at a time.
 *
 * V9XRING.EXE measured it on an HP t5730 (docs\plans\ati-rs690-command-
 * ring.md): the CP fetches from a ring in video memory, 49 of 50 test
 * surfaces are the same as by registers (the other one is wrong by
 * registers too), and sending a triangle takes 224 CPU cycles instead of
 * 945. What is written here is what that program wrote: r100_cp_init's
 * sequence, the read of the last dword before the write pointer moves, a
 * scratch register as the fence, and nothing written to the engine's own
 * registers beside a running CP - eng_rs690.c's 2D work goes through the
 * ring too while it runs.
 *
 * The ring is the 256 KiB the 16-bit side takes off the top of the
 * DirectDraw heap (rs690_memory.h). Without it, on another chip, or when
 * the start or its test fails, the driver stays on register writes. The
 * chip is never reset: Linux's own comment (rs600_asic_reset) says that
 * can lock the computer.
 */
#include "ddhal_internal.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/rs690_2d.h"
#include "velocity9x/rs690_3d.h"
#include "velocity9x/rs690_cp_microcode.h"
#include "velocity9x/rs690_memory.h"
#include "velocity9x/rs690_ring.h"

#define V9X_RS690_CP_RING_DWORDS (V9X_RS690_RING_RESERVE_BYTES / 4ul)
#define V9X_RS690_CP_RING_MASK   (V9X_RS690_CP_RING_DWORDS - 1ul)

/* Bounded waits, eng_rs690.c's. */
#define V9X_RS690_CP_SPINS       0x00200000ul
#define V9X_RS690_CP_QUICK_READS 16ul

/* Kept free past what a caller asks for, for the fence and the padding. */
#define V9X_RS690_CP_SLACK       64ul

/* The longest register list as packets: a header for every write. */
#define V9X_RS690_CP_STREAM_DWORDS (V9X_RS690_3D_WRITES * 2ul + 16ul)

#define V9X_RS690_CP_SCRATCH_SEED 0xcafedeadul
#define V9X_RS690_CP_FENCE_FIRST  0x56390000ul

/* Fault-trace tags, "RSC" and where: S the start, R room, D draining. */
#define V9X_RS690_CP_FAULT_START 0x52534353ul
#define V9X_RS690_CP_FAULT_ROOM  0x52534352ul
#define V9X_RS690_CP_FAULT_DRAIN 0x52534344ul

/* One CP, so one set of statics: V9XHAL's are shared by every process,
 * which is what these need. The write position is in dwords; what is
 * before _kicked has been given to the CP. */
static int v9x_rs690_cp_on = 0;
static int v9x_rs690_cp_failed = 0;
static DWORD v9x_rs690_cp_wptr;
static DWORD v9x_rs690_cp_kicked;
static DWORD v9x_rs690_cp_free;
static DWORD v9x_rs690_cp_fence = V9X_RS690_CP_FENCE_FIRST;
/* Packets have been written since the last fence. */
static int v9x_rs690_cp_unfenced;
static DWORD v9x_rs690_cp_isync;
static v9x_u32 v9x_rs690_cp_words[V9X_RS690_CP_STREAM_DWORDS];

static DWORD v9x_rs690_cp_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_rs690_cp_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

static volatile DWORD *v9x_rs690_cp_ring(void)
{
    return (volatile DWORD *)v9x_hal->engine.ring_linear_base;
}

/* From the start of the mapped frame buffer, which the ring is part of. */
static DWORD v9x_rs690_cp_ring_offset(void)
{
    return v9x_hal->engine.ring_linear_base - v9x_hal->fb.linear_base;
}

/* CP registers are not behind the engine's FIFO, so no wait for room. */
static void v9x_rs690_cp_write_list(const struct v9x_rs690_3d_list *list)
{
    DWORD index;

    for (index = 0ul; index < list->count; ++index) {
        v9x_rs690_cp_write32(list->offsets[index], list->values[index]);
    }
}

static int v9x_rs690_cp_has_ring(void)
{
    return v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_RS690 &&
        v9x_hal->engine.ring_linear_base != 0ul &&
        v9x_hal->engine.ring_linear_base > v9x_hal->fb.linear_base &&
        v9x_hal->engine.ring_bytes == V9X_RS690_RING_RESERVE_BYTES;
}

/*
 * The registers and the dwords around the read pointer, at each failure:
 * a stalled ring is otherwise one pair of pointers with no history.
 */
#define V9X_RS690_CP_LOG_PATH    V9X_DIAG_PATH("V9XRSCP.TXT")
#define V9X_RS690_CP_LOG_DWORDS  512ul
#define V9X_RS690_CP_LOG_BEFORE  256ul

static void v9x_rs690_cp_log(HANDLE file, const char *key, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[48];
    DWORD length = 0ul;
    DWORD index;
    DWORD written;

    while (key[length] != '\0') {
        text[length] = key[length];
        ++length;
    }
    for (index = 0ul; index < 8ul; ++index) {
        text[length++] = digits[(value >> ((7ul - index) * 4ul)) & 0xful];
    }
    text[length++] = '\r';
    text[length++] = '\n';
    (void)WriteFile(file, text, length, &written, 0);
}

static void v9x_rs690_cp_write_record(DWORD tag)
{
    HANDLE file;
    DWORD rptr;
    DWORD index;

    file = v9x_debug_file(V9X_RS690_CP_LOG_PATH, FILE_SHARE_READ,
                          CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    rptr = v9x_rs690_cp_read32(V9X_RS690_CP_RB_RPTR);
    v9x_rs690_cp_log(file, "Tag=", tag);
    v9x_rs690_cp_log(file, "Written=", v9x_rs690_cp_wptr);
    v9x_rs690_cp_log(file, "Rptr=", rptr);
    v9x_rs690_cp_log(file, "Wptr=", v9x_rs690_cp_read32(V9X_RS690_CP_RB_WPTR));
    v9x_rs690_cp_log(file, "Base=", v9x_rs690_cp_read32(V9X_RS690_CP_RB_BASE));
    v9x_rs690_cp_log(file, "Cntl=", v9x_rs690_cp_read32(V9X_RS690_CP_RB_CNTL));
    v9x_rs690_cp_log(file, "CsqCntl=",
                     v9x_rs690_cp_read32(V9X_RS690_CP_CSQ_CNTL_REG));
    v9x_rs690_cp_log(file, "CsqStat=",
                     v9x_rs690_cp_read32(V9X_RS690_CP_CSQ_STAT));
    v9x_rs690_cp_log(file, "CpStat=", v9x_rs690_cp_read32(V9X_RS690_CP_STAT));
    v9x_rs690_cp_log(file, "RbbmStatus=",
                     v9x_rs690_cp_read32(V9X_RS690_RBBM_STATUS));
    v9x_rs690_cp_log(file, "BusCntl=",
                     v9x_rs690_cp_read32(V9X_RS690_BUS_CNTL));
    v9x_rs690_cp_log(file, "Scratch=",
                     v9x_rs690_cp_read32(V9X_RS690_SCRATCH_REG0));
    v9x_rs690_cp_log(file, "Fence=", v9x_rs690_cp_fence);
    for (index = 0ul; index < V9X_RS690_CP_LOG_DWORDS; ++index) {
        v9x_rs690_cp_log(file, "Ring=",
                         v9x_rs690_cp_ring()[(rptr + index -
                                              V9X_RS690_CP_LOG_BEFORE) &
                                             V9X_RS690_CP_RING_MASK]);
    }
    CloseHandle(file);
}

/* The CP off and the engine back to direct writes. */
static void v9x_rs690_cp_stop(void)
{
    struct v9x_rs690_3d_list list;

    (void)v9x_rs690_ring_build_stop(&list);
    v9x_rs690_cp_write_list(&list);
    v9x_rs690_cp_write32(V9X_RS690_ISYNC_CNTL, v9x_rs690_cp_isync);
    v9x_rs690_cp_on = 0;
}

/* A wait ran out: what is known written down, the CP stopped, and no ring
 * for the rest of the HAL's life. */
static void v9x_rs690_cp_give_up(DWORD tag)
{
    DWORD address = ((v9x_rs690_cp_read32(V9X_RS690_CP_RB_RPTR) &
                      0xfffful) << 16) | (v9x_rs690_cp_wptr & 0xfffful);

    v9x_rs690_cp_write_record(tag);
    v9x_rs690_cp_stop();
    v9x_rs690_cp_failed = 1;
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_trace_flush_fault(tag, address);
    }
}

/* As give_up, with work lost in the ring: the engine is given up too, for
 * the rest of the mode, as eng_rs690.c's own timeout does. */
static void v9x_rs690_cp_quarantine(DWORD tag)
{
    v9x_rs690_cp_give_up(tag);
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
}

int v9x_rs690_cp_running(void)
{
    return v9x_rs690_cp_on;
}

/* One dword at the write position, which stays inside the ring. */
static void v9x_rs690_cp_put(volatile DWORD *ring, DWORD value)
{
    ring[v9x_rs690_cp_wptr] = value;
    v9x_rs690_cp_wptr = (v9x_rs690_cp_wptr + 1ul) & V9X_RS690_CP_RING_MASK;
}

static void v9x_rs690_cp_put_stream(const struct v9x_rs690_ring_stream *stream)
{
    volatile DWORD *ring = v9x_rs690_cp_ring();
    DWORD index;

    for (index = 0ul; index < stream->count; ++index) {
        v9x_rs690_cp_put(ring, stream->dwords[index]);
    }
    v9x_rs690_cp_free -= stream->count;
}

/*
 * Everything written so far given to the CP, padded to the 16 dwords its
 * write pointer moves by. The read of the last dword puts the
 * write-combined writes in memory before the CP looks for them, and the
 * read of the pointer posts it, both as V9XRING did them.
 */
void v9x_rs690_cp_kick(void)
{
    volatile DWORD *ring = v9x_rs690_cp_ring();

    if (!v9x_rs690_cp_on || v9x_rs690_cp_wptr == v9x_rs690_cp_kicked) {
        return;
    }
    while (v9x_rs690_cp_wptr % V9X_RS690_RING_ALIGN_DWORDS != 0ul) {
        v9x_rs690_cp_put(ring, V9X_RS690_PACKET2);
        --v9x_rs690_cp_free;
    }
    v9x_wc_drain();
    (void)ring[(v9x_rs690_cp_wptr - 1ul) & V9X_RS690_CP_RING_MASK];
    v9x_rs690_cp_write32(V9X_RS690_CP_RB_WPTR, v9x_rs690_cp_wptr);
    (void)v9x_rs690_cp_read32(V9X_RS690_CP_RB_WPTR);
    v9x_rs690_cp_kicked = v9x_rs690_cp_wptr;
}

/* Room for dwords more, and for the fence and padding after them. What is
 * waiting goes to the CP first, or the room might never come. Called
 * between packets only. */
static int v9x_rs690_cp_room(DWORD dwords)
{
    DWORD wanted = dwords + V9X_RS690_CP_SLACK;
    DWORD spins;
    DWORD started;

    if (v9x_rs690_cp_free >= wanted) {
        return 1;
    }
    v9x_rs690_cp_kick();
    started = V9X_TIME_BEGIN();
    for (spins = 0ul; spins < V9X_RS690_CP_SPINS; ++spins) {
        v9x_rs690_cp_free = v9x_rs690_ring_free(
            v9x_rs690_cp_read32(V9X_RS690_CP_RB_RPTR), v9x_rs690_cp_wptr,
            V9X_RS690_CP_RING_DWORDS);
        if (v9x_rs690_cp_free >= wanted) {
            V9X_TIME_END(V9X_TIME_RING_SPACE_WAIT, started);
            return 1;
        }
    }
    v9x_rs690_cp_quarantine(V9X_RS690_CP_FAULT_ROOM);
    return 0;
}

int v9x_rs690_cp_put_writes(const v9x_u32 *offsets, const v9x_u32 *values,
                            DWORD count)
{
    struct v9x_rs690_ring_stream stream;

    if (!v9x_rs690_cp_on) {
        return 0;
    }
    v9x_rs690_ring_stream_begin(&stream, v9x_rs690_cp_words,
                                V9X_RS690_CP_STREAM_DWORDS);
    v9x_rs690_ring_put_writes(&stream, offsets, values, count);
    if (stream.failed != 0ul || !v9x_rs690_cp_room(stream.count)) {
        return 0;
    }
    v9x_rs690_cp_put_stream(&stream);
    v9x_rs690_cp_unfenced = 1;
    return 1;
}

/* A draw of vertex_count TL vertices of eight dwords, each followed by its
 * second texture pair when uv1 is not null. Straight to the ring: the
 * vertices are most of what is sent. */
int v9x_rs690_cp_put_draw(DWORD vf_cntl, const DWORD *vertices,
                          const DWORD *uv1, DWORD vertex_count)
{
    volatile DWORD *ring = v9x_rs690_cp_ring();
    DWORD stride = uv1 != 0 ? V9X_RS690_TL2_VERTEX_DWORDS :
                              V9X_RS690_TL_VERTEX_DWORDS;
    DWORD dwords = vertex_count * stride;
    DWORD header = v9x_rs690_ring_draw_header(dwords);
    DWORD vertex;
    DWORD word;

    if (!v9x_rs690_cp_on || header == 0ul ||
        !v9x_rs690_cp_room(dwords + 2ul)) {
        return 0;
    }
    /* One run of memory, unless it meets the ring's end. */
    if (uv1 == 0 && v9x_rs690_cp_wptr + dwords + 2ul <
                        V9X_RS690_CP_RING_DWORDS) {
        ring += v9x_rs690_cp_wptr;
        *ring++ = header;
        *ring++ = vf_cntl;
        for (word = 0ul; word < dwords; ++word) {
            ring[word] = vertices[word];
        }
        v9x_rs690_cp_wptr += dwords + 2ul;
        v9x_rs690_cp_free -= dwords + 2ul;
        v9x_rs690_cp_unfenced = 1;
        return 1;
    }
    v9x_rs690_cp_put(ring, header);
    v9x_rs690_cp_put(ring, vf_cntl);
    for (vertex = 0ul; vertex < vertex_count; ++vertex) {
        for (word = 0ul; word < V9X_RS690_TL_VERTEX_DWORDS; ++word) {
            v9x_rs690_cp_put(ring, *vertices++);
        }
        if (uv1 != 0) {
            v9x_rs690_cp_put(ring, *uv1++);
            v9x_rs690_cp_put(ring, *uv1++);
        }
    }
    v9x_rs690_cp_free -= dwords + 2ul;
    v9x_rs690_cp_unfenced = 1;
    return 1;
}

/* The fence behind everything written, and the CP told. */
static void v9x_rs690_cp_send_fence(void)
{
    struct v9x_rs690_ring_stream stream;

    v9x_rs690_ring_stream_begin(&stream, v9x_rs690_cp_words,
                                V9X_RS690_CP_STREAM_DWORDS);
    v9x_rs690_ring_put_fence(&stream, ++v9x_rs690_cp_fence);
    v9x_rs690_cp_put_stream(&stream);
    v9x_rs690_cp_unfenced = 0;
    v9x_rs690_cp_kick();
}

/* The fence reached and the engine idle, within the given reads of each. */
static int v9x_rs690_cp_poll(DWORD reads)
{
    DWORD read;

    for (read = 0ul; read < reads; ++read) {
        if (v9x_rs690_cp_read32(V9X_RS690_SCRATCH_REG0) ==
            v9x_rs690_cp_fence) {
            break;
        }
    }
    if (read == reads) {
        return 0;
    }
    for (read = 0ul; read < reads; ++read) {
        if (v9x_rs690_gui_idle(v9x_rs690_cp_read32(V9X_RS690_RBBM_STATUS)) !=
            0ul) {
            return 1;
        }
    }
    return 0;
}

/*
 * Everything sent finished, with the 2D and 3D caches written back: the
 * ring's part of eng_rs690.c's idle wait. The fence's room is the slack
 * every caller of room left. Zero while the engine is still busy; for a
 * waiting caller that is a timeout, and the engine is given up.
 */
int v9x_rs690_cp_drain(int wait)
{
    DWORD started;
    int drained;

    if (!v9x_rs690_cp_on) {
        return 1;
    }
    if (v9x_rs690_cp_unfenced) {
        v9x_rs690_cp_send_fence();
    }
    started = V9X_TIME_BEGIN();
    drained = v9x_rs690_cp_poll(wait ? V9X_RS690_CP_SPINS :
                                       V9X_RS690_CP_QUICK_READS);
    V9X_TIME_END(V9X_TIME_RENDER_DRAIN, started);
    if (!drained && wait) {
        v9x_rs690_cp_quarantine(V9X_RS690_CP_FAULT_DRAIN);
    }
    return drained;
}

/*
 * For the engine's validation, once per mode, before it writes a register
 * of the engine's own: the CP off. A ring of ours may still be running,
 * from the last mode or from a V9XHAL that has been unloaded since, and is
 * known by its address; it is let finish and stopped. A CP somebody else
 * started is left alone and refused, as before there was a ring.
 */
int v9x_rs690_cp_settle(DWORD desktop_gpu)
{
    DWORD spins;

    v9x_rs690_cp_on = 0;
    if (v9x_rs690_cp_off(v9x_rs690_cp_read32(V9X_RS690_CP_CSQ_CNTL)) !=
        0ul) {
        return 1;
    }
    if (!v9x_rs690_cp_has_ring() ||
        v9x_rs690_cp_read32(V9X_RS690_CP_RB_BASE) !=
            desktop_gpu + v9x_rs690_cp_ring_offset()) {
        return 0;
    }
    for (spins = 0ul; spins < V9X_RS690_CP_SPINS; ++spins) {
        if (v9x_rs690_cp_read32(V9X_RS690_CP_RB_RPTR) ==
                v9x_rs690_cp_read32(V9X_RS690_CP_RB_WPTR) &&
            v9x_rs690_gui_idle(v9x_rs690_cp_read32(V9X_RS690_RBBM_STATUS)) !=
                0ul) {
            break;
        }
    }
    v9x_rs690_cp_stop();
    return v9x_rs690_cp_off(v9x_rs690_cp_read32(V9X_RS690_CP_CSQ_CNTL)) !=
           0ul;
}

/*
 * The CP on the ring, for the first draw of a mode: V9XRING's order. The
 * caller has the engine idle and its 3D init written. A CP that does not
 * answer the ring test is stopped, and the draw goes by registers.
 */
void v9x_rs690_cp_start(DWORD desktop_gpu)
{
    struct v9x_rs690_ring_stream stream;
    struct v9x_rs690_3d_list list;
    volatile DWORD *ring;
    DWORD bus;
    DWORD index;

    if (v9x_rs690_cp_on || v9x_rs690_cp_failed || !v9x_rs690_cp_has_ring()) {
        return;
    }
    if (v9x_rs690_ring_build_start(
            desktop_gpu + v9x_rs690_cp_ring_offset(),
            V9X_RS690_CP_RING_DWORDS, &list) != V9X_STATUS_OK) {
        v9x_rs690_cp_failed = 1;
        return;
    }

    /* PCI bus mastering itself is the BIOS's (command 0007h on the t5730).
     * Where it is off the ring test fails and says so. */
    bus = v9x_rs690_cp_read32(V9X_RS690_BUS_CNTL);
    if ((bus & V9X_RS690_BUS_MASTER_DIS) != 0ul) {
        v9x_rs690_cp_write32(V9X_RS690_BUS_CNTL,
                             bus & ~V9X_RS690_BUS_MASTER_DIS);
    }
    v9x_rs690_cp_isync = v9x_rs690_cp_read32(V9X_RS690_ISYNC_CNTL);

    /* The ring holds packets that do nothing before the CP can see it. */
    ring = v9x_rs690_cp_ring();
    for (index = 0ul; index < V9X_RS690_CP_RING_DWORDS; ++index) {
        ring[index] = V9X_RS690_PACKET2;
    }
    v9x_wc_drain();
    (void)ring[V9X_RS690_CP_RING_MASK];

    v9x_rs690_cp_write32(V9X_RS690_CP_ME_RAM_ADDR, 0ul);
    for (index = 0ul; index < V9X_RS690_CP_MICROCODE_DWORDS; index += 2ul) {
        v9x_rs690_cp_write32(V9X_RS690_CP_ME_RAM_DATAH,
                             v9x_rs690_cp_microcode[index]);
        v9x_rs690_cp_write32(V9X_RS690_CP_ME_RAM_DATAL,
                             v9x_rs690_cp_microcode[index + 1ul]);
    }
    v9x_rs690_cp_write32(V9X_RS690_SCRATCH_REG0, V9X_RS690_CP_SCRATCH_SEED);
    v9x_rs690_cp_write_list(&list);

    v9x_rs690_cp_wptr = 0ul;
    v9x_rs690_cp_kicked = 0ul;
    v9x_rs690_cp_free = v9x_rs690_ring_free(0ul, 0ul,
                                            V9X_RS690_CP_RING_DWORDS);
    v9x_rs690_cp_on = 1;
    v9x_rs690_ring_stream_begin(&stream, v9x_rs690_cp_words,
                                V9X_RS690_CP_STREAM_DWORDS);
    v9x_rs690_ring_put_sync(&stream);
    v9x_rs690_cp_put_stream(&stream);
    v9x_rs690_cp_send_fence();
    if (!v9x_rs690_cp_poll(V9X_RS690_CP_SPINS)) {
        v9x_rs690_cp_give_up(V9X_RS690_CP_FAULT_START);
    }
}
