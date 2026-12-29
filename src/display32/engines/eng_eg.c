/*
 * AMD Evergreen async DMA engine for V9XHAL.DLL: DirectDraw solid fill and
 * screen copy.
 *
 * Evergreen has no fixed-function 2D engine. The DMA engine copies and fills
 * linear runs of VRAM, so a rectangle is one packet a row
 * (src\chipsets\ati\evergreen\eg_dma.c, host-tested), queued on a ring in
 * VRAM and executed without microcode. Every packet kind used here ran
 * byte-exact on M-BXMFA8's HD 5450
 * (docs\decisions\2026-10-26-cedar-dma-write-probe.md).
 *
 * The 16-bit side had the mini-VDD map the 128 KiB register window and a
 * 64 KiB ring window at BAR0 + 240 MiB, past the 16 MiB heap (cedar_hw16.c).
 * VRAM is linear behind BAR0 from MC_VM_FB_LOCATION's start, so a heap
 * offset's GPU address is that start, plus the desktop's offset into BAR0,
 * plus the offset; the ring's is the start plus 240 MiB. BAR0 is 256 MiB
 * aligned (checked by the 16-bit side), so the desktop's offset into it is
 * its physical address's low 28 bits. The start is a 40-bit address: 0 on
 * M-BXMFA8's Cedar, F_00000000 on M-D7TFW4's Caicos
 * (docs\decisions\2026-10-31-caicos-register-probe.md). Its bits 39:32
 * ride in every packet and in DMA_RB_BASE; the low halves here never carry
 * into them (v9x_eg_fb_start). The HD 6250's start has four more bits in
 * MC_FUS_VM_FB_OFFSET (v9x_eg_fusion_fb_start), not yet read on one.
 *
 * Once per mode, validation stops the ring, pulses the DMA block's soft
 * reset and starts the ring as Linux r600_dma_resume does, without
 * read-pointer writeback or interrupts. The probe found that a ring stopped
 * the r600_dma_stop way leaves the engine unable to run the next one until
 * that reset. It then runs a fence through the ring and claims the engine
 * only if the fence lands.
 *
 * Work is queued, not waited for: a fill or copy returns once its packets
 * are in the ring. Idle is the read pointer at the write pointer with
 * SRBM_STATUS2's DMA_BUSY clear; DMA_STATUS_REG's bit 0 is not an idle flag
 * on this part (same record). The CPU wrote the ring, and may have written a
 * source surface, through BAR0, so HDP is flushed before the write pointer
 * moves; it is flushed again when the engine goes idle having drawn, before
 * the CPU reads what it drew, as the probe did.
 *
 * There is no recovery path yet. A timeout raises idle_timeouts, gives the
 * engine up for the rest of the mode and declines the operation to the CPU.
 */
#include "ddhal_internal.h"
#include "velocity9x/ati_mach64.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/eg_dma.h"
#include "velocity9x/eg_3d.h"

/* Bounded busy-wait. The probe's fences landed within 3 polls; this bound
 * only has to tell slow from stuck. */
#define V9X_EG_WAIT_SPINS 0x00200000ul

/* CANBLT's non-blocking poll. */
#define V9X_EG_QUICK_READS 16ul

/* Register reads standing in for evergreen_gpu_soft_reset's udelay(50):
 * an uncached PCIe read takes on the order of a microsecond. */
#define V9X_EG_RESET_DELAY_READS 2000ul

/* BAR0 is 256 MiB aligned: a physical address's offset into it. */
#define V9X_EG_BAR0_OFFSET_MASK 0x0ffffffful

/* The validation fence's value. */
#define V9X_EG_FENCE_VALUE 0x45474453ul /* "EGDS" */

/* Packets staged before they go into the ring at once. */
#define V9X_EG_STAGE_DWORDS 256ul

/* Fault-trace tag: "EG2D". */
#define V9X_EG_FAULT_TAG 0x45473244ul

/* One engine, so one set of statics: V9XHAL's statics are shared by every
 * process, which is what this needs. The write pointer is in dwords. */
static DWORD v9x_eg_wptr;
/* Dwords put since the engine was last seen idle (V9X_EG_DMA_RING_FULL). */
static DWORD v9x_eg_outstanding;
static DWORD v9x_eg_gpu_high;
static DWORD v9x_eg_heap_gpu;
static DWORD v9x_eg_ring_gpu;
static int v9x_eg_dirty;
/* The refusal's record is written once: every blit asks again. */
static int v9x_eg_refusal_recorded;

static int v9x_eg_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_EVERGREEN &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.mapped_aperture_bytes >= V9X_EG_MMIO_BYTES &&
        v9x_hal->engine.ring_linear_base != 0ul &&
        v9x_hal->engine.ring_bytes >= V9X_EG_RING_WINDOW_BYTES;
}

static DWORD v9x_eg_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_eg_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

static volatile DWORD *v9x_eg_ring(void)
{
    return (volatile DWORD *)v9x_hal->engine.ring_linear_base;
}

static void v9x_eg_delay(void)
{
    DWORD reads;

    for (reads = 0ul; reads < V9X_EG_RESET_DELAY_READS; ++reads) {
        (void)v9x_eg_read32(V9X_EG_SRBM_STATUS2);
    }
}

static void v9x_eg_hdp_flush(void)
{
    v9x_eg_write32(V9X_EG_HDP_MEM_COHERENCY_FLUSH, 1ul);
}

/* Non-zero once the read pointer has reached the write pointer and the
 * block says it is not busy, within the given reads. */
static int v9x_eg_poll_idle(DWORD reads)
{
    DWORD wptr_bytes = v9x_eg_wptr * 4ul;

    while (reads-- != 0ul) {
        if (v9x_eg_read32(V9X_EG_DMA_RB_RPTR) == wptr_bytes &&
            (v9x_eg_read32(V9X_EG_SRBM_STATUS2) & V9X_EG_DMA_BUSY) == 0ul) {
            v9x_eg_outstanding = 0ul;
            return 1;
        }
    }
    return 0;
}

/* Moves the write pointer to the engine, after the CPU's writes are out of
 * the write-combining buffers and through HDP. */
static void v9x_eg_kick(void)
{
    v9x_wc_drain();
    v9x_eg_hdp_flush();
    v9x_eg_write32(V9X_EG_DMA_RB_WPTR, v9x_eg_wptr * 4ul);
}

/*
 * Puts count dwords into the ring, padded with NOPs to the 16-dword
 * boundary Linux keeps, and starts them. At the end of the ring the rest is
 * NOPs, the write pointer wraps to 0, and nothing more is written until the
 * engine has read up to it. Non-zero on success.
 */
static int v9x_eg_submit(const v9x_u32 *dwords, DWORD count)
{
    volatile DWORD *ring = v9x_eg_ring();
    DWORD needed = count + v9x_eg_dma_pad(count);
    DWORD tail;
    DWORD index;

    if (count > V9X_EG_STAGE_DWORDS) {
        return 0;
    }
    tail = v9x_eg_wptr + needed > V9X_EG_RING_DWORDS ?
           V9X_EG_RING_DWORDS - v9x_eg_wptr : 0ul;
    /* Never a whole lap the engine has not read: its pointers would be
     * equal again, which says empty (V9X_EG_DMA_RING_FULL). */
    if (V9X_EG_DMA_RING_FULL(v9x_eg_outstanding, tail + needed,
                             V9X_EG_RING_DWORDS) &&
        !v9x_eg_poll_idle(V9X_EG_WAIT_SPINS)) {
        return 0;
    }
    /* The write pointer is always on the 16-dword boundary, and a stage
     * fits the ring many times, so after a wrap there is room. */
    if (tail != 0ul) {
        while (v9x_eg_wptr < V9X_EG_RING_DWORDS) {
            ring[v9x_eg_wptr++] = V9X_EG_DMA_NOP;
        }
        v9x_eg_wptr = 0ul;
        v9x_eg_outstanding += tail;
        v9x_eg_kick();
        if (!v9x_eg_poll_idle(V9X_EG_WAIT_SPINS)) {
            return 0;
        }
    }
    for (index = 0ul; index < count; ++index) {
        ring[v9x_eg_wptr + index] = dwords[index];
    }
    for (index = v9x_eg_wptr + count;
         (index % V9X_EG_DMA_ALIGN_DWORDS) != 0ul; ++index) {
        ring[index] = V9X_EG_DMA_NOP;
    }
    /* A submission ending exactly at the ring's end leaves the position
     * at 0, not at the ring's size, which the register cannot hold. Then,
     * as after the wrap above, the engine must finish the lap before the
     * next submission writes over its start. */
    v9x_eg_wptr = v9x_eg_dma_ring_advance(v9x_eg_wptr, count);
    v9x_eg_outstanding += needed;
    v9x_eg_kick();
    if (v9x_eg_wptr == 0ul && !v9x_eg_poll_idle(V9X_EG_WAIT_SPINS)) {
        return 0;
    }
    return 1;
}

static int v9x_eg_validated(void)
{
    return v9x_eg_ready() &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul;
}

/* evergreen_gpu_soft_reset for the DMA block alone: ring off, a wait, the
 * reset bit set and read back, a wait, cleared and read back, a wait.
 * Linux also stops the memory controller around it; the probe did not and
 * the display was unharmed. */
static void v9x_eg_reset(void)
{
    DWORD value;

    v9x_eg_write32(V9X_EG_DMA_RB_CNTL,
                   v9x_eg_read32(V9X_EG_DMA_RB_CNTL) & ~V9X_EG_DMA_RB_ENABLE);
    v9x_eg_delay();
    value = v9x_eg_read32(V9X_EG_SRBM_SOFT_RESET) | V9X_EG_SOFT_RESET_DMA;
    v9x_eg_write32(V9X_EG_SRBM_SOFT_RESET, value);
    (void)v9x_eg_read32(V9X_EG_SRBM_SOFT_RESET);
    v9x_eg_delay();
    v9x_eg_write32(V9X_EG_SRBM_SOFT_RESET, value & ~V9X_EG_SOFT_RESET_DMA);
    (void)v9x_eg_read32(V9X_EG_SRBM_SOFT_RESET);
    v9x_eg_delay();
}

static void v9x_eg_write_record(void);

/* The state behind a refused validation, for a chip nobody here has run:
 * the engine then draws nothing and leaves no other trace. Answers 0, for
 * the caller to return. */
static int v9x_eg_refuse(void)
{
    if (!v9x_eg_refusal_recorded) {
        v9x_eg_refusal_recorded = 1;
        v9x_eg_write_record();
    }
    return 0;
}

/* The HD 6250 (Palm), a Fusion chip: Cedar's engine, with its memory's
 * start and size kept as eg_dma.h's V9X_EG_FUS_* describe. It carries no
 * identity bit, so its PCI id tells it, as in eg_cp.c. */
static int v9x_eg_palm(void)
{
    return v9x_hal->engine.pci_device == (DWORD)V9X_PCI_DEVICE_PALM_9804;
}

/*
 * Once per mode: the window must be this card's and the window's address
 * must not carry out of its low half; the block is reset, the ring started,
 * and a fence run through it. Any refusal leaves the engine unclaimed and
 * DirectDraw on the CPU.
 */
static int v9x_eg_validate(void)
{
    volatile DWORD *ring;
    v9x_u32 fence[V9X_EG_DMA_FENCE_DWORDS];
    DWORD location;
    v9x_u32 fb_high;
    v9x_u32 fb_low;
    v9x_status status;
    DWORD spins;

    if (!v9x_eg_ready()) {
        return 0;
    }
    if ((v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul) {
        return 1;
    }
    /* The 16-bit side's mini-VDD refused anything outside either range; this
     * holds the chip to its own unit. */
    if (!v9x_eg_memsize_valid(v9x_eg_read32(V9X_EG_CONFIG_MEMSIZE),
                              v9x_eg_palm())) {
        return v9x_eg_refuse();
    }
    location = v9x_eg_read32(V9X_EG_MC_VM_FB_LOCATION);
    if (v9x_eg_palm()) {
        status = v9x_eg_fusion_fb_start(
            location, v9x_eg_read32(V9X_EG_MC_FUS_VM_FB_OFFSET), &fb_high,
            &fb_low);
    } else {
        status = v9x_eg_fb_start(location, &fb_high, &fb_low);
    }
    if (status != V9X_STATUS_OK) {
        return v9x_eg_refuse();
    }
    v9x_eg_gpu_high = fb_high;
    v9x_eg_heap_gpu = fb_low +
        (v9x_hal->fb.physical_base & V9X_EG_BAR0_OFFSET_MASK);
    v9x_eg_ring_gpu = fb_low + V9X_EG_RING_WINDOW_OFFSET;

    /* Trinity's engine clock as its VBIOS allows at the boot voltage,
     * before any engine of this mode starts (tn_clock_apply.c); a table
     * that stopped part way leaves the engine unclaimed. */
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_EG_TRINITY) != 0ul) {
        if (!v9x_tn_clocks_apply()) {
            return 0;
        }
    } else if (!v9x_eg_palm()) {
        /* Not Palm: its clocks go through the APU's own power management
         * (Linux's sumo_dpm.c), not the discrete cards' tables, and stay
         * as the BIOS set them.
         *
         * The discrete rows' VDDC and clocks as their VBIOS's PowerPlay
         * performance state gives them (eg_clock_apply.c), the same way. */
        if (!v9x_eg_clocks_apply(v9x_hal->engine.pci_device)) {
            return 0;
        }
    }

    v9x_eg_reset();

    /* r600_dma_resume's order, without writeback or interrupts: DMA_CNTL's
     * context-empty interrupt, which the BIOS leaves set, is cleared because
     * nothing here services it. */
    v9x_eg_write32(V9X_EG_DMA_SEM_INCOMPLETE, 0ul);
    v9x_eg_write32(V9X_EG_DMA_SEM_WAIT_FAIL, 0ul);
    v9x_eg_write32(V9X_EG_DMA_RB_CNTL,
                   V9X_EG_RING_LOG2_DWORDS << V9X_EG_DMA_RB_SIZE_SHIFT);
    v9x_eg_write32(V9X_EG_DMA_RB_RPTR, 0ul);
    v9x_eg_write32(V9X_EG_DMA_RB_WPTR, 0ul);
    v9x_eg_write32(V9X_EG_DMA_RB_RPTR_ADDR_HI, 0ul);
    v9x_eg_write32(V9X_EG_DMA_RB_RPTR_ADDR_LO, 0ul);
    v9x_eg_write32(V9X_EG_DMA_RB_BASE,
                   v9x_eg_dma_ring_base(v9x_eg_gpu_high, v9x_eg_ring_gpu));
    v9x_eg_write32(V9X_EG_DMA_IB_CNTL, V9X_EG_DMA_IB_ENABLE);
    v9x_eg_write32(V9X_EG_DMA_CNTL,
                   v9x_eg_read32(V9X_EG_DMA_CNTL) &
                   ~V9X_EG_CTXEMPTY_INT_ENABLE);
    /* Trinity runs Cayman's bring-up, cayman_dma_resume, which leaves
     * DMA_MODE alone; r600_dma_resume writes it from RV770 on. */
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_EG_TRINITY) == 0ul) {
        v9x_eg_write32(V9X_EG_DMA_MODE, 1ul);
    }
    v9x_eg_wptr = 0ul;
    v9x_eg_outstanding = 0ul;

    ring = v9x_eg_ring();
    ring[V9X_EG_RING_FENCE_OFFSET / 4ul] = 0ul;
    v9x_eg_hdp_flush();
    v9x_eg_write32(V9X_EG_DMA_RB_CNTL,
                   (V9X_EG_RING_LOG2_DWORDS << V9X_EG_DMA_RB_SIZE_SHIFT) |
                   V9X_EG_DMA_RB_ENABLE);

    (void)v9x_eg_dma_fence(v9x_eg_gpu_high,
                           v9x_eg_ring_gpu + V9X_EG_RING_FENCE_OFFSET,
                           V9X_EG_FENCE_VALUE, fence);
    if (!v9x_eg_submit(fence, V9X_EG_DMA_FENCE_DWORDS)) {
        return v9x_eg_refuse();
    }
    for (spins = 0ul; spins < V9X_EG_WAIT_SPINS; ++spins) {
        if (ring[V9X_EG_RING_FENCE_OFFSET / 4ul] == V9X_EG_FENCE_VALUE) {
            break;
        }
    }
    if (spins == V9X_EG_WAIT_SPINS || !v9x_eg_poll_idle(V9X_EG_WAIT_SPINS)) {
        /* Before the reset, which clears what the record reads. */
        (void)v9x_eg_refuse();
        v9x_eg_reset();
        return 0;
    }
    v9x_eg_dirty = 0;
    v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;
    return 1;
}

/*
 * The first timeout's state, beside the fault trace, which names the
 * timeout but not why the engine stopped: the DMA block's registers, the
 * CP's pointers (the two engines share VRAM), and the whole ring.
 * M-BXMFA8 timed out once in 3DMark 2000's Game 1, on the depth fill
 * before a draw (boot 27), and left nothing else to read.
 * DMA_STATUS_REG is evergreend.h's. A refused validation writes it too, so
 * it also has the memory controller's words and D1's surface: that address
 * is the desktop's, and HeapGpu should equal it.
 */
#define V9X_EG_DMA_LOG_PATH      V9X_DIAG_PATH("V9XEGDMA.TXT")
#define V9X_EG_DMA_STATUS_REG    0xd034ul
/* eg_scanout.c's D1 primary surface address, low and high. */
#define V9X_EG_LOG_D1_SURFACE    0x6810ul
#define V9X_EG_LOG_D1_SURFACE_HI 0x681cul

static void v9x_eg_log_text(HANDLE file, const char *text)
{
    DWORD written;
    DWORD length = 0ul;

    while (text[length] != '\0') {
        ++length;
    }
    (void)WriteFile(file, text, length, &written, 0);
}

static void v9x_eg_log_hex(HANDLE file, const char *key, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[12];
    DWORD index;

    v9x_eg_log_text(file, key);
    for (index = 0ul; index < 8ul; ++index) {
        text[index] = digits[(value >> ((7ul - index) * 4ul)) & 0xful];
    }
    text[8] = '\r';
    text[9] = '\n';
    text[10] = '\0';
    v9x_eg_log_text(file, text);
}

static void v9x_eg_write_record(void)
{
    volatile DWORD *ring = v9x_eg_ring();
    HANDLE file;
    DWORD index;

    file = v9x_debug_file(V9X_EG_DMA_LOG_PATH, FILE_SHARE_READ, CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_eg_log_text(file, "[EvergreenDma]\r\n");
    v9x_eg_log_hex(file, "WptrBytes=", v9x_eg_wptr * 4ul);
    v9x_eg_log_hex(file, "DMA_RB_RPTR=", v9x_eg_read32(V9X_EG_DMA_RB_RPTR));
    v9x_eg_log_hex(file, "DMA_RB_WPTR=", v9x_eg_read32(V9X_EG_DMA_RB_WPTR));
    v9x_eg_log_hex(file, "DMA_RB_CNTL=", v9x_eg_read32(V9X_EG_DMA_RB_CNTL));
    v9x_eg_log_hex(file, "DMA_RB_BASE=", v9x_eg_read32(V9X_EG_DMA_RB_BASE));
    v9x_eg_log_hex(file, "DMA_CNTL=", v9x_eg_read32(V9X_EG_DMA_CNTL));
    v9x_eg_log_hex(file, "DMA_STATUS_REG=",
                   v9x_eg_read32(V9X_EG_DMA_STATUS_REG));
    v9x_eg_log_hex(file, "DMA_SEM_INCOMPLETE=",
                   v9x_eg_read32(V9X_EG_DMA_SEM_INCOMPLETE));
    v9x_eg_log_hex(file, "DMA_SEM_WAIT_FAIL=",
                   v9x_eg_read32(V9X_EG_DMA_SEM_WAIT_FAIL));
    v9x_eg_log_hex(file, "SRBM_STATUS2=", v9x_eg_read32(V9X_EG_SRBM_STATUS2));
    v9x_eg_log_hex(file, "GRBM_STATUS=", v9x_eg_read32(V9X_EG_GRBM_STATUS));
    v9x_eg_log_hex(file, "CP_RB_RPTR=", v9x_eg_read32(V9X_EG_CP_RB_RPTR));
    v9x_eg_log_hex(file, "CP_RB_WPTR=", v9x_eg_read32(V9X_EG_CP_RB_WPTR));
    v9x_eg_log_hex(file, "GpuHigh=", v9x_eg_gpu_high);
    v9x_eg_log_hex(file, "HeapGpu=", v9x_eg_heap_gpu);
    v9x_eg_log_hex(file, "RingGpu=", v9x_eg_ring_gpu);
    v9x_eg_log_hex(file, "CONFIG_MEMSIZE=",
                   v9x_eg_read32(V9X_EG_CONFIG_MEMSIZE));
    v9x_eg_log_hex(file, "MC_VM_FB_LOCATION=",
                   v9x_eg_read32(V9X_EG_MC_VM_FB_LOCATION));
    if (v9x_eg_palm()) {
        v9x_eg_log_hex(file, "MC_FUS_VM_FB_OFFSET=",
                       v9x_eg_read32(V9X_EG_MC_FUS_VM_FB_OFFSET));
    }
    v9x_eg_log_hex(file, "D1SurfaceHigh=",
                   v9x_eg_read32(V9X_EG_LOG_D1_SURFACE_HI));
    v9x_eg_log_hex(file, "D1Surface=", v9x_eg_read32(V9X_EG_LOG_D1_SURFACE));
    v9x_eg_log_text(file, "[Ring]\r\n");
    for (index = 0ul; index < V9X_EG_RING_DWORDS; ++index) {
        v9x_eg_log_hex(file, "", ring[index]);
    }
    CloseHandle(file);
}

/*
 * A real timeout gives up on the engine for the rest of the mode, as the
 * Rage 128's does: the descriptor is invalidated, so v9x_engine32() answers
 * none, blits and fills fall to the CPU, and Lock's drain completes rather
 * than answering WASSTILLDRAWING for ever. The fault trace and the record
 * are written on the first timeout only.
 */
static int v9x_eg_dma_idle(int wait)
{
    DWORD reads;

    if (!v9x_eg_validate()) {
        return 0;
    }
    if (wait && v9x_fault_injected()) {
        ++v9x_hal->engine.idle_timeouts;
        v9x_trace_flush_fault(V9X_EG_FAULT_TAG, V9X_EG_DMA_RB_RPTR);
        return 0;
    }
    reads = wait ? V9X_EG_WAIT_SPINS : V9X_EG_QUICK_READS;
    if (v9x_eg_poll_idle(reads)) {
        if (v9x_eg_dirty) {
            v9x_eg_hdp_flush();
            v9x_eg_dirty = 0;
        }
        return 1;
    }
    if (!wait) {
        return 0;
    }
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_eg_write_record();
        v9x_trace_flush_fault(V9X_EG_FAULT_TAG, V9X_EG_DMA_RB_RPTR);
    }
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
    return 0;
}

/* Idle for whatever needs the drawing: the DMA engine's work, and the
 * CP's (eg_cp.c), which shares the same VRAM. */
static int v9x_eg_wait_idle(int wait)
{
    return v9x_eg_dma_idle(wait) && v9x_eg_cp_drain(wait);
}

int v9x_eg_dma_settle(void)
{
    if (!v9x_eg_validated() || !v9x_eg_dirty) {
        return 1;
    }
    return v9x_eg_dma_idle(1);
}

/* The heap's GPU address, once the engine is validated, for the scanout
 * controller (eg_scanout.c): the high byte the packets carry, and the low
 * half. The CP's copy of the address refuses VRAM above 4 GiB, which the
 * display controller takes whole. */
int v9x_eg_heap_address(DWORD *high, DWORD *low)
{
    if (!v9x_eg_validate()) {
        return 0;
    }
    *high = v9x_eg_gpu_high;
    *low = v9x_eg_heap_gpu;
    return 1;
}

/* Before a fill or copy, the CP's drawing finished: the DMA engine must
 * not read a surface the CP is still writing, or write one it still reads.
 * A CP that times out here is given up by eg_cp.c and its work dropped, so
 * the DMA operation goes ahead either way. */
static void v9x_eg_after_cp(void)
{
    (void)v9x_eg_cp_drain(1);
}

/* Every row of a plan into the ring, a stage at a time. */
static int v9x_eg_emit(const struct v9x_eg_dma_plan *plan)
{
    v9x_u32 stage[V9X_EG_STAGE_DWORDS];
    DWORD used;
    DWORD row;

    used = 0ul;
    for (row = 0ul; row < plan->rows; ++row) {
        if (used + V9X_EG_DMA_PACKET_DWORDS_MAX > V9X_EG_STAGE_DWORDS) {
            if (!v9x_eg_submit(stage, used)) {
                return 0;
            }
            used = 0ul;
        }
        used += v9x_eg_dma_plan_row(plan, row, v9x_eg_gpu_high,
                                    stage + used);
    }
    if (used != 0ul && !v9x_eg_submit(stage, used)) {
        return 0;
    }
    v9x_eg_dirty = 1;
    v9x_present_note_submission();
    return 1;
}

/* A failed submission is a ring that never drained: the engine is given up
 * as a timed-out wait would. */
static int v9x_eg_emit_or_give_up(const struct v9x_eg_dma_plan *plan)
{
    if (v9x_eg_emit(plan)) {
        return V9X_BLT_DONE;
    }
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_eg_write_record();
        v9x_trace_flush_fault(V9X_EG_FAULT_TAG, V9X_EG_DMA_RB_RPTR);
    }
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
    return V9X_BLT_BUSY;
}

/*
 * A Z buffer the Direct3D engine draws is 1D tiled (d3d_eg.c), so a linear
 * rectangle of it is the wrong pixels. A constant over all of it is the
 * same value in every pixel whatever the tiling, so the whole surface is
 * filled - its rows padded to the tile as d3d_eg.c placed them. Zero for
 * a fill of less than the whole surface, which the CP draws instead
 * (v9x_d3d_eg_depth_fill): declined, the core would fail it rather than
 * fill linearly (v9x_depthfill_body), and Quake 3's scissored depth clears
 * behind its HUD models were dropped that way (M-BXMFA8, 2026-10-27).
 */
#define V9X_EG_DEPTH_TILE_ROWS 8ul

static int v9x_eg_tiled_depth_fill(const V9X_DDHAL_BLTDATA *data,
                                   struct v9x_eg_dma_fill *fill)
{
    const V9X_DD_SURFACE_LCL *surface = data->lpDDDestSurface;

    if ((surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) == 0ul ||
        !v9x_d3d_depth_tiled()) {
        return 1;
    }
    /* A D24S8's stencil is a plane of its own past these rows: the CP
     * draws both. */
    if (v9x_d3d_depth_has_stencil(surface)) {
        return 0;
    }
    if (fill->left != 0ul || fill->top != 0ul ||
        fill->width != (DWORD)surface->lpGbl->wWidth ||
        fill->height != (DWORD)surface->lpGbl->wHeight) {
        return 0;
    }
    fill->width = fill->pitch_bytes / fill->bytes_per_pixel;
    fill->height = (fill->height + V9X_EG_DEPTH_TILE_ROWS - 1ul) &
                   ~(V9X_EG_DEPTH_TILE_ROWS - 1ul);
    return 1;
}

static int v9x_eg_fill(V9X_DDHAL_BLTDATA *data, DWORD offset,
                       DWORD bytes_per_pixel, int wait)
{
    struct v9x_eg_dma_fill fill;
    struct v9x_eg_dma_plan plan;

    (void)wait;
    if (!v9x_eg_validate() || data == 0 || data->lpDDDestSurface == 0 ||
        data->lpDDDestSurface->lpGbl == 0 ||
        data->lpDDDestSurface->lpGbl->lPitch <= 0l ||
        data->rDest[2] <= data->rDest[0] ||
        data->rDest[3] <= data->rDest[1] ||
        data->rDest[0] < 0l || data->rDest[1] < 0l) {
        return V9X_BLT_DECLINED;
    }
    fill.gpu_base = v9x_eg_heap_gpu;
    fill.vram_bytes = v9x_hal->fb.vram_bytes;
    fill.target_offset = offset;
    fill.pitch_bytes = (DWORD)data->lpDDDestSurface->lpGbl->lPitch;
    fill.bytes_per_pixel = bytes_per_pixel;
    fill.left = (DWORD)data->rDest[0];
    fill.top = (DWORD)data->rDest[1];
    fill.width = (DWORD)(data->rDest[2] - data->rDest[0]);
    fill.height = (DWORD)(data->rDest[3] - data->rDest[1]);
    fill.color = data->bltFX.dwFillColor;
    if (!v9x_eg_tiled_depth_fill(data, &fill)) {
        return v9x_d3d_eg_depth_fill(data->lpDDDestSurface, data->rDest,
                                     data->bltFX.dwFillColor, 0ul, wait);
    }
    if (v9x_eg_dma_plan_fill(&fill, &plan) != V9X_STATUS_OK) {
        return V9X_BLT_DECLINED;
    }
    v9x_eg_after_cp();
    return v9x_eg_emit_or_give_up(&plan);
}

static int v9x_eg_copy(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                       DWORD destination_offset, DWORD bytes_per_pixel,
                       int wait)
{
    struct v9x_eg_dma_copy copy;
    struct v9x_eg_dma_plan plan;

    (void)wait;
    if (!v9x_eg_validate() || data == 0 ||
        data->lpDDSrcSurface == 0 || data->lpDDSrcSurface->lpGbl == 0 ||
        data->lpDDDestSurface == 0 || data->lpDDDestSurface->lpGbl == 0 ||
        data->lpDDSrcSurface->lpGbl->lPitch <= 0l ||
        data->lpDDDestSurface->lpGbl->lPitch <= 0l ||
        data->rSrc[2] <= data->rSrc[0] || data->rSrc[3] <= data->rSrc[1] ||
        data->rSrc[0] < 0l || data->rSrc[1] < 0l ||
        data->rDest[0] < 0l || data->rDest[1] < 0l) {
        return V9X_BLT_DECLINED;
    }
    copy.gpu_base = v9x_eg_heap_gpu;
    copy.vram_bytes = v9x_hal->fb.vram_bytes;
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
    if (v9x_eg_dma_plan_copy(&copy, &plan) != V9X_STATUS_OK) {
        return V9X_BLT_DECLINED;
    }
    v9x_eg_after_cp();
    return v9x_eg_emit_or_give_up(&plan);
}

/* A D24S8's depth or stencil alone, drawn on the CP: the buffer is tiled,
 * so neither the DMA engine nor the CPU can write it. */
static int v9x_eg_fill_masked(V9X_DDHAL_BLTDATA *data, DWORD offset,
                              DWORD mask, int wait)
{
    (void)offset;
    if (!v9x_eg_validate() || data == 0 || data->lpDDDestSurface == 0 ||
        (data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) == 0ul) {
        return V9X_BLT_DECLINED;
    }
    return v9x_d3d_eg_depth_fill(data->lpDDDestSurface, data->rDest,
                                 data->bltFX.dwFillColor, mask, wait);
}

/* CANBLT is the non-blocking idle poll, as on the Rage 128. */
static int v9x_eg_can_blt(void)
{
    return v9x_eg_wait_idle(0);
}

const V9X_ENGINE32_OPS v9x_engine32_eg = {
    v9x_eg_ready,
    v9x_eg_validate,
    v9x_eg_validated,
    v9x_eg_can_blt,
    v9x_eg_wait_idle,
    v9x_eg_fill,
    v9x_eg_copy,
    0ul,                    /* surface_align */
    v9x_eg_fill_masked
};
