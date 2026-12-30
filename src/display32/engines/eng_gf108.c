/*
 * NVIDIA GF108 (GeForce GT 630) copy engine for V9XHAL.DLL: DirectDraw's
 * copies inside video memory, through copy engine 0.
 *
 * Registers through BAR0, which the 16-bit side had the mini-VDD map
 * (gf108_hw16.c). The engine is a microcontroller that runs nouveau's
 * microcode (gf108_ce_fw.c; its licence is in NOTICES.TXT), fed by one host
 * channel. The channel's structures lie in the last 2 MiB of the 64 MiB of
 * BAR1 the driver maps (gf108_fb.h) and come from the host-tested builders
 * in gf108_chan.c. The start, submit and stop sequences are V9XGFCH.EXE's,
 * which ran on M-WR8B90 with every compared byte right
 * (docs\decisions\2026-12-31-gf108-copy-engine.md).
 *
 * What the measurements fix here:
 *
 * - Copies only. The CPU fills this card's memory faster than the engine
 *   does at the clocks the BIOS leaves, and reads it at under 1 MB/s.
 * - The page table maps the 64 MiB to themselves with 4 KiB pages, so a
 *   surface's address is its offset. Large pages would show the same memory
 *   in another order.
 * - There is no doorbell: the host unit watches the CPU's writes of GP_PUT
 *   through BAR1.
 * - Each copy ends by writing its number at one address, and waiting is
 *   reading that address.
 * - The engine's order within a copy is not documented, so an overlapping
 *   copy goes through scratch memory in bands (v9x_ga102_band).
 *
 * A wait that runs out raises idle_timeouts, writes V9XGF108.TXT, switches
 * the engine off, gives it up for the session and declines to the CPU.
 */
#include "ddhal_internal.h"
#include "velocity9x/gf108_chan.h"
#include "velocity9x/gf108_fb.h"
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

/* Copy engine 0's microcontroller (engine/falcon.c). */
#define V9X_GF108_CE_INTR_MASK   0x104014ul
#define V9X_GF108_CE_ACCESS      0x104048ul
/* Methods and channel switches taken. */
#define V9X_GF108_CE_ACCESS_ALL  0x00000003ul
#define V9X_GF108_CE_NUMBER      0x104084ul
#define V9X_GF108_CE_START       0x104100ul
#define V9X_GF108_CE_ENTRY       0x104104ul
#define V9X_GF108_CE_SIZES       0x104108ul
#define V9X_GF108_CE_BLOCK       0x10410cul
#define V9X_GF108_CE_VERSION     0x10412cul
#define V9X_GF108_CE_CODE_AT     0x104180ul
#define V9X_GF108_CE_CODE_PORT   0x104184ul
#define V9X_GF108_CE_CODE_TAG    0x104188ul
#define V9X_GF108_CE_DATA_AT     0x1041c0ul
#define V9X_GF108_CE_DATA_PORT   0x1041c4ul
#define V9X_GF108_CE_STEP_WRITE  0x01000000ul
#define V9X_GF108_CE_TAG_WORDS   64ul
/* More data memory than this is not the processor nouveau describes. */
#define V9X_GF108_CE_DATA_MAX    0x4000ul

/* A slot of methods per ring entry. An overlapping copy is at most 68
 * bands: 62 MiB through a scratch that holds at least 15/16 of its MiB in
 * whole lines. With them the ring's 512 entries are never reached. */
#define V9X_GF108_SLOT_BYTES     128ul
#define V9X_GF108_QUEUE_MAX      400ul

/* The microcode takes a line of at most FFFFh bytes. */
#define V9X_GF108_PITCH_MAX      0x0000ff00ul

/*
 * Bounded waits, in reads across the bus, each about 1.3 us here. The idle
 * wait counts reads since the last operation finished: the longest there
 * is, 62 MiB in and out of scratch at 1 GB/s, is about 0.13 s in all.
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

/* How many copies the engine has not finished. */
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
 * One ring entry: method words, which end by writing serial + 1 at the
 * semaphore. The caller has made sure the ring has room. The words, the
 * entry and any surface the CPU just wrote sit in write-combining buffers,
 * so they are pushed out before GP_PUT, whose write is what the host acts
 * on.
 */
static void v9x_gf108_submit(const v9x_u32 *words, DWORD count)
{
    DWORD slot = V9X_GF108_PUSH + v9x_gf108_put * V9X_GF108_SLOT_BYTES;
    volatile DWORD *target = v9x_gf108_region(slot);
    volatile DWORD *ring = v9x_gf108_region(V9X_GF108_GPFIFO +
                                            v9x_gf108_put * 8ul);
    v9x_u32 entry[2];
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        target[index] = words[index];
    }
    v9x_gf108_gp_entry(V9X_GF108_REGION_START + slot, count, entry);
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

/*
 * The probe's v9x_stop_channel: the channel off and preempted, an empty
 * runlist, unbound; then the host unit and the engine as the BIOS left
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
    v9x_gf108_switch(V9X_GF108_PMC_COPY0, 0ul);
    v9x_gf108_reset_unit(V9X_GF108_PMC_FIFO);
    return stopped;
}

/* The microcode into the copy engine's processor, and the start, which
 * waits for the first channel (engine/falcon.c nvkm_falcon_init). */
static int v9x_gf108_start_engine(void)
{
    DWORD sizes;
    DWORD version;
    DWORD data_words;
    DWORD index;

    v9x_gf108_reset_unit(V9X_GF108_PMC_COPY0);
    sizes = v9x_gf108_read32(V9X_GF108_CE_SIZES);
    version = v9x_gf108_read32(V9X_GF108_CE_VERSION);
    data_words = ((sizes & 0x3fe00ul) >> 1) / 4ul;
    /* Version 3's upload, for a processor that takes unsigned code. */
    if ((sizes & 0xffff0000ul) == 0xbadf0000ul || (version & 0xful) < 3ul ||
        (version & 0x30ul) != 0ul ||
        ((sizes & 0x1fful) << 8) < V9X_GF108_CE_CODE_WORDS * 4ul ||
        data_words < V9X_GF108_CE_DATA_WORDS ||
        data_words > V9X_GF108_CE_DATA_MAX / 4ul) {
        return 0;
    }

    v9x_gf108_write32(V9X_GF108_CE_INTR_MASK, 0xfffffffful);
    v9x_gf108_write32(V9X_GF108_CE_CODE_AT, V9X_GF108_CE_STEP_WRITE);
    for (index = 0ul; index < V9X_GF108_CE_CODE_WORDS; ++index) {
        if (index % V9X_GF108_CE_TAG_WORDS == 0ul) {
            v9x_gf108_write32(V9X_GF108_CE_CODE_TAG,
                              index / V9X_GF108_CE_TAG_WORDS);
        }
        v9x_gf108_write32(V9X_GF108_CE_CODE_PORT, v9x_gf108_ce_code[index]);
    }
    v9x_gf108_write32(V9X_GF108_CE_DATA_AT, V9X_GF108_CE_STEP_WRITE);
    for (index = 0ul; index < data_words; ++index) {
        v9x_gf108_write32(V9X_GF108_CE_DATA_PORT,
                          index < V9X_GF108_CE_DATA_WORDS ?
                          v9x_gf108_ce_data[index] : 0ul);
    }
    v9x_gf108_write32(V9X_GF108_CE_BLOCK, 1ul);
    v9x_gf108_write32(V9X_GF108_CE_ENTRY, 0ul);
    v9x_gf108_write32(V9X_GF108_CE_START, 2ul);
    v9x_gf108_write32(V9X_GF108_CE_ACCESS, V9X_GF108_CE_ACCESS_ALL);
    v9x_gf108_write32(V9X_GF108_CE_NUMBER, 0ul);
    return 1;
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

/* The structures, the page table over all 64 MiB and clear USERD pages. */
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
    v9x_wc_drain();
    return 1;
}

/* The page table flush, the channel bound and started, and the runlist:
 * the probe's v9x_stage_channel. */
static int v9x_gf108_start_channel(void)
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
    v9x_gf108_write32(V9X_GF108_CHAN_INST(V9X_GF108_CHANNEL_ID),
                      V9X_GF108_CHAN_BOUND |
                      ((V9X_GF108_REGION_START + V9X_GF108_INST) >> 12));
    v9x_gf108_write32(V9X_GF108_CHAN_CONTROL(V9X_GF108_CHANNEL_ID),
                      V9X_GF108_CHAN_START);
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

/*
 * The first work on a new channel: the copy class bound, and a line of
 * different words copied beside itself. A channel that finishes but does
 * not copy right is as useless as one that never finishes, and the CPU can
 * still draw everything.
 */
static int v9x_gf108_check(void)
{
    volatile DWORD *line = v9x_gf108_region(V9X_GF108_REGION_SCRATCH);
    struct v9x_gf108_blt blt;
    v9x_u32 words[V9X_GF108_PUSH_MAX_WORDS];
    DWORD count;
    DWORD index;

    for (index = 0ul; index < V9X_GF108_CHECK_WORDS; ++index) {
        line[index] = V9X_GF108_CHECK_PATTERN + index;
        line[V9X_GF108_CHECK_WORDS + index] = 0ul;
    }
    blt.source = V9X_GF108_REGION_START + V9X_GF108_REGION_SCRATCH;
    blt.source_pitch = V9X_GF108_CHECK_WORDS * 4ul;
    blt.dest = blt.source + V9X_GF108_CHECK_WORDS * 4ul;
    blt.dest_pitch = V9X_GF108_CHECK_WORDS * 4ul;
    blt.width = V9X_GF108_CHECK_WORDS;
    blt.height = 1ul;
    blt.bytes_per_pixel = 4ul;
    blt.colour = 0ul;
    count = v9x_gf108_push_bind(words);
    count += v9x_gf108_push_copy(words + count, &blt,
                                 V9X_GF108_REGION_START +
                                 V9X_GF108_SEMAPHORE,
                                 v9x_gf108_serial + 1ul);
    v9x_gf108_submit(words, count);
    if (!v9x_gf108_wait_pending(0ul)) {
        return 0;
    }
    for (index = 0ul; index < V9X_GF108_CHECK_WORDS; ++index) {
        if (line[V9X_GF108_CHECK_WORDS + index] !=
            V9X_GF108_CHECK_PATTERN + index) {
            return 0;
        }
    }
    return 1;
}

static int v9x_gf108_bring_up(void)
{
    v9x_gf108_up = 0ul;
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
    v9x_gf108_queued = 0ul;
    v9x_gf108_started = 1ul;
    if (!v9x_gf108_write_region() || !v9x_gf108_start_engine() ||
        !v9x_gf108_start_host() || !v9x_gf108_start_channel() ||
        !v9x_gf108_check()) {
        return 0;
    }
    v9x_gf108_queued = 0ul;
    v9x_gf108_up = 1ul;
    return 1;
}

/*
 * Neither unit was reset since the channel was started: a reset empties the
 * host unit's runlist address and closes the copy engine to methods. A unit
 * that is off answers BADFxxxxh, which is neither.
 */
static int v9x_gf108_units_hold(void)
{
    return v9x_gf108_read32(V9X_GF108_RL_ADDRESS) ==
               (V9X_GF108_REGION_START + V9X_GF108_RUNLIST) >> 12 &&
           v9x_gf108_read32(V9X_GF108_CE_ACCESS) == V9X_GF108_CE_ACCESS_ALL;
}

/*
 * The channel this DLL started is still there: both units are on and as
 * they were left, the binding is ours, and three words of the region are as
 * built. Asked after every Enable. A mode set or a DOS box is the BIOS's to
 * run, and what it resets is not known.
 */
static int v9x_gf108_state_holds(void)
{
    DWORD units = V9X_GF108_PMC_COPY0 | V9X_GF108_PMC_FIFO;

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
 * reports. The copy engine's own are read only while it is on: a unit that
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
        { "CopyStatus", 0x002650ul },
        { "FaultHostLow", 0x002874ul },
        { "FaultHostType", 0x00287cul },
        { "FaultCopyLow", 0x002954ul },
        { "FaultCopyType", 0x00295cul },
        { "ChannelInst", V9X_GF108_CHAN_INST(V9X_GF108_CHANNEL_ID) },
        { "ChannelControl", V9X_GF108_CHAN_CONTROL(V9X_GF108_CHANNEL_ID) },
        { "HostIntr", V9X_GF108_PBDMA(0ul) + V9X_GF108_PBDMA_INTR },
        { "HostChannel", V9X_GF108_PBDMA(0ul) + 0x120ul },
        { "CopyIntr", 0x104008ul },
        { "CopyRoute", 0x10401cul },
        { "CopyError", 0x104040ul },
        { "CopyErrorData", 0x104044ul },
        { "CopyChannel", 0x104050ul },
        { "CopyControl", V9X_GF108_CE_START }
    };
    HANDLE file;
    DWORD copy_on;
    DWORD index;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    file = v9x_debug_file(V9X_GF108_FAULT_PATH, FILE_SHARE_READ,
                          CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_gf108_fault_line(file, "Code", code);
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
    copy_on = v9x_gf108_read32(V9X_GF108_PMC_ENABLE) & V9X_GF108_PMC_COPY0;
    for (index = 0ul; index < sizeof(regs) / sizeof(regs[0]); ++index) {
        if ((regs[index].reg & 0xfffff000ul) != 0x104000ul ||
            copy_on != 0ul) {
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

static int v9x_gf108_wait_idle(int wait)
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
    /* Reset with copies still queued: they are lost, and waiting would only
     * run out. */
    if (!v9x_gf108_units_hold()) {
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

/* CANBLT is the non-blocking idle poll, as on the Trio. */
static int v9x_gf108_can_blt(void)
{
    return v9x_gf108_wait_idle(0);
}

/* Room for one more copy: V9X_BLT_DONE, _BUSY for a caller that will not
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
    /* So the sums below cannot wrap, and the microcode takes the numbers. */
    if (*pitch > V9X_GF108_PITCH_MAX ||
        rect[3] > (LONG)V9X_GF108_COPY_LINES_MAX ||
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

/* Every fill is the CPU's, which is faster; the core waits for the engine
 * before it draws. */
static int v9x_gf108_fill(V9X_DDHAL_BLTDATA *data, DWORD offset,
                          DWORD bytes_per_pixel, int wait)
{
    (void)data;
    (void)offset;
    (void)bytes_per_pixel;
    (void)wait;
    return V9X_BLT_DECLINED;
}

/* One band into the scratch and out again, in one ring entry: the methods
 * run in order, and the probe's overlap cases ran this way. */
static DWORD v9x_gf108_band_words(v9x_u32 *words,
                                  const struct v9x_gf108_blt *band,
                                  DWORD scratch_pitch)
{
    struct v9x_gf108_blt part = *band;
    DWORD count;

    part.dest = V9X_GF108_REGION_START + V9X_GF108_REGION_SCRATCH;
    part.dest_pitch = scratch_pitch;
    count = v9x_gf108_push_copy(words, &part, 0ul, 0ul);
    part = *band;
    part.source = V9X_GF108_REGION_START + V9X_GF108_REGION_SCRATCH;
    part.source_pitch = scratch_pitch;
    return count + v9x_gf108_push_copy(words + count, &part,
                                       V9X_GF108_REGION_START +
                                       V9X_GF108_SEMAPHORE,
                                       v9x_gf108_serial + 1ul);
}

static int v9x_gf108_copy(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                          DWORD destination_offset, DWORD bytes_per_pixel,
                          int wait)
{
    struct v9x_gf108_blt blt;
    struct v9x_gf108_blt band;
    v9x_u32 words[V9X_GF108_PUSH_MAX_WORDS];
    v9x_u32 scratch_pitch;
    DWORD count;
    DWORD index;
    int room;

    if (data == 0 || !v9x_gf108_validate() ||
        !v9x_gf108_place(data->lpDDSrcSurface, source_offset, data->rSrc,
                         bytes_per_pixel, &blt.source, &blt.source_pitch) ||
        !v9x_gf108_place(data->lpDDDestSurface, destination_offset,
                         data->rDest, bytes_per_pixel, &blt.dest,
                         &blt.dest_pitch)) {
        return V9X_BLT_DECLINED;
    }
    if (!v9x_gf108_units_hold() && !v9x_gf108_restart()) {
        return V9X_BLT_DECLINED;
    }
    blt.width = (DWORD)(data->rSrc[2] - data->rSrc[0]);
    blt.height = (DWORD)(data->rSrc[3] - data->rSrc[1]);
    blt.bytes_per_pixel = bytes_per_pixel;
    blt.colour = 0ul;
    /* The core has checked that the rectangles are the same size. */
    room = v9x_gf108_room(wait);
    if (room != V9X_BLT_DONE) {
        return room;
    }

    if (v9x_ga102_blt_overlaps(&blt) == V9X_FALSE) {
        count = v9x_gf108_push_copy(words, &blt, V9X_GF108_REGION_START +
                                    V9X_GF108_SEMAPHORE,
                                    v9x_gf108_serial + 1ul);
        if (count == 0ul) {
            return V9X_BLT_DECLINED;
        }
        v9x_gf108_submit(words, count);
        v9x_present_note_submission();
        return V9X_BLT_DONE;
    }

    for (index = 0ul;
         v9x_ga102_band(&blt, V9X_GF108_SCRATCH_BYTES, index, &band,
                        &scratch_pitch) != V9X_FALSE; ++index) {
        count = v9x_gf108_band_words(words, &band, scratch_pitch);
        v9x_gf108_submit(words, count);
    }
    if (index == 0ul) {
        return V9X_BLT_DECLINED;
    }
    v9x_present_note_submission();
    return V9X_BLT_DONE;
}

const V9X_ENGINE32_OPS v9x_engine32_gf108 = {
    v9x_gf108_ready,
    v9x_gf108_validate,
    v9x_gf108_validated,
    v9x_gf108_can_blt,
    v9x_gf108_wait_idle,
    v9x_gf108_fill,
    v9x_gf108_copy
};
