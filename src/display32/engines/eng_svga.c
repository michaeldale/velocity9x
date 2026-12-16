/*
 * VMware SVGA3D for V9XHAL.DLL: the FIFO, the guest-backed object tables
 * and the DirectDraw hooks (docs\plans\vm-family.md, Phase 5).
 *
 * The 16-bit driver brings the FIFO up and the mini-VDD allocates the block
 * of guest RAM; vm_hw16.c hands both over in the engine descriptor:
 *   control_linear_base    the FIFO, its registers first
 *   mapped_aperture_bytes  the FIFO's MAX, its bytes mapped
 *   ring_linear_base       the block
 *   ring_bytes             its size
 *   reserve_offset         its physical address
 *   gtt_linear_base        not an aperture here: the adapter's I/O base in
 *                          the low half, and above it a count that changes
 *                          at every mode set, when the tables are made anew
 *
 * The FIFO is shared with the 16-bit driver's pointer shapes. Both writers
 * run under the Win16 mutex, read NEXT_CMD back before they write and
 * leave it past what they wrote
 * (docs\decisions\2026-12-15-vm-guest-backed-3d-executes.md).
 *
 * Commands gather in a stream here and go into the FIFO a batch at a time,
 * each batch ending in a fence. The host runs them on its own time; the
 * CPU waits for a fence only before it writes memory a command still names
 * or reads memory a command writes.
 *
 * The adapter has no 2D commands for frame buffer memory worth a trip to
 * the host, so copies are declined to the CPU. Fills of a render target or
 * a Z buffer are cleared on the host, where its content is
 * (d3d\d3d_svga.c).
 */
#include "ddhal_internal.h"
#include "velocity9x/svga3d_cmd.h"
#include "velocity9x/vm.h"
#include "d3d/d3d_svga.h"

static DWORD v9x_svga_inpd(WORD port);
#pragma aux v9x_svga_inpd = "in eax,dx" parm [dx] value [eax] \
    modify exact [eax];
static void v9x_svga_outpd(WORD port, DWORD value);
#pragma aux v9x_svga_outpd = "out dx,eax" parm [dx] [eax] modify exact [];

/* A batch, and the fence every batch ends in. A batch goes out when the
 * next command might not fit, and when someone waits. */
#define V9X_SVGA_STREAM_WORDS  4096ul
#define V9X_SVGA_FENCE_WORDS   2ul

/* Reads of BUSY, each a trip to the host, before it is given up. */
#define V9X_SVGA_WAIT_POLLS    4000000ul

/* Fault-trace tag: "SVGA". */
#define V9X_SVGA_FAULT_TAG     0x53564741ul

#define V9X_SVGA_PAGE          4096ul

/*
 * The block's first pages. The tables' entries are 16 bytes a MOB and 64 a
 * surface (svga3d_cmd.h, SVGAOTable*Entry), so 1024 of each; one page is
 * plenty for one context, and for 256 shaders. Then the context's MOB, whose
 * 32 KiB V9XSV3D used, the vertices and the shaders' programs.
 */
#define V9X_SVGA_PAGE_MOB      0ul
#define V9X_SVGA_PAGES_MOB     4ul
#define V9X_SVGA_PAGE_SURFACE  4ul
#define V9X_SVGA_PAGES_SURFACE 16ul
#define V9X_SVGA_PAGE_CONTEXT  20ul
#define V9X_SVGA_PAGE_SHADER   21ul
#define V9X_SVGA_PAGE_STATE    22ul
#define V9X_SVGA_PAGES_STATE   8ul
#define V9X_SVGA_PAGE_VERTICES 30ul

#define V9X_SVGA_SEGMENTS      8ul
#define V9X_SVGA_PAGE_PROGRAMS \
    (V9X_SVGA_PAGE_VERTICES + \
     V9X_SVGA_SEGMENTS * V9X_SVGA_SEGMENT_BYTES / V9X_SVGA_PAGE)

static DWORD v9x_svga_words[V9X_SVGA_STREAM_WORDS];
static struct v9x_svga3d_stream v9x_svga_pending;
/* The descriptor's count for which the tables stand, plus one; 0 before
 * the first. HAL statics are shared by every process, as the host's
 * objects are. */
static DWORD v9x_svga_up;
/* The value the next batch's fence will carry. */
static DWORD v9x_svga_fence_next;
static DWORD v9x_svga_vertex_at;
static DWORD v9x_svga_segment_fence[V9X_SVGA_SEGMENTS];

static int v9x_svga_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_VM_SVGA3D &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.ring_linear_base != 0ul &&
        v9x_hal->engine.ring_bytes >= V9X_VM_POOL_BYTES_MIN;
}

static volatile DWORD *v9x_svga_fifo(void)
{
    return (volatile DWORD *)v9x_hal->engine.control_linear_base;
}

static WORD v9x_svga_io(void)
{
    return (WORD)(v9x_hal->engine.gtt_linear_base & 0xfffful);
}

static DWORD v9x_svga_read(DWORD reg)
{
    v9x_svga_outpd(v9x_svga_io(), reg);
    return v9x_svga_inpd((WORD)(v9x_svga_io() + 1u));
}

static void v9x_svga_write(DWORD reg, DWORD value)
{
    v9x_svga_outpd(v9x_svga_io(), reg);
    v9x_svga_outpd((WORD)(v9x_svga_io() + 1u), value);
}

static DWORD v9x_svga_page(DWORD page)
{
    return v9x_hal->engine.reserve_offset / V9X_SVGA_PAGE + page;
}

static void v9x_svga_restart(void)
{
    v9x_svga3d_begin(&v9x_svga_pending, (v9x_u32 *)v9x_svga_words,
                     V9X_SVGA_STREAM_WORDS - V9X_SVGA_FENCE_WORDS);
}

/* The host gone: the descriptor is invalidated, so every later call finds
 * no engine and Lock's drain completes rather than waiting for ever. */
static int v9x_svga_give_up(DWORD where)
{
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_trace_flush_fault(V9X_SVGA_FAULT_TAG, where);
    }
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
    v9x_svga_up = 0ul;
    return 0;
}

/* Room for `bytes` at NEXT_CMD, asking the host to read on until there is.
 * 0 when the ring is not as the 16-bit driver left it, or never drains. */
static int v9x_svga_room(DWORD next, DWORD min, DWORD max, DWORD bytes)
{
    volatile DWORD *fifo = v9x_svga_fifo();
    DWORD polls = V9X_SVGA_WAIT_POLLS;

    if (min < V9X_VM_FIFO_PAGE_BYTES || max <= min ||
        max > v9x_hal->engine.mapped_aperture_bytes || next < min ||
        next >= max || bytes >= max - min) {
        return 0;
    }
    if (v9x_vm_fifo_room(next, fifo[V9X_SVGA_FIFO_STOP], min, max) >=
        bytes) {
        return 1;
    }
    v9x_svga_write(V9X_SVGA_REG_SYNC, 1ul);
    while (polls-- != 0ul) {
        (void)v9x_svga_read(V9X_SVGA_REG_BUSY);
        if (v9x_vm_fifo_room(next, fifo[V9X_SVGA_FIFO_STOP], min, max) >=
            bytes) {
            return 1;
        }
    }
    return 0;
}

/* The gathered commands and their fence into the FIFO, and the host told.
 * Nothing gathered is nothing to do. */
static int v9x_svga_submit(void)
{
    volatile DWORD *fifo = v9x_svga_fifo();
    DWORD min;
    DWORD max;
    DWORD next;
    DWORD index;

    if (v9x_svga_pending.count == 0ul) {
        return 1;
    }
    if (v9x_svga_pending.overflow != V9X_FALSE) {
        /* A command past what v9x_svga_stream was asked for: a bug, and
         * the rest of the batch would draw with half its state. */
        v9x_svga_restart();
        return v9x_svga_give_up(V9X_SVGA_STREAM_WORDS);
    }
    v9x_svga_pending.capacity = V9X_SVGA_STREAM_WORDS;
    v9x_svga3d_fence(&v9x_svga_pending, v9x_svga_fence_next);

    min = fifo[V9X_SVGA_FIFO_MIN];
    max = fifo[V9X_SVGA_FIFO_MAX];
    next = fifo[V9X_SVGA_FIFO_NEXT_CMD];
    if (!v9x_svga_room(next, min, max, v9x_svga_pending.count * 4ul)) {
        v9x_svga_restart();
        return v9x_svga_give_up(next);
    }
    for (index = 0ul; index < v9x_svga_pending.count; ++index) {
        fifo[next / 4ul] = v9x_svga_words[index];
        next = v9x_vm_fifo_advance(next, min, max);
    }
    fifo[V9X_SVGA_FIFO_NEXT_CMD] = next;
    v9x_svga_write(V9X_SVGA_REG_SYNC, 1ul);
    ++v9x_svga_fence_next;
    v9x_svga_restart();
    v9x_present_note_submission();
    return 1;
}

struct v9x_svga3d_stream *v9x_svga_stream(DWORD words)
{
    if (v9x_svga_pending.count + words > v9x_svga_pending.capacity) {
        (void)v9x_svga_submit();
    }
    return &v9x_svga_pending;
}

DWORD v9x_svga_fence(void)
{
    return v9x_svga_fence_next;
}

int v9x_svga_wait(DWORD fence)
{
    volatile DWORD *fifo = v9x_svga_fifo();
    DWORD polls = V9X_SVGA_WAIT_POLLS;

    if ((LONG)(fifo[V9X_SVGA_FIFO_FENCE] - fence) >= 0l) {
        return 1;
    }
    if ((LONG)(fence - v9x_svga_fence_next) >= 0l) {
        if (v9x_svga_pending.count == 0ul) {
            /* Nothing has been said since the last batch, so nothing is
             * waited for but that batch. */
            fence = v9x_svga_fence_next - 1ul;
        } else if (!v9x_svga_submit()) {
            return 0;
        }
    }
    while ((LONG)(fifo[V9X_SVGA_FIFO_FENCE] - fence) < 0l) {
        /* Reading BUSY has the host work through the FIFO; the batch's
         * submission wrote SYNC. */
        (void)v9x_svga_read(V9X_SVGA_REG_BUSY);
        if (--polls == 0ul) {
            return v9x_svga_give_up(fence);
        }
    }
    return 1;
}

BYTE *v9x_svga_vertices(DWORD bytes, DWORD *offset_out)
{
    DWORD segment = v9x_svga_vertex_at / V9X_SVGA_SEGMENT_BYTES;
    DWORD end = (segment + 1ul) * V9X_SVGA_SEGMENT_BYTES;

    if (v9x_svga_vertex_at + bytes > end) {
        /* This segment is the host's until the batch being gathered is
         * done; the next one, until its own last batch was. */
        v9x_svga_segment_fence[segment] = v9x_svga_fence_next;
        segment = (segment + 1ul) % V9X_SVGA_SEGMENTS;
        if (!v9x_svga_wait(v9x_svga_segment_fence[segment])) {
            return 0;
        }
        v9x_svga_vertex_at = segment * V9X_SVGA_SEGMENT_BYTES;
    }
    *offset_out = v9x_svga_vertex_at;
    v9x_svga_vertex_at += bytes;
    return (BYTE *)v9x_hal->engine.ring_linear_base +
           V9X_SVGA_PAGE_VERTICES * V9X_SVGA_PAGE + *offset_out;
}

/*
 * The object tables, the context and the vertex buffer, after a mode set
 * or on the first use since the DLL loaded. Whatever tables the host holds
 * are taken away first - the last program's, when this DLL was unloaded
 * between - and everything in them goes with them. The screen targets'
 * table is never set: VMware takes the visible screen away
 * (docs\decisions\2026-12-15-vm-3d-surfaces-live-in-ram.md).
 */
static int v9x_svga_bring_up(void)
{
    static const struct {
        DWORD page;
        DWORD pages;
    } tables[V9X_SVGA3D_OTABLE_COUNT] = {
        { V9X_SVGA_PAGE_MOB, V9X_SVGA_PAGES_MOB },
        { V9X_SVGA_PAGE_SURFACE, V9X_SVGA_PAGES_SURFACE },
        { V9X_SVGA_PAGE_CONTEXT, 1ul },
        { V9X_SVGA_PAGE_SHADER, 1ul }
    };
    struct v9x_svga3d_stream *stream;
    DWORD index;

    v9x_svga_restart();
    v9x_svga_fence_next = v9x_svga_fifo()[V9X_SVGA_FIFO_FENCE] + 1ul;
    v9x_svga_vertex_at = 0ul;
    for (index = 0ul; index < V9X_SVGA_SEGMENTS; ++index) {
        v9x_svga_segment_fence[index] = v9x_svga_fence_next - 1ul;
    }

    stream = &v9x_svga_pending;
    /* The MOB table last: the others' entries name MOBs. */
    for (index = V9X_SVGA3D_OTABLE_COUNT; index-- != 0ul;) {
        v9x_svga3d_set_otable(stream, index, 0ul, 0ul,
                              V9X_SVGA3D_MOBFMT_INVALID);
    }
    for (index = 0ul; index < V9X_SVGA3D_OTABLE_COUNT; ++index) {
        v9x_svga3d_set_otable(stream, index, v9x_svga_page(tables[index].page),
                              tables[index].pages * V9X_SVGA_PAGE,
                              tables[index].pages == 1ul
                                  ? V9X_SVGA3D_MOBFMT_PT_0
                                  : V9X_SVGA3D_MOBFMT_RANGE);
    }
    v9x_svga3d_define_mob(stream, V9X_SVGA_MOB_CONTEXT,
                          V9X_SVGA3D_MOBFMT_RANGE,
                          v9x_svga_page(V9X_SVGA_PAGE_STATE),
                          V9X_SVGA_PAGES_STATE * V9X_SVGA_PAGE);
    v9x_svga3d_define_gb_context(stream, V9X_SVGA_CID, V9X_SVGA_MOB_CONTEXT);
    v9x_svga3d_define_mob(stream, V9X_SVGA_SID_VERTICES,
                          V9X_SVGA3D_MOBFMT_RANGE,
                          v9x_svga_page(V9X_SVGA_PAGE_VERTICES),
                          V9X_SVGA_SEGMENTS * V9X_SVGA_SEGMENT_BYTES);
    v9x_svga3d_define_gb_surface(stream, V9X_SVGA_SID_VERTICES,
                                 V9X_SVGA3D_SURFACE_HINT_VERTEXBUFFER,
                                 V9X_SVGA3D_BUFFER,
                                 V9X_SVGA_SEGMENTS * V9X_SVGA_SEGMENT_BYTES,
                                 1ul);
    v9x_svga3d_bind_gb_surface(stream, V9X_SVGA_SID_VERTICES,
                               V9X_SVGA_SID_VERTICES);
    v9x_svga3d_define_mob(stream, V9X_SVGA_MOB_PROGRAMS,
                          V9X_SVGA3D_MOBFMT_RANGE,
                          v9x_svga_page(V9X_SVGA_PAGE_PROGRAMS),
                          V9X_SVGA_PROGRAM_PAGES * V9X_SVGA_PAGE);
    v9x_d3d_svga_reset(v9x_hal->engine.ring_bytes / V9X_SVGA_PAGE,
                       V9X_SVGA_PAGE_PROGRAMS + V9X_SVGA_PROGRAM_PAGES);
    return v9x_svga_submit();
}

int v9x_svga_validate(void)
{
    DWORD generation;

    if (!v9x_svga_ready()) {
        return 0;
    }
    generation = (v9x_hal->engine.gtt_linear_base >> 16) + 1ul;
    if (v9x_svga_up != generation) {
        if (!v9x_svga_bring_up()) {
            return 0;
        }
        v9x_svga_up = generation;
    }
    v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;
    return 1;
}

static int v9x_svga_validated(void)
{
    return v9x_svga_ready() &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul;
}

int v9x_svga_present(DWORD offset)
{
    return v9x_svga_validate() && v9x_d3d_svga_show(offset);
}

/* A Blt is the CPU's or a command in a stream: never a reason to wait. */
static int v9x_svga_can_blt(void)
{
    return v9x_svga_validate();
}

/*
 * Nothing the host does touches video memory by itself: it draws in guest
 * RAM, and d3d_svga.c copies a surface back when the CPU is about to use
 * it (cpu_access). So video memory is always idle.
 */
static int v9x_svga_wait_idle(int wait)
{
    (void)wait;
    return v9x_svga_validate();
}

static int v9x_svga_fill(V9X_DDHAL_BLTDATA *data, DWORD offset,
                         DWORD bytes_per_pixel, int wait)
{
    (void)offset;
    (void)bytes_per_pixel;
    (void)wait;
    if (data == 0 || !v9x_svga_validate()) {
        return V9X_BLT_DECLINED;
    }
    return v9x_d3d_svga_fill((V9X_DD_SURFACE_LCL *)data->lpDDDestSurface,
                             data->rDest, data->bltFX.dwFillColor, 0ul);
}

static int v9x_svga_fill_masked(V9X_DDHAL_BLTDATA *data, DWORD offset,
                                DWORD mask, int wait)
{
    (void)offset;
    (void)wait;
    if (data == 0 || mask == 0ul || !v9x_svga_validate()) {
        return V9X_BLT_DECLINED;
    }
    return v9x_d3d_svga_fill((V9X_DD_SURFACE_LCL *)data->lpDDDestSurface,
                             data->rDest, data->bltFX.dwFillColor, mask);
}

static int v9x_svga_copy(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                         DWORD destination_offset, DWORD bytes_per_pixel,
                         int wait)
{
    (void)data;
    (void)source_offset;
    (void)destination_offset;
    (void)bytes_per_pixel;
    (void)wait;
    return V9X_BLT_DECLINED;
}

const V9X_ENGINE32_OPS v9x_engine32_svga = {
    v9x_svga_ready,
    v9x_svga_validate,
    v9x_svga_validated,
    v9x_svga_can_blt,
    v9x_svga_wait_idle,
    v9x_svga_fill,
    v9x_svga_copy,
    0ul,                                /* surface_align */
    v9x_svga_fill_masked
};
