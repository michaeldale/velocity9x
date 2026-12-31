/*
 * Runtime mode-table construction.
 *
 * This is where the dynamic-discovery judgement lives, so this is where it gets
 * tested. The ring-0 scan can only be exercised on a guest; everything it hands
 * back is decided here, against BIOS answers shaped like the ones real cards
 * give - a long QEMU list with OEM widescreen numbers that have no standard
 * VESA number at all, a short S3 list, and the malformed cases a video BIOS is
 * entirely capable of producing.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/vbe_modes.h"

static unsigned int modes_failures = 0u;

#define MODECHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++modes_failures; \
    } \
} while (0)

/* The seven rows every family ships today, as the baseline block. */
static const V9X_HW16_MODE baseline_seven[] = {
    {  640u, 480u,  8u,  640u, 0x0101u, 254, 127 },
    {  800u, 600u,  8u,  800u, 0x0103u, 318, 159 },
    { 1024u, 768u,  8u, 1024u, 0x0105u, 407, 203 },
    {  640u, 400u,  8u,  640u, 0x0100u, 254, 127 },
    {  640u, 480u, 16u, 1280u, 0x0111u, 254, 127 },
    {  800u, 600u, 16u, 1600u, 0x0114u, 318, 159 },
    { 1024u, 768u, 16u, 2048u, 0x0117u, 407, 203 }
};
#define BASELINE_SEVEN_COUNT \
    ((v9x_u16)(sizeof(baseline_seven) / sizeof(baseline_seven[0])))

/*
 * A drivable scanned mode. Attributes 0x81 is supported + linear framebuffer,
 * memory model 6 is direct colour, and the physical base is a plausible PCI
 * aperture rather than real-mode memory.
 */
static void make_entry(struct v9x_vbe_scan_entry *entry, v9x_u16 number,
                       v9x_u16 width, v9x_u16 height, v9x_u16 bpp,
                       v9x_u16 stride)
{
    memset(entry, 0, sizeof(*entry));
    entry->mode_number = number;
    entry->summary.attributes = 0x0081u;
    entry->summary.memory_model = bpp == 8u ? 4u : 6u;
    entry->summary.phys_base = 0xf5000000ul;
    entry->summary.width = width;
    entry->summary.height = height;
    entry->summary.bits_per_pixel = bpp;
    entry->summary.bytes_per_scan_line = stride;
    entry->summary.lin_bytes_per_scan_line = stride;
    if (bpp == 16u) {
        entry->summary.red_mask_size = 5u;
        entry->summary.red_field_position = 11u;
        entry->summary.green_mask_size = 6u;
        entry->summary.green_field_position = 5u;
        entry->summary.blue_mask_size = 5u;
        entry->summary.blue_field_position = 0u;
    } else if (bpp == 24u || bpp == 32u) {
        entry->summary.red_mask_size = 8u;
        entry->summary.red_field_position = 16u;
        entry->summary.green_mask_size = 8u;
        entry->summary.green_field_position = 8u;
        entry->summary.blue_mask_size = 8u;
        entry->summary.blue_field_position = 0u;
        if (bpp == 32u) {
            entry->summary.rsvd_mask_size = 8u;
            entry->summary.rsvd_field_position = 24u;
        }
    }
}

static void test_english_values(void)
{
    short low = 0;
    short high = 0;

    /* Reproduces every value the hand-written tables already carry. */
    v9x_mode_english(640u, &low, &high);
    MODECHECK(low == 254 && high == 127);
    v9x_mode_english(800u, &low, &high);
    MODECHECK(low == 318 && high == 159);
    v9x_mode_english(1024u, &low, &high);
    MODECHECK(low == 407 && high == 203);
    /* And extends to the widths dynamic discovery introduces. */
    v9x_mode_english(1280u, &low, &high);
    MODECHECK(low == 508 && high == 254);
    v9x_mode_english(1152u, &low, &high);
    MODECHECK(low == 458 && high == 229);
    /* The widest width: the 16-bit divide's quotient bound (leaf16.h). */
    v9x_mode_english(65535u, &low, &high);
    MODECHECK(low == 26010 && high == 13005);
}

/*
 * The unaliased stride (2026-09-25): a 16-bpp power-of-two pitch of 1024
 * bytes or more gains 64 bytes; anything else is returned unchanged.
 * 1024x576x16 is the measured case, 2048 to 2112; 640x480x16's 1280 is not a
 * power of two and stays; 8 bpp is left alone because nothing has measured
 * it; 512 (a 256-pixel mode) is below the floor.
 */
static void test_pitch_unaliased(void)
{
    MODECHECK(v9x_mode_pitch_unaliased(16u, 2048u) == 2112u);
    MODECHECK(v9x_mode_pitch_unaliased(16u, 1024u) == 1088u);
    MODECHECK(v9x_mode_pitch_unaliased(16u, 4096u) == 4160u);
    MODECHECK(v9x_mode_pitch_unaliased(16u, 1280u) == 1280u);
    MODECHECK(v9x_mode_pitch_unaliased(16u, 1600u) == 1600u);
    MODECHECK(v9x_mode_pitch_unaliased(16u, 512u) == 512u);
    MODECHECK(v9x_mode_pitch_unaliased(8u, 1024u) == 1024u);
    MODECHECK(v9x_mode_pitch_unaliased(32u, 4096u) == 4096u);
    MODECHECK(v9x_mode_pitch_unaliased(16u, 0u) == 0u);
    /* Already widened is not a power of two, so applying twice is a no-op. */
    MODECHECK(v9x_mode_pitch_unaliased(16u,
              v9x_mode_pitch_unaliased(16u, 2048u)) == 2112u);
}

/*
 * The 256-byte scan-out stride (2026-12-18, the Cezanne): ReBIOS's
 * 800x600x16 (1664) and 1600x1200x16 (3200) sheared on the monitor, every
 * mode at a multiple of 256 did not. Multiples stay; 8, 16 and 32 bpp round
 * up to whole pixels; 24 bpp and a pitch that would wrap are left alone,
 * since no 256-byte multiple is guaranteed to be a whole 24-bit pixel count.
 */
static void test_pitch_round_256(void)
{
    MODECHECK(v9x_mode_pitch_round_256(16u, 1664u) == 1792u);
    MODECHECK(v9x_mode_pitch_round_256(16u, 3200u) == 3328u);
    MODECHECK(v9x_mode_pitch_round_256(16u, 2048u) == 2048u);
    MODECHECK(v9x_mode_pitch_round_256(16u, 1280u) == 1280u);
    MODECHECK(v9x_mode_pitch_round_256(32u, 3328u) == 3328u);
    MODECHECK(v9x_mode_pitch_round_256(32u, 3200u) == 3328u);
    MODECHECK(v9x_mode_pitch_round_256(8u, 800u) == 1024u);
    MODECHECK(v9x_mode_pitch_round_256(24u, 2400u) == 2400u);
    MODECHECK(v9x_mode_pitch_round_256(16u, 0u) == 0u);
    MODECHECK(v9x_mode_pitch_round_256(16u, 0xff02u) == 0xff02u);
    MODECHECK(v9x_mode_pitch_round_256(16u, 0xff00u) == 0xff00u);
}

/*
 * The per-chip rule over the family flag: round-256 wins in any family;
 * packed (1) keeps the BIOS's pitch even where the family unaliases (the
 * Haswell rows in intel-gma); rule 0 follows the family.
 */
static void test_pitch_by_rule(void)
{
    MODECHECK(v9x_mode_pitch_by_rule(V9X_HW16_PITCH_ROUND_256, 0u,
                                     16u, 1664u) == 1792u);
    MODECHECK(v9x_mode_pitch_by_rule(V9X_HW16_PITCH_ROUND_256, 1u,
                                     16u, 2048u) == 2048u);
    MODECHECK(v9x_mode_pitch_by_rule(1u, 1u, 16u, 2048u) == 2048u);
    MODECHECK(v9x_mode_pitch_by_rule(0u, 1u, 16u, 2048u) == 2112u);
    MODECHECK(v9x_mode_pitch_by_rule(0u, 0u, 16u, 2048u) == 2048u);
    MODECHECK(v9x_mode_pitch_by_rule(0u, 0u, 16u, 1664u) == 1664u);
}

/* The table form: every row, in place, and nothing past count. */
static void test_rows_pitch_by_rule(void)
{
    V9X_HW16_MODE rows[3];

    memset(rows, 0, sizeof(rows));
    rows[0].bits_per_pixel = 16u;
    rows[0].pitch = 1664u;
    rows[1].bits_per_pixel = 32u;
    rows[1].pitch = 3328u;
    rows[2].bits_per_pixel = 16u;
    rows[2].pitch = 3200u;
    v9x_mode_rows_pitch_by_rule(rows, 2u, V9X_HW16_PITCH_ROUND_256, 0u);
    MODECHECK(rows[0].pitch == 1792u);
    MODECHECK(rows[1].pitch == 3328u);
    MODECHECK(rows[2].pitch == 3200u);
}

/*
 * The mapping floor and retry ladder (issue 13). The table is the HD 3000
 * laptop's 1366x768 rows from its boot record: 1366x768x32 at a 5504-byte
 * pitch is 4227072 bytes, which rounds up to 0x410000.
 */
/*
 * The Mobility HD 4200's panel rows: 1366x768 over the 1024x768 carriers,
 * pitches rounded to 256 bytes (Linux radeon_align_pitch on AVIVO: 256, 128
 * and 64 pixels at 1, 2 and 4 bytes a pixel), a depth with no carrier
 * skipped, a hidden carrier not used, and the capacity honoured.
 */
/*
 * The display's own size and what became of it, one case per row of the
 * 2026-12-10 audit (docs\decisions\2026-12-10-native-size-audit.md):
 * TOMMO33's listed 1024x600, the HD 4200's 1366x768 by route P (with and
 * without an EDID), the GM965's unlisted 1280x800 panel, a 1920x1080
 * monitor the VBE cannot drive, and a machine with no EDID.
 */
static void test_display_size(void)
{
    v9x_u16 width = 1u;
    v9x_u16 height = 1u;
    v9x_u16 source;

    /* EDID first, when there is one. */
    source = v9x_vbe_display_pick(1024u, 600u, 0u, 0u, &width, &height);
    MODECHECK(source == V9X_DISPLAY_SOURCE_EDID);
    MODECHECK(width == 1024u && height == 600u);
    MODECHECK(v9x_vbe_display_outcome(source, 0u, 1u, 0u) ==
              V9X_DISPLAY_LISTED);

    /* The HD 4200: EDID and panel agree, the size is a panel row. */
    source = v9x_vbe_display_pick(1366u, 768u, 1366u, 768u, &width, &height);
    MODECHECK(source == V9X_DISPLAY_SOURCE_EDID);
    MODECHECK(v9x_vbe_display_outcome(source, 1u, 0u, 1u) ==
              V9X_DISPLAY_ROUTE_P);

    /* No EDID: the panel's own table gives the size. */
    source = v9x_vbe_display_pick(0u, 0u, 1366u, 768u, &width, &height);
    MODECHECK(source == V9X_DISPLAY_SOURCE_PANEL);
    MODECHECK(width == 1366u && height == 768u);
    MODECHECK(v9x_vbe_display_outcome(source, 1u, 0u, 1u) ==
              V9X_DISPLAY_ROUTE_P);

    /* A known panel whose size nothing publishes: route P is owed. */
    MODECHECK(v9x_vbe_display_outcome(V9X_DISPLAY_SOURCE_EDID, 1u, 0u, 0u) ==
              V9X_DISPLAY_NEEDS_ROUTE_P);

    /* No panel known: unpublished, route not decided (a panel without a
     * panel table and a monitor look the same from the EDID alone). */
    source = v9x_vbe_display_pick(1920u, 1080u, 0u, 0u, &width, &height);
    MODECHECK(v9x_vbe_display_outcome(source, 0u, 0u, 0u) ==
              V9X_DISPLAY_UNPUBLISHED);

    /* Nothing to go on. A half-filled size counts as none. */
    source = v9x_vbe_display_pick(0u, 0u, 0u, 0u, &width, &height);
    MODECHECK(source == V9X_DISPLAY_SOURCE_NONE);
    MODECHECK(width == 0u && height == 0u);
    MODECHECK(v9x_vbe_display_pick(1920u, 0u, 0u, 768u, &width, &height) ==
              V9X_DISPLAY_SOURCE_NONE);
    MODECHECK(v9x_vbe_display_outcome(V9X_DISPLAY_SOURCE_NONE, 0u, 1u, 0u) ==
              V9X_DISPLAY_UNKNOWN);
}

/*
 * The t630's table: the four 8 bpp rows of our own hidden, as its BIOS has
 * none, and the 16 and 32 bpp ones it has. Each published 16 bpp row gets an
 * 8 bpp one over the same mode at half the pitch.
 */
static void test_carried_rows(void)
{
    V9X_HW16_MODE table[12];
    struct v9x_mode_masks masks[12];
    v9x_u8 publication[12];
    v9x_u16 index;

    memset(masks, 0xff, sizeof(masks));
    for (index = 0u; index < BASELINE_SEVEN_COUNT; ++index) {
        table[index] = baseline_seven[index];
        publication[index] = table[index].bits_per_pixel == 8u
                                 ? V9X_MODE_PUB_HIDE_SCAN
                                 : V9X_MODE_PUB_PUBLISHED;
    }
    table[5].pitch = 1664u;     /* 800x600x16, as the t630's BIOS has it */
    table[7] = baseline_seven[6];
    table[7].bits_per_pixel = 32u;
    table[7].pitch = 4096u;
    table[7].vbe_mode = 0x0123u;
    publication[7] = V9X_MODE_PUB_PUBLISHED;

    MODECHECK(v9x_vbe_carried_rows(table, masks, publication, 8u, 12u) ==
              11u);
    MODECHECK(table[8].width == 640u && table[8].height == 480u &&
              table[8].bits_per_pixel == 8u && table[8].pitch == 640u &&
              table[8].vbe_mode == (0x0111u | V9X_MODE_CARRIED_8BPP) &&
              table[8].english_low == 254);
    MODECHECK(table[9].width == 800u && table[9].pitch == 832u &&
              table[9].vbe_mode == (0x0114u | V9X_MODE_CARRIED_8BPP));
    MODECHECK(table[10].width == 1024u && table[10].pitch == 1024u &&
              table[10].vbe_mode == (0x0117u | V9X_MODE_CARRIED_8BPP));
    MODECHECK(publication[8] == V9X_MODE_PUB_PUBLISHED &&
              publication[10] == V9X_MODE_PUB_PUBLISHED &&
              publication[0] == V9X_MODE_PUB_HIDE_SCAN);
    MODECHECK(masks[8].red == 0ul && masks[8].green == 0ul &&
              masks[8].blue == 0ul);

    /* Not twice, and not at all beside one 8 bpp row of the BIOS's own. */
    MODECHECK(v9x_vbe_carried_rows(table, masks, publication, 11u, 12u) ==
              11u);
    publication[0] = V9X_MODE_PUB_PUBLISHED;
    MODECHECK(v9x_vbe_carried_rows(table, masks, publication, 8u, 12u) == 8u);

    /* A hidden 16 bpp row carries nothing; capacity stops the rest. */
    publication[0] = V9X_MODE_PUB_HIDE_SCAN;
    publication[4] = V9X_MODE_PUB_HIDE_SCAN;
    MODECHECK(v9x_vbe_carried_rows(table, masks, publication, 8u, 9u) == 9u);
    MODECHECK(table[8].width == 800u);
}

static void small_geometry(const V9X_HW16_MODE *row, v9x_u16 width,
                           v9x_u16 height, v9x_u16 bpp, v9x_u16 pitch)
{
    v9x_u16 got[4];

    v9x_vbe_carrier_geometry(row, &got[0], &got[1], &got[2], &got[3]);
    MODECHECK(got[0] == width && got[1] == height && got[2] == bpp &&
              got[3] == pitch);
}

/* The sizes below 640x480, over the carried row of it. */
static void test_small_rows(void)
{
    static const v9x_u16 sizes[3][2] = {
        { 640u, 400u }, { 320u, 240u }, { 320u, 200u }
    };
    V9X_HW16_MODE table[16];
    struct v9x_mode_masks masks[16];
    v9x_u8 publication[16];
    v9x_u16 index;
    v9x_u16 count;

    memset(masks, 0xff, sizeof(masks));
    for (index = 0u; index < BASELINE_SEVEN_COUNT; ++index) {
        table[index] = baseline_seven[index];
        publication[index] = table[index].bits_per_pixel == 8u
                                 ? V9X_MODE_PUB_HIDE_SCAN
                                 : V9X_MODE_PUB_PUBLISHED;
    }
    /* No carried row, no small ones. */
    MODECHECK(v9x_vbe_small_rows(table, masks, publication, 7u, 16u) == 7u);

    count = v9x_vbe_carried_rows(table, masks, publication, 7u, 16u);
    MODECHECK(count == 10u);
    MODECHECK(v9x_vbe_small_rows(table, masks, publication, count, 16u) ==
              13u);
    for (index = 0u; index < 3u; ++index) {
        const V9X_HW16_MODE *row = &table[10u + index];

        MODECHECK(row->width == sizes[index][0] &&
                  row->height == sizes[index][1] &&
                  row->bits_per_pixel == 8u && row->pitch == row->width &&
                  row->vbe_mode == (0x0111u | V9X_MODE_CARRIED_8BPP |
                                    V9X_MODE_CARRIED_SMALL));
        MODECHECK(publication[10u + index] == V9X_MODE_PUB_PUBLISHED &&
                  masks[10u + index].red == 0ul);
        small_geometry(row, 640u, 480u, 16u, 1280u);
    }
    /* The Cezanne's 256-byte lines: the carrier's follow a wider row, and
     * are its own again over a row of 320. */
    v9x_mode_rows_pitch_by_rule(&table[10], 3u, V9X_HW16_PITCH_ROUND_256,
                                0u);
    MODECHECK(table[10].pitch == 768u && table[11].pitch == 512u);
    small_geometry(&table[10], 640u, 480u, 16u, 1536u);
    small_geometry(&table[11], 640u, 480u, 16u, 1280u);
    /* The height is told from what is shown, whatever the line. */
    MODECHECK(v9x_vbe_small_height(320u, 320u, 64000ul) == 200u);
    MODECHECK(v9x_vbe_small_height(320u, 512u, 122880ul) == 240u);
    MODECHECK(v9x_vbe_small_height(640u, 768u, 307200ul) == 400u);
    MODECHECK(v9x_vbe_small_height(640u, 640u, 256000ul) == 400u);
    MODECHECK(v9x_vbe_small_height(640u, 640u, 307200ul) == 0u);
    MODECHECK(v9x_vbe_small_height(640u, 768u, 368640ul) == 0u);
    MODECHECK(v9x_vbe_small_height(1024u, 1024u, 786432ul) == 0u);
    small_geometry(&table[8], 800u, 600u, 16u, 1600u);
    small_geometry(&table[4], 640u, 480u, 16u, 1280u);
    /* Not twice; and no further than there is room. */
    MODECHECK(v9x_vbe_small_rows(table, masks, publication, 13u, 16u) ==
              13u);
    MODECHECK(v9x_vbe_small_rows(table, masks, publication, 10u, 12u) ==
              12u);
    /* A carrier with a wider line is not one of these. */
    table[7].pitch = 768u;
    MODECHECK(v9x_vbe_small_rows(table, masks, publication, 10u, 16u) ==
              10u);
}

static void test_panel_rows(void)
{
    V9X_HW16_MODE table[12];
    struct v9x_mode_masks masks[12];
    v9x_u8 publication[12];
    v9x_u16 count;
    v9x_u16 index;

    memset(masks, 0, sizeof(masks));
    for (index = 0u; index < BASELINE_SEVEN_COUNT; ++index) {
        table[index] = baseline_seven[index];
        publication[index] = V9X_MODE_PUB_PUBLISHED;
    }
    table[7] = baseline_seven[2];
    table[7].bits_per_pixel = 32u;
    table[7].pitch = 4096u;
    table[7].vbe_mode = 0x0118u;
    masks[7].red = 0x00ff0000ul;
    publication[7] = V9X_MODE_PUB_PUBLISHED;
    /* An 800x768 row would be a narrower carrier: the widest wins. */
    table[8] = baseline_seven[6];
    table[8].width = 800u;
    table[8].vbe_mode = 0x0199u;
    publication[8] = V9X_MODE_PUB_PUBLISHED;

    count = v9x_vbe_panel_rows(table, masks, publication, 9u, 12u,
                               1366u, 768u, 256u);
    MODECHECK(count == 12u);
    MODECHECK(table[9].width == 1366u && table[9].height == 768u &&
              table[9].bits_per_pixel == 8u && table[9].pitch == 1536u &&
              table[9].vbe_mode == 0x0105u);
    MODECHECK(table[10].bits_per_pixel == 16u && table[10].pitch == 2816u &&
              table[10].vbe_mode == 0x0117u);
    MODECHECK(table[11].bits_per_pixel == 32u && table[11].pitch == 5632u &&
              table[11].vbe_mode == 0x0118u &&
              masks[11].red == 0x00ff0000ul);
    MODECHECK(table[11].english_low == 543 && table[11].english_high == 271);
    MODECHECK(publication[9] == V9X_MODE_PUB_PUBLISHED &&
              publication[11] == V9X_MODE_PUB_PUBLISHED);

    /* Run again: every depth has its panel row, nothing is added. */
    MODECHECK(v9x_vbe_panel_rows(table, masks, publication, 12u, 12u,
                                 1366u, 768u, 256u) == 12u);

    /* A hidden carrier is not one; capacity stops the rest. */
    publication[2] = V9X_MODE_PUB_HIDE_SCAN;
    MODECHECK(v9x_vbe_panel_rows(table, masks, publication, 9u, 10u,
                                 1366u, 768u, 256u) == 10u);
    MODECHECK(table[9].bits_per_pixel == 16u);

    /* No row at the panel's height, and a bad alignment: nothing. */
    MODECHECK(v9x_vbe_panel_rows(table, masks, publication, 9u, 12u,
                                 1280u, 800u, 256u) == 9u);
    MODECHECK(v9x_vbe_panel_rows(table, masks, publication, 9u, 12u,
                                 1366u, 768u, 200u) == 9u);
}

static void test_map_retry(void)
{
    static const V9X_HW16_MODE hd3000_rows[] = {
        {  640u, 480u,  8u,  640u, 0x0101u, 254, 127 },
        { 1366u, 768u,  8u, 1408u, 0x017du, 542, 271 },
        { 1366u, 768u, 32u, 5504u, 0x017fu, 542, 271 },
        { 1024u, 768u, 32u, 4096u, 0x0118u, 407, 203 }
    };
    v9x_u32 floor_bytes;

    floor_bytes = v9x_vbe_map_floor_bytes(hd3000_rows, 4u);
    MODECHECK(floor_bytes == 0x00410000ul);
    /* Already on the granule stays put. */
    MODECHECK(v9x_vbe_map_floor_bytes(baseline_seven, BASELINE_SEVEN_COUNT) ==
              0x00180000ul);
    MODECHECK(v9x_vbe_map_floor_bytes(hd3000_rows, 0u) == 0ul);

    /* 16 MiB, 8 MiB, then the floor, then nothing. */
    MODECHECK(v9x_vbe_map_retry_bytes(0x01000000ul, floor_bytes) ==
              0x00800000ul);
    MODECHECK(v9x_vbe_map_retry_bytes(0x00800000ul, floor_bytes) ==
              0x00410000ul);
    MODECHECK(v9x_vbe_map_retry_bytes(0x00410000ul, floor_bytes) == 0ul);
    /* Halving lands exactly on the floor. */
    MODECHECK(v9x_vbe_map_retry_bytes(0x00800000ul, 0x00400000ul) ==
              0x00400000ul);
    /* A halved odd size is rounded down to the granule, never below the
     * floor. */
    MODECHECK(v9x_vbe_map_retry_bytes(0x00230000ul, 0x00010000ul) ==
              0x00110000ul);
    /* A refused size already below the floor has nothing smaller to try. */
    MODECHECK(v9x_vbe_map_retry_bytes(0x00200000ul, 0x00410000ul) == 0ul);
    /* No table: nothing is known to fit, so do not guess. */
    MODECHECK(v9x_vbe_map_retry_bytes(0x01000000ul, 0ul) == 0ul);
}

static void test_accept_admits_a_good_mode(void)
{
    struct v9x_vbe_scan_entry entry;

    make_entry(&entry, 0x0118u, 1024u, 768u, 32u, 4096u);
    MODECHECK(v9x_vbe_scan_accept(&entry, 4ul * 1024ul * 1024ul) == V9X_TRUE);
    /* Unknown VRAM skips the memory test rather than refusing. */
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_TRUE);

    /* The other two admitted depths, at the geometry a panel-filtered BIOS
     * offers rather than the standard one. */
    make_entry(&entry, 0x0160u, 1024u, 576u, 8u, 1024u);
    MODECHECK(v9x_vbe_scan_accept(&entry, 4ul * 1024ul * 1024ul) == V9X_TRUE);
    make_entry(&entry, 0x0161u, 1024u, 576u, 16u, 2048u);
    MODECHECK(v9x_vbe_scan_accept(&entry, 4ul * 1024ul * 1024ul) == V9X_TRUE);
}

static void test_accept_refuses_the_pathological(void)
{
    struct v9x_vbe_scan_entry entry;

    /* No linear framebuffer: bit 7 clear leaves a banked mode this driver
     * has no path for. */
    make_entry(&entry, 0x0117u, 1024u, 768u, 16u, 2048u);
    entry.summary.attributes = 0x0001u;
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_FALSE);

    /* Not supported in hardware. */
    make_entry(&entry, 0x0117u, 1024u, 768u, 16u, 2048u);
    entry.summary.attributes = 0x0080u;
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_FALSE);

    /* 15 bpp. Real BIOSes list these and the layout maths cannot express one. */
    make_entry(&entry, 0x0110u, 640u, 480u, 16u, 1280u);
    entry.summary.bits_per_pixel = 15u;
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_FALSE);

    /*
     * 24 bpp, refused for a different reason: the mode is perfectly well
     * described - packed RGB 8:8:8, a stride that covers it, room on the card -
     * and this driver has simply never drawn one. QEMU std-vga publishes these,
     * so the refusal is exercised on the first target rather than in theory.
     */
    make_entry(&entry, 0x0118u, 1024u, 768u, 24u, 3072u);
    MODECHECK(v9x_vbe_scan_accept(&entry, 8ul * 1024ul * 1024ul) == V9X_FALSE);
    make_entry(&entry, 0x0112u, 640u, 480u, 24u, 1920u);
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_FALSE);

    /* A stride past the 16-bit pitch field. 4095 wide at 32 bpp is 16380,
     * which fits; the refusal has to come from the reported stride. */
    make_entry(&entry, 0x0140u, 2048u, 1536u, 32u, 8192u);
    entry.summary.lin_bytes_per_scan_line = 0u;
    entry.summary.bytes_per_scan_line = 0u;
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_FALSE);

    /* A stride narrower than the pixels it must hold. */
    make_entry(&entry, 0x0118u, 1024u, 768u, 32u, 1024u);
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_FALSE);

    /* Bigger than the card. 1024x768x32 needs 3 MiB; a 2 MiB Trio64 refuses
     * it here rather than offering it and failing the mode set. */
    make_entry(&entry, 0x0118u, 1024u, 768u, 32u, 4096u);
    MODECHECK(v9x_vbe_scan_accept(&entry, 2ul * 1024ul * 1024ul) == V9X_FALSE);
    MODECHECK(v9x_vbe_scan_accept(&entry, 4ul * 1024ul * 1024ul) == V9X_TRUE);

    /* Geometry past what a row can describe. */
    make_entry(&entry, 0x0141u, 4096u, 4096u, 8u, 4096u);
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_FALSE);

    /* An aperture in real-mode memory is a read that went wrong. */
    make_entry(&entry, 0x0117u, 1024u, 768u, 16u, 2048u);
    entry.summary.phys_base = 0x000a0000ul;
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_FALSE);

    /* A 32-bpp mode with no channel layout at all cannot be published. */
    make_entry(&entry, 0x0142u, 800u, 600u, 32u, 3200u);
    entry.summary.red_mask_size = 0u;
    entry.summary.green_mask_size = 0u;
    entry.summary.blue_mask_size = 0u;
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_FALSE);

    /* A 16-bpp one may: 5:6:5 is the only layout the driver programs. */
    make_entry(&entry, 0x0117u, 1024u, 768u, 16u, 2048u);
    entry.summary.red_mask_size = 0u;
    entry.summary.green_mask_size = 0u;
    entry.summary.blue_mask_size = 0u;
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_TRUE);

    MODECHECK(v9x_vbe_scan_accept(0, 0ul) == V9X_FALSE);
}

/* A family that does not scan must get its own table back, untouched. */
static void test_baseline_only(void)
{
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u16 dropped = 0xffffu;
    v9x_u16 count;
    v9x_u16 index;

    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     0, 0u, 0ul, table, masks,
                                     V9X_MODE_TABLE_MAX, &dropped);
    MODECHECK(count == BASELINE_SEVEN_COUNT);
    MODECHECK(dropped == 0u);
    for (index = 0u; index < count; ++index) {
        MODECHECK(table[index].width == baseline_seven[index].width);
        MODECHECK(table[index].height == baseline_seven[index].height);
        MODECHECK(table[index].bits_per_pixel ==
                  baseline_seven[index].bits_per_pixel);
        MODECHECK(table[index].pitch == baseline_seven[index].pitch);
        MODECHECK(table[index].vbe_mode == baseline_seven[index].vbe_mode);
    }
    /* Canonical masks: palettized at 8, 5:6:5 at 16. */
    MODECHECK(masks[0].red == 0ul && masks[0].green == 0ul &&
              masks[0].blue == 0ul);
    MODECHECK(masks[4].red == 0x0000f800ul && masks[4].green == 0x000007e0ul &&
              masks[4].blue == 0x0000001ful);
}

/*
 * A QEMU-shaped list: the standard numbers plus OEM widescreen entries above
 * 0x011F, which is the whole reason the scan exists - no VESA number describes
 * 1280x800 or 1440x900, so no static table could ever have carried them.
 */
static void test_qemu_shaped_list(void)
{
    struct v9x_vbe_scan_entry scanned[12];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u16 count;
    v9x_u16 dropped = 0xffffu;
    v9x_u16 index;
    v9x_u16 widescreen_rows = 0u;

    make_entry(&scanned[0], 0x0101u,  640u, 480u,  8u,  640u);
    make_entry(&scanned[1], 0x0111u,  640u, 480u, 16u, 1280u);
    make_entry(&scanned[2], 0x0112u,  640u, 480u, 32u, 2560u);
    make_entry(&scanned[3], 0x0115u,  800u, 600u, 32u, 3200u);
    make_entry(&scanned[4], 0x0118u, 1024u, 768u, 32u, 4096u);
    make_entry(&scanned[5], 0x011Au, 1280u, 1024u, 16u, 2560u);
    make_entry(&scanned[6], 0x0140u, 1280u, 800u,  8u, 1280u);
    make_entry(&scanned[7], 0x0141u, 1280u, 800u, 32u, 5120u);
    make_entry(&scanned[8], 0x0142u, 1440u, 900u, 32u, 5760u);
    /* Two the scan must throw away, mixed in with the good ones. */
    make_entry(&scanned[9], 0x010Du, 320u, 200u, 16u, 640u);
    scanned[9].summary.bits_per_pixel = 15u;
    make_entry(&scanned[10], 0x0102u, 800u, 600u, 8u, 800u);
    scanned[10].summary.attributes = 0x0001u;   /* no linear framebuffer */
    make_entry(&scanned[11], 0x0143u, 1600u, 1200u, 32u, 6400u);

    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, 12u,
                                     16ul * 1024ul * 1024ul,
                                     table, masks, V9X_MODE_TABLE_MAX,
                                     &dropped);
    MODECHECK(dropped == 0u);

    /* The baseline block survives verbatim and in order. table[0] is the boot
     * fallback and table[3] is the Doom95 row; both must stay put. */
    MODECHECK(table[0].width == 640u && table[0].height == 480u &&
              table[0].bits_per_pixel == 8u);
    MODECHECK(table[3].width == 640u && table[3].height == 400u &&
              table[3].bits_per_pixel == 8u);

    /*
     * Twelve scanned entries: two are refused (15 bpp, no linear
     * framebuffer), and two more - 640x480x8 and 640x480x16 - are already
     * baseline rows and update them in place rather than appending. The
     * remaining eight are new rows.
     */
    MODECHECK(count == (v9x_u16)(BASELINE_SEVEN_COUNT + 8u));

    /* Every (w,h,bpp) appears exactly once. */
    for (index = 0u; index < count; ++index) {
        v9x_u16 other;

        for (other = (v9x_u16)(index + 1u); other < count; ++other) {
            MODECHECK(!(table[index].width == table[other].width &&
                        table[index].height == table[other].height &&
                        table[index].bits_per_pixel ==
                            table[other].bits_per_pixel));
        }
    }

    /* The appended region is ordered by depth, then width, then height. */
    for (index = (v9x_u16)(BASELINE_SEVEN_COUNT + 1u); index < count;
         ++index) {
        const V9X_HW16_MODE *previous = &table[index - 1u];
        const V9X_HW16_MODE *current = &table[index];

        MODECHECK(previous->bits_per_pixel <= current->bits_per_pixel);
        if (previous->bits_per_pixel == current->bits_per_pixel) {
            MODECHECK(previous->width <= current->width);
        }
    }

    /* The widescreen modes are present with their OEM numbers and correct
     * English values - the point of the whole exercise. */
    for (index = 0u; index < count; ++index) {
        if (table[index].width == 1280u && table[index].height == 800u) {
            ++widescreen_rows;
            MODECHECK(table[index].english_low == 508);
            MODECHECK(table[index].vbe_mode == 0x0140u ||
                      table[index].vbe_mode == 0x0141u);
        }
        if (table[index].width == 1440u) {
            MODECHECK(table[index].vbe_mode == 0x0142u);
            MODECHECK(table[index].bits_per_pixel == 32u);
        }
        /* The refused entries must be absent. */
        MODECHECK(table[index].bits_per_pixel != 15u);
        MODECHECK(!(table[index].width == 320u));
    }
    MODECHECK(widescreen_rows == 2u);
}

/*
 * The case the doc singles out: a baseline row saying one depth for a mode
 * number while the BIOS says another, and a hand-typed stride the BIOS
 * contradicts. The scanned answer wins on stride, which is what makes the
 * v9x_vbe_mode_matches stride check unable to fail afterwards.
 */
static void test_scan_corrects_the_baseline(void)
{
    struct v9x_vbe_scan_entry scanned[2];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u16 count;

    /* Same geometry and depth as baseline row 6 (1024x768x16), but the BIOS
     * reports a padded stride and a different mode number. */
    make_entry(&scanned[0], 0x0217u, 1024u, 768u, 16u, 2560u);
    /* And a 32-bpp mode at the same geometry. It is a different depth, so it
     * is a new row, not an update. */
    make_entry(&scanned[1], 0x0118u, 1024u, 768u, 32u, 4096u);

    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, 2u, 8ul * 1024ul * 1024ul,
                                     table, masks, V9X_MODE_TABLE_MAX, 0);
    MODECHECK(count == (v9x_u16)(BASELINE_SEVEN_COUNT + 1u));
    MODECHECK(table[6].width == 1024u && table[6].bits_per_pixel == 16u);
    MODECHECK(table[6].pitch == 2560u);
    MODECHECK(table[6].vbe_mode == 0x0217u);
    /* The new 32-bpp row landed with the BIOS's own masks. */
    MODECHECK(table[7].bits_per_pixel == 32u);
    MODECHECK(table[7].pitch == 4096u);
    MODECHECK(masks[7].red == 0x00ff0000ul);
    MODECHECK(masks[7].green == 0x0000ff00ul);
    MODECHECK(masks[7].blue == 0x000000fful);
}

/*
 * A BIOS that offers 24 bpp alongside the depths this driver draws contributes
 * only the drawable ones. This is the QEMU std-vga shape, and the reason 24 bpp
 * had to be settled before the runtime table was wired to GDI: the refusal has
 * to be a quiet omission from the table, not a failure of the build.
 */
static void test_24bpp_is_omitted_not_fatal(void)
{
    struct v9x_vbe_scan_entry scanned[3];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u16 count;
    v9x_u16 dropped = 0xffffu;

    make_entry(&scanned[0], 0x0160u, 1024u, 576u, 8u, 1024u);
    make_entry(&scanned[1], 0x0165u, 1024u, 576u, 24u, 3072u);
    make_entry(&scanned[2], 0x0162u, 1024u, 576u, 32u, 4096u);

    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, 3u, 8ul * 1024ul * 1024ul,
                                     table, masks, V9X_MODE_TABLE_MAX,
                                     &dropped);
    /* Two new rows, not three, and nothing was dropped for want of room. */
    MODECHECK(count == (v9x_u16)(BASELINE_SEVEN_COUNT + 2u));
    MODECHECK(dropped == 0u);
    {
        v9x_u16 index;
        for (index = 0u; index < count; ++index) {
            MODECHECK(table[index].bits_per_pixel != 24u);
        }
    }
}

/*
 * The GMA950 survey, as the mini-VDD would hand it over.
 *
 * Every field below is transcribed from a DOS survey of MICHAEL-NETBOOK
 * (HP Mini 110, 945GSE, PCI 8086:27AE, fixed 1024x576 LVDS panel) rather than
 * invented: attributes 009B, memory model 4 for the palettized mode and 6 for
 * the direct-colour ones, the aperture at D0000000, the strides the BIOS
 * reports in both the legacy and the linear field, and the channel sizes and
 * positions it reports for each depth.
 *
 * This is the machine that motivated the dynamic pipeline, and it is the one
 * case where the interesting answer is what the BIOS does *not* offer. Of the
 * 36 numbers in its mode list, six answer 4F01h with anything at all - the
 * three Intel OEM modes at the panel's native 1024x576, and three at 640x480 -
 * while five of the seven standard numbers the family baseline is built from
 * either answer with zero geometry or are absent from the list entirely.
 *
 * What this fixture pins is the admission half of that: the six live modes are
 * accepted, two of them update baseline rows in place rather than appending,
 * and the masks that arrive are the ones the BIOS reported rather than the
 * canonical ones the depth would imply. Hiding the five contradicted baseline
 * rows is the publication half and is not implemented yet.
 */
static void make_gma950_entry(struct v9x_vbe_scan_entry *entry, v9x_u16 number,
                              v9x_u16 width, v9x_u16 height, v9x_u16 bpp,
                              v9x_u16 stride)
{
    memset(entry, 0, sizeof(*entry));
    entry->mode_number = number;
    entry->summary.attributes = 0x009bu;
    entry->summary.width = width;
    entry->summary.height = height;
    entry->summary.bits_per_pixel = bpp;
    entry->summary.bytes_per_scan_line = stride;
    entry->summary.lin_bytes_per_scan_line = stride;
    entry->summary.phys_base = 0xd0000000ul;
    entry->summary.mask_flags = V9X_VBE_RF_LIN_STRIDE;
    if (bpp == 8u) {
        entry->summary.memory_model = 4u;
    } else {
        entry->summary.memory_model = 6u;
        entry->summary.mask_flags =
            (v9x_u16)(entry->summary.mask_flags | V9X_VBE_RF_MASKS_LINEAR);
        if (bpp == 16u) {
            entry->summary.red_mask_size = 5u;
            entry->summary.red_field_position = 11u;
            entry->summary.green_mask_size = 6u;
            entry->summary.green_field_position = 5u;
            entry->summary.blue_mask_size = 5u;
            entry->summary.blue_field_position = 0u;
        } else {
            entry->summary.red_mask_size = 8u;
            entry->summary.red_field_position = 16u;
            entry->summary.green_mask_size = 8u;
            entry->summary.green_field_position = 8u;
            entry->summary.blue_mask_size = 8u;
            entry->summary.blue_field_position = 0u;
        }
    }
    entry->summary.significant_depth =
        v9x_vbe_summary_significant_depth(&entry->summary);
}

static void test_gma950_survey(void)
{
    struct v9x_vbe_scan_entry scanned[6];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u16 count;
    v9x_u16 dropped = 0xffffu;
    v9x_u16 index;
    v9x_u16 seen_576;

    /* In the order the BIOS lists them: the OEM block first, the standard
     * numbers last. Nothing downstream may depend on that order, which is
     * part of what this checks. */
    make_gma950_entry(&scanned[0], 0x0160u, 1024u, 576u, 8u, 1024u);
    make_gma950_entry(&scanned[1], 0x0161u, 1024u, 576u, 16u, 2048u);
    make_gma950_entry(&scanned[2], 0x0162u, 1024u, 576u, 32u, 4096u);
    make_gma950_entry(&scanned[3], 0x0112u, 640u, 480u, 32u, 2560u);
    make_gma950_entry(&scanned[4], 0x0101u, 640u, 480u, 8u, 640u);
    make_gma950_entry(&scanned[5], 0x0111u, 640u, 480u, 16u, 1280u);

    /* The derived depths, before anything is merged. 8 bpp is palettized, the
     * 5:6:5 mode has no bits to spare, and the 32-bpp modes carry 24 colour
     * bits in a 32-bit pixel. */
    MODECHECK(scanned[0].summary.significant_depth == 8u);
    MODECHECK(scanned[1].summary.significant_depth == 16u);
    MODECHECK(scanned[2].summary.significant_depth == 24u);
    MODECHECK(scanned[3].summary.significant_depth == 24u);

    /* 4F00h reports 123 blocks of 64 KiB on this machine - 7.69 MiB, less than
     * the 8 MiB the host bridge says is stolen, and the smaller figure is the
     * one admission must use. */
    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, 6u,
                                     123ul * 65536ul,
                                     table, masks, V9X_MODE_TABLE_MAX,
                                     &dropped);

    /* Four new rows: 1024x576 at three depths and 640x480x32. The other two
     * scanned modes match baseline rows and update them in place. */
    MODECHECK(count == (v9x_u16)(BASELINE_SEVEN_COUNT + 4u));
    MODECHECK(dropped == 0u);

    /* Row zero is 640x480x8, and it is alive here - the BIOS lists 0101h and
     * answers for it - so the fallback row is unchanged. */
    MODECHECK(table[0].width == 640u && table[0].height == 480u);
    MODECHECK(table[0].bits_per_pixel == 8u);
    MODECHECK(table[0].vbe_mode == 0x0101u);
    MODECHECK(table[0].pitch == 640u);

    /* The 640x480x16 baseline row keeps its position and takes the BIOS's
     * reported stride and mode number. */
    MODECHECK(table[4].bits_per_pixel == 16u);
    MODECHECK(table[4].vbe_mode == 0x0111u);
    MODECHECK(table[4].pitch == 1280u);
    MODECHECK(masks[4].red == 0x0000f800ul);
    MODECHECK(masks[4].green == 0x000007e0ul);
    MODECHECK(masks[4].blue == 0x0000001ful);

    /* The 640x400 Doom95 row and the 800x600 and 1024x768 rows are still in
     * the table, untouched, because a baseline row is never removed. They are
     * also exactly the rows this BIOS cannot set, which is what the
     * publication flag will hide once it exists. */
    MODECHECK(table[3].width == 640u && table[3].height == 400u);
    MODECHECK(table[3].vbe_mode == 0x0100u);
    MODECHECK(table[1].width == 800u && table[1].vbe_mode == 0x0103u);
    MODECHECK(table[2].width == 1024u && table[2].height == 768u);
    MODECHECK(table[6].width == 1024u && table[6].height == 768u);

    /* All three native-panel rows landed, with the strides and masks the BIOS
     * reported. 1024x576x32 is 2.25 MiB, so nothing is dropped for VRAM on a
     * machine that reports 7.69. */
    seen_576 = 0u;
    for (index = 0u; index < count; ++index) {
        if (table[index].width != 1024u || table[index].height != 576u) {
            continue;
        }
        ++seen_576;
        switch (table[index].bits_per_pixel) {
        case 8u:
            MODECHECK(table[index].vbe_mode == 0x0160u);
            MODECHECK(table[index].pitch == 1024u);
            MODECHECK(masks[index].red == 0ul);
            MODECHECK(masks[index].green == 0ul);
            MODECHECK(masks[index].blue == 0ul);
            break;
        case 16u:
            MODECHECK(table[index].vbe_mode == 0x0161u);
            MODECHECK(table[index].pitch == 2048u);
            MODECHECK(masks[index].red == 0x0000f800ul);
            break;
        case 32u:
            MODECHECK(table[index].vbe_mode == 0x0162u);
            MODECHECK(table[index].pitch == 4096u);
            MODECHECK(masks[index].red == 0x00ff0000ul);
            MODECHECK(masks[index].green == 0x0000ff00ul);
            MODECHECK(masks[index].blue == 0x000000fful);
            break;
        default:
            MODECHECK(0);
            break;
        }
        /* The GDIINFO dimensions come from the width, and 1024 is 407/203
         * whatever the height is. */
        MODECHECK(table[index].english_low == 407);
        MODECHECK(table[index].english_high == 203);
    }
    MODECHECK(seen_576 == 3u);

    /*
     * And the panel's own limit, which is the whole reason this machine is the
     * fixture: 1024x768 is in the baseline table and this BIOS cannot set it,
     * but nothing in the scan says so - the mode simply is not among the
     * records. Admission cannot infer a refusal from an absence, which is why
     * hiding is a separate decision made against a scan known to be complete.
     */
    for (index = 0u; index < 6u; ++index) {
        MODECHECK(scanned[index].summary.height <= 576u);
    }
}

/*
 * The QEMU std-vga mode list, from a DOS capture of the guest this family
 * ships for (SeaBIOS VBE, VBE 3.0, 16 MiB reported, 93 modes listed and
 * terminated).
 *
 * Only the modes that survive admission are listed below - the capture's other
 * 44 rows are 18 without a linear framebuffer, 19 at 24 bpp and 7 at 15 bpp,
 * each of which has its own test above. What these 49 rows are here for is the
 * pressure they put on the *published* lists, which no hand-built fixture had
 * reproduced: 48 distinct geometries and depths against 64 table rows and 32
 * DirectDraw slots.
 *
 * Two facts fall out, and both are load-bearing rather than incidental:
 *
 *   - mode 0013h and mode 0146h both describe 320x200x8, so a real BIOS list
 *     contains duplicate geometry at the same depth and the merge has to
 *     collapse it;
 *   - the DirectDraw subset fills 28 of its 32 slots with 8- and 16-bpp rows,
 *     leaving four for high colour, so an ordinary 1024x768x32 desktop is *not*
 *     in the ordinary subset. That is what makes "guarantee the current desktop
 *     row is present" a requirement and not a nicety.
 *
 * The pitch is width * bytes-per-pixel throughout, which is what the capture
 * reports for every one of these modes.
 */
struct qemu_row {
    v9x_u16 mode;
    v9x_u16 width;
    v9x_u16 height;
    v9x_u16 bpp;
};

static const struct qemu_row qemu_stdvga[] = {
    /* 8 bpp: nine rows, two of them the same 320x200. */
    { 0x0100u,  640u,  400u,  8u }, { 0x0101u,  640u,  480u,  8u },
    { 0x0103u,  800u,  600u,  8u }, { 0x0105u, 1024u,  768u,  8u },
    { 0x0107u, 1280u, 1024u,  8u }, { 0x011Cu, 1600u, 1200u,  8u },
    { 0x0146u,  320u,  200u,  8u }, { 0x0148u, 1152u,  864u,  8u },
    { 0x0013u,  320u,  200u,  8u },
    /* 16 bpp: twenty rows. */
    { 0x010Eu,  320u,  200u, 16u }, { 0x0111u,  640u,  480u, 16u },
    { 0x0114u,  800u,  600u, 16u }, { 0x0117u, 1024u,  768u, 16u },
    { 0x011Au, 1280u, 1024u, 16u }, { 0x011Eu, 1600u, 1200u, 16u },
    { 0x014Au, 1152u,  864u, 16u }, { 0x0175u, 1280u,  768u, 16u },
    { 0x0178u, 1280u,  800u, 16u }, { 0x017Bu, 1280u,  960u, 16u },
    { 0x017Eu, 1440u,  900u, 16u }, { 0x0181u, 1400u, 1050u, 16u },
    { 0x0184u, 1680u, 1050u, 16u }, { 0x0187u, 1920u, 1200u, 16u },
    { 0x018Au, 2560u, 1600u, 16u }, { 0x018Du, 1280u,  720u, 16u },
    { 0x0190u, 1920u, 1080u, 16u }, { 0x0193u, 1600u,  900u, 16u },
    { 0x0196u, 2560u, 1440u, 16u }, { 0x0199u, 3840u, 2160u, 16u },
    /* 32 bpp: twenty rows. */
    { 0x0140u,  320u,  200u, 32u }, { 0x0141u,  640u,  400u, 32u },
    { 0x0142u,  640u,  480u, 32u }, { 0x0143u,  800u,  600u, 32u },
    { 0x0144u, 1024u,  768u, 32u }, { 0x0145u, 1280u, 1024u, 32u },
    { 0x0147u, 1600u, 1200u, 32u }, { 0x014Cu, 1152u,  864u, 32u },
    { 0x0177u, 1280u,  768u, 32u }, { 0x017Au, 1280u,  800u, 32u },
    { 0x017Du, 1280u,  960u, 32u }, { 0x0180u, 1440u,  900u, 32u },
    { 0x0183u, 1400u, 1050u, 32u }, { 0x0186u, 1680u, 1050u, 32u },
    { 0x0189u, 1920u, 1200u, 32u }, { 0x018Cu, 2560u, 1600u, 32u },
    { 0x018Fu, 1280u,  720u, 32u }, { 0x0192u, 1920u, 1080u, 32u },
    { 0x0195u, 1600u,  900u, 32u }, { 0x0198u, 2560u, 1440u, 32u }
};
#define QEMU_STDVGA_COUNT \
    ((v9x_u16)(sizeof(qemu_stdvga) / sizeof(qemu_stdvga[0])))

/* V9X_DD_MODE_COUNT, mirrored rather than included: it lives in
 * include\velocity9x\win9x_ddraw_abi.h, which is a Windows-facing header the
 * host suite deliberately stays out of. The build checks assert the ABI's own
 * value; what this pins is the arithmetic that value forces on this list. */
#define QEMU_DD_SLOTS ((v9x_u16)32u)

static void test_qemu_stdvga_list(void)
{
    struct v9x_vbe_scan_entry scanned[QEMU_STDVGA_COUNT];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u16 indices[QEMU_DD_SLOTS];
    v9x_u16 count;
    v9x_u16 chosen;
    v9x_u16 dropped = 0xffffu;
    v9x_u16 index;
    v9x_u16 low_depth;
    v9x_u16 desktop_1024x768x32;

    for (index = 0u; index < QEMU_STDVGA_COUNT; ++index) {
        make_entry(&scanned[index], qemu_stdvga[index].mode,
                   qemu_stdvga[index].width, qemu_stdvga[index].height,
                   qemu_stdvga[index].bpp,
                   (v9x_u16)(qemu_stdvga[index].width *
                             (qemu_stdvga[index].bpp / 8u)));
    }

    /* 16 MiB, as 4F00h reports on this guest. 3840x2160 at 16 bpp needs
     * 15.8 MiB of it and is admitted; the same geometry at 32 bpp is not in
     * the list at all, which is the BIOS being sensible rather than us. */
    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, QEMU_STDVGA_COUNT,
                                     256ul * 65536ul,
                                     table, masks, V9X_MODE_TABLE_MAX,
                                     &dropped);

    /* 49 scanned rows, one a duplicate geometry, seven matching baseline rows
     * in place: 48 rows, and room to spare in a 64-row table. */
    MODECHECK(count == 48u);
    MODECHECK(dropped == 0u);

    /* Every baseline row was corroborated, so none of them is contradicted on
     * this target and row zero keeps its place and its mode number. */
    MODECHECK(table[0].vbe_mode == 0x0101u);
    MODECHECK(table[3].width == 640u && table[3].height == 400u);
    MODECHECK(table[3].vbe_mode == 0x0100u);

    /* The duplicate collapsed: exactly one 320x200x8 row. */
    {
        v9x_u16 seen = 0u;
        for (index = 0u; index < count; ++index) {
            if (table[index].width == 320u && table[index].height == 200u &&
                table[index].bits_per_pixel == 8u) {
                ++seen;
            }
        }
        MODECHECK(seen == 1u);
    }

    /* No 24-bpp row reached the table from a list that offered nineteen. */
    for (index = 0u; index < count; ++index) {
        MODECHECK(table[index].bits_per_pixel != 24u);
        MODECHECK(table[index].bits_per_pixel != 15u);
    }

    /*
     * DirectDraw now has to choose, which on this target it has never had to
     * do in a test before: 48 rows into 32 slots.
     */
    chosen = v9x_vbe_dd_subset(table, count, 0, indices, QEMU_DD_SLOTS);
    MODECHECK(chosen == QEMU_DD_SLOTS);

    low_depth = 0u;
    desktop_1024x768x32 = 0u;
    for (index = 0u; index < chosen; ++index) {
        const V9X_HW16_MODE *row = &table[indices[index]];
        if (row->bits_per_pixel == 8u || row->bits_per_pixel == 16u) {
            ++low_depth;
        }
        if (row->width == 1024u && row->height == 768u &&
            row->bits_per_pixel == 32u) {
            desktop_1024x768x32 = 1u;
        }
    }
    /* Twenty-eight 8- and 16-bpp rows take priority, leaving four slots. */
    MODECHECK(low_depth == 28u);
    /*
     * Smallest-first alone cut an ordinary 1024x768x32 desktop here, because
     * four smaller high-colour modes came first. The standard resolutions
     * now come first at every depth (test_dd_subset_standard_modes_first),
     * so it is kept. dd16.c still substitutes the active row for a desktop
     * outside them, such as 1280x1024x32.
     */
    MODECHECK(desktop_1024x768x32 == 1u);
}

/* More accepted modes than the table can hold: keep what fits, count the rest,
 * and do not write past the end. */
static void test_overflow_is_bounded(void)
{
    struct v9x_vbe_scan_entry scanned[80];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u16 count;
    v9x_u16 dropped = 0u;
    v9x_u16 index;

    /* 80 distinct drivable modes; heights step so each (w,h,bpp) is unique. */
    for (index = 0u; index < 80u; ++index) {
        make_entry(&scanned[index], (v9x_u16)(0x0200u + index),
                   640u, (v9x_u16)(400u + index), 8u, 640u);
    }
    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, 80u, 0ul, table, masks,
                                     V9X_MODE_TABLE_MAX, &dropped);
    MODECHECK(count == V9X_MODE_TABLE_MAX);
    /* Heights run 400..479, so exactly one of the 80 - 640x400x8 - is already
     * a baseline row and updates it in place. The other 79 each want a new
     * row, and the table had room for V9X_MODE_TABLE_MAX - 7 of them. */
    MODECHECK(dropped == (v9x_u16)(79u - (V9X_MODE_TABLE_MAX -
                                         BASELINE_SEVEN_COUNT)));
    MODECHECK(table[0].width == 640u && table[0].bits_per_pixel == 8u);

    /* A capacity below the baseline count still must not overrun. */
    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, 80u, 0ul, table, masks,
                                     3u, &dropped);
    MODECHECK(count == 3u);
    MODECHECK(dropped != 0u);

    /* Degenerate arguments. */
    MODECHECK(v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                       0, 0u, 0ul, 0, masks,
                                       V9X_MODE_TABLE_MAX, 0) == 0u);
    MODECHECK(v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                       0, 0u, 0ul, table, masks, 0u, 0) == 0u);
}

/*
 * The DirectDraw subset. The shared block holds fewer rows than the table can,
 * so the choice of which to publish is policy and gets asserted.
 */
static void test_dd_subset(void)
{
    V9X_HW16_MODE table[10];
    v9x_u16 indices[10];
    v9x_u16 chosen;
    v9x_u16 index;

    memset(table, 0, sizeof(table));
    /* Three 8/16-bpp rows and four high-colour ones in deliberately
     * non-ascending area order. */
    table[0].width =  640u; table[0].height = 480u; table[0].bits_per_pixel =  8u;
    table[1].width = 1024u; table[1].height = 768u; table[1].bits_per_pixel = 16u;
    table[2].width =  800u; table[2].height = 600u; table[2].bits_per_pixel = 16u;
    table[3].width = 1280u; table[3].height = 1024u; table[3].bits_per_pixel = 32u;
    table[4].width =  640u; table[4].height = 480u; table[4].bits_per_pixel = 32u;
    table[5].width = 1024u; table[5].height = 768u; table[5].bits_per_pixel = 24u;
    table[6].width =  800u; table[6].height = 600u; table[6].bits_per_pixel = 32u;

    chosen = v9x_vbe_dd_subset(table, 7u, 0, indices, 10u);
    MODECHECK(chosen == 7u);
    /* 640x480, 800x600 and 1024x768 at every depth first, in table order. */
    MODECHECK(indices[0] == 0u);
    MODECHECK(indices[1] == 1u);
    MODECHECK(indices[2] == 2u);
    MODECHECK(indices[3] == 4u);
    MODECHECK(indices[4] == 5u);
    MODECHECK(indices[5] == 6u);
    /* Then the rest of high colour by ascending area: 1280x1024. */
    MODECHECK(indices[6] == 3u);

    /* Truncation keeps the standard resolutions. */
    chosen = v9x_vbe_dd_subset(table, 7u, 0, indices, 5u);
    MODECHECK(chosen == 5u);
    MODECHECK(indices[3] == 4u);
    MODECHECK(indices[4] == 5u);
    for (index = 0u; index < chosen; ++index) {
        MODECHECK(indices[index] != 3u); /* the largest was cut */
    }

    MODECHECK(v9x_vbe_dd_subset(table, 7u, 0, indices, 0u) == 0u);
    MODECHECK(v9x_vbe_dd_subset(0, 7u, 0, indices, 10u) == 0u);
}

/*
 * M-BXMFA8's HD 5450 BIOS publishes 40 rows against 32 slots. Smallest-first
 * high colour kept 320x200 to 720x400 at 32 bpp and cut 640x480x32, and on a
 * 1024x768x32 desktop dd16.c's active-row rule then took the last slot -
 * 640x480x32 - so V9XD32's SetDisplayMode(640, 480, 32) failed (boot 43,
 * docs\decisions\2026-10-29-cedar-dd-mode-subset.md). The resolutions
 * programs ask for come first, at every depth.
 */
static void test_dd_subset_standard_modes_first(void)
{
    V9X_HW16_MODE table[11];
    v9x_u16 indices[11];
    v9x_u16 chosen;
    v9x_u16 index;
    v9x_u16 found;

    memset(table, 0, sizeof(table));
    table[0].width =  640u; table[0].height = 480u; table[0].bits_per_pixel =  8u;
    table[1].width =  800u; table[1].height = 600u; table[1].bits_per_pixel =  8u;
    table[2].width = 1024u; table[2].height = 768u; table[2].bits_per_pixel =  8u;
    table[3].width =  640u; table[3].height = 480u; table[3].bits_per_pixel = 16u;
    table[4].width = 1600u; table[4].height = 1200u; table[4].bits_per_pixel = 16u;
    table[5].width =  320u; table[5].height = 200u; table[5].bits_per_pixel = 32u;
    table[6].width =  320u; table[6].height = 240u; table[6].bits_per_pixel = 32u;
    table[7].width =  512u; table[7].height = 384u; table[7].bits_per_pixel = 32u;
    table[8].width =  640u; table[8].height = 480u; table[8].bits_per_pixel = 32u;
    table[9].width =  800u; table[9].height = 600u; table[9].bits_per_pixel = 32u;
    table[10].width = 1024u; table[10].height = 768u; table[10].bits_per_pixel = 32u;

    chosen = v9x_vbe_dd_subset(table, 11u, 0, indices, 8u);
    MODECHECK(chosen == 8u);
    /* The three standard resolutions at 32 bpp, and the 1600x1200x16 row
     * after them; the small high-colour rows are what the cut takes. */
    for (found = 0u, index = 0u; index < chosen; ++index) {
        if (indices[index] == 8u || indices[index] == 9u ||
            indices[index] == 10u || indices[index] == 4u) {
            ++found;
        }
        MODECHECK(indices[index] != 5u && indices[index] != 6u &&
                  indices[index] != 7u);
    }
    MODECHECK(found == 4u);
    /* The last pick, which dd16.c's active row replaces, is never a
     * standard resolution while anything else was chosen. */
    MODECHECK(indices[chosen - 1u] == 4u);
}

static void test_masks_to_bits(void)
{
    struct v9x_vbe_scan_entry entry;
    v9x_u32 red = 1ul;
    v9x_u32 green = 1ul;
    v9x_u32 blue = 1ul;

    /* 5:6:5 as a BIOS reports it. */
    make_entry(&entry, 0x0111u, 640u, 480u, 16u, 1280u);
    MODECHECK(v9x_vbe_masks_to_bits(&entry.summary, &red, &green, &blue) ==
              V9X_TRUE);
    MODECHECK(red == 0x0000f800ul && green == 0x000007e0ul &&
              blue == 0x0000001ful);

    /* 32 bpp with a reserved byte. */
    make_entry(&entry, 0x0118u, 1024u, 768u, 32u, 4096u);
    MODECHECK(v9x_vbe_masks_to_bits(&entry.summary, &red, &green, &blue) ==
              V9X_TRUE);
    MODECHECK(red == 0x00ff0000ul && green == 0x0000ff00ul &&
              blue == 0x000000fful);

    /* 8 bpp is palettized: refused, masks zeroed. */
    make_entry(&entry, 0x0101u, 640u, 480u, 8u, 640u);
    MODECHECK(v9x_vbe_masks_to_bits(&entry.summary, &red, &green, &blue) ==
              V9X_FALSE);
    MODECHECK(red == 0ul && green == 0ul && blue == 0ul);

    /* Overlapping channels describe nothing usable. */
    make_entry(&entry, 0x0118u, 1024u, 768u, 32u, 4096u);
    entry.summary.green_field_position = 16u;
    MODECHECK(v9x_vbe_masks_to_bits(&entry.summary, &red, &green, &blue) ==
              V9X_FALSE);

    /* A channel that does not fit inside the pixel. */
    make_entry(&entry, 0x0111u, 640u, 480u, 16u, 1280u);
    entry.summary.red_field_position = 14u;
    MODECHECK(v9x_vbe_masks_to_bits(&entry.summary, &red, &green, &blue) ==
              V9X_FALSE);

    MODECHECK(v9x_vbe_masks_to_bits(0, &red, &green, &blue) == V9X_FALSE);
}

/* Every refusal names the rule it failed, and OK appears exactly where the
 * boolean acceptor says yes. */
static void test_admit_reasons(void)
{
    struct v9x_vbe_scan_entry entry;

    MODECHECK(v9x_vbe_scan_admit(0, 0ul) == V9X_VBE_ADMIT_UNSUPPORTED);

    make_entry(&entry, 0x0111u, 640u, 480u, 16u, 1280u);
    MODECHECK(v9x_vbe_scan_admit(&entry, 0ul) == V9X_VBE_ADMIT_OK);
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_TRUE);

    make_entry(&entry, 0x0111u, 640u, 480u, 16u, 1280u);
    entry.summary.attributes = 0x0080u; /* linear but unsupported */
    MODECHECK(v9x_vbe_scan_admit(&entry, 0ul) == V9X_VBE_ADMIT_UNSUPPORTED);

    make_entry(&entry, 0x0111u, 640u, 480u, 16u, 1280u);
    entry.summary.attributes = 0x0001u; /* supported but banked only */
    MODECHECK(v9x_vbe_scan_admit(&entry, 0ul) == V9X_VBE_ADMIT_NON_LINEAR);

    make_entry(&entry, 0x0111u, 640u, 480u, 16u, 1280u);
    entry.summary.memory_model = 3u; /* planar */
    MODECHECK(v9x_vbe_scan_admit(&entry, 0ul) == V9X_VBE_ADMIT_MEMORY_MODEL);

    make_entry(&entry, 0x0111u, 640u, 480u, 16u, 1280u);
    entry.summary.phys_base = 0x000a0000ul;
    MODECHECK(v9x_vbe_scan_admit(&entry, 0ul) == V9X_VBE_ADMIT_PHYS_BASE);

    make_entry(&entry, 0x0112u, 640u, 480u, 24u, 1920u);
    MODECHECK(v9x_vbe_scan_admit(&entry, 0ul) == V9X_VBE_ADMIT_DEPTH);

    make_entry(&entry, 0x0111u, 4096u, 480u, 16u, 8192u);
    MODECHECK(v9x_vbe_scan_admit(&entry, 0ul) == V9X_VBE_ADMIT_GEOMETRY);

    make_entry(&entry, 0x0111u, 640u, 480u, 16u, 640u); /* short stride */
    MODECHECK(v9x_vbe_scan_admit(&entry, 0ul) == V9X_VBE_ADMIT_STRIDE);

    make_entry(&entry, 0x0117u, 1024u, 768u, 16u, 2048u);
    MODECHECK(v9x_vbe_scan_admit(&entry, 1024ul * 1024ul) ==
              V9X_VBE_ADMIT_VRAM);

    make_entry(&entry, 0x0144u, 1024u, 768u, 32u, 4096u);
    entry.summary.red_mask_size = 0u; /* direct colour, no red channel */
    MODECHECK(v9x_vbe_scan_admit(&entry, 0ul) == V9X_VBE_ADMIT_LAYOUT);
    MODECHECK(v9x_vbe_scan_accept(&entry, 0ul) == V9X_FALSE);
}

/*
 * A record shaped like the S3 BIOSes' (2026-08-20-vbe-mode-inventory.md):
 * attributes 001Bh - supported, colour, graphics, no linear bit - and no
 * PhysBasePtr or linear stride, because a VBE 1.2 BIOS has neither field.
 */
static void make_s3_entry(struct v9x_vbe_scan_entry *entry, v9x_u16 number,
                          v9x_u16 width, v9x_u16 height, v9x_u16 bpp,
                          v9x_u16 stride)
{
    make_entry(entry, number, width, height, bpp, stride);
    entry->summary.attributes = 0x001bu;
    entry->summary.phys_base = 0ul;
    entry->summary.lin_bytes_per_scan_line = 0u;
}

/* The aperture flag waives the two aperture rules and nothing else. */
static void test_aperture_known_waives_aperture_rules(void)
{
    struct v9x_vbe_scan_entry entry;
    const v9x_u16 known = V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN;

    make_s3_entry(&entry, 0x0111u, 640u, 480u, 16u, 1280u);
    MODECHECK(v9x_vbe_scan_admit(&entry, 0ul) == V9X_VBE_ADMIT_NON_LINEAR);
    MODECHECK(v9x_vbe_scan_admit_flags(&entry, 0ul, 0u) ==
              V9X_VBE_ADMIT_NON_LINEAR);
    MODECHECK(v9x_vbe_scan_admit_flags(&entry, 0ul, known) ==
              V9X_VBE_ADMIT_OK);

    /* Linear bit set, base in real-mode memory: the second aperture rule. */
    make_entry(&entry, 0x0111u, 640u, 480u, 16u, 1280u);
    entry.summary.phys_base = 0x000a0000ul;
    MODECHECK(v9x_vbe_scan_admit_flags(&entry, 0ul, 0u) ==
              V9X_VBE_ADMIT_PHYS_BASE);
    MODECHECK(v9x_vbe_scan_admit_flags(&entry, 0ul, known) ==
              V9X_VBE_ADMIT_OK);

    /* Every rule about the mode itself still holds under the flag. */
    make_s3_entry(&entry, 0x0111u, 640u, 480u, 16u, 1280u);
    entry.summary.attributes = 0x001au; /* not supported in hardware */
    MODECHECK(v9x_vbe_scan_admit_flags(&entry, 0ul, known) ==
              V9X_VBE_ADMIT_UNSUPPORTED);
    make_s3_entry(&entry, 0x0110u, 640u, 480u, 15u, 1280u);
    MODECHECK(v9x_vbe_scan_admit_flags(&entry, 0ul, known) ==
              V9X_VBE_ADMIT_DEPTH);
    make_s3_entry(&entry, 0x0012u, 640u, 480u, 8u, 80u);
    entry.summary.memory_model = 3u; /* planar */
    MODECHECK(v9x_vbe_scan_admit_flags(&entry, 0ul, known) ==
              V9X_VBE_ADMIT_MEMORY_MODEL);
    make_s3_entry(&entry, 0x0117u, 1024u, 768u, 16u, 2048u);
    MODECHECK(v9x_vbe_scan_admit_flags(&entry, 1024ul * 1024ul, known) ==
              V9X_VBE_ADMIT_VRAM);
    make_s3_entry(&entry, 0x0111u, 640u, 480u, 16u, 640u);
    MODECHECK(v9x_vbe_scan_admit_flags(&entry, 0ul, known) ==
              V9X_VBE_ADMIT_STRIDE);
}

/*
 * The merge the flag exists for: a BIOS listing 16-bpp modes below 640x480,
 * on a 2 MiB card. The low-resolution numbers are placeholders - which ones a
 * given S3 BIOS uses is what the guest inventory reports - but their shape is
 * the 1.2 one, so without the flag none of the list is admitted at all.
 */
static void test_aperture_known_merges_an_s3_list(void)
{
    struct v9x_vbe_scan_entry scanned[6];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u8 publication[V9X_MODE_TABLE_MAX];
    v9x_u16 reasons[V9X_VBE_ADMIT_REASON_COUNT];
    v9x_u16 dropped = 0xffffu;
    v9x_u16 first = 0xffffu;
    v9x_u16 count;
    v9x_u16 published;
    const v9x_u32 two_mib = 2ul * 1024ul * 1024ul;
    const v9x_u16 known = V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN;

    make_s3_entry(&scanned[0], 0x0101u, 640u, 480u, 8u, 640u);
    make_s3_entry(&scanned[1], 0x0111u, 640u, 480u, 16u, 1280u);
    make_s3_entry(&scanned[2], 0x0110u, 640u, 480u, 15u, 1280u);
    make_s3_entry(&scanned[3], 0x0224u, 512u, 384u, 16u, 1024u);
    make_s3_entry(&scanned[4], 0x0214u, 320u, 240u, 16u, 640u);
    make_s3_entry(&scanned[5], 0x0234u, 400u, 300u, 16u, 800u);

    /* Unflagged: the whole list is refused as banked, the table is the
     * baseline, and a trusted scan that admitted nothing hides nothing. */
    count = v9x_vbe_build_mode_table_ex(baseline_seven, BASELINE_SEVEN_COUNT,
                                        scanned, 6u, two_mib, 0u, 0,
                                        table, masks, V9X_MODE_TABLE_MAX,
                                        &dropped, reasons);
    MODECHECK(count == BASELINE_SEVEN_COUNT);
    MODECHECK(reasons[V9X_VBE_ADMIT_NON_LINEAR] == 6u);
    published = v9x_vbe_publish_rows(table, count, BASELINE_SEVEN_COUNT,
                                     scanned, 6u, two_mib, 0u, V9X_TRUE,
                                     publication, &first);
    MODECHECK(published == count);

    /* Flagged: two merge into baseline rows, the 15-bpp one is refused on
     * depth, and the three small 16-bpp modes are appended smallest first. */
    count = v9x_vbe_build_mode_table_ex(baseline_seven, BASELINE_SEVEN_COUNT,
                                        scanned, 6u, two_mib, known, 0,
                                        table, masks, V9X_MODE_TABLE_MAX,
                                        &dropped, reasons);
    MODECHECK(count == BASELINE_SEVEN_COUNT + 3u);
    MODECHECK(dropped == 0u);
    MODECHECK(reasons[V9X_VBE_ADMIT_OK] == 3u);
    MODECHECK(reasons[V9X_VBE_ADMIT_DUPLICATE] == 2u);
    MODECHECK(reasons[V9X_VBE_ADMIT_DEPTH] == 1u);
    MODECHECK(table[7].width == 320u && table[7].height == 240u &&
              table[7].bits_per_pixel == 16u && table[7].pitch == 640u &&
              table[7].vbe_mode == 0x0214u);
    MODECHECK(table[8].width == 400u && table[8].vbe_mode == 0x0234u &&
              table[8].pitch == 800u);
    MODECHECK(table[9].width == 512u && table[9].vbe_mode == 0x0224u &&
              table[9].pitch == 1024u);

    /* Published under the same flag: the listed baseline geometries and the
     * appended rows stay; baseline geometries the BIOS did not list are
     * hidden, exactly as on a tier-0 card. */
    published = v9x_vbe_publish_rows(table, count, BASELINE_SEVEN_COUNT,
                                     scanned, 6u, two_mib, known, V9X_TRUE,
                                     publication, &first);
    MODECHECK(first == 0u);
    MODECHECK(publication[0] == V9X_MODE_PUB_PUBLISHED); /* 640x480x8 */
    MODECHECK(publication[4] == V9X_MODE_PUB_PUBLISHED); /* 640x480x16 */
    MODECHECK(publication[1] == V9X_MODE_PUB_HIDE_SCAN); /* 800x600x8 */
    MODECHECK(publication[7] == V9X_MODE_PUB_PUBLISHED);
    MODECHECK(publication[8] == V9X_MODE_PUB_PUBLISHED);
    MODECHECK(publication[9] == V9X_MODE_PUB_PUBLISHED);
    MODECHECK(published == 5u);
}

/* One refusal from a family predicate, tallied under known-defect; the
 * predicate cannot admit what the generic rules refused. */
static v9x_u16 distrust_360_wide(const struct v9x_vbe_scan_entry *entry)
{
    return entry->summary.width == 360u ? V9X_TRUE : V9X_FALSE;
}

static void test_build_ex_reasons_and_distrust(void)
{
    struct v9x_vbe_scan_entry scanned[4];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u16 reasons[V9X_VBE_ADMIT_REASON_COUNT];
    v9x_u16 dropped = 0xffffu;
    v9x_u16 count;

    make_entry(&scanned[0], 0x0111u, 640u, 480u, 16u, 1280u); /* merges */
    make_entry(&scanned[1], 0x0190u, 1920u, 1080u, 16u, 3840u); /* appends */
    make_entry(&scanned[2], 0x0180u, 360u, 240u, 16u, 720u);  /* distrusted */
    make_entry(&scanned[3], 0x0112u, 640u, 480u, 24u, 1920u); /* depth */

    count = v9x_vbe_build_mode_table_ex(baseline_seven, BASELINE_SEVEN_COUNT,
                                        scanned, 4u, 0ul, 0u, distrust_360_wide,
                                        table, masks, V9X_MODE_TABLE_MAX,
                                        &dropped, reasons);
    MODECHECK(count == BASELINE_SEVEN_COUNT + 1u);
    MODECHECK(dropped == 0u);
    MODECHECK(reasons[V9X_VBE_ADMIT_OK] == 1u);
    MODECHECK(reasons[V9X_VBE_ADMIT_DUPLICATE] == 1u);
    MODECHECK(reasons[V9X_VBE_ADMIT_KNOWN_DEFECT] == 1u);
    MODECHECK(reasons[V9X_VBE_ADMIT_DEPTH] == 1u);
    MODECHECK(reasons[V9X_VBE_ADMIT_TABLE_FULL] == 0u);

    /* Without the predicate, the 360-wide row is admitted: the predicate only
     * narrows. */
    count = v9x_vbe_build_mode_table_ex(baseline_seven, BASELINE_SEVEN_COUNT,
                                        scanned, 4u, 0ul, 0u, 0,
                                        table, masks, V9X_MODE_TABLE_MAX,
                                        &dropped, reasons);
    MODECHECK(count == BASELINE_SEVEN_COUNT + 2u);
    MODECHECK(reasons[V9X_VBE_ADMIT_OK] == 2u);
    MODECHECK(reasons[V9X_VBE_ADMIT_KNOWN_DEFECT] == 0u);
}

/* Publication: the GMA950 shape. A trustworthy scan that admits only two of
 * the seven baseline geometries hides the other five; appended rows publish;
 * fallback is the first published row. */
/*
 * The 15/16 bpp VESA pairs, and the modes that have no partner.
 *
 * The direction matters and is the whole reason this is one function rather
 * than two lookups: a caller asks "what do I program instead of this 5:6:5
 * mode", so the 5:6:5 number is the key and the 5:5:5 number is the answer.
 * Asking it about a 5:5:5 mode has to return zero rather than the same mode
 * back, or a driver already in 5:5:5 would think it had a sibling to switch
 * to and switch to itself forever.
 */
static void test_555_mode_pairs(void)
{
    MODECHECK(v9x_vbe_mode_555(0x0111u) == 0x0110u);   /*  640x480  */
    MODECHECK(v9x_vbe_mode_555(0x0114u) == 0x0113u);   /*  800x600  */
    MODECHECK(v9x_vbe_mode_555(0x0117u) == 0x0116u);   /* 1024x768  */
    MODECHECK(v9x_vbe_mode_555(0x011au) == 0x0119u);   /* 1280x1024 */
    MODECHECK(v9x_vbe_mode_555(0x010eu) == 0x010du);   /*  320x200  */

    /* A 15 bpp mode is not its own sibling. */
    MODECHECK(v9x_vbe_mode_555(0x0110u) == 0u);
    MODECHECK(v9x_vbe_mode_555(0x0113u) == 0u);

    /* 640x400 at 16 bpp - VBE 0x103 is 800x600x8 and 0x100 is 640x400x8; no
     * 16 bpp 640x400 mode is standard, so nothing here pairs with one. */
    MODECHECK(v9x_vbe_mode_555(0x0100u) == 0u);
    MODECHECK(v9x_vbe_mode_555(0x0101u) == 0u);
    MODECHECK(v9x_vbe_mode_555(0x0103u) == 0u);

    /* The 32 bpp modes, which sit next to their 16 bpp partners in every
     * family table and must not be mistaken for them. */
    MODECHECK(v9x_vbe_mode_555(0x0112u) == 0u);
    MODECHECK(v9x_vbe_mode_555(0x0115u) == 0u);
    MODECHECK(v9x_vbe_mode_555(0x0118u) == 0u);

    /* Above the standard numbering a BIOS numbers modes itself and nothing
     * pairs. 0x0211 is the S3 mode this project has met on real cards. */
    MODECHECK(v9x_vbe_mode_555(0x0211u) == 0u);
    MODECHECK(v9x_vbe_mode_555(0x011bu) == 0u);
    MODECHECK(v9x_vbe_mode_555(0u) == 0u);
}

/* A 15 bpp mode as an ATI BIOS reports it: BitsPerPixel 15, 5:5:5 masks. */
static void make_entry_555(struct v9x_vbe_scan_entry *entry, v9x_u16 number,
                           v9x_u16 width, v9x_u16 height, v9x_u16 stride)
{
    make_entry(entry, number, width, height, 16u, stride);
    entry->summary.bits_per_pixel = 15u;
    entry->summary.red_field_position = 10u;
    entry->summary.green_mask_size = 5u;
}

/*
 * The 15 bpp sibling found in the scan when the number is the BIOS's own.
 *
 * The Rage XL's list (A8U4I5, boot 482, V9XBOOT.INI) pairs every 16 bpp mode
 * with a 15 bpp one, numbered one below it above 0x11B: 0x0223/0x0224 is
 * 512x384 and 0x0233/0x0234 is 400x300. The VESA table cannot know these, so
 * Wipeout's title and Assault Rigs' menus ran 5:6:5 on a 5:5:5 desktop. The
 * scan's own answer is what pairs them, and only a twin that matches in
 * geometry, layout, linear framebuffer and stride counts - a mode set onto a
 * sibling with another stride would shred the picture.
 */
static void test_555_sibling_from_scan(void)
{
    struct v9x_vbe_scan_entry scanned[8];

    make_entry(&scanned[0], 0x0222u, 512u, 384u, 8u, 512u);
    make_entry_555(&scanned[1], 0x0223u, 512u, 384u, 1024u);
    make_entry(&scanned[2], 0x0224u, 512u, 384u, 16u, 1024u);
    make_entry(&scanned[3], 0x0225u, 512u, 384u, 24u, 1536u);
    make_entry_555(&scanned[4], 0x0233u, 400u, 300u, 800u);
    make_entry(&scanned[5], 0x0234u, 400u, 300u, 16u, 800u);
    make_entry_555(&scanned[6], 0x0110u, 640u, 480u, 1280u);
    make_entry(&scanned[7], 0x0111u, 640u, 480u, 16u, 1280u);

    MODECHECK(v9x_vbe_sibling_555(0x0224u, scanned, 8u) == 0x0223u);
    MODECHECK(v9x_vbe_sibling_555(0x0234u, scanned, 8u) == 0x0233u);
    MODECHECK(v9x_vbe_sibling_555(0x0111u, scanned, 8u) == 0x0110u);

    /* The VESA pairs need no scan; the BIOS's own numbers do. */
    MODECHECK(v9x_vbe_sibling_555(0x0111u, 0, 0u) == 0x0110u);
    MODECHECK(v9x_vbe_sibling_555(0x0224u, 0, 0u) == 0u);

    /* A 5:5:5 mode, an 8 bpp one and a mode the scan never listed have no
     * sibling. */
    MODECHECK(v9x_vbe_sibling_555(0x0223u, scanned, 8u) == 0u);
    MODECHECK(v9x_vbe_sibling_555(0x0222u, scanned, 8u) == 0u);
    MODECHECK(v9x_vbe_sibling_555(0x0244u, scanned, 8u) == 0u);

    /* A twin with another stride, without a linear framebuffer, or with
     * another height is not one. */
    scanned[1].summary.bytes_per_scan_line = 1088u;
    scanned[1].summary.lin_bytes_per_scan_line = 1088u;
    MODECHECK(v9x_vbe_sibling_555(0x0224u, scanned, 8u) == 0u);
    make_entry_555(&scanned[1], 0x0223u, 512u, 384u, 1024u);
    scanned[1].summary.attributes = V9X_VBE_ATTR_SUPPORTED;
    MODECHECK(v9x_vbe_sibling_555(0x0224u, scanned, 8u) == 0u);
    make_entry_555(&scanned[1], 0x0223u, 512u, 480u, 1024u);
    MODECHECK(v9x_vbe_sibling_555(0x0224u, scanned, 8u) == 0u);

    /* A second 5:6:5 mode of the same geometry is not a 5:5:5 sibling. */
    make_entry(&scanned[1], 0x0223u, 512u, 384u, 16u, 1024u);
    MODECHECK(v9x_vbe_sibling_555(0x0224u, scanned, 8u) == 0u);
}

/*
 * Automatic is 5:5:5 under hardware Direct3D and 5:6:5 everywhere else, and
 * an explicit setting is obeyed whatever Direct3D resolved to.
 *
 * The state codes stand in for the chips: HARDWARE is reachable only on S3D
 * silicon, NONE is a Trio64 or a VESA card, SOFTWARE is the CPU rasterizer on
 * anything. A typo in the key is automatic too - the safe reading of a value
 * nobody defined is the one the machine would have chosen unasked.
 */
static void test_highcolor_resolve(void)
{
    MODECHECK(v9x_highcolor_resolve(V9X_HIGHCOLOR_AUTO,
                                    V9X_D3D_STATE_HARDWARE, V9X_TRUE) ==
              V9X_HIGHCOLOR_555);
    MODECHECK(v9x_highcolor_resolve(V9X_HIGHCOLOR_AUTO,
                                    V9X_D3D_STATE_SOFTWARE, V9X_TRUE) ==
              V9X_HIGHCOLOR_565);
    MODECHECK(v9x_highcolor_resolve(V9X_HIGHCOLOR_AUTO,
                                    V9X_D3D_STATE_NONE, V9X_TRUE) ==
              V9X_HIGHCOLOR_565);
    MODECHECK(v9x_highcolor_resolve(V9X_HIGHCOLOR_AUTO,
                                    V9X_D3D_STATE_DISABLED, V9X_TRUE) ==
              V9X_HIGHCOLOR_565);
    MODECHECK(v9x_highcolor_resolve(V9X_HIGHCOLOR_AUTO,
                                    V9X_D3D_STATE_UNIMPLEMENTED, V9X_TRUE) ==
              V9X_HIGHCOLOR_565);

    /*
     * AN ENGINE THAT DOES NOT WANT 5:5:5 KEEPS 5:6:5, and this is the case
     * the third argument was added for.
     *
     * 555 was the ViRGE's requirement and this function applied it to the word
     * HARDWARE, which was every hardware engine there was. Gen3 is the second,
     * and every surface this project has measured on it is 5:6:5 - the fill
     * words, the probes and the 565 conversion fitted across 24 channels. A
     * Gen3 machine resolving 555 would have switched the desktop under streams
     * built for 565, and it was reachable: on a re-enable the engine's windows
     * are already mapped, so Direct3D resolves HARDWARE at the point the
     * layout is decided. Nothing else in the boot would have said so.
     */
    MODECHECK(v9x_highcolor_resolve(V9X_HIGHCOLOR_AUTO,
                                    V9X_D3D_STATE_HARDWARE, V9X_FALSE) ==
              V9X_HIGHCOLOR_565);

    /* Explicit wins in both directions, and over both engines. */
    MODECHECK(v9x_highcolor_resolve(V9X_HIGHCOLOR_565,
                                    V9X_D3D_STATE_HARDWARE, V9X_TRUE) ==
              V9X_HIGHCOLOR_565);
    MODECHECK(v9x_highcolor_resolve(V9X_HIGHCOLOR_555,
                                    V9X_D3D_STATE_NONE, V9X_FALSE) ==
              V9X_HIGHCOLOR_555);
    MODECHECK(v9x_highcolor_resolve(V9X_HIGHCOLOR_555,
                                    V9X_D3D_STATE_HARDWARE, V9X_FALSE) ==
              V9X_HIGHCOLOR_555);

    /* A value nobody defined is automatic, and still asks the engine. */
    MODECHECK(v9x_highcolor_resolve(24u, V9X_D3D_STATE_HARDWARE, V9X_TRUE) ==
              V9X_HIGHCOLOR_555);
    MODECHECK(v9x_highcolor_resolve(24u, V9X_D3D_STATE_HARDWARE, V9X_FALSE) ==
              V9X_HIGHCOLOR_565);
    MODECHECK(v9x_highcolor_resolve(1u, V9X_D3D_STATE_NONE, V9X_FALSE) ==
              V9X_HIGHCOLOR_565);
}

/* The 5:5:5 masks are 5:5:5, and the top bit is not claimed as alpha. */
static void test_555_masks(void)
{
    struct v9x_mode_masks masks;

    masks.red = 0xfffffffful;
    masks.green = 0xfffffffful;
    masks.blue = 0xfffffffful;
    v9x_mode_masks_555(&masks);
    MODECHECK(masks.red == 0x00007c00ul);
    MODECHECK(masks.green == 0x000003e0ul);
    MODECHECK(masks.blue == 0x0000001ful);
    MODECHECK((masks.red | masks.green | masks.blue) == 0x00007ffful);

    /* A null pointer is answered rather than dereferenced: this runs inside a
     * display driver's mode path. */
    v9x_mode_masks_555(0);
}

static void test_controller_scan_usable(void)
{
    /* 2.0 and later serve every family. */
    MODECHECK(v9x_vbe_controller_scan_usable(0x0200u, 0u) == V9X_TRUE);
    MODECHECK(v9x_vbe_controller_scan_usable(0x0300u, 0u) == V9X_TRUE);
    MODECHECK(v9x_vbe_controller_scan_usable(
                  0x0200u, V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN) == V9X_TRUE);

    /* 1.2 serves only a family that finds its aperture itself: the S3
     * Trio64 and Trio64V+ BIOSes. A tier-0 family keeps refusing it. */
    MODECHECK(v9x_vbe_controller_scan_usable(
                  0x0102u, V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN) == V9X_TRUE);
    MODECHECK(v9x_vbe_controller_scan_usable(0x0102u, 0u) == V9X_FALSE);

    /* Below 1.2 the ModeInfoBlock need not be complete: refused for all. */
    MODECHECK(v9x_vbe_controller_scan_usable(
                  0x0101u, V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN) == V9X_FALSE);
    MODECHECK(v9x_vbe_controller_scan_usable(
                  0x0100u, V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN) == V9X_FALSE);
    MODECHECK(v9x_vbe_controller_scan_usable(0u, 0u) == V9X_FALSE);
}

static void test_scan_may_append(void)
{
    /* 2.0 and later add rows the family table lacks, as before. */
    MODECHECK(v9x_vbe_scan_may_append(0x0200u) == V9X_TRUE);
    MODECHECK(v9x_vbe_scan_may_append(0x0300u) == V9X_TRUE);

    /* A 1.x scan only corrects and hides: on a 4 MiB Trio64 it would add
     * 0x120, 1600x1200x8, which the BIOS sets interlaced. */
    MODECHECK(v9x_vbe_scan_may_append(0x0102u) == V9X_FALSE);
    MODECHECK(v9x_vbe_scan_may_append(0x0101u) == V9X_FALSE);
    MODECHECK(v9x_vbe_scan_may_append(0u) == V9X_FALSE);
}

static void test_publish_hides_contradicted_baseline(void)
{
    struct v9x_vbe_scan_entry scanned[3];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u8 publication[V9X_MODE_TABLE_MAX];
    v9x_u16 first = 0xffffu;
    v9x_u16 count;
    v9x_u16 published;
    v9x_u16 index;

    make_entry(&scanned[0], 0x0101u, 640u, 480u, 8u, 640u);
    make_entry(&scanned[1], 0x0111u, 640u, 480u, 16u, 1280u);
    make_entry(&scanned[2], 0x0175u, 1280u, 768u, 16u, 2560u);

    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, 3u, 0ul,
                                     table, masks, V9X_MODE_TABLE_MAX, 0);
    MODECHECK(count == BASELINE_SEVEN_COUNT + 1u);

    published = v9x_vbe_publish_rows(table, count, BASELINE_SEVEN_COUNT,
                                     scanned, 3u, 0ul, 0u, V9X_TRUE,
                                     publication, &first);
    MODECHECK(published == 3u);
    MODECHECK(first == 0u); /* row zero (640x480x8) is alive */
    MODECHECK(publication[0] == V9X_MODE_PUB_PUBLISHED);
    MODECHECK(publication[4] == V9X_MODE_PUB_PUBLISHED); /* 640x480x16 */
    MODECHECK(publication[1] == V9X_MODE_PUB_HIDE_SCAN); /* 800x600x8 */
    MODECHECK(publication[3] == V9X_MODE_PUB_HIDE_SCAN); /* 640x400x8 */
    MODECHECK(publication[count - 1u] == V9X_MODE_PUB_PUBLISHED); /* appended */

    /* Same table, untrustworthy scan: everything published, exactly as
     * today. */
    published = v9x_vbe_publish_rows(table, count, BASELINE_SEVEN_COUNT,
                                     scanned, 3u, 0ul, 0u, V9X_FALSE,
                                     publication, &first);
    MODECHECK(published == count);
    for (index = 0u; index < count; ++index) {
        MODECHECK(publication[index] == V9X_MODE_PUB_PUBLISHED);
    }

    /* An empty cache contradicts nothing, even when trusted. */
    published = v9x_vbe_publish_rows(table, count, BASELINE_SEVEN_COUNT,
                                     scanned, 0u, 0ul, 0u, V9X_TRUE,
                                     publication, &first);
    MODECHECK(published == count);
    MODECHECK(first == 0u);
}

/* When even row zero is contradicted, fallback follows publication: the
 * first published row leads, and a scan that would hide everything instead
 * publishes everything. */
static void test_publish_fallback_rules(void)
{
    struct v9x_vbe_scan_entry scanned[1];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u8 publication[V9X_MODE_TABLE_MAX];
    v9x_u16 first = 0xffffu;
    v9x_u16 count;
    v9x_u16 published;

    /* Only 800x600x8 survives the scan: row zero is contradicted and the
     * fallback moves to the first published row. */
    make_entry(&scanned[0], 0x0103u, 800u, 600u, 8u, 800u);
    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, 1u, 0ul,
                                     table, masks, V9X_MODE_TABLE_MAX, 0);
    published = v9x_vbe_publish_rows(table, count, BASELINE_SEVEN_COUNT,
                                     scanned, 1u, 0ul, 0u, V9X_TRUE,
                                     publication, &first);
    MODECHECK(published == 1u);
    MODECHECK(first == 1u);
    MODECHECK(publication[0] == V9X_MODE_PUB_HIDE_SCAN);
    MODECHECK(publication[1] == V9X_MODE_PUB_PUBLISHED);

    /* A scan whose only record is inadmissible would hide every row; the
     * defect guard publishes the whole table instead. */
    make_entry(&scanned[0], 0x0110u, 640u, 480u, 15u, 1280u);
    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, 1u, 0ul,
                                     table, masks, V9X_MODE_TABLE_MAX, 0);
    MODECHECK(count == BASELINE_SEVEN_COUNT);
    published = v9x_vbe_publish_rows(table, count, BASELINE_SEVEN_COUNT,
                                     scanned, 1u, 0ul, 0u, V9X_TRUE,
                                     publication, &first);
    MODECHECK(published == count);
    MODECHECK(first == 0u);
    MODECHECK(publication[0] == V9X_MODE_PUB_PUBLISHED);
}

/* The DirectDraw subset never selects a hidden row: its list is a subset of
 * GDI's *published* list by construction. */
static void test_dd_subset_publication(void)
{
    struct v9x_vbe_scan_entry scanned[2];
    V9X_HW16_MODE table[V9X_MODE_TABLE_MAX];
    struct v9x_mode_masks masks[V9X_MODE_TABLE_MAX];
    v9x_u8 publication[V9X_MODE_TABLE_MAX];
    v9x_u16 indices[V9X_MODE_TABLE_MAX];
    v9x_u16 first = 0u;
    v9x_u16 count;
    v9x_u16 chosen;
    v9x_u16 index;

    /* Only two baseline geometries survive the scan. */
    make_entry(&scanned[0], 0x0101u, 640u, 480u, 8u, 640u);
    make_entry(&scanned[1], 0x0111u, 640u, 480u, 16u, 1280u);
    count = v9x_vbe_build_mode_table(baseline_seven, BASELINE_SEVEN_COUNT,
                                     scanned, 2u, 0ul,
                                     table, masks, V9X_MODE_TABLE_MAX, 0);
    (void)v9x_vbe_publish_rows(table, count, BASELINE_SEVEN_COUNT,
                               scanned, 2u, 0ul, 0u, V9X_TRUE,
                               publication, &first);

    chosen = v9x_vbe_dd_subset(table, count, publication, indices,
                               V9X_MODE_TABLE_MAX);
    MODECHECK(chosen == 2u);
    for (index = 0u; index < chosen; ++index) {
        MODECHECK((publication[indices[index]] &
                   V9X_MODE_PUB_PUBLISHED) != 0u);
    }

    /* Null publication keeps the pre-publication behaviour: every row. */
    chosen = v9x_vbe_dd_subset(table, count, 0, indices,
                               V9X_MODE_TABLE_MAX);
    MODECHECK(chosen == count);
}

unsigned int v9x_run_vbe_modes_tests(void)
{
    modes_failures = 0u;
    test_english_values();
    test_accept_admits_a_good_mode();
    test_accept_refuses_the_pathological();
    test_baseline_only();
    test_qemu_shaped_list();
    test_scan_corrects_the_baseline();
    test_24bpp_is_omitted_not_fatal();
    test_gma950_survey();
    test_qemu_stdvga_list();
    test_overflow_is_bounded();
    test_dd_subset();
    test_masks_to_bits();
    test_admit_reasons();
    test_build_ex_reasons_and_distrust();
    test_aperture_known_waives_aperture_rules();
    test_aperture_known_merges_an_s3_list();
    test_controller_scan_usable();
    test_scan_may_append();
    test_publish_hides_contradicted_baseline();
    test_publish_fallback_rules();
    test_dd_subset_publication();
    test_dd_subset_standard_modes_first();
    test_555_mode_pairs();
    test_555_sibling_from_scan();
    test_555_masks();
    test_highcolor_resolve();
    test_pitch_unaliased();
    test_pitch_round_256();
    test_pitch_by_rule();
    test_rows_pitch_by_rule();
    test_map_retry();
    test_panel_rows();
    test_carried_rows();
    test_small_rows();
    test_display_size();
    return modes_failures;
}
