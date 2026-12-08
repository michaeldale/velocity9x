/*
 * ATI Radeon X600, PCI 1002:5B62 (RV380 by Linux's drm_pciids.h, which
 * binds it as CHIP_RV380; xf86-video-ati names it "RV370 5B62"), R300
 * class, PCIe.
 *
 * The physical target is the remote-help machine M-NZHWBR since
 * 2026-12-08: an ATI-built board (subsystem 1002:0602), BAR0 (frame
 * buffer, 64-bit prefetchable) at E8000000 and BAR2 (registers, 64-bit,
 * 64 KiB) at F7E30000. 128 MiB of VRAM, a 64 MiB BAR0 window
 * (CONFIG_APER_SIZE), the frame buffer at GPU address 0 (MC_FB_LOCATION
 * 1FFF0000h), the VBE desktop on the legacy CRTC at offset 0
 * (docs\decisions\2026-12-08-rv380-x600-survey.md).
 *
 * docs\plans\ati-rv380-x600.md. The VBE sets modes and reports the frame
 * buffer, and GDI draws into the screen shadow, as the vbe package ran
 * this card. The engine hook claims the card for DirectDraw fill and copy
 * and Direct3D under engine type ATI_RV380, which the RS690's engine
 * (eng_rs690.c, d3d_rs690.c) serves: its 2D builder was byte-exact at 8,
 * 16 and 32 bpp with the CP's queues off, as VBE leaves them (same
 * record), and its R300-class 3D state passed all 36 of V9XRS3D's judged
 * tests at 16 and 32 bpp (docs\decisions\2026-12-08-rv380-x600-3d-
 * probe.md). FLIP through the legacy CRTC, as the RV280's
 * (rv280_scanout.c).
 *
 * BAR2 is read by V9xPciReadAtiMmioBar, as the RV280's and RV515's are. It
 * is a 64-bit BAR whose upper dword read 0; the read takes the low dword.
 * The RS690's map in the mini-VDD then requires 64 KiB alignment and a
 * CONFIG_MEMSIZE of at most 512 MiB through the window (128 MiB here).
 *
 * The board's second PCI function (the second head), if present, is not
 * claimed.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/engine_abi.h"

/* ati_hw16.c: the PAT write-combining fallback the WC rows name. */
void v9x_ati_write_combine(unsigned long linear, unsigned long bytes,
                           unsigned short mtrr_reason,
                           void (*write)(const char *key, const char *value));

/* runtime.asm, ati family only. */
extern unsigned short __far __pascal V9xPciReadAtiMmioBar(
    unsigned long __far *base);
extern unsigned short __far __pascal V9xMiniRs690MmioMap(
    unsigned long bar2, unsigned long __far *linear);

/* V9X_RS690_MMIO_BYTES in the mini-VDD: the register BAR. */
#define V9X_RV380_MMIO_BYTES 0x00010000ul

/*
 * The DirectDraw heap's mapping: the whole 64 MiB window BAR0 shows, not
 * the 16 MiB the VBE reports and the ati family maps for its older chips.
 * M-NZHWBR reads CONFIG_APER_SIZE 04000000h with CONFIG_APER_0_BASE at the
 * BAR (E8000000h), and CONFIG_MEMSIZE 128 MiB, so the window is all VRAM,
 * from frame-buffer offset 0, which is GPU address 0 (MC_FB_LOCATION
 * 1FFF0000h; docs\decisions\2026-12-08-rv380-x600-survey.md). The upper
 * 64 MiB is not reachable through BAR0 and is left alone. The family's
 * measure hook gives the heap this size (ati_hw16.c), as the Evergreen
 * rows' 128 MiB; a host that refuses the mapping is asked again for less
 * (enable16.c, v9x_vbe_map_smaller).
 */
#define V9X_RV380_MAP_BYTES 0x04000000ul

static void v9x_rv380_fill_engine(unsigned long framebuffer_linear_base,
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

    (void)framebuffer_linear_base;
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
    *mapped_aperture_bytes = V9X_RV380_MMIO_BYTES;
    *engine_type = V9X_DD_ENGINE_TYPE_ATI_RV380;
    /* FLIP: the legacy CRTC's CRTC_OFFSET, where the survey read the VBE
     * desktop (rv280_scanout.c). D3D: the RS690's 3D state by register
     * writes, with one pipe and 32-byte mip rows. */
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY |
                   V9X_DD_ENGINE_CAP_FLIP |
                   V9X_DD_ENGINE_CAP_D3D;
}

/*
 * Not static: the per-object audit resolves this symbol by name out of the
 * link map to prove this chip's module is actually in the family image.
 */
const V9X_HW16_DEVICE v9x_rv380_x600_device = {
    0x1002u, 0x5B62u,
    "ATI Radeon X600 (RV380)",
    "1002", "5B62",
    "ati-rv380-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-rv380-pio",
    0,                      /* enable_aperture */
    v9x_rv380_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_RV380_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    /* The vbe package's MTRR write was refused on this machine and PAT
     * took the mapping (V9XBOOT.INI MtrrWrite=refused PatWrite=ok, boot
     * 86); the fallback does the same here, over the whole 64 MiB, which
     * lies inside BAR0's window. */
    V9X_HW16_WC_MAPPING,
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    /* GDI stays on the CPU, in the shadow, as the vbe package ran it. */
    V9X_HW16_SCREEN_SHADOW
};
