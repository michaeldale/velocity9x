/*
 * The AMD Evergreen (Cedar, Caicos, Juniper, Redwood, Turks) command
 * processor for V9XHAL.DLL: started for the first Direct3D batch, left
 * running, and drained by whatever needs what it drew.
 *
 * Caicos, Juniper and Redwood (the engines stamped
 * V9X_DD_ENGINE_CAP_EG_CAICOS, _EG_JUNIPER and _EG_REDWOOD) and Turks (PCI
 * 1002:675D, by pci_device) take their own microcode, evergreen_gpu_init
 * table and context count (eg_3d.c). Caicos's VRAM sits at GPU
 * F_00000000 on M-D7TFW4, so every address here carries bits 39:32
 * (docs\decisions\2026-10-31-caicos-cp-microcode.md).
 *
 * Trinity (V9X_DD_ENGINE_CAP_EG_TRINITY, the HD 7660D) runs Cayman's
 * bring-up from the Cayman module (cm_3d.c, cm_shader.c), as V9XCM3D drew
 * with it (docs\decisions\2026-11-03-trinity-first-3d-draw.md):
 * cayman_gpu_init's table with its CGTS_SM_CTRL_REG sequence, the Aruba
 * microcode at Cayman's length, all three rings with the two spare ones
 * idle, CP_DEBUG and CP_ME_CNTL as Cayman writes them, ME_INITIALIZE with
 * eight contexts, the Cayman preamble, and the slot shaders relocated
 * from Evergreen's (v9x_cm_shader_from_eg). CP_COHER_CNTL2 is set to 0
 * once here; Linux writes it before every ring SURFACE_SYNC because only
 * an IB's sync programs it, and this HAL submits no IBs, so it stays 0.
 *
 * Bring-up repeats V9XEG3D's sequence, which ran on M-BXMFA8's HD 5450
 * (docs\decisions\2026-10-26-cedar-cp-runs-amd-microcode.md and the 3D
 * records after it): evergreen_gpu_init's writes for Cedar (eg_3d.c's
 * table), the CP halted, AMD's PFP and ME microcode loaded
 * (eg_cp_microcode.c; the licence is in NOTICES.TXT), a GRBM reset of the
 * CP blocks, the ring registers as evergreen_cp_resume sets them,
 * ME_INITIALIZE, the clear-state preamble, and a scratch-register ring
 * test. A failed step leaves the CP halted and Direct3D refused for the
 * rest of the HAL's life; DirectDraw on the DMA engine does not depend on
 * it.
 *
 * The ring, its write-back slots and the shaders live in the VRAM window
 * the mini-VDD maps at BAR0 + 240 MiB (eg_3d.h, V9X_EG_WINDOW_*), beside
 * the DMA ring; the vertex arena is its top 2 MiB. The CPU writes all of
 * them through BAR0, so HDP is flushed before the write pointer moves, and
 * again once the CP is idle having drawn, before the CPU reads (the DMA
 * engine's rule, eng_eg.c).
 *
 * The two engines share VRAM and run independently, so each waits for the
 * other: a batch waits for DMA work still queued (v9x_eg_dma_settle), and
 * eng_eg.c drains the CP before its fills and copies and in its wait_idle,
 * which Flip and Lock reach.
 */
#include "ddhal_internal.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/ati_mach64.h"
#include "velocity9x/eg_dma.h"
#include "velocity9x/eg_3d.h"
#include "velocity9x/eg_cp_microcode.h"
#include "velocity9x/eg_shader.h"
#include "velocity9x/cm_3d.h"
#include "velocity9x/cm_shader.h"

/* Bounded waits, as eng_eg.c's: the probe's waits landed within a few
 * thousand reads. */
#define V9X_EG_CP_SPINS       0x00200000ul
#define V9X_EG_CP_QUICK_READS 16ul
/* Register reads standing in for udelay: about a microsecond each. The
 * probe's GRBM reset waited 20000 and its ring setup 2000. */
#define V9X_EG_CP_RESET_READS 20000ul
#define V9X_EG_CP_SHORT_READS 2000ul

/* The ring test's values, as V9XEG3D's. */
#define V9X_EG_CP_SCRATCH_SEED 0xcafedeadul
#define V9X_EG_CP_SCRATCH_TEST 0xdeadbeeful

/* BAR0 is 256 MiB aligned: a physical address's offset into it. */
#define V9X_EG_CP_BAR0_MASK 0x0ffffffful

/* Fault-trace tags, "EG3" and where the CP was given up: S at start-up,
 * P waiting for ring space, D draining, R the ring test. The address is
 * the CP's read pointer in the high half and ours in the low. */
#define V9X_EG_CP_FAULT_START 0x45473353ul
#define V9X_EG_CP_FAULT_PUT   0x45473350ul
#define V9X_EG_CP_FAULT_DRAIN 0x45473344ul
#define V9X_EG_CP_FAULT_TEST  0x45473352ul

#define V9X_EG_CP_NOT_TRIED 0
#define V9X_EG_CP_RUNNING   1
#define V9X_EG_CP_FAILED    2

/* One CP, so one set of statics: V9XHAL's statics are shared by every
 * process, which is what these need. The write pointer is in dwords. */
static int v9x_eg_cp_state = V9X_EG_CP_NOT_TRIED;
static DWORD v9x_eg_cp_wptr;
/* The CP's read pointer as last read. It only moves on towards ours, so the
 * room it leaves is there, if not all there is. A read of the card's memory
 * comes back only when the writes ahead of it have reached the card: two a
 * batch were most of 37% of Far Cry's time on an HD 5450 (docs\decisions\
 * 2026-12-30-hd5450-far-cry-frame-time.md). */
static DWORD v9x_eg_cp_rptr;
/* The last fence put for a drain, and whether nothing was put behind it. */
static DWORD v9x_eg_cp_sequence;
static int v9x_eg_cp_fenced;
static DWORD v9x_eg_cp_gpu_high;
static DWORD v9x_eg_cp_window_gpu;
static DWORD v9x_eg_cp_heap_gpu;
static DWORD v9x_eg_cp_vertex_at;
static int v9x_eg_cp_dirty;

/*
 * Batches flushed as a group. Every D3D batch used to end with a
 * SURFACE_SYNC flushing the colour and depth caches and invalidating the
 * texture cache over all of memory, which waits for the pipe to finish:
 * on Trinity's 3DMark 2000 run 3.64 M of them, one per 48 triangles
 * (M-D7TFW4 boot 76), GCN's per-batch fence pattern before 390f9dfa
 * (docs\decisions\2026-11-18-gcn-batch-cost.md). Batches in between need
 * none of it: the CP and the caches give them the same order and data.
 * What needs the flush is whatever reads the memory from outside the
 * pipe - the CPU, the DMA engine, scanout - and each of those drains the
 * CP first (v9x_eg_cp_drain closes the group), or a later batch's texture
 * unit, which closes it before sampling a surface drawn into since
 * (v9x_eg_cp_before_read). A group is also closed after
 * V9X_EG_CP_OPEN_MAX batches, as GCN's is.
 */
#define V9X_EG_CP_OPEN_MAX      16ul
#define V9X_EG_CP_OPEN_SURFACES 4ul
static DWORD v9x_eg_cp_open;
static DWORD v9x_eg_cp_open_surface[V9X_EG_CP_OPEN_SURFACES];
static DWORD v9x_eg_cp_open_surfaces;

/* What the card's state is after the streams put (eg_3d.h), and whether the
 * one being built counts on it. Unused since 1.15.0: see
 * v9x_eg_cp_shadow_attach. Forgotten at each drain, some 25 times a
 * frame of Far Cry's 1,300 draws: whatever else might touch the registers
 * comes after one. */
static struct v9x_eg_pm4_shadow v9x_eg_cp_shadow;
static int v9x_eg_cp_shadow_attached;

static DWORD v9x_eg_cp_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_eg_cp_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

static volatile DWORD *v9x_eg_cp_window(DWORD offset)
{
    return (volatile DWORD *)(v9x_hal->engine.ring_linear_base + offset);
}

static void v9x_eg_cp_delay(DWORD reads)
{
    while (reads-- != 0ul) {
        (void)v9x_eg_cp_read32(V9X_EG_GRBM_STATUS);
    }
}

/* Waits for a register to hold value under mask; non-zero when it did. */
static int v9x_eg_cp_wait(DWORD offset, DWORD mask, DWORD value)
{
    DWORD spins;

    for (spins = 0ul; spins < V9X_EG_CP_SPINS; ++spins) {
        if ((v9x_eg_cp_read32(offset) & mask) == value) {
            return 1;
        }
    }
    return 0;
}

/* The window mapped for the 3D layout, on this card's engine. */
static int v9x_eg_cp_mapped(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_EVERGREEN &&
        (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.mapped_aperture_bytes >= V9X_EG_MMIO_BYTES &&
        v9x_hal->engine.ring_linear_base != 0ul &&
        v9x_hal->engine.ring_bytes >= V9X_EG_WINDOW_BYTES;
}

/*
 * The last submissions, for the record written when the CP is given up:
 * where each went, how long it was, and the CP's read pointer as the put
 * found it. A ring that stalls is otherwise one pair of pointers with no
 * history.
 */
#define V9X_EG_CP_LOG_ENTRIES 16ul
#define V9X_EG_CP_LOG_PATH V9X_DIAG_PATH("V9XEGCP.TXT")
#define V9X_EG_CP_LOG_RING_DWORDS 4096ul
#define V9X_EG_CP_LOG_VERTEX_DWORDS 96ul

typedef struct v9x_eg_cp_log_entry {
    DWORD wptr_before;
    DWORD count;
    DWORD rptr_seen;
    DWORD wptr_after;
} V9X_EG_CP_LOG_ENTRY;

static V9X_EG_CP_LOG_ENTRY v9x_eg_cp_log[V9X_EG_CP_LOG_ENTRIES];
static DWORD v9x_eg_cp_log_next;

static void v9x_eg_cp_log_text(HANDLE file, const char *text)
{
    DWORD written;
    DWORD length = 0ul;

    while (text[length] != '\0') {
        ++length;
    }
    (void)WriteFile(file, text, length, &written, 0);
}

static void v9x_eg_cp_log_hex(HANDLE file, const char *key, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[12];
    DWORD index;

    v9x_eg_cp_log_text(file, key);
    for (index = 0ul; index < 8ul; ++index) {
        text[index] = digits[(value >> ((7ul - index) * 4ul)) & 0xful];
    }
    text[8] = '\r';
    text[9] = '\n';
    text[10] = '\0';
    v9x_eg_cp_log_text(file, text);
}

/* The registers and the submission log, once, at the first quarantine. */
static void v9x_eg_cp_write_record(DWORD tag)
{
    HANDLE file;
    DWORD index;
    DWORD slot;

    file = v9x_debug_file(V9X_EG_CP_LOG_PATH, FILE_SHARE_READ, CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_eg_cp_log_text(file, "[EvergreenCp]\r\n");
    v9x_eg_cp_log_hex(file, "Tag=", tag);
    v9x_eg_cp_log_hex(file, "Wptr=", v9x_eg_cp_wptr);
    v9x_eg_cp_log_hex(file, "CP_RB_RPTR=", v9x_eg_cp_read32(V9X_EG_CP_RB_RPTR));
    v9x_eg_cp_log_hex(file, "CP_RB_WPTR=", v9x_eg_cp_read32(V9X_EG_CP_RB_WPTR));
    v9x_eg_cp_log_hex(file, "CP_RB_BASE=", v9x_eg_cp_read32(V9X_EG_CP_RB_BASE));
    v9x_eg_cp_log_hex(file, "CP_RB_CNTL=", v9x_eg_cp_read32(V9X_EG_CP_RB_CNTL));
    v9x_eg_cp_log_hex(file, "CP_ME_CNTL=", v9x_eg_cp_read32(V9X_EG_CP_ME_CNTL));
    v9x_eg_cp_log_hex(file, "CP_STAT=", v9x_eg_cp_read32(V9X_EG_CP_STAT));
    v9x_eg_cp_log_hex(file, "CP_STALLED_STAT1=",
                      v9x_eg_cp_read32(V9X_EG_CP_STALLED_STAT1));
    v9x_eg_cp_log_hex(file, "CP_STALLED_STAT2=",
                      v9x_eg_cp_read32(V9X_EG_CP_STALLED_STAT2));
    v9x_eg_cp_log_hex(file, "CP_BUSY_STAT=",
                      v9x_eg_cp_read32(V9X_EG_CP_BUSY_STAT));
    v9x_eg_cp_log_hex(file, "RptrWriteback=",
                      v9x_eg_cp_window(V9X_EG_WINDOW_CP_WRITEBACK)[0]);
    v9x_eg_cp_log_hex(file, "Sequence=", v9x_eg_cp_sequence);
    v9x_eg_cp_log_hex(file, "Fence=",
                      v9x_eg_cp_window(V9X_EG_WINDOW_CP_FENCE)[0]);
    v9x_eg_cp_log_hex(file, "GRBM_STATUS=",
                      v9x_eg_cp_read32(V9X_EG_GRBM_STATUS));
    v9x_eg_cp_log_hex(file, "SCRATCH_REG0=",
                      v9x_eg_cp_read32(V9X_EG_SCRATCH_REG0));
    v9x_eg_cp_log_hex(file, "Submissions=", v9x_eg_cp_log_next);
    for (index = 0ul; index < V9X_EG_CP_LOG_ENTRIES; ++index) {
        if (v9x_eg_cp_log_next < V9X_EG_CP_LOG_ENTRIES - index) {
            continue;
        }
        slot = (v9x_eg_cp_log_next - V9X_EG_CP_LOG_ENTRIES + index) %
               V9X_EG_CP_LOG_ENTRIES;
        v9x_eg_cp_log_hex(file, "PutWptrBefore=",
                          v9x_eg_cp_log[slot].wptr_before);
        v9x_eg_cp_log_hex(file, "PutCount=", v9x_eg_cp_log[slot].count);
        v9x_eg_cp_log_hex(file, "PutRptrSeen=",
                          v9x_eg_cp_log[slot].rptr_seen);
        v9x_eg_cp_log_hex(file, "PutWptrAfter=",
                          v9x_eg_cp_log[slot].wptr_after);
    }
    /* The ring's last dwords, up to the write pointer, and the arena's
     * first vertices: enough to replay the batch that stalled. */
    v9x_eg_cp_log_text(file, "[Ring]\r\n");
    for (index = 0ul; index < V9X_EG_CP_LOG_RING_DWORDS; ++index) {
        v9x_eg_cp_log_hex(file, "",
                          v9x_eg_cp_window(V9X_EG_WINDOW_CP_RING)[
                              (v9x_eg_cp_wptr + index -
                               V9X_EG_CP_LOG_RING_DWORDS) &
                              (V9X_EG_CP_RING_DWORDS - 1ul)]);
    }
    v9x_eg_cp_log_text(file, "[Vertices]\r\n");
    for (index = 0ul; index < V9X_EG_CP_LOG_VERTEX_DWORDS; ++index) {
        v9x_eg_cp_log_hex(file, "",
                          v9x_eg_cp_window(V9X_EG_WINDOW_VERTICES)[index]);
    }
    CloseHandle(file);
}

static void v9x_eg_cp_halt(void)
{
    v9x_eg_cp_write32(V9X_EG_CP_ME_CNTL, V9X_EG_CP_HALT);
    v9x_eg_cp_delay(V9X_EG_CP_SHORT_READS);
}

/* Gives the CP up for the HAL's life: halted, its blocks reset so a hung
 * pipe is left clean, the fault traced once with the pointers as they
 * stood. */
static void v9x_eg_cp_quarantine(DWORD tag)
{
    DWORD address = ((v9x_eg_cp_read32(V9X_EG_CP_RB_RPTR) & 0xfffful) << 16) |
                    (v9x_eg_cp_wptr & 0xfffful);

    if (v9x_hal->engine.idle_timeouts == 0ul) {
        v9x_eg_cp_write_record(tag);
    }
    v9x_eg_cp_halt();
    v9x_eg_cp_write32(V9X_EG_GRBM_SOFT_RESET, V9X_EG_GRBM_RESET_CP_BLOCKS);
    (void)v9x_eg_cp_read32(V9X_EG_GRBM_SOFT_RESET);
    v9x_eg_cp_delay(V9X_EG_CP_RESET_READS);
    v9x_eg_cp_write32(V9X_EG_GRBM_SOFT_RESET, 0ul);
    (void)v9x_eg_cp_read32(V9X_EG_GRBM_SOFT_RESET);
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_trace_flush_fault(tag, address);
    }
    v9x_eg_cp_state = V9X_EG_CP_FAILED;
    v9x_eg_cp_dirty = 0;
    v9x_eg_cp_open = 0ul;
    v9x_eg_cp_open_surfaces = 0ul;
}

/* Moves the write pointer after the CPU's writes are out of the
 * write-combining buffers and through HDP. */
static void v9x_eg_cp_kick(void)
{
    v9x_wc_drain();
    v9x_eg_cp_write32(V9X_EG_HDP_MEM_COHERENCY_FLUSH, 1ul);
    v9x_eg_cp_write32(V9X_EG_CP_RB_WPTR, v9x_eg_cp_wptr);
}

/* Dwords the CP had not yet read when its read pointer was last read. */
static DWORD v9x_eg_cp_pending_known(void)
{
    return (v9x_eg_cp_wptr - v9x_eg_cp_rptr) & (V9X_EG_CP_RING_DWORDS - 1ul);
}

/*
 * Dwords the CP may not yet have read, between its read pointer and ours.
 *
 * The read pointer is the one the CP writes back to memory, as Linux reads
 * it, not CP_RB_RPTR: polling that register went with the Oland's stalls
 * in 3DMark 2001 SE, and with an HD 5450's, the CP busy over an idle pipe
 * (docs\issues\2026-11-17-oland-3dmark2001se-cp-stall-hang.md and
 * 2026-12-31-hd5450-cp-stall-3dmark2001.md). It is written a block of the
 * ring at a time (RB_BLKSZ), so it says what room there is and not when
 * the CP is done: a drain waits for a fence.
 */
static DWORD v9x_eg_cp_pending(void)
{
    v9x_eg_cp_rptr = v9x_eg_cp_window(V9X_EG_WINDOW_CP_WRITEBACK)[0] &
                     (V9X_EG_CP_RING_DWORDS - 1ul);
    return v9x_eg_cp_pending_known();
}

/*
 * count dwords into the ring, which the caller has padded to the CP's
 * 16-dword fetch, then the write pointer. A stream that would cross the
 * ring's end is put after type-2 padding to it, from the start; the room
 * is waited for, as the read pointer leaves it. tail_count dwords from
 * tail, padded too, go in behind them under the one write of the write
 * pointer: the CP sees what two puts would give it. Non-zero on success.
 */
static int v9x_eg_cp_put(const v9x_u32 *dwords, DWORD dword_count,
                         const v9x_u32 *tail, DWORD tail_count)
{
    volatile DWORD *ring = v9x_eg_cp_window(V9X_EG_WINDOW_CP_RING);
    V9X_EG_CP_LOG_ENTRY *entry;
    DWORD count = dword_count + tail_count;
    DWORD needed = count;
    DWORD spins;
    DWORD index;

    if (dword_count == 0ul || count >= V9X_EG_CP_RING_DWORDS / 2ul ||
        (dword_count % V9X_EG_CP_ALIGN_DWORDS) != 0ul ||
        (tail_count % V9X_EG_CP_ALIGN_DWORDS) != 0ul) {
        return 0;
    }
    if (v9x_eg_cp_wptr + count > V9X_EG_CP_RING_DWORDS) {
        needed += V9X_EG_CP_RING_DWORDS - v9x_eg_cp_wptr;
    }
    spins = 0ul;
    if (V9X_EG_CP_RING_DWORDS - 1ul - v9x_eg_cp_pending_known() < needed) {
        for (; spins < V9X_EG_CP_SPINS; ++spins) {
            if (V9X_EG_CP_RING_DWORDS - 1ul - v9x_eg_cp_pending() >=
                needed) {
                break;
            }
        }
    }
    entry = &v9x_eg_cp_log[v9x_eg_cp_log_next % V9X_EG_CP_LOG_ENTRIES];
    ++v9x_eg_cp_log_next;
    entry->wptr_before = v9x_eg_cp_wptr;
    entry->count = count;
    entry->rptr_seen = v9x_eg_cp_rptr;
    entry->wptr_after = 0xfffffffful;
    if (spins == V9X_EG_CP_SPINS) {
        return 0;
    }
    if (v9x_eg_cp_wptr + count > V9X_EG_CP_RING_DWORDS) {
        while (v9x_eg_cp_wptr < V9X_EG_CP_RING_DWORDS) {
            ring[v9x_eg_cp_wptr++] = V9X_EG_PACKET2;
        }
        v9x_eg_cp_wptr = 0ul;
    }
    for (index = 0ul; index < dword_count; ++index) {
        ring[v9x_eg_cp_wptr++] = dwords[index];
    }
    for (index = 0ul; index < tail_count; ++index) {
        ring[v9x_eg_cp_wptr++] = tail[index];
    }
    v9x_eg_cp_wptr &= V9X_EG_CP_RING_DWORDS - 1ul;
    entry->wptr_after = v9x_eg_cp_wptr;
    v9x_eg_cp_fenced = 0;
    v9x_eg_cp_kick();
    return 1;
}

/* A fence behind everything put, unless the last thing put is one.
 * Non-zero on success. */
static int v9x_eg_cp_put_fence(void)
{
    v9x_u32 buffer[V9X_EG_CP_ALIGN_DWORDS];
    struct v9x_eg_pm4 stream;

    if (v9x_eg_cp_fenced) {
        return 1;
    }
    v9x_eg_pm4_begin(&stream, buffer, sizeof(buffer) / sizeof(buffer[0]));
    v9x_eg_3d_fence_memory(&stream, v9x_eg_cp_gpu_high,
                           v9x_eg_cp_window_gpu + V9X_EG_WINDOW_CP_FENCE,
                           v9x_eg_cp_sequence + 1ul);
    v9x_eg_pm4_pad(&stream);
    if (stream.overflow != 0ul ||
        !v9x_eg_cp_put(stream.dwords, stream.count, 0, 0ul)) {
        return 0;
    }
    ++v9x_eg_cp_sequence;
    v9x_eg_cp_fenced = 1;
    return 1;
}

/* The last fence landed, within the given reads of memory. */
static int v9x_eg_cp_poll_fence(DWORD reads)
{
    while (reads-- != 0ul) {
        if (v9x_eg_cp_window(V9X_EG_WINDOW_CP_FENCE)[0] ==
            v9x_eg_cp_sequence) {
            return 1;
        }
    }
    return 0;
}

/* All of it read and the GUI idle, from the registers: the bring-up's
 * wait, before a fence can be drawn on. */
static int v9x_eg_cp_poll_idle(DWORD reads)
{
    while (reads-- != 0ul) {
        if (((v9x_eg_cp_wptr - v9x_eg_cp_read32(V9X_EG_CP_RB_RPTR)) &
             (V9X_EG_CP_RING_DWORDS - 1ul)) == 0ul &&
            (v9x_eg_cp_read32(V9X_EG_GRBM_STATUS) & V9X_EG_GUI_ACTIVE) ==
                0ul) {
            return 1;
        }
    }
    return 0;
}

/* Which Evergreen chip: the 16-bit side stamps Caicos's, Juniper's and
 * Redwood's engines; Cedar's carries none of the bits, and neither does
 * Turks's, every cap bit being taken, so Turks is told by its PCI id
 * (ABI 2026112001's pci_device). Palm answers Cedar: Linux's CHIP_PALM
 * numbers are CHIP_CEDAR's value for value, and only its microcode and
 * memory registers differ (v9x_eg_cp_palm). */
static v9x_u32 v9x_eg_cp_chip(void)
{
    if (v9x_hal->engine.pci_device == (DWORD)V9X_PCI_DEVICE_TURKS_675D) {
        return V9X_EG_CHIP_TURKS;
    }
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_EG_CAICOS) != 0ul) {
        return V9X_EG_CHIP_CAICOS;
    }
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_EG_JUNIPER) != 0ul) {
        return V9X_EG_CHIP_JUNIPER;
    }
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_EG_REDWOOD) != 0ul) {
        return V9X_EG_CHIP_REDWOOD;
    }
    return V9X_EG_CHIP_CEDAR;
}

/* The HD 6250 (Palm), a Fusion chip told by its PCI id as Turks is. */
static int v9x_eg_cp_palm(void)
{
    return v9x_hal->engine.pci_device == (DWORD)V9X_PCI_DEVICE_PALM_9804;
}

/* Trinity, whose CP is Cayman's: nonzero for the engine cedar_hw16.c's
 * Trinity row stamps. */
static int v9x_eg_cp_trinity(void)
{
    return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_EG_TRINITY) != 0ul;
}

/* A register that takes a 256-byte-aligned GPU address: bits 39:8, the
 * high byte in 31:24 (evergreen_cp_resume's CP_RB_BASE and SCRATCH_ADDR). */
static DWORD v9x_eg_cp_base256(DWORD low)
{
    return (v9x_eg_cp_gpu_high << 24) | (low >> 8);
}

/* evergreen_gpu_init for the chip, read-modify-write where Linux reads. */
static void v9x_eg_cp_gpu_init(void)
{
    const struct v9x_eg_reg_update *table;
    const struct v9x_eg_reg_update *update;
    DWORD count;
    DWORD index;
    DWORD value;
    DWORD sm_ctrl;
    DWORD repeat;

    if (v9x_eg_cp_trinity()) {
        table = v9x_cm_trinity_gpu_init;
        count = V9X_CM_TRINITY_GPU_INIT_COUNT;
    } else if (v9x_eg_cp_chip() == V9X_EG_CHIP_CAICOS) {
        table = v9x_eg_caicos_gpu_init;
        count = V9X_EG_CAICOS_GPU_INIT_COUNT;
    } else if (v9x_eg_cp_chip() == V9X_EG_CHIP_JUNIPER) {
        table = v9x_eg_juniper_gpu_init;
        count = V9X_EG_JUNIPER_GPU_INIT_COUNT;
    } else if (v9x_eg_cp_chip() == V9X_EG_CHIP_REDWOOD) {
        table = v9x_eg_redwood_gpu_init;
        count = V9X_EG_REDWOOD_GPU_INIT_COUNT;
    } else if (v9x_eg_cp_chip() == V9X_EG_CHIP_TURKS) {
        table = v9x_eg_turks_gpu_init;
        count = V9X_EG_TURKS_GPU_INIT_COUNT;
    } else {
        table = v9x_eg_cedar_gpu_init;
        count = V9X_EG_CEDAR_GPU_INIT_COUNT;
    }
    for (index = 0ul; index < count; ++index) {
        update = &table[index];
        value = update->set;
        if (update->keep != 0ul) {
            value |= v9x_eg_cp_read32(update->offset) & update->keep;
        }
        v9x_eg_cp_write32(update->offset, value);
        /* cayman_gpu_init reprograms the shader complex after the four
         * texture-cache disables: sixteen OVERRIDE writes, then the value
         * it read (cm_3d.h). */
        if (v9x_eg_cp_trinity() && update->offset == 0x914cul) {
            sm_ctrl = v9x_eg_cp_read32(V9X_CM_CGTS_SM_CTRL_REG);
            for (repeat = 0ul; repeat < V9X_CM_CGTS_SM_OVERRIDE_WRITES;
                 ++repeat) {
                v9x_eg_cp_write32(V9X_CM_CGTS_SM_CTRL_REG,
                                  V9X_CM_CGTS_SM_OVERRIDE);
            }
            v9x_eg_cp_write32(V9X_CM_CGTS_SM_CTRL_REG, sm_ctrl);
        }
    }
}

/* cayman_cp_enable(false), cayman_cp_load_microcode and cayman_cp_resume,
 * as V9XEGCP and V9XCM3D ran them: three rings, the spare two idle. */
static void v9x_eg_cp_load_cayman(DWORD ring_gpu)
{
    static const DWORD cntl[3] = {
        V9X_EG_CP_RB_CNTL, V9X_CM_CP_RB1_CNTL, V9X_CM_CP_RB2_CNTL
    };
    static const DWORD rptr_addr[3] = {
        V9X_EG_CP_RB_RPTR_ADDR, V9X_CM_CP_RB1_RPTR_ADDR,
        V9X_CM_CP_RB2_RPTR_ADDR
    };
    static const DWORD rptr_addr_hi[3] = {
        V9X_EG_CP_RB_RPTR_ADDR_HI, V9X_CM_CP_RB1_RPTR_ADDR_HI,
        V9X_CM_CP_RB2_RPTR_ADDR_HI
    };
    static const DWORD base[3] = {
        V9X_EG_CP_RB_BASE, V9X_CM_CP_RB1_BASE, V9X_CM_CP_RB2_BASE
    };
    static const DWORD rptr[3] = {
        V9X_EG_CP_RB_RPTR, V9X_CM_CP_RB1_RPTR, V9X_CM_CP_RB2_RPTR
    };
    static const DWORD wptr[3] = {
        V9X_EG_CP_RB_WPTR, V9X_CM_CP_RB1_WPTR, V9X_CM_CP_RB2_WPTR
    };
    static const DWORD size[3] = {
        V9X_EG_CP_RB_CNTL_VALUE, V9X_CM_CP_RB_IDLE_VALUE,
        V9X_CM_CP_RB_IDLE_VALUE
    };
    DWORD ring_base[3];
    DWORD index;
    DWORD ring;

    ring_base[0] = ring_gpu;
    ring_base[1] = v9x_eg_cp_window_gpu + V9X_CM_WINDOW_CP_RING1;
    ring_base[2] = v9x_eg_cp_window_gpu + V9X_CM_WINDOW_CP_RING2;

    v9x_eg_cp_halt();
    v9x_eg_cp_write32(V9X_EG_SCRATCH_UMSK, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_PFP_UCODE_ADDR, 0ul);
    for (index = 0ul; index < V9X_CM_PFP_MICROCODE_DWORDS; ++index) {
        v9x_eg_cp_write32(V9X_EG_CP_PFP_UCODE_DATA,
                          v9x_cm_aruba_pfp_microcode[index]);
    }
    v9x_eg_cp_write32(V9X_EG_CP_PFP_UCODE_ADDR, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_ME_RAM_WADDR, 0ul);
    for (index = 0ul; index < V9X_CM_ME_MICROCODE_DWORDS; ++index) {
        v9x_eg_cp_write32(V9X_EG_CP_ME_RAM_DATA,
                          v9x_cm_aruba_me_microcode[index]);
    }
    v9x_eg_cp_write32(V9X_EG_CP_PFP_UCODE_ADDR, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_ME_RAM_WADDR, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_ME_RAM_RADDR, 0ul);

    v9x_eg_cp_write32(V9X_EG_GRBM_SOFT_RESET, V9X_EG_GRBM_RESET_CP_BLOCKS);
    (void)v9x_eg_cp_read32(V9X_EG_GRBM_SOFT_RESET);
    v9x_eg_cp_delay(V9X_EG_CP_RESET_READS);
    v9x_eg_cp_write32(V9X_EG_GRBM_SOFT_RESET, 0ul);
    (void)v9x_eg_cp_read32(V9X_EG_GRBM_SOFT_RESET);

    v9x_eg_cp_write32(V9X_EG_CP_SEM_WAIT_TIMER, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_SEM_INCOMPLETE, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_RB_WPTR_DELAY, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_DEBUG, V9X_CM_CP_DEBUG_VALUE);
    v9x_eg_cp_write32(V9X_EG_SCRATCH_ADDR,
                      v9x_eg_cp_base256(v9x_eg_cp_window_gpu +
                                        V9X_EG_WINDOW_CP_WRITEBACK + 0x100ul));
    v9x_eg_cp_write32(V9X_EG_SCRATCH_UMSK, 0ul);

    for (ring = 0ul; ring < 3ul; ++ring) {
        v9x_eg_cp_write32(cntl[ring], size[ring] | V9X_EG_RB_NO_UPDATE);
        v9x_eg_cp_write32(rptr_addr[ring],
                          (v9x_eg_cp_window_gpu + V9X_EG_WINDOW_CP_WRITEBACK) &
                          ~3ul);
        v9x_eg_cp_write32(rptr_addr_hi[ring], v9x_eg_cp_gpu_high);
    }
    /* Writing one base resets every ring. */
    for (ring = 0ul; ring < 3ul; ++ring) {
        v9x_eg_cp_write32(base[ring], v9x_eg_cp_base256(ring_base[ring]));
    }
    for (ring = 0ul; ring < 3ul; ++ring) {
        v9x_eg_cp_write32(cntl[ring], size[ring] | V9X_EG_RB_NO_UPDATE |
                                      V9X_EG_RB_RPTR_WR_ENA);
        v9x_eg_cp_write32(rptr[ring], 0ul);
        v9x_eg_cp_write32(wptr[ring], 0ul);
        v9x_eg_cp_delay(V9X_EG_CP_SHORT_READS);
        /* The three share one write-back slot: only the ring in use
         * writes it (v9x_eg_cp_pending). */
        v9x_eg_cp_write32(cntl[ring], ring == 0ul ? size[ring] :
                                      size[ring] | V9X_EG_RB_NO_UPDATE);
    }
    v9x_eg_cp_wptr = 0ul;
    v9x_eg_cp_rptr = 0ul;
}

/* r700_cp_stop, evergreen_cp_load_microcode and evergreen_cp_resume. */
static void v9x_eg_cp_load(DWORD ring_gpu)
{
    const v9x_u32 *pfp;
    const v9x_u32 *me;
    DWORD index;

    if (v9x_eg_cp_chip() == V9X_EG_CHIP_CAICOS) {
        pfp = v9x_eg_caicos_pfp_microcode;
        me = v9x_eg_caicos_me_microcode;
    } else if (v9x_eg_cp_chip() == V9X_EG_CHIP_JUNIPER) {
        pfp = v9x_eg_juniper_pfp_microcode;
        me = v9x_eg_juniper_me_microcode;
    } else if (v9x_eg_cp_chip() == V9X_EG_CHIP_REDWOOD) {
        /* REDWOOD_pfp.bin is CEDAR_pfp.bin byte for byte. */
        pfp = v9x_eg_pfp_microcode;
        me = v9x_eg_redwood_me_microcode;
    } else if (v9x_eg_cp_chip() == V9X_EG_CHIP_TURKS) {
        /* TURKS_me.bin is CAICOS_me.bin byte for byte. */
        pfp = v9x_eg_turks_pfp_microcode;
        me = v9x_eg_caicos_me_microcode;
    } else if (v9x_eg_cp_palm()) {
        pfp = v9x_eg_palm_pfp_microcode;
        me = v9x_eg_palm_me_microcode;
    } else {
        pfp = v9x_eg_pfp_microcode;
        me = v9x_eg_me_microcode;
    }
    v9x_eg_cp_halt();
    v9x_eg_cp_write32(V9X_EG_SCRATCH_UMSK, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_RB_CNTL, V9X_EG_RB_CNTL_LOADING);
    v9x_eg_cp_write32(V9X_EG_CP_PFP_UCODE_ADDR, 0ul);
    for (index = 0ul; index < V9X_EG_PFP_MICROCODE_DWORDS; ++index) {
        v9x_eg_cp_write32(V9X_EG_CP_PFP_UCODE_DATA, pfp[index]);
    }
    v9x_eg_cp_write32(V9X_EG_CP_PFP_UCODE_ADDR, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_ME_RAM_WADDR, 0ul);
    for (index = 0ul; index < V9X_EG_ME_MICROCODE_DWORDS; ++index) {
        v9x_eg_cp_write32(V9X_EG_CP_ME_RAM_DATA, me[index]);
    }
    v9x_eg_cp_write32(V9X_EG_CP_PFP_UCODE_ADDR, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_ME_RAM_WADDR, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_ME_RAM_RADDR, 0ul);

    v9x_eg_cp_write32(V9X_EG_GRBM_SOFT_RESET, V9X_EG_GRBM_RESET_CP_BLOCKS);
    (void)v9x_eg_cp_read32(V9X_EG_GRBM_SOFT_RESET);
    v9x_eg_cp_delay(V9X_EG_CP_RESET_READS);
    v9x_eg_cp_write32(V9X_EG_GRBM_SOFT_RESET, 0ul);
    (void)v9x_eg_cp_read32(V9X_EG_GRBM_SOFT_RESET);

    v9x_eg_cp_write32(V9X_EG_CP_RB_CNTL, V9X_EG_CP_RB_CNTL_VALUE);
    v9x_eg_cp_write32(V9X_EG_CP_SEM_WAIT_TIMER, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_SEM_INCOMPLETE, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_RB_WPTR_DELAY, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_RB_CNTL,
                      V9X_EG_CP_RB_CNTL_VALUE | V9X_EG_RB_RPTR_WR_ENA);
    v9x_eg_cp_write32(V9X_EG_CP_RB_RPTR_WR, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_RB_WPTR, 0ul);
    v9x_eg_cp_write32(V9X_EG_CP_RB_RPTR_ADDR,
                      (v9x_eg_cp_window_gpu + V9X_EG_WINDOW_CP_WRITEBACK) &
                      ~3ul);
    v9x_eg_cp_write32(V9X_EG_CP_RB_RPTR_ADDR_HI, v9x_eg_cp_gpu_high);
    v9x_eg_cp_write32(V9X_EG_SCRATCH_ADDR,
                      v9x_eg_cp_base256(v9x_eg_cp_window_gpu +
                                        V9X_EG_WINDOW_CP_WRITEBACK + 0x100ul));
    v9x_eg_cp_write32(V9X_EG_SCRATCH_UMSK, 0ul);
    v9x_eg_cp_delay(V9X_EG_CP_SHORT_READS);
    /* RB_NO_UPDATE clear: the CP writes its read pointer to memory
     * (v9x_eg_cp_pending). */
    v9x_eg_cp_write32(V9X_EG_CP_RB_CNTL, V9X_EG_CP_RB_CNTL_VALUE);
    v9x_eg_cp_write32(V9X_EG_CP_RB_BASE, v9x_eg_cp_base256(ring_gpu));
    v9x_eg_cp_write32(V9X_EG_CP_DEBUG, V9X_EG_CP_DEBUG_VALUE);
    v9x_eg_cp_wptr = 0ul;
    v9x_eg_cp_rptr = 0ul;
}

/* The Direct3D shaders into their slots (eg_shader.h, V9X_EG_SLOT_*).
 * Zero if one could not be made, which leaves Direct3D refused. */
static int v9x_eg_cp_upload_shaders(void)
{
    v9x_u32 words[V9X_EG_SHADER_DWORDS_MAX];
    v9x_u32 cayman[V9X_CM_SHADER_DWORDS_MAX];
    volatile DWORD *slot;
    DWORD count;
    DWORD slots = v9x_eg_cp_trinity() ? V9X_EG_SLOT_COUNT_CAYMAN
                                      : V9X_EG_SLOT_COUNT;
    DWORD which;
    DWORD index;

    for (which = 0ul; which < slots; ++which) {
        if (which == V9X_EG_SLOT_VS) {
            count = v9x_eg_shader_d3d_vs(0ul, words);
        } else if (which == V9X_EG_SLOT_VS_TEXTURED) {
            count = v9x_eg_shader_d3d_vs(1ul, words);
        } else if (which == V9X_EG_SLOT_VS_LIT) {
            count = v9x_eg_shader_d3d_vs_lit(0ul, words);
        } else if (which == V9X_EG_SLOT_VS_LIT_TEXTURED) {
            count = v9x_eg_shader_d3d_vs_lit(1ul, words);
        } else if (which == V9X_EG_SLOT_VS_TWO) {
            count = v9x_eg_shader_two_vs(words);
        } else if (which == V9X_EG_SLOT_VS_WIDE) {
            count = v9x_eg_shader_wide_vs(words);
        } else if (which == V9X_EG_SLOT_VS_WIDE9) {
            count = v9x_eg_shader_wide9_vs(words);
        } else {
            count = v9x_eg_shader_d3d_ps(which - V9X_EG_SLOT_PS_FIRST, words);
        }
        /* Trinity runs the same shaders in Cayman's control flow. A slot
         * holds V9X_EG_WINDOW_SHADER_BYTES; the largest relocated slot
         * shader, the modulate PS, takes 48 dwords of its 64. */
        if (v9x_eg_cp_trinity()) {
            count = v9x_cm_shader_from_eg(words, count, cayman);
            if (count == 0ul || count > V9X_EG_WINDOW_SHADER_BYTES / 4ul) {
                return 0;
            }
            for (index = 0ul; index < count; ++index) {
                words[index] = cayman[index];
            }
        }
        slot = v9x_eg_cp_window(V9X_EG_WINDOW_SHADERS +
                                which * V9X_EG_WINDOW_SHADER_BYTES);
        for (index = 0ul; index < count; ++index) {
            slot[index] = words[index];
        }
    }
    return 1;
}

/* One stream through the ring, padded, and waited for. */
static int v9x_eg_cp_run(struct v9x_eg_pm4 *stream)
{
    v9x_eg_pm4_pad(stream);
    if (stream->overflow != 0ul ||
        !v9x_eg_cp_put(stream->dwords, stream->count, 0, 0ul)) {
        return 0;
    }
    return v9x_eg_cp_poll_idle(V9X_EG_CP_SPINS);
}

/*
 * Where the window and the heap are in the GPU's address space, from
 * MC_VM_FB_LOCATION: a register read, so the draw's mapping and accepts()
 * have them before the CP is started. The first draw used to be mapped
 * before the start that set them, and sent the shader addresses as offsets
 * from zero: the GPU ran desktop pixels as its shaders and hung the
 * pipeline (M-BXMFA8 boots 8-12, docs\decisions\2026-10-27-cedar-d3d-
 * hal-first-light.md). Non-zero once located.
 *
 * Bits 39:32 (0Fh on M-D7TFW4's Caicos) are kept apart: the window and
 * heap below are the low halves, and every stream carries the high byte
 * (eg_3d.h, gpu_high). Palm's start has four more bits in a register of its
 * own, as eng_eg.c reads it (v9x_eg_fusion_fb_start).
 */
static int v9x_eg_cp_locate(void)
{
    v9x_u32 fb_high;
    v9x_u32 fb_low;
    v9x_u32 location;
    v9x_status status;

    if (v9x_eg_cp_window_gpu != 0ul) {
        return 1;
    }
    if (!v9x_eg_cp_mapped()) {
        return 0;
    }
    location = v9x_eg_cp_read32(V9X_EG_MC_VM_FB_LOCATION);
    if (v9x_eg_cp_palm()) {
        status = v9x_eg_fusion_fb_start(
            location, v9x_eg_cp_read32(V9X_EG_MC_FUS_VM_FB_OFFSET), &fb_high,
            &fb_low);
    } else {
        status = v9x_eg_fb_start(location, &fb_high, &fb_low);
    }
    if (status != V9X_STATUS_OK) {
        return 0;
    }
    v9x_eg_cp_gpu_high = fb_high;
    v9x_eg_cp_heap_gpu = fb_low +
        (v9x_hal->fb.physical_base & V9X_EG_CP_BAR0_MASK);
    v9x_eg_cp_window_gpu = fb_low + V9X_EG_RING_WINDOW_OFFSET;
    return 1;
}

/* The bring-up, once. */
static int v9x_eg_cp_start(void)
{
    v9x_u32 buffer[V9X_EG_CP_ALIGN_DWORDS * 20ul];
    struct v9x_eg_pm4 stream;

    if (v9x_eg_cp_state == V9X_EG_CP_RUNNING) {
        return 1;
    }
    if (v9x_eg_cp_state == V9X_EG_CP_FAILED || !v9x_eg_cp_mapped()) {
        return 0;
    }
    v9x_eg_cp_state = V9X_EG_CP_FAILED;
    if (!v9x_eg_cp_locate()) {
        return 0;
    }

    /* What the CP writes back, cleared before it runs: video memory keeps
     * an earlier boot's values. */
    v9x_eg_cp_window(V9X_EG_WINDOW_CP_WRITEBACK)[0] = 0ul;
    v9x_eg_cp_window(V9X_EG_WINDOW_CP_FENCE)[0] = 0ul;
    v9x_wc_drain();
    v9x_eg_cp_write32(V9X_EG_HDP_MEM_COHERENCY_FLUSH, 1ul);
    v9x_eg_cp_sequence = 0ul;
    v9x_eg_cp_fenced = 0;

    v9x_eg_cp_gpu_init();
    if (v9x_eg_cp_trinity()) {
        v9x_eg_cp_load_cayman(v9x_eg_cp_window_gpu + V9X_EG_WINDOW_CP_RING);
    } else {
        v9x_eg_cp_load(v9x_eg_cp_window_gpu + V9X_EG_WINDOW_CP_RING);
    }
    if (!v9x_eg_cp_upload_shaders()) {
        return 0;
    }

    /* evergreen_cp_start (cayman_cp_start on Trinity): ME_INITIALIZE with
     * the CP running, then the preamble, each waited for. */
    v9x_eg_pm4_begin(&stream, buffer, sizeof(buffer) / sizeof(buffer[0]));
    if (v9x_eg_cp_trinity()) {
        v9x_cm_3d_me_initialize(&stream);
    } else {
        v9x_eg_3d_me_initialize(&stream, v9x_eg_cp_chip());
    }
    v9x_eg_pm4_pad(&stream);
    if (!v9x_eg_cp_put(stream.dwords, stream.count, 0, 0ul)) {
        v9x_eg_cp_quarantine(V9X_EG_CP_FAULT_START);
        return 0;
    }
    v9x_eg_cp_write32(V9X_EG_CP_ME_CNTL, v9x_eg_cp_trinity() ?
                                         V9X_CM_CP_RUN : V9X_EG_CP_RUN);
    if (!v9x_eg_cp_poll_idle(V9X_EG_CP_SPINS)) {
        v9x_eg_cp_quarantine(V9X_EG_CP_FAULT_START);
        return 0;
    }
    v9x_eg_pm4_begin(&stream, buffer, sizeof(buffer) / sizeof(buffer[0]));
    if (v9x_eg_cp_trinity()) {
        v9x_cm_3d_preamble(&stream);
        v9x_cm_3d_coher_cntl2(&stream);
    } else {
        v9x_eg_3d_preamble(&stream);
    }
    if (!v9x_eg_cp_run(&stream)) {
        v9x_eg_cp_quarantine(V9X_EG_CP_FAULT_START);
        return 0;
    }

    /* r600_ring_test. */
    v9x_eg_cp_write32(V9X_EG_SCRATCH_REG0, V9X_EG_CP_SCRATCH_SEED);
    v9x_eg_pm4_begin(&stream, buffer, sizeof(buffer) / sizeof(buffer[0]));
    v9x_eg_3d_fence(&stream, V9X_EG_CP_SCRATCH_TEST);
    v9x_eg_pm4_pad(&stream);
    if (!v9x_eg_cp_put(stream.dwords, stream.count, 0, 0ul) ||
        !v9x_eg_cp_wait(V9X_EG_SCRATCH_REG0, 0xfffffffful,
                        V9X_EG_CP_SCRATCH_TEST)) {
        v9x_eg_cp_quarantine(V9X_EG_CP_FAULT_TEST);
        return 0;
    }
    v9x_eg_cp_vertex_at = 0ul;
    v9x_eg_cp_dirty = 0;
    v9x_eg_cp_state = V9X_EG_CP_RUNNING;
    return 1;
}

int v9x_eg_cp_ready(void)
{
    return v9x_eg_cp_mapped() && v9x_eg_cp_state != V9X_EG_CP_FAILED;
}

/* Whether the CP was brought up and runs: eg_clock_apply.c sets no clock
 * under it. */
int v9x_eg_cp_running(void)
{
    return v9x_eg_cp_state == V9X_EG_CP_RUNNING;
}

/* v9x_eg_cp_submit, with a tail behind it (v9x_eg_cp_put). */
static int v9x_eg_cp_submit_tail(const v9x_u32 *dwords, DWORD count,
                                 const v9x_u32 *tail, DWORD tail_count)
{
    if (dwords == 0 || !v9x_eg_cp_start()) {
        return 0;
    }
    if (!v9x_eg_dma_settle()) {
        return 0;
    }
    if (!v9x_eg_cp_put(dwords, count, tail, tail_count)) {
        v9x_eg_cp_quarantine(V9X_EG_CP_FAULT_PUT);
        return 0;
    }
    if (!v9x_eg_cp_shadow_attached) {
        v9x_eg_pm4_shadow_forget(&v9x_eg_cp_shadow);
    }
    v9x_eg_cp_shadow_attached = 0;
    v9x_eg_cp_dirty = 1;
    return 1;
}

int v9x_eg_cp_submit(const v9x_u32 *dwords, DWORD count)
{
    return v9x_eg_cp_submit_tail(dwords, count, 0, 0ul);
}

/* The open group's flush, on its own (v9x_eg_3d_flush); none open,
 * nothing to do. A flush that cannot be put gives the CP up, as a batch's
 * would. */
static int v9x_eg_cp_close(void)
{
    v9x_u32 buffer[V9X_EG_CP_ALIGN_DWORDS];
    struct v9x_eg_pm4 stream;

    if (v9x_eg_cp_open == 0ul || v9x_eg_cp_state != V9X_EG_CP_RUNNING) {
        return 1;
    }
    v9x_eg_pm4_begin(&stream, buffer, sizeof(buffer) / sizeof(buffer[0]));
    v9x_eg_3d_flush(&stream);
    v9x_eg_pm4_pad(&stream);
    if (stream.overflow != 0ul ||
        !v9x_eg_cp_put(stream.dwords, stream.count, 0, 0ul)) {
        v9x_eg_cp_quarantine(V9X_EG_CP_FAULT_PUT);
        return 0;
    }
    v9x_eg_cp_open = 0ul;
    v9x_eg_cp_open_surfaces = 0ul;
    return 1;
}

int v9x_eg_cp_submit_open(const v9x_u32 *dwords, DWORD count, DWORD target,
                          DWORD depth)
{
    DWORD drawn[2];
    DWORD which;
    DWORD index;
    int close = 0;

    /* Groups are measured on Trinity only. Released 0.56.1, the first with
     * them, hung M-D7TFW4's HD 7470 (Caicos) in its first V9XD32 run where
     * 0.56.0 ran (docs\issues\2026-11-22-caicos-hd7470-hangs-in-direct3d-
     * from-0.56.1.md), so every other Evergreen part closes its group
     * after each batch, which is what 0.56.0 did: the flush goes in behind
     * the batch, and no group is open. */
    if (!v9x_eg_cp_trinity()) {
        v9x_u32 buffer[V9X_EG_CP_ALIGN_DWORDS];
        struct v9x_eg_pm4 flush;

        v9x_eg_pm4_begin(&flush, buffer, sizeof(buffer) / sizeof(buffer[0]));
        v9x_eg_3d_flush(&flush);
        v9x_eg_pm4_pad(&flush);
        return flush.overflow == 0ul &&
               v9x_eg_cp_submit_tail(dwords, count, flush.dwords,
                                     flush.count);
    }

    if (!v9x_eg_cp_submit(dwords, count)) {
        return 0;
    }
    ++v9x_eg_cp_open;
    drawn[0] = target;
    drawn[1] = depth;
    for (which = 0ul; which < 2ul; ++which) {
        if (drawn[which] == 0ul) {
            continue;
        }
        for (index = 0ul; index < v9x_eg_cp_open_surfaces; ++index) {
            if (v9x_eg_cp_open_surface[index] == drawn[which]) {
                break;
            }
        }
        if (index < v9x_eg_cp_open_surfaces) {
            continue;
        }
        if (v9x_eg_cp_open_surfaces == V9X_EG_CP_OPEN_SURFACES) {
            close = 1;
            continue;
        }
        v9x_eg_cp_open_surface[v9x_eg_cp_open_surfaces++] = drawn[which];
    }
    if (close || v9x_eg_cp_open >= V9X_EG_CP_OPEN_MAX) {
        return v9x_eg_cp_close();
    }
    return 1;
}

struct v9x_eg_pm4_shadow *v9x_eg_cp_shadow_attach(void)
{
    /* No shadow on any chip: every draw clears the state and sends all of it
     * again. Sending only what changed is worth about 1 frame a second in Far
     * Cry, and is the main suspect for the CP stalls of one HD 5450 in 3DMark
     * 2001 SE, which completes without it (docs\issues\2026-12-31-hd5450-cp-
     * stall-3dmark2001.md). To try it again, return v9x_eg_cp_shadow as vi_cp.c
     * does its own, but never on Trinity, which always sent whole streams. */
    return 0;
}

int v9x_eg_cp_before_read(DWORD low)
{
    DWORD index;

    if (low == 0ul) {
        return 1;
    }
    for (index = 0ul; index < v9x_eg_cp_open_surfaces; ++index) {
        if (v9x_eg_cp_open_surface[index] == low) {
            return v9x_eg_cp_close();
        }
    }
    return 1;
}

int v9x_eg_cp_drain(int wait)
{
    if (v9x_eg_cp_state != V9X_EG_CP_RUNNING || !v9x_eg_cp_dirty ||
        !v9x_eg_cp_mapped()) {
        return 1;
    }
    /* Whatever drains reads the memory from outside the pipe: the open
     * group's flush goes first. */
    if (!v9x_eg_cp_close()) {
        return 0;
    }
    if (!v9x_eg_cp_put_fence()) {
        v9x_eg_cp_quarantine(V9X_EG_CP_FAULT_PUT);
        return 0;
    }
    if (!v9x_eg_cp_poll_fence(wait ? V9X_EG_CP_SPINS
                                   : V9X_EG_CP_QUICK_READS)) {
        if (wait) {
            v9x_eg_cp_quarantine(V9X_EG_CP_FAULT_DRAIN);
        }
        return 0;
    }
    /* The fence was the last thing in the ring: all of it is read. */
    v9x_eg_cp_rptr = v9x_eg_cp_wptr;
    v9x_eg_cp_write32(V9X_EG_HDP_MEM_COHERENCY_FLUSH, 1ul);
    v9x_eg_pm4_shadow_forget(&v9x_eg_cp_shadow);
    v9x_eg_cp_dirty = 0;
    return 1;
}

int v9x_eg_cp_vertex_space(DWORD bytes, volatile DWORD **linear,
                           DWORD *gpu)
{
    DWORD rounded = (bytes + 0xfful) & ~0xfful;

    if (bytes == 0ul || rounded > V9X_EG_WINDOW_VERTEX_BYTES ||
        !v9x_eg_cp_start()) {
        return 0;
    }
    /* At the arena's end, everything queued is drained before its start
     * is written again. */
    if (v9x_eg_cp_vertex_at + rounded > V9X_EG_WINDOW_VERTEX_BYTES) {
        if (!v9x_eg_cp_drain(1)) {
            return 0;
        }
        v9x_eg_cp_vertex_at = 0ul;
    }
    *linear = v9x_eg_cp_window(V9X_EG_WINDOW_VERTICES + v9x_eg_cp_vertex_at);
    *gpu = v9x_eg_cp_window_gpu + V9X_EG_WINDOW_VERTICES +
           v9x_eg_cp_vertex_at;
    v9x_eg_cp_vertex_at += rounded;
    return 1;
}

int v9x_eg_cp_program_space(DWORD which, volatile DWORD **linear, DWORD *gpu)
{
    DWORD at = V9X_EG_WINDOW_PROGRAMS + which * V9X_EG_WINDOW_PROGRAM_BYTES;

    if (which >= V9X_EG_WINDOW_PROGRAM_COUNT || !v9x_eg_cp_start() ||
        !v9x_eg_cp_drain(1)) {
        return 0;
    }
    *linear = v9x_eg_cp_window(at);
    *gpu = v9x_eg_cp_window_gpu + at;
    return 1;
}

int v9x_eg_cp_program9_space(DWORD at, DWORD bytes, volatile DWORD **linear,
                             DWORD *gpu)
{
    if (bytes > V9X_EG_WINDOW_PROGRAMS9_BYTES ||
        at > V9X_EG_WINDOW_PROGRAMS9_BYTES - bytes || !v9x_eg_cp_start() ||
        !v9x_eg_cp_drain(1)) {
        return 0;
    }
    *linear = v9x_eg_cp_window(V9X_EG_WINDOW_PROGRAMS9 + at);
    *gpu = v9x_eg_cp_window_gpu + V9X_EG_WINDOW_PROGRAMS9 + at;
    return 1;
}

int v9x_eg_cp_addresses(DWORD *gpu_high, DWORD *heap_gpu)
{
    if (!v9x_eg_cp_locate()) {
        return 0;
    }
    *gpu_high = v9x_eg_cp_gpu_high;
    *heap_gpu = v9x_eg_cp_heap_gpu;
    return 1;
}

DWORD v9x_eg_cp_shader_gpu(DWORD which)
{
    return v9x_eg_cp_window_gpu + V9X_EG_WINDOW_SHADERS +
           which * V9X_EG_WINDOW_SHADER_BYTES;
}
