/*
 * EDID over an AMD GPU's own DDC lines, by GPIO bit-banging, as Linux
 * radeon reads it by default (radeon_i2c.c: pre_xfer, set_clock/get_clock,
 * post_xfer, under i2c-algo-bit).
 *
 * Why: the HD 5450's VBIOS ignores DX in VBE 4F15h and returns EDID block 0
 * when asked for block 1, so the CEA-861 block that names an HDMI sink and
 * its audio never arrives that way
 * (docs\decisions\2026-12-02-hd5450-hdmi-audio-from-the-driver.md). The DDC
 * lines' registers come from the VBIOS's GPIO_I2C_Info data table
 * (atombios.h ATOM_GPIO_I2C_ASSIGMENT; radeon_atombios.c
 * radeon_get_bus_rec_for_i2c_gpio).
 *
 * The parse and the I2C protocol are pure C and host-tested against a
 * simulated open-drain bus with an EDID EEPROM (tests\host\test_atom_ddc.c).
 * Register access and the half-bit wait are the platform's: the functions
 * declared at the end, which src\chipsets\ati\evergreen\eg_audio16.c
 * provides on the 16-bit side and the host test on its side. No 32-bit
 * multiply or divide: this runs from LEAFCODE (velocity9x\leaf16.h).
 */
#ifndef VELOCITY9X_ATOM_DDC_H
#define VELOCITY9X_ATOM_DDC_H

#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"

/* One DDC line: its clock and data pins' mask, enable, input (Y) and output
 * (A) registers as byte offsets into the register BAR, and each pin's bit. */
struct v9x_ddc_line {
    v9x_u32 mask_clk_reg;
    v9x_u32 en_clk_reg;
    v9x_u32 y_clk_reg;
    v9x_u32 a_clk_reg;
    v9x_u32 mask_data_reg;
    v9x_u32 en_data_reg;
    v9x_u32 y_data_reg;
    v9x_u32 a_data_reg;
    v9x_u32 mask_clk_bit;
    v9x_u32 en_clk_bit;
    v9x_u32 y_clk_bit;
    v9x_u32 a_clk_bit;
    v9x_u32 mask_data_bit;
    v9x_u32 en_data_bit;
    v9x_u32 y_data_bit;
    v9x_u32 a_data_bit;
    v9x_u8 i2c_id;        /* ATOM_I2C_ID_CONFIG: line mux 3:0, engine 6:4 */
    v9x_u8 hw_capable;    /* bit 7 of it */
};

#define V9X_DDC_LINES_MAX 16u

/*
 * The VBIOS's GPIO I2C lines, from an AtomBIOS image of rom_bytes bytes.
 * Returns how many were written to lines (at most max), 0 when the image
 * has no AtomBIOS header or no GPIO_I2C_Info table, or the table runs past
 * the image. Entries whose I2C id byte is 0 are left out: Linux patches
 * such entries on Evergreen boards (radeon_lookup_i2c_gpio) because they
 * do not describe a DDC line as written.
 */
v9x_u16 V9X_LEAF_FAR v9x_atom_ddc_lines(const v9x_u8 *rom, v9x_u32 rom_bytes,
                                        struct v9x_ddc_line *lines,
                                        v9x_u16 max);

/*
 * Read bytes bytes of EDID from word offset offset (0 for block 0, 128 for
 * block 1) of the EEPROM at the DDC address 50h on line, by bit-banging.
 * The pins' registers are restored afterwards to what they held. V9X_TRUE
 * when every byte the device was sent was acknowledged; V9X_FALSE when no
 * device answered or the bus stayed held, out zeroed then.
 */
v9x_u16 V9X_LEAF_FAR v9x_ddc_read_edid(const struct v9x_ddc_line *line,
                                       v9x_u8 offset, v9x_u8 *out,
                                       v9x_u16 bytes);

/* The platform's side. */
v9x_u32 V9X_LEAF_FAR v9x_ddc_reg_read(v9x_u32 offset);
void V9X_LEAF_FAR v9x_ddc_reg_write(v9x_u32 offset, v9x_u32 value);
/* Half an I2C bit: at least 5 us, as i2c-algo-bit's udelay for 100 kHz;
 * longer is fine, DDC has no lower speed limit. */
void V9X_LEAF_FAR v9x_ddc_wait(void);

#endif
