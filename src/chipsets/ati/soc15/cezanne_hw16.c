/*
 * AMD Cezanne, PCI 1002:1638 rev C4 (the Vega iGPU of the Ryzen 9 5900HX:
 * GFX9, DCN 2.1), which Linux amdgpu binds as CHIP_RENOIR | AMD_IS_APU.
 *
 * The physical target is the remote-help machine M-VEYK4N (GitHub 27 and
 * 38): Windows 98 SE booted through ReBIOS with no CSM, DP into an AORUS
 * FO48U. Display function 04:00.0, registers in BAR5 at F0600000; HD Audio
 * 1002:1637 at 04:00.1 (docs\decisions\2026-12-02-cezanne-dp-audio-left-
 * off.md). ReBIOS's VBE 3.0 reports 48 MiB and lists no 8 bpp mode; 16 and
 * 32 bpp up to 2560x1440 (the vbe package's V9XMODES.INI, boot 55).
 *
 * Phase 1 of docs\plans\ati-renoir-cezanne-gfx9.md: identity only. Every
 * engine on the chip needs AMD microcode first, and whether the PSP leaves
 * the direct load ports open is not measured, so there is no hook: the VBE
 * 4F02h mode set programs the chip, 4F01h reports where the framebuffer
 * landed, and GDI draws on the CPU into the screen shadow, which is how
 * the vbe package runs this machine (V9XHW.INI ScreenShadow=on). The
 * runtime scan hides the family's 8 bpp baseline rows this BIOS does not
 * list. Nothing is write-combined: the MTRR/PAT step waits for a boot that
 * shows what the vbe package's write did here.
 */
#include "velocity9x/hw16.h"

/*
 * Not static: the per-object audit resolves this symbol by name out of the
 * link map to prove this chip's module is actually in the family image.
 */
const V9X_HW16_DEVICE v9x_soc15_cezanne_device = {
    0x1002u, 0x1638u,
    "AMD Radeon Vega (Cezanne)",
    "1002", "1638",
    "ati-soc15-unavailable-v1",
    "vbe-lfb",
    "none",
    "not-advertised",
    0,                      /* enable_aperture */
    0,                      /* fill_engine_descriptor */
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    0ul,                    /* map_bytes: the family's 16 MiB */
    0,                      /* engine_reserve_offset */
    0u,                     /* write_combine: Stage A, nothing written */
    0,                      /* write_combine_fallback */
    /* GDI on the CPU, in the shadow, as the vbe package runs this chip. */
    V9X_HW16_SCREEN_SHADOW
};
