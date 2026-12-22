/*
 * AMD Carrizo, PCI 1002:9874 rev 88 (Radeon R7E, GCN 3), the GPU in the
 * GX-420GI APU.
 *
 * The physical target is the remote-help machine M-XP7053 since 2026-10-28:
 * an HP board, subsystem 103C:8158. The VBE reports 48 MiB and its
 * framebuffer at E0000000 (BAR0); the video memory is a 512 MiB carve-out
 * of system RAM, the registers a 256 KiB window at FEB00000 (BAR5)
 * (docs\decisions\2026-10-28-carrizo-register-probe.md).
 *
 * Carrizo shares nothing with Evergreen below PCI/VGA except the display
 * controller's register layout, and every engine it has runs AMD microcode
 * before it does anything (docs\plans\ati-carrizo-gfx8.md). The VBE sets
 * modes and reports the framebuffer. The engine hook claims SDMA0 for
 * DirectDraw fill and copy, whose microcode and packets ran byte-exact on
 * this chip (docs\decisions\2026-10-28-carrizo-sdma-write-probe.md): the
 * mini-VDD maps the register window and a 4 MiB window at BAR0 + 240 MiB,
 * past the 128 MiB the row maps for the heap, and eng_vi.c loads the
 * microcode and starts the ring once per mode. Without either window the
 * chip stays tier-0. The BIOS lists no 8 bpp mode; the runtime scan hides
 * the family's 8 bpp baseline rows.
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
#define V9X_CARRIZO_MMIO_BYTES 0x00040000ul
/* V9X_VI_RING_WINDOW_BYTES in vi_sdma.h: the window SDMA's ring and the
 * graphics CP's ring, shaders and vertex arena share (engines\vi_cp.c). */
#define V9X_CARRIZO_RING_WINDOW_BYTES 0x00400000ul
/*
 * The heap: 128 MiB of the carve-out from the framebuffer at BAR0's start,
 * as the Evergreen and GCN 1 rows map (cedar_hw16.c's V9X_CEDAR_MAP_BYTES).
 * The family's 16 MiB held a 1920x1080 X8R8G8B8 device with D24S8,
 * 3DMark03's, out of video memory (V9XD9 PoolZ9 on the t630, docs\
 * decisions\2026-12-20-carrizo-d24s8-stencil.md); VBE's 48 MiB is only
 * what the BIOS shows. It ends below the ring window at BAR0 + 240 MiB
 * (V9X_VI_RING_WINDOW_OFFSET in vi_sdma.h), where everything the engines
 * own lives, inside BAR0's 256 MiB, and inside the carve-out, which is at
 * least the 256 MiB eng_vi.c requires of CONFIG_MEMSIZE before it
 * validates. 240 MiB would fit too; 128 is the size the other rows have
 * run with. A refused mapping is halved by enable16.c's tier-0 retry and
 * the heap follows it (ati_hw16.c, v9x_ati_measure_video_memory).
 *
 * 192 MiB since 2026-12-22: the heap's 128 and, above it, the 64 MiB span
 * the HAL places vertex and index buffers in (V9X_VI_VB_SPAN_BYTES in
 * vi_sdma.h), which the measure takes off the top. 32 MiB taken from the
 * heap's own 128 held half of 3DMark03's buffers (548 of 1,055 refused,
 * the t630, boot 68). Still below the windows at 240 MiB and inside the
 * write-combined BAR.
 */
#define V9X_CARRIZO_MAP_BYTES 0x0C000000ul

/* How far the engine hook got, and the BARs it read, for
 * v9x_carrizo_publish_diagnostics: neither refusal leaves any other trace,
 * which is what Cedar's first boot with its hook taught (M-BXMFA8 boot 4). */
static const char *v9x_carrizo_engine_state = "not-run";
static unsigned long v9x_carrizo_bar0;
static unsigned long v9x_carrizo_bar5;
static unsigned long v9x_carrizo_map_reason;
static unsigned long v9x_carrizo_map_value;

static void v9x_carrizo_fill_engine(unsigned long framebuffer_linear_base,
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
        v9x_carrizo_engine_state = "bars-refused";
        return;
    }
    v9x_carrizo_bar0 = bar0;
    v9x_carrizo_bar5 = bar5;
    if (V9xMiniViMap(bar5, bar0, &mmio, &ring, &bytes) == 0u ||
        mmio == 0ul || ring == 0ul || bytes == 0ul) {
        /* On a refusal the wrapper leaves the mini-VDD's reason in bytes
         * and the value it refused in ring. */
        v9x_carrizo_engine_state = "map-refused";
        v9x_carrizo_map_reason = bytes;
        v9x_carrizo_map_value = ring;
        return;
    }
    v9x_carrizo_engine_state = "claimed";
    *control_linear_base = mmio;
    *mapped_aperture_bytes = V9X_CARRIZO_MMIO_BYTES;
    *engine_type = V9X_DD_ENGINE_TYPE_ATI_VI;
    /* Flips through display controller D1's surface address, taken at
     * the vertical blank (eg_scanout.c, which serves Evergreen's DCE 4 and
     * this DCE 11 alike and checks D1 is the controller scanning). */
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY |
                   V9X_DD_ENGINE_CAP_FLIP;
    /* Direct3D through the graphics CP (d3d_vi.c, engines\vi_cp.c), whose
     * ring, shaders and vertices share the window with SDMA's ring: only
     * when the mini-VDD mapped all of it. DDI 8 for the pixel shaders the
     * HAL builds in GCN 3 words (step 2 of docs\plans\
     * ati-carrizo-dx9-3dmark03.md), as oland_engine16.c stamps it. */
    if (bytes >= V9X_CARRIZO_RING_WINDOW_BYTES) {
        *engine_caps |= V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_D3D_DDI8;
    }
    (void)v9x_ati_write_combine_window_leaf(ring, bytes);
    *ring_linear_base = ring;
    *ring_bytes = bytes;
}

static void v9x_carrizo_hex(char *text, unsigned long value)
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
 * a family-internal symbol, not an export, as Cedar's is.
 */
void v9x_carrizo_publish_diagnostics(v9x_hw16_write_fn write)
{
    char text[9];

    write("CarrizoEngine", v9x_carrizo_engine_state);
    v9x_carrizo_hex(text, v9x_carrizo_bar0);
    write("CarrizoBar0", text);
    v9x_carrizo_hex(text, v9x_carrizo_bar5);
    write("CarrizoBar5", text);
    v9x_carrizo_hex(text, v9x_carrizo_map_reason);
    write("CarrizoMapReason", text);
    v9x_carrizo_hex(text, v9x_carrizo_map_value);
    write("CarrizoMapValue", text);
}

/*
 * Not static: the per-object audit resolves this symbol by name out of the
 * link map to prove this chip's module is actually in the family image.
 */
const V9X_HW16_DEVICE v9x_vi_carrizo_device = {
    0x1002u, 0x9874u,
    "AMD Radeon R7E (Carrizo)",
    "1002", "9874",
    "ati-vi-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-vi-cp",
    0,
    v9x_carrizo_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CARRIZO_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    /* Write-combined as the Evergreen rows are: eng_vi.c and vi_cp.c drain
     * the write-combining buffers before every SDMA and CP kick, and the
     * mapping lies inside the 256 MiB BAR0 (the SDMA and CP windows
     * at 240 and 248 MiB are mapped apart from it). Stage A planned it with
     * no refusal on M-XP7053 (V9XBOOT.INI Mtrr= r=0 s=4). Since 2026-11-18
     * the whole BAR, so the windows are write-combined too, as the Oland's
     * (V9X_HW16_WC_BAR256); not yet run here. */
    V9X_HW16_WC_BAR256,
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    /* GDI has no engine here and read the screen at 8 MB/s write-combined:
     * screen-to-screen copies, ScrollDC and SRCAND all bound by it
     * (docs\decisions\2026-11-12-ati-screen-shadow.md). */
    V9X_HW16_SCREEN_SHADOW
};
