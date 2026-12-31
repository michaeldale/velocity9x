/*
 * ATI Radeon X1200 IGP, PCI 1002:791F (RS690).
 *
 * The physical target is the remote-help machine M-GB8KRE since
 * 2026-11-03: subsystem 1002:053A, at 01:05.0, a 128 MiB carve-out of
 * system memory at GPU address 78000000. Windows assigned BAR0 (the frame
 * buffer, 64-bit) at F0000000, BAR2 (the 64 KiB register window, 64-bit)
 * at F8100000, I/O at 9000 and a 1 MiB BAR5 nothing here uses
 * (docs\decisions\2026-11-04-rs690-register-probe.md).
 *
 * The RS690 keeps the Radeon 2D engine and an R300-class 3D core behind
 * AVIVO display controllers; it shares register layouts with the Rage 128
 * only by descent, and none of the code. The VBE sets modes and reports
 * the frame buffer. The engine hook claims the 2D engine for DirectDraw
 * fill and copy, whose builder values were measured byte-exact at 8, 16
 * and 32 bpp with the CP's queues off, as VBE leaves them
 * (docs\decisions\2026-11-04-rs690-2d-write-probe.md). eng_rs690.c writes
 * the init list once per mode.
 *
 * BAR2 is read by V9xPciReadAtiMmioBar, as the X1300's and X600's are, and
 * not by V9xPciReadEgBars, whose alignment checks (BAR0 256 MiB, BAR2 128
 * KiB) are Evergreen's: an HP t5730's BIOS puts BAR0 at FA000000 and BAR2
 * at FDDF0000, and that read refused both, which left it with no engine
 * (docs\issues\2026-12-28-github-94-t5730-x1200-no-engine.md). The read
 * takes a 64-bit BAR's low dword; its upper dword was 0 on both PCs. The
 * mini-VDD's map then requires 64 KiB alignment and a CONFIG_MEMSIZE of at
 * most 512 MiB through the window.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/rs690_memory.h"

/* runtime.asm, ati family only. */
extern unsigned short __far __pascal V9xPciReadAtiMmioBar(
    unsigned long __far *base);
extern unsigned short __far __pascal V9xMiniRs690MmioMap(
    unsigned long bar2, unsigned long __far *linear);

/* ati_hw16.c: the PAT write-combining fallback the WC rows name. */
void v9x_ati_write_combine(unsigned long linear, unsigned long bytes,
                           unsigned short mtrr_reason,
                           void (*write)(const char *key, const char *value));

/* rs690_memory16.c (LEAFCODE): how much of the carve-out to map. */
extern void V9X_LEAF_FAR v9x_rs690_size_mapping_leaf(void);

/* V9X_RS690_MMIO_BYTES in the mini-VDD: the register BAR. */
#define V9X_RS690_MMIO_BYTES 0x00010000ul

/* rs690_memory16.c (LEAFCODE): the command ring's linear address through
 * the frame buffer's own mapping, or 0 without one (rs690_cp.c). */
extern unsigned long V9X_LEAF_FAR v9x_rs690_ring_linear(
    unsigned long framebuffer_linear_base);

static void v9x_rs690_fill_engine(unsigned long framebuffer_linear_base,
                                  unsigned long *control_linear_base,
                                  unsigned long *mapped_aperture_bytes,
                                  unsigned long *engine_type,
                                  unsigned long *engine_caps,
                                  unsigned long *gtt_linear_base,
                                  unsigned long *ring_linear_base,
                                  unsigned long *ring_bytes)
{
    unsigned long bar2 = 0ul;
    unsigned long linear = 0ul;

    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_NONE;
    *engine_caps = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;

    if (V9xPciReadAtiMmioBar(&bar2) == 0u) {
        return;
    }
    if (V9xMiniRs690MmioMap(bar2, &linear) == 0u || linear == 0ul) {
        return;
    }
    *control_linear_base = linear;
    *mapped_aperture_bytes = V9X_RS690_MMIO_BYTES;
    *ring_linear_base = v9x_rs690_ring_linear(framebuffer_linear_base);
    *ring_bytes = V9X_RS690_RING_RESERVE_BYTES;
    *engine_type = V9X_DD_ENGINE_TYPE_ATI_RS690;
    /* FLIP: D1GRPH, where the register probe read the VBE desktop
     * (rs690_scanout.c). D3D: the 3D core (d3d_rs690.c), through the
     * command ring or by register writes. */
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY |
                   V9X_DD_ENGINE_CAP_FLIP |
                   V9X_DD_ENGINE_CAP_D3D;
}

/*
 * The row's enable_aperture hook, which runs once the VBE has said where
 * the frame buffer is and before it is mapped. Nothing to enable: it sizes
 * the mapping, and any refusal there leaves the family's, so it never
 * fails the Enable.
 */
static unsigned short v9x_rs690_enable_aperture(void)
{
    v9x_rs690_size_mapping_leaf();
    return 1u;
}

/*
 * Not static: the per-object audit resolves this symbol by name out of the
 * link map to prove this chip's module is actually in the family image.
 */
const V9X_HW16_DEVICE v9x_rs690_device = {
    0x1002u, 0x791Fu,
    "ATI Radeon X1200 (RS690)",
    "1002", "791F",
    "ati-rs690-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-rs690-pio",
    v9x_rs690_enable_aperture,
    v9x_rs690_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    0ul,                    /* map_bytes: from the chip, enable_aperture */
    0,                      /* engine_reserve_offset */
    /* Both PCs seen leave BAR0 at the uncached default type and have a
     * free MTRR (V9XBOOT.INI: M-GB8KRE at F0000000, the t5730 at
     * FA000000), so every texture went to the card one uncached write at a
     * time. The mapping lies inside BAR0 (rs690_memory.h), and the engine
     * code drains the CPU's buffers before each blit and draw, as it does
     * for the X1300 and X600, which share it. */
    V9X_HW16_WC_MAPPING,
    v9x_ati_write_combine   /* write_combine_fallback: PAT (ati_hw16.c) */
};
