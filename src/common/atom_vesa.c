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

/* Data table `index`: its offset when it exists at revision 1.1 and lies
 * wholly inside the image, else 0. *size gets its size. */
static v9x_u16 v9x_av_table(const v9x_u8 *rom, v9x_u16 rom_bytes,
                            v9x_u16 data_list, v9x_u16 index, v9x_u16 *size)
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
        rom[at + 3u] != V9X_AV_CONTENT_REVISION) {
        return 0u;
    }
    return at;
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
    v9x_u16 header;
    v9x_u16 data_list;
    v9x_u16 vesa_at;
    v9x_u16 vesa_size;
    v9x_u16 lut_at;
    v9x_u16 lut_size;
    v9x_u16 entries_at;
    v9x_u16 count;
    v9x_u16 index;
    v9x_u16 best = V9X_AV_NONE;
    v9x_u32 best_area = 0ul;

    for (index = 0u; index < (v9x_u16)sizeof(*patch); ++index) {
        clear[index] = 0u;
    }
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
                           V9X_AV_TABLE_VESA_TIMING, &vesa_size);
    lut_at = v9x_av_table(rom, rom_bytes, data_list, V9X_AV_TABLE_VESA_LUT,
                          &lut_size);
    if (vesa_at == 0u || lut_at == 0u) {
        return V9X_ATOM_VESA_NO_TABLE;
    }

    /* The polarity bits of an analog or composite descriptor mean
     * something else (edid.h), and a monitor this route serves is a
     * digital or a VGA one with separate syncs. */
    if (v9x_edid_parse_timing(edid, &timing) != V9X_TRUE ||
        (timing.flags & V9X_EDID_TIMING_DIGITAL_SEPARATE) == 0u) {
        return V9X_ATOM_VESA_NO_EDID;
    }
    v9x_av_build(&timing, new_bytes);

    entries_at = (v9x_u16)(vesa_at + V9X_AV_TABLE_HEADER);
    count = (v9x_u16)((vesa_size - V9X_AV_TABLE_HEADER) >>
                      V9X_AV_ENTRY_SHIFT);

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
        v9x_u16 internal = v9x_av_internal(rom, rom_bytes, lut_at, lut_size,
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
    for (index = 0u; index < V9X_ATOM_VESA_PATCH_BYTES; ++index) {
        at = v9x_av_hex(text, at, patch->old_bytes[index], 2u);
    }
    text[at++] = ' ';
    for (index = 0u; index < V9X_ATOM_VESA_PATCH_BYTES; ++index) {
        at = v9x_av_hex(text, at, patch->new_bytes[index], 2u);
    }
    text[at] = '\0';
}
