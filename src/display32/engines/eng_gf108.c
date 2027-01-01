/*
 * NVIDIA GF108 (GeForce GT 630) for V9XHAL.DLL: DirectDraw's fills and
 * copies inside video memory, through the graphics engine's class 902Dh, and
 * the channel Direct3D draws through (d3d\d3d_gf108.c).
 *
 * Registers through BAR0, which the 16-bit side had the mini-VDD map
 * (gf108_hw16.c). The engine's two microcontrollers run nouveau's microcode
 * (gf108_gr_fw.c; its licence is in NOTICES.TXT), and one host channel feeds
 * it. The channel's structures, the engine's buffers and its drawing state
 * lie in the last 2 MiB of the 64 MiB of BAR1 the driver maps (gf108_fb.h);
 * the start-up and the words come from the host-tested builders in
 * gf108_chan.c, gf108_gr.c and gf108_2d.c. The sequences are V9XGFCH.EXE
 * /2d's, which ran on M-WR8B90 with every compared byte right
 * (docs\decisions\2026-12-31-gf108-graphics-engine.md, and for this module
 * 2026-12-31-gf108-driver-2d.md).
 *
 * What the measurements fix here:
 *
 * - This engine and not the copy engine, which was used first: it is about
 *   three times as fast, and its fills beat the CPU's as long as they are
 *   drawn in 32-bit pixels: it counts pixels, not bytes
 *   (v9x_gf108_2d_widen).
 * - The page table maps the 64 MiB to themselves with 4 KiB pages, so a
 *   surface's address is its offset. Large pages would show the same memory
 *   in another order.
 * - There is no doorbell: the host unit watches the CPU's writes of GP_PUT
 *   through BAR1.
 * - Each operation ends with the host waiting for the engine and writing the
 *   operation's number at one address; waiting is reading that address.
 * - Surfaces written have to start on 128 bytes and have a pitch of whole
 *   128s. DirectDraw is asked for that (surface_align), but a screen's pitch
 *   is the BIOS's, 800 at 800x600x8: those rectangles go in passes
 *   (v9x_gf108_2d_passes).
 * - The class does an overlapping copy itself when both sides are one
 *   surface it takes whole. In passes it could not, so such a copy goes
 *   through scratch memory in bands (v9x_ga102_band).
 *
 * Direct3D's draws go into the same ring and are counted by the same
 * numbers. What a draw reads lies in the region's stream, a ring of its own
 * (ga102_d3d.h); its tiled surfaces lie past the 64 MiB, where the page
 * table maps memory by kind and the CPU does not reach. Changing between the
 * classes of the one engine is the engine's to wait for.
 *
 * A wait that runs out, or an error the engine stops with, raises
 * idle_timeouts, writes V9XGF108.TXT, switches the engine off, gives it up
 * for the session and declines to the CPU.
 */
#include "ddhal_internal.h"
#include "velocity9x/gf108_chan.h"
#include "velocity9x/gf108_gr.h"
#include "velocity9x/gf108_fb.h"
#include "velocity9x/gf108_clk.h"
#include "velocity9x/gf108_d3d.h"
#include "velocity9x/diagpaths.h"

/* BAR0 as the mini-VDD maps it. */
#define V9X_GF108_MMIO_BYTES     0x01000000ul

#define V9X_GF108_PMC_BOOT_0     0x000000ul
#define V9X_GF108_BOOT_MASK      0x1ff00000ul
#define V9X_GF108_BOOT_GF108     0x0c100000ul
/* The card's interrupts, masked at the top; nothing here answers one. */
#define V9X_GF108_PMC_INTR_EN    0x000140ul
#define V9X_GF108_PTIMER         0x009400ul
#define V9X_GF108_RESET_READS    100ul
/* The CPU's writes through BAR1 made visible to the engine. */
#define V9X_GF108_BAR_FLUSH      0x070000ul
#define V9X_GF108_BAR_FLUSH_BUSY 0x00000002ul

#define V9X_GF108_CHANNEL_ID     1ul

/* Host units, 2000h apart (fifo/gf100.c gf100_runq_init); one on this card,
 * three at most on the chips nouveau's code serves. */
#define V9X_GF108_PBDMA(unit)    (0x040000ul + (unit) * 0x2000ul)
#define V9X_GF108_PBDMA_MAX      3ul
#define V9X_GF108_PBDMA_INTR     0x108ul
#define V9X_GF108_PBDMA_13C      0x13cul
#define V9X_GF108_PBDMA_13C_OFF  0x10000100ul

/* The graphics engine: errors, and whether it takes methods. An error
 * clears the latter until it is acknowledged, and so does a reset. */
#define V9X_GF108_GR_INTR        0x400100ul
#define V9X_GF108_GR_TRAP        0x400108ul
#define V9X_GF108_GR_ACCESS      0x400500ul
#define V9X_GF108_GR_ACCESS_ON   0x00010001ul
/* FECS's command register, 409504h, is never read: that makes FECS deaf. */
#define V9X_GF108_GR_UNITS \
    (V9X_GF108_PMC_FFB | V9X_GF108_PMC_GRAPH)

/* Method slots: fewer than the ring's 512 entries, so no more operations
 * than slots are ever queued. */
#define V9X_GF108_SLOT_BYTES     256ul
#define V9X_GF108_SLOTS          (V9X_GF108_PUSH_BYTES / V9X_GF108_SLOT_BYTES)
#define V9X_GF108_QUEUE_MAX      200ul
#define V9X_GF108_WORDS          (V9X_GF108_SLOT_BYTES / 4ul)

/* So the sums over a surface cannot wrap. */
#define V9X_GF108_PITCH_MAX      0x0000ff00ul
#define V9X_GF108_LINES_MAX      0x00001ffful

/*
 * Bounded waits, in reads across the bus, each about 1.3 us here. The idle
 * wait counts reads since the last operation finished: the longest there
 * is, 62 MiB at 3 GB/s, is about 0.02 s.
 */
#define V9X_GF108_IDLE_SPINS     2000000ul
#define V9X_GF108_REG_SPINS      200000ul

/* Fault codes for the trace: 'GFBU' bring-up, 'GFID' idle. */
#define V9X_GF108_FAULT_BRING_UP 0x47464255ul
#define V9X_GF108_FAULT_IDLE     0x47464944ul

#define V9X_GF108_FAULT_PATH     V9X_DIAG_PATH("V9XGF108.TXT")

/* The start's own check: one line copied beside itself in the scratch. */
#define V9X_GF108_CHECK_WORDS    64ul
#define V9X_GF108_CHECK_PATTERN  0x5ac3a500ul

/* V9XHAL's statics are shared by every process, which is what an engine's
 * state is. The first two: the engine was switched on and has not been
 * switched off, and it passed its check. */
static DWORD v9x_gf108_started;
static DWORD v9x_gf108_up;
/* A failure: no engine until the DLL is loaded afresh. */
static DWORD v9x_gf108_given_up;
static DWORD v9x_gf108_put;
static DWORD v9x_gf108_serial;
/* Something was put on the channel since the last wait for all of it. While
 * nothing was, no question about the engine is asked across the bus: the
 * CPU draws most of what this card shows, and three looks at the state for
 * each fill and lock cost it about 50 us apiece on M-WR8B90. */
static DWORD v9x_gf108_queued;
static DWORD v9x_gf108_units;
/* Why the last bring-up failed, for the fault file: 1 the chip or its
 * state, 2 the structures, 3 graphics, 4 the host unit, 5 the page table,
 * 6 the first drawing state, 7 the channel, 8 the check. */
static DWORD v9x_gf108_stage;
/* Whether the card has the memory Direct3D's surfaces are to lie in: 0 not
 * asked yet, 1 it has, 2 it has not. */
static DWORD v9x_gf108_roomy;
/* What Direct3D's draws are written to, and the last number seen done. */
static struct v9x_ga102_stream v9x_gf108_stream;
static DWORD v9x_gf108_done;
static struct v9x_gf108_gr v9x_gf108_gr_state;
static v9x_u32 v9x_gf108_structs[V9X_GF108_STRUCT_WORDS];

/* tools\diag\gf108_engine_test.c puts a model of the card here instead. */
#ifndef V9X_GF108_REGISTER_ACCESS
static DWORD v9x_gf108_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_gf108_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}
#endif

static int v9x_gf108_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_GF100 &&
        (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_SCREEN_COPY) !=
            0ul &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.mapped_aperture_bytes >= V9X_GF108_MMIO_BYTES &&
        v9x_hal->engine.reserve_offset == V9X_GF108_REGION_START &&
        v9x_hal->fb.linear_base != 0ul;
}

/* The region, where the framebuffer mapping shows it. */
static volatile DWORD *v9x_gf108_region(DWORD byte_offset)
{
    return (volatile DWORD *)(v9x_hal->fb.linear_base +
                              V9X_GF108_REGION_START + byte_offset);
}

static int v9x_gf108_wait(DWORD offset, DWORD mask, DWORD value)
{
    DWORD spins = V9X_GF108_REG_SPINS;

    while ((v9x_gf108_read32(offset) & mask) != value) {
        if (spins-- == 0ul) {
            return 0;
        }
    }
    return 1;
}

static void v9x_gf108_switch(DWORD bits, DWORD on)
{
    v9x_gf108_write32(V9X_GF108_PMC_ENABLE,
                      (v9x_gf108_read32(V9X_GF108_PMC_ENABLE) & ~bits) | on);
    (void)v9x_gf108_read32(V9X_GF108_PMC_ENABLE);
}

/* Off and on again, and the time nouveau's own reads would take. */
static void v9x_gf108_reset_unit(DWORD bit)
{
    DWORD reads;

    v9x_gf108_switch(bit, 0ul);
    v9x_gf108_switch(bit, bit);
    for (reads = 0ul; reads < V9X_GF108_RESET_READS; ++reads) {
        (void)v9x_gf108_read32(V9X_GF108_PTIMER);
    }
}

/* How many operations the engine has not finished. */
static DWORD v9x_gf108_pending(void)
{
    return v9x_gf108_serial - *v9x_gf108_region(V9X_GF108_SEMAPHORE);
}

static int v9x_gf108_wait_pending(DWORD limit)
{
    DWORD spins = V9X_GF108_IDLE_SPINS;
    DWORD last = v9x_gf108_pending();
    DWORD now = last;

    while (now > limit) {
        if (now != last) {
            last = now;
            spins = V9X_GF108_IDLE_SPINS;
        } else if (spins-- == 0ul) {
            return 0;
        }
        now = v9x_gf108_pending();
    }
    return 1;
}

/*
 * One ring entry for method words already at address, which end by writing
 * serial + 1 at the semaphore. The caller has made sure the ring has room.
 * The words, the entry and any surface the CPU just wrote sit in
 * write-combining buffers, so they are pushed out before GP_PUT, whose write
 * is what the host acts on.
 */
static void v9x_gf108_ring(DWORD address, DWORD count)
{
    volatile DWORD *ring = v9x_gf108_region(V9X_GF108_GPFIFO +
                                            v9x_gf108_put * 8ul);
    v9x_u32 entry[2];

    v9x_gf108_gp_entry(address, count, entry);
    ring[0] = entry[0];
    ring[1] = entry[1];
    v9x_wc_drain();
    (void)ring[1];
    v9x_gf108_put = (v9x_gf108_put + 1ul) % V9X_GF108_GPFIFO_ENTRIES;
    ++v9x_gf108_serial;
    v9x_gf108_queued = 1ul;
    *v9x_gf108_region(V9X_GF108_USERD +
                      V9X_GF108_CHANNEL_ID * V9X_GF108_USERD_PAGE +
                      V9X_GF108_USERD_GP_PUT) = v9x_gf108_put;
    v9x_wc_drain();
}

static void v9x_gf108_submit(const v9x_u32 *words, DWORD count)
{
    DWORD slot = V9X_GF108_PUSH + (v9x_gf108_put % V9X_GF108_SLOTS) *
                 V9X_GF108_SLOT_BYTES;
    volatile DWORD *target = v9x_gf108_region(slot);
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        target[index] = words[index];
    }
    v9x_gf108_ring(V9X_GF108_REGION_START + slot, count);
}

/*
 * The probe's v9x_stop_channel: the channel off and preempted, an empty
 * runlist, unbound; then the host unit and graphics as the BIOS left
 * them. 0 when the host did not let go in time; both are switched off all
 * the same, so nothing can write to memory afterwards.
 */
static int v9x_gf108_stop(void)
{
    int stopped;

    v9x_gf108_up = 0ul;
    v9x_gf108_started = 0ul;
    v9x_gf108_write32(V9X_GF108_CHAN_CONTROL(V9X_GF108_CHANNEL_ID),
                      V9X_GF108_CHAN_STOP);
    v9x_gf108_write32(V9X_GF108_PREEMPT, V9X_GF108_CHANNEL_ID);
    stopped = v9x_gf108_wait(V9X_GF108_PREEMPT, V9X_GF108_PREEMPT_PENDING,
                             0ul);
    v9x_gf108_write32(V9X_GF108_RL_COUNT, V9X_GF108_RL_COUNT_BASE);
    if (!v9x_gf108_wait(V9X_GF108_RL_STATUS, V9X_GF108_RL_PENDING, 0ul)) {
        stopped = 0;
    }
    v9x_gf108_write32(V9X_GF108_CHAN_INST(V9X_GF108_CHANNEL_ID), 0ul);
    v9x_gf108_write32(V9X_GF108_FIFO_CONTROL, 0ul);
    v9x_gf108_write32(V9X_GF108_USERD_BASE, 0ul);
    v9x_gf108_write32(V9X_GF108_PBDMA_ENABLE, 0ul);
    v9x_gf108_reset_unit(V9X_GF108_PMC_FIFO);
    v9x_gf108_switch(V9X_GF108_GR_UNITS, 0ul);
    return stopped;
}

/* gf108_gr.c's way to the card. */
static v9x_u32 v9x_gf108_card_read(v9x_u32 offset)
{
    return v9x_gf108_read32(offset);
}

static void v9x_gf108_card_write(v9x_u32 offset, v9x_u32 value)
{
    v9x_gf108_write32(offset, value);
}

static v9x_u16 v9x_gf108_card_wait(v9x_u32 offset, v9x_u32 mask,
                                   v9x_u32 value)
{
    return v9x_gf108_wait(offset, mask, value) ? V9X_TRUE : V9X_FALSE;
}

static void v9x_gf108_card_pause(void)
{
    DWORD reads;

    for (reads = 0ul; reads < V9X_GF108_RESET_READS; ++reads) {
        (void)v9x_gf108_read32(V9X_GF108_PTIMER);
    }
}

static const struct v9x_gf108_card v9x_gf108_card = {
    v9x_gf108_card_read,
    v9x_gf108_card_write,
    v9x_gf108_card_wait,
    v9x_gf108_card_pause,
    0
};

static const struct v9x_gf108_gr_buffers v9x_gf108_buffers = {
    V9X_GF108_REGION_START + V9X_GF108_REGION_PAGEPOOL,
    V9X_GF108_REGION_START + V9X_GF108_REGION_BUNDLE,
    V9X_GF108_REGION_START + V9X_GF108_REGION_ATTRIBUTE,
    V9X_GF108_REGION_START + V9X_GF108_REGION_FAULT_WRITE,
    V9X_GF108_REGION_START + V9X_GF108_REGION_FAULT_READ
};

typedef char v9x_gf108_buffers_fit[
    V9X_GF108_REGION_ATTRIBUTE + V9X_GF108_ATTRIBUTE_BYTES <=
        V9X_GF108_REGION_PAGEPOOL &&
    V9X_GF108_REGION_PAGEPOOL + V9X_GF108_PAGEPOOL_BYTES <=
        V9X_GF108_REGION_BUNDLE &&
    V9X_GF108_REGION_BUNDLE + V9X_GF108_BUNDLE_BYTES <=
        V9X_GF108_REGION_LIST &&
    V9X_GF108_REGION_SCRATCH + V9X_GF108_SCRATCH_BYTES <=
        V9X_GF108_REGION_BYTES &&
    V9X_GF108_2D_MAX_WORDS <= V9X_GF108_WORDS ? 1 : -1];

/* Graphics from off to its microcontrollers running. */
static int v9x_gf108_start_engine(void)
{
    v9x_gf108_switch(V9X_GF108_PMC_FFB, V9X_GF108_PMC_FFB);
    v9x_gf108_reset_unit(V9X_GF108_PMC_GRAPH);
    return v9x_gf108_gr_units(&v9x_gf108_card, &v9x_gf108_gr_state) == 0 &&
        v9x_gf108_gr_start(&v9x_gf108_card, &v9x_gf108_gr_state,
                           &v9x_gf108_buffers) == 0 &&
        v9x_gf108_gr_state.context_bytes >= 0x1000ul &&
        v9x_gf108_gr_state.context_bytes <= V9X_GF108_STATE_BYTES;
}

/*
 * The first drawing state, saved where the channel will load it from: with
 * one channel no copy of it is needed. Its head names the buffers. FECS
 * walks the page directory for this, so the table is flushed before it.
 */
static int v9x_gf108_start_state(void)
{
    volatile DWORD *state = v9x_gf108_region(V9X_GF108_REGION_STATE);
    volatile DWORD *target = v9x_gf108_region(V9X_GF108_REGION_LIST);
    v9x_u32 list[V9X_GF108_BUFFER_PAIRS * 2ul];
    v9x_u32 head[2];
    DWORD pairs;
    DWORD index;

    if (v9x_gf108_gr_first_context(&v9x_gf108_card, &v9x_gf108_gr_state,
                                   &v9x_gf108_buffers,
                                   V9X_GF108_REGION_START +
                                   V9X_GF108_INST) != 0) {
        return 0;
    }
    pairs = v9x_gf108_gr_buffer_list(&v9x_gf108_gr_state,
                                     &v9x_gf108_buffers, list);
    for (index = 0ul; index < pairs * 2ul; ++index) {
        target[index] = list[index];
    }
    v9x_gf108_gr_context_head(head, V9X_GF108_REGION_START +
                                    V9X_GF108_REGION_LIST, pairs);
    state[0] = head[0];
    state[1] = head[1];
    v9x_wc_drain();
    v9x_gf108_write32(V9X_GF108_BAR_FLUSH, 1ul);
    return v9x_gf108_wait(V9X_GF108_BAR_FLUSH, V9X_GF108_BAR_FLUSH_BUSY,
                          0ul);
}

/* The host unit from a reset, without its interrupt enables: the probe's
 * v9x_stage_fifo. */
static int v9x_gf108_start_host(void)
{
    /* gf100_fifo_init_pbdmas, for a chip with all three units. */
    static const DWORD assignment[] = {
        ~1ul, ~2ul, ~2ul, ~2ul, ~4ul, ~2ul
    };
    DWORD unit;

    v9x_gf108_reset_unit(V9X_GF108_PMC_FIFO);
    v9x_gf108_write32(V9X_GF108_PBDMA_ENABLE, 0xfffffffful);
    v9x_gf108_units = v9x_gf108_read32(V9X_GF108_PBDMA_ENABLE);
    if (v9x_gf108_units == 0ul ||
        v9x_gf108_units >= (1ul << V9X_GF108_PBDMA_MAX)) {
        return 0;
    }
    v9x_gf108_write32(V9X_GF108_PBDMA_ENABLE, v9x_gf108_units);
    v9x_gf108_write32(V9X_GF108_FIFO_PBDMAS, v9x_gf108_units);
    if (v9x_gf108_units == 7ul) {
        for (unit = 0ul; unit < 6ul; ++unit) {
            v9x_gf108_write32(V9X_GF108_FIFO_ASSIGN + unit * 4ul,
                              assignment[unit]);
        }
    }
    v9x_gf108_write32(V9X_GF108_FIFO_2A04,
                      v9x_gf108_read32(V9X_GF108_FIFO_2A04) |
                      V9X_GF108_FIFO_2A04_VALUE);
    for (unit = 0ul; unit < V9X_GF108_PBDMA_MAX; ++unit) {
        if ((v9x_gf108_units & (1ul << unit)) != 0ul) {
            v9x_gf108_write32(V9X_GF108_PBDMA(unit) + V9X_GF108_PBDMA_13C,
                              v9x_gf108_read32(V9X_GF108_PBDMA(unit) +
                                               V9X_GF108_PBDMA_13C) &
                              ~V9X_GF108_PBDMA_13C_OFF);
            v9x_gf108_write32(V9X_GF108_PBDMA(unit) + V9X_GF108_PBDMA_INTR,
                              0xfffffffful);
        }
    }
    v9x_gf108_write32(V9X_GF108_FIFO_CONTROL, 1ul);
    v9x_gf108_write32(V9X_GF108_USERD_BASE, V9X_GF108_USERD_BASE_ON |
                      ((V9X_GF108_REGION_START + V9X_GF108_USERD) >> 12));
    v9x_gf108_write32(V9X_GF108_FIFO_INTR, 0xfffffffful);
    return 1;
}

/* Direct3D's memory past the 64 MiB: a place in the engine's space, the
 * video memory of the same number, and the kind of its pages. */
static const struct {
    DWORD start;
    DWORD bytes;
    DWORD kind;
} v9x_gf108_tiled[] = {
    { V9X_GF108_VM_POOL, V9X_GF108_VM_POOL_BYTES, V9X_GF108_KIND_COLOUR },
    { V9X_GF108_VM_ZETA16, V9X_GF108_VM_SLOTS * V9X_GF108_VM_ZETA16_BYTES,
      V9X_GF108_KIND_Z16 },
    { V9X_GF108_VM_VERTEX_CACHE, V9X_GF108_VM_VERTEX_CACHE_BYTES, 0ul },
    { V9X_GF108_VM_COLOUR, V9X_GF108_VM_SLOTS * V9X_GF108_VM_SLOT_BYTES,
      V9X_GF108_KIND_COLOUR },
    { V9X_GF108_VM_ZETA, V9X_GF108_VM_SLOTS * V9X_GF108_VM_SLOT_BYTES,
      V9X_GF108_KIND_S8Z24 }
};

/* The page tables past the first, each for 64 MiB. */
#define V9X_GF108_TABLES \
    (V9X_GF108_VM_END / V9X_GF108_TABLE_REACH - 1ul)

typedef char v9x_gf108_3d_fits[
    V9X_GF108_VM_POOL == V9X_GF108_MAP_BYTES &&
    V9X_GF108_VM_POOL + V9X_GF108_VM_POOL_BYTES <= V9X_GF108_VM_ZETA16 &&
    V9X_GF108_VM_ZETA16 + V9X_GF108_VM_SLOTS * V9X_GF108_VM_ZETA16_BYTES <=
        V9X_GF108_VM_VERTEX_CACHE &&
    V9X_GF108_VM_VERTEX_CACHE + V9X_GF108_VM_VERTEX_CACHE_BYTES <=
        V9X_GF108_VM_COLOUR &&
    V9X_GF108_VM_COLOUR + V9X_GF108_VM_SLOTS * V9X_GF108_VM_SLOT_BYTES <=
        V9X_GF108_VM_ZETA &&
    V9X_GF108_VM_ZETA + V9X_GF108_VM_SLOTS * V9X_GF108_VM_SLOT_BYTES <=
        V9X_GF108_VM_END &&
    V9X_GF108_REGION_SCRATCH + V9X_GF108_SCRATCH_BYTES <=
        V9X_GF108_REGION_STREAM &&
    V9X_GF108_REGION_STREAM + V9X_GA102_STREAM_BYTES <=
        V9X_GF108_REGION_CODE &&
    V9X_GF108_REGION_CODE + V9X_GF108_CODE_BYTES <=
        V9X_GF108_REGION_TABLES &&
    V9X_GF108_REGION_TABLES + V9X_GF108_TABLES * V9X_GF108_TABLE_BYTES <=
        V9X_GF108_REGION_REPORTS &&
    V9X_GF108_REGION_REPORTS + V9X_GA102_3D_REPORTS_BYTES <=
        V9X_GF108_REGION_BYTES ? 1 : -1];

/* What the end of the card's memory is left for: its BIOS keeps PRAMIN in
 * the last MiB (docs\decisions\2026-12-27-gf108-register-probe.md). */
#define V9X_GF108_TOP_BYTES      0x01000000ul

static int v9x_gf108_has_room(void)
{
    DWORD bytes;

    if (v9x_gf108_roomy == 0ul) {
        bytes = v9x_gf108_vram_bytes(v9x_gf108_read32(V9X_GF108_PART0_MIB),
                                     v9x_gf108_read32(V9X_GF108_PART1_MIB));
        v9x_gf108_roomy = bytes >= V9X_GF108_VM_END + V9X_GF108_TOP_BYTES ?
                          1ul : 2ul;
    }
    return v9x_gf108_roomy == 1ul;
}

/* The tables for that memory. An address in none of the pieces faults. */
static void v9x_gf108_write_tables(void)
{
    volatile DWORD *target = v9x_gf108_region(V9X_GF108_REGION_TABLES);
    v9x_u32 entry[2];
    DWORD piece = 0ul;
    DWORD at;
    DWORD index = 0ul;

    for (at = V9X_GF108_MAP_BYTES; at < V9X_GF108_VM_END;
         at += V9X_GF108_PAGE_BYTES) {
        while (piece + 1ul < sizeof(v9x_gf108_tiled) /
                             sizeof(v9x_gf108_tiled[0]) &&
               at >= v9x_gf108_tiled[piece + 1ul].start) {
            ++piece;
        }
        entry[0] = 0ul;
        entry[1] = 0ul;
        if (at - v9x_gf108_tiled[piece].start <
            v9x_gf108_tiled[piece].bytes) {
            v9x_gf108_pages(at, 1ul, entry);
            entry[1] |= V9X_GF108_PTE_KIND(v9x_gf108_tiled[piece].kind);
        }
        target[index] = entry[0];
        target[index + 1ul] = entry[1];
        index += 2ul;
    }
}

/* The structures, the page table over all 64 MiB and what Direct3D has past
 * them, clear USERD pages and clear buffers. */
static int v9x_gf108_write_region(void)
{
    volatile DWORD *target = v9x_gf108_region(0ul);
    v9x_u32 entry[2];
    DWORD index;

    if (v9x_gf108_chan_build(V9X_GF108_REGION_START, V9X_GF108_CHANNEL_ID,
                             v9x_gf108_structs, V9X_GF108_STRUCT_WORDS) !=
        V9X_STATUS_OK) {
        return 0;
    }
    v9x_gf108_gr_instance(v9x_gf108_structs, V9X_GF108_REGION_START +
                                             V9X_GF108_REGION_STATE);
    if (v9x_gf108_has_room()) {
        for (index = 0ul; index < V9X_GF108_TABLES; ++index) {
            v9x_gf108_chan_table(v9x_gf108_structs,
                                 (index + 1ul) * V9X_GF108_TABLE_REACH,
                                 V9X_GF108_REGION_START +
                                 V9X_GF108_REGION_TABLES +
                                 index * V9X_GF108_TABLE_BYTES);
        }
        v9x_gf108_write_tables();
    }
    for (index = 0ul; index < V9X_GF108_STRUCT_WORDS; ++index) {
        target[index] = v9x_gf108_structs[index];
    }
    target = v9x_gf108_region(V9X_GF108_USERD);
    for (index = 0ul; index < V9X_GF108_USERD_BYTES / 4ul; ++index) {
        target[index] = 0ul;
    }
    target = v9x_gf108_region(V9X_GF108_SPT);
    for (index = 0ul; index < V9X_GF108_TABLE_PAGES; ++index) {
        v9x_gf108_pages(index * V9X_GF108_PAGE_BYTES, 1ul, entry);
        target[index * 2ul] = entry[0];
        target[index * 2ul + 1ul] = entry[1];
    }
    target = v9x_gf108_region(V9X_GF108_REGION_FAULT_WRITE);
    for (index = 0ul; index < (V9X_GF108_REGION_SCRATCH -
                               V9X_GF108_REGION_FAULT_WRITE) / 4ul;
         ++index) {
        target[index] = 0ul;
    }
    v9x_wc_drain();
    return 1;
}

static int v9x_gf108_flush_tables(void)
{
    v9x_gf108_write32(V9X_GF108_BAR_FLUSH, 1ul);
    if (!v9x_gf108_wait(V9X_GF108_BAR_FLUSH, V9X_GF108_BAR_FLUSH_BUSY,
                        0ul)) {
        return 0;
    }
    v9x_gf108_write32(V9X_GF108_MMU_FLUSH_PDB,
                      (V9X_GF108_REGION_START + V9X_GF108_PGD) >> 8);
    v9x_gf108_write32(V9X_GF108_MMU_FLUSH_GO, V9X_GF108_MMU_FLUSH_ALL);
    if (!v9x_gf108_wait(V9X_GF108_MMU_CONTROL, V9X_GF108_MMU_FLUSH_SENT,
                        V9X_GF108_MMU_FLUSH_SENT)) {
        return 0;
    }
    return 1;
}

/* The channel bound and started, and the runlist: the probe's
 * v9x_channel_start. nouveau's start word leaves the engine to the class,
 * which is graphics here. */
static int v9x_gf108_start_channel(void)
{
    v9x_gf108_write32(V9X_GF108_CHAN_INST(V9X_GF108_CHANNEL_ID),
                      V9X_GF108_CHAN_BOUND |
                      ((V9X_GF108_REGION_START + V9X_GF108_INST) >> 12));
    v9x_gf108_write32(V9X_GF108_CHAN_CONTROL(V9X_GF108_CHANNEL_ID),
                      V9X_GF108_CHAN_START_NONE);
    v9x_gf108_write32(V9X_GF108_RL_ADDRESS,
                      (V9X_GF108_REGION_START + V9X_GF108_RUNLIST) >> 12);
    v9x_gf108_write32(V9X_GF108_RL_COUNT, V9X_GF108_RL_COUNT_BASE |
                                          V9X_GF108_RUNLIST_COUNT);
    if (!v9x_gf108_wait(V9X_GF108_RL_STATUS, V9X_GF108_RL_PENDING, 0ul)) {
        return 0;
    }
    v9x_gf108_write32(V9X_GF108_RL_INTR, 0x10000000ul);
    v9x_gf108_write32(V9X_GF108_FIFO_INTR, 0x40000000ul);
    return 1;
}

/* An operation's words and its number, and off they go. */
static void v9x_gf108_send(v9x_u32 *words, DWORD count)
{
    count += v9x_gf108_push_idle_release(words + count,
                                         V9X_GF108_REGION_START +
                                         V9X_GF108_SEMAPHORE,
                                         v9x_gf108_serial + 1ul);
    v9x_gf108_submit(words, count);
}

/*
 * The first work on a new channel: the 2D class set up, a line of different
 * words copied beside itself and the line after it filled. A channel that
 * finishes but does not draw right is as useless as one that never
 * finishes, and the CPU can still draw everything.
 */
static int v9x_gf108_check(void)
{
    volatile DWORD *line = v9x_gf108_region(V9X_GF108_REGION_SCRATCH);
    struct v9x_gf108_blt blt;
    v9x_u32 words[V9X_GF108_WORDS];
    DWORD index;

    for (index = 0ul; index < V9X_GF108_CHECK_WORDS; ++index) {
        line[index] = V9X_GF108_CHECK_PATTERN + index;
        line[V9X_GF108_CHECK_WORDS + index] = 0ul;
        line[2ul * V9X_GF108_CHECK_WORDS + index] = 0ul;
    }
    blt.source = V9X_GF108_REGION_START + V9X_GF108_REGION_SCRATCH;
    blt.source_pitch = V9X_GF108_CHECK_WORDS * 4ul;
    blt.dest = blt.source + V9X_GF108_CHECK_WORDS * 4ul;
    blt.dest_pitch = V9X_GF108_CHECK_WORDS * 4ul;
    blt.width = V9X_GF108_CHECK_WORDS;
    blt.height = 1ul;
    blt.bytes_per_pixel = 4ul;
    blt.colour = V9X_GF108_CHECK_PATTERN;
    v9x_gf108_send(words, v9x_gf108_push_2d_setup(words));
    v9x_gf108_send(words, v9x_gf108_push_2d_pass(words, &blt, V9X_TRUE, 1ul,
                                                 0ul));
    blt.dest += V9X_GF108_CHECK_WORDS * 4ul;
    v9x_gf108_send(words, v9x_gf108_push_2d_pass(words, &blt, V9X_FALSE, 1ul,
                                                 0ul));
    if (!v9x_gf108_wait_pending(0ul)) {
        return 0;
    }
    for (index = 0ul; index < V9X_GF108_CHECK_WORDS; ++index) {
        if (line[V9X_GF108_CHECK_WORDS + index] !=
                V9X_GF108_CHECK_PATTERN + index ||
            line[2ul * V9X_GF108_CHECK_WORDS + index] !=
                V9X_GF108_CHECK_PATTERN) {
            return 0;
        }
    }
    return 1;
}

/*
 * The graphics clock from the BIOS's middle level to its top one
 * (gf108_clk.h; docs\decisions\2026-12-31-gf108-clocks-filters-and-1440x900.md).
 * Run while graphics is off, before the engine is first started. Whatever
 * the plan does not recognise leaves the clock where it was.
 *
 * nouveau waits for nothing between the voltage and the clock. Here the
 * voltage gets a few milliseconds.
 */
#define V9X_GF108_CLK_SETTLE_READS 4000ul

/* Asked once for each load of this DLL: the outcome does not change. */
static DWORD v9x_gf108_clock_asked;
/* Where in BAR0 the BIOS image is, for the reader below. */
static DWORD v9x_gf108_rom_base;

static v9x_u8 v9x_gf108_rom_byte(v9x_u32 at)
{
    return (v9x_u8)(v9x_gf108_read32(v9x_gf108_rom_base + (at & ~3ul)) >>
                    ((at & 3ul) * 8ul));
}

static void v9x_gf108_read_clock(struct v9x_gf108_clk_regs *regs)
{
    regs->straps = v9x_gf108_read32(V9X_GF108_CLK_STRAPS);
    regs->ref0_ctrl = v9x_gf108_read32(V9X_GF108_CLK_REF0_CTRL);
    regs->ref0_coef = v9x_gf108_read32(V9X_GF108_CLK_REF0_COEF);
    regs->ref1_ctrl = v9x_gf108_read32(V9X_GF108_CLK_REF1_CTRL);
    regs->ref1_coef = v9x_gf108_read32(V9X_GF108_CLK_REF1_COEF);
    regs->select = v9x_gf108_read32(V9X_GF108_CLK_SELECT);
    regs->source = v9x_gf108_read32(V9X_GF108_CLK_SOURCE);
    regs->divider = v9x_gf108_read32(V9X_GF108_CLK_DIVIDER);
    regs->output = v9x_gf108_read32(V9X_GF108_CLK_OUTPUT);
    regs->mem_source = v9x_gf108_read32(V9X_GF108_CLK_MEM_SOURCE);
    regs->mem_divider = v9x_gf108_read32(V9X_GF108_CLK_MEM_DIVIDER);
    regs->mem_select = v9x_gf108_read32(V9X_GF108_CLK_MEM_SELECT);
    regs->gpio_0_7 = v9x_gf108_read32(V9X_GF108_CLK_GPIO_0_7);
}

static void v9x_gf108_fault_line(HANDLE file, const char *key, DWORD value);

static void v9x_gf108_clock_text(HANDLE file, const char *text)
{
    DWORD length = 0ul;
    DWORD written;

    while (text[length] != '\0') {
        ++length;
    }
    (void)WriteFile(file, text, length, &written, 0);
}

static void v9x_gf108_clock_number(HANDLE file, const char *key, DWORD value)
{
    char digits[12];
    char text[16];
    DWORD count = 0ul;
    DWORD at = 0ul;

    v9x_gf108_clock_text(file, key);
    do {
        digits[count++] = (char)('0' + (value % 10ul));
        value /= 10ul;
    } while (value != 0ul && count < sizeof(digits));
    while (count != 0ul) {
        text[at++] = digits[--count];
    }
    text[at++] = '\r';
    text[at++] = '\n';
    text[at] = '\0';
    v9x_gf108_clock_text(file, text);
}

/* V9XN5CLK.INI, which the settings page and V9XTRACE read for the 9500 GT:
 * the same section and keys, core half the shaders' clock as this chip has
 * it. */
static void v9x_gf108_write_clock(const char *result,
                                  const struct v9x_gf108_clk_regs *before,
                                  const struct v9x_gf108_clk_level *level)
{
    struct v9x_gf108_clk_regs regs;
    struct v9x_gf108_clk_khz was;
    struct v9x_gf108_clk_khz now;
    HANDLE file;

    v9x_gf108_read_clock(&regs);
    v9x_gf108_clk_read(before, &was);
    v9x_gf108_clk_read(&regs, &now);
    CreateDirectoryA(V9X_DIAG_DIR, 0);
    file = CreateFileA(V9X_DIAG_NV50_CLOCK_INI, GENERIC_WRITE, 0, 0,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_gf108_clock_text(file, "[Nv50Clock]\r\nChip=gf108\r\nResult=");
    v9x_gf108_clock_text(file, result);
    v9x_gf108_clock_text(file, "\r\n");
    v9x_gf108_clock_number(file, "CoreKHzBefore=", was.shader / 2ul);
    v9x_gf108_clock_number(file, "ShaderKHzBefore=", was.shader);
    v9x_gf108_clock_number(file, "CoreKHz=", now.shader / 2ul);
    v9x_gf108_clock_number(file, "ShaderKHz=", now.shader);
    v9x_gf108_clock_number(file, "MemoryKHz=", now.memory);
    v9x_gf108_clock_number(file, "PerfShaderKHz=", level->shader_khz);
    v9x_gf108_clock_number(file, "PerfMemoryKHz=", level->memory_khz);
    v9x_gf108_clock_number(file, "PerfMicrovolts=", level->microvolts);
    v9x_gf108_clock_number(file, "MicrovoltsBefore=",
                           v9x_gf108_clk_voltage(level, before->gpio_0_7));
    v9x_gf108_clock_number(file, "Microvolts=",
                           v9x_gf108_clk_voltage(level, regs.gpio_0_7));
    v9x_gf108_clock_number(file, "TemperatureC=",
                           v9x_gf108_read32(V9X_GF108_CLK_TEMPERATURE) &
                           0xfful);
    v9x_gf108_fault_line(file, "GpioBefore", before->gpio_0_7);
    v9x_gf108_fault_line(file, "Gpio", regs.gpio_0_7);
    v9x_gf108_fault_line(file, "DividerBefore", before->divider);
    v9x_gf108_fault_line(file, "Divider", regs.divider);
    CloseHandle(file);
}

static void v9x_gf108_raise_clock(void)
{
    static const char *const results[] = {
        "raised", "already", "no-level", "kept-state", "kept-voltage",
        "kept-target"
    };
    struct v9x_gf108_clk_regs before;
    struct v9x_gf108_clk_level level;
    struct v9x_gf108_clk_op ops[V9X_GF108_CLK_OPS_MAX];
    const char *result;
    v9x_u32 at;
    v9x_u32 count;
    v9x_u32 code;
    v9x_u32 index;
    DWORD reads;

    if (v9x_gf108_clock_asked != 0ul) {
        return;
    }
    v9x_gf108_clock_asked = 1ul;
    v9x_gf108_read_clock(&before);
    if (v9x_gf108_clk_rom_at(v9x_gf108_read32(V9X_GF108_CLK_ROM_PLACE),
                             v9x_gf108_read32(V9X_GF108_CLK_PRAMIN_AT),
                             &at) == V9X_TRUE) {
        v9x_gf108_rom_base = V9X_GF108_CLK_PRAMIN + at;
        v9x_gf108_clk_read_level(v9x_gf108_rom_byte, &level);
    } else {
        level.found = 0ul;
        level.shader_khz = 0ul;
        level.memory_khz = 0ul;
        level.microvolts = 0ul;
        level.lines = 0ul;
    }
    code = v9x_gf108_clk_plan(&before, &level, ops, &count);
    result = results[code];
    for (index = 0ul; index < count; ++index) {
        v9x_gf108_write32(ops[index].offset, ops[index].value);
        (void)v9x_gf108_read32(ops[index].offset);
        if (ops[index].settle == 0ul) {
            continue;
        }
        for (reads = 0ul; reads < V9X_GF108_CLK_SETTLE_READS; ++reads) {
            (void)v9x_gf108_read32(V9X_GF108_PTIMER);
        }
        /* The clock follows only a voltage that reads back as asked for. */
        if (v9x_gf108_clk_voltage(&level, v9x_gf108_read32(
                V9X_GF108_CLK_GPIO_0_7)) < level.microvolts) {
            v9x_gf108_write32(V9X_GF108_CLK_GPIO_0_7, before.gpio_0_7);
            result = "kept-voltage-refused";
            break;
        }
    }
    v9x_gf108_write_clock(result, &before, &level);
}

static int v9x_gf108_bring_up(void)
{
    v9x_gf108_up = 0ul;
    v9x_gf108_stage = 1ul;
    /* What the probe's VxD insisted on: this chip, its interrupts masked,
     * BAR1 without a page table, 64 KiB large pages. */
    if ((v9x_gf108_read32(V9X_GF108_PMC_BOOT_0) & V9X_GF108_BOOT_MASK) !=
            V9X_GF108_BOOT_GF108 ||
        v9x_gf108_read32(V9X_GF108_PMC_INTR_EN) != 0ul ||
        (v9x_gf108_read32(V9X_GF108_BAR1_TABLE) &
         V9X_GF108_BAR1_TABLE_ON) != 0ul ||
        (v9x_gf108_read32(V9X_GF108_MMU_CONTROL) &
         V9X_GF108_MMU_LARGE_64K) == 0ul) {
        return 0;
    }
    /* A channel left by an earlier load of this DLL still names the region
     * about to be written. */
    if ((v9x_gf108_read32(V9X_GF108_CHAN_INST(V9X_GF108_CHANNEL_ID)) &
         0x80000000ul) != 0ul && !v9x_gf108_stop()) {
        return 0;
    }

    v9x_gf108_put = 0ul;
    v9x_gf108_serial = 0ul;
    v9x_gf108_done = 0ul;
    v9x_ga102_stream_reset(&v9x_gf108_stream, 0ul);
    v9x_gf108_queued = 0ul;
    v9x_gf108_started = 1ul;
    v9x_gf108_stage = 2ul;
    if (!v9x_gf108_write_region()) {
        return 0;
    }
    v9x_gf108_stage = 3ul;
    v9x_gf108_switch(V9X_GF108_GR_UNITS, 0ul);
    v9x_gf108_raise_clock();
    if (!v9x_gf108_start_engine()) {
        return 0;
    }
    v9x_gf108_stage = 4ul;
    if (!v9x_gf108_start_host()) {
        return 0;
    }
    v9x_gf108_stage = 5ul;
    if (!v9x_gf108_flush_tables()) {
        return 0;
    }
    v9x_gf108_stage = 6ul;
    if (!v9x_gf108_start_state()) {
        return 0;
    }
    v9x_gf108_stage = 7ul;
    if (!v9x_gf108_start_channel()) {
        return 0;
    }
    v9x_gf108_stage = 8ul;
    if (!v9x_gf108_check()) {
        return 0;
    }
    v9x_gf108_stage = 0ul;
    v9x_gf108_queued = 0ul;
    v9x_gf108_up = 1ul;
    return 1;
}

/*
 * Neither unit was reset since the channel was started: a reset empties the
 * host unit's runlist address and closes graphics to methods. A unit that
 * is off answers BADFxxxxh, which is neither.
 */
static int v9x_gf108_units_hold(void)
{
    return v9x_gf108_read32(V9X_GF108_RL_ADDRESS) ==
               (V9X_GF108_REGION_START + V9X_GF108_RUNLIST) >> 12 &&
           v9x_gf108_read32(V9X_GF108_GR_ACCESS) == V9X_GF108_GR_ACCESS_ON;
}

/* Graphics is on and has stopped itself with an error: something it was
 * sent is wrong, and would be again. */
static int v9x_gf108_refused(void)
{
    return (v9x_gf108_read32(V9X_GF108_PMC_ENABLE) &
            V9X_GF108_PMC_GRAPH) != 0ul &&
        (v9x_gf108_read32(V9X_GF108_GR_INTR) |
         v9x_gf108_read32(V9X_GF108_GR_TRAP)) != 0ul;
}

/*
 * The channel this DLL started is still there: both units are on and as
 * they were left, the binding is ours, and three words of the region are as
 * built. Asked after every Enable. A mode set or a DOS box is the BIOS's to
 * run, and what it resets is not known.
 */
static int v9x_gf108_state_holds(void)
{
    DWORD units = V9X_GF108_GR_UNITS | V9X_GF108_PMC_FIFO;

    return v9x_gf108_up != 0ul &&
        (v9x_gf108_read32(V9X_GF108_PMC_ENABLE) & units) == units &&
        v9x_gf108_units_hold() &&
        (v9x_gf108_read32(V9X_GF108_CHAN_INST(V9X_GF108_CHANNEL_ID)) &
         0x8ffffffful) ==
            (0x80000000ul |
             ((V9X_GF108_REGION_START + V9X_GF108_INST) >> 12)) &&
        *v9x_gf108_region(V9X_GF108_PGD + 4ul) ==
            v9x_gf108_structs[V9X_GF108_PGD / 4ul + 1ul] &&
        *v9x_gf108_region(V9X_GF108_RUNLIST + 4ul) ==
            v9x_gf108_structs[V9X_GF108_RUNLIST / 4ul + 1ul] &&
        *v9x_gf108_region(V9X_GF108_SPT) == 1ul;
}

static void v9x_gf108_fault_line(HANDLE file, const char *key, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[48];
    DWORD at = 0ul;
    DWORD index;
    DWORD written;

    while (key[at] != '\0' && at < 32ul) {
        text[at] = key[at];
        ++at;
    }
    text[at++] = '=';
    for (index = 0ul; index < 8ul; ++index) {
        text[at++] = digits[(value >> ((7ul - index) * 4ul)) & 0xful];
    }
    text[at++] = '\r';
    text[at++] = '\n';
    (void)WriteFile(file, text, at, &written, 0);
}

/* The engine's state at the first give-up, the registers V9XGFCH.EXE
 * reports. Graphics' own are read only while it is on: a unit that
 * is off answers with an error the card keeps. */
static void v9x_gf108_write_fault(DWORD code)
{
    static const struct {
        const char *key;
        DWORD reg;
    } regs[] = {
        { "Boot0", V9X_GF108_PMC_BOOT_0 },
        { "Enable", V9X_GF108_PMC_ENABLE },
        { "InterruptEnable", V9X_GF108_PMC_INTR_EN },
        { "Bar1Table", V9X_GF108_BAR1_TABLE },
        { "MmuControl", V9X_GF108_MMU_CONTROL },
        { "FifoIntr", V9X_GF108_FIFO_INTR },
        { "FifoControl", V9X_GF108_FIFO_CONTROL },
        { "UserdBase", V9X_GF108_USERD_BASE },
        { "RunlistAddress", V9X_GF108_RL_ADDRESS },
        { "RunlistStatus", V9X_GF108_RL_STATUS },
        { "SchedError", 0x00254cul },
        { "FaultUnits", 0x00259cul },
        { "GraphStatus", 0x002640ul },
        { "FaultHostLow", 0x002874ul },
        { "FaultHostType", 0x00287cul },
        { "FaultGraphLow", 0x002804ul },
        { "FaultGraphType", 0x00280cul },
        { "ChannelInst", V9X_GF108_CHAN_INST(V9X_GF108_CHANNEL_ID) },
        { "ChannelControl", V9X_GF108_CHAN_CONTROL(V9X_GF108_CHANNEL_ID) },
        { "HostIntr", V9X_GF108_PBDMA(0ul) + V9X_GF108_PBDMA_INTR },
        { "HostChannel", V9X_GF108_PBDMA(0ul) + 0x120ul },
        { "GraphIntr", V9X_GF108_GR_INTR },
        { "GraphTrap", V9X_GF108_GR_TRAP },
        { "GraphError", 0x400110ul },
        { "GraphAccess", V9X_GF108_GR_ACCESS },
        { "GraphBusy", 0x40060cul },
        { "GraphStatus1", 0x400700ul },
        { "GraphMethod", 0x400704ul },
        { "GraphData", 0x400708ul },
        { "FecsSignals", 0x409400ul },
        { "FecsDone", 0x409800ul },
        { "FecsStateBytes", 0x409804ul },
        { "FecsError", 0x409814ul },
        { "FecsWait", 0x409818ul },
        { "FecsTrace", 0x40981cul },
        { "FecsChannel", 0x409b00ul },
        { "FecsNext", 0x409b04ul },
        { "ClusterTrace", 0x50281cul }
    };
    HANDLE file;
    DWORD graph_on;
    DWORD index;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    file = v9x_debug_file(V9X_GF108_FAULT_PATH, FILE_SHARE_READ,
                          CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_gf108_fault_line(file, "Code", code);
    v9x_gf108_fault_line(file, "Stage", v9x_gf108_stage);
    v9x_gf108_fault_line(file, "Serial", v9x_gf108_serial);
    v9x_gf108_fault_line(file, "Put", v9x_gf108_put);
    v9x_gf108_fault_line(file, "HostUnits", v9x_gf108_units);
    v9x_gf108_fault_line(file, "Semaphore",
                         *v9x_gf108_region(V9X_GF108_SEMAPHORE));
    v9x_gf108_fault_line(file, "GpGet",
                         *v9x_gf108_region(V9X_GF108_USERD +
                                           V9X_GF108_CHANNEL_ID *
                                           V9X_GF108_USERD_PAGE +
                                           V9X_GF108_USERD_GP_GET));
    graph_on = v9x_gf108_read32(V9X_GF108_PMC_ENABLE) & V9X_GF108_PMC_GRAPH;
    for (index = 0ul; index < sizeof(regs) / sizeof(regs[0]); ++index) {
        if (regs[index].reg < 0x400000ul || graph_on != 0ul) {
            v9x_gf108_fault_line(file, regs[index].key,
                                 v9x_gf108_read32(regs[index].reg));
        }
    }
    CloseHandle(file);
}

/* The CPU draws from here on, so the engine must not finish something over
 * it later: what this DLL started is switched off too. Not otherwise: a
 * bring-up refused by the chip's identity must write nothing to it. Flips
 * need no engine, so the descriptor stays valid for them, unlike the other
 * engines'; the core asks v9x_gf108_offered. */
static void v9x_gf108_give_up(DWORD code)
{
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_gf108_write_fault(code);
        v9x_trace_flush_fault(code, V9X_GF108_FIFO_CONTROL);
    }
    if (v9x_gf108_started != 0ul) {
        (void)v9x_gf108_stop();
    }
    v9x_gf108_given_up = 1ul;
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_STATUS_VALIDATED;
}

/* For v9x_engine32: whether this card has an engine at all. */
int v9x_gf108_offered(void)
{
    return v9x_gf108_given_up == 0ul && v9x_gf108_ready();
}

int v9x_gf108_failed(void)
{
    return v9x_gf108_given_up != 0ul;
}

/* A channel from nothing, or the engine given up. */
static int v9x_gf108_restart(void)
{
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_STATUS_VALIDATED;
    if (!v9x_gf108_bring_up()) {
        v9x_gf108_give_up(V9X_GF108_FAULT_BRING_UP);
        return 0;
    }
    ++v9x_hal->engine.reset_count;
    v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;
    return 1;
}

static int v9x_gf108_validate(void)
{
    if (!v9x_gf108_offered()) {
        return 0;
    }
    if (v9x_gf108_up != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul) {
        return 1;
    }
    /* An Enable clears the validated flag (dd16.c republishes the record);
     * a channel that is still whole is kept. */
    if (v9x_gf108_state_holds()) {
        v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;
        return 1;
    }
    return v9x_gf108_restart();
}

static int v9x_gf108_validated(void)
{
    return v9x_gf108_ready() &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul;
}

/* Everything on the channel done; not wait only asks. */
static int v9x_gf108_drain(int wait)
{
    if (!v9x_gf108_validate()) {
        return 0;
    }
    if (wait && v9x_fault_injected()) {
        ++v9x_hal->engine.idle_timeouts;
        v9x_trace_flush_fault(V9X_GF108_FAULT_IDLE, V9X_GF108_FIFO_CONTROL);
        return 0;
    }
    if (v9x_gf108_queued == 0ul) {
        return 1;
    }
    if (v9x_gf108_pending() == 0ul) {
        v9x_gf108_queued = 0ul;
        return 1;
    }
    /* Reset with work still queued: it is lost, and waiting would only run
     * out. Stopped by an error, it would be again after a restart. */
    if (!v9x_gf108_units_hold()) {
        if (v9x_gf108_refused()) {
            v9x_gf108_give_up(V9X_GF108_FAULT_IDLE);
            return 0;
        }
        return v9x_gf108_restart();
    }
    if (!wait) {
        return 0;
    }
    if (!v9x_gf108_wait_pending(0ul)) {
        v9x_gf108_give_up(V9X_GF108_FAULT_IDLE);
        return 0;
    }
    v9x_gf108_queued = 0ul;
    return 1;
}

/* What Direct3D drew goes back to the surfaces first, for a caller who only
 * asks too: there is no asking the engine to go on with it later. */
static int v9x_gf108_wait_idle(int wait)
{
    if (!v9x_gf108_validate()) {
        return 0;
    }
    (void)v9x_d3d_gf108_resolve();
    return v9x_gf108_drain(wait);
}

/* CANBLT is the non-blocking idle poll, as on the Trio. */
static int v9x_gf108_can_blt(void)
{
    return v9x_gf108_wait_idle(0);
}

/* Room for one more operation: V9X_BLT_DONE, _BUSY for a caller that will not
 * wait, or _DECLINED once the engine has been given up. */
static int v9x_gf108_room(int wait)
{
    if (v9x_gf108_pending() < V9X_GF108_QUEUE_MAX) {
        return V9X_BLT_DONE;
    }
    if (!wait) {
        return V9X_BLT_BUSY;
    }
    if (!v9x_gf108_wait_pending(V9X_GF108_QUEUE_MAX - 1ul)) {
        v9x_gf108_give_up(V9X_GF108_FAULT_IDLE);
        return V9X_BLT_DECLINED;
    }
    return V9X_BLT_DONE;
}

/*
 * A DirectDraw rectangle as an address and pitch. Refused unless every byte
 * of it lies below the region: the engine could reach that too.
 */
static int v9x_gf108_place(const V9X_DD_SURFACE_LCL *surface, DWORD offset,
                           const LONG *rect, DWORD bytes_per_pixel,
                           v9x_u32 *address, v9x_u32 *pitch)
{
    DWORD line;
    DWORD lines;
    DWORD start;

    if (surface == 0 || surface->lpGbl == 0 ||
        surface->lpGbl->lPitch <= 0l || rect[0] < 0l || rect[1] < 0l ||
        rect[2] <= rect[0] || rect[3] <= rect[1] ||
        offset >= V9X_GF108_REGION_START) {
        return 0;
    }
    *pitch = (DWORD)surface->lpGbl->lPitch;
    /* So the sums below cannot wrap. */
    if (*pitch > V9X_GF108_PITCH_MAX ||
        rect[3] > (LONG)V9X_GF108_LINES_MAX ||
        (DWORD)rect[2] > *pitch / bytes_per_pixel) {
        return 0;
    }
    line = (DWORD)(rect[2] - rect[0]) * bytes_per_pixel;
    lines = (DWORD)(rect[3] - rect[1]);
    start = offset + (DWORD)rect[1] * *pitch +
            (DWORD)rect[0] * bytes_per_pixel;
    if (v9x_gf108_surface_fits(start, (lines - 1ul) * *pitch + line) == 0u) {
        return 0;
    }
    *address = start;
    return 1;
}

/* The channel is still there, or there is one again; and room in it. */
static int v9x_gf108_open(int wait)
{
    if (!v9x_gf108_units_hold()) {
        if (v9x_gf108_refused()) {
            v9x_gf108_give_up(V9X_GF108_FAULT_IDLE);
            return V9X_BLT_DECLINED;
        }
        if (!v9x_gf108_restart()) {
            return V9X_BLT_DECLINED;
        }
    }
    return v9x_gf108_room(wait);
}

/* A rectangle in its passes. The first has been given room; the others wait
 * for theirs, since half a rectangle is no answer. */
static int v9x_gf108_send_passes(const struct v9x_gf108_blt *blt,
                                 v9x_u16 copy, DWORD passes)
{
    v9x_u32 words[V9X_GF108_WORDS];
    DWORD pass;

    for (pass = 0ul; pass < passes; ++pass) {
        if (pass != 0ul && v9x_gf108_room(1) != V9X_BLT_DONE) {
            return V9X_BLT_DECLINED;
        }
        v9x_gf108_send(words, v9x_gf108_push_2d_pass(words, blt, copy,
                                                     passes, pass));
    }
    return V9X_BLT_DONE;
}

static int v9x_gf108_fill(V9X_DDHAL_BLTDATA *data, DWORD offset,
                          DWORD bytes_per_pixel, int wait)
{
    struct v9x_gf108_blt blt;
    DWORD passes;
    int result;

    if (data == 0 || !v9x_gf108_validate()) {
        return V9X_BLT_DECLINED;
    }
    /* Direct3D's own Z buffers are tiled, in memory DirectDraw does not know
     * of: filling one is a draw. The software engine's are not. */
    if (data->lpDDDestSurface != 0 &&
        (data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul &&
        v9x_d3d_gf108_depth_fill(data->lpDDDestSurface, data->rDest,
                                 data->bltFX.dwFillColor, 0ul) ==
            V9X_BLT_DONE) {
        return V9X_BLT_DONE;
    }
    v9x_d3d_gf108_target_written(offset);
    (void)v9x_d3d_gf108_resolve();
    if (!v9x_gf108_place(data->lpDDDestSurface, offset, data->rDest,
                         bytes_per_pixel, &blt.dest, &blt.dest_pitch)) {
        return V9X_BLT_DECLINED;
    }
    blt.source = blt.dest;
    blt.source_pitch = blt.dest_pitch;
    blt.width = (DWORD)(data->rDest[2] - data->rDest[0]);
    blt.height = (DWORD)(data->rDest[3] - data->rDest[1]);
    blt.bytes_per_pixel = bytes_per_pixel;
    blt.colour = data->bltFX.dwFillColor;
    v9x_gf108_2d_widen(&blt, V9X_FALSE);
    passes = v9x_gf108_2d_passes(&blt, V9X_FALSE);
    if (passes == 0ul) {
        return V9X_BLT_DECLINED;
    }
    result = v9x_gf108_open(wait);
    if (result != V9X_BLT_DONE) {
        return result;
    }
    result = v9x_gf108_send_passes(&blt, V9X_FALSE, passes);
    if (result == V9X_BLT_DONE) {
        v9x_present_note_submission();
    }
    return result;
}

/* A D24S8 buffer's depth or stencil alone; nothing else is filled so. */
static int v9x_gf108_fill_masked(V9X_DDHAL_BLTDATA *data, DWORD offset,
                                 DWORD mask, int wait)
{
    (void)offset;
    (void)wait;
    if (data == 0 || mask == 0ul || data->lpDDDestSurface == 0 ||
        (data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) == 0ul ||
        !v9x_gf108_validate()) {
        return V9X_BLT_DECLINED;
    }
    return v9x_d3d_gf108_depth_fill(data->lpDDDestSurface, data->rDest,
                                    data->bltFX.dwFillColor, mask);
}

/* One operation over both surfaces whole, which is what an overlapping copy
 * needs; the words, or 0 when the class does not take them. blt is the same
 * copy, widened: its pixels are used, and a surface that starts where this
 * class takes one starts on such a pixel. */
static DWORD v9x_gf108_whole_words(v9x_u32 *words,
                                   const V9X_DDHAL_BLTDATA *data,
                                   DWORD source_offset,
                                   DWORD destination_offset,
                                   DWORD bytes_per_pixel,
                                   const struct v9x_gf108_blt *blt)
{
    struct v9x_gf108_surface source;
    struct v9x_gf108_surface dest;
    struct v9x_gf108_area area;

    source.address = source_offset;
    source.pitch = (DWORD)data->lpDDSrcSurface->lpGbl->lPitch;
    source.width = source.pitch / blt->bytes_per_pixel;
    source.height = (DWORD)data->rSrc[3];
    source.bytes_per_pixel = blt->bytes_per_pixel;
    dest.address = destination_offset;
    dest.pitch = (DWORD)data->lpDDDestSurface->lpGbl->lPitch;
    dest.width = dest.pitch / blt->bytes_per_pixel;
    dest.height = (DWORD)data->rDest[3];
    dest.bytes_per_pixel = blt->bytes_per_pixel;
    area.x = (DWORD)data->rDest[0] * bytes_per_pixel /
             blt->bytes_per_pixel;
    area.y = (DWORD)data->rDest[1];
    area.width = blt->width;
    area.height = blt->height;
    return v9x_gf108_push_2d_copy(words, &source,
                                  (DWORD)data->rSrc[0] * bytes_per_pixel /
                                  blt->bytes_per_pixel,
                                  (DWORD)data->rSrc[1], &dest, &area);
}

/* An overlapping copy the class does not take whole: each band into the
 * scratch, then out of it. Bands run in the order that never writes a line
 * still to be read. */
static int v9x_gf108_copy_bands(const struct v9x_gf108_blt *blt)
{
    struct v9x_gf108_blt band;
    struct v9x_gf108_blt part;
    v9x_u32 scratch_pitch;
    DWORD passes;
    DWORD index;

    for (index = 0ul;
         v9x_ga102_band(blt, V9X_GF108_SCRATCH_BYTES, index, &band,
                        &scratch_pitch) != V9X_FALSE; ++index) {
        part = band;
        part.dest = V9X_GF108_REGION_START + V9X_GF108_REGION_SCRATCH;
        part.dest_pitch = scratch_pitch;
        passes = v9x_gf108_2d_passes(&part, V9X_TRUE);
        if (passes == 0ul || v9x_gf108_room(1) != V9X_BLT_DONE ||
            v9x_gf108_send_passes(&part, V9X_TRUE, passes) != V9X_BLT_DONE) {
            return V9X_BLT_DECLINED;
        }
        part = band;
        part.source = V9X_GF108_REGION_START + V9X_GF108_REGION_SCRATCH;
        part.source_pitch = scratch_pitch;
        passes = v9x_gf108_2d_passes(&part, V9X_TRUE);
        if (passes == 0ul || v9x_gf108_room(1) != V9X_BLT_DONE ||
            v9x_gf108_send_passes(&part, V9X_TRUE, passes) != V9X_BLT_DONE) {
            return V9X_BLT_DECLINED;
        }
    }
    return index != 0ul ? V9X_BLT_DONE : V9X_BLT_DECLINED;
}

static int v9x_gf108_copy(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                          DWORD destination_offset, DWORD bytes_per_pixel,
                          int wait)
{
    struct v9x_gf108_blt blt;
    v9x_u32 words[V9X_GF108_WORDS];
    DWORD count;
    DWORD passes = 0ul;
    int result;

    if (data == 0 || !v9x_gf108_validate()) {
        return V9X_BLT_DECLINED;
    }
    (void)v9x_d3d_gf108_resolve();
    if (!v9x_gf108_place(data->lpDDSrcSurface, source_offset, data->rSrc,
                         bytes_per_pixel, &blt.source, &blt.source_pitch) ||
        !v9x_gf108_place(data->lpDDDestSurface, destination_offset,
                         data->rDest, bytes_per_pixel, &blt.dest,
                         &blt.dest_pitch)) {
        return V9X_BLT_DECLINED;
    }
    /* The core has checked that the rectangles are the same size. */
    blt.width = (DWORD)(data->rSrc[2] - data->rSrc[0]);
    blt.height = (DWORD)(data->rSrc[3] - data->rSrc[1]);
    blt.bytes_per_pixel = bytes_per_pixel;
    blt.colour = 0ul;
    v9x_gf108_2d_widen(&blt, V9X_TRUE);
    count = v9x_gf108_whole_words(words, data, source_offset,
                                  destination_offset, bytes_per_pixel,
                                  &blt);
    if (count != 0ul && source_offset != destination_offset &&
        v9x_ga102_blt_overlaps(&blt) != V9X_FALSE) {
        /* Two surfaces over the same memory: whether the class sees that
         * was not tried. */
        count = 0ul;
    }
    if (count == 0ul && v9x_ga102_blt_overlaps(&blt) == V9X_FALSE) {
        passes = v9x_gf108_2d_passes(&blt, V9X_TRUE);
        if (passes == 0ul) {
            return V9X_BLT_DECLINED;
        }
    }
    result = v9x_gf108_open(wait);
    if (result != V9X_BLT_DONE) {
        return result;
    }

    if (count != 0ul) {
        v9x_gf108_send(words, count);
    } else if (passes != 0ul) {
        result = v9x_gf108_send_passes(&blt, V9X_TRUE, passes);
    } else {
        result = v9x_gf108_copy_bands(&blt);
    }
    if (result == V9X_BLT_DONE) {
        v9x_present_note_submission();
    }
    return result;
}

/* ---- The 3D half (ddhal_internal.h). ---- */

int v9x_gf108_3d_possible(void)
{
    return v9x_gf108_offered() && v9x_gf108_has_room();
}

int v9x_gf108_copies_done(void)
{
    return 1;
}

/*
 * The generation is the count of channels started: another one knows nothing
 * of what was put on the last. The units are asked for only while nothing is
 * queued, once in a frame at least: a look across the bus at each draw would
 * cost more than most draws.
 */
int v9x_gf108_3d_ready(DWORD *generation)
{
    if (!v9x_gf108_3d_possible() || !v9x_gf108_validate()) {
        return 0;
    }
    if (v9x_gf108_queued == 0ul && !v9x_gf108_units_hold()) {
        if (v9x_gf108_refused()) {
            v9x_gf108_give_up(V9X_GF108_FAULT_IDLE);
            return 0;
        }
        if (!v9x_gf108_restart()) {
            return 0;
        }
    }
    *generation = v9x_hal->engine.reset_count;
    return 1;
}

/* Until the channel is done with number. */
static int v9x_gf108_reach(DWORD number)
{
    if (!v9x_gf108_wait_pending(v9x_gf108_serial - number)) {
        v9x_gf108_give_up(V9X_GF108_FAULT_IDLE);
        return 0;
    }
    v9x_gf108_done = v9x_gf108_serial - v9x_gf108_pending();
    return 1;
}

int v9x_gf108_3d_take(DWORD bytes, volatile DWORD **memory, DWORD *address)
{
    v9x_u32 offset;
    v9x_u32 number;
    DWORD outcome;

    if (v9x_gf108_up == 0ul) {
        return 0;
    }
    /* Room in the ring, for this and what DirectDraw may add. */
    if (v9x_gf108_serial - v9x_gf108_done >= V9X_GF108_QUEUE_MAX &&
        !v9x_gf108_reach(v9x_gf108_serial - V9X_GF108_QUEUE_MAX + 1ul)) {
        return 0;
    }
    /* Fills and copies are numbered here too, and take none of it. */
    v9x_gf108_stream.submitted = v9x_gf108_serial;
    for (;;) {
        outcome = v9x_ga102_stream_take(&v9x_gf108_stream, bytes,
                                        v9x_gf108_done, &offset, &number);
        if (outcome == V9X_GA102_STREAM_OK) {
            break;
        }
        if (outcome != V9X_GA102_STREAM_WAIT || !v9x_gf108_reach(number)) {
            return 0;
        }
    }
    *memory = v9x_gf108_region(V9X_GF108_REGION_STREAM + offset);
    *address = V9X_GF108_REGION_START + V9X_GF108_REGION_STREAM + offset;
    return 1;
}

int v9x_gf108_3d_submit(volatile DWORD *memory, DWORD address,
                        struct v9x_ga102_push *push, int settle)
{
    DWORD semaphore = V9X_GF108_REGION_START + V9X_GF108_SEMAPHORE;
    DWORD number = v9x_gf108_serial + 1ul;
    DWORD index;

    if (settle) {
        v9x_ga102_push_release(push, semaphore, number);
    } else {
        v9x_ga102_push_3d_release(push, semaphore, number);
    }
    /* Nothing went out, so its number is not used up either. */
    if (v9x_gf108_up == 0ul || push->overflow != 0ul) {
        return 0;
    }
    for (index = 0ul; index < push->count; ++index) {
        memory[index] = push->words[index];
    }
    v9x_gf108_stream.submitted = v9x_gf108_serial;
    (void)v9x_ga102_stream_note(&v9x_gf108_stream);
    v9x_gf108_ring(address, push->count);
    return 1;
}

int v9x_gf108_3d_idle(void)
{
    return v9x_gf108_up == 0ul || v9x_gf108_drain(1);
}

DWORD v9x_gf108_3d_last(void)
{
    return v9x_gf108_serial;
}

/* Without waiting. A number this channel has not given out is an earlier
 * one's and done: its count is lost, and a program that asks until it has it
 * would never stop. */
int v9x_gf108_3d_reached(DWORD number)
{
    if (v9x_gf108_up == 0ul ||
        !v9x_ga102_stream_done(number, v9x_gf108_serial) ||
        v9x_ga102_stream_done(number, v9x_gf108_done)) {
        return 1;
    }
    v9x_gf108_done = v9x_gf108_serial - v9x_gf108_pending();
    return v9x_ga102_stream_done(number, v9x_gf108_done);
}

volatile DWORD *v9x_gf108_3d_reports(DWORD *address)
{
    *address = V9X_GF108_REGION_START + V9X_GF108_REGION_REPORTS;
    return v9x_gf108_region(V9X_GF108_REGION_REPORTS);
}

volatile DWORD *v9x_gf108_3d_code(DWORD *address)
{
    *address = V9X_GF108_REGION_START + V9X_GF108_REGION_CODE;
    return v9x_gf108_region(V9X_GF108_REGION_CODE);
}

/* No Direct3D without the memory for it. */
static DWORD v9x_gf108_caps_withheld(void)
{
    return v9x_gf108_3d_possible() ? 0ul : V9X_DD_ENGINE_CAP_D3D;
}

const V9X_ENGINE32_OPS v9x_engine32_gf108 = {
    v9x_gf108_ready,
    v9x_gf108_validate,
    v9x_gf108_validated,
    v9x_gf108_can_blt,
    v9x_gf108_wait_idle,
    v9x_gf108_fill,
    v9x_gf108_copy,
    V9X_GF108_2D_DEST_ALIGN,
    v9x_gf108_fill_masked,
    0,                      /* direct3d_used: the first fill starts it */
    v9x_gf108_caps_withheld
};
