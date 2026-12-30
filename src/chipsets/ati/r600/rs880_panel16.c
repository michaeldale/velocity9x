/*
 * The Mobility HD 4200's panel at its own size, in LEAFCODE (leaf16.h).
 *
 * M-08VNTK's 1366x768 panel is driven at its own timing whatever VBE mode
 * is set: under VBE 1024x768 the D1 CRTC read 1366 of 1526 pixels and 768
 * of 790 lines active, and the D1 scaler was on, stretching a 1024x768
 * viewport across it (docs\probe\rs880-hd4200-2026-12-09\
 * V9XRVMM-panel-1024x768x32.INI). The VBE lists no wide mode, so the panel
 * is never shown 1:1. The driver offers the panel's size over the
 * 1024x768 VBE mode as a carrier (vbe_modes.c v9x_vbe_panel_rows) and,
 * once that mode is set, scans a surface of the panel's size out unscaled
 * on the timing the BIOS left: no clock, PLL or CRTC timing is touched
 * (docs\decisions\2026-12-09-rs880-panel-native.md).
 *
 * The register writes are Linux radeon's avivo_crtc_do_set_base (D1GRPH
 * extents and pitch, D1MODE viewport, under D1GRPH_UPDATE's lock) and
 * the scaler's enable bit, which atombios_scaler_setup clears through
 * the EnableScaler table for a mode at the panel's size (r500_reg.h
 * offsets). Calls only runtime.asm's FAR entries.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/atom_ddc.h"
#include "velocity9x/vbe_modes.h"
#include "velocity9x/leaf16.h"

/* runtime.asm, every family: a selector over the shadowed VBIOS. */
extern unsigned short __far __pascal V9xRomSelector(void);
/* runtime.asm, ati family only. */
extern unsigned short __far __pascal V9xPciReadEgBars(
    unsigned long __far *bar0, unsigned long __far *bar2);
extern unsigned short __far __pascal V9xMiniEgMap(
    unsigned long bar2, unsigned long bar0, unsigned long __far *mmio,
    unsigned long __far *ring, unsigned long __far *ring_bytes);
extern unsigned short __far __pascal V9xEgAudioSelector(
    unsigned long linear_base);
extern unsigned long __far __pascal V9xEgAudioRmw(
    unsigned long offset, unsigned long keep, unsigned long set);

#define V9X_RS880_VENDOR            0x1002u
#define V9X_RS880_DEVICE            0x9712u

/* The shadowed VBIOS: 64 KiB through V9xRomSelector. */
#define V9X_RS880_ROM_BYTES         0x10000ul

/* AVIVO surfaces' pitch alignment: 256 bytes at every depth (Linux
 * radeon_align_pitch: 256, 128 and 64 pixels at 1, 2 and 4 bytes). */
#define V9X_RS880_PITCH_ALIGN       256u

/* D1 (r500_reg.h; the R6xx display block is AVIVO's). */
#define V9X_RS880_D1CRTC_H_BLANK    0x6004ul
#define V9X_RS880_D1CRTC_V_BLANK    0x6024ul
#define V9X_RS880_D1CRTC_CONTROL    0x6080ul
#define V9X_RS880_D1GRPH_PITCH      0x6120ul
#define V9X_RS880_D1GRPH_X_END      0x6134ul
#define V9X_RS880_D1GRPH_Y_END      0x6138ul
#define V9X_RS880_D1GRPH_UPDATE     0x6144ul
#define V9X_RS880_D1MODE_VIEWPORT   0x6584ul
#define V9X_RS880_D1SCL_ENABLE      0x6590ul

#define V9X_RS880_CRTC_ENABLE       0x00000001ul
#define V9X_RS880_GRPH_UPDATE_LOCK  0x00010000ul
/* A blank register's start in 12:0 and end in 28:16; the active span is
 * start - end (1478 - 112 = 1366 and 788 - 20 = 768 on M-08VNTK). */
#define V9X_RS880_BLANK_FIELD       0x1ffful
#define V9X_RS880_KEEP_ALL          0xfffffffful

/* The panel's size from the VBIOS, width << 16 | height, 0 for none. */
static unsigned long v9x_rs880_panel = 0ul;
static unsigned long v9x_rs880_mmio = 0ul;
/* PanelScanout= in V9XHW.INI: what the last mode set did. */
static const char *v9x_rs880_panel_outcome = "not-run";

static unsigned long v9x_rs880_read(unsigned long offset)
{
    return V9xEgAudioRmw(offset, V9X_RS880_KEEP_ALL, 0ul);
}

static void v9x_rs880_write(unsigned long offset, unsigned long value)
{
    (void)V9xEgAudioRmw(offset, 0ul, value);
}

/* The active span a blank register describes, 0 if it is not one. */
static unsigned short v9x_rs880_active(unsigned long blank)
{
    unsigned short start = (unsigned short)(blank & V9X_RS880_BLANK_FIELD);
    unsigned short end =
        (unsigned short)((blank >> 16) & V9X_RS880_BLANK_FIELD);

    return start > end ? (unsigned short)(start - end) : 0u;
}

/* ati_gamma16.c: 256-colour rows for a card whose BIOS has none. */
extern unsigned short V9X_LEAF_FAR v9x_ati_carried_rows(
    const V9X_HW16_DEVICE *device, V9X_HW16_MODE *table,
    struct v9x_mode_masks *masks, unsigned char *publication,
    unsigned short count, unsigned short capacity);

/* The family's panel_rows hook (hw16.h): the HD 4200's panel here, and the
 * carried 256-colour rows of the newer Radeons in ati_gamma16.c. */
v9x_u16 V9X_LEAF_FAR v9x_ati_panel_rows(const V9X_HW16_DEVICE *device,
                                        V9X_HW16_MODE *table,
                                        struct v9x_mode_masks *masks,
                                        v9x_u8 *publication, v9x_u16 count,
                                        v9x_u16 capacity)
{
    unsigned short selector;

    if (device == 0 || device->vendor_id != V9X_RS880_VENDOR ||
        device->device_id != V9X_RS880_DEVICE) {
        return v9x_ati_carried_rows(device, table, masks, publication, count,
                                    capacity);
    }
    selector = V9xRomSelector();
    if (selector == 0u) {
        v9x_rs880_panel_outcome = "no-rom";
        return count;
    }
    v9x_rs880_panel = v9x_atom_panel_size(
        (const v9x_u8 *)((unsigned long)selector << 16), V9X_RS880_ROM_BYTES);
    if (v9x_rs880_panel == 0ul) {
        v9x_rs880_panel_outcome = "no-lcd-info";
        return count;
    }
    return v9x_vbe_panel_rows(table, masks, publication, count, capacity,
                              (v9x_u16)(v9x_rs880_panel >> 16),
                              (v9x_u16)v9x_rs880_panel,
                              V9X_RS880_PITCH_ALIGN);
}

/*
 * The family's panel_scanout hook (hw16.h), after the carrier's mode set:
 * if the selected row is the panel's size, widen D1 to it and turn the
 * scaler off. Refuses (0, Enable's stage 8) when D1 is not driving a
 * timing of the panel's size, since GDI would then draw a surface the
 * CRTC does not show. Any other row, and any other chip, is left as the
 * VBE set it, scaler and all: 4F02h reprograms D1 for every mode.
 */
unsigned short V9X_LEAF_FAR v9x_ati_panel_scanout(
    const V9X_HW16_DEVICE *device, unsigned short width,
    unsigned short height, unsigned short bpp, unsigned short pitch)
{
    unsigned long bar0 = 0ul;
    unsigned long bar2 = 0ul;
    unsigned long ring = 0ul;
    unsigned long bytes = 0ul;
    unsigned short bytes_per_pixel = (unsigned short)(bpp / 8u);

    if (device == 0 || device->vendor_id != V9X_RS880_VENDOR ||
        device->device_id != V9X_RS880_DEVICE) {
        return 1u;
    }
    if (v9x_rs880_panel == 0ul ||
        width != (unsigned short)(v9x_rs880_panel >> 16) ||
        height != (unsigned short)v9x_rs880_panel) {
        v9x_rs880_panel_outcome = "vbe-mode";
        return 1u;
    }
    if (bytes_per_pixel == 0u || (pitch % bytes_per_pixel) != 0u) {
        v9x_rs880_panel_outcome = "bad-pitch";
        return 0u;
    }
    if (v9x_rs880_mmio == 0ul) {
        if (V9xPciReadEgBars(&bar0, &bar2) == 0u ||
            V9xMiniEgMap(bar2, bar0, &v9x_rs880_mmio, &ring, &bytes) == 0u) {
            v9x_rs880_mmio = 0ul;
            v9x_rs880_panel_outcome = "map-refused";
            return 0u;
        }
    }
    if (V9xEgAudioSelector(v9x_rs880_mmio) == 0u) {
        v9x_rs880_panel_outcome = "no-selector";
        return 0u;
    }

    if ((v9x_rs880_read(V9X_RS880_D1CRTC_CONTROL) &
         V9X_RS880_CRTC_ENABLE) == 0ul) {
        v9x_rs880_panel_outcome = "crtc-off";
        return 0u;
    }
    if (v9x_rs880_active(v9x_rs880_read(V9X_RS880_D1CRTC_H_BLANK)) != width ||
        v9x_rs880_active(v9x_rs880_read(V9X_RS880_D1CRTC_V_BLANK)) !=
            height) {
        v9x_rs880_panel_outcome = "timing-not-panel";
        return 0u;
    }

    v9x_rs880_write(V9X_RS880_D1GRPH_UPDATE, V9X_RS880_GRPH_UPDATE_LOCK);
    v9x_rs880_write(V9X_RS880_D1GRPH_PITCH,
                    (unsigned long)(pitch / bytes_per_pixel));
    v9x_rs880_write(V9X_RS880_D1GRPH_X_END, (unsigned long)width);
    v9x_rs880_write(V9X_RS880_D1GRPH_Y_END, (unsigned long)height);
    v9x_rs880_write(V9X_RS880_D1MODE_VIEWPORT,
                    ((unsigned long)width << 16) | height);
    v9x_rs880_write(V9X_RS880_D1SCL_ENABLE, 0ul);
    v9x_rs880_write(V9X_RS880_D1GRPH_UPDATE, 0ul);
    v9x_rs880_panel_outcome = "panel";
    return 1u;
}

const char * V9X_LEAF_FAR v9x_rs880_panel_state(void)
{
    return v9x_rs880_panel_outcome;
}
