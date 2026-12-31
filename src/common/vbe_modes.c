#include "velocity9x/vbe_modes.h"

/* Canonical masks for a baseline row, whose depth is all the driver knows
 * about it: 8 bpp is palettized, 16 bpp is the 5:6:5 the driver programs, and
 * 24/32 bpp is byte-per-channel with blue in the low byte. A scanned row
 * overwrites these with what the BIOS reported.
 *
 * The 24-bpp arm can only be reached by a family baseline row, since admission
 * refuses scanned 24-bpp modes, and no family ships one. It stays so that the
 * function is total over the depths a row can name rather than silently
 * palettizing one. */
static void v9x_canonical_masks(v9x_u16 bits_per_pixel,
                                struct v9x_mode_masks *out)
{
    if (bits_per_pixel == 16u) {
        out->red = 0x0000f800ul;
        out->green = 0x000007e0ul;
        out->blue = 0x0000001ful;
    } else if (bits_per_pixel == 24u || bits_per_pixel == 32u) {
        out->red = 0x00ff0000ul;
        out->green = 0x0000ff00ul;
        out->blue = 0x000000fful;
    } else {
        out->red = 0ul;
        out->green = 0ul;
        out->blue = 0ul;
    }
}

/*
 * The VESA 15/16 bpp mode pairs, low member first.
 *
 * From the VESA BIOS Extension mode numbers, which fix these and nothing
 * beyond 0x11B - the numbering above that is a BIOS's own and pairs nothing.
 * 320x200 is here although no family table ships it, so that the function is
 * complete over the standard numbering rather than over this project's
 * current tables.
 */
static const v9x_u16 v9x_vbe_555_pairs[][2] = {
    { 0x010du, 0x010eu },   /*  320x200  */
    { 0x0110u, 0x0111u },   /*  640x480  */
    { 0x0113u, 0x0114u },   /*  800x600  */
    { 0x0116u, 0x0117u },   /* 1024x768  */
    { 0x0119u, 0x011au }    /* 1280x1024 */
};

v9x_u16 V9X_LEAF_FAR v9x_vbe_mode_555(v9x_u16 vbe_mode)
{
    v9x_u16 index;
    v9x_u16 count = (v9x_u16)(sizeof(v9x_vbe_555_pairs) /
                              sizeof(v9x_vbe_555_pairs[0]));

    for (index = 0u; index < count; ++index) {
        if (v9x_vbe_555_pairs[index][1] == vbe_mode) {
            return v9x_vbe_555_pairs[index][0];
        }
    }
    return 0u;
}

/* The stride a linear-framebuffer mode set produces: the VBE 3 field when
 * reported, BytesPerScanLine otherwise (see v9x_vbe_mode_summary). */
static v9x_u16 v9x_vbe_summary_stride(const struct v9x_vbe_mode_summary *summary)
{
    if (summary->lin_bytes_per_scan_line != 0u) {
        return summary->lin_bytes_per_scan_line;
    }
    return summary->bytes_per_scan_line;
}

/* Two bytes a pixel with 5-bit red, green and blue at 10, 5 and 0 (5:5:5),
 * or with the 6-bit green of 5:6:5, as the VBE channel fields say. */
static int v9x_vbe_summary_is_16bit(const struct v9x_vbe_mode_summary *summary,
                                    v9x_u16 green_bits)
{
    return v9x_vbe_storage_bits(summary->bits_per_pixel) == 16u &&
           summary->red_mask_size == 5u &&
           summary->red_field_position == 5u + green_bits &&
           summary->green_mask_size == green_bits &&
           summary->green_field_position == 5u &&
           summary->blue_mask_size == 5u &&
           summary->blue_field_position == 0u;
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_sibling_555(v9x_u16 vbe_mode,
                            const struct v9x_vbe_scan_entry *entries,
                            v9x_u16 count)
{
    const struct v9x_vbe_mode_summary *own = 0;
    v9x_u16 standard;
    v9x_u16 index;

    standard = v9x_vbe_mode_555(vbe_mode);
    if (standard != 0u) {
        return standard;
    }
    if (entries == 0) {
        return 0u;
    }

    /* The mode itself has to be in the scan, and 5:6:5: the twin is matched
     * against what the BIOS said about it, not against the driver's row,
     * whose pitch a family may have widened since. */
    for (index = 0u; index < count; ++index) {
        if (entries[index].mode_number == vbe_mode) {
            own = &entries[index].summary;
            break;
        }
    }
    if (own == 0 || !v9x_vbe_summary_is_16bit(own, 6u)) {
        return 0u;
    }

    for (index = 0u; index < count; ++index) {
        const struct v9x_vbe_mode_summary *twin = &entries[index].summary;

        if (entries[index].mode_number == vbe_mode) {
            continue;
        }
        if ((twin->attributes & (V9X_VBE_ATTR_SUPPORTED |
                                 V9X_VBE_ATTR_LINEAR)) !=
            (V9X_VBE_ATTR_SUPPORTED | V9X_VBE_ATTR_LINEAR)) {
            continue;
        }
        if (twin->width == own->width && twin->height == own->height &&
            v9x_vbe_summary_stride(twin) == v9x_vbe_summary_stride(own) &&
            v9x_vbe_summary_is_16bit(twin, 5u)) {
            return entries[index].mode_number;
        }
    }
    return 0u;
}

v9x_u16 V9X_LEAF_FAR v9x_highcolor_resolve(v9x_u16 setting, v9x_u16 d3d_state,
                              v9x_u16 engine_wants_555)
{
    if (setting == V9X_HIGHCOLOR_555 || setting == V9X_HIGHCOLOR_565) {
        return setting;
    }
    /*
     * THE ENGINE IS ASKED, rather than the word HARDWARE being taken to mean
     * 5:5:5.
     *
     * It meant that while there was one hardware engine. The ViRGE's S3D unit
     * wants 5:5:5 and this returned it for HARDWARE alone, which was correct
     * and indistinguishable from the general rule. Gen3 is the second engine
     * and wants 5:6:5 - every surface measured on it is 565, including the
     * fill words, the probes and the conversion fitted across 24 channels -
     * so a Gen3 machine would have had its desktop switched to 555 underneath
     * streams built for 565.
     *
     * The caller supplies the answer because it is a fact about silicon, and
     * this file is policy. An engine nobody has asked about gets 5:6:5, which
     * is what an unresolved machine had before any of this existed.
     */
    if (d3d_state != V9X_D3D_STATE_HARDWARE) {
        return V9X_HIGHCOLOR_565;
    }
    return engine_wants_555 != V9X_FALSE ? V9X_HIGHCOLOR_555
                                         : V9X_HIGHCOLOR_565;
}

void V9X_LEAF_FAR v9x_mode_masks_555(struct v9x_mode_masks *out)
{
    if (out == 0) {
        return;
    }
    out->red = 0x00007c00ul;
    out->green = 0x000003e0ul;
    out->blue = 0x0000001ful;
}

void V9X_LEAF_FAR v9x_mode_english(v9x_u16 width, short *low, short *high)
{
    v9x_u16 value;

    if (low == 0 || high == 0) {
        return;
    }
    /* Rounded up, not to nearest: at 1024 the two differ (406.4) and the
     * shipped tables say 407, so the ceiling is what reproduces them.
     * The leaf helpers keep it off clibc's _TEXT routines (leaf16.h); the
     * quotient is at most (65535 * 254 + 639) / 640 = 26010, inside the
     * 16 bits the divide requires. */
    value = V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16(width, 254u) + 639ul, 640u);
    *low = (short)value;
    *high = (short)(value / 2u);
}

/* The padding and the smallest pitch it applies to; see vbe_modes.h. */
#define V9X_MODE_UNALIAS_PAD_BYTES  64u
#define V9X_MODE_UNALIAS_MIN_PITCH  1024u

v9x_u16 V9X_LEAF_FAR v9x_mode_pitch_unaliased(v9x_u16 bits_per_pixel, v9x_u16 pitch)
{
    if (bits_per_pixel != 16u || pitch < V9X_MODE_UNALIAS_MIN_PITCH ||
        (pitch & (pitch - 1u)) != 0u) {
        return pitch;
    }
    return (v9x_u16)(pitch + V9X_MODE_UNALIAS_PAD_BYTES);
}

/* The row granule; see vbe_modes.h. */
#define V9X_MODE_ROW_GRANULE_BYTES 256u

v9x_u16 V9X_LEAF_FAR v9x_mode_pitch_round_256(v9x_u16 bits_per_pixel, v9x_u16 pitch)
{
    if (bits_per_pixel != 8u && bits_per_pixel != 16u &&
        bits_per_pixel != 32u) {
        return pitch;
    }
    if (pitch > (v9x_u16)(0xffffu - (V9X_MODE_ROW_GRANULE_BYTES - 1u))) {
        return pitch;
    }
    return (v9x_u16)((pitch + (V9X_MODE_ROW_GRANULE_BYTES - 1u)) &
                     (v9x_u16)~(V9X_MODE_ROW_GRANULE_BYTES - 1u));
}

v9x_u16 V9X_LEAF_FAR v9x_mode_pitch_by_rule(v9x_u16 rule, v9x_u16 family_unalias,
                                            v9x_u16 bits_per_pixel, v9x_u16 pitch)
{
    if (rule == V9X_HW16_PITCH_ROUND_256) {
        return v9x_mode_pitch_round_256(bits_per_pixel, pitch);
    }
    if (rule != 0u || family_unalias == 0u) {
        return pitch;
    }
    return v9x_mode_pitch_unaliased(bits_per_pixel, pitch);
}

void V9X_LEAF_FAR v9x_mode_rows_pitch_by_rule(V9X_HW16_MODE *rows, v9x_u16 count,
                                              v9x_u16 rule, v9x_u16 family_unalias)
{
    v9x_u16 index;

    for (index = 0u; index < count; ++index) {
        rows[index].pitch = v9x_mode_pitch_by_rule(
            rule, family_unalias, rows[index].bits_per_pixel,
            rows[index].pitch);
    }
}

/* DPMI 0800h maps whole pages, and the map sizes the families carry are all
 * 64 KiB multiples; the retry ladder stays on the same granule. */
#define V9X_VBE_MAP_GRANULE 0x00010000ul

v9x_u32 V9X_LEAF_FAR v9x_vbe_map_floor_bytes(const V9X_HW16_MODE *table, v9x_u16 count)
{
    v9x_u32 largest = 0ul;
    v9x_u16 index;

    for (index = 0u; index < count; ++index) {
        v9x_u32 bytes = V9X_LEAF_MUL16(table[index].pitch,
                                       table[index].height);

        if (bytes > largest) {
            largest = bytes;
        }
    }
    return (largest + (V9X_VBE_MAP_GRANULE - 1ul)) &
           ~(V9X_VBE_MAP_GRANULE - 1ul);
}

v9x_u32 V9X_LEAF_FAR v9x_vbe_map_retry_bytes(v9x_u32 tried_bytes, v9x_u32 floor_bytes)
{
    v9x_u32 half = (tried_bytes >> 1) & ~(V9X_VBE_MAP_GRANULE - 1ul);

    /* No floor means no table to size from, and a guess could leave the
     * active mode outside its own mapping. */
    if (floor_bytes == 0ul || floor_bytes >= tried_bytes) {
        return 0ul;
    }
    if (half >= floor_bytes) {
        return half;
    }
    return floor_bytes;
}

/* The stride a mode set with the linear bit actually produces. */
static v9x_u16 v9x_effective_stride(const struct v9x_vbe_mode_summary *summary)
{
    return summary->lin_bytes_per_scan_line != 0u
               ? summary->lin_bytes_per_scan_line
               : summary->bytes_per_scan_line;
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_scan_admit(const struct v9x_vbe_scan_entry *entry,
                           v9x_u32 vram_bytes)
{
    return v9x_vbe_scan_admit_flags(entry, vram_bytes, 0u);
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_scan_admit_flags(const struct v9x_vbe_scan_entry *entry,
                                 v9x_u32 vram_bytes, v9x_u16 admit_flags)
{
    const struct v9x_vbe_mode_summary *summary;
    v9x_u16 stride;
    v9x_u32 visible;
    v9x_u32 red;
    v9x_u32 green;
    v9x_u32 blue;

    if (entry == 0) {
        return V9X_VBE_ADMIT_UNSUPPORTED;
    }
    summary = &entry->summary;
    /*
     * The drivability rules, decomposed so a refusal names the rule. The
     * fields and order are v9x_vbe_mode_summary_is_drivable's, and the host
     * suite pins admit == OK exactly where is_drivable and the rules below
     * all pass, so the two cannot drift apart silently.
     */
    if ((summary->attributes & V9X_VBE_ATTR_SUPPORTED) == 0u ||
        summary->width == 0u || summary->height == 0u ||
        summary->bits_per_pixel == 0u || summary->bytes_per_scan_line == 0u) {
        return V9X_VBE_ADMIT_UNSUPPORTED;
    }
    /* The two aperture rules: how a tier-0 family finds its framebuffer. A
     * family that finds it itself has nothing to learn from either, and the
     * S3 BIOSes answer neither (see V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN). */
    if ((admit_flags & V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN) == 0u &&
        (summary->attributes & V9X_VBE_ATTR_LINEAR) == 0u) {
        return V9X_VBE_ADMIT_NON_LINEAR;
    }
    if (summary->memory_model != V9X_VBE_MODEL_PACKED_PIXEL &&
        summary->memory_model != V9X_VBE_MODEL_DIRECT_COLOR) {
        return V9X_VBE_ADMIT_MEMORY_MODEL;
    }
    if ((admit_flags & V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN) == 0u &&
        summary->phys_base < V9X_VBE_MIN_PHYS_BASE) {
        return V9X_VBE_ADMIT_PHYS_BASE;
    }
    /*
     * The depths this driver can lay out: 8, 16 and 32.
     *
     * 24 is missing on purpose. It divides into whole bytes and the parser
     * derives its depths perfectly well, but display16 has never drawn a
     * 24-bpp surface - no family baseline table has such a row, ddi.c splits
     * three ways on 8/16/else, and the DIB Engine has no 24/32 surface flag to
     * set. Admitting one here would offer a mode the blitters cannot draw,
     * which is worse than not offering it, so 24-bpp bring-up is its own piece
     * of work. QEMU std-vga publishes 24-bpp modes, so this is the common case
     * rather than a corner: see docs\plans\dynamic-vbe-pipeline.md.
     */
    if (summary->bits_per_pixel != 8u && summary->bits_per_pixel != 16u &&
        summary->bits_per_pixel != 32u) {
        return V9X_VBE_ADMIT_DEPTH;
    }
    if (summary->width > V9X_MODE_MAX_DIMENSION ||
        summary->height > V9X_MODE_MAX_DIMENSION) {
        return V9X_VBE_ADMIT_GEOMETRY;
    }

    stride = v9x_effective_stride(summary);
    if (stride == 0u) {
        return V9X_VBE_ADMIT_STRIDE;
    }
    /*
     * The stride has to cover the pixels. A BIOS reporting a stride narrower
     * than width * bytes-per-pixel is describing a surface the driver would
     * draw off the end of every scan line.
     */
    if ((v9x_u32)stride <
        V9X_LEAF_MUL16(summary->width, summary->bits_per_pixel / 8u)) {
        return V9X_VBE_ADMIT_STRIDE;
    }

    /* stride is already 16-bit, so only the product can overflow. */
    visible = V9X_LEAF_MUL16(stride, summary->height);
    if (vram_bytes != 0ul && visible > vram_bytes) {
        return V9X_VBE_ADMIT_VRAM;
    }

    /* 8 bpp is palettized and has no mask to express; every other depth must
     * have one, or the row could not be published to DirectDraw. */
    if (summary->bits_per_pixel != 8u &&
        v9x_vbe_masks_to_bits(summary, &red, &green, &blue) == V9X_FALSE) {
        return V9X_VBE_ADMIT_LAYOUT;
    }
    return V9X_VBE_ADMIT_OK;
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_scan_accept(const struct v9x_vbe_scan_entry *entry,
                            v9x_u32 vram_bytes)
{
    return v9x_vbe_scan_admit(entry, vram_bytes) == V9X_VBE_ADMIT_OK
               ? V9X_TRUE
               : V9X_FALSE;
}

/* Fill one table row and its masks from a scanned mode. */
static void v9x_row_from_scan(const struct v9x_vbe_scan_entry *entry,
                              V9X_HW16_MODE *row,
                              struct v9x_mode_masks *mask)
{
    const struct v9x_vbe_mode_summary *summary = &entry->summary;

    row->width = summary->width;
    row->height = summary->height;
    row->bits_per_pixel = summary->bits_per_pixel;
    row->pitch = v9x_effective_stride(summary);
    row->vbe_mode = entry->mode_number;
    v9x_mode_english(summary->width, &row->english_low, &row->english_high);

    if (summary->bits_per_pixel == 8u ||
        v9x_vbe_masks_to_bits(summary, &mask->red, &mask->green,
                              &mask->blue) == V9X_FALSE) {
        v9x_canonical_masks(summary->bits_per_pixel, mask);
    }
}

/* Index of the row with this geometry and depth, or count when absent. */
static v9x_u16 v9x_find_row(const V9X_HW16_MODE *table, v9x_u16 count,
                            v9x_u16 width, v9x_u16 height, v9x_u16 bpp)
{
    v9x_u16 index;

    for (index = 0u; index < count; ++index) {
        if (table[index].width == width && table[index].height == height &&
            table[index].bits_per_pixel == bpp) {
            return index;
        }
    }
    return count;
}

/* Does a sort before b, by depth then width then height? */
static v9x_u16 v9x_row_precedes(const V9X_HW16_MODE *a,
                                const V9X_HW16_MODE *b)
{
    if (a->bits_per_pixel != b->bits_per_pixel) {
        return a->bits_per_pixel < b->bits_per_pixel ? V9X_TRUE : V9X_FALSE;
    }
    if (a->width != b->width) {
        return a->width < b->width ? V9X_TRUE : V9X_FALSE;
    }
    return a->height < b->height ? V9X_TRUE : V9X_FALSE;
}

/* Tally one admission outcome, when the caller asked for tallies at all. */
static void v9x_count_reason(v9x_u16 *reason_counts, v9x_u16 reason)
{
    if (reason_counts != 0 && reason < V9X_VBE_ADMIT_REASON_COUNT) {
        ++reason_counts[reason];
    }
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_build_mode_table(
    const V9X_HW16_MODE *baseline, v9x_u16 baseline_count,
    const struct v9x_vbe_scan_entry *scanned, v9x_u16 scanned_count,
    v9x_u32 vram_bytes,
    V9X_HW16_MODE *table, struct v9x_mode_masks *masks,
    v9x_u16 capacity, v9x_u16 *dropped)
{
    return v9x_vbe_build_mode_table_ex(baseline, baseline_count,
                                       scanned, scanned_count, vram_bytes, 0u,
                                       0, table, masks, capacity, dropped, 0);
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_build_mode_table_ex(
    const V9X_HW16_MODE *baseline, v9x_u16 baseline_count,
    const struct v9x_vbe_scan_entry *scanned, v9x_u16 scanned_count,
    v9x_u32 vram_bytes, v9x_u16 admit_flags, v9x_vbe_distrust_fn distrust,
    V9X_HW16_MODE *table, struct v9x_mode_masks *masks,
    v9x_u16 capacity, v9x_u16 *dropped, v9x_u16 *reason_counts)
{
    v9x_u16 count = 0u;
    v9x_u16 appended_from;
    v9x_u16 index;
    v9x_u16 lost = 0u;

    if (dropped != 0) {
        *dropped = 0u;
    }
    if (reason_counts != 0) {
        for (index = 0u; index < V9X_VBE_ADMIT_REASON_COUNT; ++index) {
            reason_counts[index] = 0u;
        }
    }
    if (table == 0 || masks == 0 || capacity == 0u) {
        return 0u;
    }

    /* The baseline block, verbatim and in order. */
    if (baseline != 0) {
        for (index = 0u; index < baseline_count && count < capacity; ++index) {
            table[count] = baseline[index];
            v9x_canonical_masks(baseline[index].bits_per_pixel, &masks[count]);
            ++count;
        }
        if (index < baseline_count) {
            lost = (v9x_u16)(baseline_count - index);
        }
    }
    appended_from = count;

    if (scanned == 0) {
        if (dropped != 0) {
            *dropped = lost;
        }
        return count;
    }

    for (index = 0u; index < scanned_count; ++index) {
        V9X_HW16_MODE row;
        struct v9x_mode_masks mask;
        v9x_u16 existing;
        v9x_u16 at;
        v9x_u16 reason;

        reason = v9x_vbe_scan_admit_flags(&scanned[index], vram_bytes,
                                          admit_flags);
        if (reason != V9X_VBE_ADMIT_OK) {
            v9x_count_reason(reason_counts, reason);
            continue;
        }
        /* The family's distrust predicate can only narrow: it runs after the
         * generic rules and its refusal carries its own reason. */
        if (distrust != 0 && distrust(&scanned[index]) == V9X_TRUE) {
            v9x_count_reason(reason_counts, V9X_VBE_ADMIT_KNOWN_DEFECT);
            continue;
        }
        v9x_row_from_scan(&scanned[index], &row, &mask);

        /*
         * Already in the table? Take the BIOS's mode number, stride and masks
         * onto the existing row rather than adding a second row for a mode the
         * list already offers. A baseline row updated this way is one whose
         * hand-typed stride can no longer disagree with the hardware.
         *
         * The geometry and the English values are identical by construction,
         * so only these three fields move.
         */
        existing = v9x_find_row(table, count, row.width, row.height,
                                row.bits_per_pixel);
        if (existing < count) {
            table[existing].pitch = row.pitch;
            table[existing].vbe_mode = row.vbe_mode;
            masks[existing] = mask;
            v9x_count_reason(reason_counts, V9X_VBE_ADMIT_DUPLICATE);
            continue;
        }

        if (count >= capacity) {
            ++lost;
            v9x_count_reason(reason_counts, V9X_VBE_ADMIT_TABLE_FULL);
            continue;
        }
        v9x_count_reason(reason_counts, V9X_VBE_ADMIT_OK);

        /* Insert into the appended region only, keeping it sorted. The
         * baseline block above it is deliberately left as the family wrote
         * it. */
        at = count;
        while (at > appended_from &&
               v9x_row_precedes(&row, &table[at - 1u]) == V9X_TRUE) {
            table[at] = table[at - 1u];
            masks[at] = masks[at - 1u];
            --at;
        }
        table[at] = row;
        masks[at] = mask;
        ++count;
    }

    if (dropped != 0) {
        *dropped = lost;
    }
    return count;
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_controller_scan_usable(v9x_u16 version, v9x_u16 admit_flags)
{
    if (version >= V9X_VBE_VERSION_2_0) {
        return V9X_TRUE;
    }
    if (version >= V9X_VBE_VERSION_1_2 &&
        (admit_flags & V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN) != 0u) {
        return V9X_TRUE;
    }
    return V9X_FALSE;
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_scan_may_append(v9x_u16 version)
{
    return version >= V9X_VBE_VERSION_2_0 ? V9X_TRUE : V9X_FALSE;
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_publish_rows(
    const V9X_HW16_MODE *table, v9x_u16 count, v9x_u16 baseline_rows,
    const struct v9x_vbe_scan_entry *scanned, v9x_u16 scanned_count,
    v9x_u32 vram_bytes, v9x_u16 admit_flags, v9x_u16 scan_trustworthy,
    v9x_u8 *publication, v9x_u16 *first_published)
{
    v9x_u16 index;
    v9x_u16 published = 0u;
    v9x_u16 first = 0u;
    v9x_u16 hiding;

    if (first_published != 0) {
        *first_published = 0u;
    }
    if (table == 0 || publication == 0) {
        return 0u;
    }

    /* Hiding needs a scan the caller vouches for and that says something. An
     * absent, refused or empty scan contradicts nothing, so everything stays
     * published exactly as the static path publishes it. */
    hiding = (scan_trustworthy == V9X_TRUE && scanned != 0 &&
              scanned_count != 0u)
                 ? V9X_TRUE
                 : V9X_FALSE;

    for (index = 0u; index < count; ++index) {
        v9x_u16 hide = V9X_FALSE;

        if (hiding == V9X_TRUE && index < baseline_rows) {
            /* A baseline row is scan-contradicted when no admitted record
             * describes its geometry at its storage depth. Its slot, order
             * and masks stay; only publication is withdrawn. */
            v9x_u16 scan;

            hide = V9X_TRUE;
            for (scan = 0u; scan < scanned_count; ++scan) {
                const struct v9x_vbe_mode_summary *summary =
                    &scanned[scan].summary;

                if (summary->width == table[index].width &&
                    summary->height == table[index].height &&
                    summary->bits_per_pixel == table[index].bits_per_pixel &&
                    v9x_vbe_scan_admit_flags(&scanned[scan], vram_bytes,
                                             admit_flags) ==
                        V9X_VBE_ADMIT_OK) {
                    hide = V9X_FALSE;
                    break;
                }
            }
        }
        if (hide == V9X_TRUE) {
            publication[index] = V9X_MODE_PUB_HIDE_SCAN;
        } else {
            publication[index] = V9X_MODE_PUB_PUBLISHED;
            if (published == 0u) {
                first = index;
            }
            ++published;
        }
    }

    /* Nothing published is a defect, not a policy outcome: a trustworthy scan
     * that admitted rows cannot contradict every one of them and the appended
     * rows besides. Stand the whole table up rather than commit an empty
     * offer. */
    if (published == 0u) {
        for (index = 0u; index < count; ++index) {
            publication[index] = V9X_MODE_PUB_PUBLISHED;
        }
        published = count;
        first = 0u;
    }

    if (first_published != 0) {
        *first_published = first;
    }
    return published;
}

/*
 * A row's sort key for DirectDraw's list, lowest first. The top byte is the
 * rank:
 * - 0: 640x480, 800x600 and 1024x768, the resolutions programs ask for, at
 *   any depth. Ranked by area alone, the HD 5450's 40 rows kept 320x200x32
 *   and cut 640x480x32 (M-BXMFA8, boot 43).
 * - 1: the other 8 and 16 bpp rows.
 * - 2: the other 24 and 32 bpp rows.
 * Ranks 0 and 1 then keep table order, rank 2 ascending pixel area (under
 * 2^24 for any VBE mode). Another depth, or a row not published, is never
 * chosen.
 */
#define V9X_VBE_DD_KEY_NEVER 0xfffffffful

static v9x_u32 v9x_vbe_dd_key(const V9X_HW16_MODE *row,
                              const v9x_u8 *publication, v9x_u16 index)
{
    v9x_u16 bpp = row->bits_per_pixel;

    if ((publication != 0 &&
         (publication[index] & V9X_MODE_PUB_PUBLISHED) == 0u) ||
        (bpp != 8u && bpp != 16u && bpp != 24u && bpp != 32u)) {
        return V9X_VBE_DD_KEY_NEVER;
    }
    if ((row->width == 640u && row->height == 480u) ||
        (row->width == 800u && row->height == 600u) ||
        (row->width == 1024u && row->height == 768u)) {
        return (v9x_u32)index;
    }
    if (bpp <= 16u) {
        return 0x01000000ul | index;
    }
    return 0x02000000ul | V9X_LEAF_MUL16(row->width, row->height);
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_display_pick(v9x_u16 edid_width,
                                          v9x_u16 edid_height,
                                          v9x_u16 panel_width,
                                          v9x_u16 panel_height,
                                          v9x_u16 *width, v9x_u16 *height)
{
    if (edid_width != 0u && edid_height != 0u) {
        *width = edid_width;
        *height = edid_height;
        return V9X_DISPLAY_SOURCE_EDID;
    }
    if (panel_width != 0u && panel_height != 0u) {
        *width = panel_width;
        *height = panel_height;
        return V9X_DISPLAY_SOURCE_PANEL;
    }
    *width = 0u;
    *height = 0u;
    return V9X_DISPLAY_SOURCE_NONE;
}

/* A VBE row is checked first: a size the BIOS lists needs no route, even
 * where panel rows add it at other depths. */
v9x_u16 V9X_LEAF_FAR v9x_vbe_display_outcome(v9x_u16 source,
                                             v9x_u16 panel_known,
                                             v9x_u16 listed_vbe,
                                             v9x_u16 listed_panel)
{
    if (source == V9X_DISPLAY_SOURCE_NONE) {
        return V9X_DISPLAY_UNKNOWN;
    }
    if (listed_vbe != 0u) {
        return V9X_DISPLAY_LISTED;
    }
    if (listed_panel != 0u) {
        return V9X_DISPLAY_ROUTE_P;
    }
    if (panel_known != 0u) {
        return V9X_DISPLAY_NEEDS_ROUTE_P;
    }
    return V9X_DISPLAY_UNPUBLISHED;
}

/* Only in a 16-bit family with the panel_rows hook (hw16.h): in the
 * others vbe_modes.c is in _TEXT, and this took the 3dfx image 403 bytes
 * past its budget. Every 32-bit build and the host tests keep it. */
#if !defined(_M_I86) || defined(V9X_HW16_PANEL_ROWS)

v9x_u16 V9X_LEAF_FAR v9x_vbe_carried_rows(V9X_HW16_MODE *table,
                                          struct v9x_mode_masks *masks,
                                          v9x_u8 *publication, v9x_u16 count,
                                          v9x_u16 capacity)
{
    v9x_u16 existing = count;
    v9x_u16 index;
    V9X_HW16_MODE *row;

    for (index = 0u; index < existing; ++index) {
        if (table[index].bits_per_pixel == 8u &&
            (publication[index] & V9X_MODE_PUB_PUBLISHED) != 0u) {
            return count;
        }
    }
    for (index = 0u; index < existing && count < capacity; ++index) {
        if (table[index].bits_per_pixel != 16u ||
            (publication[index] & V9X_MODE_PUB_PUBLISHED) == 0u) {
            continue;
        }
        row = &table[count];
        *row = table[index];
        row->bits_per_pixel = 8u;
        row->pitch = (v9x_u16)(row->pitch >> 1);
        row->vbe_mode = (v9x_u16)(row->vbe_mode | V9X_MODE_CARRIED_8BPP);
        masks[count].red = 0ul;
        masks[count].green = 0ul;
        masks[count].blue = 0ul;
        publication[count] = V9X_MODE_PUB_PUBLISHED;
        ++count;
    }
    return count;
}

/* The sizes DirectDraw games ask for below 640x480. */
static const v9x_u16 v9x_small_sizes[][2] = {
    { 640u, 400u }, { 320u, 240u }, { 320u, 200u }
};
#define V9X_SMALL_SIZES \
    (sizeof(v9x_small_sizes) / sizeof(v9x_small_sizes[0]))
#define V9X_SMALL_CARRIER_WIDTH  640u
#define V9X_SMALL_CARRIER_HEIGHT 480u

/* The published 8 bpp row of a size, or COUNT. */
static v9x_u16 v9x_vbe_find_8bpp(const V9X_HW16_MODE *table,
                                 const v9x_u8 *publication, v9x_u16 count,
                                 v9x_u16 width, v9x_u16 height)
{
    v9x_u16 index;

    for (index = 0u; index < count; ++index) {
        if (table[index].width == width && table[index].height == height &&
            table[index].bits_per_pixel == 8u &&
            (publication[index] & V9X_MODE_PUB_PUBLISHED) != 0u) {
            break;
        }
    }
    return index;
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_small_rows(V9X_HW16_MODE *table,
                                        struct v9x_mode_masks *masks,
                                        v9x_u8 *publication, v9x_u16 count,
                                        v9x_u16 capacity)
{
    v9x_u16 carrier;
    v9x_u16 size;
    V9X_HW16_MODE *row;

    carrier = v9x_vbe_find_8bpp(table, publication, count,
                                V9X_SMALL_CARRIER_WIDTH,
                                V9X_SMALL_CARRIER_HEIGHT);
    if (carrier == count ||
        (table[carrier].vbe_mode & V9X_MODE_CARRIED_8BPP) == 0u ||
        table[carrier].pitch != V9X_SMALL_CARRIER_WIDTH) {
        return count;
    }
    for (size = 0u; size < V9X_SMALL_SIZES && count < capacity; ++size) {
        if (v9x_vbe_find_8bpp(table, publication, count,
                              v9x_small_sizes[size][0],
                              v9x_small_sizes[size][1]) != count) {
            continue;
        }
        row = &table[count];
        *row = table[carrier];
        row->width = v9x_small_sizes[size][0];
        row->height = v9x_small_sizes[size][1];
        row->pitch = row->width;
        row->vbe_mode = (v9x_u16)(row->vbe_mode | V9X_MODE_CARRIED_SMALL);
        masks[count] = masks[carrier];
        publication[count] = V9X_MODE_PUB_PUBLISHED;
        ++count;
    }
    return count;
}

v9x_u16 V9X_LEAF_FAR v9x_vbe_small_height(v9x_u16 width, v9x_u16 pitch,
                                          v9x_u32 visible_bytes)
{
    v9x_u16 size;

    for (size = 0u; size < V9X_SMALL_SIZES; ++size) {
        if (width == v9x_small_sizes[size][0] &&
            visible_bytes ==
                V9X_LEAF_MUL16(pitch, v9x_small_sizes[size][1])) {
            return v9x_small_sizes[size][1];
        }
    }
    return 0u;
}

void V9X_LEAF_FAR v9x_vbe_carrier_geometry(const V9X_HW16_MODE *row,
                                           v9x_u16 *width,
                                           v9x_u16 *height, v9x_u16 *bpp,
                                           v9x_u16 *pitch)
{
    *width = row->width;
    *height = row->height;
    *bpp = row->bits_per_pixel;
    *pitch = row->pitch;
    if ((row->vbe_mode & V9X_MODE_CARRIED_8BPP) == 0u) {
        return;
    }
    if ((row->vbe_mode & V9X_MODE_CARRIED_SMALL) != 0u) {
        *width = V9X_SMALL_CARRIER_WIDTH;
        *height = V9X_SMALL_CARRIER_HEIGHT;
        if (*pitch < V9X_SMALL_CARRIER_WIDTH) {
            *pitch = V9X_SMALL_CARRIER_WIDTH;
        }
    }
    *bpp = 16u;
    *pitch = (v9x_u16)(*pitch << 1);
}

/* The depths a panel row is made at, in the order they are appended. */
static const v9x_u16 v9x_panel_depths[] = { 8u, 16u, 32u };

v9x_u16 V9X_LEAF_FAR v9x_vbe_panel_rows(V9X_HW16_MODE *table,
                                        struct v9x_mode_masks *masks,
                                        v9x_u8 *publication, v9x_u16 count,
                                        v9x_u16 capacity,
                                        v9x_u16 panel_width,
                                        v9x_u16 panel_height,
                                        v9x_u16 pitch_align)
{
    v9x_u16 depth;
    v9x_u16 index;
    v9x_u16 carrier;
    v9x_u16 bpp;
    v9x_u16 bytes;
    v9x_u16 existing = count;
    V9X_HW16_MODE *row;

    if (pitch_align == 0u || (pitch_align & (pitch_align - 1u)) != 0u ||
        panel_width == 0u || panel_height == 0u) {
        return count;
    }

    for (depth = 0u;
         depth < (v9x_u16)(sizeof(v9x_panel_depths) /
                           sizeof(v9x_panel_depths[0]));
         ++depth) {
        bpp = v9x_panel_depths[depth];
        carrier = existing;
        for (index = 0u; index < existing; ++index) {
            if (table[index].bits_per_pixel != bpp ||
                table[index].height != panel_height) {
                continue;
            }
            if (table[index].width == panel_width) {
                /* The VBE has this size at this depth already. */
                carrier = existing;
                break;
            }
            if ((publication[index] & V9X_MODE_PUB_PUBLISHED) != 0u &&
                table[index].width < panel_width &&
                (carrier == existing ||
                 table[index].width > table[carrier].width)) {
                carrier = index;
            }
        }
        if (carrier == existing || count >= capacity) {
            continue;
        }

        /* At most 4096 * 4 bytes, inside 16 bits before the rounding. */
        bytes = (v9x_u16)(panel_width * (bpp / 8u));
        row = &table[count];
        *row = table[carrier];
        row->width = panel_width;
        row->pitch = (v9x_u16)((bytes + pitch_align - 1u) &
                               (v9x_u16)~(pitch_align - 1u));
        v9x_mode_english(panel_width, &row->english_low, &row->english_high);
        masks[count] = masks[carrier];
        publication[count] = V9X_MODE_PUB_PUBLISHED;
        ++count;
    }
    return count;
}
#endif /* panel rows */

v9x_u16 V9X_LEAF_FAR v9x_vbe_dd_subset(const V9X_HW16_MODE *table, v9x_u16 count,
                          const v9x_u8 *publication,
                          v9x_u16 *indices, v9x_u16 capacity)
{
    v9x_u16 chosen = 0u;
    v9x_u16 index;

    if (table == 0 || indices == 0 || capacity == 0u) {
        return 0u;
    }

    /*
     * Each pass takes the lowest key not yet chosen. One selection loop
     * rather than a loop per rank: the intel-gma driver's _TEXT had 27 bytes
     * spare. Rank 0 comes first so that dd16.c's active-row rule, which
     * replaces the last pick, can never evict a standard resolution while
     * anything else was chosen.
     */
    while (chosen < capacity) {
        v9x_u16 best = count;
        v9x_u32 best_key = V9X_VBE_DD_KEY_NEVER;

        for (index = 0u; index < count; ++index) {
            v9x_u32 key = v9x_vbe_dd_key(&table[index], publication, index);
            v9x_u16 seen;

            if (key >= best_key) {
                continue;
            }
            for (seen = 0u; seen < chosen && indices[seen] != index; ++seen) {
            }
            if (seen < chosen) {
                continue;
            }
            best = index;
            best_key = key;
        }
        if (best == count) {
            break;
        }
        indices[chosen++] = best;
    }
    return chosen;
}
