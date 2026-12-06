/*
 * NVIDIA GeForce FX 5200, PCI 10DE:0322: an NV34 (NV30 generation).
 *
 * Seen under the vbe package on M-28DFMK on 2026-12-06
 * (docs\decisions\2026-12-06-m-28dfmk-nv34-fx5200-first-look.md): an XFX
 * board, subsystem 1682:203E, revision A1, in a PCI slot. VBE 3.0 reports
 * 128 MiB and puts every mode's linear framebuffer at D0000000h, BAR1's base
 * (BAR1 = D0000008h, 128 MiB by Windows' allocation; BAR0 = D8000000h, the
 * registers). This row maps the vbe package's 16 MiB of BAR1; the rest
 * waits for Phase 3 of docs\plans\nvidia-nv34.md.
 *
 * The VBE sets modes. The engine hook has the mini-VDD map BAR0 (the
 * service the RIVA 128 and GT218 use, which accepts chipset 34h) and
 * claims the NV04-style 2D engine for DirectDraw fill and copy; the HAL
 * engine (engines\eng_nv34.c) brings PFIFO, PGRAPH and the instance
 * tables up itself, as the Phase 4 probe ran them
 * (docs\decisions\2026-12-06-nv34-2d-engine-writes.md). No register is
 * written from here. GDI's fills and copies use the HAL's channel once it
 * exists (gdi_accel.c).
 */
#include "velocity9x/hw16.h"
#include "velocity9x/engine_abi.h"

/* runtime.asm, nvidia family only. */
extern unsigned short __far __pascal V9xPciReadNv3MmioBar(
    unsigned long __far *base);
extern unsigned short __far __pascal V9xMiniNv3MmioMap(
    unsigned long bar0, unsigned long __far *linear);

/*
 * The 16 MiB the vbe package mapped on this card (V9XBOOT.INI
 * DpmiMap=01000000:ok), inside BAR1's 128 MiB.
 */
#define V9X_NV34_MAP_BYTES 0x01000000ul

/* BAR0, all 16 MiB, as the mini-VDD maps it (V9X_NV3_MMIO_BYTES there). */
#define V9X_NV34_MMIO_BYTES 0x01000000ul

/*
 * The engine's reserve at the top of the mapping: the HAL's 32 KiB push
 * buffer in a 64 KiB reserve (V9X_NV34_RESERVE_BYTES in nv34_2d.h). Its
 * video-memory offset is the push buffer's DMA object base, which must be
 * 4 KiB aligned; FF0000h is.
 */
#define V9X_NV34_RESERVE_BYTES  0x00010000ul
#define V9X_NV34_RESERVE_OFFSET (V9X_NV34_MAP_BYTES - V9X_NV34_RESERVE_BYTES)

static void v9x_nv34_fill_engine(unsigned long framebuffer_linear_base,
                                 unsigned long *control_linear_base,
                                 unsigned long *mapped_aperture_bytes,
                                 unsigned long *engine_type,
                                 unsigned long *engine_caps,
                                 unsigned long *gtt_linear_base,
                                 unsigned long *ring_linear_base,
                                 unsigned long *ring_bytes)
{
    unsigned long bar0 = 0ul;
    unsigned long linear = 0ul;

    (void)framebuffer_linear_base;
    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_NONE;
    *engine_caps = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;

    if (V9xPciReadNv3MmioBar(&bar0) == 0u) {
        return;
    }
    if (V9xMiniNv3MmioMap(bar0, &linear) == 0u || linear == 0ul) {
        return;
    }
    *control_linear_base = linear;
    *mapped_aperture_bytes = V9X_NV34_MMIO_BYTES;
    *engine_type = V9X_DD_ENGINE_TYPE_NV34;
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY;
}

/* Where the push buffer's reserve starts, for the HAL; nvidia_hw16.c ends
 * the heap there through this same hook. */
static unsigned long v9x_nv34_reserve_offset(void)
{
    return V9X_NV34_RESERVE_OFFSET;
}

/* Not static: resolved by name in the link map by the per-object audit. */
const V9X_HW16_DEVICE v9x_nv34_device = {
    0x10deu, 0x0322u,
    "NVIDIA GeForce FX 5200",
    "10DE", "0322",
    "nvidia-nv34-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "not-advertised",
    0,
    v9x_nv34_fill_engine,
    /* framebuffer_bar: BAR1. A record only: with no read_aperture hook and
     * aperture_from_bar clear, the aperture comes from VBE 4F01h. */
    1u,
    0u,                     /* packed_pitch */
    V9X_NV34_MAP_BYTES,
    v9x_nv34_reserve_offset,
    /*
     * Write-combine over the memory the BIOS reported, clamped to the
     * mapping: what the vbe package ran on this card, one 16 MiB range at
     * D0000000h (MtrrWrite=ok). The push buffer is inside it; the HAL
     * drains before every PUT (eng_nv34.c).
     */
    V9X_HW16_WC_VRAM,
    0,                      /* write_combine_fallback */
    /*
     * GDI into the screen shadow at every depth. Without it the machine
     * froze within minutes at 16 and 32 bpp, in Notepad and while idle, and
     * with GDI acceleration off as well; with it, 16 and 32 bpp idled and
     * passed V9XGDI /accel (docs\decisions\2026-12-06-nv34-no-shadow-
     * freezes.md). The DIB Engine's interleaved writes and reads of video
     * memory over PCI are the suspect, as on the A8U4I5 Trio64
     * (docs\issues\2026-09-06-a8u4i5-trio64-hard-locks-on-framebuffer-
     * readback.md); not proven. So GDI's engine arm is off for this row
     * (gdi_accel.c): the engine would draw behind the shadow.
     */
    V9X_HW16_SCREEN_SHADOW,
    0,                      /* engine_pool */
    0u                      /* aperture_from_bar: the VBE's PhysBasePtr */
};
