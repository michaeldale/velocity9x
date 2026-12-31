/*
 * The AtomBIOS VESA timing patch (velocity9x\atom_vesa.h).
 *
 * Reads the ROM image through bounds-checked 16-bit loads only, so a short
 * or foreign image is a refusal, never a read past it. LEAFCODE in the
 * 16-bit ati driver: one 16 x 16 multiply and one 32 by 16 divide, both
 * through leaf16.h.
 */
#include "velocity9x/atom_vesa.h"
#include "velocity9x/edid.h"

/* The ROM header's offset at 48h, its "ATOM" at +4, and the master data
 * table list at +20h (atombios.h ATOM_ROM_HEADER); the list's entries follow
 * its 4-byte header, one word a table. */
#define V9X_AV_HEADER_POINTER   ((v9x_u16)0x48u)
#define V9X_AV_SIGNATURE_AT     ((v9x_u16)4u)
#define V9X_AV_DATA_LIST_AT     ((v9x_u16)0x20u)
#define V9X_AV_TABLE_HEADER     ((v9x_u16)4u)
#define V9X_AV_TABLE_VESA_TIMING ((v9x_u16)3u)
#define V9X_AV_TABLE_VESA_LUT   ((v9x_u16)13u)
#define V9X_AV_LIST_TABLES      ((v9x_u16)14u)
/* A table's header: its size, then the format and content revisions. */
#define V9X_AV_FORMAT_REVISION  ((v9x_u8)1u)
#define V9X_AV_CONTENT_REVISION ((v9x_u8)1u)

/* Table 13's pairs: the VBE mode, then a word whose high byte is the
 * internal mode number. */
#define V9X_AV_LUT_PAIR_BYTES   ((v9x_u16)4u)

/* ATOM_MODE_TIMING fields. */
#define V9X_AV_H_DISP           2u
#define V9X_AV_V_DISP           10u
#define V9X_AV_MISC             18u
#define V9X_AV_INTERNAL         30u
#define V9X_AV_REFRESH          31u
#define V9X_AV_ENTRY_SHIFT      5u      /* 32 bytes an entry */

#define V9X_AV_POLARITY \
    ((v9x_u16)(V9X_ATOM_VESA_HSYNC_NEGATIVE | V9X_ATOM_VESA_VSYNC_NEGATIVE))

/* The pixel clock's unit in the table: 10 kHz. */
#define V9X_AV_CLOCK_UNIT_HZ    ((v9x_u16)10000u)

/* Shadow RAM's PAM halves (velocity9x\vbios_panel.h has the source). */
#define V9X_AV_PAM1             ((v9x_u8)0x91u)
#define V9X_AV_PAM2             ((v9x_u8)0x92u)
#define V9X_AV_PAM_LOW_RW       ((v9x_u8)0x03u)
#define V9X_AV_PAM_HIGH_RW      ((v9x_u8)0x30u)
#define V9X_AV_PAM2_START       ((v9x_u16)0x8000u)
#define V9X_AV_PAM_HALF_BIT     ((v9x_u16)0x4000u)
#define V9X_AV_PAM_HALF_MASK    ((v9x_u16)0xc000u)
/* A fixed-range MTRR's byte covers one 4 KiB page. */
#define V9X_AV_PAGE_MASK        ((v9x_u16)0xf000u)
/* The AMD families v9x_atom_vesa_lock takes. */
#define V9X_AV_AMD_FAMILY_FIRST ((v9x_u16)0x0fu)
#define V9X_AV_AMD_FAMILY_LAST  ((v9x_u16)0x16u)

#define V9X_AV_NONE             ((v9x_u16)0xffffu)

/* A little-endian word at `at`, 0 when it would read past the image. */
static v9x_u16 v9x_av_word(const v9x_u8 *rom, v9x_u16 rom_bytes, v9x_u16 at)
{
    if ((v9x_u32)at + 2ul > (v9x_u32)rom_bytes) {
        return 0u;
    }
    return (v9x_u16)(rom[at] | ((v9x_u16)rom[at + 1u] << 8));
}

static void v9x_av_put(v9x_u8 *bytes, v9x_u16 at, v9x_u16 value)
{
    bytes[at] = (v9x_u8)(value & 0xffu);
    bytes[at + 1u] = (v9x_u8)(value >> 8);
}

/* Data table `index`: its offset when it exists at format revision 1 and the
 * content revision given and lies wholly inside the image, else 0. *size gets
 * its size. */
static v9x_u16 v9x_av_table(const v9x_u8 *rom, v9x_u16 rom_bytes,
                            v9x_u16 data_list, v9x_u16 index,
                            v9x_u8 revision, v9x_u16 *size)
{
    v9x_u16 at = v9x_av_word(rom, rom_bytes,
                             (v9x_u16)(data_list + V9X_AV_TABLE_HEADER +
                                       index * 2u));

    *size = 0u;
    if (at == 0u ||
        (v9x_u32)at + V9X_AV_TABLE_HEADER > (v9x_u32)rom_bytes) {
        return 0u;
    }
    *size = v9x_av_word(rom, rom_bytes, at);
    if (*size < V9X_AV_TABLE_HEADER ||
        (v9x_u32)at + *size > (v9x_u32)rom_bytes ||
        rom[at + 2u] != V9X_AV_FORMAT_REVISION ||
        rom[at + 3u] != revision) {
        return 0u;
    }
    return at;
}

/* What both plans read out of the image. */
struct v9x_av_tables {
    v9x_u16 entries_at;     /* table 3's first entry */
    v9x_u16 count;          /* its entries, revision 1.1 only */
    v9x_u16 entries_end;    /* past its last byte */
    v9x_u16 lut_at;
    v9x_u16 lut_size;
};

/* Find tables 3 (at the content revision given) and 13. Returns 0, or the
 * code that says why not. */
static v9x_u16 v9x_av_open(const v9x_u8 *rom, v9x_u16 rom_bytes,
                           v9x_u8 revision, struct v9x_av_tables *tables)
{
    v9x_u16 header;
    v9x_u16 data_list;
    v9x_u16 vesa_at;
    v9x_u16 vesa_size;

    if (rom_bytes < V9X_AV_HEADER_POINTER + 2u || rom[0] != 0x55u ||
        rom[1] != 0xaau) {
        return V9X_ATOM_VESA_NOT_ROM;
    }
    header = v9x_av_word(rom, rom_bytes, V9X_AV_HEADER_POINTER);
    if ((v9x_u32)header + V9X_AV_DATA_LIST_AT + 2ul > (v9x_u32)rom_bytes ||
        rom[header + V9X_AV_SIGNATURE_AT] != 'A' ||
        rom[header + V9X_AV_SIGNATURE_AT + 1u] != 'T' ||
        rom[header + V9X_AV_SIGNATURE_AT + 2u] != 'O' ||
        rom[header + V9X_AV_SIGNATURE_AT + 3u] != 'M') {
        return V9X_ATOM_VESA_NOT_ROM;
    }
    data_list = v9x_av_word(rom, rom_bytes,
                            (v9x_u16)(header + V9X_AV_DATA_LIST_AT));
    if (data_list == 0u ||
        (v9x_u32)data_list + V9X_AV_TABLE_HEADER +
            V9X_AV_LIST_TABLES * 2ul > (v9x_u32)rom_bytes) {
        return V9X_ATOM_VESA_NO_TABLE;
    }
    vesa_at = v9x_av_table(rom, rom_bytes, data_list,
                           V9X_AV_TABLE_VESA_TIMING, revision, &vesa_size);
    tables->lut_at = v9x_av_table(rom, rom_bytes, data_list,
                                  V9X_AV_TABLE_VESA_LUT,
                                  V9X_AV_CONTENT_REVISION, &tables->lut_size);
    if (vesa_at == 0u || tables->lut_at == 0u) {
        return V9X_ATOM_VESA_NO_TABLE;
    }
    tables->entries_at = (v9x_u16)(vesa_at + V9X_AV_TABLE_HEADER);
    tables->entries_end = (v9x_u16)(vesa_at + vesa_size);
    tables->count = (v9x_u16)((vesa_size - V9X_AV_TABLE_HEADER) >>
                              V9X_AV_ENTRY_SHIFT);
    return 0u;
}

/* The entry the BIOS would take for `internal`: its first 60 Hz entry, else
 * its first, among entries whose mode-misc has no bit but the polarities.
 * V9X_AV_NONE when there is none. */
static v9x_u16 v9x_av_entry_for(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                v9x_u16 entries_at, v9x_u16 count,
                                v9x_u8 internal)
{
    v9x_u16 index;
    v9x_u16 first = V9X_AV_NONE;

    for (index = 0u; index < count; ++index) {
        v9x_u16 at = (v9x_u16)(entries_at + (index << V9X_AV_ENTRY_SHIFT));

        if (rom[at + V9X_AV_INTERNAL] != internal ||
            (v9x_av_word(rom, rom_bytes, (v9x_u16)(at + V9X_AV_MISC)) &
             (v9x_u16)~V9X_AV_POLARITY) != 0u) {
            continue;
        }
        if (rom[at + V9X_AV_REFRESH] == V9X_ATOM_VESA_REFRESH_60) {
            return index;
        }
        if (first == V9X_AV_NONE) {
            first = index;
        }
    }
    return first;
}

/* The internal mode number table 13 gives `mode`, V9X_AV_NONE for none. */
static v9x_u16 v9x_av_internal(const v9x_u8 *rom, v9x_u16 rom_bytes,
                               v9x_u16 lut_at, v9x_u16 lut_size,
                               v9x_u16 mode)
{
    v9x_u16 at = (v9x_u16)(lut_at + V9X_AV_TABLE_HEADER);
    v9x_u16 end = (v9x_u16)(lut_at + lut_size);

    while ((v9x_u32)at + V9X_AV_LUT_PAIR_BYTES <= (v9x_u32)end) {
        if (v9x_av_word(rom, rom_bytes, at) == mode) {
            return (v9x_u16)(v9x_av_word(rom, rom_bytes,
                                         (v9x_u16)(at + 2u)) >> 8);
        }
        at = (v9x_u16)(at + V9X_AV_LUT_PAIR_BYTES);
    }
    return V9X_AV_NONE;
}

/* The 20 bytes for the monitor's timing. */
static void v9x_av_build(const struct v9x_edid_timing *timing, v9x_u8 *bytes)
{
    v9x_u16 misc = 0u;

    v9x_av_put(bytes, 0u, (v9x_u16)(timing->h_active + timing->h_blank));
    v9x_av_put(bytes, 2u, timing->h_active);
    v9x_av_put(bytes, 4u,
               (v9x_u16)(timing->h_active + timing->h_sync_offset));
    v9x_av_put(bytes, 6u, timing->h_sync_width);
    v9x_av_put(bytes, 8u, (v9x_u16)(timing->v_active + timing->v_blank));
    v9x_av_put(bytes, 10u, timing->v_active);
    v9x_av_put(bytes, 12u,
               (v9x_u16)(timing->v_active + timing->v_sync_offset));
    v9x_av_put(bytes, 14u, timing->v_sync_width);
    /* The EDID's clock is a 16-bit count of 10 kHz, so the quotient fits 16
     * bits and the divisor is not 0: the leaf16.h divide cannot fault. */
    v9x_av_put(bytes, 16u,
               V9X_LEAF_DIV32BY16(timing->pixel_clock_hz,
                                  V9X_AV_CLOCK_UNIT_HZ));
    if ((timing->flags & V9X_EDID_TIMING_HSYNC_NEGATIVE) != 0u) {
        misc = (v9x_u16)(misc | V9X_ATOM_VESA_HSYNC_NEGATIVE);
    }
    if ((timing->flags & V9X_EDID_TIMING_VSYNC_NEGATIVE) != 0u) {
        misc = (v9x_u16)(misc | V9X_ATOM_VESA_VSYNC_NEGATIVE);
    }
    v9x_av_put(bytes, 18u, misc);
}

static void v9x_av_fill(const v9x_u8 *rom, v9x_u16 at, v9x_u16 index,
                        const v9x_u8 *new_bytes, v9x_u16 width,
                        v9x_u16 height, struct v9x_atom_vesa_patch *patch)
{
    v9x_u16 byte;

    patch->rom_offset = at;
    patch->byte_count = V9X_ATOM_VESA_PATCH_BYTES;
    patch->pam_register = at < V9X_AV_PAM2_START ? V9X_AV_PAM1 : V9X_AV_PAM2;
    patch->pam_rw = (at & V9X_AV_PAM_HALF_BIT) != 0u ? V9X_AV_PAM_HIGH_RW
                                                     : V9X_AV_PAM_LOW_RW;
    patch->internal_mode = rom[at + V9X_AV_INTERNAL];
    patch->entry_index = (v9x_u8)index;
    patch->width = width;
    patch->height = height;
    patch->old_width = (v9x_u16)(rom[at + V9X_AV_H_DISP] |
                                 ((v9x_u16)rom[at + V9X_AV_H_DISP + 1u] << 8));
    patch->old_height = (v9x_u16)(rom[at + V9X_AV_V_DISP] |
                                  ((v9x_u16)rom[at + V9X_AV_V_DISP + 1u] << 8));
    for (byte = 0u; byte < V9X_ATOM_VESA_PATCH_BYTES; ++byte) {
        patch->old_bytes[byte] = rom[at + byte];
        patch->new_bytes[byte] = new_bytes[byte];
    }
}

v9x_u16 V9X_LEAF_FAR v9x_atom_vesa_plan(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                        const v9x_u8 *edid,
                                        const v9x_u16 *vbe_modes,
                                        v9x_u16 vbe_mode_count,
                                        struct v9x_atom_vesa_patch *patch)
{
    struct v9x_edid_timing timing;
    v9x_u8 new_bytes[20];
    v9x_u8 *clear = (v9x_u8 *)patch;
    struct v9x_av_tables tables;
    v9x_u16 code;
    v9x_u16 entries_at;
    v9x_u16 count;
    v9x_u16 index;
    v9x_u16 best = V9X_AV_NONE;
    v9x_u32 best_area = 0ul;

    for (index = 0u; index < (v9x_u16)sizeof(*patch); ++index) {
        clear[index] = 0u;
    }
    code = v9x_av_open(rom, rom_bytes, V9X_AV_CONTENT_REVISION, &tables);
    if (code != 0u) {
        return code;
    }

    /* The polarity bits of an analog or composite descriptor mean
     * something else (edid.h), and a monitor this route serves is a
     * digital or a VGA one with separate syncs. */
    if (v9x_edid_parse_timing(edid, &timing) != V9X_TRUE ||
        (timing.flags & V9X_EDID_TIMING_DIGITAL_SEPARATE) == 0u) {
        return V9X_ATOM_VESA_NO_EDID;
    }
    v9x_av_build(&timing, new_bytes);

    entries_at = tables.entries_at;
    count = tables.count;

    /* Written at an earlier boot: the mini-VDD found the old bytes and put
     * these in their place. */
    for (index = 0u; index < count; ++index) {
        v9x_u16 at = (v9x_u16)(entries_at + (index << V9X_AV_ENTRY_SHIFT));
        v9x_u16 byte;

        for (byte = 0u; byte < V9X_ATOM_VESA_PATCH_BYTES; ++byte) {
            if (rom[at + byte] != new_bytes[byte]) {
                break;
            }
        }
        if (byte == V9X_ATOM_VESA_PATCH_BYTES) {
            v9x_av_fill(rom, at, index, new_bytes, timing.h_active,
                        timing.v_active, patch);
            return V9X_ATOM_VESA_ALREADY;
        }
    }

    for (index = 0u; index < vbe_mode_count; ++index) {
        v9x_u16 internal = v9x_av_internal(rom, rom_bytes, tables.lut_at,
                                           tables.lut_size,
                                           vbe_modes[index]);
        v9x_u16 entry;
        v9x_u16 at;
        v9x_u16 width;
        v9x_u16 height;
        v9x_u32 area;

        if (internal == V9X_AV_NONE) {
            continue;
        }
        entry = v9x_av_entry_for(rom, rom_bytes, entries_at, count,
                                 (v9x_u8)internal);
        if (entry == V9X_AV_NONE) {
            continue;
        }
        at = (v9x_u16)(entries_at + (entry << V9X_AV_ENTRY_SHIFT));
        width = v9x_av_word(rom, rom_bytes, (v9x_u16)(at + V9X_AV_H_DISP));
        height = v9x_av_word(rom, rom_bytes, (v9x_u16)(at + V9X_AV_V_DISP));
        /* Only a mode the monitor cannot show is given up. */
        if (width <= timing.h_active && height <= timing.v_active) {
            continue;
        }
        area = V9X_LEAF_MUL16(width, height);
        if (best == V9X_AV_NONE || area > best_area) {
            best = entry;
            best_area = area;
        }
    }
    if (best == V9X_AV_NONE) {
        return V9X_ATOM_VESA_NO_SLOT;
    }

    {
        v9x_u16 at = (v9x_u16)(entries_at + (best << V9X_AV_ENTRY_SHIFT));
        v9x_u16 last = (v9x_u16)(at + V9X_ATOM_VESA_PATCH_BYTES - 1u);

        if ((at & V9X_AV_PAM_HALF_MASK) != (last & V9X_AV_PAM_HALF_MASK)) {
            return V9X_ATOM_VESA_SPLIT;
        }
        v9x_av_fill(rom, at, best, new_bytes, timing.h_active,
                    timing.v_active, patch);
    }
    return V9X_ATOM_VESA_PLANNED;
}

/* ---- a monitor past a single link, on a revision 1.2 table ---- */

/* ATOM_DTD_FORMAT fields. */
#define V9X_AV_DTD_CLOCK        0u
#define V9X_AV_DTD_WIDTH        2u
#define V9X_AV_DTD_HEIGHT       6u
#define V9X_AV_DTD_MISC         24u
#define V9X_AV_DTD_INTERNAL     26u
#define V9X_AV_DTD_REFRESH      27u
#define V9X_AV_DTD_REVISION     ((v9x_u8)2u)

/* A single link's clock, in the table's 10 kHz units: the BIOS compares with
 * the same number (4074h, at 0EC5h in the HD 7570's). */
#define V9X_AV_LINK_CLOCK       ((v9x_u16)16500u)
#define V9X_AV_LINK_CLOCK_HZ    ((v9x_u32)165000000ul)

/* "or ax,ax; je; cmp ax,<width>; jae": the loop over the monitor's standard
 * timings (22BFh-22C7h in the HD 7570's). The RS880's has jge, and takes an
 * entry of any refresh rate, so its rule is not this one. */
#define V9X_AV_RULE_BYTES       ((v9x_u16)9u)
#define V9X_AV_RULE_WIDTH       ((v9x_u16)5u)
#define V9X_AV_RULE_STOCK       ((v9x_u16)1600u)

/* EDID 1.3 table 3.18: eight standard timings of two bytes. */
#define V9X_AV_EDID_STANDARD    ((v9x_u16)38u)
#define V9X_AV_EDID_STANDARDS   ((v9x_u16)8u)

#define V9X_AV_1080_WIDTH       ((v9x_u16)1920u)
#define V9X_AV_1080_HEIGHT      ((v9x_u16)1080u)

/* CTA-861 VIC 16: 1920x1080 at 60 Hz, 148.50 MHz, 2200 x 1125, sync 88 + 44
 * and 4 + 5, both positive, as an ATOM_DTD_FORMAT entry's first 26 bytes. */
static const v9x_u8 v9x_av_dtd_1080[26] = {
    0x02u, 0x3au, 0x80u, 0x07u, 0x18u, 0x01u, 0x38u, 0x04u, 0x2du, 0x00u,
    0x58u, 0x00u, 0x2cu, 0x00u, 0x04u, 0x00u, 0x05u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u
};

static void v9x_av_zero(struct v9x_atom_vesa_patch *patch)
{
    v9x_u8 *clear = (v9x_u8 *)patch;
    v9x_u16 index;

    for (index = 0u; index < (v9x_u16)sizeof(*patch); ++index) {
        clear[index] = 0u;
    }
}

/* Where a write of patch->byte_count bytes at `at` goes, and the bytes there
 * now. V9X_FALSE when it crosses what one step opens: a PAM half, or on AMD
 * a 4 KiB page. 69h follows 68h as PAM2 follows PAM1, and at the same
 * offset. */
static v9x_u16 v9x_av_place(const v9x_u8 *rom, v9x_u16 at, v9x_u8 pam1,
                            v9x_u16 byte_count,
                            struct v9x_atom_vesa_patch *patch)
{
    v9x_u16 last = (v9x_u16)(at + byte_count - 1u);
    v9x_u16 amd = pam1 == V9X_ATOM_VESA_LOCK_AMD ? V9X_TRUE : V9X_FALSE;
    v9x_u16 mask = amd == V9X_TRUE ? V9X_AV_PAGE_MASK : V9X_AV_PAM_HALF_MASK;
    v9x_u16 index;

    if ((at & mask) != (last & mask)) {
        return V9X_FALSE;
    }
    patch->rom_offset = at;
    patch->byte_count = byte_count;
    patch->pam_register = (v9x_u8)(at < V9X_AV_PAM2_START ? pam1 : pam1 + 1u);
    patch->pam_rw = (at & V9X_AV_PAM_HALF_BIT) != 0u ? V9X_AV_PAM_HIGH_RW
                                                     : V9X_AV_PAM_LOW_RW;
    if (amd == V9X_TRUE) {
        patch->pam_rw = V9X_ATOM_VESA_LOCK_AMD_RW;
    }
    for (index = 0u; index < byte_count; ++index) {
        patch->old_bytes[index] = rom[at + index];
    }
    return V9X_TRUE;
}

/* Standard timing `index` of the EDID (EDID 1.3 section 3.9). V9X_FALSE for
 * an unused one. */
static v9x_u16 v9x_av_standard(const v9x_u8 *edid, v9x_u16 index,
                               v9x_u16 *width, v9x_u16 *height,
                               v9x_u8 *refresh)
{
    const v9x_u8 *standard = &edid[V9X_AV_EDID_STANDARD + index * 2u];
    v9x_u16 eighth;

    if (standard[0] == 1u && standard[1] == 1u) {
        return V9X_FALSE;
    }
    /* The width in units of 8, and the height by the aspect ratio's code:
     * 16:10, 4:3, 5:4, 16:9. At most 286, so the products fit. */
    eighth = (v9x_u16)(standard[0] + 31u);
    *width = (v9x_u16)(eighth << 3);
    switch (standard[1] >> 6) {
    case 0u:
        *height = (v9x_u16)(eighth * 5u);
        break;
    case 1u:
        *height = (v9x_u16)(eighth * 6u);
        break;
    case 2u:
        *height = (v9x_u16)((v9x_u16)(eighth * 32u) / 5u);
        break;
    default:
        *height = (v9x_u16)((v9x_u16)(eighth * 9u) >> 1);
        break;
    }
    *refresh = (v9x_u8)((standard[1] & 0x3fu) + 60u);
    return V9X_TRUE;
}

/* The revision 1.2 entry the BIOS finds for a size and refresh rate, 0 for
 * none. */
static v9x_u16 v9x_av_dtd_entry(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                const struct v9x_av_tables *tables,
                                v9x_u16 width, v9x_u16 height,
                                v9x_u8 refresh)
{
    v9x_u16 at;

    for (at = tables->entries_at;
         (v9x_u32)at + V9X_ATOM_VESA_DTD_ENTRY_BYTES <=
             (v9x_u32)tables->entries_end;
         at = (v9x_u16)(at + V9X_ATOM_VESA_DTD_ENTRY_BYTES)) {
        if (v9x_av_word(rom, rom_bytes,
                        (v9x_u16)(at + V9X_AV_DTD_WIDTH)) == width &&
            v9x_av_word(rom, rom_bytes,
                        (v9x_u16)(at + V9X_AV_DTD_HEIGHT)) == height &&
            rom[at + V9X_AV_DTD_REFRESH] == refresh) {
            return at;
        }
    }
    return 0u;
}

/* The width in the BIOS's rule stands at the returned offset; 0 when the rule
 * is not in the image exactly once. */
static v9x_u16 v9x_av_find_rule(const v9x_u8 *rom, v9x_u16 rom_bytes)
{
    v9x_u16 last = (v9x_u16)(rom_bytes - V9X_AV_RULE_BYTES);
    v9x_u16 found = 0u;
    v9x_u16 at;

    for (at = 0u; at <= last; ++at) {
        if (rom[at] == 0x0bu && rom[at + 1u] == 0xc0u &&
            rom[at + 2u] == 0x74u && rom[at + 4u] == 0x3du &&
            rom[at + 7u] == 0x73u &&
            v9x_av_word(rom, rom_bytes,
                        (v9x_u16)(at + V9X_AV_RULE_WIDTH)) >=
                V9X_AV_RULE_STOCK) {
            if (found != 0u) {
                return 0u;
            }
            found = (v9x_u16)(at + V9X_AV_RULE_WIDTH);
        }
    }
    return found;
}

/* V9X_TRUE when a published mode is as wide as the rule: whatever it says,
 * this monitor's link is not held back by it. */
static v9x_u16 v9x_av_offers_wide(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                  const struct v9x_av_tables *tables,
                                  const v9x_u16 *vbe_modes,
                                  v9x_u16 vbe_mode_count)
{
    v9x_u16 index;
    v9x_u16 at;

    for (index = 0u; index < vbe_mode_count; ++index) {
        v9x_u16 internal = v9x_av_internal(rom, rom_bytes, tables->lut_at,
                                           tables->lut_size,
                                           vbe_modes[index]);

        if (internal == V9X_AV_NONE) {
            continue;
        }
        for (at = tables->entries_at;
             (v9x_u32)at + V9X_ATOM_VESA_DTD_ENTRY_BYTES <=
                 (v9x_u32)tables->entries_end;
             at = (v9x_u16)(at + V9X_ATOM_VESA_DTD_ENTRY_BYTES)) {
            if (rom[at + V9X_AV_DTD_INTERNAL] == (v9x_u8)internal &&
                v9x_av_word(rom, rom_bytes,
                            (v9x_u16)(at + V9X_AV_DTD_WIDTH)) >=
                    V9X_AV_RULE_STOCK) {
                return V9X_TRUE;
            }
        }
    }
    return V9X_FALSE;
}

/* V9X_TRUE when table 13 gives some VBE mode this internal number. */
static v9x_u16 v9x_av_in_lut(const v9x_u8 *rom, v9x_u16 rom_bytes,
                             const struct v9x_av_tables *tables,
                             v9x_u8 internal)
{
    v9x_u16 at = (v9x_u16)(tables->lut_at + V9X_AV_TABLE_HEADER);
    v9x_u16 end = (v9x_u16)(tables->lut_at + tables->lut_size);

    while ((v9x_u32)at + V9X_AV_LUT_PAIR_BYTES <= (v9x_u32)end) {
        if ((v9x_u8)(v9x_av_word(rom, rom_bytes, (v9x_u16)(at + 2u)) >> 8) ==
            internal) {
            return V9X_TRUE;
        }
        at = (v9x_u16)(at + V9X_AV_LUT_PAIR_BYTES);
    }
    return V9X_FALSE;
}

/* The largest entry a single link cannot carry, that some VBE mode uses and
 * that the monitor does not declare, 0 for none: no size that could be shown
 * is given up. */
static v9x_u16 v9x_av_spare_entry(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                  const v9x_u8 *edid,
                                  const struct v9x_av_tables *tables)
{
    v9x_u16 best = 0u;
    v9x_u32 best_area = 0ul;
    v9x_u16 at;

    for (at = tables->entries_at;
         (v9x_u32)at + V9X_ATOM_VESA_DTD_ENTRY_BYTES <=
             (v9x_u32)tables->entries_end;
         at = (v9x_u16)(at + V9X_ATOM_VESA_DTD_ENTRY_BYTES)) {
        v9x_u16 width = v9x_av_word(rom, rom_bytes,
                                    (v9x_u16)(at + V9X_AV_DTD_WIDTH));
        v9x_u16 height = v9x_av_word(rom, rom_bytes,
                                     (v9x_u16)(at + V9X_AV_DTD_HEIGHT));
        v9x_u32 area = V9X_LEAF_MUL16(width, height);
        v9x_u16 index;

        if (area <= best_area ||
            v9x_av_word(rom, rom_bytes, at) <= V9X_AV_LINK_CLOCK ||
            (v9x_av_word(rom, rom_bytes, (v9x_u16)(at + V9X_AV_DTD_MISC)) &
             (v9x_u16)~V9X_AV_POLARITY) != 0u ||
            v9x_av_in_lut(rom, rom_bytes, tables,
                          rom[at + V9X_AV_DTD_INTERNAL]) == V9X_FALSE) {
            continue;
        }
        for (index = 0u; index < V9X_AV_EDID_STANDARDS; ++index) {
            v9x_u16 declared_width;
            v9x_u16 declared_height;
            v9x_u8 refresh;

            if (v9x_av_standard(edid, index, &declared_width,
                                &declared_height, &refresh) == V9X_TRUE &&
                declared_width == width && declared_height == height) {
                break;
            }
        }
        if (index == V9X_AV_EDID_STANDARDS) {
            best = at;
            best_area = area;
        }
    }
    return best;
}

/* The monitor declares 1920x1080 at 60 Hz: the entry that has it, or the one
 * to give up for it. */
static v9x_u16 v9x_av_plan_1080(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                const v9x_u8 *edid,
                                const struct v9x_av_tables *tables,
                                v9x_u8 pam1,
                                struct v9x_atom_vesa_patch *timing)
{
    v9x_u16 code = V9X_ATOM_VESA_ALREADY;
    v9x_u16 index;
    v9x_u16 at = v9x_av_dtd_entry(rom, rom_bytes, tables, V9X_AV_1080_WIDTH,
                                  V9X_AV_1080_HEIGHT,
                                  V9X_ATOM_VESA_REFRESH_60);

    if (at != 0u) {
        for (index = 0u; index < V9X_ATOM_VESA_DTD_PATCH_BYTES; ++index) {
            if (rom[at + index] != v9x_av_dtd_1080[index]) {
                /* The BIOS's own. */
                return V9X_ATOM_VESA_NOT_NEEDED;
            }
        }
    } else {
        code = V9X_ATOM_VESA_PLANNED;
        at = v9x_av_spare_entry(rom, rom_bytes, edid, tables);
        if (at == 0u) {
            return V9X_ATOM_VESA_NO_SLOT;
        }
    }
    if (v9x_av_place(rom, at, pam1, V9X_ATOM_VESA_DTD_PATCH_BYTES,
                     timing) == V9X_FALSE) {
        return V9X_ATOM_VESA_SPLIT;
    }
    for (index = 0u; index < V9X_ATOM_VESA_DTD_PATCH_BYTES; ++index) {
        timing->new_bytes[index] = v9x_av_dtd_1080[index];
    }
    timing->internal_mode = rom[at + V9X_AV_DTD_INTERNAL];
    timing->width = V9X_AV_1080_WIDTH;
    timing->height = V9X_AV_1080_HEIGHT;
    timing->old_width = v9x_av_word(rom, rom_bytes,
                                    (v9x_u16)(at + V9X_AV_DTD_WIDTH));
    timing->old_height = v9x_av_word(rom, rom_bytes,
                                     (v9x_u16)(at + V9X_AV_DTD_HEIGHT));
    return code;
}

v9x_u16 V9X_LEAF_FAR v9x_atom_vesa_plan_wide(
    const v9x_u8 *rom, v9x_u16 rom_bytes, const v9x_u8 *edid,
    const v9x_u16 *vbe_modes, v9x_u16 vbe_mode_count, v9x_u8 pam1,
    struct v9x_atom_vesa_patch *limit, struct v9x_atom_vesa_patch *timing,
    v9x_u16 *timing_code)
{
    struct v9x_edid_timing preferred;
    struct v9x_av_tables tables;
    v9x_u16 declares_1080 = V9X_FALSE;
    v9x_u16 cap = 0xffffu;
    v9x_u16 widest = 0u;
    v9x_u16 rule_at;
    v9x_u16 rule_width;
    v9x_u16 index;
    v9x_u16 code;

    v9x_av_zero(limit);
    v9x_av_zero(timing);

    code = v9x_av_open(rom, rom_bytes, V9X_AV_DTD_REVISION, &tables);
    if (code == 0u && v9x_edid_parse_timing(edid, &preferred) != V9X_TRUE) {
        code = V9X_ATOM_VESA_NO_EDID;
    }
    if (code == 0u && preferred.pixel_clock_hz <= V9X_AV_LINK_CLOCK_HZ) {
        code = V9X_ATOM_VESA_NOT_NEEDED;
    }
    if (code != 0u) {
        *timing_code = code;
        return code;
    }
    rule_at = v9x_av_find_rule(rom, rom_bytes);
    if (rule_at == 0u) {
        *timing_code = V9X_ATOM_VESA_NO_RULE;
        return V9X_ATOM_VESA_NO_RULE;
    }
    rule_width = v9x_av_word(rom, rom_bytes, rule_at);
    if (rule_width == V9X_AV_RULE_STOCK &&
        v9x_av_offers_wide(rom, rom_bytes, &tables, vbe_modes,
                           vbe_mode_count) == V9X_TRUE) {
        *timing_code = V9X_ATOM_VESA_NOT_NEEDED;
        return V9X_ATOM_VESA_NOT_NEEDED;
    }

    /* First the narrowest declared size whose entry a single link cannot
     * carry, which the new limit must leave out; then the widest that is
     * narrower. */
    for (index = 0u; index < V9X_AV_EDID_STANDARDS; ++index) {
        v9x_u16 width;
        v9x_u16 height;
        v9x_u8 refresh;
        v9x_u16 at;

        if (v9x_av_standard(edid, index, &width, &height, &refresh) ==
                V9X_FALSE || width < V9X_AV_RULE_STOCK) {
            continue;
        }
        if (width == V9X_AV_1080_WIDTH && height == V9X_AV_1080_HEIGHT &&
            refresh == V9X_ATOM_VESA_REFRESH_60) {
            declares_1080 = V9X_TRUE;
        }
        at = v9x_av_dtd_entry(rom, rom_bytes, &tables, width, height,
                              refresh);
        if (at != 0u && width < cap &&
            v9x_av_word(rom, rom_bytes, at) > V9X_AV_LINK_CLOCK) {
            cap = width;
        }
    }
    for (index = 0u; index < V9X_AV_EDID_STANDARDS; ++index) {
        v9x_u16 width;
        v9x_u16 height;
        v9x_u8 refresh;

        if (v9x_av_standard(edid, index, &width, &height, &refresh) ==
                V9X_TRUE &&
            width >= V9X_AV_RULE_STOCK && width < cap && width > widest &&
            v9x_av_dtd_entry(rom, rom_bytes, &tables, width, height,
                             refresh) != 0u) {
            widest = width;
        }
    }

    *timing_code = V9X_ATOM_VESA_NOT_NEEDED;
    if (declares_1080 == V9X_TRUE && V9X_AV_1080_WIDTH < cap) {
        *timing_code = v9x_av_plan_1080(rom, rom_bytes, edid, &tables, pam1,
                                        timing);
        if (*timing_code == V9X_ATOM_VESA_PLANNED &&
            widest < V9X_AV_1080_WIDTH) {
            widest = V9X_AV_1080_WIDTH;
        }
    }

    if (rule_width != V9X_AV_RULE_STOCK &&
        rule_width != (v9x_u16)(widest + 1u)) {
        v9x_av_zero(timing);
        *timing_code = V9X_ATOM_VESA_STALE;
        return V9X_ATOM_VESA_STALE;
    }
    if (widest == 0u) {
        return V9X_ATOM_VESA_NO_LARGER;
    }
    if (v9x_av_place(rom, rule_at, pam1, V9X_ATOM_VESA_LIMIT_BYTES,
                     limit) == V9X_FALSE) {
        v9x_av_zero(timing);
        *timing_code = V9X_ATOM_VESA_SPLIT;
        return V9X_ATOM_VESA_SPLIT;
    }
    v9x_av_put(limit->new_bytes, 0u, (v9x_u16)(widest + 1u));
    limit->width = widest;
    return rule_width == V9X_AV_RULE_STOCK ? V9X_ATOM_VESA_PLANNED
                                           : V9X_ATOM_VESA_ALREADY;
}

v9x_u8 V9X_LEAF_FAR v9x_atom_vesa_pam1(v9x_u16 vendor, v9x_u16 device)
{
    if (vendor != 0x8086u) {
        return 0u;
    }
    switch (device) {
    case 0x0150u:           /* Ivy Bridge: desktop, mobile, server */
    case 0x0154u:
    case 0x0158u:
    case 0x0c00u:           /* Haswell: desktop, mobile, server, ULT */
    case 0x0c04u:
    case 0x0c08u:
    case 0x0a04u:
        return 0x81u;
    case 0x29c0u:           /* G31, G33, P35 */
    case 0x2a00u:           /* GM965 */
        return V9X_AV_PAM1;
    default:
        return 0u;
    }
}

v9x_u8 V9X_LEAF_FAR v9x_atom_vesa_lock(v9x_u16 vendor, v9x_u16 device,
                                       v9x_u16 amd_family)
{
    if (amd_family == 0u) {
        return v9x_atom_vesa_pam1(vendor, device);
    }
    if (amd_family < V9X_AV_AMD_FAMILY_FIRST ||
        amd_family > V9X_AV_AMD_FAMILY_LAST) {
        return 0u;
    }
    return V9X_ATOM_VESA_LOCK_AMD;
}

static v9x_u16 v9x_av_hex(char *text, v9x_u16 at, v9x_u16 value,
                          v9x_u16 digits)
{
    static const char hex[] = "0123456789ABCDEF";

    while (digits != 0u) {
        --digits;
        text[at++] = hex[(value >> (digits * 4u)) & 0x0fu];
    }
    return at;
}

void V9X_LEAF_FAR v9x_atom_vesa_format(
    const struct v9x_atom_vesa_patch *patch, char *text)
{
    v9x_u16 at = 0u;
    v9x_u16 index;

    at = v9x_av_hex(text, at, patch->rom_offset, 4u);
    text[at++] = ' ';
    at = v9x_av_hex(text, at, patch->pam_register, 2u);
    text[at++] = ' ';
    at = v9x_av_hex(text, at, patch->pam_rw, 2u);
    text[at++] = ' ';
    for (index = 0u; index < patch->byte_count; ++index) {
        at = v9x_av_hex(text, at, patch->old_bytes[index], 2u);
    }
    text[at++] = ' ';
    for (index = 0u; index < patch->byte_count; ++index) {
        at = v9x_av_hex(text, at, patch->new_bytes[index], 2u);
    }
    text[at] = '\0';
}
