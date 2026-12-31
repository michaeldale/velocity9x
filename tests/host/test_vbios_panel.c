/*
 * The panel-mode slot patch (src\common\vbios_panel.c), over synthetic ROMs
 * laid out as TOMMOHP's GM965 BIOS is: a mode table at 268h whose entries
 * 60h-65h point at two 26-byte slots headed 1280x768 and 1280x800, both
 * holding a 1024x768 descriptor. The real image is kept outside the repo;
 * these bytes reproduce its structure, not its content.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/vbios_panel.h"

static unsigned int vbios_failures = 0u;

#define VBIOSCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++vbios_failures; \
    } \
} while (0)

#define ROM_BYTES 0xEE00u          /* 119 blocks of 512, as TOMMOHP's */
#define TABLE_AT 0x0268u
#define STANDARD_BLOCK 0x0136u
#define SLOT_768 0x129Au
#define SLOT_800 0x12B4u

/* TOMMOHP's placeholder: 1024x768 at 65 MHz, as its slots hold it. */
static const v9x_u8 placeholder[18] = {
    0x64u, 0x19u, 0x00u, 0x40u, 0x41u, 0x00u, 0x26u, 0x30u, 0x18u,
    0x88u, 0x36u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x18u
};

static v9x_u8 rom[ROM_BYTES];

static void put_word(v9x_u8 *at, v9x_u16 value)
{
    at[0] = (v9x_u8)(value & 0xffu);
    at[1] = (v9x_u8)(value >> 8);
}

static void put_entry(v9x_u16 at, v9x_u8 mode, v9x_u8 bpp, v9x_u16 block)
{
    rom[at] = mode;
    rom[at + 1u] = bpp;
    put_word(&rom[at + 2u], block);
    rom[at + 4u] = 0u;
}

static void put_slot(v9x_u16 block, v9x_u16 width, v9x_u16 height)
{
    rom[block] = 0x03u;
    rom[block + 1u] = 0xffu;
    put_word(&rom[block + 2u], width);
    put_word(&rom[block + 4u], height);
    rom[block + 6u] = 0x07u;
    rom[block + 7u] = 0x3cu;
    memcpy(&rom[block + 8u], placeholder, sizeof(placeholder));
}

/* The ROM: three standard entries, then 60h-65h on the two slots given. */
static void make_rom(v9x_u16 slot_768, v9x_u16 slot_800)
{
    v9x_u16 at = TABLE_AT;

    memset(rom, 0, sizeof(rom));
    rom[0] = 0x55u;
    rom[1] = 0xaau;
    rom[2] = (v9x_u8)(ROM_BYTES / 512u);
    put_entry(at, 0x30u, 8u, STANDARD_BLOCK); at += 5u;
    put_entry(at, 0x32u, 8u, STANDARD_BLOCK); at += 5u;
    put_entry(at, 0x34u, 8u, STANDARD_BLOCK); at += 5u;
    put_entry(at, 0x60u, 8u, slot_768); at += 5u;
    put_entry(at, 0x61u, 16u, slot_768); at += 5u;
    put_entry(at, 0x62u, 32u, slot_768); at += 5u;
    put_entry(at, 0x63u, 8u, slot_800); at += 5u;
    put_entry(at, 0x64u, 16u, slot_800); at += 5u;
    put_entry(at, 0x65u, 32u, slot_800); at += 5u;
    rom[at] = 0xffu;
    put_slot(slot_768, 1280u, 768u);
    put_slot(slot_800, 1280u, 800u);
}

/* An EDID 1.4 block whose preferred timing is the panel's: 71.11 MHz,
 * 1280 + 160, 800 + 23, as TOMMOHP's VBT DTD and pipe B read. */
static void make_edid(v9x_u8 *block, v9x_u16 width, v9x_u16 height)
{
    static const v9x_u8 header[8] = {
        0x00u, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0xffu, 0x00u
    };
    v9x_u8 *dtd = block + 54;
    unsigned int index;
    unsigned int sum = 0u;

    memset(block, 0, 128);
    memcpy(block, header, 8);
    block[18] = 1u;
    block[19] = 4u;
    put_word(dtd, 7111u);
    dtd[2] = (v9x_u8)(width & 0xffu);
    dtd[3] = 160u;
    dtd[4] = (v9x_u8)((width >> 4) & 0xf0u);
    dtd[5] = (v9x_u8)(height & 0xffu);
    dtd[6] = 23u;
    dtd[7] = (v9x_u8)((height >> 4) & 0xf0u);
    dtd[8] = 48u;
    dtd[9] = 32u;
    dtd[10] = 0x36u;
    dtd[17] = 0x18u;
    for (index = 0u; index < 127u; ++index) {
        sum += block[index];
    }
    block[127] = (v9x_u8)(0x100u - (sum & 0xffu));
}

static void test_vbios_plans_the_panel_slot(void)
{
    v9x_u8 edid[128];
    struct v9x_vbios_patch patch;

    make_rom(SLOT_768, SLOT_800);
    make_edid(edid, 1280u, 800u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.rom_offset == SLOT_800 + 8u);
    VBIOSCHECK(patch.pam_register == 0x91u);
    VBIOSCHECK(patch.pam_rw == 0x03u);
    VBIOSCHECK(patch.width == 1280u && patch.height == 800u);
    VBIOSCHECK(memcmp(patch.old_bytes, placeholder, 18) == 0);
    VBIOSCHECK(memcmp(patch.new_bytes, edid + 54, 18) == 0);

    /* Once the slot holds the panel's descriptor, there is nothing to do. */
    memcpy(&rom[SLOT_800 + 8u], edid + 54, 18);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_ALREADY);
    VBIOSCHECK(patch.rom_offset == SLOT_800 + 8u);

    /* The 1280x768 slot is the other one, never touched for an 800 panel. */
    make_rom(SLOT_768, SLOT_800);
    make_edid(edid, 1280u, 768u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.rom_offset == SLOT_768 + 8u);
}

static void test_vbios_picks_the_pam_half(void)
{
    v9x_u8 edid[128];
    struct v9x_vbios_patch patch;

    make_edid(edid, 1280u, 800u);

    /* C4000h-C7FFFh: PAM1's high half. */
    make_rom(SLOT_768, 0x4100u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.pam_register == 0x91u && patch.pam_rw == 0x30u);

    /* C8000h on: PAM2. */
    make_rom(SLOT_768, 0x8100u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.pam_register == 0x92u && patch.pam_rw == 0x03u);
    make_rom(SLOT_768, 0xC100u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.pam_register == 0x92u && patch.pam_rw == 0x30u);

    /* A descriptor across 4000h would need two halves open: refused. */
    make_rom(SLOT_768, 0x3FF0u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_SPLIT);
}

static void test_vbios_refuses_what_it_cannot_recognise(void)
{
    v9x_u8 edid[128];
    struct v9x_vbios_patch patch;

    make_edid(edid, 1280u, 800u);

    /* No usable EDID. */
    make_rom(SLOT_768, SLOT_800);
    edid[127] ^= 1u;
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_NO_EDID);
    VBIOSCHECK(patch.rom_offset == 0u);
    make_edid(edid, 1280u, 800u);

    /* Not a ROM. */
    rom[0] = 0u;
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_NOT_ROM);

    /* No table, and two tables. */
    make_rom(SLOT_768, SLOT_800);
    rom[TABLE_AT + 5u] = 0x33u;
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_NO_TABLE);
    make_rom(SLOT_768, SLOT_800);
    rom[0x2000u] = 0x30u;
    rom[0x2005u] = 0x32u;
    rom[0x200Au] = 0x34u;
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_TABLES);

    /* A table past the ROM's own length is not looked for. */
    make_rom(SLOT_768, SLOT_800);
    rom[2] = 1u;
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_NO_TABLE);

    /* A panel size no slot is headed with. */
    make_rom(SLOT_768, SLOT_800);
    make_edid(edid, 1366u, 768u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_NO_SLOT);

    /* Two distinct blocks headed the panel's size: ambiguous. */
    make_rom(SLOT_768, SLOT_800);
    make_edid(edid, 1280u, 800u);
    put_slot(SLOT_768, 1280u, 800u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_SLOTS);

    /* Below 60h are the standard modes, whatever their blocks say. */
    make_rom(SLOT_768, SLOT_800);
    put_slot(STANDARD_BLOCK, 1280u, 800u);
    put_slot(SLOT_800, 0u, 0u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_NO_SLOT);
}

/* A blank slot as the Acer 4720Z's BIOS has every one: zero but header bytes
 * 6-7 (GitHub issue 46's ROM survey). */
static void put_blank_slot(v9x_u16 block)
{
    memset(&rom[block], 0, 26);
    rom[block + 6u] = 0x07u;
    rom[block + 7u] = 0x3cu;
}

static void test_vbios_fills_a_blank_slot(void)
{
    static const v9x_u8 blank_header[8] = {
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x07u, 0x3cu
    };
    static const v9x_u8 filled_header[8] = {
        0x03u, 0xffu, 0x00u, 0x05u, 0x20u, 0x03u, 0x07u, 0x3cu
    };
    static const v9x_u8 zero[18] = { 0u };
    v9x_u8 edid[128];
    struct v9x_vbios_patch patch;

    /* The Acer's layout: both slots blank, one byte lower than TOMMOHP's. */
    make_rom(SLOT_768 - 1u, SLOT_800 - 1u);
    put_blank_slot(SLOT_768 - 1u);
    put_blank_slot(SLOT_800 - 1u);
    make_edid(edid, 1280u, 800u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_BLANK);
    /* The first blank slot in table order, modes 60h-62h. */
    VBIOSCHECK(patch.header_offset == SLOT_768 - 1u);
    VBIOSCHECK(patch.rom_offset == SLOT_768 - 1u + 8u);
    VBIOSCHECK(patch.pam_register == 0x91u && patch.pam_rw == 0x03u);
    VBIOSCHECK(patch.width == 1280u && patch.height == 800u);
    VBIOSCHECK(memcmp(patch.header_old, blank_header, 8) == 0);
    VBIOSCHECK(memcmp(patch.header_new, filled_header, 8) == 0);
    VBIOSCHECK(memcmp(patch.old_bytes, zero, 18) == 0);
    VBIOSCHECK(memcmp(patch.new_bytes, edid + 54, 18) == 0);

    /* Written as the mini-VDD writes it, the slot is headed 1280x800 and
     * holds the panel's descriptor: the ordinary path finds it. */
    memcpy(&rom[patch.header_offset], patch.header_new, 8);
    memcpy(&rom[patch.rom_offset], patch.new_bytes, 18);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_ALREADY);
    VBIOSCHECK(patch.rom_offset == SLOT_768 - 1u + 8u);

    /* A slot headed with the panel's size wins over a blank one. */
    make_rom(SLOT_768, SLOT_800);
    put_blank_slot(SLOT_768);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.rom_offset == SLOT_800 + 8u);

    /* Zero size but a descriptor present is not blank: left alone. */
    make_rom(SLOT_768, SLOT_800);
    put_slot(SLOT_768, 0u, 0u);
    put_slot(SLOT_800, 0u, 0u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_NO_SLOT);

    /* Header bytes 0-1 set but no size: not blank either. */
    make_rom(SLOT_768, SLOT_800);
    put_blank_slot(SLOT_768);
    put_blank_slot(SLOT_800);
    rom[SLOT_768] = 0x03u;
    rom[SLOT_800 + 1u] = 0xffu;
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_NO_SLOT);

    /* The whole block must sit in one PAM half: header in one, descriptor
     * in the next is refused. */
    make_rom(0x3FF6u, SLOT_800);
    put_blank_slot(0x3FF6u);
    put_blank_slot(SLOT_800);
    rom[SLOT_800 + 2u] = 0x01u;      /* not blank, not 1280x800 */
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_SPLIT);
}

/* The 945GSE's layout (the netbook's build 1585, 2026-12-12): the first slot
 * holds the panel's descriptor under a header that names no size and starts
 * 01 0D; the slots after it are blank. A 1280x800 panel (GitHub issue 49)
 * takes the first blank slot, modes 63h-65h; the first is left alone. */
static void test_vbios_fills_after_a_sizeless_slot(void)
{
    v9x_u8 edid[128];
    struct v9x_vbios_patch patch;

    make_rom(0x126Eu, 0x1288u);
    put_slot(0x126Eu, 0u, 0u);
    rom[0x126Eu] = 0x01u;
    rom[0x126Fu] = 0x0du;
    put_blank_slot(0x1288u);
    make_edid(edid, 1280u, 800u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_BLANK);
    VBIOSCHECK(patch.header_offset == 0x1288u);
    VBIOSCHECK(patch.rom_offset == 0x1290u);
    VBIOSCHECK(patch.pam_register == 0x91u && patch.pam_rw == 0x03u);
}

/* Pineview's layout (an Acer NAV50's build 1818, 2026-08-28): the first slot
 * is blank too, at 1252h, so a 1024x600 panel (GitHub issue 73) takes modes
 * 60h-62h. The Lenovo of the same chip has that slot filled by its maker. */
static void test_vbios_fills_the_pineview_slot(void)
{
    static const v9x_u8 filled_header[8] = {
        0x03u, 0xffu, 0x00u, 0x04u, 0x58u, 0x02u, 0x07u, 0x3cu
    };
    v9x_u8 edid[128];
    struct v9x_vbios_patch patch;

    make_rom(0x1252u, 0x126Cu);
    put_blank_slot(0x1252u);
    put_blank_slot(0x126Cu);
    make_edid(edid, 1024u, 600u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_BLANK);
    VBIOSCHECK(patch.header_offset == 0x1252u);
    VBIOSCHECK(patch.rom_offset == 0x125Au);
    VBIOSCHECK(patch.pam_register == 0x91u && patch.pam_rw == 0x03u);
    VBIOSCHECK(memcmp(patch.header_new, filled_header, 8) == 0);
    VBIOSCHECK(memcmp(patch.new_bytes, edid + 54, 18) == 0);
}

/*
 * A VBT as GitHub issue 59's BIOS lays it out: $VBT at AE0h, the data block
 * 30h on, then blocks 254, 40, 41 and 42. Types 0 to 2 have a descriptor
 * each, 64 bytes apart; only the one `type` names is the panel's.
 */
#define VBT_AT 0x0AE0u
#define BDB_AT 0x0B10u
#define LFP_AT (BDB_AT + 0x0400u)

/* Entry 0 of that BIOS: 71.11 MHz, 1280 + 160, 768 + 55. */
static const v9x_u8 panel_768[18] = {
    0xc7u, 0x1bu, 0x00u, 0xa0u, 0x50u, 0x00u, 0x37u, 0x30u, 0x40u,
    0x80u, 0x37u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x1cu
};

static void put_vbt(v9x_u8 type)
{
    v9x_u16 at = BDB_AT + 22u;
    v9x_u16 index;

    memcpy(&rom[VBT_AT], "$VBT CALISTOGA      ", 20);
    put_word(&rom[VBT_AT + 28u], BDB_AT - VBT_AT);
    memcpy(&rom[BDB_AT], "BIOS_DATA_BLOCK ", 16);
    put_word(&rom[BDB_AT + 18u], 22u);
    rom[at] = 254u;
    put_word(&rom[at + 1u], 10u);
    at += 13u;
    rom[at] = 40u;
    put_word(&rom[at + 1u], 14u);
    rom[at + 3u] = type;
    at += 17u;
    rom[at] = 41u;
    put_word(&rom[at + 1u], 145u);
    rom[at + 3u] = 3u;
    for (index = 0u; index < 3u; ++index) {
        put_word(&rom[at + 4u + index * 9u + 3u],
                 (v9x_u16)(LFP_AT - BDB_AT + 3u + index * 64u + 46u));
        rom[at + 4u + index * 9u + 5u] = 18u;
    }
    at += 148u;
    /* An unread block up to 42. */
    rom[at] = 254u;
    put_word(&rom[at + 1u], (v9x_u16)(LFP_AT - at - 3u));
    rom[LFP_AT] = 42u;
    put_word(&rom[LFP_AT + 1u], 192u);
    put_word(&rom[BDB_AT + 20u], (v9x_u16)(LFP_AT + 195u - BDB_AT));
    memcpy(&rom[LFP_AT + 3u + 46u], panel_768, 18);
    memcpy(&rom[LFP_AT + 3u + 64u + 46u], placeholder, 18);
}

#define TYPE_AT (BDB_AT + 22u + 13u + 3u)
#define POINTER_AT (BDB_AT + 22u + 13u + 17u + 4u + 3u)

static v9x_u16 plan_vbt(struct v9x_vbios_patch *patch)
{
    return v9x_vbios_panel_plan_vbt(rom, ROM_BYTES, patch);
}

static void test_vbios_takes_the_timing_from_the_vbt(void)
{
    struct v9x_vbios_patch patch;

    /* Blank slots, no EDID: the first is filled with the panel's entry. */
    make_rom(SLOT_768, SLOT_800);
    put_blank_slot(SLOT_768);
    put_blank_slot(SLOT_800);
    put_vbt(0u);
    VBIOSCHECK(plan_vbt(&patch) == V9X_VBIOS_PANEL_BLANK);
    VBIOSCHECK(patch.rom_offset == SLOT_768 + 8u);
    VBIOSCHECK(patch.width == 1280u && patch.height == 768u);
    VBIOSCHECK(memcmp(patch.new_bytes, panel_768, 18) == 0);
    VBIOSCHECK(patch.header_new[2] == 0x00u && patch.header_new[3] == 0x05u);
    VBIOSCHECK(patch.header_new[4] == 0x00u && patch.header_new[5] == 0x03u);

    /* Written, it reads as done. */
    memcpy(&rom[SLOT_768], patch.header_new, 8);
    memcpy(&rom[SLOT_768 + 8u], patch.new_bytes, 18);
    VBIOSCHECK(plan_vbt(&patch) == V9X_VBIOS_PANEL_ALREADY);

    /* The panel type picks the entry. */
    rom[TYPE_AT] = 1u;
    VBIOSCHECK(plan_vbt(&patch) == V9X_VBIOS_PANEL_BLANK);
    VBIOSCHECK(patch.width == 1024u && patch.height == 768u);
}

/*
 * A Samsung N150's BIOS (01KE, 2026-12-31): Pineview's layout with the first
 * slot headed 1024x600 but holding the 1024x768 placeholder, and header byte
 * 1 naming output 01h only. The built-in panel is output 08h, so the BIOS
 * hides the slot whatever its timing. The VBT's panel type is 2.
 */
static void make_n150(v9x_u8 *edid)
{
    make_rom(0x1252u, 0x126Cu);
    put_slot(0x1252u, 1024u, 600u);
    rom[0x1253u] = 0x01u;
    rom[0x1258u] = 0x06u;
    put_blank_slot(0x126Cu);
    put_vbt(2u);
    memcpy(&rom[LFP_AT + 3u + 2u * 64u + 46u], panel_768, 18);
    make_edid(edid, 1024u, 600u);
}

static void test_vbios_opens_a_slot_to_the_panel(void)
{
    static const v9x_u8 old_header[8] = {
        0x03u, 0x01u, 0x00u, 0x04u, 0x58u, 0x02u, 0x06u, 0x3cu
    };
    static const v9x_u8 new_header[8] = {
        0x03u, 0x09u, 0x00u, 0x04u, 0x58u, 0x02u, 0x06u, 0x3cu
    };
    v9x_u8 edid[128];
    struct v9x_vbios_patch patch;

    make_n150(edid);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.rom_offset == 0x125Au);
    VBIOSCHECK(memcmp(patch.old_bytes, placeholder, 18) == 0);
    VBIOSCHECK(memcmp(patch.new_bytes, edid + 54, 18) == 0);
    VBIOSCHECK(patch.header_offset == 0x1252u);
    VBIOSCHECK(memcmp(patch.header_old, old_header, 8) == 0);
    VBIOSCHECK(memcmp(patch.header_new, new_header, 8) == 0);

    /* The timing in place, as 1.14.0 leaves it: the header still is to do. */
    memcpy(&rom[patch.rom_offset], patch.new_bytes, 18);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.header_offset == 0x1252u);
    VBIOSCHECK(memcmp(patch.old_bytes, patch.new_bytes, 18) == 0);

    /* Both written: done, and no header to record. */
    memcpy(&rom[patch.header_offset], patch.header_new, 8);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_ALREADY);
    VBIOSCHECK(patch.header_offset == 0u);

    /* With no EDID, the VBT's timing takes the same route. */
    make_n150(edid);
    put_word(&rom[0x1254u], 1280u);
    put_word(&rom[0x1256u], 768u);
    VBIOSCHECK(plan_vbt(&patch) == V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.header_offset == 0x1252u);
    VBIOSCHECK(patch.header_new[1] == 0x09u);
}

static void test_vbios_leaves_an_open_slot_header(void)
{
    v9x_u8 edid[128];
    struct v9x_vbios_patch patch;

    /* 08h as a Lenovo's filled slot has it, and FFh as TOMMOHP's: only the
     * timing is planned. */
    make_n150(edid);
    rom[0x1253u] = 0x08u;
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.header_offset == 0u);
    rom[0x1253u] = 0xffu;
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.header_offset == 0u);
    memcpy(&rom[0x125Au], edid + 54, 18);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_ALREADY);
    VBIOSCHECK(patch.header_offset == 0u);

    /* No VBT that describes a panel: the header stays as it is. */
    make_n150(edid);
    rom[BDB_AT] = 'X';
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.header_offset == 0u);

    /* A header in another PAM half than its timing: left alone too. */
    make_n150(edid);
    make_rom(0x3FF8u, 0x126Cu);
    put_slot(0x3FF8u, 1024u, 600u);
    rom[0x3FF9u] = 0x01u;
    put_vbt(0u);
    VBIOSCHECK(v9x_vbios_panel_plan(rom, ROM_BYTES, edid, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.rom_offset == 0x4000u && patch.header_offset == 0u);

    /* The plans for other chips do not look at the byte. */
    make_n150(edid);
    VBIOSCHECK(v9x_vbios_native_plan(rom, ROM_BYTES, edid, 0u, &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.header_offset == 0u);
}

static void check_no_vbt(int line)
{
    struct v9x_vbios_patch patch;

    if (plan_vbt(&patch) != V9X_VBIOS_PANEL_NO_VBT || patch.width != 0u) {
        printf("FAIL %s:%d: a bad VBT was used\n", __FILE__, line);
        ++vbios_failures;
    }
}

static void fresh_vbt(void)
{
    make_rom(SLOT_768, SLOT_800);
    put_vbt(0u);
}

static void test_vbios_refuses_a_bad_vbt(void)
{
    struct v9x_vbios_patch patch;

    make_rom(SLOT_768, SLOT_800);
    check_no_vbt(__LINE__);                     /* none at all */
    fresh_vbt();
    VBIOSCHECK(plan_vbt(&patch) == V9X_VBIOS_PANEL_PLANNED);
    rom[BDB_AT] = 'X';                          /* not a data block */
    check_no_vbt(__LINE__);
    fresh_vbt();
    put_word(&rom[VBT_AT + 30u], 1u);           /* offset past 64 KiB */
    check_no_vbt(__LINE__);
    fresh_vbt();
    put_word(&rom[VBT_AT + 28u], 0xfff0u);      /* past the ROM */
    check_no_vbt(__LINE__);
    fresh_vbt();
    put_word(&rom[BDB_AT + 20u], 0xffffu);      /* ends past the ROM */
    check_no_vbt(__LINE__);
    fresh_vbt();
    put_word(&rom[BDB_AT + 20u], 60u);          /* ends before block 41 */
    check_no_vbt(__LINE__);
    fresh_vbt();
    put_word(&rom[BDB_AT + 23u], 0xfffeu);      /* a block past the end */
    check_no_vbt(__LINE__);
    fresh_vbt();
    rom[TYPE_AT] = 16u;                         /* no such type */
    check_no_vbt(__LINE__);
    fresh_vbt();
    rom[TYPE_AT] = 2u;                          /* a type with zeros */
    check_no_vbt(__LINE__);
    fresh_vbt();
    rom[POINTER_AT + 2u] = 10u;                 /* not a descriptor */
    check_no_vbt(__LINE__);
    fresh_vbt();
    put_word(&rom[POINTER_AT], 0x10u);          /* outside block 42 */
    check_no_vbt(__LINE__);
    fresh_vbt();
    put_word(&rom[POINTER_AT], (v9x_u16)(LFP_AT - BDB_AT + 190u));
    check_no_vbt(__LINE__);                     /* runs off its end */
    fresh_vbt();
    rom[LFP_AT + 3u + 46u + 17u] = 0x9cu;       /* interlaced */
    check_no_vbt(__LINE__);
    rom[0] = 0u;
    VBIOSCHECK(plan_vbt(&patch) == V9X_VBIOS_PANEL_NOT_ROM);
}

/* A 2560x1440 monitor's preferred timing, 241.50 MHz, as the Ironlake's BIOS
 * holds it (docs\probe\w9qi2f4f-ironlake-audit-2026-10-22\VIDEOROM.BIN). */
static const v9x_u8 timing_1440p[18] = {
    0x56u, 0x5eu, 0x00u, 0xa0u, 0xa0u, 0xa0u, 0x29u, 0x50u, 0x30u,
    0x20u, 0x35u, 0x00u, 0xbbu, 0x89u, 0x21u, 0x00u, 0x00u, 0x1au
};
static const v9x_u8 timing_1080p[18] = {
    0x02u, 0x3au, 0x80u, 0x18u, 0x71u, 0x38u, 0x2du, 0x40u, 0x58u,
    0x2cu, 0x45u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x1eu
};
static const v9x_u8 timing_900[18] = {
    0x9au, 0x29u, 0xa0u, 0xd0u, 0x51u, 0x84u, 0x22u, 0x30u, 0x50u,
    0x98u, 0x36u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x1cu
};

#define EDID_COPY 0x7AEBu

static void seal(v9x_u8 *block)
{
    unsigned int index;
    unsigned int sum = 0u;

    for (index = 0u; index < 127u; ++index) {
        sum += block[index];
    }
    block[127] = (v9x_u8)(0x100u - (sum & 0xffu));
}

static void make_1440p(v9x_u8 *edid, v9x_u8 *ext)
{
    make_edid(edid, 2560u, 1440u);
    memcpy(edid + 54, timing_1440p, 18);
    seal(edid);
    /* A CTA block with an audio block, then VICs 4 and 16 (native). */
    memset(ext, 0, 128);
    ext[0] = 2u;
    ext[1] = 3u;
    ext[2] = 11u;
    ext[4] = 0x23u;
    ext[8] = 0x42u;
    ext[9] = 4u;
    ext[10] = 0x90u;
    seal(ext);
    make_rom(SLOT_768, SLOT_800);
    memcpy(&rom[EDID_COPY], timing_1440p, 18);
}

static void test_vbios_replaces_a_timing_past_the_link(void)
{
    v9x_u8 edid[128];
    v9x_u8 ext[128];
    struct v9x_vbios_patch patch;

    make_1440p(edid, ext);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.rom_offset == EDID_COPY);
    VBIOSCHECK(patch.pam_register == 0x81u && patch.pam_rw == 0x30u);
    VBIOSCHECK(patch.width == 1920u && patch.height == 1080u);
    VBIOSCHECK(memcmp(patch.old_bytes, timing_1440p, 18) == 0);
    VBIOSCHECK(memcmp(patch.new_bytes, timing_1080p, 18) == 0);

    /* The next boot finds the replacement in the copy's place. */
    memcpy(&rom[EDID_COPY], timing_1080p, 18);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext,
                                   V9X_VBIOS_LISTED_RULED, &patch) ==
               V9X_VBIOS_PANEL_ALREADY);

    /* No extension: a standard timing, the largest of those declared. */
    make_1440p(edid, ext);
    edid[38] = 0x95u; edid[39] = 0x00u;
    edid[40] = 0xb3u; edid[41] = 0x00u;
    seal(edid);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, 0, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.width == 1680u && patch.height == 1050u);

    /* The monitor's own second descriptor, and a 1080p30 one passed over. */
    make_1440p(edid, ext);
    memcpy(edid + 72, timing_900, 18);
    memcpy(edid + 90, timing_1080p, 18);
    put_word(edid + 90, 7425u);
    seal(edid);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, 0, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_PLANNED);
    VBIOSCHECK(patch.width == 1440u && patch.height == 900u);
}

/* Roman's HD 4000 and 4K monitor, 2026-12-28: a BIOS that already offers
 * sizes past 1024x768 keeps its own timing. */
static void test_vbios_leaves_a_list_with_larger_sizes(void)
{
    v9x_u8 edid[128];
    v9x_u8 ext[128];
    struct v9x_vbios_patch patch;

    make_1440p(edid, ext);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext,
                                   V9X_VBIOS_LISTED_LARGER, &patch) ==
               V9X_VBIOS_PANEL_IN_LIMIT);
    VBIOSCHECK(patch.width == 0u);
    /* Whatever an earlier record was planned under. */
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext,
                                   V9X_VBIOS_LISTED_LARGER |
                                   V9X_VBIOS_LISTED_RULED, &patch) ==
               V9X_VBIOS_PANEL_IN_LIMIT);

    /* Replaced at this start by an older driver: its list cannot be told
     * from the replacement's, so the record goes and the next start tells. */
    memcpy(&rom[EDID_COPY], timing_1080p, 18);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext,
                                   V9X_VBIOS_LISTED_LARGER, &patch) ==
               V9X_VBIOS_PANEL_RECHECK);
    VBIOSCHECK(patch.width == 0u);
    /* Planned under the rule: the larger sizes are its own work. */
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext,
                                   V9X_VBIOS_LISTED_LARGER |
                                   V9X_VBIOS_LISTED_RULED, &patch) ==
               V9X_VBIOS_PANEL_ALREADY);
    VBIOSCHECK(patch.width == 1920u && patch.height == 1080u);
}

static void test_vbios_edid_refusals(void)
{
    v9x_u8 edid[128];
    v9x_u8 ext[128];
    struct v9x_vbios_patch patch;

    /* A monitor the BIOS can drive as it is: listed at its own size, as
     * HDMI allows, or within the limit. */
    make_1440p(edid, ext);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext,
                                   V9X_VBIOS_LISTED_NATIVE, &patch) ==
               V9X_VBIOS_PANEL_IN_LIMIT);
    VBIOSCHECK(patch.width == 0u);
    make_1440p(edid, ext);
    memcpy(edid + 54, timing_1080p, 18);
    seal(edid);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_IN_LIMIT);
    /* Nothing else declared, and an extension that does not add up. */
    make_1440p(edid, ext);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, 0, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_NO_OTHER);
    ext[127] ^= 1u;
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_NO_OTHER);
    /* A data block that runs past the detailed timings' offset. */
    make_1440p(edid, ext);
    ext[8] = 0x5fu;
    seal(ext);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_NO_OTHER);
    /* No copy, two copies, and one across a PAM half. */
    make_1440p(edid, ext);
    memset(&rom[EDID_COPY], 0, 18);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_NO_COPY);
    VBIOSCHECK(patch.width == 0u);
    make_1440p(edid, ext);
    memcpy(&rom[0x6000u], timing_1440p, 18);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_COPIES);
    make_1440p(edid, ext);
    memset(&rom[EDID_COPY], 0, 18);
    memcpy(&rom[0x7ff8u], timing_1440p, 18);
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_SPLIT);
    /* Not an EDID, not a ROM. */
    make_1440p(edid, ext);
    rom[0] = 0u;
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_NOT_ROM);
    edid[127] ^= 1u;
    VBIOSCHECK(v9x_vbios_edid_plan(rom, ROM_BYTES, edid, ext, V9X_FALSE,
                                   &patch) ==
               V9X_VBIOS_PANEL_NO_EDID);
}

/* The HD 4600's slots: the first headed 848x480, the rest blank. */
static void test_vbios_adds_a_1440x900_slot(void)
{
    struct v9x_vbios_patch patch;
    char text[8];

    make_rom(0x1246u, 0x1260u);
    put_slot(0x1246u, 848u, 480u);
    put_blank_slot(0x1260u);
    VBIOSCHECK(v9x_vbios_extra_plan(rom, ROM_BYTES, &patch) ==
               V9X_VBIOS_PANEL_BLANK);
    VBIOSCHECK(patch.header_offset == 0x1260u);
    VBIOSCHECK(patch.rom_offset == 0x1268u);
    VBIOSCHECK(patch.pam_register == 0x81u && patch.pam_rw == 0x03u);
    VBIOSCHECK(patch.mode == 0x63u);
    VBIOSCHECK(memcmp(patch.new_bytes, timing_900, 18) == 0);

    memcpy(&rom[0x1260u], patch.header_new, 8);
    memcpy(&rom[0x1268u], patch.new_bytes, 18);
    VBIOSCHECK(v9x_vbios_extra_plan(rom, ROM_BYTES, &patch) ==
               V9X_VBIOS_PANEL_ALREADY);
    VBIOSCHECK(patch.mode == 0x63u);
    v9x_vbios_format_mode(&patch, text);
    VBIOSCHECK(strcmp(text, "0163") == 0);
}

/*
 * Sandy Bridge (GitHub issue 96): the screen's own size into a blank slot,
 * through the PAM registers at 81h, only when the BIOS offers it nowhere.
 */
static void test_vbios_native_slot_on_sandy_bridge(void)
{
    v9x_u8 edid[128];
    struct v9x_vbios_patch patch;
    char text[V9X_VBIOS_HEADER_TEXT_BYTES];

    make_rom(SLOT_768 - 1u, SLOT_800 - 1u);
    put_blank_slot(SLOT_768 - 1u);
    put_blank_slot(SLOT_800 - 1u);
    make_edid(edid, 1366u, 768u);

    VBIOSCHECK(v9x_vbios_native_plan(rom, ROM_BYTES, edid, 0u, &patch) ==
               V9X_VBIOS_PANEL_BLANK);
    VBIOSCHECK(patch.width == 1366u && patch.height == 768u);
    VBIOSCHECK(patch.header_offset == SLOT_768 - 1u);
    VBIOSCHECK(patch.pam_register == 0x81u && patch.pam_rw == 0x03u);
    VBIOSCHECK(patch.header_new[2] == 0x56u && patch.header_new[3] == 0x05u);
    VBIOSCHECK(memcmp(patch.new_bytes, &edid[54], 18) == 0);
    VBIOSCHECK(patch.mode >= 0x60u);
    v9x_vbios_format_mode(&patch, text);
    VBIOSCHECK(text[0] == '0' && text[1] == '1');

    /* The BIOS offers the size by itself, as the Acer's does. */
    VBIOSCHECK(v9x_vbios_native_plan(rom, ROM_BYTES, edid,
                                     V9X_VBIOS_LISTED_NATIVE, &patch) ==
               V9X_VBIOS_PANEL_IN_LIMIT);
    VBIOSCHECK(patch.width == 0u);

    /* Written: the slot is what offers the size, and the records stay. */
    VBIOSCHECK(v9x_vbios_native_plan(rom, ROM_BYTES, edid, 0u, &patch) ==
               V9X_VBIOS_PANEL_BLANK);
    memcpy(&rom[patch.header_offset], patch.header_new, 8);
    memcpy(&rom[patch.rom_offset], patch.new_bytes, 18);
    VBIOSCHECK(v9x_vbios_native_plan(rom, ROM_BYTES, edid,
                                     V9X_VBIOS_LISTED_NATIVE, &patch) ==
               V9X_VBIOS_PANEL_ALREADY);

    /* A timing past a single link's: 241.50 MHz, a 2560x1440 monitor's. */
    make_rom(SLOT_768 - 1u, SLOT_800 - 1u);
    put_blank_slot(SLOT_768 - 1u);
    put_blank_slot(SLOT_800 - 1u);
    make_edid(edid, 1366u, 768u);
    edid[54] = 0x56u;
    edid[55] = 0x5eu;
    edid[127] = 0u;
    {
        unsigned int index;
        v9x_u8 sum = 0u;

        for (index = 0u; index < 127u; ++index) {
            sum = (v9x_u8)(sum + edid[index]);
        }
        edid[127] = (v9x_u8)(0x100u - sum);
    }
    VBIOSCHECK(v9x_vbios_native_plan(rom, ROM_BYTES, edid, 0u, &patch) ==
               V9X_VBIOS_PANEL_NO_OTHER);

    /* No EDID, and a BIOS without the table: nothing. */
    make_edid(edid, 1366u, 768u);
    edid[0] = 0x12u;
    VBIOSCHECK(v9x_vbios_native_plan(rom, ROM_BYTES, edid, 0u, &patch) ==
               V9X_VBIOS_PANEL_NO_EDID);
    make_edid(edid, 1366u, 768u);
    memset(rom, 0, ROM_BYTES);
    VBIOSCHECK(v9x_vbios_native_plan(rom, ROM_BYTES, edid, 0u, &patch) ==
               V9X_VBIOS_PANEL_NOT_ROM);
}

static void test_vbios_formats_the_header_record(void)
{
    struct v9x_vbios_patch patch;
    char text[V9X_VBIOS_HEADER_TEXT_BYTES];
    unsigned int index;

    memset(&patch, 0, sizeof(patch));
    patch.header_offset = 0x1299u;
    patch.pam_register = 0x91u;
    patch.pam_rw = 0x03u;
    for (index = 0u; index < 8u; ++index) {
        patch.header_old[index] = (v9x_u8)index;
        patch.header_new[index] = (v9x_u8)(0xA0u + index);
    }
    v9x_vbios_panel_format_header(&patch, text);
    VBIOSCHECK(strlen(text) == V9X_VBIOS_HEADER_TEXT_BYTES - 1u);
    VBIOSCHECK(strcmp(text,
                      "1299 91 03 0001020304050607 A0A1A2A3A4A5A6A7") == 0);
}

static void test_vbios_formats_the_record(void)
{
    struct v9x_vbios_patch patch;
    char text[V9X_VBIOS_PATCH_TEXT_BYTES];
    unsigned int index;

    memset(&patch, 0, sizeof(patch));
    patch.rom_offset = 0x12BCu;
    patch.pam_register = 0x91u;
    patch.pam_rw = 0x03u;
    for (index = 0u; index < 18u; ++index) {
        patch.old_bytes[index] = (v9x_u8)index;
        patch.new_bytes[index] = (v9x_u8)(0xF0u + index);
    }
    v9x_vbios_panel_format(&patch, text);
    VBIOSCHECK(strlen(text) == V9X_VBIOS_PATCH_TEXT_BYTES - 1u);
    VBIOSCHECK(strncmp(text, "12BC 91 03 000102", 17) == 0);
    /* The old descriptor ends at 46, the new one starts at 48. */
    VBIOSCHECK(strncmp(text + 45, "11 F0F1", 7) == 0);
    VBIOSCHECK(strcmp(text + 80, "0001") == 0);
}

unsigned int v9x_run_vbios_panel_tests(void)
{
    test_vbios_plans_the_panel_slot();
    test_vbios_picks_the_pam_half();
    test_vbios_refuses_what_it_cannot_recognise();
    test_vbios_formats_the_record();
    test_vbios_fills_a_blank_slot();
    test_vbios_fills_after_a_sizeless_slot();
    test_vbios_fills_the_pineview_slot();
    test_vbios_takes_the_timing_from_the_vbt();
    test_vbios_opens_a_slot_to_the_panel();
    test_vbios_leaves_an_open_slot_header();
    test_vbios_refuses_a_bad_vbt();
    test_vbios_replaces_a_timing_past_the_link();
    test_vbios_leaves_a_list_with_larger_sizes();
    test_vbios_edid_refusals();
    test_vbios_adds_a_1440x900_slot();
    test_vbios_native_slot_on_sandy_bridge();
    test_vbios_formats_the_header_record();
    return vbios_failures;
}
