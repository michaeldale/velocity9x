/*
 * NVIDIA GeForce FX 5200 (NV34) 2D engine for V9XHAL.DLL: DirectDraw solid
 * fill and screen copy.
 *
 * Registers and instance memory through BAR0, which the 16-bit side had
 * the mini-VDD map (nv34_hw16.c; PRAMIN is BAR0 + 700000h). The push
 * buffer is the first 32 KiB of the reserve the row names below instance
 * memory (engine.reserve_offset), written through the framebuffer mapping;
 * its DMA object names the same video-memory offset. Everything written
 * comes from the host-tested builder, src\chipsets\nvidia\nv34\nv34_2d.c,
 * whose bring-up, fills and copies the Phase 4 probe ran on M-28DFMK,
 * exact at 8, 16 and 32 bpp
 * (docs\decisions\2026-12-06-nv34-2d-engine-writes.md).
 *
 * A VBE mode set leaves the channel, PGRAPH and instance memory as they
 * were (measured, the same record), so the bring-up runs once and again
 * only when a check of what it wrote fails: the first RAMHT word, the push
 * buffer's DMA object, PFIFO's RAMHT, channel and DMA-instance registers,
 * and PMC_ENABLE's engine bits. The surface format and pitch go with every
 * operation, so a depth or pitch change needs nothing more.
 *
 * Every operation waits for the engine to be idle first (GET at PUT, then
 * PGRAPH STATUS 0, nv_xaa.c NVSync), so the push buffer is never shared
 * with work in flight, and then writes at PUT as PFIFO holds it. The
 * 16-bit driver's GDI arm draws on the same channel the same way
 * (gdi_accel.c), so neither side keeps a position of its own; after each
 * kick the writer waits for PFIFO's PUT to show it, so the next idle test
 * means what it says, as gdi_accel.c's NV50 arm does. When the next
 * operation would not fit, a jump to offset 0 goes where it would have,
 * and PUT restarts past the eight zero dwords at the buffer's start
 * (nv_xaa.c NVDmaWait and its SKIPS).
 *
 * There is no recovery path: a timeout raises idle_timeouts, gives the
 * engine up for the mode and declines to the CPU, as eng_nv3.c does.
 */
#include "ddhal_internal.h"
#include "velocity9x/nv34_2d.h"
#include "velocity9x/nv34_3d.h"

/* PGRAPH's interrupt and FIFO-access registers (nouveau nv10_gr_intr,
 * nv20_gr_chan_fini). A trap holds the engine with GET at PUT and STATUS
 * 0, so the idle test reads the interrupt as well
 * (docs\decisions\2026-12-06-nv34-3d-setup-traps.md). */
#define V9X_NV34_PGRAPH_INTR   0x400100ul
#define V9X_NV34_PGRAPH_FIFO   0x400720ul

/* Where the HAL keeps nouveau's default PGRAPH context image for the 3D
 * engine: instance 13000h, above the bring-up's tables and objects (the
 * 3D probe's place, V9XN343D). */
#define V9X_NV34_CTX_INSTANCE  0x013000ul

/* Bounded busy-wait. The probe measured 5-16 status reads per small
 * operation; a full-screen fill is far longer, and this bound only has to
 * tell slow from stuck. */
#define V9X_NV34_WAIT_SPINS 0x00400000ul

/* BAR0 as the mini-VDD maps it, PRAMIN included. */
#define V9X_NV34_MMIO_BYTES 0x01000000ul

/* DirectDraw's surface alignment, so surfaces meet the builder's 64-byte
 * offset rule (nv34_2d.h). */
#define V9X_NV34_SURFACE_ALIGN 64ul

/* A kick shows in PFIFO's PUT at once on the GT218 (gdi_accel.c); this only
 * has to end. */
#define V9X_NV34_PUT_SPINS 0x00010000ul

/* The video memory size the bring-up named, for the hold check. V9XHAL's
 * statics are shared by every process, which is what an engine's state
 * is. */
static DWORD v9x_nv34_vram;

static int v9x_nv34_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_NV34 &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.mapped_aperture_bytes >= V9X_NV34_MMIO_BYTES &&
        v9x_hal->engine.reserve_offset != 0ul &&
        v9x_hal->fb.linear_base != 0ul;
}

static DWORD v9x_nv34_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_nv34_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

static volatile DWORD *v9x_nv34_push(void)
{
    return (volatile DWORD *)(v9x_hal->fb.linear_base +
                              v9x_hal->engine.reserve_offset);
}

/*
 * The card's memory: the bring-up's tile limits and whole-memory DMA
 * object name it. PFB 10020Ch (nouveau_reg.h NV10_PFB_FIFO_DATA, amount in
 * 31:20) read 08000000h, 128 MiB, on M-28DFMK; a reading below the mapped
 * window is not trusted.
 */
static DWORD v9x_nv34_vram_bytes(void)
{
    DWORD bytes = v9x_nv34_read32(0x10020cul) & 0xfff00000ul;

    if (bytes < v9x_hal->engine.reserve_offset + V9X_NV34_RESERVE_BYTES) {
        return 0ul;
    }
    return bytes;
}

/* The next free push dword: PFIFO's PUT. */
static DWORD v9x_nv34_put_now(void)
{
    return v9x_nv34_read32(V9X_NV34_CACHE1_DMA_PUT) / 4ul;
}

/* PUT, after the CPU's writes to the buffer have left the write-combining
 * buffers (the framebuffer mapping is write-combined), then a wait for
 * PFIFO's PUT to show it. */
static int v9x_nv34_kick(DWORD put)
{
    DWORD spins = V9X_NV34_PUT_SPINS;

    v9x_wc_drain();
    v9x_nv34_write32(V9X_NV34_USER_PUT, put * 4ul);
    while (v9x_nv34_read32(V9X_NV34_CACHE1_DMA_PUT) != put * 4ul) {
        if (spins-- == 0ul) {
            return 0;
        }
    }
    return 1;
}

/* The pusher has caught up with PUT, PGRAPH is idle, and no PGRAPH
 * interrupt (a trap) is pending. */
static int v9x_nv34_idle_now(void)
{
    return v9x_nv34_read32(V9X_NV34_USER_GET) ==
               v9x_nv34_read32(V9X_NV34_CACHE1_DMA_PUT) &&
           v9x_nv34_read32(V9X_NV34_PGRAPH_STATUS) == 0ul &&
           v9x_nv34_read32(V9X_NV34_PGRAPH_INTR) == 0ul;
}

static int v9x_nv34_spin_idle(void)
{
    DWORD spins = V9X_NV34_WAIT_SPINS;

    while (spins-- != 0ul) {
        if (v9x_nv34_idle_now()) {
            return 1;
        }
    }
    return 0;
}

static int v9x_nv34_bring_up(void)
{
    static struct v9x_nv34_setup setup;
    const struct v9x_nv34_step *step;
    volatile DWORD *push;
    DWORD vram;
    DWORD index;

    vram = v9x_nv34_vram_bytes();
    if (vram == 0ul ||
        v9x_nv34_build_setup(vram, v9x_hal->engine.reserve_offset,
                             &setup) != V9X_STATUS_OK) {
        return 0;
    }
    v9x_wc_drain();
    for (index = 0ul; index < setup.step_count; ++index) {
        step = &setup.steps[index];
        if (step->kind == V9X_NV34_STEP_WRITE) {
            v9x_nv34_write32(step->offset, step->value);
        } else if (step->kind == V9X_NV34_STEP_COPY) {
            v9x_nv34_write32(step->offset, v9x_nv34_read32(step->value));
        } else if (step->kind == V9X_NV34_STEP_MODIFY) {
            v9x_nv34_write32(step->offset,
                             (v9x_nv34_read32(step->offset) & step->value) |
                                 step->mask);
        } else {
            v9x_nv34_write32(V9X_NV34_PRAMIN + step->offset, step->value);
        }
    }

    /* The bring-up left DMA PUT and GET at 0; the opening runs from 0. */
    push = v9x_nv34_push();
    for (index = 0ul; index < setup.opening_count; ++index) {
        push[index] = setup.opening[index];
    }
    if (!v9x_nv34_kick(setup.opening_count) || !v9x_nv34_spin_idle()) {
        return 0;
    }
    v9x_nv34_vram = vram;
    return 1;
}

/* What the last bring-up wrote, still there. */
static int v9x_nv34_state_holds(void)
{
    return v9x_nv34_vram != 0ul &&
        v9x_nv34_read32(V9X_NV34_PRAMIN + V9X_NV34_RAMHT_INSTANCE) ==
            V9X_NV34_RAMHT_FIRST &&
        v9x_nv34_read32(V9X_NV34_PRAMIN + V9X_NV34_PUSH_DMA_INSTANCE) ==
            V9X_NV34_PUSH_DMA_CLASS &&
        v9x_nv34_read32(V9X_NV34_PRAMIN + V9X_NV34_PUSH_DMA_INSTANCE + 8ul) ==
            (v9x_hal->engine.reserve_offset | 2ul) &&
        v9x_nv34_read32(V9X_NV34_PFIFO_RAMHT) == V9X_NV34_RAMHT_VALUE &&
        v9x_nv34_read32(V9X_NV34_CACHE1_PUSH1) == V9X_NV34_PUSH1_VALUE &&
        v9x_nv34_read32(V9X_NV34_CACHE1_DMA_INST) ==
            V9X_NV34_DMA_INST_VALUE &&
        (v9x_nv34_read32(V9X_NV34_PMC_ENABLE) & V9X_NV34_ENABLE_ENGINES) ==
            V9X_NV34_ENABLE_ENGINES;
}

static int v9x_nv34_validate(void)
{
    if (!v9x_nv34_ready()) {
        return 0;
    }
    if ((v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul &&
        v9x_nv34_state_holds()) {
        return 1;
    }
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_STATUS_VALIDATED;
    if (!v9x_nv34_bring_up()) {
        if (v9x_hal->engine.idle_timeouts++ == 0ul) {
            v9x_trace_flush_fault(0x4e333442ul, V9X_NV34_PGRAPH_STATUS);
        }
        v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
        return 0;
    }
    ++v9x_hal->engine.reset_count;
    v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;
    return 1;
}

static int v9x_nv34_validated(void)
{
    return v9x_nv34_ready() &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul;
}

/* A real timeout gives the engine up for the rest of the mode, as
 * eng_sis6326.c explains. */
static int v9x_nv34_wait_idle(int wait)
{
    if (!v9x_nv34_validate()) {
        return 0;
    }
    if (!(wait && v9x_fault_injected())) {
        if (v9x_nv34_idle_now()) {
            return 1;
        }
        if (!wait) {
            return 0;
        }
        if (v9x_nv34_spin_idle()) {
            return 1;
        }
        if (v9x_hal->engine.idle_timeouts++ == 0ul) {
            v9x_trace_flush_fault(0x4e333449ul, V9X_NV34_PGRAPH_STATUS);
        }
        v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
        return 0;
    }
    ++v9x_hal->engine.idle_timeouts;
    v9x_trace_flush_fault(0x4e333449ul, V9X_NV34_PGRAPH_STATUS);
    return 0;
}

/*
 * One operation into the push buffer and PUT. The engine is idle here
 * (every caller waited), so GET is at PUT. If the words and a jump would
 * not fit, the jump goes at PUT, PUT moves past the skips, and the engine
 * runs the jump and the zero words before this operation's: wait for that
 * too, so the buffer is again wholly free.
 */
static int v9x_nv34_emit_words(const unsigned long *words, DWORD count)
{
    volatile DWORD *push = v9x_nv34_push();
    DWORD put = v9x_nv34_put_now();
    DWORD index;

    /* The source or destination may hold CPU writes still in the
     * write-combining buffers: GDI's, or a surface just unlocked. */
    v9x_wc_drain();
    if (put < V9X_NV34_PUSH_SKIPS || put >= V9X_NV34_PUSH_DWORDS) {
        /* Not a PUT either side writes: the channel is not the one the
         * bring-up left. */
        v9x_hal->engine.flags &= ~V9X_DD_ENGINE_STATUS_VALIDATED;
        return 0;
    }
    if (put + count + 1ul >= V9X_NV34_PUSH_DWORDS) {
        push[put] = V9X_NV34_PUSH_JUMP_0;
        if (!v9x_nv34_kick(V9X_NV34_PUSH_SKIPS) || !v9x_nv34_spin_idle()) {
            if (v9x_hal->engine.idle_timeouts++ == 0ul) {
                v9x_trace_flush_fault(0x4e33344aul, V9X_NV34_USER_GET);
            }
            v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
            return 0;
        }
        put = V9X_NV34_PUSH_SKIPS;
    }
    for (index = 0ul; index < count; ++index) {
        push[put + index] = words[index];
    }
    if (!v9x_nv34_kick(put + count)) {
        if (v9x_hal->engine.idle_timeouts++ == 0ul) {
            v9x_trace_flush_fault(0x4e333450ul, V9X_NV34_CACHE1_DMA_PUT);
        }
        v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

static int v9x_nv34_emit(const struct v9x_nv34_op *op)
{
    return v9x_nv34_emit_words(op->words, op->count);
}

/*
 * The 3D side (docs\plans\nvidia-nv34-3d.md, Phase 4), what V9XN343D did
 * before its draws on M-28DFMK (docs\decisions\2026-12-06-nv34-3d-setup-
 * traps.md, -phase3.md): the 3D object (class 0697h) and a class-3Dh DMA
 * object over all of video memory in instance memory, RAMHT slots 8 and 9
 * for them, nouveau's default PGRAPH context image loaded (without it
 * every 3D setup method trapped), then the 2D opening again, which the
 * load replaced. Once per bring-up (engine.reset_count), on the first 3D
 * batch, with the engine idle; the 2D path is unchanged until then.
 */
static DWORD v9x_nv34_3d_generation;

static int v9x_nv34_3d_prepare(void)
{
    static struct v9x_nv34_setup setup;
    DWORD offset;
    DWORD fifo;
    DWORD spins;
    DWORD slot;

    if (v9x_nv34_build_setup(v9x_nv34_vram, v9x_hal->engine.reserve_offset,
                             &setup) != V9X_STATUS_OK) {
        return 0;
    }
    v9x_nv34_write32(V9X_NV34_PRAMIN + V9X_NV34_3D_INSTANCE,
                     V9X_NV34_3D_CLASS);
    for (offset = 4ul; offset < 16ul; offset += 4ul) {
        v9x_nv34_write32(V9X_NV34_PRAMIN + V9X_NV34_3D_INSTANCE + offset,
                         0ul);
    }
    v9x_nv34_write32(V9X_NV34_PRAMIN + V9X_NV34_3D_DMA_INSTANCE,
                     V9X_NV34_3D_DMA_WORD0);
    v9x_nv34_write32(V9X_NV34_PRAMIN + V9X_NV34_3D_DMA_INSTANCE + 4ul,
                     v9x_nv34_vram - 1ul);
    v9x_nv34_write32(V9X_NV34_PRAMIN + V9X_NV34_3D_DMA_INSTANCE + 8ul,
                     V9X_NV34_3D_DMA_WORD2);
    v9x_nv34_write32(V9X_NV34_PRAMIN + V9X_NV34_3D_DMA_INSTANCE + 12ul,
                     V9X_NV34_3D_DMA_WORD2);
    slot = V9X_NV34_PRAMIN + V9X_NV34_RAMHT_INSTANCE +
           V9X_NV34_3D_RAMHT_SLOT * 8ul;
    v9x_nv34_write32(slot, V9X_NV34_3D_HANDLE);
    v9x_nv34_write32(slot + 4ul, V9X_NV34_3D_CONTEXT);
    v9x_nv34_write32(slot + 8ul, V9X_NV34_3D_VRAM_HANDLE);
    v9x_nv34_write32(slot + 12ul, V9X_NV34_3D_VRAM_CONTEXT);
    for (offset = 0ul; offset < V9X_NV34_3D_CONTEXT_BYTES; offset += 4ul) {
        v9x_nv34_write32(V9X_NV34_PRAMIN + V9X_NV34_CTX_INSTANCE + offset,
                         v9x_nv34_3d_context_value(offset));
    }

    /* The load, as nouveau's nv20_gr_chan_fini transfers a context:
     * PGRAPH's FIFO access off, the pointer, the transfer, STATUS 0,
     * access back. */
    if (!v9x_nv34_spin_idle()) {
        return 0;
    }
    fifo = v9x_nv34_read32(V9X_NV34_PGRAPH_FIFO);
    v9x_nv34_write32(V9X_NV34_PGRAPH_FIFO, fifo & ~1ul);
    v9x_nv34_write32(V9X_NV34_3D_CTX_POINTER, V9X_NV34_CTX_INSTANCE >> 4);
    v9x_nv34_write32(V9X_NV34_3D_CTX_XFER, V9X_NV34_3D_CTX_XFER_LOAD);
    spins = V9X_NV34_WAIT_SPINS;
    while (v9x_nv34_read32(V9X_NV34_PGRAPH_STATUS) != 0ul) {
        if (spins-- == 0ul) {
            v9x_nv34_write32(V9X_NV34_PGRAPH_FIFO, fifo);
            return 0;
        }
    }
    v9x_nv34_write32(V9X_NV34_PGRAPH_FIFO, fifo);

    /* The opening's binds and 2D defaults, past its skips. */
    if (!v9x_nv34_emit_words(setup.opening + V9X_NV34_PUSH_SKIPS,
                             setup.opening_count - V9X_NV34_PUSH_SKIPS)) {
        return 0;
    }
    return v9x_nv34_spin_idle();
}

int v9x_nv34_3d_begin(void)
{
    if (!v9x_nv34_wait_idle(1)) {
        return 0;
    }
    if (v9x_nv34_3d_generation != v9x_hal->engine.reset_count + 1ul) {
        if (!v9x_nv34_3d_prepare()) {
            if (v9x_hal->engine.idle_timeouts++ == 0ul) {
                v9x_trace_flush_fault(0x4e333443ul, V9X_NV34_PGRAPH_INTR);
            }
            v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
            return 0;
        }
        v9x_nv34_3d_generation = v9x_hal->engine.reset_count + 1ul;
    }
    return 1;
}

int v9x_nv34_3d_submit(const unsigned long *words, DWORD count)
{
    if (words == 0 || count == 0ul ||
        count + 1ul >= V9X_NV34_PUSH_DWORDS - V9X_NV34_PUSH_SKIPS) {
        return 0;
    }
    return v9x_nv34_emit_words(words, count);
}

int v9x_nv34_3d_finish(void)
{
    return v9x_nv34_wait_idle(1);
}

static int v9x_nv34_fill(V9X_DDHAL_BLTDATA *data, DWORD offset,
                         DWORD bytes_per_pixel, int wait)
{
    struct v9x_nv34_fill fill;
    struct v9x_nv34_op op;

    if (!v9x_nv34_validate() || data == 0 || data->lpDDDestSurface == 0 ||
        data->lpDDDestSurface->lpGbl == 0 ||
        data->lpDDDestSurface->lpGbl->lPitch <= 0l ||
        data->rDest[2] <= data->rDest[0] ||
        data->rDest[3] <= data->rDest[1] ||
        data->rDest[0] < 0l || data->rDest[1] < 0l) {
        return V9X_BLT_DECLINED;
    }
    fill.limit_bytes = v9x_hal->fb.vram_bytes;
    fill.target_offset = offset;
    fill.pitch_bytes = (DWORD)data->lpDDDestSurface->lpGbl->lPitch;
    fill.bytes_per_pixel = bytes_per_pixel;
    fill.left = (DWORD)data->rDest[0];
    fill.top = (DWORD)data->rDest[1];
    fill.width = (DWORD)(data->rDest[2] - data->rDest[0]);
    fill.height = (DWORD)(data->rDest[3] - data->rDest[1]);
    fill.color = data->bltFX.dwFillColor;
    if (v9x_nv34_build_fill(&fill, &op) != V9X_STATUS_OK) {
        return V9X_BLT_DECLINED;
    }
    if (!v9x_nv34_wait_idle(wait)) {
        return V9X_BLT_BUSY;
    }
    if (!v9x_nv34_emit(&op)) {
        return V9X_BLT_BUSY;
    }
    return V9X_BLT_DONE;
}

static int v9x_nv34_copy(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                         DWORD destination_offset, DWORD bytes_per_pixel,
                         int wait)
{
    struct v9x_nv34_copy copy;
    struct v9x_nv34_op op;

    if (!v9x_nv34_validate() || data == 0 ||
        data->lpDDSrcSurface == 0 || data->lpDDSrcSurface->lpGbl == 0 ||
        data->lpDDDestSurface == 0 || data->lpDDDestSurface->lpGbl == 0 ||
        data->lpDDSrcSurface->lpGbl->lPitch <= 0l ||
        data->lpDDDestSurface->lpGbl->lPitch <= 0l ||
        data->rSrc[2] <= data->rSrc[0] || data->rSrc[3] <= data->rSrc[1] ||
        data->rSrc[0] < 0l || data->rSrc[1] < 0l ||
        data->rDest[0] < 0l || data->rDest[1] < 0l) {
        return V9X_BLT_DECLINED;
    }
    copy.limit_bytes = v9x_hal->fb.vram_bytes;
    copy.source_offset = source_offset;
    copy.source_pitch_bytes = (DWORD)data->lpDDSrcSurface->lpGbl->lPitch;
    copy.destination_offset = destination_offset;
    copy.destination_pitch_bytes =
        (DWORD)data->lpDDDestSurface->lpGbl->lPitch;
    copy.bytes_per_pixel = bytes_per_pixel;
    copy.source_left = (DWORD)data->rSrc[0];
    copy.source_top = (DWORD)data->rSrc[1];
    copy.destination_left = (DWORD)data->rDest[0];
    copy.destination_top = (DWORD)data->rDest[1];
    copy.width = (DWORD)(data->rSrc[2] - data->rSrc[0]);
    copy.height = (DWORD)(data->rSrc[3] - data->rSrc[1]);
    if (v9x_nv34_build_copy(&copy, &op) != V9X_STATUS_OK) {
        return V9X_BLT_DECLINED;
    }
    if (!v9x_nv34_wait_idle(wait)) {
        return V9X_BLT_BUSY;
    }
    if (!v9x_nv34_emit(&op)) {
        return V9X_BLT_BUSY;
    }
    return V9X_BLT_DONE;
}

/* CANBLT is the non-blocking idle poll, as on the Trio. */
static int v9x_nv34_can_blt(void)
{
    return v9x_nv34_wait_idle(0);
}

/*
 * The display start, for page flips: PCRTC 600800h, a byte offset into
 * video memory, which is how NV4 and later move the scanout (Linux
 * riva_hw.c SetStartAddress for every chip after NV3; xf86-video-nv
 * NVAdjustFrame). The probe read 0 there with the desktop at offset 0
 * (docs\decisions\2026-12-06-nv34-register-probe.md). The drawing engine
 * is not involved, so this holds at every depth.
 *
 * Written with the core's default timing, at the start of the vertical
 * blank the VGA status port reports, as on the S3 parts. Whether NV34
 * latches the start there or applies it at once is not measured on this
 * card; under the second a flip can tear.
 */
#define V9X_NV34_PCRTC_START 0x600800ul

int v9x_nv34_scanout_active(void)
{
    if (v9x_hal == 0 ||
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) == 0ul ||
        v9x_hal->engine.engine_type != V9X_DD_ENGINE_TYPE_NV34 ||
        v9x_hal->engine.control_linear_base == 0ul) {
        return 0;
    }
    return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_FLIP) != 0ul;
}

int v9x_nv34_set_display_start(DWORD byte_offset)
{
    if ((v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        (byte_offset & 3ul) != 0ul ||
        byte_offset >= v9x_hal->fb.vram_bytes) {
        return 0;
    }
    v9x_nv34_write32(V9X_NV34_PCRTC_START, byte_offset);
    return 1;
}

const V9X_ENGINE32_OPS v9x_engine32_nv34 = {
    v9x_nv34_ready,
    v9x_nv34_validate,
    v9x_nv34_validated,
    v9x_nv34_can_blt,
    v9x_nv34_wait_idle,
    v9x_nv34_fill,
    v9x_nv34_copy,
    V9X_NV34_SURFACE_ALIGN,
    0                       /* fill_masked: the CPU serves masked fills */
};
