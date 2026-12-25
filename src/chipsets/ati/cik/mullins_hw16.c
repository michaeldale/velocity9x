/*
 * AMD Mullins, PCI 1002:9854 rev 01 (Radeon R3E, GCN 2), the GPU in the
 * GX-412HC embedded APU. Linux binds 9850-985F as CHIP_MULLINS, a CIK
 * (Sea Islands) part.
 *
 * The physical target is the remote-help machine M-JJN1ZZ since
 * 2026-11-08. The VBE reports 16 MiB and its framebuffer at E0000000
 * (BAR0, 256 MiB, which covers the whole carve-out); the video memory is
 * a 256 MiB carve-out of system RAM at GPU F4_00000000, the registers a
 * 256 KiB window at F0C00000 (BAR5)
 * (docs\decisions\2026-11-08-mullins-register-probe.md).
 *
 * Mullins' SDMA engine is Carrizo's at the same register offsets, with
 * its own microcode and CIK's golden values, and it ran Carrizo's probe
 * byte-exact once those were changed
 * (docs\decisions\2026-11-08-mullins-sdma-write-probe.md). So this row
 * hands DirectDraw fill, copy and flips to Carrizo's engine
 * (engines\eng_vi.c, V9X_DD_ENGINE_TYPE_ATI_VI) with the Mullins identity
 * bit, through the same BAR read and mini-VDD map as carrizo_hw16.c. Its
 * display is DCE 8, whose first controller sits at Evergreen's offsets,
 * so eg_scanout.c's flips apply unchanged. Its graphics CP is GFX7:
 * vi_cp.c brings it up with Mullins' microcode, gpu_init, start of stream
 * and GCN 2 shaders when the identity bit is set, and d3d_vi.c draws
 * Carrizo's streams through it.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/engine_abi.h"

/* ati_wc16.c: the CP window's PAT cover, when the frame buffer took that
 * route (as the Oland's, oland_engine16.c). */
extern unsigned long V9X_LEAF_FAR v9x_ati_write_combine_window_leaf(
    unsigned long linear, unsigned long bytes);

/* ati_hw16.c: the PAT write-combining fallback the WC rows name. */
void v9x_ati_write_combine(unsigned long linear, unsigned long bytes,
                           unsigned short mtrr_reason,
                           void (*write)(const char *key, const char *value));

/* runtime.asm, ati family only. */
extern unsigned short __far __pascal V9xPciReadViBars(
    unsigned long __far *bar0, unsigned long __far *bar5);
extern unsigned short __far __pascal V9xMiniViMap(
    unsigned long bar5, unsigned long bar0, unsigned long __far *mmio,
    unsigned long __far *ring, unsigned long __far *ring_bytes);

/* V9X_VI_MMIO_BYTES in vi_sdma.h and the mini-VDD: the register BAR. */
#define V9X_MULLINS_MMIO_BYTES 0x00040000ul
/* V9X_VI_RING_WINDOW_BYTES in vi_sdma.h: the window SDMA's ring and the
 * graphics CP's ring, shaders and vertex arena share. */
#define V9X_MULLINS_RING_WINDOW_BYTES 0x00400000ul
/*
 * The heap: 128 MiB of the 256 MiB carve-out from BAR0's start, as the
 * Carrizo's first DirectX 9 heap (docs\decisions\
 * 2026-12-20-carrizo-128-mib-heap.md). It ends below the ring window at
 * BAR0 + 240 MiB and inside the write-combined BAR. The family's 16 MiB
 * ran out in 3DMark2001 SE at 800x600 (GitHub 86). A refused mapping is
 * halved by enable16.c and the heap follows it.
 *
 * 192 MiB as the Carrizo's: above the heap's 128, the 64 MiB span the HAL
 * places vertex and index buffers in (V9X_VI_VB_SPAN_BYTES in vi_sdma.h).
 * Still below the ring window at 240 MiB.
 */
#define V9X_MULLINS_MAP_BYTES 0x0C000000ul

/* How far the engine hook got, and the BARs it read, for
 * v9x_mullins_publish_diagnostics, as Carrizo's row records them. */
static const char *v9x_mullins_engine_state = "not-run";
static unsigned long v9x_mullins_bar0;
static unsigned long v9x_mullins_bar5;
static unsigned long v9x_mullins_map_reason;
static unsigned long v9x_mullins_map_value;

static void v9x_mullins_fill_engine(unsigned long framebuffer_linear_base,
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

    (void)framebuffer_linear_base;
    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_NONE;
    *engine_caps = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;

    if (V9xPciReadViBars(&bar0, &bar5) == 0u) {
        v9x_mullins_engine_state = "bars-refused";
        return;
    }
    v9x_mullins_bar0 = bar0;
    v9x_mullins_bar5 = bar5;
    if (V9xMiniViMap(bar5, bar0, &mmio, &ring, &bytes) == 0u ||
        mmio == 0ul || ring == 0ul || bytes == 0ul) {
        /* On a refusal the wrapper leaves the mini-VDD's reason in bytes
         * and the value it refused in ring. */
        v9x_mullins_engine_state = "map-refused";
        v9x_mullins_map_reason = bytes;
        v9x_mullins_map_value = ring;
        return;
    }
    v9x_mullins_engine_state = "engine";
    *control_linear_base = mmio;
    *mapped_aperture_bytes = V9X_MULLINS_MMIO_BYTES;
    *engine_type = V9X_DD_ENGINE_TYPE_ATI_VI;
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY |
                   V9X_DD_ENGINE_CAP_FLIP |
                   V9X_DD_ENGINE_CAP_VI_MULLINS;
    /* Direct3D through the GFX7 CP, which engines\vi_cp.c brings up with
     * Mullins' microcode, gpu_init and start of stream and GCN 2 shaders
     * (docs\decisions\2026-11-08-mullins-first-3d-draws.md): only when
     * the mini-VDD mapped the whole window, as on Carrizo. DDI 8 for the
     * pixel shaders the HAL builds (docs\plans\ati-mullins-dx9.md). */
    if (bytes >= V9X_MULLINS_RING_WINDOW_BYTES) {
        *engine_caps |= V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_D3D_DDI8;
    }
    (void)v9x_ati_write_combine_window_leaf(ring, bytes);
    *ring_linear_base = ring;
    *ring_bytes = bytes;
}

static void v9x_mullins_hex(char *text, unsigned long value)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned short index;

    for (index = 0u; index < 8u; ++index) {
        text[index] = digits[(unsigned short)((value >>
                                               ((7u - index) * 4u)) & 0xful)];
    }
    text[8] = '\0';
}

/*
 * The engine hook's outcome, for the family's V9XHW.INI publisher, which
 * runs after the hook. External because ati_hw16.c calls it for this chip;
 * a family-internal symbol, not an export, as Carrizo's is.
 */
void v9x_mullins_publish_diagnostics(v9x_hw16_write_fn write)
{
    char text[9];

    write("MullinsEngine", v9x_mullins_engine_state);
    v9x_mullins_hex(text, v9x_mullins_bar0);
    write("MullinsBar0", text);
    v9x_mullins_hex(text, v9x_mullins_bar5);
    write("MullinsBar5", text);
    v9x_mullins_hex(text, v9x_mullins_map_reason);
    write("MullinsMapReason", text);
    v9x_mullins_hex(text, v9x_mullins_map_value);
    write("MullinsMapValue", text);
}

/*
 * Not static: the per-object audit resolves this symbol by name out of the
 * link map to prove this chip's module is actually in the family image.
 */
const V9X_HW16_DEVICE v9x_cik_mullins_device = {
    0x1002u, 0x9854u,
    "AMD Radeon R3E (Mullins)",
    "1002", "9854",
    "ati-cik-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-vi-cp",
    0,
    v9x_mullins_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_MULLINS_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    /* Write-combined as Carrizo's row is (5dfe395c): the same eng_vi.c and
     * vi_cp.c drain the write-combining buffers before every SDMA and CP
     * kick, and the mapping lies inside BAR0, whose SDMA and CP
     * windows at 240 and 248 MiB are mapped apart from it. Uncached, the
     * frame buffer took writes at 31.7 MB/s on M-JJN1ZZ, and with the
     * screen shadow every GDI call ran at about 30 MB/s
     * (docs\decisions\2026-11-12-ati-screen-shadow.md). Since 2026-11-18
     * the whole BAR, so the windows are write-combined too, as the Oland's
     * (V9X_HW16_WC_BAR256); not yet run here. */
    V9X_HW16_WC_BAR256,
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    /* GDI has no engine here, and the R3E read its screen at 5 MB/s under
     * vbe until the shadow (docs\decisions\2026-11-12-ati-screen-shadow.md). */
    V9X_HW16_SCREEN_SHADOW
};

/*
 * The alias: Mullins as the desktop A4-6210's Radeon R3. Linux has one
 * configuration for CHIP_MULLINS, whichever id it carries. From a DOS
 * survey, not run (docs\decisions\2026-12-24-mullins-9850-a4-6210.md).
 */
const V9X_HW16_DEVICE v9x_cik_mullins_9850_device = {
    0x1002u, 0x9850u,
    "AMD Radeon R3 (Beema)",
    "1002", "9850",
    "ati-cik-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-vi-cp",
    0,
    v9x_mullins_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_MULLINS_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    V9X_HW16_WC_BAR256,     /* as the 9854's */
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    V9X_HW16_SCREEN_SHADOW  /* as the 9854's */
};
