/*
 * The AtomBIOS VESA timing patch (src\common\atom_vesa.c), over synthetic
 * ROMs laid out as an AtomBIOS is: the ATOM header through 48h, the master
 * data table list, table 3 (StandardVESA_Timing, rev 1.1) and table 13
 * (VESA_ToInternalModeLUT, rev 1.1). Entries 10, 15 and 34 are M-5CAPM3's
 * X1300 entries byte for byte (docs\probe\route-m-x1300-phase0-2026-12-10\
 * V9XROM.BIN); the rest of the image is not.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/atom_vesa.h"

static unsigned int atomv_failures = 0u;

#define ATOMVCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++atomv_failures; \
    } \
} while (0)

#define ROM_BYTES     0x8000u
#define HEADER_AT     0x0100u
#define DATA_LIST_AT  0x0200u
#define TABLE3_AT     0x1000u
#define TABLE13_AT    0x2000u

/* The X1300's entries 10 (800x600 60 Hz, 6Ah), 15 (1024x768 60 Hz, 55h)
 * and 34 (1856x1392 60 Hz, EEh), and a 75 Hz EEh entry like its 35. */
static const v9x_u8 entry_800[32] = {
    0x20,0x04,0x20,0x03,0x48,0x03,0x80,0x00,0x74,0x02,0x58,0x02,0x59,0x02,
    0x04,0x00,0xa0,0x0f,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x6a,0x3c
};
static const v9x_u8 entry_1024[32] = {
    0x40,0x05,0x00,0x04,0x18,0x04,0x88,0x00,0x26,0x03,0x00,0x03,0x03,0x03,
    0x06,0x00,0x64,0x19,0x06,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x55,0x3c
};
static const v9x_u8 entry_1856_60[32] = {
    0xe0,0x09,0x40,0x07,0xa0,0x07,0xe0,0x00,0x9f,0x05,0x70,0x05,0x71,0x05,
    0x03,0x00,0x41,0x55,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0xee,0x3c
};
static const v9x_u8 entry_1856_75[32] = {
    0x00,0x0a,0x40,0x07,0xa0,0x07,0xe0,0x00,0xdc,0x05,0x70,0x05,0x71,0x05,
    0x03,0x00,0x80,0x70,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0xee,0x4b
};

/* CEA 1920x1080 at 60 Hz, as ATOM_MODE_TIMING: total 2200x1125, sync at
 * 2008 (44 wide) and 1084 (5 lines), 148.50 MHz, both syncs positive. */
static const v9x_u8 timing_1080[20] = {
    0x98,0x08,0x80,0x07,0xd8,0x07,0x2c,0x00,0x65,0x04,0x38,0x04,0x3c,0x04,
    0x05,0x00,0x02,0x3a,0x00,0x00
};

static v9x_u8 rom[ROM_BYTES];
static const v9x_u16 listed[] = { 0x0103u, 0x0105u, 0x01d3u, 0x01d5u };

static void put_word(v9x_u8 *at, v9x_u16 value)
{
    at[0] = (v9x_u8)(value & 0xffu);
    at[1] = (v9x_u8)(value >> 8);
}

/* An AtomBIOS image with table 3 at table3_at holding the four entries in
 * the order 800, 1024, 1856 at 60 Hz, 1856 at 75 Hz, and table 13 mapping
 * 103h to 6Ah, 105h to 55h, 1D3h and 1D5h to EEh, 1E3h to EFh. */
static void make_rom(v9x_u16 table3_at)
{
    static const v9x_u16 lut[] = {
        0x0103u, 0x6a02u, 0x0105u, 0x5502u, 0x01d3u, 0xee02u,
        0x01d5u, 0xee16u, 0x01e3u, 0xef02u
    };
    v9x_u16 at;
    v9x_u16 index;

    memset(rom, 0, sizeof(rom));
    rom[0] = 0x55u;
    rom[1] = 0xaau;
    rom[2] = (v9x_u8)(ROM_BYTES / 512u);
    put_word(&rom[0x48], HEADER_AT);
    memcpy(&rom[HEADER_AT + 4u], "ATOM", 4);
    put_word(&rom[HEADER_AT + 0x20u], DATA_LIST_AT);
    put_word(&rom[DATA_LIST_AT + 4u + 3u * 2u], table3_at);
    put_word(&rom[DATA_LIST_AT + 4u + 13u * 2u], TABLE13_AT);

    put_word(&rom[table3_at], (v9x_u16)(4u + 4u * 32u));
    rom[table3_at + 2u] = 1u;
    rom[table3_at + 3u] = 1u;
    at = (v9x_u16)(table3_at + 4u);
    memcpy(&rom[at], entry_800, 32); at += 32u;
    memcpy(&rom[at], entry_1024, 32); at += 32u;
    memcpy(&rom[at], entry_1856_60, 32); at += 32u;
    memcpy(&rom[at], entry_1856_75, 32);

    put_word(&rom[TABLE13_AT], (v9x_u16)(4u + sizeof(lut)));
    rom[TABLE13_AT + 2u] = 1u;
    rom[TABLE13_AT + 3u] = 1u;
    for (index = 0u; index < (v9x_u16)(sizeof(lut) / sizeof(lut[0]));
         ++index) {
        put_word(&rom[TABLE13_AT + 4u + index * 2u], lut[index]);
    }
}

/* An EDID 1.3 block whose first detailed timing is CEA 1920x1080 at 60 Hz,
 * digital separate sync; flags gives byte 17. */
static void make_edid(v9x_u8 *block, v9x_u8 flags)
{
    static const v9x_u8 header[8] = {
        0x00u, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0x00u
    };
    static const v9x_u8 dtd[18] = {
        0x02,0x3a,0x80,0x18,0x71,0x38,0x2d,0x40,0x58,0x2c,0x45,0x00,0x00,
        0x00,0x00,0x00,0x00,0x1e
    };
    unsigned int index;
    unsigned int sum = 0u;

    memset(block, 0, 128);
    memcpy(block, header, 8);
    block[18] = 1u;
    block[19] = 3u;
    memcpy(block + 54, dtd, 18);
    block[54 + 17] = flags;
    for (index = 0u; index < 127u; ++index) {
        sum += block[index];
    }
    block[127] = (v9x_u8)(0x100u - (sum & 0xffu));
}

/* The X1300's case: 1856x1392 at 60 Hz, the largest listed mode the
 * 1920x1080 monitor cannot show, takes the monitor's timing. */
static void test_atom_vesa_plans_the_largest_unusable_mode(void)
{
    struct v9x_atom_vesa_patch patch;
    v9x_u8 edid[128];
    v9x_u16 entry_at = (v9x_u16)(TABLE3_AT + 4u + 2u * 32u);

    make_rom(TABLE3_AT);
    make_edid(edid, 0x1eu);
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_PLANNED);
    ATOMVCHECK(patch.rom_offset == entry_at);
    ATOMVCHECK(patch.entry_index == 2u);
    ATOMVCHECK(patch.internal_mode == 0xeeu);
    ATOMVCHECK(patch.pam_register == 0x91u && patch.pam_rw == 0x03u);
    ATOMVCHECK(patch.width == 1920u && patch.height == 1080u);
    ATOMVCHECK(patch.old_width == 1856u && patch.old_height == 1392u);
    ATOMVCHECK(memcmp(patch.old_bytes, entry_1856_60, 20) == 0);
    ATOMVCHECK(memcmp(patch.new_bytes, timing_1080, 20) == 0);
}

/* Negative syncs set the mode-misc polarity bits. */
static void test_atom_vesa_sets_the_polarity_bits(void)
{
    struct v9x_atom_vesa_patch patch;
    v9x_u8 edid[128];

    make_rom(TABLE3_AT);
    make_edid(edid, 0x18u);
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_PLANNED);
    ATOMVCHECK(patch.new_bytes[18] == 0x06u && patch.new_bytes[19] == 0u);
}

/* After the write, the next plan finds it. */
static void test_atom_vesa_reads_already(void)
{
    struct v9x_atom_vesa_patch patch;
    v9x_u8 edid[128];
    v9x_u16 entry_at = (v9x_u16)(TABLE3_AT + 4u + 2u * 32u);

    make_rom(TABLE3_AT);
    make_edid(edid, 0x1eu);
    memcpy(&rom[entry_at], timing_1080, 20);
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_ALREADY);
    ATOMVCHECK(patch.rom_offset == entry_at);
    ATOMVCHECK(memcmp(patch.old_bytes, timing_1080, 20) == 0);
}

/* Only modes the monitor can show are listed: nothing to take. 1E3h
 * (1920x1440, EFh) is in the LUT but not listed and has no entry. */
static void test_atom_vesa_needs_an_unusable_listed_mode(void)
{
    static const v9x_u16 small[] = { 0x0103u, 0x0105u, 0x01e3u };
    struct v9x_atom_vesa_patch patch;
    v9x_u8 edid[128];

    make_rom(TABLE3_AT);
    make_edid(edid, 0x1eu);
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, small, 3u, &patch) ==
               V9X_ATOM_VESA_NO_SLOT);
    ATOMVCHECK(patch.rom_offset == 0u);
}

/* An entry across a 16 KiB PAM half is refused; in the high half of
 * C8000h-CFFFFh it names 92h and 30h. */
static void test_atom_vesa_picks_the_pam_half(void)
{
    struct v9x_atom_vesa_patch patch;
    v9x_u8 edid[128];

    make_edid(edid, 0x1eu);
    /* Entry 2 at 3FF4h: bytes 3FF4h-4007h cross 4000h. */
    make_rom((v9x_u16)(0x3ff4u - 4u - 2u * 32u));
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_SPLIT);
}

static void test_atom_vesa_refuses_what_it_cannot_read(void)
{
    struct v9x_atom_vesa_patch patch;
    v9x_u8 edid[128];

    make_rom(TABLE3_AT);
    make_edid(edid, 0x1eu);

    /* An analog or composite sync: the polarity bits mean something else. */
    make_edid(edid, 0x00u);
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_NO_EDID);
    make_edid(edid, 0x1eu);
    edid[127] ^= 1u;
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_NO_EDID);
    make_edid(edid, 0x1eu);

    rom[0] = 0u;
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_NOT_ROM);
    make_rom(TABLE3_AT);
    rom[HEADER_AT + 4u] = 'X';
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_NOT_ROM);

    /* Table 3 at revision 1.2 (the RS880's layout) is not read. */
    make_rom(TABLE3_AT);
    rom[TABLE3_AT + 3u] = 2u;
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_NO_TABLE);
    make_rom(TABLE3_AT);
    put_word(&rom[DATA_LIST_AT + 4u + 13u * 2u], 0u);
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_NO_TABLE);
    /* A table that runs past the image. */
    make_rom(TABLE3_AT);
    put_word(&rom[TABLE3_AT], (v9x_u16)(ROM_BYTES - TABLE3_AT + 1u));
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_NO_TABLE);

    /* An interlaced or doubled entry is never taken. */
    make_rom(TABLE3_AT);
    rom[TABLE3_AT + 4u + 2u * 32u + 18u] = 0x80u;
    ATOMVCHECK(v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch) ==
               V9X_ATOM_VESA_PLANNED);
    ATOMVCHECK(patch.entry_index == 3u); /* the 75 Hz EEh entry instead */
}

static void test_atom_vesa_formats_the_record(void)
{
    struct v9x_atom_vesa_patch patch;
    v9x_u8 edid[128];
    char text[V9X_ATOM_VESA_TEXT_BYTES];

    make_rom(TABLE3_AT);
    make_edid(edid, 0x1eu);
    (void)v9x_atom_vesa_plan(rom, ROM_BYTES, edid, listed, 4u, &patch);
    v9x_atom_vesa_format(&patch, text);
    ATOMVCHECK(strcmp(text,
        "1044 91 03 "
        "E0094007A007E0009F0570057105030041550200 "
        "98088007D8072C00650438043C040500023A0000") == 0);
    ATOMVCHECK(strlen(text) == 92u);
}

unsigned int v9x_run_atom_vesa_tests(void)
{
    test_atom_vesa_plans_the_largest_unusable_mode();
    test_atom_vesa_sets_the_polarity_bits();
    test_atom_vesa_reads_already();
    test_atom_vesa_needs_an_unusable_listed_mode();
    test_atom_vesa_picks_the_pam_half();
    test_atom_vesa_refuses_what_it_cannot_read();
    test_atom_vesa_formats_the_record();
    return atomv_failures;
}
