/*
 * The AtomBIOS VESA timing patch (src\common\atom_vesa.c), over synthetic
 * ROMs laid out as an AtomBIOS is: the ATOM header through 48h, the master
 * data table list, table 3 (StandardVESA_Timing, rev 1.1) and table 13
 * (VESA_ToInternalModeLUT, rev 1.1). Entries 10, 15 and 34 are M-5CAPM3's
 * X1300 entries byte for byte (docs\probe\route-m-x1300-phase0-2026-12-10\
 * V9XROM.BIN); the rest of the image is not. The revision 1.2 entries, the
 * width rule's code and the 4K monitor's timings are M-P2BQPT's HD 7570 and
 * Dell U2723QE (docs\probe\route-m-hd7570-phase0-2026-12-30\).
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

/* ---- the 4K monitor on a revision 1.2 table ---- */

#define LIMIT_AT 0x22c4u        /* the 640h */

/* HD 7570 entries 11, 13, 15 and 16: 1280x1024, 1600x1200, 1856x1392 and
 * 1920x1440, all 60 Hz. */
static const v9x_u8 dtd_1280[28] = {
    0x30,0x2a,0x00,0x05,0x98,0x01,0x00,0x04,0x2a,0x00,0x30,0x00,0x70,0x00,
    0x01,0x00,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xea,0x3c
};
static const v9x_u8 dtd_1600[28] = {
    0x48,0x3f,0x40,0x06,0x30,0x02,0xb0,0x04,0x32,0x00,0x40,0x00,0xc0,0x00,
    0x01,0x00,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xec,0x3c
};
static const v9x_u8 dtd_1856[28] = {
    0x41,0x55,0x40,0x07,0xa0,0x02,0x70,0x05,0x2f,0x00,0x60,0x00,0xe0,0x00,
    0x01,0x00,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x00,0xee,0x3c
};
static const v9x_u8 dtd_1920[28] = {
    0x68,0x5b,0x80,0x07,0xa8,0x02,0xa0,0x05,0x3c,0x00,0x80,0x00,0xd0,0x00,
    0x01,0x00,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x00,0xef,0x3c
};
/* CTA-861 VIC 16 in the same layout. */
static const v9x_u8 dtd_1080[26] = {
    0x02,0x3a,0x80,0x07,0x18,0x01,0x38,0x04,0x2d,0x00,0x58,0x00,0x2c,0x00,
    0x04,0x00,0x05,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
/* "or ax,ax; je +3Fh; cmp ax,640h; jae +35h", 22BFh in the image. */
static const v9x_u8 width_rule[9] = {
    0x0b,0xc0,0x74,0x3f,0x3d,0x40,0x06,0x73,0x35
};
static const v9x_u16 small_modes[] = { 0x0124u };
/* The Dell's eight standard timings. */
static const v9x_u8 dell_standard[16] = {
    0xd1,0x00,0xd1,0xc0,0xb3,0x00,0xa9,0x40,0x81,0x80,0x81,0x00,0x71,0x4f,
    0xe1,0xc0
};

#define WIDE_ENTRY_AT(index) ((v9x_u16)(TABLE3_AT + 4u + (index) * 28u))

static void make_rom_12(void)
{
    static const v9x_u16 lut[] = {
        0x0124u, 0xea0au, 0x0176u, 0xec0au, 0x01d6u, 0xee0au,
        0x01e6u, 0xef0au
    };
    v9x_u16 index;

    make_rom(TABLE3_AT);
    memset(&rom[TABLE3_AT], 0, 4u + 4u * 32u);
    put_word(&rom[TABLE3_AT], (v9x_u16)(4u + 4u * 28u));
    rom[TABLE3_AT + 2u] = 1u;
    rom[TABLE3_AT + 3u] = 2u;
    memcpy(&rom[WIDE_ENTRY_AT(0u)], dtd_1280, 28);
    memcpy(&rom[WIDE_ENTRY_AT(1u)], dtd_1600, 28);
    memcpy(&rom[WIDE_ENTRY_AT(2u)], dtd_1856, 28);
    memcpy(&rom[WIDE_ENTRY_AT(3u)], dtd_1920, 28);
    memset(&rom[TABLE13_AT], 0, 64);
    put_word(&rom[TABLE13_AT], (v9x_u16)(4u + sizeof(lut)));
    rom[TABLE13_AT + 2u] = 1u;
    rom[TABLE13_AT + 3u] = 1u;
    for (index = 0u; index < (v9x_u16)(sizeof(lut) / sizeof(lut[0]));
         ++index) {
        put_word(&rom[TABLE13_AT + 4u + index * 2u], lut[index]);
    }
    memcpy(&rom[LIMIT_AT - 5u], width_rule, sizeof(width_rule));
}

static void edid_seal(v9x_u8 *block)
{
    unsigned int index;
    unsigned int sum = 0u;

    for (index = 0u; index < 127u; ++index) {
        sum += block[index];
    }
    block[127] = (v9x_u8)(0x100u - (sum & 0xffu));
}

/* The Dell: 3840x2160 at 594 MHz first, then its standard timings. */
static void make_edid_4k(v9x_u8 *block, const v9x_u8 *standard)
{
    static const v9x_u8 dtd[18] = {
        0x08,0xe8,0x00,0x30,0xf2,0x70,0x5a,0x80,0xb0,0x58,0x8a,0x00,0x55,
        0x50,0x21,0x00,0x00,0x1e
    };

    make_edid(block, 0x1eu);
    memcpy(block + 38, standard, 16);
    memcpy(block + 54, dtd, 18);
    edid_seal(block);
}

static v9x_u16 plan_wide(const v9x_u8 *edid, const v9x_u16 *modes,
                         v9x_u16 count, struct v9x_atom_vesa_patch *limit,
                         struct v9x_atom_vesa_patch *timing,
                         v9x_u16 *timing_code)
{
    return v9x_atom_vesa_plan_wide(rom, ROM_BYTES, edid, modes, count, 0x81u,
                                   limit, timing, timing_code);
}

/* M-P2BQPT's case: 1921 for 1600, and 1080p over 1920x1440. */
static void test_atom_vesa_wide_plans_both(void)
{
    struct v9x_atom_vesa_patch limit;
    struct v9x_atom_vesa_patch timing;
    v9x_u8 edid[128];
    v9x_u16 code;
    char text[V9X_ATOM_VESA_TEXT_BYTES];

    make_rom_12();
    make_edid_4k(edid, dell_standard);
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_PLANNED);
    ATOMVCHECK(limit.rom_offset == LIMIT_AT);
    ATOMVCHECK(limit.byte_count == V9X_ATOM_VESA_LIMIT_BYTES);
    ATOMVCHECK(limit.pam_register == 0x81u && limit.pam_rw == 0x03u);
    v9x_atom_vesa_format(&limit, text);
    ATOMVCHECK(strcmp(text, "22C4 81 03 4006 8107") == 0);

    ATOMVCHECK(code == V9X_ATOM_VESA_PLANNED);
    ATOMVCHECK(timing.rom_offset == WIDE_ENTRY_AT(3u));
    ATOMVCHECK(timing.byte_count == V9X_ATOM_VESA_DTD_PATCH_BYTES);
    ATOMVCHECK(timing.internal_mode == 0xefu);
    ATOMVCHECK(timing.width == 1920u && timing.height == 1080u);
    ATOMVCHECK(timing.old_width == 1920u && timing.old_height == 1440u);
    ATOMVCHECK(memcmp(timing.old_bytes, dtd_1920, 26) == 0);
    ATOMVCHECK(memcmp(timing.new_bytes, dtd_1080, 26) == 0);
    v9x_atom_vesa_format(&timing, text);
    ATOMVCHECK(strlen(text) == 116u);

    /* The next start, with both written: nothing more to do, though the
     * wider modes are published now. */
    memcpy(&rom[timing.rom_offset], timing.new_bytes, timing.byte_count);
    memcpy(&rom[limit.rom_offset], limit.new_bytes, limit.byte_count);
    {
        static const v9x_u16 wide[] = { 0x0124u, 0x0176u, 0x01e6u };

        ATOMVCHECK(plan_wide(edid, wide, 3u, &limit, &timing, &code) ==
                   V9X_ATOM_VESA_ALREADY);
    }
    ATOMVCHECK(code == V9X_ATOM_VESA_ALREADY);
    ATOMVCHECK(timing.rom_offset == WIDE_ENTRY_AT(3u));
}

/* A monitor that declares 1600x1200 and not 1080p: the limit alone. */
static void test_atom_vesa_wide_limit_alone(void)
{
    static const v9x_u8 standard[16] = {
        0xa9,0x40,0x81,0x80,1,1,1,1,1,1,1,1,1,1,1,1
    };
    struct v9x_atom_vesa_patch limit;
    struct v9x_atom_vesa_patch timing;
    v9x_u8 edid[128];
    v9x_u16 code;

    make_rom_12();
    make_edid_4k(edid, standard);
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_PLANNED);
    ATOMVCHECK(limit.new_bytes[0] == 0x41u && limit.new_bytes[1] == 0x06u);
    ATOMVCHECK(code == V9X_ATOM_VESA_NOT_NEEDED);
    ATOMVCHECK(timing.byte_count == 0u);
}

/* The BIOS does not check the clock of a declared size, so the limit stops
 * before one that a single link cannot carry. */
static void test_atom_vesa_wide_stops_at_the_clock(void)
{
    /* 1600x1200, 1920x1080 and 1856x1392 (218.25 MHz here), 60 Hz. */
    static const v9x_u8 with_1856[16] = {
        0xa9,0x40,0xd1,0xc0,0xc9,0x40,1,1,1,1,1,1,1,1,1,1
    };
    /* 1920x1440 declared: the monitor can show it, so it is not taken for
     * 1080p; 1856x1392 is. The limit cannot pass 1920 either. */
    static const v9x_u8 with_1920[16] = {
        0xa9,0x40,0xd1,0xc0,0xd1,0x40,1,1,1,1,1,1,1,1,1,1
    };
    /* Only a size past the limit. */
    static const v9x_u8 only_1920[16] = {
        0xd1,0x40,0x81,0x80,1,1,1,1,1,1,1,1,1,1,1,1
    };
    struct v9x_atom_vesa_patch limit;
    struct v9x_atom_vesa_patch timing;
    v9x_u8 edid[128];
    v9x_u16 code;

    make_rom_12();
    make_edid_4k(edid, with_1856);
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_PLANNED);
    ATOMVCHECK(limit.new_bytes[0] == 0x41u && limit.new_bytes[1] == 0x06u);

    make_edid_4k(edid, with_1920);
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_PLANNED);
    ATOMVCHECK(limit.new_bytes[0] == 0x41u && limit.new_bytes[1] == 0x06u);
    ATOMVCHECK(code != V9X_ATOM_VESA_PLANNED ||
               timing.rom_offset == WIDE_ENTRY_AT(2u));

    make_edid_4k(edid, only_1920);
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_NO_LARGER);
    ATOMVCHECK(limit.byte_count == 0u && timing.byte_count == 0u);
}

/* Monitors and links the BIOS already serves are left alone. */
static void test_atom_vesa_wide_leaves_the_rest_alone(void)
{
    static const v9x_u16 wide[] = { 0x0124u, 0x0176u };
    struct v9x_atom_vesa_patch limit;
    struct v9x_atom_vesa_patch timing;
    v9x_u8 edid[128];
    v9x_u16 code;

    /* 1080p preferred, 148.5 MHz. */
    make_rom_12();
    make_edid(edid, 0x1eu);
    memcpy(edid + 38, dell_standard, 16);
    edid_seal(edid);
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_NOT_NEEDED);
    ATOMVCHECK(code == V9X_ATOM_VESA_NOT_NEEDED);
    /* A dual link: 1600x1200 is offered by the BIOS as it is. */
    make_edid_4k(edid, dell_standard);
    ATOMVCHECK(plan_wide(edid, wide, 2u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_NOT_NEEDED);
    ATOMVCHECK(limit.byte_count == 0u && timing.byte_count == 0u);
}

static void test_atom_vesa_wide_refuses(void)
{
    struct v9x_atom_vesa_patch limit;
    struct v9x_atom_vesa_patch timing;
    v9x_u8 edid[128];
    v9x_u16 code;

    make_edid_4k(edid, dell_standard);

    /* The rule absent, twice, or with another jump. */
    make_rom_12();
    rom[LIMIT_AT - 1u] = 0x3cu;
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_NO_RULE);
    ATOMVCHECK(code == V9X_ATOM_VESA_NO_RULE && timing.byte_count == 0u);
    make_rom_12();
    memcpy(&rom[0x5000u], width_rule, sizeof(width_rule));
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_NO_RULE);
    make_rom_12();
    rom[LIMIT_AT + 2u] = 0x7du;
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_NO_RULE);

    /* Revision 1.1 is the other plan's. */
    make_rom(TABLE3_AT);
    memcpy(&rom[LIMIT_AT - 5u], width_rule, sizeof(width_rule));
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_NO_TABLE);

    make_rom_12();
    edid[127] ^= 1u;
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_NO_EDID);

    /* Patched to 1921 for the Dell, and a monitor that now declares
     * 1856x1392: that limit would let 218 MHz through. */
    make_rom_12();
    put_word(&rom[LIMIT_AT], 1921u);
    {
        static const v9x_u8 standard[16] = {
            0xa9,0x40,0xc9,0x40,1,1,1,1,1,1,1,1,1,1,1,1
        };

        make_edid_4k(edid, standard);
    }
    ATOMVCHECK(plan_wide(edid, small_modes, 1u, &limit, &timing, &code) ==
               V9X_ATOM_VESA_STALE);
}

static void test_atom_vesa_knows_the_bridges(void)
{
    ATOMVCHECK(v9x_atom_vesa_pam1(0x8086u, 0x0150u) == 0x81u);
    ATOMVCHECK(v9x_atom_vesa_pam1(0x8086u, 0x0c00u) == 0x81u);
    ATOMVCHECK(v9x_atom_vesa_pam1(0x8086u, 0x29c0u) == 0x91u);
    ATOMVCHECK(v9x_atom_vesa_pam1(0x8086u, 0x2a00u) == 0x91u);
    /* An X58, whose 0:0.0 is not the memory controller, and an AMD board. */
    ATOMVCHECK(v9x_atom_vesa_pam1(0x8086u, 0x3405u) == 0u);
    ATOMVCHECK(v9x_atom_vesa_pam1(0x1002u, 0x5a14u) == 0u);
}

/* The memory lock is the processor's on AMD, whatever the chipset. */
static void test_atom_vesa_knows_the_processors(void)
{
    /* No AMD processor: the bridge decides, as before. */
    ATOMVCHECK(v9x_atom_vesa_lock(0x8086u, 0x0150u, 0u) == 0x81u);
    ATOMVCHECK(v9x_atom_vesa_lock(0x8086u, 0x3405u, 0u) == 0u);
    ATOMVCHECK(v9x_atom_vesa_lock(0x10deu, 0x03ecu, 0u) == 0u);
    /* M-P2BQPT's Athlon II (10h) on nForce, W9QI0DAD's FX-6300 (15h). */
    ATOMVCHECK(v9x_atom_vesa_lock(0x10deu, 0x03ecu, 0x10u) ==
               V9X_ATOM_VESA_LOCK_AMD);
    ATOMVCHECK(v9x_atom_vesa_lock(0x1002u, 0x5a14u, 0x15u) ==
               V9X_ATOM_VESA_LOCK_AMD);
    /* The ends: K7 has no such bits, and Zen is not claimed. */
    ATOMVCHECK(v9x_atom_vesa_lock(0x1022u, 0u, 0x06u) == 0u);
    ATOMVCHECK(v9x_atom_vesa_lock(0x1022u, 0u, 0x0fu) ==
               V9X_ATOM_VESA_LOCK_AMD);
    ATOMVCHECK(v9x_atom_vesa_lock(0x1022u, 0u, 0x16u) ==
               V9X_ATOM_VESA_LOCK_AMD);
    ATOMVCHECK(v9x_atom_vesa_lock(0x1022u, 0u, 0x17u) == 0u);
}

/* M-P2BQPT's plan again, through the AMD lock: the MSR's low byte, 68h below
 * C8000h and 69h from there, and the read and write bits of its page. */
static void test_atom_vesa_wide_plans_for_amd(void)
{
    struct v9x_atom_vesa_patch limit;
    struct v9x_atom_vesa_patch timing;
    v9x_u8 edid[128];
    v9x_u16 code;
    char text[V9X_ATOM_VESA_TEXT_BYTES];

    make_rom_12();
    make_edid_4k(edid, dell_standard);
    ATOMVCHECK(v9x_atom_vesa_plan_wide(rom, ROM_BYTES, edid, small_modes, 1u,
                                       V9X_ATOM_VESA_LOCK_AMD, &limit,
                                       &timing, &code) ==
               V9X_ATOM_VESA_PLANNED);
    ATOMVCHECK(code == V9X_ATOM_VESA_PLANNED);
    v9x_atom_vesa_format(&limit, text);
    ATOMVCHECK(strcmp(text, "22C4 68 18 4006 8107") == 0);
    ATOMVCHECK(timing.pam_register ==
               (WIDE_ENTRY_AT(3u) < 0x8000u ? 0x68u : 0x69u));
    ATOMVCHECK(timing.pam_rw == 0x18u);
}

unsigned int v9x_run_atom_vesa_tests(void)
{
    test_atom_vesa_knows_the_processors();
    test_atom_vesa_wide_plans_for_amd();
    test_atom_vesa_wide_plans_both();
    test_atom_vesa_wide_limit_alone();
    test_atom_vesa_wide_stops_at_the_clock();
    test_atom_vesa_wide_leaves_the_rest_alone();
    test_atom_vesa_wide_refuses();
    test_atom_vesa_knows_the_bridges();
    test_atom_vesa_plans_the_largest_unusable_mode();
    test_atom_vesa_sets_the_polarity_bits();
    test_atom_vesa_reads_already();
    test_atom_vesa_needs_an_unusable_listed_mode();
    test_atom_vesa_picks_the_pam_half();
    test_atom_vesa_refuses_what_it_cannot_read();
    test_atom_vesa_formats_the_record();
    return atomv_failures;
}
