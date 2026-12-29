/*
 * NVIDIA GA102 (GeForce RTX 3080) copy engine for V9XHAL.DLL: DirectDraw
 * solid fill and screen copy through class C7B5h.
 *
 * Registers through BAR0, which the 16-bit side had the mini-VDD map
 * (ga102_hw16.c). One host channel on copy engine 2's own runlist, which
 * has no graphics engine on it, so no firmware is involved. The channel's
 * structures live in the last 2 MiB of the BIOS's 16 (ga102_fb.h), written
 * through the framebuffer mapping, and come from the host-tested builders
 * in src\chipsets\nvidia\ga102\ga102_chan.c. The start, submit and stop
 * sequences are V9XGACH.EXE's, which ran on M-Y594FB with every compared
 * byte right (docs\decisions\2026-12-27-ga102-copy-engine.md).
 *
 * What the measurements fix here:
 *
 * - BAR1 is linear and the page directory is the identity over the first
 *   16 MiB and DirectDraw's heap, so a surface's address is its offset.
 *   Anything between them faults in the engine instead of reaching the
 *   BIOS's data.
 * - Each operation ends by writing its number at one address, and waiting
 *   is reading that address. Operations queue; the ring's 512 entries and
 *   the 128-byte slot each has for its methods are the bound.
 * - The engine's order within a copy is not documented, so an overlapping
 *   copy goes through scratch memory in bands (v9x_ga102_band).
 *
 * A wait that runs out raises idle_timeouts, writes V9XGA102.TXT, gives the
 * engine up for the session and declines to the CPU.
 */
#include "ddhal_internal.h"
#include "velocity9x/ga102_chan.h"
#include "velocity9x/ga102_fb.h"
#include "velocity9x/diagpaths.h"

/* BAR0 as the mini-VDD maps it. */
#define V9X_GA102_MMIO_BYTES     0x01000000ul

/*
 * This chip's own numbers, from its device table and the probe's runs on
 * M-Y594FB. A chip that is not this one is refused by its identity, and a
 * register the CPU may not read answers BADFxxxxh and is refused too.
 */
#define V9X_GA102_PMC_BOOT_0     0x000000ul
#define V9X_GA102_BOOT_MASK      0x1ff00000ul
#define V9X_GA102_BOOT_GA102     0x17200000ul
#define V9X_GA102_BAR1_TABLE     0xb80f40ul
#define V9X_GA102_BAR1_TABLE_ON  0x80000000ul
#define V9X_GA102_COPY_VECTOR    0x104524ul
#define V9X_GA102_REFUSED_MASK   0xffff0000ul
#define V9X_GA102_REFUSED        0xbadf0000ul
#define V9X_GA102_RUNLIST_REGS   0xc00400ul
#define V9X_GA102_PBDMA_REGS     0x041000ul
#define V9X_GA102_PBDMA_INTR_0   (V9X_GA102_PBDMA_REGS + 0x108ul)
#define V9X_GA102_PBDMA_INTR_1   (V9X_GA102_PBDMA_REGS + 0x148ul)
#define V9X_GA102_CHANNEL_ID     1ul
#define V9X_GA102_CHANNEL_REG    (0xc22000ul + V9X_GA102_CHANNEL_ID * 4ul)
/* The CPU's writes through BAR1 made visible to the engine. */
#define V9X_GA102_BAR_FLUSH      0x070000ul
#define V9X_GA102_BAR_FLUSH_BUSY 0x00000002ul

/* A slot of methods per ring entry, and how many may be outstanding: the
 * ring less a margin, so PUT never catches GET. */
#define V9X_GA102_SLOT_BYTES     128ul
#define V9X_GA102_QUEUE_MAX      400ul

/*
 * Bounded waits, in reads across the bus, each about 1 us here (CPU reads
 * of this card's memory ran at 4 MB/s). The longest operation, a whole
 * 1920x1080x32 screen, is under 3 ms by the probe's timings, and 400 of
 * them about a second.
 */
#define V9X_GA102_IDLE_SPINS     3000000ul
#define V9X_GA102_REG_SPINS      200000ul

/* Fault codes for the trace: 'GABU' bring-up, 'GAID' idle. */
#define V9X_GA102_FAULT_BRING_UP 0x47414255ul
#define V9X_GA102_FAULT_IDLE     0x47414944ul

#define V9X_GA102_FAULT_PATH     V9X_DIAG_PATH("V9XGA102.TXT")

/* The start's own check: one line filled and copied inside the scratch,
 * and read back. */
#define V9X_GA102_CHECK_WORDS    64ul
#define V9X_GA102_CHECK_COLOUR   0x5ac3a53cul

/* V9XHAL's statics are shared by every process, which is what an engine's
 * state is. The first two: a channel was started and has not been stopped,
 * and it passed its check. The next two mean something only with them. */
static DWORD v9x_ga102_started;
static DWORD v9x_ga102_up;
static DWORD v9x_ga102_put;
static DWORD v9x_ga102_serial;
/* Something was put on the channel since the last wait for all of it. */
static DWORD v9x_ga102_queued;
static v9x_u32 v9x_ga102_structs[V9X_GA102_STRUCT_WORDS];

static int v9x_ga102_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_GA102 &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.mapped_aperture_bytes >= V9X_GA102_MMIO_BYTES &&
        v9x_hal->fb.linear_base != 0ul;
}

/*
 * Whether the engine draws in this mode at all; ready() first. Not in a
 * converted 16 bpp mode, whose surfaces are in system memory, and not where
 * the screen left no room for the channel.
 */
static int v9x_ga102_draws(void)
{
    return v9x_hal->convert_screen == 0ul &&
           v9x_hal->engine.reserve_offset == V9X_GA102_REGION_START;
}

static DWORD v9x_ga102_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_ga102_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

static DWORD v9x_ga102_rl_read(DWORD offset)
{
    return v9x_ga102_read32(V9X_GA102_RUNLIST_REGS + offset);
}

static void v9x_ga102_rl_write(DWORD offset, DWORD value)
{
    v9x_ga102_write32(V9X_GA102_RUNLIST_REGS + offset, value);
}

/* The region, where the framebuffer mapping shows it. */
static volatile DWORD *v9x_ga102_region(DWORD byte_offset)
{
    return (volatile DWORD *)(v9x_hal->fb.linear_base +
                              V9X_GA102_REGION_START + byte_offset);
}

static int v9x_ga102_wait_clear(DWORD offset, DWORD mask)
{
    DWORD spins = V9X_GA102_REG_SPINS;

    while ((v9x_ga102_read32(offset) & mask) != 0ul) {
        if (spins-- == 0ul) {
            return 0;
        }
    }
    return 1;
}

/* How many operations the engine has not finished. */
static DWORD v9x_ga102_pending(void)
{
    return v9x_ga102_serial - *v9x_ga102_region(V9X_GA102_SEMAPHORE);
}

static int v9x_ga102_wait_pending(DWORD limit)
{
    DWORD spins = V9X_GA102_IDLE_SPINS;

    while (v9x_ga102_pending() > limit) {
        if (spins-- == 0ul) {
            return 0;
        }
    }
    return 1;
}

/*
 * One ring entry: method words, which end by writing serial + 1 at the
 * semaphore. The caller has made sure the ring has room. The words, the
 * entry and any surface the CPU just wrote sit in write-combining buffers,
 * so they are pushed out before PUT, and PUT is read back, as the probe
 * does, so the engine cannot see the doorbell first.
 */
static void v9x_ga102_submit(const v9x_u32 *words, DWORD count)
{
    DWORD slot = V9X_GA102_PUSH + v9x_ga102_put * V9X_GA102_SLOT_BYTES;
    volatile DWORD *target = v9x_ga102_region(slot);
    volatile DWORD *ring = v9x_ga102_region(V9X_GA102_GPFIFO +
                                            v9x_ga102_put * 8ul);
    volatile DWORD *put = v9x_ga102_region(V9X_GA102_USERD +
                                           V9X_GA102_USERD_GP_PUT);
    v9x_u32 entry[2];
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        target[index] = words[index];
    }
    v9x_ga102_gp_entry(V9X_GA102_REGION_START + slot, count, entry);
    ring[0] = entry[0];
    ring[1] = entry[1];
    v9x_wc_drain();
    v9x_ga102_put = (v9x_ga102_put + 1ul) % V9X_GA102_GPFIFO_ENTRIES;
    ++v9x_ga102_serial;
    v9x_ga102_queued = 1ul;
    *put = v9x_ga102_put;
    v9x_wc_drain();
    (void)*put;
    v9x_ga102_rl_write(V9X_GA102_RL_DOORBELL, V9X_GA102_CHANNEL_ID);
}

/* The probe's v9x_stop_channel: the channel off, its group preempted, an
 * empty runlist, unbound, and the doorbell as the BIOS left it. */
static int v9x_ga102_stop(void)
{
    int stopped;

    v9x_ga102_up = 0ul;
    v9x_ga102_started = 0ul;
    v9x_ga102_write32(V9X_GA102_CHANNEL_REG, V9X_GA102_CHAN_STOP);
    v9x_ga102_rl_write(V9X_GA102_RL_PREEMPT, V9X_GA102_RL_PREEMPT_GROUP |
                                             V9X_GA102_CHANNEL_ID);
    stopped = v9x_ga102_wait_clear(V9X_GA102_RUNLIST_REGS +
                                   V9X_GA102_RL_PREEMPT,
                                   V9X_GA102_RL_PREEMPT_PENDING);
    v9x_ga102_rl_write(V9X_GA102_RL_COUNT, 0ul);
    if (!v9x_ga102_wait_clear(V9X_GA102_RUNLIST_REGS + V9X_GA102_RL_INFO,
                              V9X_GA102_RL_INFO_PENDING)) {
        stopped = 0;
    }
    v9x_ga102_write32(V9X_GA102_CHANNEL_REG, V9X_GA102_CHAN_UNBIND);
    v9x_ga102_rl_write(V9X_GA102_RL_DOORBELL_EN,
                       v9x_ga102_rl_read(V9X_GA102_RL_DOORBELL_EN) &
                       ~V9X_GA102_RL_DOORBELL_ON);
    v9x_ga102_rl_write(V9X_GA102_RL_ADDR_LOW, 0ul);
    v9x_ga102_write32(V9X_GA102_FLUSH_PDB_LOW, 0ul);
    return stopped;
}

/* The probe's v9x_stage_channel, over structures already in the region. */
static int v9x_ga102_start(void)
{
    v9x_ga102_write32(V9X_GA102_BAR_FLUSH, 1ul);
    if (!v9x_ga102_wait_clear(V9X_GA102_BAR_FLUSH,
                              V9X_GA102_BAR_FLUSH_BUSY)) {
        return 0;
    }
    v9x_ga102_write32(V9X_GA102_FLUSH_PDB_LOW,
                      (V9X_GA102_REGION_START + V9X_GA102_PD3) >> 8);
    v9x_ga102_write32(V9X_GA102_FLUSH_PDB_HIGH, 0ul);
    v9x_ga102_write32(V9X_GA102_FLUSH_TRIGGER,
                      V9X_GA102_FLUSH_GO | V9X_GA102_FLUSH_PAGE_ALL);
    if (!v9x_ga102_wait_clear(V9X_GA102_FLUSH_TRIGGER,
                              V9X_GA102_FLUSH_GO)) {
        return 0;
    }

    v9x_ga102_rl_write(V9X_GA102_RL_COUNT, 0ul);
    v9x_ga102_rl_write(V9X_GA102_RL_PREEMPT, 0ul);
    if (!v9x_ga102_wait_clear(V9X_GA102_RUNLIST_REGS + V9X_GA102_RL_PREEMPT,
                              V9X_GA102_RL_PREEMPT_PENDING)) {
        return 0;
    }
    v9x_ga102_rl_write(V9X_GA102_RL_INTR, 0xfffffffful);
    v9x_ga102_write32(V9X_GA102_PBDMA_INTR_0, 0xfffffffful);
    v9x_ga102_write32(V9X_GA102_PBDMA_INTR_1, 0xfffffffful);

    v9x_ga102_rl_write(V9X_GA102_RL_DOORBELL_EN,
                       v9x_ga102_rl_read(V9X_GA102_RL_DOORBELL_EN) |
                       V9X_GA102_RL_DOORBELL_ON);
    v9x_ga102_rl_write(V9X_GA102_RL_ADDR_LOW,
                       V9X_GA102_REGION_START + V9X_GA102_RUNLIST);
    v9x_ga102_rl_write(V9X_GA102_RL_ADDR_HIGH, 0ul);
    v9x_ga102_rl_write(V9X_GA102_RL_COUNT, V9X_GA102_RUNLIST_COUNT);
    if (!v9x_ga102_wait_clear(V9X_GA102_RUNLIST_REGS + V9X_GA102_RL_INFO,
                              V9X_GA102_RL_INFO_PENDING)) {
        return 0;
    }
    v9x_ga102_write32(V9X_GA102_CHANNEL_REG, V9X_GA102_CHAN_START);
    v9x_ga102_rl_write(V9X_GA102_RL_DOORBELL, V9X_GA102_CHANNEL_ID);
    return 1;
}

/*
 * The first work on a new channel: the copy class bound, a line filled in
 * the scratch and copied beside itself. A channel that finishes but does
 * not draw right is as useless as one that never finishes, and the CPU can
 * still draw everything.
 */
static int v9x_ga102_check(void)
{
    volatile DWORD *line = v9x_ga102_region(V9X_GA102_REGION_SCRATCH);
    struct v9x_ga102_blt blt;
    v9x_u32 words[V9X_GA102_PUSH_MAX_WORDS];
    DWORD semaphore = V9X_GA102_REGION_START + V9X_GA102_SEMAPHORE;
    DWORD count;
    DWORD index;

    for (index = 0ul; index < V9X_GA102_CHECK_WORDS * 2ul; ++index) {
        line[index] = 0ul;
    }
    blt.source = V9X_GA102_REGION_START + V9X_GA102_REGION_SCRATCH;
    blt.dest = blt.source;
    blt.source_pitch = V9X_GA102_CHECK_WORDS * 4ul;
    blt.dest_pitch = V9X_GA102_CHECK_WORDS * 4ul;
    blt.width = V9X_GA102_CHECK_WORDS;
    blt.height = 1ul;
    blt.bytes_per_pixel = 4ul;
    blt.colour = V9X_GA102_CHECK_COLOUR;

    count = v9x_ga102_push_bind(words);
    count += v9x_ga102_push_fill(words + count, &blt, semaphore,
                                 v9x_ga102_serial + 1ul);
    v9x_ga102_submit(words, count);
    blt.dest += V9X_GA102_CHECK_WORDS * 4ul;
    count = v9x_ga102_push_copy(words, &blt, semaphore,
                                v9x_ga102_serial + 1ul);
    v9x_ga102_submit(words, count);
    if (!v9x_ga102_wait_pending(0ul)) {
        return 0;
    }
    for (index = 0ul; index < V9X_GA102_CHECK_WORDS * 2ul; ++index) {
        if (line[index] != V9X_GA102_CHECK_COLOUR) {
            return 0;
        }
    }
    return 1;
}

static int v9x_ga102_bring_up(void)
{
    volatile DWORD *region = v9x_ga102_region(0ul);
    DWORD vector;
    DWORD index;

    v9x_ga102_up = 0ul;
    if ((v9x_ga102_read32(V9X_GA102_PMC_BOOT_0) & V9X_GA102_BOOT_MASK) !=
            V9X_GA102_BOOT_GA102 ||
        (v9x_ga102_read32(V9X_GA102_BAR1_TABLE) &
         V9X_GA102_BAR1_TABLE_ON) != 0ul) {
        return 0;
    }
    vector = v9x_ga102_read32(V9X_GA102_COPY_VECTOR);
    if ((vector & V9X_GA102_REFUSED_MASK) == V9X_GA102_REFUSED ||
        (v9x_ga102_rl_read(V9X_GA102_RL_DOORBELL_EN) &
         V9X_GA102_REFUSED_MASK) == V9X_GA102_REFUSED) {
        return 0;
    }

    /* A channel left by an earlier load of this DLL, or by a mode set that
     * cleared its memory, still names the region about to be written. */
    if ((v9x_ga102_read32(V9X_GA102_CHANNEL_REG) != 0ul ||
         v9x_ga102_rl_read(V9X_GA102_RL_COUNT) != 0ul) &&
        !v9x_ga102_stop()) {
        return 0;
    }

    if (v9x_ga102_chan_build(V9X_GA102_REGION_START, 0ul,
                             V9X_GA102_FB_BYTES, V9X_GA102_CHANNEL_ID,
                             vector, v9x_ga102_structs,
                             V9X_GA102_STRUCT_WORDS) != V9X_STATUS_OK) {
        return 0;
    }
    for (index = V9X_GA102_HEAP_START;
         index < V9X_GA102_HEAP_START + V9X_GA102_HEAP_BYTES;
         index += V9X_GA102_PAGE_BYTES) {
        v9x_ga102_page_large(index, 0ul, v9x_ga102_structs +
                             V9X_GA102_PD0_ENTRY(index) / 4ul);
    }
    for (index = 0ul; index < V9X_GA102_STRUCT_WORDS; ++index) {
        region[index] = v9x_ga102_structs[index];
    }
    v9x_wc_drain();
    v9x_ga102_put = 0ul;
    v9x_ga102_serial = 0ul;
    v9x_ga102_started = 1ul;
    if (!v9x_ga102_start() || !v9x_ga102_check()) {
        return 0;
    }
    v9x_ga102_up = 1ul;
    return 1;
}

/*
 * The channel this DLL started is still there: the runlist names it, and
 * two words of the region are as built, the top directory's entry and the
 * runlist's first. A VBE mode set may clear the memory it reports, which
 * holds the region.
 */
static int v9x_ga102_state_holds(void)
{
    return v9x_ga102_up != 0ul &&
        v9x_ga102_rl_read(V9X_GA102_RL_ADDR_LOW) ==
            V9X_GA102_REGION_START + V9X_GA102_RUNLIST &&
        *v9x_ga102_region(V9X_GA102_PD3) ==
            v9x_ga102_structs[V9X_GA102_PD3 / 4ul] &&
        *v9x_ga102_region(V9X_GA102_RUNLIST) ==
            v9x_ga102_structs[V9X_GA102_RUNLIST / 4ul];
}

static void v9x_ga102_fault_line(HANDLE file, const char *key, DWORD value)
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

/* The engine's state at the first give-up, the registers V9XGACH.EXE
 * reports by the same names. */
static void v9x_ga102_write_fault(DWORD code)
{
    static const struct {
        const char *key;
        DWORD reg;
    } regs[] = {
        { "Boot0", V9X_GA102_PMC_BOOT_0 },
        { "CopyVector", V9X_GA102_COPY_VECTOR },
        { "RunlistAddress", V9X_GA102_RUNLIST_REGS + 0x080ul },
        { "RunlistCount", V9X_GA102_RUNLIST_REGS + 0x088ul },
        { "RunlistInfo", V9X_GA102_RUNLIST_REGS + 0x08cul },
        { "Preempt", V9X_GA102_RUNLIST_REGS + 0x098ul },
        { "RunlistIntr", V9X_GA102_RUNLIST_REGS + 0x100ul },
        { "Engine", V9X_GA102_RUNLIST_REGS + 0x200ul },
        { "DoorbellEnable", V9X_GA102_RUNLIST_REGS + 0x300ul },
        { "Channel", V9X_GA102_CHANNEL_REG },
        { "HostIntr0", V9X_GA102_PBDMA_INTR_0 },
        { "HostChannel", V9X_GA102_PBDMA_REGS + 0x120ul },
        { "HostIntr1", V9X_GA102_PBDMA_INTR_1 },
        { "HostStatus", V9X_GA102_PBDMA_REGS + 0x15cul },
        { "Fault80", 0xb83080ul },
        { "Fault84", 0xb83084ul },
        { "Fault88", 0xb83088ul },
        { "Fault8C", 0xb8308cul },
        { "Fault90", 0xb83090ul },
        { "Fault94", 0xb83094ul }
    };
    HANDLE file;
    DWORD index;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    file = v9x_debug_file(V9X_GA102_FAULT_PATH, FILE_SHARE_READ,
                          CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_ga102_fault_line(file, "Code", code);
    v9x_ga102_fault_line(file, "Serial", v9x_ga102_serial);
    v9x_ga102_fault_line(file, "Put", v9x_ga102_put);
    v9x_ga102_fault_line(file, "Semaphore",
                         *v9x_ga102_region(V9X_GA102_SEMAPHORE));
    v9x_ga102_fault_line(file, "GpGet",
                         *v9x_ga102_region(V9X_GA102_USERD +
                                           V9X_GA102_USERD_GP_GET));
    for (index = 0ul; index < sizeof(regs) / sizeof(regs[0]); ++index) {
        v9x_ga102_fault_line(file, regs[index].key,
                             v9x_ga102_read32(regs[index].reg));
    }
    CloseHandle(file);
}

/* The CPU draws from here on, so the engine must not finish something over
 * it later: a channel this DLL started is stopped too. Not otherwise: a
 * bring-up refused by the chip's identity must write nothing to it. */
static void v9x_ga102_give_up(DWORD code)
{
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_ga102_write_fault(code);
        v9x_trace_flush_fault(code, V9X_GA102_RUNLIST_REGS);
    }
    if (v9x_ga102_started != 0ul) {
        (void)v9x_ga102_stop();
    }
    v9x_hal->engine.flags &= ~(V9X_DD_ENGINE_VALID |
                               V9X_DD_ENGINE_STATUS_VALIDATED);
}

static int v9x_ga102_validate(void)
{
    if (!v9x_ga102_ready()) {
        return 0;
    }
    /* Nothing is issued in this mode, so there is nothing to bring up and
     * nothing for a CPU access to wait on (eng_nv3.c says what answering
     * "invalid" here cost). */
    if (!v9x_ga102_draws()) {
        return 1;
    }
    /* An Enable clears the validated flag (dd16.c republishes the record);
     * a channel that is still whole is kept. */
    if (v9x_ga102_state_holds()) {
        v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;
        return 1;
    }
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_STATUS_VALIDATED;
    if (!v9x_ga102_bring_up()) {
        v9x_ga102_give_up(V9X_GA102_FAULT_BRING_UP);
        return 0;
    }
    ++v9x_hal->engine.reset_count;
    v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;
    return 1;
}

static int v9x_ga102_validated(void)
{
    return v9x_ga102_ready() &&
        (!v9x_ga102_draws() ||
         (v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul);
}

/* The copy channel alone; validate() first. */
static int v9x_ga102_drain(int wait)
{
    if (!v9x_ga102_draws()) {
        return 1;
    }
    if (wait && v9x_fault_injected()) {
        ++v9x_hal->engine.idle_timeouts;
        v9x_trace_flush_fault(V9X_GA102_FAULT_IDLE, V9X_GA102_RUNLIST_REGS);
        return 0;
    }
    if (v9x_ga102_pending() == 0ul) {
        v9x_ga102_queued = 0ul;
        return 1;
    }
    if (!wait) {
        return 0;
    }
    if (!v9x_ga102_wait_pending(0ul)) {
        v9x_ga102_give_up(V9X_GA102_FAULT_IDLE);
        return 0;
    }
    v9x_ga102_queued = 0ul;
    return 1;
}

int v9x_ga102_copies_done(void)
{
    return v9x_ga102_queued == 0ul ||
           (v9x_ga102_validate() && v9x_ga102_drain(1));
}

/*
 * Both channels, and every mode: Direct3D draws to copies of its own, which
 * go back to the surfaces first. That is waited for even when the caller
 * would rather not, since there is no asking the engine to go on with it
 * later.
 */
static int v9x_ga102_wait_idle(int wait)
{
    if (!v9x_ga102_validate()) {
        return 0;
    }
    (void)v9x_d3d_ga102_resolve();
    return v9x_ga102_drain(wait);
}

/* CANBLT is the non-blocking idle poll, as on the Trio. */
static int v9x_ga102_can_blt(void)
{
    return v9x_ga102_wait_idle(0);
}

/* Room for one more entry: V9X_BLT_DONE, _BUSY for a caller that will not
 * wait, or _DECLINED once the engine has been given up. */
static int v9x_ga102_room(int wait)
{
    if (v9x_ga102_pending() < V9X_GA102_QUEUE_MAX) {
        return V9X_BLT_DONE;
    }
    if (!wait) {
        return V9X_BLT_BUSY;
    }
    if (!v9x_ga102_wait_pending(V9X_GA102_QUEUE_MAX - 1ul)) {
        v9x_ga102_give_up(V9X_GA102_FAULT_IDLE);
        return V9X_BLT_DECLINED;
    }
    return V9X_BLT_DONE;
}

/*
 * A DirectDraw rectangle as an address and pitch. Refused unless every byte
 * of it lies in the memory the engine may touch (ga102_fb.h).
 */
static int v9x_ga102_place(const V9X_DD_SURFACE_LCL *surface, DWORD offset,
                           const LONG *rect, DWORD bytes_per_pixel,
                           v9x_u32 *address, v9x_u32 *pitch)
{
    DWORD line;
    DWORD lines;
    DWORD start;

    if (surface == 0 || surface->lpGbl == 0 ||
        surface->lpGbl->lPitch <= 0l || rect[0] < 0l || rect[1] < 0l ||
        rect[2] <= rect[0] || rect[3] <= rect[1] ||
        offset >= V9X_GA102_MAP_BYTES) {
        return 0;
    }
    *pitch = (DWORD)surface->lpGbl->lPitch;
    /* So the sums below cannot wrap. */
    if (*pitch > 0x10000ul || rect[3] > 0x4000l ||
        (DWORD)rect[2] > *pitch / bytes_per_pixel) {
        return 0;
    }
    line = (DWORD)(rect[2] - rect[0]) * bytes_per_pixel;
    lines = (DWORD)(rect[3] - rect[1]);
    start = offset + (DWORD)rect[1] * *pitch +
            (DWORD)rect[0] * bytes_per_pixel;
    if (v9x_ga102_surface_fits(start, (lines - 1ul) * *pitch + line) == 0u) {
        return 0;
    }
    *address = start;
    return 1;
}

static int v9x_ga102_fill(V9X_DDHAL_BLTDATA *data, DWORD offset,
                          DWORD bytes_per_pixel, int wait)
{
    struct v9x_ga102_blt blt;
    v9x_u32 words[V9X_GA102_PUSH_MAX_WORDS];
    DWORD count;
    int room;

    if (data == 0 || !v9x_ga102_validate()) {
        return V9X_BLT_DECLINED;
    }
    /* A Z buffer is the graphics engine's, tiled, in memory DirectDraw does
     * not know of: its fills are draws, in every mode. */
    if (data->lpDDDestSurface != 0 &&
        (data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        return v9x_d3d_ga102_depth_fill(data->lpDDDestSurface, data->rDest,
                                        data->bltFX.dwFillColor, 0ul);
    }
    v9x_d3d_ga102_target_written(offset);
    (void)v9x_d3d_ga102_resolve();
    if (!v9x_ga102_draws() ||
        !v9x_ga102_place(data->lpDDDestSurface, offset, data->rDest,
                         bytes_per_pixel, &blt.dest, &blt.dest_pitch)) {
        return V9X_BLT_DECLINED;
    }
    blt.source = blt.dest;
    blt.source_pitch = blt.dest_pitch;
    blt.width = (DWORD)(data->rDest[2] - data->rDest[0]);
    blt.height = (DWORD)(data->rDest[3] - data->rDest[1]);
    blt.bytes_per_pixel = bytes_per_pixel;
    blt.colour = data->bltFX.dwFillColor;
    room = v9x_ga102_room(wait);
    if (room != V9X_BLT_DONE) {
        return room;
    }
    count = v9x_ga102_push_fill(words, &blt, V9X_GA102_REGION_START +
                                V9X_GA102_SEMAPHORE,
                                v9x_ga102_serial + 1ul);
    if (count == 0ul) {
        return V9X_BLT_DECLINED;
    }
    v9x_ga102_submit(words, count);
    v9x_present_note_submission();
    return V9X_BLT_DONE;
}

/* A D24S8 buffer's depth or stencil alone; nothing else is filled so. */
static int v9x_ga102_fill_masked(V9X_DDHAL_BLTDATA *data, DWORD offset,
                                 DWORD mask, int wait)
{
    (void)offset;
    (void)wait;
    if (data == 0 || mask == 0ul || data->lpDDDestSurface == 0 ||
        (data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) == 0ul ||
        !v9x_ga102_validate()) {
        return V9X_BLT_DECLINED;
    }
    return v9x_d3d_ga102_depth_fill(data->lpDDDestSurface, data->rDest,
                                    data->bltFX.dwFillColor, mask);
}

/* One band into the scratch and out again, in one ring entry: the methods
 * run in order, and the probe's overlap cases ran this way. */
static DWORD v9x_ga102_band_words(v9x_u32 *words,
                                  const struct v9x_ga102_blt *band,
                                  DWORD scratch_pitch)
{
    struct v9x_ga102_blt part = *band;
    DWORD count;

    part.dest = V9X_GA102_REGION_START + V9X_GA102_REGION_SCRATCH;
    part.dest_pitch = scratch_pitch;
    count = v9x_ga102_push_copy(words, &part, 0ul, 0ul);
    part = *band;
    part.source = V9X_GA102_REGION_START + V9X_GA102_REGION_SCRATCH;
    part.source_pitch = scratch_pitch;
    return count + v9x_ga102_push_copy(words + count, &part,
                                       V9X_GA102_REGION_START +
                                       V9X_GA102_SEMAPHORE,
                                       v9x_ga102_serial + 1ul);
}

static int v9x_ga102_copy(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                          DWORD destination_offset, DWORD bytes_per_pixel,
                          int wait)
{
    struct v9x_ga102_blt blt;
    struct v9x_ga102_blt band;
    v9x_u32 words[V9X_GA102_PUSH_MAX_WORDS];
    v9x_u32 scratch_pitch;
    DWORD count;
    DWORD index;
    int room;

    if (data == 0 || !v9x_ga102_validate()) {
        return V9X_BLT_DECLINED;
    }
    (void)v9x_d3d_ga102_resolve();
    if (!v9x_ga102_draws() ||
        !v9x_ga102_place(data->lpDDSrcSurface, source_offset, data->rSrc,
                         bytes_per_pixel, &blt.source, &blt.source_pitch) ||
        !v9x_ga102_place(data->lpDDDestSurface, destination_offset,
                         data->rDest, bytes_per_pixel, &blt.dest,
                         &blt.dest_pitch)) {
        return V9X_BLT_DECLINED;
    }
    blt.width = (DWORD)(data->rSrc[2] - data->rSrc[0]);
    blt.height = (DWORD)(data->rSrc[3] - data->rSrc[1]);
    blt.bytes_per_pixel = bytes_per_pixel;
    blt.colour = 0ul;
    /* The core has checked that the rectangles are the same size. */
    room = v9x_ga102_room(wait);
    if (room != V9X_BLT_DONE) {
        return room;
    }

    if (v9x_ga102_blt_overlaps(&blt) == V9X_FALSE) {
        count = v9x_ga102_push_copy(words, &blt, V9X_GA102_REGION_START +
                                    V9X_GA102_SEMAPHORE,
                                    v9x_ga102_serial + 1ul);
        if (count == 0ul) {
            return V9X_BLT_DECLINED;
        }
        v9x_ga102_submit(words, count);
        v9x_present_note_submission();
        return V9X_BLT_DONE;
    }

    /* At most 25 bands: the heap is 46 MiB and the scratch 1.9. They all
     * fit the ring's margin, so a copy is never left half done. */
    for (index = 0ul;
         v9x_ga102_band(&blt, V9X_GA102_SCRATCH_BYTES, index, &band,
                        &scratch_pitch) != V9X_FALSE; ++index) {
        count = v9x_ga102_band_words(words, &band, scratch_pitch);
        v9x_ga102_submit(words, count);
    }
    if (index == 0ul) {
        return V9X_BLT_DECLINED;
    }
    v9x_present_note_submission();
    return V9X_BLT_DONE;
}

/* The 3D half. What is queued here is finished first, so the two engines
 * are never started and drawing at once. */
static void v9x_ga102_direct3d_used(void)
{
    if (!v9x_ga102_ready()) {
        return;
    }
    (void)v9x_ga102_wait_idle(1);
    v9x_ga102_3d_use();
}

/* No Direct3D without NVIDIA's files, or after the engine failed. */
static DWORD v9x_ga102_caps_withheld(void)
{
    return v9x_ga102_3d_possible() ? 0ul : V9X_DD_ENGINE_CAP_D3D;
}

const V9X_ENGINE32_OPS v9x_engine32_ga102 = {
    v9x_ga102_ready,
    v9x_ga102_validate,
    v9x_ga102_validated,
    v9x_ga102_can_blt,
    v9x_ga102_wait_idle,
    v9x_ga102_fill,
    v9x_ga102_copy,
    0ul,                    /* surface_align */
    v9x_ga102_fill_masked,
    v9x_ga102_direct3d_used,
    v9x_ga102_caps_withheld
};
