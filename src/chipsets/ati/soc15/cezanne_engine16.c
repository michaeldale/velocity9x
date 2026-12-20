/*
 * AMD Cezanne, PCI 1002:1638 rev C4 (the Vega iGPU of the Ryzen 9 5900HX:
 * GFX9, DCN 2.1), which Linux amdgpu binds as CHIP_RENOIR | AMD_IS_APU.
 *
 * The physical target is the remote-help machine M-VEYK4N (GitHub 27 and
 * 38): Windows 98 SE booted through ReBIOS with no CSM, DP into an AORUS
 * FO48U. Display function 04:00.0, registers in BAR5 at F0600000; HD Audio
 * 1002:1637 at 04:00.1 (docs\decisions\2026-12-02-cezanne-dp-audio-left-
 * off.md). ReBIOS's VBE 3.0 reports 48 MiB and lists no 8 bpp mode; 16 and
 * 32 bpp up to 2560x1440 (the vbe package's V9XMODES.INI, boot 55). The
 * VBE 4F02h mode set programs the chip, 4F01h reports where the
 * framebuffer landed, and GDI draws on the CPU into the screen shadow, as
 * the vbe package runs this machine (V9XHW.INI ScreenShadow=on). The
 * runtime scan hides the family's 8 bpp baseline rows this BIOS does not
 * list. Nothing is write-combined: the MTRR/PAT step waits for a boot that
 * shows what the vbe package's write did here.
 *
 * The row, its engine hook and diagnostics are here, in LEAFCODE
 * (leaf16.h), as the Oland's hook and the FirePro rows are
 * (oland_engine16.c): the ati family's _TEXT went 753 bytes past its
 * 57,344-byte budget with the hook in cezanne_hw16.c, and 13 bytes past
 * with the row's longer acceleration string there (2026-12-07). The PCI
 * scan reaches a row through a far pointer, so it may live here;
 * cezanne_hw16.c keeps the two near thunks. The hook's results come back
 * through its far data pointers and the diagnostics as key and value
 * strings. This module calls only runtime.asm's FAR entries.
 *
 * docs\plans\ati-cezanne-engine-integration.md: the mini-VDD maps the
 * 512 KiB register window and the 4 MiB window at BAR0 + 240 MiB
 * (V9XMINI_FN_SOC15_MAP, Phase 2), and the hook claims SDMA0 for
 * DirectDraw fill and copy (V9X_DD_ENGINE_TYPE_ATI_SOC15, Phase 3), which
 * the HAL's eng_soc15.c serves after the PSP loads the microcode. Neither
 * has yet run on M-VEYK4N.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/psp12.h"

/* The register window and the engine window, as the mini-VDD maps them and
 * eng_soc15.c requires them. */
/* ati_wc16.c: the CP window's PAT cover, when the frame buffer took that
 * route (as Carrizo's, carrizo_hw16.c). */
extern unsigned long V9X_LEAF_FAR v9x_ati_write_combine_window_leaf(
    unsigned long linear, unsigned long bytes);

/* ati_hw16.c: the PAT write-combining fallback the WC rows name. */
void v9x_ati_write_combine(unsigned long linear, unsigned long bytes,
                           unsigned short mtrr_reason,
                           void (*write)(const char *key, const char *value));

#define V9X_CEZANNE_MMIO_BYTES   0x00080000ul
#define V9X_CEZANNE_WINDOW_BYTES 0x00400000ul

/* runtime.asm, ati family only. */
extern unsigned short __far __pascal V9xPciReadViBars(
    unsigned long __far *bar0, unsigned long __far *bar5);
extern unsigned short __far __pascal V9xMiniSoc15Map(
    unsigned long bar5, unsigned long bar0, unsigned long __far *mmio,
    unsigned long __far *ring, unsigned long __far *ring_bytes);

#define V9X_CEZANNE_DIAGNOSTIC_COUNT 6u
#define V9X_CEZANNE_HEX_DIGITS       8u

/* How far the hook got, then BAR0, BAR5 and the mini-VDD's three answers:
 * on success the register and window addresses and the window's size, on
 * a refusal 0, the value refused and the reason. The hook runs several
 * times a session; the mini-VDD maps once and answers the same. */
static const char *v9x_cezanne_engine_state = "not-run";
static unsigned long v9x_cezanne_values[V9X_CEZANNE_DIAGNOSTIC_COUNT - 1u];
static char v9x_cezanne_text[V9X_CEZANNE_HEX_DIGITS + 1u];

void V9X_LEAF_FAR v9x_cezanne_fill_engine_leaf(
    unsigned long *control_linear_base,
    unsigned long *mapped_aperture_bytes,
    unsigned long *engine_type,
    unsigned long *engine_caps,
    unsigned long *gtt_linear_base,
    unsigned long *ring_linear_base,
    unsigned long *ring_bytes)
{
    unsigned long bar0 = 0ul;
    unsigned long bar5 = 0ul;
    unsigned long mmio = 0ul;
    unsigned long ring = 0ul;
    unsigned long bytes = 0ul;
    unsigned short mapped;

    /* No engine unless the map is whole. */
    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_NONE;
    *engine_caps = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;

    if (V9xPciReadViBars(&bar0, &bar5) == 0u) {
        v9x_cezanne_engine_state = "bars-refused";
        return;
    }
    v9x_cezanne_values[0] = bar0;
    v9x_cezanne_values[1] = bar5;

    /* On a refusal the wrapper leaves 0, the value refused and the
     * mini-VDD's reason; all three are published as they came. */
    mapped = V9xMiniSoc15Map(bar5, bar0, &mmio, &ring, &bytes);
    v9x_cezanne_values[2] = mmio;
    v9x_cezanne_values[3] = ring;
    v9x_cezanne_values[4] = bytes;
    if (mapped == 0u || mmio == 0ul || ring == 0ul ||
        bytes < V9X_CEZANNE_WINDOW_BYTES) {
        v9x_cezanne_engine_state = "map-refused";
        return;
    }

    /* SDMA0 for fill and copy (eng_soc15.c), which loads the microcode
     * through the PSP the first time it validates; until then, and if
     * that fails, DirectDraw stays on the CPU. */
    v9x_cezanne_engine_state = "claimed";
    *control_linear_base = mmio;
    *mapped_aperture_bytes = V9X_CEZANNE_MMIO_BYTES;
    *engine_type = V9X_DD_ENGINE_TYPE_ATI_SOC15;
    /* Flips through HUBP0 (soc15_scanout.c), which declines them unless
     * HUBP0 scans the heap where the HAL expects it. Direct3D on the
     * graphics CP the HAL leaves running (Phase 5 of docs\plans\
     * ati-cezanne-gfx9-3d.md): the VI device in GFX9 mode, whose every
     * batch is refused while the CP is not running (vi_cp.c). Its word
     * stays "not-advertised", as Carrizo's, which grants it the same way.
     * DDI 8 as the Oland's (oland_engine16.c), for its pixel shaders.
     * It hung the CP at boot 214 because d3d_vi.c rewrote every built
     * pixel shader into SI words, which GFX9 runs as other instructions
     * (docs\decisions\2026-12-19-cezanne-dx9-device-first-run.md). */
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY |
                   V9X_DD_ENGINE_CAP_FLIP |
                   V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_D3D_DDI8;
    /* The CP's window (ring, vertex arena, shader copies) write-combined
     * as the frame buffer is, by PAT under the BIOS's UC range (the row's
     * fallback): uncached, GTA San Andreas spent 22% of a profile in the
     * arena's stores (M-VEYK4N, boot 256). */
    (void)v9x_ati_write_combine_window_leaf(ring, bytes);
    *ring_linear_base = ring;
    *ring_bytes = bytes;
}

/*
 * Diagnostic index's key and value, or 0 past the last. A hex value is
 * formatted into one static buffer, which the caller writes before it asks
 * for the next.
 */
const char * V9X_LEAF_FAR v9x_cezanne_diagnostic(unsigned short index,
                                                 const char **key)
{
    static const char * const keys[V9X_CEZANNE_DIAGNOSTIC_COUNT] = {
        "CezanneEngine", "CezanneBar0", "CezanneBar5", "CezanneMmio",
        "CezanneWindow", "CezanneWindowBytes"
    };
    static const char digits[] = "0123456789ABCDEF";
    unsigned long value;
    unsigned short digit;

    if (index >= V9X_CEZANNE_DIAGNOSTIC_COUNT) {
        return 0;
    }
    *key = keys[index];
    if (index == 0u) {
        return v9x_cezanne_engine_state;
    }

    value = v9x_cezanne_values[index - 1u];
    for (digit = 0u; digit < V9X_CEZANNE_HEX_DIGITS; ++digit) {
        v9x_cezanne_text[digit] =
            digits[(unsigned short)((value >> ((7u - digit) * 4u)) & 0xful)];
    }
    v9x_cezanne_text[V9X_CEZANNE_HEX_DIGITS] = '\0';
    return v9x_cezanne_text;
}

/* cezanne_hw16.c's near thunk in _TEXT, which the row names. */
extern void v9x_cezanne_fill_engine(unsigned long framebuffer_linear_base,
                                    unsigned long *control_linear_base,
                                    unsigned long *mapped_aperture_bytes,
                                    unsigned long *engine_type,
                                    unsigned long *engine_caps,
                                    unsigned long *gtt_linear_base,
                                    unsigned long *ring_linear_base,
                                    unsigned long *ring_bytes);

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
    "directdraw-fill-copy",
    "not-advertised",
    0,                      /* enable_aperture */
    v9x_cezanne_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    /* DCN 2.1 scans 256-byte rows: ReBIOS's 800x600x16 (1664) and
     * 1600x1200x16 (3200) sheared (docs\decisions\
     * 2026-12-18-cezanne-scanout-pitch-256.md). */
    V9X_HW16_PITCH_ROUND_256,
    /* map_bytes: the carve-out up to the TMR (psp12.h), 236 MiB inside
     * BAR0's 256 MiB, which the CPU reaches up to the CP's window at
     * 240 MiB on this card; the heap takes all of it
     * (v9x_ati_measure_video_memory). The family's 16 MiB held the heap
     * to that, and VBE says 48 of a 512 MiB carve-out
     * (docs\issues\2026-12-19-cezanne-gta-sa-quits-before-menu.md). A
     * refused mapping is halved by enable16.c's tier-0 retry and the heap
     * follows it. */
    V9X_PSP12_TMR_CARVEOUT_OFFSET,
    0,                      /* engine_reserve_offset */
    /* The 256 MiB from BAR0, the CP's window at 240 MiB included, as
     * Carrizo's. This BIOS covers E0000000 up with an explicit UC MTRR
     * (V9XBOOT.INI Mtrr0=e0000000 e0000800, MtrrWrite=refused), so the
     * PAT fallback write-combines the mapping. Uncached, GTA San Andreas
     * spent ~90% of a profile writing textures and draw data into it
     * (M-VEYK4N boot 256; docs\issues\2026-12-19-cezanne-gta-sa-quits-
     * before-menu.md). */
    V9X_HW16_WC_BAR256,
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    /* GDI on the CPU, in the shadow, as the vbe package runs this chip. */
    V9X_HW16_SCREEN_SHADOW
};
