/*
 * EDID over GPIO DDC (atom_ddc.c): the GPIO_I2C_Info parse and the
 * bit-banged read, against a simulated open-drain bus with an EDID EEPROM.
 *
 * The line layout is the HD 5450's (Gigabyte GV-R545OC-512I VBIOS,
 * GPIO_I2C_Info read from its ROM 2026-12-02): DDC1's mask, A, enable and
 * Y registers at 6430h, 6434h, 6438h and 643Ch, clock on bit 0 and data on
 * bit 8 of each, I2C id 90h (hardware capable, engine 1, line 0). The
 * simulated EEPROM answers at 50h as a DDC2B monitor's does (VESA E-DDC):
 * a written word offset, then sequential reads with the master's ACK
 * between bytes and its NACK before STOP.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/atom_ddc.h"

static unsigned int ddc_failures = 0u;

#define DDCCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++ddc_failures; \
    } \
} while (0)

/* The four registers of the simulated line. */
#define SIM_MASK 0x6430ul
#define SIM_A    0x6434ul
#define SIM_EN   0x6438ul
#define SIM_Y    0x643cul
#define SIM_CLK  0x00000001ul
#define SIM_DATA 0x00000100ul
#define SIM_MASK_EXTRA 0x00010000ul  /* the pad-mode bit pre_xfer clears */

static v9x_u32 sim_mask;
static v9x_u32 sim_a;
static v9x_u32 sim_en;
static unsigned int sim_writes;

/* The EEPROM. */
#define DEV_IDLE   0
#define DEV_RX     1
#define DEV_RX_ACK 2
#define DEV_TX     3
#define DEV_TX_ACK 4
#define PURPOSE_ADDR   0
#define PURPOSE_OFFSET 1
#define PURPOSE_DATA   2

static v9x_u8 dev_data[256];
static v9x_u8 dev_address;
static int dev_state;
static int dev_purpose;
static int dev_bits;
static int dev_shift;
static int dev_read;
static int dev_pointer;
static int dev_tx_byte;
static int dev_tx_bit;
static int dev_low;
static int dev_master_ack;
static int bus_scl;
static int bus_sda;
static int bus_stuck_clock;

static int level_scl(void)
{
    if (bus_stuck_clock) {
        return 0;
    }
    return (sim_en & SIM_CLK) == 0ul;
}

static int level_sda(void)
{
    return (sim_en & SIM_DATA) == 0ul && !dev_low;
}

static void dev_drive_bit(void)
{
    dev_low = ((dev_tx_byte >> dev_tx_bit) & 1) == 0;
}

static void sim_bus_changed(void)
{
    int scl = level_scl();
    int sda;

    /* SCL edges first, with SDA as it stood. */
    if (scl && !bus_scl) {
        sda = level_sda();
        if (dev_state == DEV_RX) {
            dev_shift = ((dev_shift << 1) | sda) & 0xff;
            ++dev_bits;
        } else if (dev_state == DEV_TX_ACK) {
            dev_master_ack = (sda == 0);
        }
    } else if (!scl && bus_scl) {
        if (dev_state == DEV_RX && dev_bits == 8) {
            if (dev_purpose == PURPOSE_ADDR) {
                if ((dev_shift >> 1) == dev_address) {
                    dev_read = dev_shift & 1;
                    dev_low = 1;
                    dev_state = DEV_RX_ACK;
                } else {
                    dev_state = DEV_IDLE;
                }
            } else if (dev_purpose == PURPOSE_OFFSET) {
                dev_pointer = dev_shift;
                dev_low = 1;
                dev_state = DEV_RX_ACK;
            } else {
                dev_low = 1;
                dev_state = DEV_RX_ACK;
            }
        } else if (dev_state == DEV_RX_ACK) {
            dev_low = 0;
            if (dev_purpose == PURPOSE_ADDR && dev_read) {
                dev_tx_byte = dev_data[dev_pointer & 0xff];
                dev_pointer = (dev_pointer + 1) & 0xff;
                dev_tx_bit = 7;
                dev_drive_bit();
                dev_state = DEV_TX;
            } else {
                dev_purpose = dev_purpose == PURPOSE_ADDR ? PURPOSE_OFFSET
                                                          : PURPOSE_DATA;
                dev_bits = 0;
                dev_shift = 0;
                dev_state = DEV_RX;
            }
        } else if (dev_state == DEV_TX) {
            --dev_tx_bit;
            if (dev_tx_bit >= 0) {
                dev_drive_bit();
            } else {
                dev_low = 0;
                dev_state = DEV_TX_ACK;
            }
        } else if (dev_state == DEV_TX_ACK) {
            if (dev_master_ack) {
                dev_tx_byte = dev_data[dev_pointer & 0xff];
                dev_pointer = (dev_pointer + 1) & 0xff;
                dev_tx_bit = 7;
                dev_drive_bit();
                dev_state = DEV_TX;
            } else {
                dev_state = DEV_IDLE;
            }
        }
    }
    bus_scl = scl;

    /* SDA changing while SCL is high: START or STOP. */
    sda = level_sda();
    if (scl && bus_scl && sda != bus_sda) {
        if (!sda) {
            dev_state = DEV_RX;
            dev_purpose = PURPOSE_ADDR;
            dev_bits = 0;
            dev_shift = 0;
            dev_low = 0;
        } else {
            dev_state = DEV_IDLE;
            dev_low = 0;
        }
        sda = level_sda();
    }
    bus_sda = sda;
}

v9x_u32 v9x_ddc_reg_read(v9x_u32 offset)
{
    v9x_u32 value = 0ul;

    switch (offset) {
    case SIM_MASK:
        return sim_mask;
    case SIM_A:
        return sim_a;
    case SIM_EN:
        return sim_en;
    case SIM_Y:
        if (level_scl()) {
            value |= SIM_CLK;
        }
        if (level_sda()) {
            value |= SIM_DATA;
        }
        return value;
    default:
        return 0ul;
    }
}

void v9x_ddc_reg_write(v9x_u32 offset, v9x_u32 value)
{
    ++sim_writes;
    switch (offset) {
    case SIM_MASK:
        sim_mask = value;
        break;
    case SIM_A:
        sim_a = value;
        break;
    case SIM_EN:
        sim_en = value;
        sim_bus_changed();
        break;
    default:
        break;
    }
}

void v9x_ddc_wait(void)
{
}

static void sim_reset(v9x_u8 address)
{
    unsigned int index;

    for (index = 0u; index < 256u; ++index) {
        dev_data[index] = (v9x_u8)(index ^ 0x5au);
    }
    dev_address = address;
    dev_state = DEV_IDLE;
    dev_low = 0;
    bus_stuck_clock = 0;
    sim_mask = SIM_MASK_EXTRA;
    sim_a = 0ul;
    sim_en = 0ul;
    bus_scl = 1;
    bus_sda = 1;
    sim_writes = 0u;
}

/* A ROM with the AtomBIOS pointers and a GPIO_I2C_Info of three records:
 * DDC1 as on the HD 5450, an entry with I2C id 0 (left out), and DDC2. */
static void make_rom(v9x_u8 *rom, unsigned int bytes)
{
    static const v9x_u16 ddc1[8] = {
        0x190cu, 0x190eu, 0x190fu, 0x190du,
        0x190cu, 0x190eu, 0x190fu, 0x190du
    };
    static const v9x_u16 ddc2[8] = {
        0x1910u, 0x1912u, 0x1913u, 0x1911u,
        0x1910u, 0x1912u, 0x1913u, 0x1911u
    };
    static const v9x_u8 shifts[8] = { 0u, 0u, 0u, 0u, 8u, 8u, 8u, 8u };
    unsigned int record;
    unsigned int index;
    const v9x_u16 *regs;

    memset(rom, 0, bytes);
    rom[0x48] = 0x00u;
    rom[0x49] = 0x01u;                   /* ROM header at 100h */
    rom[0x120] = 0x00u;
    rom[0x121] = 0x02u;                  /* master data table at 200h */
    rom[0x204 + 20] = 0x00u;
    rom[0x204 + 21] = 0x03u;             /* GPIO_I2C_Info at 300h */
    rom[0x300] = (v9x_u8)(4u + 3u * 27u);
    rom[0x302] = 1u;
    rom[0x303] = 1u;
    for (record = 0u; record < 3u; ++record) {
        unsigned int at = 0x304u + record * 27u;

        regs = record == 2u ? ddc2 : ddc1;
        for (index = 0u; index < 8u; ++index) {
            rom[at + 2u * index] = (v9x_u8)(regs[index] & 0xffu);
            rom[at + 2u * index + 1u] = (v9x_u8)(regs[index] >> 8);
        }
        rom[at + 16u] = (v9x_u8)(record == 0u ? 0x90u :
                                 record == 1u ? 0x00u : 0x91u);
        memcpy(rom + at + 17u, shifts, 8u);
    }
}

static void test_parse(void)
{
    static v9x_u8 rom[0x400];
    struct v9x_ddc_line lines[V9X_DDC_LINES_MAX];
    v9x_u16 count;

    make_rom(rom, sizeof(rom));
    count = v9x_atom_ddc_lines(rom, sizeof(rom), lines, V9X_DDC_LINES_MAX);
    DDCCHECK(count == 2u);
    DDCCHECK(lines[0].mask_clk_reg == 0x6430ul);
    DDCCHECK(lines[0].a_clk_reg == 0x6434ul);
    DDCCHECK(lines[0].en_clk_reg == 0x6438ul);
    DDCCHECK(lines[0].y_clk_reg == 0x643cul);
    DDCCHECK(lines[0].y_data_reg == 0x643cul);
    DDCCHECK(lines[0].en_clk_bit == 0x00000001ul);
    DDCCHECK(lines[0].en_data_bit == 0x00000100ul);
    DDCCHECK(lines[0].hw_capable == 1u && lines[0].i2c_id == 0x90u);
    DDCCHECK(lines[1].mask_clk_reg == 0x6440ul && lines[1].i2c_id == 0x91u);

    /* Limits and truncation. */
    DDCCHECK(v9x_atom_ddc_lines(rom, sizeof(rom), lines, 1u) == 1u);
    DDCCHECK(v9x_atom_ddc_lines(rom, 0x320u, lines, V9X_DDC_LINES_MAX) == 0u);
    rom[0x205 + 20] = 0x00u;
    rom[0x204 + 20] = 0x00u;
    DDCCHECK(v9x_atom_ddc_lines(rom, sizeof(rom), lines, V9X_DDC_LINES_MAX) ==
             0u);
}

static void test_read(void)
{
    static v9x_u8 rom[0x400];
    struct v9x_ddc_line lines[V9X_DDC_LINES_MAX];
    v9x_u8 block[128];
    unsigned int index;
    int same;

    make_rom(rom, sizeof(rom));
    (void)v9x_atom_ddc_lines(rom, sizeof(rom), lines, V9X_DDC_LINES_MAX);

    /* Block 1: offset 80h, 128 bytes. */
    sim_reset(0x50u);
    sim_a = 0x00000101ul;   /* outputs left driven high by "the VBIOS" */
    DDCCHECK(v9x_ddc_read_edid(&lines[0], 0x80u, block, 128u) == V9X_TRUE);
    same = 1;
    for (index = 0u; index < 128u; ++index) {
        if (block[index] != (v9x_u8)((0x80u + index) ^ 0x5au)) {
            same = 0;
        }
    }
    DDCCHECK(same);
    /* The pads are put back as found: the pad-mode bit, the outputs and
     * the enables. */
    DDCCHECK(sim_mask == SIM_MASK_EXTRA);
    DDCCHECK(sim_a == 0x00000101ul);
    DDCCHECK(sim_en == 0ul);
    DDCCHECK(dev_state == DEV_IDLE);

    /* Block 0's first 16 bytes. */
    sim_reset(0x50u);
    DDCCHECK(v9x_ddc_read_edid(&lines[0], 0x00u, block, 16u) == V9X_TRUE);
    DDCCHECK(block[0] == 0x5au && block[15] == (v9x_u8)(15u ^ 0x5au));

    /* No device at 50h: NACK, nothing returned. */
    sim_reset(0x51u);
    block[0] = 0xffu;
    DDCCHECK(v9x_ddc_read_edid(&lines[0], 0x80u, block, 16u) == V9X_FALSE);
    DDCCHECK(block[0] == 0u);
    DDCCHECK(sim_mask == SIM_MASK_EXTRA && sim_en == 0ul);

    /* SCL held low by something: gives up rather than hanging. */
    sim_reset(0x50u);
    bus_stuck_clock = 1;
    DDCCHECK(v9x_ddc_read_edid(&lines[0], 0x80u, block, 16u) == V9X_FALSE);
}

/* LCD_Info at 380h in the same image: entry 6 of the master list, a
 * 1366x768 panel's DTD (the Mobility HD 4200's CRTC showed those sizes,
 * docs\probe\rs880-hd4200-2026-12-09\V9XRVMM-panel-1024x768x32.INI). */
static void put_lcd(v9x_u8 *rom, v9x_u16 width, v9x_u16 height,
                    v9x_u8 format)
{
    rom[0x204 + 12] = 0x80u;
    rom[0x204 + 13] = 0x03u;
    rom[0x380] = 0x40u;                  /* usStructureSize */
    rom[0x382] = format;
    rom[0x383] = 2u;
    rom[0x384] = 0x40u;                  /* usPixClk 76.80 MHz, unused */
    rom[0x385] = 0x1eu;
    rom[0x386] = (v9x_u8)(width & 0xffu);
    rom[0x387] = (v9x_u8)(width >> 8);
    rom[0x38a] = (v9x_u8)(height & 0xffu);
    rom[0x38b] = (v9x_u8)(height >> 8);
}

static void test_panel_size(void)
{
    static v9x_u8 rom[0x400];

    make_rom(rom, sizeof(rom));
    /* No LCD_Info entry: a desktop board. */
    DDCCHECK(v9x_atom_panel_size(rom, sizeof(rom)) == 0ul);

    put_lcd(rom, 1366u, 768u, 1u);
    DDCCHECK(v9x_atom_panel_size(rom, sizeof(rom)) == 0x05560300ul);

    /* The table must lie inside the image. */
    DDCCHECK(v9x_atom_panel_size(rom, 0x388u) == 0ul);
    /* A format this does not know. */
    put_lcd(rom, 1366u, 768u, 2u);
    DDCCHECK(v9x_atom_panel_size(rom, sizeof(rom)) == 0ul);
    /* Sizes outside 640x480 .. 4096x4096. */
    put_lcd(rom, 320u, 240u, 1u);
    DDCCHECK(v9x_atom_panel_size(rom, sizeof(rom)) == 0ul);
    put_lcd(rom, 8192u, 768u, 1u);
    DDCCHECK(v9x_atom_panel_size(rom, sizeof(rom)) == 0ul);
    /* No AtomBIOS header. */
    DDCCHECK(v9x_atom_panel_size(rom, 0x40u) == 0ul);
}

unsigned int v9x_run_atom_ddc_tests(void)
{
    ddc_failures = 0u;
    test_parse();
    test_read();
    test_panel_size();
    return ddc_failures;
}
