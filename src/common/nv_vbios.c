/*
 * 1440x900 in an NVIDIA video BIOS's mode table (velocity9x\nv_vbios.h).
 *
 * Reads the image through bounded loops only. LEAFCODE in the 16-bit nvidia
 * driver, beside edid.c, which it calls.
 *
 * The tables, read out of the GT 630's BIOS 70.08.29.00.00 and its code. A
 * size is 9 bytes: width, height, columns, rows less one, character height,
 * the number of its pixel clock in a list, and flags. A mode is 13: its
 * number, a byte not understood, its size's number, its VBE number, kind,
 * planes, bits a pixel, the pitch in eighths, a word and a byte not
 * understood. The code at C000:90EE compares a size with the monitor's:
 * flag 4 asks for no larger, and none asks for the same.
 */
#include "velocity9x/nv_vbios.h"
#include "velocity9x/edid.h"

#define V9X_NV_SIZE_ENTRY_BYTES ((v9x_u16)9u)
#define V9X_NV_MODE_PITCH_AT    ((v9x_u16)8u)
#define V9X_NV_MODES            ((v9x_u16)3u)

/* Shadow RAM's parts, as atom_vesa.h's v9x_atom_vesa_lock names them. */
#define V9X_NV_PAM2_START       ((v9x_u16)0x8000u)
#define V9X_NV_PAM_HALF_BIT     ((v9x_u16)0x4000u)
#define V9X_NV_PAM_LOW_RW       ((v9x_u8)0x03u)
#define V9X_NV_PAM_HIGH_RW      ((v9x_u8)0x30u)
/* A 4 KiB page, the smallest thing opened. */
#define V9X_NV_PAGE_MASK        ((v9x_u16)0xf000u)

/* 1600x1200, 200 columns, 75 rows of 16, clock 19h; the flags stay. */
static const v9x_u8 v9x_nv_size_old[9] = {
    0x40u, 0x06u, 0xb0u, 0x04u, 0xc8u, 0x4au, 0x10u, 0x19u, 0x05u
};
/* 1440x900, 180 columns, 56 rows of 16, clock 24h: 106.47 MHz in the list,
 * where 1440x900 at 60 Hz is 106.5. */
static const v9x_u8 v9x_nv_size_new[9] = {
    0xa0u, 0x05u, 0x84u, 0x03u, 0xb4u, 0x37u, 0x10u, 0x24u, 0x05u
};

/*
 * 1600x1200's CRTC set, and one made of the monitor's own timing, 1904 by 934
 * in all, syncs at 1520 and 903. The code at C000:9042 runs the script at
 * C000:9AB3 over a set: two fields of the miscellaneous output register and
 * two bits of SR01, then CR00-06, 10h, 12h, 15h and 16h whole, then the bits
 * past those from the lowest up: CR11 3:0, CR17 3:2, CR09 5 and 7, CR1A 3,
 * CR07 3:0 and 7:5, then NVIDIA's own, CR28 to CR2B 1:0, CR2C 1:0, CR2E and
 * CR38 2:0, CR2D 0, CR3A and CR3D 2:0.
 */
static const v9x_u8 v9x_nv_crtc_old[17] = {
    0x12u, 0x03u, 0xc7u, 0xc7u, 0x87u, 0xd1u, 0x09u, 0xe0u, 0xb1u,
    0xafu, 0xafu, 0xe1u, 0x04u, 0x00u, 0x01u, 0x24u, 0x13u
};
static const v9x_u8 v9x_nv_crtc_new[17] = {
    0x16u, 0xe9u, 0xb3u, 0xb3u, 0x8du, 0xbeu, 0x91u, 0xa4u, 0x87u,
    0x83u, 0x83u, 0xa5u, 0x4du, 0xfeu, 0xc0u, 0x00u, 0x00u
};

/* The three modes that name size 19h: 145h, 146h and 14Ah. The byte after
 * the number and the last three are left out of the comparison. */
static const v9x_u8 v9x_nv_modes[3][8] = {
    { 0x45u, 0x00u, 0x19u, 0x45u, 0x01u, 0x06u, 0x01u, 0x08u },
    { 0x46u, 0x00u, 0x19u, 0x46u, 0x01u, 0x07u, 0x01u, 0x10u },
    { 0x4au, 0x00u, 0x19u, 0x4au, 0x01u, 0x08u, 0x01u, 0x20u }
};
/* Their pitches in eighths, before and after. */
static const v9x_u16 v9x_nv_pitch_old[3] = { 0x00c8u, 0x0190u, 0x0320u };
static const v9x_u16 v9x_nv_pitch_new[3] = { 0x00b4u, 0x0168u, 0x02d0u };

static void v9x_nv_zero(struct v9x_atom_vesa_patch *patch)
{
    v9x_u8 *clear = (v9x_u8 *)patch;
    v9x_u16 index;

    for (index = 0u; index < (v9x_u16)sizeof(*patch); ++index) {
        clear[index] = 0u;
    }
}

static v9x_u16 v9x_nv_same(const v9x_u8 *rom, const v9x_u8 *want,
                           v9x_u16 bytes, v9x_u16 skip)
{
    v9x_u16 index;

    for (index = 0u; index < bytes; ++index) {
        if (index != skip && rom[index] != want[index]) {
            return V9X_FALSE;
        }
    }
    return V9X_TRUE;
}

/* The one place that holds a pattern, 0 when none or two do. want and other
 * are the same entry before and after the patch. */
static v9x_u16 v9x_nv_find(const v9x_u8 *rom, v9x_u16 rom_bytes,
                           const v9x_u8 *want, const v9x_u8 *other,
                           v9x_u16 bytes, v9x_u16 skip)
{
    v9x_u16 found = 0u;
    v9x_u16 at;

    for (at = 1u; at < (v9x_u16)(rom_bytes - V9X_NV_VBIOS_CRTC_BYTES);
         ++at) {
        if (v9x_nv_same(&rom[at], want, bytes, skip) == V9X_TRUE ||
            v9x_nv_same(&rom[at], other, bytes, skip) == V9X_TRUE) {
            if (found != 0u) {
                return 0u;
            }
            found = at;
        }
    }
    return found;
}

/* Where a part goes and what is there. V9X_FALSE when it crosses a page. */
static v9x_u16 v9x_nv_place(const v9x_u8 *rom, v9x_u16 at, v9x_u8 lock,
                            v9x_u16 bytes,
                            struct v9x_atom_vesa_patch *patch)
{
    v9x_u16 index;

    if (((at ^ (v9x_u16)(at + bytes - 1u)) & V9X_NV_PAGE_MASK) != 0u) {
        return V9X_FALSE;
    }
    patch->rom_offset = at;
    patch->byte_count = bytes;
    patch->pam_register = (v9x_u8)(at < V9X_NV_PAM2_START ? lock : lock + 1u);
    if (lock == V9X_ATOM_VESA_LOCK_AMD) {
        patch->pam_rw = V9X_ATOM_VESA_LOCK_AMD_RW;
    } else {
        patch->pam_rw = (at & V9X_NV_PAM_HALF_BIT) != 0u
                            ? V9X_NV_PAM_HIGH_RW : V9X_NV_PAM_LOW_RW;
    }
    patch->width = V9X_NV_VBIOS_WIDTH;
    patch->height = V9X_NV_VBIOS_HEIGHT;
    for (index = 0u; index < bytes; ++index) {
        patch->old_bytes[index] = rom[at + index];
    }
    return V9X_TRUE;
}

v9x_u16 V9X_LEAF_FAR v9x_nv_vbios_plan(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                       const v9x_u8 *edid, v9x_u8 lock,
                                       struct v9x_atom_vesa_patch *parts)
{
    struct v9x_edid_timing timing;
    v9x_u16 changed = 0u;
    v9x_u16 part;
    v9x_u16 index;
    v9x_u16 at;
    v9x_u16 code = V9X_ATOM_VESA_PLANNED;

    for (part = 0u; part < V9X_NV_VBIOS_PARTS; ++part) {
        v9x_nv_zero(&parts[part]);
    }
    if (rom_bytes < 0x4000u || rom[0] != 0x55u || rom[1] != 0xaau) {
        return V9X_ATOM_VESA_NOT_ROM;
    }
    if (v9x_edid_parse_timing(edid, &timing) != V9X_TRUE) {
        return V9X_ATOM_VESA_NO_EDID;
    }
    if (timing.h_active != V9X_NV_VBIOS_WIDTH ||
        timing.v_active != V9X_NV_VBIOS_HEIGHT) {
        return V9X_ATOM_VESA_NOT_NEEDED;
    }

    /* The size last: 1600x1200, or 1440x900 in its place. A BIOS with a
     * 1440x900 of its own holds both, or one that is not ours. */
    at = v9x_nv_find(rom, rom_bytes, v9x_nv_size_old, v9x_nv_size_new,
                     V9X_NV_SIZE_ENTRY_BYTES, V9X_NV_SIZE_ENTRY_BYTES);
    if (at == 0u) {
        code = V9X_ATOM_VESA_NO_TABLE;
    } else if (v9x_nv_place(rom, at, lock, V9X_NV_VBIOS_SIZE_BYTES,
                            &parts[V9X_NV_VBIOS_PART_SIZE]) == V9X_FALSE) {
        code = V9X_ATOM_VESA_SPLIT;
    }
    for (index = 0u; index < V9X_NV_VBIOS_SIZE_BYTES; ++index) {
        parts[V9X_NV_VBIOS_PART_SIZE].new_bytes[index] =
            v9x_nv_size_new[index];
    }

    if (code == V9X_ATOM_VESA_PLANNED) {
        at = v9x_nv_find(rom, rom_bytes, v9x_nv_crtc_old, v9x_nv_crtc_new,
                         V9X_NV_VBIOS_CRTC_BYTES, V9X_NV_VBIOS_CRTC_BYTES);
        if (at == 0u) {
            code = V9X_ATOM_VESA_NO_TABLE;
        } else if (v9x_nv_place(rom, at, lock, V9X_NV_VBIOS_CRTC_BYTES,
                                &parts[V9X_NV_VBIOS_PART_CRTC]) ==
                   V9X_FALSE) {
            code = V9X_ATOM_VESA_SPLIT;
        }
        for (index = 0u; index < V9X_NV_VBIOS_CRTC_BYTES; ++index) {
            parts[V9X_NV_VBIOS_PART_CRTC].new_bytes[index] =
                v9x_nv_crtc_new[index];
        }
    }

    for (part = 0u; part < V9X_NV_MODES && code == V9X_ATOM_VESA_PLANNED;
         ++part) {
        v9x_u16 pitch;

        at = v9x_nv_find(rom, rom_bytes, v9x_nv_modes[part],
                         v9x_nv_modes[part], 8u, 1u);
        if (at == 0u) {
            code = V9X_ATOM_VESA_NO_SLOT;
            break;
        }
        at = (v9x_u16)(at + V9X_NV_MODE_PITCH_AT);
        pitch = (v9x_u16)(rom[at] | ((v9x_u16)rom[at + 1u] << 8));
        if (pitch != v9x_nv_pitch_old[part] &&
            pitch != v9x_nv_pitch_new[part]) {
            code = V9X_ATOM_VESA_NO_SLOT;
        } else if (v9x_nv_place(rom, at, lock, V9X_NV_VBIOS_PITCH_BYTES,
                                &parts[part]) == V9X_FALSE) {
            code = V9X_ATOM_VESA_SPLIT;
        }
        parts[part].new_bytes[0] = (v9x_u8)(v9x_nv_pitch_new[part] & 0xffu);
        parts[part].new_bytes[1] = (v9x_u8)(v9x_nv_pitch_new[part] >> 8);
    }

    if (code != V9X_ATOM_VESA_PLANNED) {
        for (part = 0u; part < V9X_NV_VBIOS_PARTS; ++part) {
            v9x_nv_zero(&parts[part]);
        }
        return code;
    }
    for (part = 0u; part < V9X_NV_VBIOS_PARTS; ++part) {
        for (index = 0u; index < parts[part].byte_count; ++index) {
            if (parts[part].old_bytes[index] !=
                parts[part].new_bytes[index]) {
                changed = 1u;
            }
        }
    }
    return changed != 0u ? V9X_ATOM_VESA_PLANNED : V9X_ATOM_VESA_ALREADY;
}
