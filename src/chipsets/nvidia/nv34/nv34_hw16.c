/*
 * NVIDIA GeForce FX 5200, PCI 10DE:0322: an NV34 (NV30 generation).
 *
 * Seen under the vbe package on M-28DFMK on 2026-12-06
 * (docs\decisions\2026-12-06-m-28dfmk-nv34-fx5200-first-look.md): an XFX
 * board, subsystem 1682:203E, revision A1, in a PCI slot. VBE 3.0 reports
 * 128 MiB and puts every mode's linear framebuffer at D0000000h, BAR1's base
 * (BAR1 = D0000008h, 128 MiB by Windows' allocation; BAR0 = D8000000h, the
 * registers; docs\decisions\2026-12-06-nv34-register-probe.md). This row
 * maps all of BAR1, as the GeForce 210's does.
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
 * All of BAR1: 128 MiB by Windows' allocation (Config Manager), the same
 * as the memory PFB reports (10020Ch). The vbe package and this row's
 * first builds mapped 16 MiB of it.
 */
#define V9X_NV34_MAP_BYTES 0x08000000ul

/* BAR0, all 16 MiB, as the mini-VDD maps it (V9X_NV3_MMIO_BYTES there). */
#define V9X_NV34_MMIO_BYTES 0x01000000ul

/*
 * Instance memory: PRAMIN maps over the end of video memory (nouveau
 * instmem\nv04.c reserves 512 KiB there; the probe read the VBIOS image at
 * PRAMIN 0 and the tables the HAL writes sit at instance 10000h-12100h).
 * The top 1 MiB is left to it, out of the heap.
 */
#define V9X_NV34_INSTANCE_BYTES 0x00100000ul

/*
 * The engine's reserve, just below instance memory: the HAL's 32 KiB push
 * buffer in a 64 KiB reserve (V9X_NV34_RESERVE_BYTES in nv34_2d.h). Its
 * video-memory offset is the push buffer's DMA object base, which must be
 * 4 KiB aligned; 7EF0000h is.
 */
#define V9X_NV34_RESERVE_BYTES  0x00010000ul
#define V9X_NV34_RESERVE_OFFSET \
    (V9X_NV34_MAP_BYTES - V9X_NV34_INSTANCE_BYTES - V9X_NV34_RESERVE_BYTES)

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
    /* FLIP: the HAL writes PCRTC's start (eng_nv34.c); it rides with the
     * engine's claim, as on the RIVA 128. D3D: the Rankine 3D engine on
     * the same channel (d3d_nv34.c, Phase 4 of docs\plans\nvidia-nv34-
     * 3d.md). DDI8: Direct3D 8 lists DXT only from DDI 8's format list,
     * and this engine samples DXT (d3d_core.c's DDI 8 rule). */
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY |
                   V9X_DD_ENGINE_CAP_FLIP |
                   V9X_DD_ENGINE_CAP_D3D |
                   V9X_DD_ENGINE_CAP_D3D_DDI8;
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
    "hardware-nv34",
    0,
    v9x_nv34_fill_engine,
    /* framebuffer_bar: BAR1. A record only: with no read_aperture hook and
     * aperture_from_bar clear, the aperture comes from VBE 4F01h, which is
     * BAR1's base on this card. */
    1u,
    0u,                     /* packed_pitch */
    V9X_NV34_MAP_BYTES,
    v9x_nv34_reserve_offset,
    /*
     * No write-combining. With the WC range this driver wrote over BAR1,
     * the CPU's interleaved writes and reads of video memory froze
     * M-28DFMK (a SiS 630 board, the card in a PCI slot) within minutes at
     * 16 and 32 bpp, in Notepad and while idle, GDI acceleration off or
     * on; uncached, the same driver idled and passed V9XGDI at 16 and
     * 32 bpp, and with GDI on the engine at 8 and 16 bpp
     * (docs\decisions\2026-12-06-nv34-no-shadow-freezes.md). As on the
     * A8U4I5 PCI Trio64 (docs\issues\2026-09-06-a8u4i5-trio64-hard-locks-
     * on-framebuffer-readback.md). The row covers every 10DE:0322 board,
     * though only this one was measured; an AGP board might take WC,
     * unmeasured.
     */
    0u,
    0,                      /* write_combine_fallback */
    /*
     * No screen shadow: GDI's fills and copies go to the engine, which
     * draws into video memory behind any shadow (gdi_accel.c enables the
     * NV34 arm only for a row without one). The shadow with WC was also
     * safe on M-28DFMK, but left GDI on the CPU.
     */
    0u,
    0,                      /* engine_pool */
    0u                      /* aperture_from_bar: the VBE's PhysBasePtr */
};
