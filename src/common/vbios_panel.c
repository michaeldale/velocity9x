/*
 * The panel-mode slot patch for Intel video BIOSes. Policy only: see
 * include\velocity9x\vbios_panel.h for the split and for the table layout.
 */
#include "velocity9x/vbios_panel.h"
#include "velocity9x/edid.h"

/* An option ROM's signature and its length byte, in 512-byte units. */
#define V9X_VBIOS_SIGNATURE_0 ((v9x_u8)0x55u)
#define V9X_VBIOS_SIGNATURE_1 ((v9x_u8)0xAAu)
#define V9X_VBIOS_LENGTH_BYTE ((v9x_u16)2u)

/* The first detailed timing descriptor of an EDID base block. */
#define V9X_VBIOS_EDID_DTD ((v9x_u16)54u)

/* The three mode numbers 915resolution recognises the table by. */
#define V9X_VBIOS_TABLE_MODE_0 ((v9x_u8)0x30u)
#define V9X_VBIOS_TABLE_MODE_1 ((v9x_u8)0x32u)
#define V9X_VBIOS_TABLE_MODE_2 ((v9x_u8)0x34u)

/* The VBT's and the BIOS_DATA_BLOCK's headers (vbios_panel.h). */
#define V9X_VBIOS_VBT_BDB_OFFSET ((v9x_u16)28u)
#define V9X_VBIOS_VBT_BYTES      ((v9x_u16)32u)
#define V9X_VBIOS_BDB_HEADER     ((v9x_u16)18u)
#define V9X_VBIOS_BDB_SIZE       ((v9x_u16)20u)
#define V9X_VBIOS_BDB_BYTES      ((v9x_u16)22u)
#define V9X_VBIOS_BLOCK_BYTES    ((v9x_u16)3u)
/* Block 41: a count byte, then 9 bytes a type, the timing's pointer third. */
#define V9X_VBIOS_POINTER_BYTES  ((v9x_u16)9u)
#define V9X_VBIOS_POINTER_DTD    ((v9x_u16)4u)

/* Offsets within a panel slot's header. */
#define V9X_VBIOS_SLOT_WIDTH ((v9x_u16)2u)
#define V9X_VBIOS_SLOT_HEIGHT ((v9x_u16)4u)

/* Standard timings and CTA codes this can stand in for, as VESA DMT 1.0 and
 * CTA-861 (VIC 16) time them, largest first. standard is the EDID standard
 * timing's two bytes, 60 Hz. */
struct v9x_vbios_known {
    v9x_u16 width;
    v9x_u16 height;
    v9x_u8 standard[2];
    v9x_u8 timing[18];
};

#define V9X_VBIOS_KNOWN_COUNT ((v9x_u16)4u)
#define V9X_VBIOS_KNOWN_1080P ((v9x_u16)0u)
#define V9X_VBIOS_KNOWN_EXTRA ((v9x_u16)3u)     /* 1440x900 */

static const struct v9x_vbios_known v9x_vbios_known[4] = {
    /* 148.50 MHz, 2200 x 1125, +/+ */
    { 1920u, 1080u, { 0xD1u, 0xC0u },
      { 0x02u, 0x3Au, 0x80u, 0x18u, 0x71u, 0x38u, 0x2Du, 0x40u, 0x58u,
        0x2Cu, 0x45u, 0u, 0u, 0u, 0u, 0u, 0u, 0x1Eu } },
    /* 146.25 MHz, 2240 x 1089, -/+ */
    { 1680u, 1050u, { 0xB3u, 0x00u },
      { 0x21u, 0x39u, 0x90u, 0x30u, 0x62u, 0x1Au, 0x27u, 0x40u, 0x68u,
        0xB0u, 0x36u, 0u, 0u, 0u, 0u, 0u, 0u, 0x1Cu } },
    /* 108.00 MHz, 1800 x 1000, reduced blanking, +/+ */
    { 1600u, 900u, { 0xA9u, 0xC0u },
      { 0x30u, 0x2Au, 0x40u, 0xC8u, 0x60u, 0x84u, 0x64u, 0x30u, 0x18u,
        0x50u, 0x13u, 0u, 0u, 0u, 0u, 0u, 0u, 0x1Eu } },
    /* 106.50 MHz, 1904 x 934, -/+ */
    { 1440u, 900u, { 0x95u, 0x00u },
      { 0x9Au, 0x29u, 0xA0u, 0xD0u, 0x51u, 0x84u, 0x22u, 0x30u, 0x50u,
        0x98u, 0x36u, 0u, 0u, 0u, 0u, 0u, 0u, 0x1Cu } }
};

/* EDID 1.3 table 3.18: eight standard timings of two bytes. */
#define V9X_VBIOS_EDID_STANDARD ((v9x_u16)38u)
#define V9X_VBIOS_STANDARD_COUNT ((v9x_u16)8u)
/* CTA-861 extension: tag, revision, offset of the detailed timings, flags,
 * then data blocks of a tag-and-length byte. A video block holds VICs. */
#define V9X_VBIOS_CTA_TAG        ((v9x_u8)2u)
#define V9X_VBIOS_CTA_DATA       ((v9x_u16)4u)
#define V9X_VBIOS_CTA_VIDEO      ((v9x_u8)0x40u)
#define V9X_VBIOS_CTA_VIC_1080P  ((v9x_u8)16u)
#define V9X_VBIOS_EDID_CHECKSUM  ((v9x_u16)127u)

static v9x_u16 v9x_vbios_word(const v9x_u8 *at)
{
    return (v9x_u16)((v9x_u16)at[0] | ((v9x_u16)at[1] << 8));
}

static void v9x_vbios_zero(struct v9x_vbios_patch *patch)
{
    v9x_u8 *at = (v9x_u8 *)patch;
    v9x_u16 index;

    for (index = 0u; index < (v9x_u16)sizeof(*patch); ++index) {
        at[index] = 0u;
    }
}

/*
 * Where the table starts, or 0: the only offset in the ROM where entries
 * numbered 30h, 32h and 34h follow at the entry stride. 0 is not a valid
 * answer anyway, being the 55AAh signature. A second match is reported in
 * *count, and the caller refuses: patching the wrong table is worse than
 * patching none.
 */
static v9x_u16 v9x_vbios_find_table(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                    v9x_u16 *count)
{
    v9x_u16 at;
    v9x_u16 found = 0u;
    v9x_u16 span = (v9x_u16)(V9X_VBIOS_MODE_ENTRY_BYTES * 2u + 1u);

    *count = 0u;
    if (rom_bytes <= span) {
        return 0u;
    }
    for (at = 0u; at < (v9x_u16)(rom_bytes - span); ++at) {
        if (rom[at] == V9X_VBIOS_TABLE_MODE_0 &&
            rom[at + V9X_VBIOS_MODE_ENTRY_BYTES] == V9X_VBIOS_TABLE_MODE_1 &&
            rom[at + V9X_VBIOS_MODE_ENTRY_BYTES * 2u] ==
                V9X_VBIOS_TABLE_MODE_2) {
            if (*count == 0u) {
                found = at;
            }
            ++*count;
        }
    }
    return found;
}

/*
 * The one block among the table's panel slots headed width x height, or 0
 * (*count says whether there were none or several). Several entries share a
 * block - one each for 8, 16 and 32 bpp - so only distinct blocks count.
 */
static v9x_u16 v9x_vbios_find_slot(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                   v9x_u16 table, v9x_u16 width,
                                   v9x_u16 height, v9x_u16 *count)
{
    v9x_u16 entry;
    v9x_u16 found = 0u;

    *count = 0u;
    for (entry = 0u; entry < V9X_VBIOS_MODE_TABLE_MAX; ++entry) {
        v9x_u16 at = (v9x_u16)(table + entry * V9X_VBIOS_MODE_ENTRY_BYTES);
        v9x_u16 block;

        if ((v9x_u32)at + V9X_VBIOS_MODE_ENTRY_BYTES > (v9x_u32)rom_bytes ||
            rom[at] == V9X_VBIOS_MODE_END) {
            break;
        }
        if (rom[at] < V9X_VBIOS_PANEL_MODE_FIRST) {
            continue;
        }
        block = v9x_vbios_word(&rom[at + 2u]);
        if (block == 0u ||
            (v9x_u32)block + V9X_VBIOS_PANEL_BLOCK_BYTES > (v9x_u32)rom_bytes) {
            continue;
        }
        if (v9x_vbios_word(&rom[block + V9X_VBIOS_SLOT_WIDTH]) != width ||
            v9x_vbios_word(&rom[block + V9X_VBIOS_SLOT_HEIGHT]) != height) {
            continue;
        }
        if (block == found) {
            continue;
        }
        found = block;
        ++*count;
    }
    return *count == 1u ? found : 0u;
}

/*
 * The first panel slot in table order that is blank: header bytes 0-5 and
 * the descriptor all zero (bytes 6-7 are left as the BIOS has them, 073Ch
 * on both GM965 images read). 0 if there is none. Unlike a slot headed with
 * the panel's size, more than one is expected - the Acer's BIOS has six - and
 * any is free to take, so the first is.
 */
static v9x_u16 v9x_vbios_find_blank(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                    v9x_u16 table)
{
    v9x_u16 entry;

    for (entry = 0u; entry < V9X_VBIOS_MODE_TABLE_MAX; ++entry) {
        v9x_u16 at = (v9x_u16)(table + entry * V9X_VBIOS_MODE_ENTRY_BYTES);
        v9x_u16 block;
        v9x_u16 index;
        v9x_u16 blank = 1u;

        if ((v9x_u32)at + V9X_VBIOS_MODE_ENTRY_BYTES > (v9x_u32)rom_bytes ||
            rom[at] == V9X_VBIOS_MODE_END) {
            break;
        }
        if (rom[at] < V9X_VBIOS_PANEL_MODE_FIRST) {
            continue;
        }
        block = v9x_vbios_word(&rom[at + 2u]);
        if (block == 0u ||
            (v9x_u32)block + V9X_VBIOS_PANEL_BLOCK_BYTES > (v9x_u32)rom_bytes) {
            continue;
        }
        for (index = 0u; index < V9X_VBIOS_PANEL_BLOCK_BYTES; ++index) {
            if (index == 6u || index == 7u) {
                continue;
            }
            if (rom[block + index] != 0u) {
                blank = 0u;
                break;
            }
        }
        if (blank) {
            return block;
        }
    }
    return 0u;
}

/*
 * The bytes of the image to search, or 0 when it is not an option ROM. The
 * ROM's own length bounds it, so bytes past its end that happen to be
 * readable are never taken for a table.
 */
static v9x_u16 v9x_vbios_length(const v9x_u8 *rom, v9x_u16 rom_bytes)
{
    v9x_u16 length;

    if (rom_bytes <= V9X_VBIOS_LENGTH_BYTE ||
        rom[0] != V9X_VBIOS_SIGNATURE_0 || rom[1] != V9X_VBIOS_SIGNATURE_1) {
        return 0u;
    }
    length = (v9x_u16)rom[V9X_VBIOS_LENGTH_BYTE];
    if (length == 0u) {
        return 0u;
    }
    /* 128 or more blocks is 64 KiB, which no 16-bit offset reaches past. */
    if (length < 128u && (v9x_u16)(length * 512u) < rom_bytes) {
        rom_bytes = (v9x_u16)(length * 512u);
    }
    return rom_bytes;
}

/*
 * The BIOS_DATA_BLOCK's offset in the ROM and its end, from the first $VBT
 * whose data block checks out; 0 if none does.
 */
static v9x_u16 v9x_vbios_find_bdb(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                  v9x_u32 *end)
{
    v9x_u32 at;

    for (at = 0ul; at + V9X_VBIOS_VBT_BYTES <= (v9x_u32)rom_bytes; ++at) {
        const v9x_u8 *vbt = &rom[(v9x_u16)at];
        const v9x_u8 *bdb;
        v9x_u32 base;

        if (vbt[0] != (v9x_u8)'$' || vbt[1] != (v9x_u8)'V' ||
            vbt[2] != (v9x_u8)'B' || vbt[3] != (v9x_u8)'T') {
            continue;
        }
        /* The offset is a dword; one past 64 KiB is not in this image. */
        if (v9x_vbios_word(&vbt[V9X_VBIOS_VBT_BDB_OFFSET + 2u]) != 0u) {
            continue;
        }
        base = at + v9x_vbios_word(&vbt[V9X_VBIOS_VBT_BDB_OFFSET]);
        if (base + V9X_VBIOS_BDB_BYTES > (v9x_u32)rom_bytes) {
            continue;
        }
        bdb = &rom[(v9x_u16)base];
        if (bdb[0] != (v9x_u8)'B' || bdb[1] != (v9x_u8)'I' ||
            bdb[2] != (v9x_u8)'O' || bdb[3] != (v9x_u8)'S') {
            continue;
        }
        *end = base + v9x_vbios_word(&bdb[V9X_VBIOS_BDB_SIZE]);
        if (*end > (v9x_u32)rom_bytes) {
            continue;
        }
        return (v9x_u16)base;
    }
    return 0u;
}

/* The ROM offset of block id's data, its size in *bytes; 0 if it is absent
 * or any block on the way runs past the end. */
static v9x_u16 v9x_vbios_bdb_block(const v9x_u8 *rom, v9x_u16 bdb,
                                   v9x_u32 end, v9x_u8 id, v9x_u16 *bytes)
{
    v9x_u32 at = (v9x_u32)bdb +
                 v9x_vbios_word(&rom[bdb + V9X_VBIOS_BDB_HEADER]);

    *bytes = 0u;
    while (at + V9X_VBIOS_BLOCK_BYTES <= end) {
        v9x_u16 size = v9x_vbios_word(&rom[(v9x_u16)at + 1u]);

        if (at + V9X_VBIOS_BLOCK_BYTES + size > end) {
            return 0u;
        }
        if (rom[(v9x_u16)at] == id) {
            *bytes = size;
            return (v9x_u16)(at + V9X_VBIOS_BLOCK_BYTES);
        }
        at += (v9x_u32)V9X_VBIOS_BLOCK_BYTES + size;
    }
    return 0u;
}

/*
 * The ROM offset of the panel's detailed timing descriptor, or 0. The
 * pointer must be inside block 41, name 18 bytes, and land inside block 42.
 */
static v9x_u16 v9x_vbios_find_timing(const v9x_u8 *rom, v9x_u16 rom_bytes)
{
    v9x_u32 end = 0ul;
    v9x_u32 timing;
    v9x_u16 bdb = v9x_vbios_find_bdb(rom, rom_bytes, &end);
    v9x_u16 options;
    v9x_u16 pointers;
    v9x_u16 data;
    v9x_u16 bytes;
    v9x_u16 type;
    v9x_u16 entry;

    if (bdb == 0u) {
        return 0u;
    }
    options = v9x_vbios_bdb_block(rom, bdb, end, V9X_VBIOS_BDB_LVDS_OPTIONS,
                                  &bytes);
    if (options == 0u || bytes == 0u) {
        return 0u;
    }
    type = (v9x_u16)rom[options];
    if (type >= V9X_VBIOS_PANEL_TYPES) {
        return 0u;
    }
    pointers = v9x_vbios_bdb_block(rom, bdb, end, V9X_VBIOS_BDB_LFP_POINTERS,
                                   &bytes);
    entry = (v9x_u16)(type * V9X_VBIOS_POINTER_BYTES + V9X_VBIOS_POINTER_DTD);
    if (pointers == 0u || entry + 3u > bytes ||
        rom[pointers + entry + 2u] != (v9x_u8)V9X_VBIOS_DTD_BYTES) {
        return 0u;
    }
    timing = (v9x_u32)bdb + v9x_vbios_word(&rom[pointers + entry]);
    data = v9x_vbios_bdb_block(rom, bdb, end, V9X_VBIOS_BDB_LFP_DATA, &bytes);
    if (data == 0u || timing < (v9x_u32)data ||
        timing + V9X_VBIOS_DTD_BYTES > (v9x_u32)data + bytes) {
        return 0u;
    }
    return (v9x_u16)timing;
}

/* Where a write goes, and the PAM half that opens it. */
static void v9x_vbios_place(struct v9x_vbios_patch *patch, v9x_u16 offset,
                            v9x_u8 pam1)
{
    patch->rom_offset = offset;
    patch->pam_register = (v9x_u8)(pam1 +
                                   (offset / (V9X_VBIOS_PAM_HALF_BYTES * 2u)));
    patch->pam_rw = ((offset / V9X_VBIOS_PAM_HALF_BYTES) & 1u) != 0u ?
                    V9X_VBIOS_PAM_HIGH_RW : V9X_VBIOS_PAM_LOW_RW;
}

/* The first mode number whose entry points at slot. */
static v9x_u8 v9x_vbios_slot_mode(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                  v9x_u16 table, v9x_u16 slot)
{
    v9x_u16 entry;

    for (entry = 0u; entry < V9X_VBIOS_MODE_TABLE_MAX; ++entry) {
        v9x_u16 at = (v9x_u16)(table + entry * V9X_VBIOS_MODE_ENTRY_BYTES);

        if ((v9x_u32)at + V9X_VBIOS_MODE_ENTRY_BYTES > (v9x_u32)rom_bytes ||
            rom[at] == V9X_VBIOS_MODE_END) {
            break;
        }
        if (rom[at] >= V9X_VBIOS_PANEL_MODE_FIRST &&
            v9x_vbios_word(&rom[at + 2u]) == slot) {
            return rom[at];
        }
    }
    return 0u;
}

/*
 * The plan for a panel of width x height whose descriptor is at timing, 18
 * bytes. rom_bytes is v9x_vbios_length's answer.
 */
static v9x_u16 v9x_vbios_plan_timing(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                     const v9x_u8 *timing, v9x_u16 width,
                                     v9x_u16 height, v9x_u8 pam1,
                                     struct v9x_vbios_patch *patch)
{
    v9x_u16 table;
    v9x_u16 slot;
    v9x_u16 count;
    v9x_u16 offset;
    v9x_u16 first;
    v9x_u16 last;
    v9x_u16 index;
    v9x_u16 same = 1u;
    v9x_u16 blank = 0u;

    table = v9x_vbios_find_table(rom, rom_bytes, &count);
    if (count == 0u) {
        return V9X_VBIOS_PANEL_NO_TABLE;
    }
    if (count != 1u) {
        return V9X_VBIOS_PANEL_TABLES;
    }
    slot = v9x_vbios_find_slot(rom, rom_bytes, table, width, height, &count);
    if (count != 0u && count != 1u) {
        return V9X_VBIOS_PANEL_SLOTS;
    }
    if (count == 0u) {
        slot = v9x_vbios_find_blank(rom, rom_bytes, table);
        if (slot == 0u) {
            return V9X_VBIOS_PANEL_NO_SLOT;
        }
        blank = 1u;
    }

    /* The write must stay inside one 16 KiB half of one PAM register: the
     * mini-VDD opens exactly one. A blank slot's header is written too, so
     * the whole block must fit. */
    offset = (v9x_u16)(slot + V9X_VBIOS_PANEL_HEADER_BYTES);
    first = blank ? slot : offset;
    last = (v9x_u16)(offset + V9X_VBIOS_DTD_BYTES - 1u);
    if ((first / V9X_VBIOS_PAM_HALF_BYTES) !=
        (last / V9X_VBIOS_PAM_HALF_BYTES)) {
        return V9X_VBIOS_PANEL_SPLIT;
    }

    v9x_vbios_place(patch, offset, pam1);
    patch->mode = v9x_vbios_slot_mode(rom, rom_bytes, table, slot);
    patch->width = width;
    patch->height = height;
    for (index = 0u; index < V9X_VBIOS_DTD_BYTES; ++index) {
        patch->old_bytes[index] = rom[offset + index];
        patch->new_bytes[index] = timing[index];
        if (patch->old_bytes[index] != patch->new_bytes[index]) {
            same = 0u;
        }
    }
    if (!blank) {
        return same ? V9X_VBIOS_PANEL_ALREADY : V9X_VBIOS_PANEL_PLANNED;
    }

    /* The header TOMMOHP's filled slots carry: the two mark bytes, the
     * panel's size, and bytes 6-7 kept as this BIOS has them. */
    patch->header_offset = slot;
    for (index = 0u; index < V9X_VBIOS_PANEL_HEADER_BYTES; ++index) {
        patch->header_old[index] = rom[slot + index];
        patch->header_new[index] = rom[slot + index];
    }
    patch->header_new[0] = V9X_VBIOS_SLOT_MARK_0;
    patch->header_new[1] = V9X_VBIOS_SLOT_MARK_1;
    patch->header_new[V9X_VBIOS_SLOT_WIDTH] =
        (v9x_u8)(width & 0xFFu);
    patch->header_new[V9X_VBIOS_SLOT_WIDTH + 1u] =
        (v9x_u8)(width >> 8);
    patch->header_new[V9X_VBIOS_SLOT_HEIGHT] =
        (v9x_u8)(height & 0xFFu);
    patch->header_new[V9X_VBIOS_SLOT_HEIGHT + 1u] =
        (v9x_u8)(height >> 8);
    return V9X_VBIOS_PANEL_BLANK;
}

/* The plan for the screen's preferred timing, from its EDID. pam1 is where
 * the chipset has PAM1. */
static v9x_u16 v9x_vbios_plan_edid(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                   const v9x_u8 *edid, v9x_u8 pam1,
                                   struct v9x_vbios_patch *patch)
{
    struct v9x_edid_summary summary;

    v9x_vbios_zero(patch);
    if (v9x_edid_parse(edid, &summary) != V9X_TRUE) {
        return V9X_VBIOS_PANEL_NO_EDID;
    }
    rom_bytes = v9x_vbios_length(rom, rom_bytes);
    if (rom_bytes == 0u) {
        return V9X_VBIOS_PANEL_NOT_ROM;
    }
    return v9x_vbios_plan_timing(rom, rom_bytes, &edid[V9X_VBIOS_EDID_DTD],
                                 summary.preferred_width,
                                 summary.preferred_height, pam1, patch);
}

/*
 * Plan the header too when a slot headed with the panel's size does not name
 * the panel among its outputs: the BIOS hides such a slot whatever its timing
 * (V9X_VBIOS_SLOT_OUTPUTS). Only that bit is added. Left alone when the
 * BIOS's tables describe no panel, or when the header is not in the
 * descriptor's PAM half, as both records name one.
 */
static v9x_u16 v9x_vbios_open_slot(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                   v9x_u16 code,
                                   struct v9x_vbios_patch *patch)
{
    v9x_u16 slot;
    v9x_u16 index;

    if (code != V9X_VBIOS_PANEL_PLANNED && code != V9X_VBIOS_PANEL_ALREADY) {
        return code;
    }
    slot = (v9x_u16)(patch->rom_offset - V9X_VBIOS_PANEL_HEADER_BYTES);
    rom_bytes = v9x_vbios_length(rom, rom_bytes);
    if ((rom[slot + V9X_VBIOS_SLOT_OUTPUTS] & V9X_VBIOS_OUTPUT_PANEL) != 0u ||
        (slot / V9X_VBIOS_PAM_HALF_BYTES) !=
            (patch->rom_offset / V9X_VBIOS_PAM_HALF_BYTES) ||
        v9x_vbios_find_timing(rom, rom_bytes) == 0u) {
        return code;
    }

    patch->header_offset = slot;
    for (index = 0u; index < V9X_VBIOS_PANEL_HEADER_BYTES; ++index) {
        patch->header_old[index] = rom[slot + index];
        patch->header_new[index] = rom[slot + index];
    }
    patch->header_new[V9X_VBIOS_SLOT_OUTPUTS] |= V9X_VBIOS_OUTPUT_PANEL;
    return V9X_VBIOS_PANEL_PLANNED;
}

v9x_u16 V9X_LEAF_FAR v9x_vbios_panel_plan(const v9x_u8 *rom,
                                          v9x_u16 rom_bytes,
                                          const v9x_u8 *edid,
                                          struct v9x_vbios_patch *patch)
{
    v9x_u16 code = v9x_vbios_plan_edid(rom, rom_bytes, edid, V9X_VBIOS_PAM1,
                                       patch);

    return v9x_vbios_open_slot(rom, rom_bytes, code, patch);
}

v9x_u16 V9X_LEAF_FAR v9x_vbios_panel_plan_vbt(const v9x_u8 *rom,
                                              v9x_u16 rom_bytes,
                                              struct v9x_vbios_patch *patch)
{
    const v9x_u8 *timing;
    v9x_u16 at;
    v9x_u16 width;
    v9x_u16 height;
    v9x_u16 code;

    v9x_vbios_zero(patch);
    rom_bytes = v9x_vbios_length(rom, rom_bytes);
    if (rom_bytes == 0u) {
        return V9X_VBIOS_PANEL_NOT_ROM;
    }
    at = v9x_vbios_find_timing(rom, rom_bytes);
    if (at == 0u) {
        return V9X_VBIOS_PANEL_NO_VBT;
    }

    /* v9x_edid_parse's rules for a descriptor: a clock, a size, and not
     * interlaced (EDID 1.4 table 3.21: upper nibbles at 4 and 7, bit 7 of
     * 17). An unused panel type is zeros or FFh. */
    timing = &rom[at];
    width = (v9x_u16)((v9x_u16)timing[2] |
                      (v9x_u16)((timing[4] & 0xF0u) << 4));
    height = (v9x_u16)((v9x_u16)timing[5] |
                       (v9x_u16)((timing[7] & 0xF0u) << 4));
    if (v9x_vbios_word(timing) == 0u || width == 0u || height == 0u ||
        (timing[17] & 0x80u) != 0u) {
        return V9X_VBIOS_PANEL_NO_VBT;
    }
    code = v9x_vbios_plan_timing(rom, rom_bytes, timing, width, height,
                                 V9X_VBIOS_PAM1, patch);
    return v9x_vbios_open_slot(rom, rom_bytes, code, patch);
}

/* Take timing for the replacement when it is larger than the one held. */
static void v9x_vbios_offer(struct v9x_vbios_patch *patch,
                            const v9x_u8 *timing, v9x_u16 width,
                            v9x_u16 height)
{
    v9x_u16 index;

    if (V9X_LEAF_MUL16(width, (v9x_u32)height) <=
        V9X_LEAF_MUL16(patch->width, (v9x_u32)patch->height)) {
        return;
    }
    patch->width = width;
    patch->height = height;
    for (index = 0u; index < V9X_VBIOS_DTD_BYTES; ++index) {
        patch->new_bytes[index] = timing[index];
    }
}

/*
 * Offer a detailed timing: progressive, within the clock limit, and at least
 * 50 Hz, so that a 24 or 30 Hz film mode is never a desktop. clock is in
 * 10 kHz, so 50 Hz is clock x 200 >= the pixels of a frame with blanking.
 */
static void v9x_vbios_offer_dtd(struct v9x_vbios_patch *patch,
                                const v9x_u8 *dtd)
{
    v9x_u16 clock = v9x_vbios_word(dtd);
    v9x_u16 width = (v9x_u16)(dtd[2] | ((v9x_u16)(dtd[4] & 0xF0u) << 4));
    v9x_u16 h_blank = (v9x_u16)(dtd[3] | ((v9x_u16)(dtd[4] & 0x0Fu) << 8));
    v9x_u16 height = (v9x_u16)(dtd[5] | ((v9x_u16)(dtd[7] & 0xF0u) << 4));
    v9x_u16 v_blank = (v9x_u16)(dtd[6] | ((v9x_u16)(dtd[7] & 0x0Fu) << 8));

    if (clock == 0u || clock > V9X_VBIOS_CLOCK_LIMIT || width == 0u ||
        height == 0u || (dtd[17] & 0x80u) != 0u) {
        return;
    }
    if (V9X_LEAF_MUL16(clock, 200ul) <
        V9X_LEAF_MUL16((v9x_u16)(width + h_blank),
                       (v9x_u32)(v9x_u16)(height + v_blank))) {
        return;
    }
    v9x_vbios_offer(patch, dtd, width, height);
}

/* What a CTA extension declares: VIC 16, and its detailed timings. */
static void v9x_vbios_offer_cta(struct v9x_vbios_patch *patch,
                                const v9x_u8 *ext)
{
    v9x_u16 at;
    v9x_u16 end;
    v9x_u8 sum = 0u;

    for (at = 0u; at < V9X_EDID_BLOCK_BYTES; ++at) {
        sum = (v9x_u8)(sum + ext[at]);
    }
    end = (v9x_u16)ext[2];
    if (sum != 0u || ext[0] != V9X_VBIOS_CTA_TAG ||
        end < V9X_VBIOS_CTA_DATA || end > V9X_VBIOS_EDID_CHECKSUM) {
        return;
    }

    at = V9X_VBIOS_CTA_DATA;
    while (at < end) {
        v9x_u8 head = ext[at];
        v9x_u16 next = (v9x_u16)(at + 1u + (head & 0x1Fu));

        if (next > end) {
            break;
        }
        if ((head & 0xE0u) == V9X_VBIOS_CTA_VIDEO) {
            for (++at; at < next; ++at) {
                /* Bit 7 marks a native mode. */
                if ((ext[at] & 0x7Fu) == V9X_VBIOS_CTA_VIC_1080P) {
                    v9x_vbios_offer(
                        patch, v9x_vbios_known[V9X_VBIOS_KNOWN_1080P].timing,
                        v9x_vbios_known[V9X_VBIOS_KNOWN_1080P].width,
                        v9x_vbios_known[V9X_VBIOS_KNOWN_1080P].height);
                }
            }
        }
        at = next;
    }
    for (at = end; at + V9X_VBIOS_DTD_BYTES <= V9X_VBIOS_EDID_CHECKSUM;
         at = (v9x_u16)(at + V9X_VBIOS_DTD_BYTES)) {
        v9x_vbios_offer_dtd(patch, &ext[at]);
    }
}

/* Where the 18 bytes of timing stand in the ROM; *count says how often. */
static v9x_u16 v9x_vbios_find_copy(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                   const v9x_u8 *timing, v9x_u16 *count)
{
    v9x_u16 at;
    v9x_u16 found = 0u;

    *count = 0u;
    if (rom_bytes < V9X_VBIOS_DTD_BYTES) {
        return 0u;
    }
    for (at = 0u; at <= (v9x_u16)(rom_bytes - V9X_VBIOS_DTD_BYTES); ++at) {
        v9x_u16 index = 0u;

        while (index < V9X_VBIOS_DTD_BYTES &&
               rom[at + index] == timing[index]) {
            ++index;
        }
        if (index == V9X_VBIOS_DTD_BYTES) {
            if (*count == 0u) {
                found = at;
            }
            ++*count;
        }
    }
    return found;
}

v9x_u16 V9X_LEAF_FAR v9x_vbios_edid_plan(const v9x_u8 *rom,
                                         v9x_u16 rom_bytes,
                                         const v9x_u8 *edid,
                                         const v9x_u8 *ext,
                                         v9x_u16 listed,
                                         struct v9x_vbios_patch *patch)
{
    struct v9x_edid_summary summary;
    const v9x_u8 *preferred = &edid[V9X_VBIOS_EDID_DTD];
    v9x_u16 index;
    v9x_u16 known;
    v9x_u16 at;
    v9x_u16 count;
    v9x_u16 code = V9X_VBIOS_PANEL_PLANNED;

    v9x_vbios_zero(patch);
    if (v9x_edid_parse(edid, &summary) != V9X_TRUE) {
        return V9X_VBIOS_PANEL_NO_EDID;
    }
    if ((listed & V9X_VBIOS_LISTED_NATIVE) != 0u ||
        v9x_vbios_word(preferred) <= V9X_VBIOS_CLOCK_LIMIT) {
        return V9X_VBIOS_PANEL_IN_LIMIT;
    }
    rom_bytes = v9x_vbios_length(rom, rom_bytes);
    if (rom_bytes == 0u) {
        return V9X_VBIOS_PANEL_NOT_ROM;
    }

    for (index = 0u; index < V9X_VBIOS_STANDARD_COUNT; ++index) {
        const v9x_u8 *standard = &edid[V9X_VBIOS_EDID_STANDARD + index * 2u];

        for (known = 0u; known < V9X_VBIOS_KNOWN_COUNT; ++known) {
            if (standard[0] == v9x_vbios_known[known].standard[0] &&
                standard[1] == v9x_vbios_known[known].standard[1]) {
                v9x_vbios_offer(patch, v9x_vbios_known[known].timing,
                                v9x_vbios_known[known].width,
                                v9x_vbios_known[known].height);
            }
        }
    }
    /* The base block's other three descriptors. */
    for (index = 1u; index < 4u; ++index) {
        v9x_vbios_offer_dtd(patch, &preferred[index * V9X_VBIOS_DTD_BYTES]);
    }
    if (ext != 0) {
        v9x_vbios_offer_cta(patch, ext);
    }
    if (patch->width == 0u) {
        return V9X_VBIOS_PANEL_NO_OTHER;
    }

    at = v9x_vbios_find_copy(rom, rom_bytes, preferred, &count);
    if (count == 0u) {
        /* Replaced at this boot, or not a BIOS that keeps one. */
        at = v9x_vbios_find_copy(rom, rom_bytes, patch->new_bytes, &count);
        code = (listed & V9X_VBIOS_LISTED_RULED) != 0u ?
               V9X_VBIOS_PANEL_ALREADY : V9X_VBIOS_PANEL_RECHECK;
    } else if ((listed & V9X_VBIOS_LISTED_LARGER) != 0u) {
        /* The monitor's own timing is in place, so the list is the BIOS's. */
        code = V9X_VBIOS_PANEL_IN_LIMIT;
    }
    if (count != 1u) {
        v9x_vbios_zero(patch);
        return count == 0u ? V9X_VBIOS_PANEL_NO_COPY : V9X_VBIOS_PANEL_COPIES;
    }
    if (code != V9X_VBIOS_PANEL_PLANNED && code != V9X_VBIOS_PANEL_ALREADY) {
        v9x_vbios_zero(patch);
        return code;
    }
    if ((at / V9X_VBIOS_PAM_HALF_BYTES) !=
        ((at + V9X_VBIOS_DTD_BYTES - 1u) / V9X_VBIOS_PAM_HALF_BYTES)) {
        v9x_vbios_zero(patch);
        return V9X_VBIOS_PANEL_SPLIT;
    }
    v9x_vbios_place(patch, at, V9X_VBIOS_PAM1_GEN7);
    for (index = 0u; index < V9X_VBIOS_DTD_BYTES; ++index) {
        patch->old_bytes[index] = rom[at + index];
    }
    return code;
}

v9x_u16 V9X_LEAF_FAR v9x_vbios_extra_plan(const v9x_u8 *rom,
                                          v9x_u16 rom_bytes,
                                          struct v9x_vbios_patch *patch)
{
    v9x_vbios_zero(patch);
    rom_bytes = v9x_vbios_length(rom, rom_bytes);
    if (rom_bytes == 0u) {
        return V9X_VBIOS_PANEL_NOT_ROM;
    }
    return v9x_vbios_plan_timing(
        rom, rom_bytes, v9x_vbios_known[V9X_VBIOS_KNOWN_EXTRA].timing,
        V9X_VBIOS_EXTRA_WIDTH, V9X_VBIOS_EXTRA_HEIGHT, V9X_VBIOS_PAM1_GEN7,
        patch);
}

static char v9x_vbios_hex_digit(v9x_u16 value)
{
    value &= 0x0Fu;
    return (char)(value < 10u ? '0' + value : 'A' + (value - 10u));
}

v9x_u16 V9X_LEAF_FAR v9x_vbios_native_plan(const v9x_u8 *rom,
                                           v9x_u16 rom_bytes,
                                           const v9x_u8 *edid,
                                           v9x_u16 listed,
                                           struct v9x_vbios_patch *patch)
{
    v9x_u16 code = v9x_vbios_plan_edid(rom, rom_bytes, edid,
                                       V9X_VBIOS_PAM1_GEN7, patch);

    if ((code == V9X_VBIOS_PANEL_PLANNED || code == V9X_VBIOS_PANEL_BLANK) &&
        (listed & V9X_VBIOS_LISTED_NATIVE) != 0u) {
        v9x_vbios_zero(patch);
        return V9X_VBIOS_PANEL_IN_LIMIT;
    }
    if ((code == V9X_VBIOS_PANEL_PLANNED || code == V9X_VBIOS_PANEL_BLANK) &&
        v9x_vbios_word(&edid[V9X_VBIOS_EDID_DTD]) > V9X_VBIOS_CLOCK_LIMIT) {
        v9x_vbios_zero(patch);
        return V9X_VBIOS_PANEL_NO_OTHER;
    }
    return code;
}

static v9x_u16 v9x_vbios_hex(char *text, v9x_u16 at, v9x_u16 value,
                             v9x_u16 digits)
{
    while (digits != 0u) {
        --digits;
        text[at++] = v9x_vbios_hex_digit((v9x_u16)(value >> (digits * 4u)));
    }
    return at;
}

/* "OOOO PP MM " then the old and the new bytes, count each, in hex: the one
 * layout both records share, so the mini-VDD parses them alike. */
static void v9x_vbios_record(const struct v9x_vbios_patch *patch,
                             v9x_u16 offset, const v9x_u8 *old_bytes,
                             const v9x_u8 *new_bytes, v9x_u16 count,
                             char *text)
{
    v9x_u16 at = 0u;
    v9x_u16 index;

    at = v9x_vbios_hex(text, at, offset, 4u);
    text[at++] = ' ';
    at = v9x_vbios_hex(text, at, patch->pam_register, 2u);
    text[at++] = ' ';
    at = v9x_vbios_hex(text, at, patch->pam_rw, 2u);
    text[at++] = ' ';
    for (index = 0u; index < count; ++index) {
        at = v9x_vbios_hex(text, at, old_bytes[index], 2u);
    }
    text[at++] = ' ';
    for (index = 0u; index < count; ++index) {
        at = v9x_vbios_hex(text, at, new_bytes[index], 2u);
    }
    text[at] = '\0';
}

void V9X_LEAF_FAR v9x_vbios_panel_format(const struct v9x_vbios_patch *patch,
                                         char *text)
{
    v9x_vbios_record(patch, patch->rom_offset, patch->old_bytes,
                     patch->new_bytes, V9X_VBIOS_DTD_BYTES, text);
}

void V9X_LEAF_FAR v9x_vbios_panel_format_header(
    const struct v9x_vbios_patch *patch, char *text)
{
    v9x_vbios_record(patch, patch->header_offset, patch->header_old,
                     patch->header_new, V9X_VBIOS_PANEL_HEADER_BYTES, text);
}

void V9X_LEAF_FAR v9x_vbios_format_mode(const struct v9x_vbios_patch *patch,
                                        char *text)
{
    text[v9x_vbios_hex(text, 0u, (v9x_u16)(0x100u + patch->mode), 4u)] = '\0';
}
