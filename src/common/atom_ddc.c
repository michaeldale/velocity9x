/*
 * EDID over an AMD GPU's DDC lines by GPIO bit-banging (atom_ddc.h).
 *
 * The table layout is atombios.h's: the ROM header's offset at 48h, the
 * master data table's offset at header + 20h, GPIO_I2C_Info its eleventh
 * entry (index 10, after a 4-byte common header), and in that table a
 * 4-byte header then 27-byte ATOM_GPIO_I2C_ASSIGMENT records: eight
 * register indices (dwords), the I2C id byte, eight bit shifts, two
 * reserved bytes. The pad handling is Linux radeon_i2c.c's pre_xfer and
 * post_xfer (DCE3 and later: a hardware-capable line's pads go to DDC mode
 * by clearing bit 16 of its clock mask register); the bus protocol is
 * standard I2C (NXP UM10204) as i2c-algo-bit drives it: a pin is pulled low
 * by enabling its output, whose value is 0, and released by disabling it.
 */
#include "velocity9x/atom_ddc.h"

#define V9X_ATOM_ROM_HEADER_PTR     0x48u
#define V9X_ATOM_DATA_MASTER_OFF    0x20u
#define V9X_ATOM_TABLE_HEADER       4u
#define V9X_ATOM_GPIO_I2C_INDEX     10u
#define V9X_ATOM_I2C_RECORD_BYTES   27u
#define V9X_ATOM_I2C_ID_AT          16u
#define V9X_ATOM_I2C_SHIFTS_AT      17u
#define V9X_ATOM_HW_CAPABLE         0x80u

#define V9X_DDC_PAD_DDC_MODE        0x00010000ul
#define V9X_DDC_EEPROM_WRITE        0xa0u
#define V9X_DDC_EEPROM_READ         0xa1u
#define V9X_DDC_STRETCH_POLLS       200u

static v9x_u16 v9x_rom16(const v9x_u8 *rom, v9x_u32 at)
{
    return (v9x_u16)(rom[at] | ((v9x_u16)rom[at + 1u] << 8));
}

static v9x_u32 v9x_bit(v9x_u8 shift)
{
    v9x_u32 bit = 1ul;
    v9x_u8 count;

    for (count = 0u; count < shift && count < 31u; ++count) {
        bit <<= 1;
    }
    return bit;
}

v9x_u16 V9X_LEAF_FAR v9x_atom_ddc_lines(const v9x_u8 *rom, v9x_u32 rom_bytes,
                                        struct v9x_ddc_line *lines,
                                        v9x_u16 max)
{
    v9x_u32 header;
    v9x_u32 master;
    v9x_u32 table;
    v9x_u32 size;
    v9x_u32 record;
    v9x_u16 count = 0u;
    v9x_u16 reg;
    v9x_u32 regs[8];
    const v9x_u8 *shifts;
    struct v9x_ddc_line *line;

    if (rom_bytes < V9X_ATOM_ROM_HEADER_PTR + 2u) {
        return 0u;
    }
    header = v9x_rom16(rom, V9X_ATOM_ROM_HEADER_PTR);
    if (header + V9X_ATOM_DATA_MASTER_OFF + 2u > rom_bytes) {
        return 0u;
    }
    master = v9x_rom16(rom, header + V9X_ATOM_DATA_MASTER_OFF);
    if (master == 0ul ||
        master + V9X_ATOM_TABLE_HEADER + 2u * V9X_ATOM_GPIO_I2C_INDEX + 2u >
        rom_bytes) {
        return 0u;
    }
    table = v9x_rom16(rom, master + V9X_ATOM_TABLE_HEADER +
                      2u * V9X_ATOM_GPIO_I2C_INDEX);
    if (table == 0ul || table + V9X_ATOM_TABLE_HEADER > rom_bytes) {
        return 0u;
    }
    size = v9x_rom16(rom, table);
    if (size < V9X_ATOM_TABLE_HEADER || table + size > rom_bytes) {
        return 0u;
    }

    for (record = table + V9X_ATOM_TABLE_HEADER;
         record + V9X_ATOM_I2C_RECORD_BYTES <= table + size && count < max;
         record += V9X_ATOM_I2C_RECORD_BYTES) {
        if (rom[record + V9X_ATOM_I2C_ID_AT] == 0u) {
            continue;
        }
        for (reg = 0u; reg < 8u; ++reg) {
            /* Dword register indices to byte offsets. */
            regs[reg] = (v9x_u32)v9x_rom16(rom, record + 2u * reg) << 2;
        }
        if (regs[0] == 0ul || regs[4] == 0ul) {
            continue;
        }
        shifts = rom + record + V9X_ATOM_I2C_SHIFTS_AT;
        line = &lines[count];
        line->mask_clk_reg = regs[0];
        line->en_clk_reg = regs[1];
        line->y_clk_reg = regs[2];
        line->a_clk_reg = regs[3];
        line->mask_data_reg = regs[4];
        line->en_data_reg = regs[5];
        line->y_data_reg = regs[6];
        line->a_data_reg = regs[7];
        line->mask_clk_bit = v9x_bit(shifts[0]);
        line->en_clk_bit = v9x_bit(shifts[1]);
        line->y_clk_bit = v9x_bit(shifts[2]);
        line->a_clk_bit = v9x_bit(shifts[3]);
        line->mask_data_bit = v9x_bit(shifts[4]);
        line->en_data_bit = v9x_bit(shifts[5]);
        line->y_data_bit = v9x_bit(shifts[6]);
        line->a_data_bit = v9x_bit(shifts[7]);
        line->i2c_id = rom[record + V9X_ATOM_I2C_ID_AT];
        line->hw_capable =
            (v9x_u8)((line->i2c_id & V9X_ATOM_HW_CAPABLE) != 0u ? 1u : 0u);
        ++count;
    }
    return count;
}

/* LCD_Info: its master-list entry, the format revision this reads, where
 * the DTD's active sizes sit, and the sizes believed (atom_ddc.h). */
#define V9X_ATOM_LCD_INFO_INDEX     6u
#define V9X_ATOM_TABLE_FORMAT_AT    2u
#define V9X_ATOM_LCD_FORMAT         1u
#define V9X_ATOM_LCD_H_ACTIVE_AT    6u
#define V9X_ATOM_LCD_V_ACTIVE_AT    10u
#define V9X_ATOM_LCD_MIN_WIDTH      640u
#define V9X_ATOM_LCD_MIN_HEIGHT     480u
#define V9X_ATOM_LCD_MAX_SIZE       4096u

v9x_u32 V9X_LEAF_FAR v9x_atom_panel_size(const v9x_u8 *rom,
                                         v9x_u32 rom_bytes)
{
    v9x_u32 header;
    v9x_u32 master;
    v9x_u32 table;
    v9x_u16 width;
    v9x_u16 height;

    if (rom_bytes < V9X_ATOM_ROM_HEADER_PTR + 2u) {
        return 0ul;
    }
    header = v9x_rom16(rom, V9X_ATOM_ROM_HEADER_PTR);
    if (header + V9X_ATOM_DATA_MASTER_OFF + 2u > rom_bytes) {
        return 0ul;
    }
    master = v9x_rom16(rom, header + V9X_ATOM_DATA_MASTER_OFF);
    if (master == 0ul ||
        master + V9X_ATOM_TABLE_HEADER + 2u * V9X_ATOM_LCD_INFO_INDEX + 2u >
        rom_bytes) {
        return 0ul;
    }
    table = v9x_rom16(rom, master + V9X_ATOM_TABLE_HEADER +
                      2u * V9X_ATOM_LCD_INFO_INDEX);
    if (table == 0ul || table + V9X_ATOM_LCD_V_ACTIVE_AT + 2u > rom_bytes ||
        v9x_rom16(rom, table) < V9X_ATOM_LCD_V_ACTIVE_AT + 2u ||
        rom[table + V9X_ATOM_TABLE_FORMAT_AT] != V9X_ATOM_LCD_FORMAT) {
        return 0ul;
    }

    width = v9x_rom16(rom, table + V9X_ATOM_LCD_H_ACTIVE_AT);
    height = v9x_rom16(rom, table + V9X_ATOM_LCD_V_ACTIVE_AT);
    if (width < V9X_ATOM_LCD_MIN_WIDTH || height < V9X_ATOM_LCD_MIN_HEIGHT ||
        width > V9X_ATOM_LCD_MAX_SIZE || height > V9X_ATOM_LCD_MAX_SIZE) {
        return 0ul;
    }
    return ((v9x_u32)width << 16) | height;
}

/* The bus, through the line's enables: set = pull low, clear = release. */
static void v9x_ddc_pin(v9x_u32 reg, v9x_u32 bit, v9x_u16 high)
{
    v9x_u32 value = v9x_ddc_reg_read(reg);

    if (high) {
        value &= ~bit;
    } else {
        value |= bit;
    }
    v9x_ddc_reg_write(reg, value);
}

static void v9x_ddc_sda(const struct v9x_ddc_line *line, v9x_u16 high)
{
    v9x_ddc_pin(line->en_data_reg, line->en_data_bit, high);
}

/* Release SCL and wait for it to read high (a device may stretch it).
 * V9X_FALSE when it stays low. */
static v9x_u16 v9x_ddc_scl_high(const struct v9x_ddc_line *line)
{
    v9x_u16 poll;

    v9x_ddc_pin(line->en_clk_reg, line->en_clk_bit, 1u);
    for (poll = 0u; poll < V9X_DDC_STRETCH_POLLS; ++poll) {
        if ((v9x_ddc_reg_read(line->y_clk_reg) & line->y_clk_bit) != 0ul) {
            return V9X_TRUE;
        }
        v9x_ddc_wait();
    }
    return V9X_FALSE;
}

static void v9x_ddc_scl_low(const struct v9x_ddc_line *line)
{
    v9x_ddc_pin(line->en_clk_reg, line->en_clk_bit, 0u);
}

static v9x_u16 v9x_ddc_sda_read(const struct v9x_ddc_line *line)
{
    return (v9x_ddc_reg_read(line->y_data_reg) & line->y_data_bit) != 0ul
               ? 1u : 0u;
}

/* START, or a repeated START: SDA falls while SCL is high. */
static v9x_u16 v9x_ddc_start(const struct v9x_ddc_line *line)
{
    v9x_ddc_sda(line, 1u);
    v9x_ddc_wait();
    if (v9x_ddc_scl_high(line) != V9X_TRUE) {
        return V9X_FALSE;
    }
    v9x_ddc_wait();
    v9x_ddc_sda(line, 0u);
    v9x_ddc_wait();
    v9x_ddc_scl_low(line);
    v9x_ddc_wait();
    return V9X_TRUE;
}

/* STOP: SDA rises while SCL is high. */
static void v9x_ddc_stop(const struct v9x_ddc_line *line)
{
    v9x_ddc_sda(line, 0u);
    v9x_ddc_wait();
    (void)v9x_ddc_scl_high(line);
    v9x_ddc_wait();
    v9x_ddc_sda(line, 1u);
    v9x_ddc_wait();
}

/* One byte out, most significant bit first; V9X_TRUE when acknowledged. */
static v9x_u16 v9x_ddc_put(const struct v9x_ddc_line *line, v9x_u8 byte)
{
    v9x_u16 bit;
    v9x_u16 ack;

    for (bit = 0u; bit < 8u; ++bit) {
        v9x_ddc_sda(line, (v9x_u16)((byte & 0x80u) != 0u ? 1u : 0u));
        byte = (v9x_u8)(byte << 1);
        v9x_ddc_wait();
        if (v9x_ddc_scl_high(line) != V9X_TRUE) {
            return V9X_FALSE;
        }
        v9x_ddc_wait();
        v9x_ddc_scl_low(line);
    }
    v9x_ddc_sda(line, 1u);
    v9x_ddc_wait();
    if (v9x_ddc_scl_high(line) != V9X_TRUE) {
        return V9X_FALSE;
    }
    v9x_ddc_wait();
    ack = v9x_ddc_sda_read(line) == 0u ? V9X_TRUE : V9X_FALSE;
    v9x_ddc_scl_low(line);
    v9x_ddc_wait();
    return ack;
}

/* One byte in; the master acknowledges when more follow. */
static v9x_u16 v9x_ddc_get(const struct v9x_ddc_line *line, v9x_u8 *byte,
                           v9x_u16 more)
{
    v9x_u16 bit;
    v9x_u8 value = 0u;

    v9x_ddc_sda(line, 1u);
    for (bit = 0u; bit < 8u; ++bit) {
        v9x_ddc_wait();
        if (v9x_ddc_scl_high(line) != V9X_TRUE) {
            return V9X_FALSE;
        }
        v9x_ddc_wait();
        value = (v9x_u8)((value << 1) | v9x_ddc_sda_read(line));
        v9x_ddc_scl_low(line);
    }
    v9x_ddc_sda(line, (v9x_u16)(more ? 0u : 1u));
    v9x_ddc_wait();
    if (v9x_ddc_scl_high(line) != V9X_TRUE) {
        return V9X_FALSE;
    }
    v9x_ddc_wait();
    v9x_ddc_scl_low(line);
    v9x_ddc_sda(line, 1u);
    *byte = value;
    return V9X_TRUE;
}

v9x_u16 V9X_LEAF_FAR v9x_ddc_read_edid(const struct v9x_ddc_line *line,
                                       v9x_u8 offset, v9x_u8 *out,
                                       v9x_u16 bytes)
{
    v9x_u32 saved_mask_clk;
    v9x_u32 saved_mask_data;
    v9x_u32 saved_en_clk;
    v9x_u32 saved_en_data;
    v9x_u32 saved_a_clk;
    v9x_u32 saved_a_data;
    v9x_u16 ok;
    v9x_u16 index;

    for (index = 0u; index < bytes; ++index) {
        out[index] = 0u;
    }

    /* pre_xfer, with everything it touches saved first so post can put
     * the pads back as the VBIOS left them. Registers shared by both pins
     * (the same register for clock and data) are saved once each and
     * restored data first, clock last, so the clock's copy wins and both
     * hold their original values. */
    saved_mask_clk = v9x_ddc_reg_read(line->mask_clk_reg);
    saved_mask_data = v9x_ddc_reg_read(line->mask_data_reg);
    saved_en_clk = v9x_ddc_reg_read(line->en_clk_reg);
    saved_en_data = v9x_ddc_reg_read(line->en_data_reg);
    saved_a_clk = v9x_ddc_reg_read(line->a_clk_reg);
    saved_a_data = v9x_ddc_reg_read(line->a_data_reg);

    if (line->hw_capable != 0u) {
        v9x_ddc_reg_write(line->mask_clk_reg,
                          v9x_ddc_reg_read(line->mask_clk_reg) &
                          ~V9X_DDC_PAD_DDC_MODE);
    }
    v9x_ddc_reg_write(line->a_clk_reg,
                      v9x_ddc_reg_read(line->a_clk_reg) & ~line->a_clk_bit);
    v9x_ddc_reg_write(line->a_data_reg,
                      v9x_ddc_reg_read(line->a_data_reg) & ~line->a_data_bit);
    v9x_ddc_reg_write(line->en_clk_reg,
                      v9x_ddc_reg_read(line->en_clk_reg) & ~line->en_clk_bit);
    v9x_ddc_reg_write(line->en_data_reg,
                      v9x_ddc_reg_read(line->en_data_reg) &
                      ~line->en_data_bit);
    v9x_ddc_reg_write(line->mask_clk_reg,
                      v9x_ddc_reg_read(line->mask_clk_reg) |
                      line->mask_clk_bit);
    v9x_ddc_reg_write(line->mask_data_reg,
                      v9x_ddc_reg_read(line->mask_data_reg) |
                      line->mask_data_bit);
    v9x_ddc_wait();

    ok = v9x_ddc_start(line);
    if (ok == V9X_TRUE) {
        ok = v9x_ddc_put(line, V9X_DDC_EEPROM_WRITE);
    }
    if (ok == V9X_TRUE) {
        ok = v9x_ddc_put(line, offset);
    }
    if (ok == V9X_TRUE) {
        ok = v9x_ddc_start(line);
    }
    if (ok == V9X_TRUE) {
        ok = v9x_ddc_put(line, V9X_DDC_EEPROM_READ);
    }
    for (index = 0u; ok == V9X_TRUE && index < bytes; ++index) {
        ok = v9x_ddc_get(line, &out[index],
                         (v9x_u16)(index + 1u < bytes ? 1u : 0u));
    }
    v9x_ddc_stop(line);

    /* post_xfer: the pads back as they were. */
    v9x_ddc_reg_write(line->a_data_reg, saved_a_data);
    v9x_ddc_reg_write(line->a_clk_reg, saved_a_clk);
    v9x_ddc_reg_write(line->en_data_reg, saved_en_data);
    v9x_ddc_reg_write(line->en_clk_reg, saved_en_clk);
    v9x_ddc_reg_write(line->mask_data_reg, saved_mask_data);
    v9x_ddc_reg_write(line->mask_clk_reg, saved_mask_clk);

    if (ok != V9X_TRUE) {
        for (index = 0u; index < bytes; ++index) {
            out[index] = 0u;
        }
    }
    return ok;
}
