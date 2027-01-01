/*
 * The ati family's gamma hook bodies, in LEAFCODE (leaf16.h).
 *
 * The family's _TEXT was 43 bytes past its 57,344-byte budget once the
 * gamma hook learned which rows have the Mach64 DAC (2026-11-23,
 * docs\issues\2026-11-09-ati-gamma-hook-writes-mach64-dac-on-evergreen.md),
 * so the bodies moved here and ati_hw16.c keeps near stubs: the ops
 * table's hooks are near pointers and cannot point across a segment. This
 * module calls only runtime.asm's FAR entries.
 *
 * Three table writers, chosen by row:
 *
 * - The Mach64 DAC, through DAC_REGS (MM 0_30): byte 0 the write index,
 *   byte 1 the data port, red, green, blue per entry. DAC_CNTL (MM 0_31)
 *   PALETTE_ACCESS_CNTL, bit 5 on the LT Pro and later, is cleared for the
 *   write so the primary table - the one the CRTC scans through - is the
 *   one written, and put back after. DAC_8BIT_EN, bit 8, says whether an
 *   entry takes eight bits or six; the Rage XL's read 8601010A, eight.
 *   Offsets are the HAL's: block 0 at 400h of the register window.
 *
 * - The AVIVO display controller's LUT A (velocity9x\avivo_lut.h), on the
 *   RV515 X1300 and the RS690 X1200, in the sequence of Linux radeon's
 *   avivo_crtc_load_lut. Quake 3 on the X1300 logged "GAMMA: software w/
 *   0 overbright bits" while these rows claimed no gamma
 *   (docs\issues\2026-11-30-x1300-quake3-dark-no-hardware-gamma.md).
 *   Its registers take 32-bit stores: a C store of a DWORD here is two
 *   16-bit writes, and Linux writes the 256 entries with no index between
 *   them, so DC_LUT_30_COLOR steps its index per write and a split store
 *   would step it twice. Every one goes through V9xEngineWrite. ddi.c's v9x_program_gamma has
 *   just described V9xEngineSel over the same window it passes here.
 *
 * - The table of the display engines DCE 4 to 11 (velocity9x\dce_lut.h), on
 *   the HD 5000 to HD 8000 and Carrizo: Linux's dce4_crtc_load_lut, for the
 *   first controller, which the VBE scans through. None of our own PCs
 *   could change a game's brightness before (docs\issues\
 *   2026-12-03-github-39-nvidia-no-gamma-ramp.md, 2026-12-31).
 *
 * The AVIVO rows' 256-colour palette goes into the same LUT A
 * (v9x_ati_load_palette_leaf). palette16.c's VGA ports are not known to
 * reach it: two PCs with this display controller, a Mobility X1300 and an
 * X1200, showed wrong 256-colour pictures through them (docs\issues\
 * 2026-12-10-x1300-mobility-256-colour-palette.md, 2026-12-28-github-94-
 * t5730-x1200-no-engine.md). Linux loads its palette here too.
 *
 * Every other row with a register window has its palette elsewhere - the
 * Rage 128 and the R100/R200 Radeons at PALETTE_INDEX/DATA, Cezanne in
 * DCN's - or was not measured (the R6xx and R7xx rows, which Linux loads as
 * AVIVO), so those rows claim no gamma until each has its own.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/avivo_lut.h"
#include "velocity9x/dce_lut.h"
#include "velocity9x/vbe_modes.h"

/* runtime.asm: one 32-bit access through V9xEngineSel. The host test
 * (test_hw16_modes.c) builds this module flat, with recording stubs. */
#if defined(__WATCOMC__) && defined(_M_I86)
#define V9X_ATI_GAMMA_RUNTIME __far __pascal
#else
#define V9X_ATI_GAMMA_RUNTIME
#endif
extern unsigned long V9X_ATI_GAMMA_RUNTIME V9xEngineRead(
    unsigned short offset);
extern void V9X_ATI_GAMMA_RUNTIME V9xEngineWrite(unsigned short offset,
                                                 unsigned long value);

extern const V9X_HW16_DEVICE v9x_rage_mobility_device;
extern const V9X_HW16_DEVICE v9x_rage_iic_device;
extern const V9X_HW16_DEVICE v9x_rs690_device;
extern const V9X_HW16_DEVICE v9x_rv515_x1300_device;
/* One row of each engine hook the DCE 4 to 11 rows share. */
extern const V9X_HW16_DEVICE v9x_evergreen_cedar_device;
extern const V9X_HW16_DEVICE v9x_evergreen_juniper_device;
extern const V9X_HW16_DEVICE v9x_evergreen_redwood_device;
extern const V9X_HW16_DEVICE v9x_evergreen_caicos_device;
extern const V9X_HW16_DEVICE v9x_evergreen_trinity_device;
extern const V9X_HW16_DEVICE v9x_si_oland_device;
extern const V9X_HW16_DEVICE v9x_cik_mullins_device;
extern const V9X_HW16_DEVICE v9x_vi_carrizo_device;
extern const V9X_HW16_DEVICE v9x_soc15_cezanne_device;

#define V9X_ATI_DAC_REGS        0x04c0u
#define V9X_ATI_DAC_DATA        0x04c1u
#define V9X_ATI_DAC_CNTL        0x04c4u
#define V9X_ATI_DAC_PAL_SECOND  0x20u
#define V9X_ATI_DAC_8BIT_HIGH   0x01u   /* bit 8: byte 1 of DAC_CNTL, bit 0 */

/* rv515_engine16.c: the AVIVO rows' register window, or 0. */
extern volatile unsigned char * V9X_LEAF_FAR v9x_avivo_register_window(void);

/* The Mach64 rows: the Rage IIC (the Rage II class) and the Mobility-M
 * (the Rage Pro class, which includes the Rage XL the hook was measured
 * on). Their aliases share the two rows' engine descriptors, so the
 * descriptor identifies the class. The VT2, VT3 and VT4 have no
 * descriptor at all. */
static unsigned short v9x_ati_mach64_dac_row(const V9X_HW16_DEVICE *device)
{
    if (device == 0 || device->fill_engine_descriptor == 0) {
        return 0u;
    }
    return device->fill_engine_descriptor ==
               v9x_rage_mobility_device.fill_engine_descriptor ||
           device->fill_engine_descriptor ==
               v9x_rage_iic_device.fill_engine_descriptor;
}

/* The AVIVO rows. The RS690 has the same display controller and register
 * window as the X1300 (rv515_engine16.c maps the X1300 through the RS690's
 * routine); its LUT writer was measured on the X1300 only. */
static unsigned short v9x_ati_avivo_row(const V9X_HW16_DEVICE *device)
{
    return device == &v9x_rv515_x1300_device || device == &v9x_rs690_device;
}

/*
 * The rows with a DCE 4 to 11 display engine, by the engine hook that maps
 * their registers: Turks, Palm and the other Cedar ids share Cedar's, the
 * FirePros Oland's. The R6xx and R7xx rows have a hook of their own and an
 * older display engine. Measured on Cedar and Carrizo; the others by Linux,
 * which loads every one of them the same way.
 */
static unsigned short v9x_ati_dce_row(const V9X_HW16_DEVICE *device)
{
    if (device == 0 || device->fill_engine_descriptor == 0) {
        return 0u;
    }
    return device->fill_engine_descriptor ==
               v9x_evergreen_cedar_device.fill_engine_descriptor ||
           device->fill_engine_descriptor ==
               v9x_evergreen_juniper_device.fill_engine_descriptor ||
           device->fill_engine_descriptor ==
               v9x_evergreen_redwood_device.fill_engine_descriptor ||
           device->fill_engine_descriptor ==
               v9x_evergreen_caicos_device.fill_engine_descriptor ||
           device->fill_engine_descriptor ==
               v9x_evergreen_trinity_device.fill_engine_descriptor ||
           device->fill_engine_descriptor ==
               v9x_si_oland_device.fill_engine_descriptor ||
           device->fill_engine_descriptor ==
               v9x_cik_mullins_device.fill_engine_descriptor ||
           device->fill_engine_descriptor ==
               v9x_vi_carrizo_device.fill_engine_descriptor;
}

unsigned short V9X_LEAF_FAR v9x_ati_gamma_device_leaf(
    const V9X_HW16_DEVICE *device)
{
    return v9x_ati_mach64_dac_row(device) || v9x_ati_avivo_row(device) ||
           v9x_ati_dce_row(device);
}

static unsigned short v9x_ati_load_gamma_mach64(
    volatile unsigned char *registers,
    unsigned long register_bytes,
    const unsigned char *table)
{
    unsigned char access;
    unsigned short shift;
    unsigned short index;

    if (register_bytes <= (unsigned long)V9X_ATI_DAC_CNTL + 1ul) {
        return 0u;
    }
    access = registers[V9X_ATI_DAC_CNTL];
    shift = (registers[V9X_ATI_DAC_CNTL + 1u] & V9X_ATI_DAC_8BIT_HIGH) != 0u
        ? 0u : 2u;
    if ((access & V9X_ATI_DAC_PAL_SECOND) != 0u) {
        registers[V9X_ATI_DAC_CNTL] =
            (unsigned char)(access & ~V9X_ATI_DAC_PAL_SECOND);
    }
    registers[V9X_ATI_DAC_REGS] = 0u;
    for (index = 0u; index < 256u; ++index) {
        registers[V9X_ATI_DAC_DATA] =
            (unsigned char)(table[index] >> shift);
        registers[V9X_ATI_DAC_DATA] =
            (unsigned char)(table[256u + index] >> shift);
        registers[V9X_ATI_DAC_DATA] =
            (unsigned char)(table[512u + index] >> shift);
    }
    if ((access & V9X_ATI_DAC_PAL_SECOND) != 0u) {
        registers[V9X_ATI_DAC_CNTL] = access;
    }
    return 1u;
}

/*
 * LUT A, as avivo_crtc_load_lut writes it for CRTC 0: no black or white
 * offset, LUT A addressed for write in its 30-bit mode with every channel
 * enabled, the first index, the entries, and D1GRPH_LUT_SEL's bit 0
 * cleared so D1 scans through LUT A. Linux writes RW_INDEX as a byte; it is
 * a byte here too. LUT_SEL's other bits are kept, as Linux's WREG32_P keeps
 * them. The caller writes the entries between these two.
 */
static void v9x_ati_avivo_lut_open(volatile unsigned char *registers,
                                   unsigned short start)
{
    V9xEngineWrite(V9X_AVIVO_DC_LUTA_CONTROL, 0ul);
    V9xEngineWrite(V9X_AVIVO_DC_LUTA_BLACK_OFFSET_BLUE, 0ul);
    V9xEngineWrite(V9X_AVIVO_DC_LUTA_BLACK_OFFSET_GREEN, 0ul);
    V9xEngineWrite(V9X_AVIVO_DC_LUTA_BLACK_OFFSET_RED, 0ul);
    V9xEngineWrite(V9X_AVIVO_DC_LUTA_WHITE_OFFSET_BLUE, V9X_AVIVO_LUT_WHITE);
    V9xEngineWrite(V9X_AVIVO_DC_LUTA_WHITE_OFFSET_GREEN, V9X_AVIVO_LUT_WHITE);
    V9xEngineWrite(V9X_AVIVO_DC_LUTA_WHITE_OFFSET_RED, V9X_AVIVO_LUT_WHITE);

    V9xEngineWrite(V9X_AVIVO_DC_LUT_RW_SELECT, 0ul);
    V9xEngineWrite(V9X_AVIVO_DC_LUT_RW_MODE, 0ul);
    V9xEngineWrite(V9X_AVIVO_DC_LUT_WRITE_EN_MASK, V9X_AVIVO_LUT_WRITE_ALL);
    registers[V9X_AVIVO_DC_LUT_RW_INDEX] = (unsigned char)start;
}

static void v9x_ati_avivo_lut_close(void)
{
    V9xEngineWrite(V9X_AVIVO_D1GRPH_LUT_SEL,
                   V9xEngineRead(V9X_AVIVO_D1GRPH_LUT_SEL) &
                       ~V9X_AVIVO_LUT_SEL_CRTC);
}

static unsigned short v9x_ati_load_gamma_avivo(
    volatile unsigned char *registers,
    unsigned long register_bytes,
    const unsigned char *table)
{
    unsigned short index;

    if (register_bytes <= (unsigned long)V9X_AVIVO_DC_LUTA_WHITE_OFFSET_RED) {
        return 0u;
    }
    v9x_ati_avivo_lut_open(registers, 0u);
    for (index = 0u; index < 256u; ++index) {
        V9xEngineWrite(V9X_AVIVO_DC_LUT_30_COLOR,
                       v9x_avivo_lut_entry(table[index],
                                           table[256u + index],
                                           table[512u + index]));
    }
    v9x_ati_avivo_lut_close();
    return 1u;
}

/* The active chip, once the panel_rows hook has been asked at load, when it
 * has one of these display engines. */
static const V9X_HW16_DEVICE *v9x_ati_dce_active = 0;
/* The active chip is the Cezanne. */
static unsigned short v9x_ati_dcn_active = 0u;

/* For the hardware pointer (dce_cursor16.c). */
unsigned short V9X_LEAF_FAR v9x_ati_dcn_display(void)
{
    return v9x_ati_dcn_active;
}

/* For the hardware pointer (dce_cursor16.c): that chip or 0; how far on
 * its second controller's registers are: evergreen_reg.h's
 * EVERGREEN_CRTC1_REGISTER_OFFSET, and on Carrizo dce_11_0_d.h's
 * mmCRTC1_CRTC_CONTROL less mmCRTC0_CRTC_CONTROL; and whether the pointer's
 * image has lines of 128 pixels (DCE 8 and later). */
const V9X_HW16_DEVICE * V9X_LEAF_FAR v9x_ati_dce_display(
    unsigned short *second, unsigned short *wide)
{
    *second = V9X_DCE_SECOND_CONTROLLER;
    *wide = 0u;
    if (v9x_ati_dce_active == 0) {
        return 0;
    }
    if (v9x_ati_dce_active->fill_engine_descriptor ==
        v9x_vi_carrizo_device.fill_engine_descriptor) {
        *second = V9X_DCE11_SECOND_CONTROLLER;
        *wide = 1u;
    } else if (v9x_ati_dce_active->fill_engine_descriptor ==
               v9x_cik_mullins_device.fill_engine_descriptor) {
        *wide = 1u;
    }
    return v9x_ati_dce_active;
}

/* Whether the first controller is the one scanning. A second one's
 * registers are another 0C00h on, and no PC has been seen to use it. */
static unsigned short v9x_ati_dce_live(void)
{
    return (V9xEngineRead(V9X_DCE_CRTC_CONTROL) & V9X_DCE_ENABLED) != 0ul &&
           (V9xEngineRead(V9X_DCE_GRPH_ENABLE) & V9X_DCE_ENABLED) != 0ul;
}

/*
 * The first controller's table on DCE 4 to 11 opened for writing from an
 * entry on, in dce4_crtc_load_lut's order. The index steps with each write
 * of an entry, which the caller does.
 */
static void v9x_ati_dce_lut_open(unsigned short start)
{
    unsigned short index;

    V9xEngineWrite(V9X_DCE_DC_LUT_CONTROL, 0ul);
    /* Blue, green and red, a register each. */
    for (index = 0u; index < 12u; index += 4u) {
        V9xEngineWrite(V9X_DCE_DC_LUT_BLACK_OFFSET_BLUE + index, 0ul);
    }
    for (index = 0u; index < 12u; index += 4u) {
        V9xEngineWrite(V9X_DCE_DC_LUT_WHITE_OFFSET_BLUE + index,
                       V9X_DCE_LUT_WHITE);
    }
    V9xEngineWrite(V9X_DCE_DC_LUT_RW_MODE, 0ul);
    V9xEngineWrite(V9X_DCE_DC_LUT_WRITE_EN_MASK, V9X_DCE_LUT_WRITE_ALL);
    V9xEngineWrite(V9X_DCE_DC_LUT_RW_INDEX, (unsigned long)start);
}

static unsigned short v9x_ati_load_gamma_dce(unsigned long register_bytes,
                                             const unsigned char *table)
{
    unsigned short index;

    if (register_bytes < (unsigned long)V9X_DCE_CRTC_CONTROL + 4ul ||
        v9x_ati_dce_live() == 0u) {
        return 0u;
    }
    v9x_ati_dce_lut_open(0u);
    for (index = 0u; index < 256u; ++index) {
        V9xEngineWrite(V9X_DCE_DC_LUT_30_COLOR,
                       v9x_avivo_lut_entry(table[index],
                                           table[256u + index],
                                           table[512u + index]));
    }
    return 1u;
}

/* dce_window16.c: the DCE rows' register window behind V9xEngineSel; 0 when
 * it is refused. */
extern unsigned short V9X_LEAF_FAR v9x_dce_register_window(
    const V9X_HW16_DEVICE *device);

/* cezanne_palette16.c: DCN 2.1 has no indexed plane and a way of its own. */
extern unsigned short V9X_LEAF_FAR v9x_cezanne_palette_load(
    const unsigned char *table, unsigned short width, unsigned short height,
    unsigned short pitch);

/* A small 16 bpp row's part of the plane (cezanne_palette16.c). */
extern void V9X_LEAF_FAR v9x_cezanne_small16(unsigned short width,
                                             unsigned short height);

/* Whether this card's 256-colour rows are carried by 16 bpp modes. */
static unsigned short v9x_ati_carried = 0u;

/*
 * The DCE rows' and the Cezanne's half of the panel_rows hook (hw16.h;
 * rs880_panel16.c asks here): 256-colour rows where the BIOS has none (vbe_modes.h
 * v9x_vbe_carried_rows).
 */
unsigned short V9X_LEAF_FAR v9x_ati_carried_rows(
    const V9X_HW16_DEVICE *device, V9X_HW16_MODE *table,
    struct v9x_mode_masks *masks, unsigned char *publication,
    unsigned short count, unsigned short capacity)
{
    unsigned short rows;

    v9x_ati_dce_active = v9x_ati_dce_row(device) ? device : 0;
    v9x_ati_dcn_active = device == &v9x_soc15_cezanne_device ? 1u : 0u;
    if (!v9x_ati_dce_row(device) && device != &v9x_soc15_cezanne_device) {
        return count;
    }
    rows = v9x_vbe_carried_rows(table, masks, publication, count, capacity);
    if (rows != count) {
        v9x_ati_carried = 1u;
        rows = v9x_vbe_small_rows(table, masks, publication, rows, capacity);
    }
    return v9x_vbe_small16_rows(table, masks, publication, rows, capacity);
}

/* ddi.c's: the mode being shown. */
extern unsigned long v9x_active_visible_bytes;
extern unsigned short v9x_active_width;
extern unsigned short v9x_active_pitch;
extern unsigned short v9x_active_small;
extern unsigned short v9x_palettized;

/* The plane's corner and the part the scaler stretches: the first
 * controller's. */
static void v9x_ati_dce_part(unsigned short height)
{
    V9xEngineWrite(V9X_DCE_GRPH_UPDATE, V9X_DCE_GRPH_UPDATE_LOCK);
    V9xEngineWrite(V9X_DCE_GRPH_X_END, (unsigned long)v9x_active_width);
    V9xEngineWrite(V9X_DCE_GRPH_Y_END, (unsigned long)height);
    V9xEngineWrite(V9X_DCE_GRPH_UPDATE, 0ul);
    V9xEngineWrite(V9X_DCE_SCL_UPDATE, V9X_DCE_GRPH_UPDATE_LOCK);
    V9xEngineWrite(V9X_DCE_VIEWPORT_SIZE,
                   ((unsigned long)v9x_active_width << 16) | height);
    V9xEngineWrite(V9X_DCE_SCL_UPDATE, 0ul);
}

/*
 * After every mode set (cezanne_audio16.c): a small 16 bpp row's BIOS mode is
 * 640x480, and the scaler is given the row's part of it to stretch over the
 * same picture. The line stays the mode's. A 256-colour row does this with
 * its first palette instead.
 */
void V9X_LEAF_FAR v9x_ati_small_after_mode_set(const V9X_HW16_DEVICE *device)
{
    unsigned short height;

    if (v9x_active_small == 0u || v9x_palettized != 0u) {
        return;
    }
    height = v9x_vbe_small16_height(v9x_active_width, v9x_active_pitch,
                                    v9x_active_visible_bytes);
    if (height == 0u) {
        return;
    }
    if (device == &v9x_soc15_cezanne_device) {
        v9x_cezanne_small16(v9x_active_width, height);
    } else if (v9x_ati_dce_row(device) &&
               v9x_dce_register_window(device) != 0u &&
               v9x_ati_dce_live() != 0u) {
        v9x_ati_dce_part(height);
    }
}

/*
 * The palette of a carried row. GDI's first one after the mode set finds the
 * plane as the 16 bpp carrier left it, and turns it to 8 bpp indexed: the
 * same pixels a line, half the bytes, so GRPH_PITCH, which counts pixels,
 * stays. Measured by the t630's own picture sum, which is the same for 256
 * squares shown so and as 32 bpp pixels (EG8BPP, docs\issues\
 * 2026-12-31-no-256-colours-on-newer-radeons.md). A small row is also given
 * its own line and corner, and the scaler stretches that much over the
 * carrier's picture; the table comes before the scaler, so what it mixes
 * are colours. The next mode set by the
 * BIOS undoes it, and the palette after that one does it again.
 */
static unsigned short v9x_ati_load_palette_carried(
    const unsigned char *table, unsigned short start, unsigned short count)
{
    const unsigned char *entry;
    unsigned long plane;
    unsigned short height;

    if (v9x_ati_dce_live() == 0u) {
        return 0u;
    }
    plane = V9xEngineRead(V9X_DCE_GRPH_CONTROL);
    if ((plane & V9X_DCE_GRPH_DEPTH) != 0ul) {
        V9xEngineWrite(V9X_DCE_GRPH_UPDATE, V9X_DCE_GRPH_UPDATE_LOCK);
        V9xEngineWrite(V9X_DCE_GRPH_CONTROL,
                       plane & ~(V9X_DCE_GRPH_DEPTH | V9X_DCE_GRPH_FORMAT));
        height = v9x_vbe_small_height(v9x_active_width, v9x_active_pitch,
                                      v9x_active_visible_bytes);
        if (height != 0u) {
            V9xEngineWrite(V9X_DCE_GRPH_PITCH,
                           (unsigned long)v9x_active_pitch);
            V9xEngineWrite(V9X_DCE_GRPH_X_END,
                           (unsigned long)v9x_active_width);
            V9xEngineWrite(V9X_DCE_GRPH_Y_END, (unsigned long)height);
        }
        V9xEngineWrite(V9X_DCE_GRPH_UPDATE, 0ul);
        if (height != 0u) {
            V9xEngineWrite(V9X_DCE_SCL_UPDATE, V9X_DCE_GRPH_UPDATE_LOCK);
            V9xEngineWrite(V9X_DCE_VIEWPORT_SIZE,
                           ((unsigned long)v9x_active_width << 16) |
                               height);
            V9xEngineWrite(V9X_DCE_SCL_UPDATE, 0ul);
        }
    }
    v9x_ati_dce_lut_open(start);
    entry = table + start * 4u;     /* RGBQUAD: blue, green, red, reserved */
    while (count-- != 0u) {
        V9xEngineWrite(V9X_DCE_DC_LUT_30_COLOR,
                       v9x_avivo_lut_entry(entry[2], entry[1], entry[0]));
        entry += 4;
    }
    return 1u;
}

/*
 * hw16.h load_palette for the AVIVO rows and for a carried row. 0 for any
 * other row, or when the window is refused, with nothing written:
 * palette16.c then takes the VGA ports, as it did here before.
 */
unsigned short V9X_LEAF_FAR v9x_ati_load_palette_leaf(
    const unsigned char *table, unsigned short start, unsigned short count,
    const V9X_HW16_DEVICE *device)
{
    volatile unsigned char *registers;
    const unsigned char *entry;

    if (table != 0 && v9x_ati_carried != 0u) {
        if (device == &v9x_soc15_cezanne_device) {
            return v9x_cezanne_palette_load(
                table, v9x_active_width,
                v9x_vbe_small_height(v9x_active_width, v9x_active_pitch,
                                     v9x_active_visible_bytes),
                v9x_active_pitch);
        }
        return v9x_dce_register_window(device) != 0u
                   ? v9x_ati_load_palette_carried(table, start, count)
                   : 0u;
    }
    if (table == 0 || !v9x_ati_avivo_row(device)) {
        return 0u;
    }
    registers = v9x_avivo_register_window();
    if (registers == 0) {
        return 0u;
    }
    v9x_ati_avivo_lut_open(registers, start);
    entry = table + start * 4u;     /* RGBQUAD: blue, green, red, reserved */
    while (count-- != 0u) {
        V9xEngineWrite(V9X_AVIVO_DC_LUT_30_COLOR,
                       v9x_avivo_lut_entry(entry[2], entry[1], entry[0]));
        entry += 4;
    }
    v9x_ati_avivo_lut_close();
    return 1u;
}

unsigned short V9X_LEAF_FAR v9x_ati_load_gamma_leaf(
    volatile unsigned char *registers,
    unsigned long register_bytes,
    const unsigned char *table,
    const V9X_HW16_DEVICE *device)
{
    if (registers == 0 || table == 0) {
        return 0u;
    }
    if (v9x_ati_avivo_row(device)) {
        return v9x_ati_load_gamma_avivo(registers, register_bytes, table);
    }
    if (v9x_ati_dce_row(device)) {
        return v9x_ati_load_gamma_dce(register_bytes, table);
    }
    return v9x_ati_load_gamma_mach64(registers, register_bytes, table);
}
