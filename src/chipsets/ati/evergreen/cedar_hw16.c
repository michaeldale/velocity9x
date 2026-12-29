/*
 * AMD Radeon HD 5450, PCI 1002:68F9 (Evergreen "Cedar", PCIe).
 *
 * The physical target is the remote-help machine M-BXMFA8 since 2026-10-26:
 * subsystem 1028:010E, revision 00, HDMI audio at function 1 (1002:AA68),
 * 1024 MiB of VRAM on a 64-bit bus. Windows assigned a 256 MiB framebuffer
 * window at D0000000 (BAR0), a 128 KiB register window at FEAE0000 (BAR2)
 * and 256 I/O ports at D000 (BAR4); BAR0 and BAR2 are 64-bit
 * (docs\decisions\2026-10-26-cedar-register-probe.md).
 *
 * Evergreen shares nothing with the Mach64 or the Rage 128 below PCI/VGA,
 * and it has no fixed-function 2D engine. The VBE sets modes and reports
 * the framebuffer. The engine hook claims the async DMA engine for
 * DirectDraw fill and copy, whose packets ran byte-exact on this card
 * (docs\decisions\2026-10-26-cedar-dma-write-probe.md): the mini-VDD maps
 * the register window and a 4 MiB window at BAR0 + 240 MiB, past the
 * 16 MiB this family maps for the heap, and eng_eg.c starts the ring once
 * per mode. The same window holds the command processor's ring, shaders
 * and vertices, so with it mapped Direct3D is offered through the CP
 * (d3d_eg.c, eg_cp.c). Without either window the chip stays tier-0.
 *
 * The HD 7470, PCI 1002:6778 (Caicos, Linux's BTC generation, which keeps
 * Evergreen's DMA engine and display controllers), is a second row here
 * (Michael, 2026-10-31: one Evergreen module, a row per chip). Its target
 * is the remote-help machine M-D7TFW4: subsystem 174B:E145, 2048 MiB of
 * DDR3, BAR0 at C0000000, BAR2 FEA20000, VRAM at GPU F_00000000
 * (docs\decisions\2026-10-31-caicos-register-probe.md). The DMA engine's
 * packets ran byte-exact there with that address's high byte
 * (docs\decisions\2026-10-31-caicos-dma-write-probe.md), so it claims fill
 * and copy, and flips through D1, whose address eg_scanout.c now takes with
 * its high byte from the DMA engine. Its CP ran Caicos's own microcode
 * (docs\decisions\2026-10-31-caicos-cp-microcode.md), so it claims
 * Direct3D too, stamped V9X_DD_ENGINE_CAP_EG_CAICOS so the HAL loads that
 * microcode and Caicos's GPU configuration (eg_cp.c, eg_3d.c).
 *
 * The HD 5770, PCI 1002:68B8 (Juniper), is the third row. Its target is
 * M-BXMFA8, whose HD 5450 it replaced: subsystem 1002:2543, 1024 MiB of
 * GDDR5 on 128 bits, BAR0 at D0000000, BAR2 FEAE0000, VRAM at GPU 0, ten
 * SIMDs, its DMA engine and CP measured as Cedar's and Caicos's were
 * (docs\decisions\2026-11-01-juniper-bring-up.md). Stamped
 * V9X_DD_ENGINE_CAP_EG_JUNIPER for its microcode, contexts, GPU
 * configuration and vertex cache.
 *
 * The HD 5570, PCI 1002:68D9 (Redwood PRO), is the fifth row. It has not
 * run here: GitHub issue 16's survey (a Gigabyte board, subsystem
 * 1458:21E0, BAR0 at D0000000 and BAR2 EFFE0000 laid out as Juniper's,
 * VBE 3.0 "REDWOOD") is all that is known of it
 * (docs\decisions\2026-11-07-redwood-row-unmeasured.md). Its DMA engine
 * and display controller are Evergreen's, so it claims what Juniper does,
 * stamped V9X_DD_ENGINE_CAP_EG_REDWOOD for its ME microcode, contexts, GPU
 * configuration and vertex cache.
 *
 * The HD 7570, PCI 1002:675D (Turks PRO, BTC like Caicos), is another row.
 * It has not run here: GitHub issue 36's DOS survey (a Dell OEM board,
 * subsystem 1028:2B20, BAR0 at D0000000 and BAR2 FEAE0000, both 64-bit,
 * VBE 3.0 "TURKS", GDDR5) is all that is known of it
 * (docs\decisions\2026-11-28-turks-hd7570-from-a-survey.md). Its DMA engine
 * and display controller are Evergreen's, so it claims what Caicos and
 * Redwood do. Every engine cap bit is taken, so it is not stamped: it takes
 * Cedar's hook and claims, and the HAL tells it by its PCI id (pci_device)
 * for its PFP microcode, contexts, GPU configuration and vertex cache.
 *
 * The AMD C-50's Radeon HD 6250, PCI 1002:9804 (Wrestler, Linux's
 * CHIP_PALM, the first Fusion chips), is another row. It has not run here:
 * GitHub issue 95's account of a Lenovo G475's DOS survey (subsystem
 * 17AA:397C, at 00:01.0, BAR0 at E0000000 and BAR2 F0200000, a 384 MiB
 * carve-out of system memory) is all that is known of it
 * (docs\decisions\2026-12-28-hd6250-palm-from-a-survey.md). Linux gives it
 * Cedar's numbers throughout, so it takes Cedar's hook and claims, and the
 * HAL tells it by its PCI id for its own microcode, for its memory's start
 * and size, which Fusion chips keep differently, and to leave its clocks to
 * the BIOS.
 *
 * The A10-5700's Radeon HD 7660D, PCI 1002:9901 (Trinity, Linux's
 * CHIP_ARUBA, Cayman's VLIW4 generation), is the fourth row (Michael,
 * 2026-11-03). Its target is M-D7TFW4 since the HD 7470 left it:
 * subsystem 1025:070A, at 00:01.0, a 256 MiB carve-out of system memory at
 * GPU F_00000000, BAR0 C0000000-CFFFFFFF and BAR2 FEF00000, both 32-bit
 * (docs\decisions\2026-11-03-trinity-tier0-and-registers.md). Its first DMA
 * engine is Evergreen's and ran byte-exact
 * (docs\decisions\2026-11-03-trinity-dma-write-probe.md), so it claims
 * fill, copy and flips through D1. Its CP ran AMD's Aruba microcode and
 * drew Linux's textured copy through the Cayman module
 * (docs\decisions\2026-11-03-trinity-first-3d-draw.md), so it claims
 * Direct3D too. Stamped V9X_DD_ENGINE_CAP_EG_TRINITY: eng_eg.c leaves
 * DMA_MODE alone as Linux's cayman_dma_resume does, and the HAL takes
 * Cayman's CP bring-up, streams and shader control flow (eg_cp.c,
 * d3d_eg.c).
 *
 * The Radeon HD 2600 XT, PCI 1002:9588 (RV630, R6xx: the generation before
 * Evergreen), is the sixth row, here and not in a module of its own
 * because the family's _TEXT has no room for one (audit-family-binary.ps1's
 * budget; a module of its own was 1,127 bytes and 789 over). Its hook is
 * the Evergreen hook with another engine type: the same BAR read, the same
 * EG_MAP (which takes R6xx's CONFIG_MEMSIZE in bytes) and the same
 * diagnostics keys. Its engine is eng_r6.c, fill and copy only. Target:
 * the remote-help machine M-NZHWBR, a Gigabyte board, subsystem 1458:216C,
 * 256 MiB at GPU E0000000, BAR0 E0000000, BAR2 F7E20000, a 64 KiB register
 * BAR (docs\decisions\2026-11-13-rv630-register-probe.md); its DMA engine's
 * rules were measured there (docs\decisions\2026-11-13-rv630-dma-write-
 * probe.md). A board whose BAR2 is 64 KiB but not 128 KiB aligned is
 * refused by the BAR read and stays tier-0. Not write-combined: that was
 * not measured on this card. The heap is the Evergreen rows' 128 MiB.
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

/* eg_audio16.c (LEAFCODE): the HDMI audio outcome, for the diagnostics. */
const char * V9X_LEAF_FAR v9x_eg_audio_state(void);

/* rs880_panel16.c (LEAFCODE): the HD 4200's panel outcome. */
const char * V9X_LEAF_FAR v9x_rs880_panel_state(void);

/* runtime.asm, ati family only. */
extern unsigned short __far __pascal V9xPciReadEgBars(
    unsigned long __far *bar0, unsigned long __far *bar2);
extern unsigned short __far __pascal V9xMiniEgMap(
    unsigned long bar2, unsigned long bar0, unsigned long __far *mmio,
    unsigned long __far *ring, unsigned long __far *ring_bytes);

/* V9X_EG_MMIO_BYTES in eg_dma.h and the mini-VDD: the register BAR. */
#define V9X_CEDAR_MMIO_BYTES 0x00020000ul
/* V9X_EG_WINDOW_BYTES in eg_3d.h: a window this large holds the CP's
 * ring, shaders and vertex arena beside the DMA ring, and Direct3D is
 * offered (d3d_eg.c). A smaller one is the DMA ring's alone. */
#define V9X_CEDAR_3D_WINDOW_BYTES 0x00400000ul

/* How far the engine hook got, and the BARs it read, for
 * v9x_cedar_publish_diagnostics: neither refusal leaves any other trace,
 * and the first boot with the hook (M-BXMFA8 boot 4) claimed nothing. */
static const char *v9x_cedar_engine_state = "not-run";
static unsigned long v9x_cedar_bar0;
static unsigned long v9x_cedar_bar2;
static unsigned long v9x_cedar_map_reason;
static unsigned long v9x_cedar_map_value;

/* What each chip claims once both windows are mapped. DirectX 8 pixel
 * shaders (DDI 8) on every chip with Cedar's VLIW5 shader core, measured on
 * Cedar (docs\plans\ati-terascale-ps11.md); a chip that misbehaves loses the
 * bit here. Not Trinity, whose core is VLIW4 and has no translator yet. */
#define V9X_CEDAR_CLAIMED_CAPS  (V9X_DD_ENGINE_CAP_SOLID_FILL | \
                                 V9X_DD_ENGINE_CAP_SCREEN_COPY | \
                                 V9X_DD_ENGINE_CAP_FLIP | \
                                 V9X_DD_ENGINE_CAP_D3D | \
                                 V9X_DD_ENGINE_CAP_D3D_DDI8)
#define V9X_JUNIPER_CLAIMED_CAPS (V9X_DD_ENGINE_CAP_SOLID_FILL | \
                                  V9X_DD_ENGINE_CAP_SCREEN_COPY | \
                                  V9X_DD_ENGINE_CAP_FLIP | \
                                  V9X_DD_ENGINE_CAP_D3D | \
                                  V9X_DD_ENGINE_CAP_D3D_DDI8 | \
                                  V9X_DD_ENGINE_CAP_EG_JUNIPER)
#define V9X_REDWOOD_CLAIMED_CAPS (V9X_DD_ENGINE_CAP_SOLID_FILL | \
                                  V9X_DD_ENGINE_CAP_SCREEN_COPY | \
                                  V9X_DD_ENGINE_CAP_FLIP | \
                                  V9X_DD_ENGINE_CAP_D3D | \
                                  V9X_DD_ENGINE_CAP_D3D_DDI8 | \
                                  V9X_DD_ENGINE_CAP_EG_REDWOOD)
#define V9X_CAICOS_CLAIMED_CAPS (V9X_DD_ENGINE_CAP_SOLID_FILL | \
                                 V9X_DD_ENGINE_CAP_SCREEN_COPY | \
                                 V9X_DD_ENGINE_CAP_FLIP | \
                                 V9X_DD_ENGINE_CAP_D3D | \
                                 V9X_DD_ENGINE_CAP_D3D_DDI8 | \
                                 V9X_DD_ENGINE_CAP_EG_CAICOS)
#define V9X_TRINITY_CLAIMED_CAPS (V9X_DD_ENGINE_CAP_SOLID_FILL | \
                                  V9X_DD_ENGINE_CAP_SCREEN_COPY | \
                                  V9X_DD_ENGINE_CAP_FLIP | \
                                  V9X_DD_ENGINE_CAP_D3D | \
                                  V9X_DD_ENGINE_CAP_EG_TRINITY)
/* Flips through D1GRPH (rs690_scanout.c, the RS690's AVIVO sequence).
 * Direct3D through the CP (r6_cp.c, d3d_r6.c) once the 3D window is
 * mapped, as on the Evergreen rows. */
#define V9X_RV630_CLAIMED_CAPS (V9X_DD_ENGINE_CAP_SOLID_FILL | \
                                V9X_DD_ENGINE_CAP_SCREEN_COPY | \
                                V9X_DD_ENGINE_CAP_FLIP | \
                                V9X_DD_ENGINE_CAP_D3D)
/* The RV610 (HD 2400 Pro): the RV630's DMA engine and D1 flips, and
 * Direct3D through the CP on its own ME microcode, contexts, tiling and
 * texture-cache vertex fetch (r6_3d.c), all four of V9XR63D's draws exact
 * on M-NZHWBR (docs\decisions\2026-11-15-rv610-hd2400pro-bring-up.md). */
#define V9X_RV610_CLAIMED_CAPS (V9X_DD_ENGINE_CAP_SOLID_FILL | \
                                V9X_DD_ENGINE_CAP_SCREEN_COPY | \
                                V9X_DD_ENGINE_CAP_FLIP | \
                                V9X_DD_ENGINE_CAP_D3D | \
                                V9X_DD_ENGINE_CAP_R6_RV610)

static void v9x_evergreen_fill_engine(unsigned long claimed_type,
                                      unsigned long claimed_caps,
                                      unsigned long *control_linear_base,
                                      unsigned long *mapped_aperture_bytes,
                                      unsigned long *engine_type,
                                      unsigned long *engine_caps,
                                      unsigned long *gtt_linear_base,
                                      unsigned long *ring_linear_base,
                                      unsigned long *ring_bytes)
{
    unsigned long bar0 = 0ul;
    unsigned long bar2 = 0ul;
    unsigned long mmio = 0ul;
    unsigned long ring = 0ul;
    unsigned long bytes = 0ul;

    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_NONE;
    *engine_caps = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;

    if (V9xPciReadEgBars(&bar0, &bar2) == 0u) {
        v9x_cedar_engine_state = "bars-refused";
        return;
    }
    v9x_cedar_bar0 = bar0;
    v9x_cedar_bar2 = bar2;
    if (V9xMiniEgMap(bar2, bar0, &mmio, &ring, &bytes) == 0u ||
        mmio == 0ul || ring == 0ul || bytes == 0ul) {
        /* On a refusal the wrapper leaves the mini-VDD's reason in bytes
         * and the value it refused in ring. */
        v9x_cedar_engine_state = "map-refused";
        v9x_cedar_map_reason = bytes;
        v9x_cedar_map_value = ring;
        return;
    }
    v9x_cedar_engine_state = "claimed";
    *control_linear_base = mmio;
    *mapped_aperture_bytes = V9X_CEDAR_MMIO_BYTES;
    *engine_type = claimed_type;
    /* Flips through display controller D1's surface address, taken at
     * the vertical blank (eg_scanout.c, which also checks D1 is the
     * controller scanning). */
    *engine_caps = claimed_caps & ~V9X_DD_ENGINE_CAP_D3D;
    if (bytes >= V9X_CEDAR_3D_WINDOW_BYTES) {
        *engine_caps |= claimed_caps & V9X_DD_ENGINE_CAP_D3D;
    }
    (void)v9x_ati_write_combine_window_leaf(ring, bytes);
    *ring_linear_base = ring;
    *ring_bytes = bytes;
}

static void v9x_cedar_fill_engine(unsigned long framebuffer_linear_base,
                                  unsigned long *control_linear_base,
                                  unsigned long *mapped_aperture_bytes,
                                  unsigned long *engine_type,
                                  unsigned long *engine_caps,
                                  unsigned long *gtt_linear_base,
                                  unsigned long *ring_linear_base,
                                  unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    v9x_evergreen_fill_engine(V9X_DD_ENGINE_TYPE_ATI_EVERGREEN,
                              V9X_CEDAR_CLAIMED_CAPS, control_linear_base,
                              mapped_aperture_bytes, engine_type,
                              engine_caps, gtt_linear_base,
                              ring_linear_base, ring_bytes);
}

static void v9x_juniper_fill_engine(unsigned long framebuffer_linear_base,
                                    unsigned long *control_linear_base,
                                    unsigned long *mapped_aperture_bytes,
                                    unsigned long *engine_type,
                                    unsigned long *engine_caps,
                                    unsigned long *gtt_linear_base,
                                    unsigned long *ring_linear_base,
                                    unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    v9x_evergreen_fill_engine(V9X_DD_ENGINE_TYPE_ATI_EVERGREEN,
                              V9X_JUNIPER_CLAIMED_CAPS, control_linear_base,
                              mapped_aperture_bytes, engine_type,
                              engine_caps, gtt_linear_base,
                              ring_linear_base, ring_bytes);
}

static void v9x_redwood_fill_engine(unsigned long framebuffer_linear_base,
                                    unsigned long *control_linear_base,
                                    unsigned long *mapped_aperture_bytes,
                                    unsigned long *engine_type,
                                    unsigned long *engine_caps,
                                    unsigned long *gtt_linear_base,
                                    unsigned long *ring_linear_base,
                                    unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    v9x_evergreen_fill_engine(V9X_DD_ENGINE_TYPE_ATI_EVERGREEN,
                              V9X_REDWOOD_CLAIMED_CAPS, control_linear_base,
                              mapped_aperture_bytes, engine_type,
                              engine_caps, gtt_linear_base,
                              ring_linear_base, ring_bytes);
}

static void v9x_caicos_fill_engine(unsigned long framebuffer_linear_base,
                                   unsigned long *control_linear_base,
                                   unsigned long *mapped_aperture_bytes,
                                   unsigned long *engine_type,
                                   unsigned long *engine_caps,
                                   unsigned long *gtt_linear_base,
                                   unsigned long *ring_linear_base,
                                   unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    v9x_evergreen_fill_engine(V9X_DD_ENGINE_TYPE_ATI_EVERGREEN,
                              V9X_CAICOS_CLAIMED_CAPS, control_linear_base,
                              mapped_aperture_bytes, engine_type,
                              engine_caps, gtt_linear_base,
                              ring_linear_base, ring_bytes);
}

static void v9x_trinity_fill_engine(unsigned long framebuffer_linear_base,
                                    unsigned long *control_linear_base,
                                    unsigned long *mapped_aperture_bytes,
                                    unsigned long *engine_type,
                                    unsigned long *engine_caps,
                                    unsigned long *gtt_linear_base,
                                    unsigned long *ring_linear_base,
                                    unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    v9x_evergreen_fill_engine(V9X_DD_ENGINE_TYPE_ATI_EVERGREEN,
                              V9X_TRINITY_CLAIMED_CAPS, control_linear_base,
                              mapped_aperture_bytes, engine_type,
                              engine_caps, gtt_linear_base,
                              ring_linear_base, ring_bytes);
}

/* The R6xx rows: Evergreen's BAR read, map and diagnostics, R6xx's engine
 * (eng_r6.c). One hook for every chip, picking the caps by the active row:
 * a second hook of its own put the family's _TEXT 13 bytes over budget.
 * The Mobility HD 4200 (RS880M) claims the RV610's caps, identity bit
 * included: Linux gives both chips r600_gpu_init's same values. The HAL
 * tells them apart by PCI id for the RS880's own RS780 microcode
 * (r6_cp.c). */
extern const V9X_HW16_DEVICE v9x_r600_rv610_device;
extern const V9X_HW16_DEVICE v9x_r600_rs880_device;

static void v9x_rv630_fill_engine(unsigned long framebuffer_linear_base,
                                  unsigned long *control_linear_base,
                                  unsigned long *mapped_aperture_bytes,
                                  unsigned long *engine_type,
                                  unsigned long *engine_caps,
                                  unsigned long *gtt_linear_base,
                                  unsigned long *ring_linear_base,
                                  unsigned long *ring_bytes)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();

    (void)framebuffer_linear_base;
    v9x_evergreen_fill_engine(V9X_DD_ENGINE_TYPE_ATI_R600,
                              device == &v9x_r600_rv610_device ||
                                      device == &v9x_r600_rs880_device ?
                                  V9X_RV610_CLAIMED_CAPS :
                                  V9X_RV630_CLAIMED_CAPS,
                              control_linear_base,
                              mapped_aperture_bytes, engine_type,
                              engine_caps, gtt_linear_base,
                              ring_linear_base, ring_bytes);
}

static void v9x_cedar_hex(char *text, unsigned long value)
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
 * a family-internal symbol, not an export.
 */
void v9x_cedar_publish_diagnostics(v9x_hw16_write_fn write)
{
    char text[9];

    write("EvergreenEngine", v9x_cedar_engine_state);
    v9x_cedar_hex(text, v9x_cedar_bar0);
    write("EvergreenBar0", text);
    v9x_cedar_hex(text, v9x_cedar_bar2);
    write("EvergreenBar2", text);
    v9x_cedar_hex(text, v9x_cedar_map_reason);
    write("EvergreenMapReason", text);
    v9x_cedar_hex(text, v9x_cedar_map_value);
    write("EvergreenMapValue", text);
    /* HDMI audio after the last mode set (eg_audio16.c). */
    write("DisplayAudio", v9x_eg_audio_state());
    /* The HD 4200's panel after the last mode set (rs880_panel16.c). */
    write("PanelScanout", v9x_rs880_panel_state());
}

/*
 * The DirectDraw heap's mapping: 128 MiB of BAR0, not the 16 MiB the ati
 * family maps for its older chips, for both rows. The VBE reports 16 MiB on
 * M-BXMFA8's 1 GiB card and on M-D7TFW4's 2 GiB one, and at Quake 3's maximum texture detail 801 textures did not
 * fit in that (docs\decisions\2026-10-27-cedar-page-flips.md). 128 MiB lies
 * inside the 256 MiB BAR0 this chip has, below the engine window at BAR0 +
 * 240 MiB, and inside the 256 MiB of VRAM the mini-VDD requires before it
 * maps that window (CONFIG_MEMSIZE, loader.asm). A host that refuses the
 * mapping is asked again for less (enable16.c, v9x_vbe_map_smaller).
 */
#define V9X_CEDAR_MAP_BYTES 0x08000000ul

/*
 * The heap is the whole mapping: the card holds at least the 256 MiB the
 * mini-VDD checks for, so every byte mapped is memory, whatever 4F00h
 * said. External for ati_hw16.c's measure_video_memory hook, which asks it
 * only for this chip; a family-internal symbol, not an export.
 */
unsigned long v9x_cedar_measure_video_memory(unsigned long mapped_bytes,
                                             unsigned long reported_bytes)
{
    (void)reported_bytes;
    return mapped_bytes;
}

/*
 * Not static: the per-object audit resolves this symbol by name out of the
 * link map to prove this chip's module is actually in the family image.
 */
const V9X_HW16_DEVICE v9x_evergreen_cedar_device = {
    0x1002u, 0x68F9u,
    "AMD Radeon HD 5450 (Cedar)",
    "1002", "68F9",
    "ati-evergreen-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-evergreen-cp",
    0,
    v9x_cedar_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    /* Write-combined as Trinity's row is: the same engine code and its
     * drains, and the 128 MiB mapping inside BAR0. Measured on Trinity
     * only (docs\decisions\2026-11-08-trinity-write-combining.md). Since
     * 2026-11-18 the whole 256 MiB BAR0, so the CP's ring window at 240
     * MiB is write-combined too, as the Oland's (V9X_HW16_WC_BAR256); not
     * yet run on an Evergreen card. */
    V9X_HW16_WC_BAR256,
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    /* GDI has no engine on any Evergreen chip and reads the screen at 8
     * MB/s on Trinity, so it draws into the shadow, as Carrizo's does
     * (docs\decisions\2026-11-12-ati-screen-shadow.md). */
    V9X_HW16_SCREEN_SHADOW
};

/* Not static, for the same audit. */
const V9X_HW16_DEVICE v9x_evergreen_juniper_device = {
    0x1002u, 0x68B8u,
    "AMD Radeon HD 5770 (Juniper)",
    "1002", "68B8",
    "ati-evergreen-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-evergreen-cp",
    0,
    v9x_juniper_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    V9X_HW16_WC_BAR256,     /* as Cedar's */
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    V9X_HW16_SCREEN_SHADOW  /* as Cedar's */
};

/* Not static, for the same audit. */
const V9X_HW16_DEVICE v9x_evergreen_redwood_device = {
    0x1002u, 0x68D9u,
    "AMD Radeon HD 5570 (Redwood)",
    "1002", "68D9",
    "ati-evergreen-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-evergreen-cp",
    0,
    v9x_redwood_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    V9X_HW16_WC_BAR256,     /* as Cedar's */
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    V9X_HW16_SCREEN_SHADOW  /* as Cedar's */
};

/* Not static, for the same audit. Cedar's hook: Turks claims Cedar's caps
 * and carries no identity bit, the HAL reading its PCI id instead. */
const V9X_HW16_DEVICE v9x_evergreen_turks_device = {
    0x1002u, 0x675Du,
    "AMD Radeon HD 7570 (Turks)",
    "1002", "675D",
    "ati-evergreen-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-evergreen-cp",
    0,
    v9x_cedar_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    V9X_HW16_WC_BAR256,     /* as Cedar's */
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    V9X_HW16_SCREEN_SHADOW  /* as Cedar's */
};

/* Not static, for the same audit. Cedar's hook, for Turks's reason. The
 * 128 MiB heap map and the engine window at BAR0 + 240 MiB need the 256 MiB
 * the mini-VDD checks CONFIG_MEMSIZE for; a smaller carve-out leaves the
 * row without its engine. */
const V9X_HW16_DEVICE v9x_evergreen_palm_device = {
    0x1002u, 0x9804u,
    "AMD Radeon HD 6250 (Wrestler)",
    "1002", "9804",
    "ati-evergreen-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-evergreen-cp",
    0,
    v9x_cedar_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    V9X_HW16_WC_BAR256,     /* as Cedar's */
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    V9X_HW16_SCREEN_SHADOW  /* as Cedar's */
};

/* Not static, for the same audit. */
const V9X_HW16_DEVICE v9x_evergreen_caicos_device = {
    0x1002u, 0x6778u,
    "AMD Radeon HD 7470 (Caicos)",
    "1002", "6778",
    "ati-evergreen-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-evergreen-cp",
    0,
    v9x_caicos_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    V9X_HW16_WC_BAR256,     /* as Cedar's */
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    V9X_HW16_SCREEN_SHADOW  /* as Cedar's */
};

/*
 * The aliases: Cedar under its later retail id (HD 7350, 8350, R5 220) and
 * Caicos as the HD 6450, 7450 and R5 230. Linux's drm_pciids.h binds them
 * as CHIP_CEDAR and CHIP_CAICOS with their siblings' flags, and
 * evergreen_gpu_init has one configuration for each chip. Not surveyed and
 * not run (docs\decisions\2026-12-15-eleven-sibling-ids-claimed-unrun.md).
 */
const V9X_HW16_DEVICE v9x_evergreen_cedar_68fa_device = {
    0x1002u, 0x68FAu,
    "AMD Radeon HD 7350 (Cedar)",
    "1002", "68FA",
    "ati-evergreen-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-evergreen-cp",
    0,
    v9x_cedar_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    V9X_HW16_WC_BAR256,     /* as Cedar's */
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    V9X_HW16_SCREEN_SHADOW  /* as Cedar's */
};

const V9X_HW16_DEVICE v9x_evergreen_caicos_6779_device = {
    0x1002u, 0x6779u,
    "AMD Radeon HD 6450 (Caicos)",
    "1002", "6779",
    "ati-evergreen-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-evergreen-cp",
    0,
    v9x_caicos_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    V9X_HW16_WC_BAR256,     /* as Cedar's */
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    V9X_HW16_SCREEN_SHADOW  /* as Cedar's */
};

/* Not static, for the same audit. The 128 MiB heap map and the engine
 * window at BAR0 + 240 MiB both lie inside its 256 MiB BAR0. */
const V9X_HW16_DEVICE v9x_evergreen_trinity_device = {
    0x1002u, 0x9901u,
    "AMD Radeon HD 7660D (Trinity)",
    "1002", "9901",
    "ati-evergreen-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-evergreen-cp",
    0,
    v9x_trinity_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    /* Write-combined over the 128 MiB mapping, which lies inside BAR0 (a
     * 256 MiB window at C0000000 on M-D7TFW4). The DMA engine and the CP
     * already drain the CPU's write-combining buffers before each kick
     * (eng_eg.c, eg_cp.c), as the Rage 128's does. FbWrite 312 to 2,720
     * MB/s (docs\decisions\2026-11-08-trinity-write-combining.md). Since
     * 2026-11-18 the whole 256 MiB BAR0, the CP's ring window at 240 MiB
     * included, as the Oland's (V9X_HW16_WC_BAR256); not yet run here. */
    V9X_HW16_WC_BAR256,
    v9x_ati_write_combine,  /* write_combine_fallback: PAT (ati_hw16.c) */
    V9X_HW16_SCREEN_SHADOW  /* as Cedar's */
};

/* Not static, for the same audit. The 128 MiB heap map, Stage A write
 * combining; the shadow on, as the vbe driver it replaces ran this card
 * (V9XHW.INI ScreenShadow=on, 2026-11-13 audit). */
const V9X_HW16_DEVICE v9x_r600_rv630_device = {
    0x1002u, 0x9588u,
    "ATI Radeon HD 2600 XT (RV630)",
    "1002", "9588",
    "ati-r600-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-r600-cp",
    0,
    v9x_rv630_fill_engine,
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    /* The Evergreen rows' 128 MiB heap: in the VBE's 16 MiB, 3DMark 2000
     * had 6,837 mip chains find no block (M-NZHWBR boot 16) and drew
     * them from level 0. The card's CONFIG_MEMSIZE is 256 MiB. */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    0u,                     /* write_combine: Stage A */
    0,                      /* write_combine_fallback */
    V9X_HW16_SCREEN_SHADOW
};

/* Not static, for the same audit. The RV630's row with the RV610's id: the
 * same BAR layout and 256 MiB at GPU E0000000 on M-NZHWBR's Sapphire board,
 * subsystem 174B:E370 (docs\decisions\2026-11-15-rv610-hd2400pro-
 * bring-up.md); the same heap, Stage A and shadow choices. */
const V9X_HW16_DEVICE v9x_r600_rv610_device = {
    0x1002u, 0x94C3u,
    "ATI Radeon HD 2400 Pro (RV610)",
    "1002", "94C3",
    "ati-r600-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-r600-cp",
    0,
    v9x_rv630_fill_engine,  /* the R6xx hook: caps by row */
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    0u,                     /* write_combine: Stage A */
    0,                      /* write_combine_fallback */
    V9X_HW16_SCREEN_SHADOW
};

/* Not static, for the same audit. The RV610's row with the RS880M's id: a
 * 256 MiB carve-out of system RAM (CONFIG_MEMSIZE 10000000h) at GPU
 * C0000000, seen through a 32-bit BAR0 at E0000000, and a 32-bit register
 * BAR2, on M-08VNTK's Toshiba board, subsystem 1179:FDE4
 * (docs\decisions\2026-12-09-rs880-hd4200-survey.md). The 128 MiB heap
 * and the window at BAR0 + 240 MiB both lie inside the carve-out. */
const V9X_HW16_DEVICE v9x_r600_rs880_device = {
    0x1002u, 0x9712u,
    "ATI Mobility Radeon HD 4200 (RS880M)",
    "1002", "9712",
    "ati-r600-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-r600-cp",
    0,                      /* enable_aperture: the panel is the family's
                               panel_scanout hook (rs880_panel16.c) */
    v9x_rv630_fill_engine,  /* the R6xx hook: caps by row */
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    0u,                     /* write_combine: Stage A */
    0,                      /* write_combine_fallback */
    V9X_HW16_SCREEN_SHADOW
};

/* Not static, for the same audit. The RV730's row below with the M92's id
 * (an RV710): 512 MiB at GPU 0, a 32-bit BAR0 at C0000000 and register BAR2
 * at DA000000, on M-ZED3TD's HP laptop, subsystem 103C:3628
 * (docs\decisions\2026-12-29-m92-mobility-hd4570.md). */
const V9X_HW16_DEVICE v9x_r700_m92_device = {
    0x1002u, 0x9553u,
    "ATI Mobility Radeon HD 4570 (M92)",
    "1002", "9553",
    "ati-r600-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-r600-cp",
    0,
    v9x_rv630_fill_engine,  /* the R6xx hook: caps by row */
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    0u,                     /* write_combine: Stage A */
    0,                      /* write_combine_fallback */
    V9X_HW16_SCREEN_SHADOW
};

/* Not static, for the same audit. The RV630's row with the RV730's id: 512 MiB
 * (CONFIG_MEMSIZE 20000000h) at GPU 0, a 64-bit BAR0 at D0000000 and register
 * BAR2 at FDEE0000, on M-0Q9BFK's Dell board, subsystem 1028:2542
 * (docs\decisions\2026-12-16-rv730-hd4670-survey.md). The HAL tells R7xx
 * from R6xx by the PCI id (eng_r6.c). */
const V9X_HW16_DEVICE v9x_r700_rv730_device = {
    0x1002u, 0x9490u,
    "ATI Radeon HD 4670 (RV730)",
    "1002", "9490",
    "ati-r600-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-r600-cp",
    0,
    v9x_rv630_fill_engine,  /* the R6xx hook: caps by row */
    0u,                     /* framebuffer_bar: BAR0 */
    0u,                     /* packed_pitch */
    V9X_CEDAR_MAP_BYTES,
    0,                      /* engine_reserve_offset */
    0u,                     /* write_combine: Stage A */
    0,                      /* write_combine_fallback */
    V9X_HW16_SCREEN_SHADOW
};
