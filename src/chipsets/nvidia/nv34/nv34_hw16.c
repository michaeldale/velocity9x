/*
 * NVIDIA GeForce FX 5200, PCI 10DE:0322: an NV34 (NV30 generation).
 *
 * Seen under the vbe package on M-28DFMK on 2026-12-06
 * (docs\decisions\2026-12-06-m-28dfmk-nv34-fx5200-first-look.md): an XFX
 * board, subsystem 1682:203E, revision A1, in a PCI slot. VBE 3.0 reports
 * 128 MiB and puts every mode's linear framebuffer at D0000000h, BAR1's base
 * (BAR1 = D0000008h, prefetchable; BAR0 = D8000000h, the registers). BAR1's
 * size has not been read, so nothing larger than the vbe package's 16 MiB is
 * mapped.
 *
 * Tier-0: the VBE sets modes, the CPU draws, no register is read or written.
 * None of the family's two engines applies: NV34 has neither the RIVA 128's
 * NV3 engine nor the Tesla channel, so it supplies no engine descriptor and
 * no reserve hook, and nvidia_hw16.c's NV3 and Tesla paths stay off for it.
 */
#include "velocity9x/hw16.h"

/*
 * The 16 MiB the vbe package mapped on this card (V9XBOOT.INI
 * DpmiMap=01000000:ok). BAR1 is at most 128 MiB (BAR0 sits 128 MiB above
 * it), which matches the VBE's figure but is not a measurement of BAR1.
 */
#define V9X_NV34_MAP_BYTES 0x01000000ul

/* Not static: resolved by name in the link map by the per-object audit. */
const V9X_HW16_DEVICE v9x_nv34_device = {
    0x10deu, 0x0322u,
    "NVIDIA GeForce FX 5200",
    "10DE", "0322",
    "nvidia-nv34-unavailable-v1",
    "vbe-lfb",
    "none",
    "not-advertised",
    0,
    /* NULL: no engine at tier-0. */
    0,
    /* framebuffer_bar: BAR1. A record only: with no read_aperture hook and
     * aperture_from_bar clear, the aperture comes from VBE 4F01h. */
    1u,
    0u,                     /* packed_pitch */
    V9X_NV34_MAP_BYTES,
    /* NULL: no engine reserve. */
    0,
    /*
     * Write-combine over the memory the BIOS reported, clamped to the
     * mapping: what the vbe package ran on this card, one 16 MiB range at
     * D0000000h (MtrrWrite=ok).
     */
    V9X_HW16_WC_VRAM,
    0,                      /* write_combine_fallback */
    /*
     * GDI into the screen shadow at every depth, as under vbe on this card
     * (V9XHW.INI ScreenShadow=on): GDI has no engine here, and every screen
     * read crosses 33 MHz PCI.
     */
    V9X_HW16_SCREEN_SHADOW,
    0,                      /* engine_pool */
    0u                      /* aperture_from_bar: the VBE's PhysBasePtr */
};
