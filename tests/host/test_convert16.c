/*
 * Tests for the converted 16 bpp modes (velocity9x\convert16.h).
 *
 * The rows are the RTX 3080's own list, read on M-Y594FB on 2026-12-27
 * (docs\probe\rtx3080-gt630-vbe-2026-12-27): no 16 bpp mode, and 32 bpp
 * strides padded past the visible width, so the two pitches never agree by
 * accident.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/convert16.h"

static unsigned int convert_failures = 0u;

#define CVCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++convert_failures; \
    } \
} while (0)

#define CV_CAPACITY 16u

static V9X_HW16_MODE cv_table[CV_CAPACITY];
static struct v9x_mode_masks cv_masks[CV_CAPACITY];
static v9x_u8 cv_publication[CV_CAPACITY];

static void cv_row(v9x_u16 index, v9x_u16 width, v9x_u16 height,
                   v9x_u16 bpp, v9x_u16 pitch, v9x_u16 mode, v9x_u8 flags)
{
    memset(&cv_table[index], 0, sizeof(cv_table[index]));
    cv_table[index].width = width;
    cv_table[index].height = height;
    cv_table[index].bits_per_pixel = bpp;
    cv_table[index].pitch = pitch;
    cv_table[index].vbe_mode = mode;
    cv_table[index].english_low = 7;
    cv_publication[index] = flags;
    memset(&cv_masks[index], 0, sizeof(cv_masks[index]));
    if (bpp == 32u) {
        cv_masks[index].red = 0x00ff0000ul;
        cv_masks[index].green = 0x0000ff00ul;
        cv_masks[index].blue = 0x000000fful;
    }
}

/* 8 bpp, two hidden 16 bpp baseline rows, then three 32 bpp ones. */
static v9x_u16 cv_rtx3080(void)
{
    cv_row(0u, 640u, 480u, 8u, 640u, 0x0101u, V9X_MODE_PUB_PUBLISHED);
    cv_row(1u, 640u, 480u, 16u, 1280u, 0x0111u, V9X_MODE_PUB_HIDE_SCAN);
    cv_row(2u, 800u, 600u, 16u, 1600u, 0x0114u, V9X_MODE_PUB_HIDE_SCAN);
    cv_row(3u, 640u, 480u, 32u, 2560u, 0x0112u, V9X_MODE_PUB_PUBLISHED);
    cv_row(4u, 800u, 600u, 32u, 4096u, 0x0115u, V9X_MODE_PUB_PUBLISHED);
    cv_row(5u, 1360u, 768u, 32u, 6144u, 0x0171u, V9X_MODE_PUB_PUBLISHED);
    return 6u;
}

static void test_each_32bpp_row_gets_a_16bpp_one(void)
{
    v9x_u16 count = cv_rtx3080();

    count = v9x_convert_add_rows(cv_table, cv_masks, cv_publication, count,
                                 CV_CAPACITY, V9X_TRUE, V9X_FALSE);
    CVCHECK(count == 7u);

    /* The baseline rows keep their slots and take the 32 bpp mode number. */
    CVCHECK(cv_publication[1] ==
            (V9X_MODE_PUB_PUBLISHED | V9X_MODE_PUB_CONVERT));
    CVCHECK(cv_table[1].vbe_mode == 0x0112u && cv_table[1].pitch == 1280u);
    CVCHECK(cv_table[1].bits_per_pixel == 16u);
    CVCHECK(cv_table[2].vbe_mode == 0x0115u && cv_table[2].pitch == 1600u);

    /* The size with no baseline row is appended, at a packed pitch. */
    CVCHECK(cv_table[6].width == 1360u && cv_table[6].height == 768u);
    CVCHECK(cv_table[6].bits_per_pixel == 16u && cv_table[6].pitch == 2720u);
    CVCHECK(cv_table[6].vbe_mode == 0x0171u);
    CVCHECK(cv_table[6].english_low == 7);
    CVCHECK(cv_masks[6].red == 0xf800ul && cv_masks[6].green == 0x07e0ul &&
            cv_masks[6].blue == 0x001ful);

    /* The 32 bpp rows are as they were. */
    CVCHECK(cv_table[4].bits_per_pixel == 32u && cv_table[4].pitch == 4096u);
    CVCHECK(cv_publication[4] == V9X_MODE_PUB_PUBLISHED);
}

static void test_a_card_with_16bpp_modes_is_left_alone(void)
{
    v9x_u16 count = cv_rtx3080();

    cv_publication[1] = V9X_MODE_PUB_PUBLISHED;
    CVCHECK(v9x_convert_add_rows(cv_table, cv_masks, cv_publication, count,
                                 CV_CAPACITY, V9X_TRUE, V9X_FALSE) == count);
    CVCHECK(cv_table[1].vbe_mode == 0x0111u);
    CVCHECK(cv_publication[2] == V9X_MODE_PUB_HIDE_SCAN);
}

/* An incomplete scan cannot say the BIOS has no 16 bpp mode. */
static void test_an_untrusted_scan_adds_nothing(void)
{
    v9x_u16 count = cv_rtx3080();

    CVCHECK(v9x_convert_add_rows(cv_table, cv_masks, cv_publication, count,
                                 CV_CAPACITY, V9X_FALSE, V9X_FALSE) ==
            count);
    CVCHECK(cv_publication[1] == V9X_MODE_PUB_HIDE_SCAN);

    /* The test marker says what the scan could not. VMware lists 100 modes,
     * more than the cache holds, so its scan is never trusted. */
    CVCHECK(v9x_convert_add_rows(cv_table, cv_masks, cv_publication, count,
                                 CV_CAPACITY, V9X_FALSE, V9X_TRUE) == 7u);
    CVCHECK((cv_publication[1] & V9X_MODE_PUB_CONVERT) != 0u);
}

static void test_the_test_marker_replaces_native_rows(void)
{
    v9x_u16 count = cv_rtx3080();

    cv_publication[1] = V9X_MODE_PUB_PUBLISHED;
    cv_publication[2] = V9X_MODE_PUB_PUBLISHED;
    count = v9x_convert_add_rows(cv_table, cv_masks, cv_publication, count,
                                 CV_CAPACITY, V9X_TRUE, V9X_TRUE);
    CVCHECK(count == 7u);
    CVCHECK(cv_table[1].vbe_mode == 0x0112u);
    CVCHECK((cv_publication[1] & V9X_MODE_PUB_CONVERT) != 0u);

    /* With no 32 bpp row to stand in, the native ones stay. */
    count = cv_rtx3080();
    cv_publication[1] = V9X_MODE_PUB_PUBLISHED;
    CVCHECK(v9x_convert_add_rows(cv_table, cv_masks, cv_publication, 3u,
                                 CV_CAPACITY, V9X_TRUE, V9X_TRUE) == 3u);
    CVCHECK(cv_publication[1] == V9X_MODE_PUB_PUBLISHED);
}

/* Only 8:8:8 with blue lowest can be written by the conversion. */
static void test_other_32bpp_layouts_are_not_used(void)
{
    v9x_u16 count = cv_rtx3080();

    cv_masks[3].red = 0x000000fful;
    cv_masks[3].blue = 0x00ff0000ul;
    cv_publication[4] = V9X_MODE_PUB_HIDE_SCAN;
    count = v9x_convert_add_rows(cv_table, cv_masks, cv_publication, count,
                                 CV_CAPACITY, V9X_TRUE, V9X_FALSE);
    CVCHECK(count == 7u);
    CVCHECK(cv_publication[1] == V9X_MODE_PUB_HIDE_SCAN);
    CVCHECK(cv_publication[2] == V9X_MODE_PUB_HIDE_SCAN);
}

static void test_a_full_table_stops_appending(void)
{
    v9x_u16 count = cv_rtx3080();

    CVCHECK(v9x_convert_add_rows(cv_table, cv_masks, cv_publication, count,
                                 6u, V9X_TRUE, V9X_FALSE) == 6u);
    CVCHECK((cv_publication[1] & V9X_MODE_PUB_CONVERT) != 0u);
}

static void test_a_converted_row_names_its_screen_row(void)
{
    v9x_u16 count = cv_rtx3080();

    count = v9x_convert_add_rows(cv_table, cv_masks, cv_publication, count,
                                 CV_CAPACITY, V9X_TRUE, V9X_FALSE);
    CVCHECK(v9x_convert_screen_row(cv_table, cv_publication, count, 1u) ==
            3u);
    CVCHECK(v9x_convert_screen_row(cv_table, cv_publication, count, 2u) ==
            4u);
    CVCHECK(v9x_convert_screen_row(cv_table, cv_publication, count, 6u) ==
            5u);
    CVCHECK(v9x_convert_screen_row(cv_table, cv_publication, count, 0u) ==
            count);
    CVCHECK(v9x_convert_screen_row(cv_table, cv_publication, count, 3u) ==
            count);
    CVCHECK(v9x_convert_screen_row(cv_table, cv_publication, count, 99u) ==
            count);
}

static void test_the_block_shrinks_to_the_visible_page(void)
{
    v9x_u32 visible = 1024ul * 768ul * 2ul;
    v9x_u32 limit = 0x01000000ul;

    CVCHECK(v9x_convert_block_bytes(visible, limit, 0u) == 0x01000000ul);
    CVCHECK(v9x_convert_block_bytes(visible, limit, 1u) == 0x00800000ul);
    CVCHECK(v9x_convert_block_bytes(visible, limit, 2u) == 0x00400000ul);
    CVCHECK(v9x_convert_block_bytes(visible, limit, 3u) == 0x00200000ul);
    CVCHECK(v9x_convert_block_bytes(visible, limit, 4u) == visible);
    CVCHECK(v9x_convert_block_bytes(visible, limit, 5u) == 0ul);
    CVCHECK(v9x_convert_block_bytes(visible, limit, 40u) == 0ul);

    /* A page larger than the first request is still asked for once. */
    CVCHECK(v9x_convert_block_bytes(0x02000000ul, limit, 0u) == 0x02000000ul);
    CVCHECK(v9x_convert_block_bytes(0x02000000ul, limit, 1u) == 0ul);
    CVCHECK(v9x_convert_block_bytes(0ul, limit, 0u) == 0ul);
}

static void test_the_block_is_a_quarter_of_ram(void)
{
    v9x_u32 most = 0x01000000ul;

    /* 16 MiB from 64 MiB of RAM up, whole pages below it. */
    CVCHECK(v9x_convert_block_limit(0x80000000ul, most) == 0x01000000ul);
    CVCHECK(v9x_convert_block_limit(0x04000000ul, most) == 0x01000000ul);
    CVCHECK(v9x_convert_block_limit(0x03ff7000ul, most) == 0x00ffd000ul);
    CVCHECK(v9x_convert_block_limit(0x02000000ul, most) == 0x00800000ul);
    CVCHECK(v9x_convert_block_limit(0x01000000ul, most) == 0x00400000ul);
    /* A card that can use more asks for more, still a quarter at most. */
    CVCHECK(v9x_convert_block_limit(0x80000000ul, 0x04000000ul) ==
            0x04000000ul);
    CVCHECK(v9x_convert_block_limit(0x08000000ul, 0x04000000ul) ==
            0x02000000ul);
    /* The RTX 3080's 256 MiB, from 1 GiB of RAM up. */
    CVCHECK(v9x_convert_block_limit(0x40000000ul, 0x10000000ul) ==
            0x10000000ul);
    CVCHECK(v9x_convert_block_limit(0x20000000ul, 0x10000000ul) ==
            0x08000000ul);
    /* A size nobody could read is taken for a small machine's. */
    CVCHECK(v9x_convert_block_limit(0ul, most) == 0x00400000ul);
    CVCHECK(v9x_convert_block_bytes(640ul * 480ul, 0x00400000ul, 1u) ==
            0x00200000ul);
}

static void test_a_copied_mode_needs_a_back_buffer(void)
{
    v9x_u32 visible = 1024ul * 768ul * 4ul;

    CVCHECK(v9x_convert_room_to_flip(visible, 0x01000000ul) == V9X_TRUE);
    CVCHECK(v9x_convert_room_to_flip(visible, visible * 2ul) == V9X_TRUE);
    CVCHECK(v9x_convert_room_to_flip(visible, visible * 2ul - 1ul) ==
            V9X_FALSE);
    CVCHECK(v9x_convert_room_to_flip(visible, 0ul) == V9X_FALSE);
    CVCHECK(v9x_convert_room_to_flip(0ul, 0ul) == V9X_FALSE);
}

static void test_the_first_mode_is_copied_with_the_ram_for_it(void)
{
    /* 128 MiB as Windows reports it, less what the BIOS keeps, and less
     * 8 MiB for a chipset's own video. */
    CVCHECK(v9x_convert_in_first_mode(0x08000000ul) == V9X_TRUE);
    CVCHECK(v9x_convert_in_first_mode(0x07ff0000ul) == V9X_TRUE);
    CVCHECK(v9x_convert_in_first_mode(0x07800000ul) == V9X_TRUE);
    CVCHECK(v9x_convert_in_first_mode(0x077ff000ul) == V9X_FALSE);
    CVCHECK(v9x_convert_in_first_mode(0x06000000ul) == V9X_FALSE);
    CVCHECK(v9x_convert_in_first_mode(0x04000000ul) == V9X_FALSE);
    CVCHECK(v9x_convert_in_first_mode(0xfffff000ul) == V9X_TRUE);
    /* A size nobody could read is taken for a small machine's. */
    CVCHECK(v9x_convert_in_first_mode(0ul) == V9X_FALSE);
}

static void test_gdi_shows_only_on_the_page_on_screen(void)
{
    CVCHECK(v9x_convert_gdi_shows(0ul, 0ul, 0u) == V9X_TRUE);
    CVCHECK(v9x_convert_gdi_shows(1ul, 0ul, 0u) == V9X_TRUE);
    CVCHECK(v9x_convert_gdi_shows(1ul, 0x96000ul, 0u) == V9X_FALSE);
    CVCHECK(v9x_convert_gdi_shows(1ul, 0x96000ul, 0x960u) == V9X_TRUE);
    CVCHECK(v9x_convert_gdi_shows(0ul, 0x96000ul, 0u) == V9X_TRUE);
}

static void test_565_spreads_to_full_range(void)
{
    CVCHECK(v9x_convert_565(0x0000u) == 0x00000000ul);
    CVCHECK(v9x_convert_565(0xffffu) == 0x00fffffful);
    CVCHECK(v9x_convert_565(0xf800u) == 0x00ff0000ul);
    CVCHECK(v9x_convert_565(0x07e0u) == 0x0000ff00ul);
    CVCHECK(v9x_convert_565(0x001fu) == 0x000000fful);
    /* The lowest step of each: 1 of 31, 1 of 63. */
    CVCHECK(v9x_convert_565(0x0800u) == 0x00080000ul);
    CVCHECK(v9x_convert_565(0x0020u) == 0x00000400ul);
    CVCHECK(v9x_convert_565(0x0001u) == 0x00000008ul);
    /* The middle: 16 of 31 is 84h, 32 of 63 is 82h. */
    CVCHECK(v9x_convert_565(0x8410u) == 0x00848284ul);
}

static void test_a_rect_maps_through_both_pitches(void)
{
    struct v9x_convert_page page;
    struct v9x_convert_span span;

    page.front = 0x200000ul;
    page.pitch = 1600ul;
    page.screen_pitch = 4096ul;
    page.width = 800ul;
    page.height = 600ul;
    page.bytes = 2ul;
    page.screen_bytes = 4ul;

    CVCHECK(v9x_convert_rect_span(&page, 0x200000ul, 10l, 20l, 30l, 25l,
                                  &span) == V9X_TRUE);
    CVCHECK(span.source == 0x200000ul + 20ul * 1600ul + 20ul);
    CVCHECK(span.screen == 20ul * 4096ul + 40ul);
    CVCHECK(span.width == 20ul && span.rows == 5ul);

    /* Clipped to the page on every side. */
    CVCHECK(v9x_convert_rect_span(&page, 0x200000ul, -5l, -6l, 900l, 700l,
                                  &span) == V9X_TRUE);
    CVCHECK(span.source == 0x200000ul && span.screen == 0ul);
    CVCHECK(span.width == 800ul && span.rows == 600ul);

    /* A surface that starts inside the page. */
    CVCHECK(v9x_convert_rect_span(&page, 0x200000ul + 1600ul * 100ul + 200ul,
                                  0l, 0l, 50l, 50l, &span) == V9X_TRUE);
    CVCHECK(span.screen == 100ul * 4096ul + 400ul);
    CVCHECK(span.width == 50ul && span.rows == 50ul);

    /* The back buffer, below or above, and nothing at all. */
    CVCHECK(v9x_convert_rect_span(&page, 0ul, 0l, 0l, 800l, 600l, &span) ==
            V9X_FALSE);
    CVCHECK(v9x_convert_rect_span(&page, 0x200000ul + 1600ul * 600ul, 0l, 0l,
                                  800l, 600l, &span) == V9X_FALSE);
    CVCHECK(v9x_convert_rect_span(&page, 0x200000ul, 30l, 0l, 30l, 10l,
                                  &span) == V9X_FALSE);
    CVCHECK(v9x_convert_rect_span(&page, 0x200000ul, 800l, 0l, 900l, 10l,
                                  &span) == V9X_FALSE);
}

static void test_a_copy_stays_inside_its_rect(void)
{
    static v9x_u16 source[8u * 6u];
    static v9x_u32 screen[10u * 6u];
    struct v9x_convert_page page;
    struct v9x_convert_span span;
    unsigned int x;
    unsigned int y;

    for (y = 0u; y < 6u; ++y) {
        for (x = 0u; x < 8u; ++x) {
            source[y * 8u + x] = (v9x_u16)(y * 0x0820u + x * 0x0041u + 1u);
        }
        for (x = 0u; x < 10u; ++x) {
            screen[y * 10u + x] = 0xdeadbeeful;
        }
    }
    page.front = 0ul;
    page.pitch = 16ul;
    page.screen_pitch = 40ul;
    page.width = 8ul;
    page.height = 6ul;
    page.bytes = 2ul;
    page.screen_bytes = 4ul;

    CVCHECK(v9x_convert_rect_span(&page, 0ul, 2l, 1l, 5l, 4l, &span) ==
            V9X_TRUE);
    v9x_convert_copy((const v9x_u8 *)source, (v9x_u8 *)screen, &page, &span);
    for (y = 0u; y < 6u; ++y) {
        for (x = 0u; x < 10u; ++x) {
            if (x >= 2u && x < 5u && y >= 1u && y < 4u) {
                CVCHECK(screen[y * 10u + x] ==
                        v9x_convert_565(source[y * 8u + x]));
            } else {
                CVCHECK(screen[y * 10u + x] == 0xdeadbeeful);
            }
        }
    }
}

/* The same depth on both sides: bytes, unconverted, at every alignment. */
static void test_a_same_depth_copy_moves_the_bytes(void)
{
    static const v9x_u32 depths[3] = { 1ul, 2ul, 4ul };
    static v9x_u32 source[8u * 6u];
    static v9x_u32 screen[10u * 6u];
    const v9x_u8 *from = (const v9x_u8 *)source;
    const v9x_u8 *to = (const v9x_u8 *)screen;
    struct v9x_convert_page page;
    struct v9x_convert_span span;
    unsigned int depth;
    unsigned int left;
    unsigned int right;
    unsigned int x;
    unsigned int y;

    for (depth = 0u; depth < 3u; ++depth) {
        page.front = 32ul;
        page.pitch = 32ul;
        page.screen_pitch = 40ul;
        page.width = 8ul;
        page.height = 4ul;
        page.bytes = depths[depth];
        page.screen_bytes = depths[depth];
        for (left = 0u; left < 8u; ++left) {
            for (right = left + 1u; right <= 8u; ++right) {
                for (x = 0u; x < sizeof(source); ++x) {
                    ((v9x_u8 *)source)[x] = (v9x_u8)(x * 7u + 1u);
                }
                memset(screen, 0xee, sizeof(screen));
                CVCHECK(v9x_convert_rect_span(&page, 32ul, (long)left, 1l,
                                              (long)right, 3l, &span) ==
                        V9X_TRUE);
                v9x_convert_copy(from, (v9x_u8 *)screen, &page, &span);
                for (y = 0u; y < 6u; ++y) {
                    for (x = 0u; x < 40u; ++x) {
                        v9x_u8 want = 0xeeu;

                        if (y >= 1u && y < 3u &&
                            x >= left * page.bytes &&
                            x < right * page.bytes) {
                            want = from[32u + y * 32u + x];
                        }
                        CVCHECK(to[y * 40u + x] == want);
                    }
                }
            }
        }
    }
}

unsigned int v9x_run_convert16_tests(void);

unsigned int v9x_run_convert16_tests(void)
{
    test_each_32bpp_row_gets_a_16bpp_one();
    test_a_card_with_16bpp_modes_is_left_alone();
    test_an_untrusted_scan_adds_nothing();
    test_the_test_marker_replaces_native_rows();
    test_other_32bpp_layouts_are_not_used();
    test_a_full_table_stops_appending();
    test_a_converted_row_names_its_screen_row();
    test_the_block_shrinks_to_the_visible_page();
    test_gdi_shows_only_on_the_page_on_screen();
    test_565_spreads_to_full_range();
    test_a_rect_maps_through_both_pitches();
    test_a_copy_stays_inside_its_rect();
    test_the_block_is_a_quarter_of_ram();
    test_a_copied_mode_needs_a_back_buffer();
    test_the_first_mode_is_copied_with_the_ram_for_it();
    test_a_same_depth_copy_moves_the_bytes();
    return convert_failures;
}
