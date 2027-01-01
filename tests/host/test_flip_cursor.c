#include <stdio.h>
#include <string.h>

#include "velocity9x/flip_cursor.h"

/*
 * The cursor drawn into flipped pages (src\common\flip_cursor.c): taking
 * GDI's CURSORSHAPE masks, and drawing them with AND/XOR, the hot spot and
 * clipping, at 8, 16 and 32 bits a pixel.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* A 4x3 monochrome shape in GDI's usual 4-byte rows, the AND mask then the
 * XOR mask: row 0 black, white, kept, inverted; rows 1 and 2 black at x 0. */
static v9x_u8 mono[2 * 3 * 4];

static void make_masks(void)
{
    memset(mono, 0xff, 3 * 4);
    memset(mono + 3 * 4, 0x00, 3 * 4);
    /* Row 0, x 0-3: AND 0 0 1 1, XOR 0 1 0 1 (bits from the top). */
    mono[0] = 0x3f;
    mono[12] = 0x50;
    /* Rows 1 and 2: x 0 black. */
    mono[4] = 0x7f;
    mono[8] = 0x7f;
}

/* A 2x2 colour shape at 16 bits a pixel: AND rows padded to a word (2
 * bytes, the header's width_bytes), then XOR rows of 4. Row 0: red opaque,
 * blue XORed; row 1: kept (image 0), green XORed. */
static const v9x_u8 color16[2 * 2 + 2 * 4] = {
    0x7f, 0xff, 0xff, 0xff,
    0x00, 0xf8, 0x1f, 0x00,
    0x00, 0x00, 0xe0, 0x07
};

/* The same 2x2 shape at 8 bits, its image rows of 2: palette entries 20h
 * opaque, 0Fh XORed; kept, 41h XORed. */
static const v9x_u8 color8[2 * 2 + 2 * 2] = {
    0x7f, 0xff, 0xff, 0xff,
    0x20, 0x0f,
    0x00, 0x41
};

/* A 1x1 colour shape at 32 bits: one AND row of 2 bytes, one XOR pixel. */
static const v9x_u8 color32[2 + 4] = {
    0x7f, 0xff,
    0x00, 0xff, 0x00, 0x00
};

/* Age of Mythology's pointer as USER passed it on M-KCC008 (V9XCURSQ
 * /peek, 2026-12-01): 32x32 at 16 bits, width_bytes 4. 128 AND bytes, then
 * 32 image rows of 64. */
static v9x_u8 aom16[32 * 4 + 32 * 64];

static struct v9x_flip_cursor cursor;

static void test_take(void)
{
    v9x_u8 wide[2 * 2 * 2];

    make_masks();
    memset(&cursor, 0xcc, sizeof(cursor));
    CHECK(v9x_flip_cursor_take(&cursor, 1, 2, 4, 3, 4, 1u, 1u, mono) ==
          V9X_STATUS_OK);
    CHECK(cursor.shown == 1u && cursor.hot_x == 1u && cursor.hot_y == 2u &&
          cursor.width == 4u && cursor.height == 3u &&
          cursor.bits_pixel == 1u);
    CHECK(cursor.and_mask[0] == 0x3fu && cursor.xor_mask[0] == 0x50u &&
          cursor.and_mask[4] == 0x7fu && cursor.and_mask[8] == 0x7fu);
    /* Rows past the shape: transparent (AND 1, XOR 0). */
    CHECK(cursor.and_mask[12] == 0xffu && cursor.xor_mask[12] == 0x00u &&
          cursor.and_mask[V9X_FLIP_CURSOR_MASK_BYTES - 1u] == 0xffu);

    /* A monochrome shape whose GDI rows are 2 bytes is re-laid at 4. */
    wide[0] = 0x0f;
    wide[1] = 0xf0;
    wide[2] = 0xff;
    wide[3] = 0x00;
    memset(wide + 4, 0, 4);
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 16, 2, 2, 1u, 1u, wide) ==
          V9X_STATUS_OK);
    CHECK(cursor.and_mask[0] == 0x0fu && cursor.and_mask[1] == 0xf0u &&
          cursor.and_mask[2] == 0xffu && cursor.and_mask[3] == 0xffu &&
          cursor.and_mask[4] == 0xffu && cursor.and_mask[5] == 0x00u);

    /* Colour at 16 bits: the AND rows from their word-padded layout, the
     * image's rows into 128-byte ones. */
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 2, 2, 2, 1u, 16u, color16) ==
          V9X_STATUS_OK);
    CHECK(cursor.shown == 1u && cursor.bits_pixel == 16u &&
          cursor.width == 2u && cursor.height == 2u);
    CHECK(cursor.and_mask[0] == 0x7fu && cursor.and_mask[1] == 0xffu &&
          cursor.and_mask[2] == 0xffu && cursor.and_mask[4] == 0xffu);
    CHECK(cursor.color[0] == 0x00u && cursor.color[1] == 0xf8u &&
          cursor.color[2] == 0x1fu && cursor.color[3] == 0x00u);
    CHECK(cursor.color[V9X_FLIP_CURSOR_COLOR_ROW_BYTES + 2u] == 0xe0u &&
          cursor.color[V9X_FLIP_CURSOR_COLOR_ROW_BYTES + 3u] == 0x07u);

    /* The header AoM sent: width_bytes is the AND row, not the image's. */
    memset(aom16, 0xff, 32 * 4);
    memset(aom16 + 32 * 4, 0, 32 * 64);
    aom16[0] = 0x7f;
    aom16[32 * 4 + 0] = 0x00;
    aom16[32 * 4 + 1] = 0xf8;
    aom16[32 * 4 + 31 * 64 + 62] = 0xe0;
    aom16[32 * 4 + 31 * 64 + 63] = 0x07;
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 32, 32, 4, 1u, 16u, aom16) ==
          V9X_STATUS_OK);
    CHECK(cursor.shown == 1u && cursor.and_mask[0] == 0x7fu &&
          cursor.and_mask[1] == 0xffu);
    CHECK(cursor.color[0] == 0x00u && cursor.color[1] == 0xf8u &&
          cursor.color[31u * V9X_FLIP_CURSOR_COLOR_ROW_BYTES + 62u] == 0xe0u &&
          cursor.color[31u * V9X_FLIP_CURSOR_COLOR_ROW_BYTES + 63u] == 0x07u);

    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 2, 2, 2, 1u, 8u, color8) ==
          V9X_STATUS_OK);
    CHECK(cursor.shown == 1u && cursor.bits_pixel == 8u &&
          cursor.color[0] == 0x20u && cursor.color[1] == 0x0fu &&
          cursor.color[2] == 0x00u &&
          cursor.color[V9X_FLIP_CURSOR_COLOR_ROW_BYTES + 1u] == 0x41u);

    /* Refused: 24 bits, too big, rows too short, nothing. shown
     * clears. */
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 4, 3, 12, 1u, 24u, mono) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(cursor.shown == 0u);
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 17, 2, 2, 1u, 16u, color16) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 33, 3, 6, 1u, 1u, mono) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 4, 40, 4, 1u, 1u, mono) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 17, 3, 2, 1u, 1u, mono) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 0, 3, 4, 1u, 1u, mono) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 4, 3, 4, 2u, 1u, mono) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 4, 3, 4, 1u, 1u, 0) ==
          V9X_STATUS_UNSUPPORTED);
}

static void test_draw_color(void)
{
    v9x_u16 page[4][4];
    v9x_u32 page32[2][2];
    v9x_u32 x;
    v9x_u32 y;

    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 2, 2, 2, 1u, 16u, color16) ==
          V9X_STATUS_OK);
    for (y = 0u; y < 4u; ++y) {
        for (x = 0u; x < 4u; ++x) {
            page[y][x] = 0x1234u;
        }
    }
    cursor.x = 1;
    cursor.y = 1;
    /* AND 0: the image; AND 1: XORed with it, so kept where it is 0. */
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page, 8u, 2u, 4u, 4u) ==
          3u);
    CHECK(page[1][1] == 0xf800u);
    CHECK(page[1][2] == (0x1234u ^ 0x001fu));
    CHECK(page[2][1] == 0x1234u);
    CHECK(page[2][2] == (0x1234u ^ 0x07e0u));
    /* A 16-bit image is not drawn on a 32-bit page. */
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page32, 8u, 4u, 2u, 2u) ==
          0u);

    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 1, 1, 2, 1u, 32u, color32) ==
          V9X_STATUS_OK);
    page32[0][0] = 0x00123456ul;
    cursor.x = 0;
    cursor.y = 0;
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page32, 8u, 4u, 2u, 2u) ==
          1u);
    CHECK(page32[0][0] == 0x0000ff00ul);
}

/* 256 colours: the page's bytes are palette entries, black 0 and white FFh,
 * as the DIB Engine draws the pointer there. */
static void test_draw_8bpp(void)
{
    static struct v9x_flip_cursor_under under8;
    v9x_u8 page[4][8];
    v9x_u8 before[4][8];

    memset(page, 0x35, sizeof(page));
    memcpy(before, page, sizeof(page));
    make_masks();
    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 4, 3, 4, 1u, 1u, mono) ==
          V9X_STATUS_OK);
    cursor.x = 3;
    cursor.y = 0;
    memset(&under8, 0, sizeof(under8));
    CHECK(v9x_flip_cursor_draw_saving(&cursor, &under8, &page[0][0], 8u, 1u,
                                      8u, 4u) == 5u);
    CHECK(page[0][2] == 0x35u && page[0][3] == 0x00u && page[0][4] == 0xffu);
    CHECK(page[0][5] == 0x35u && page[0][6] == 0xcau && page[0][7] == 0x35u);
    CHECK(page[1][3] == 0x00u && page[2][3] == 0x00u && page[3][3] == 0x35u);
    CHECK(v9x_flip_cursor_restore(&under8, &page[0][0], 8u, 1u, 8u, 4u) !=
          0u);
    CHECK(memcmp(page, before, sizeof(page)) == 0);

    CHECK(v9x_flip_cursor_take(&cursor, 0, 0, 2, 2, 2, 1u, 8u, color8) ==
          V9X_STATUS_OK);
    cursor.x = 1;
    cursor.y = 1;
    CHECK(v9x_flip_cursor_draw(&cursor, &page[0][0], 8u, 1u, 8u, 4u) == 3u);
    CHECK(page[1][1] == 0x20u && page[1][2] == (0x35u ^ 0x0fu));
    CHECK(page[2][1] == 0x35u && page[2][2] == (0x35u ^ 0x41u));
    CHECK(page[1][3] == 0x35u && page[1][0] == 0x35u);
    /* Its image is not drawn on a page of another pixel size. */
    CHECK(v9x_flip_cursor_draw(&cursor, &page[0][0], 8u, 2u, 4u, 4u) == 0u);
}

#define PAGE_W 8u
#define PAGE_H 6u

static v9x_u16 page16[PAGE_H][PAGE_W];
static v9x_u32 page32[PAGE_H][PAGE_W];

static void test_draw(void)
{
    v9x_u32 x;
    v9x_u32 y;

    make_masks();
    CHECK(v9x_flip_cursor_take(&cursor, 1, 2, 4, 3, 4, 1u, 1u, mono) ==
          V9X_STATUS_OK);

    /* 16 bpp, hot spot at (3, 2): the shape's top-left at (2, 0). */
    for (y = 0u; y < PAGE_H; ++y) {
        for (x = 0u; x < PAGE_W; ++x) {
            page16[y][x] = 0x1234u;
        }
    }
    cursor.x = 3;
    cursor.y = 2;
    /* Five written: row 0's black, white and inverted, and rows 1 and 2's
     * black; a kept pixel is not written. */
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page16,
                               PAGE_W * 2u, 2u, PAGE_W, PAGE_H) == 5u);
    CHECK(page16[0][2] == 0x0000u);           /* AND 0 XOR 0: black */
    CHECK(page16[0][3] == 0xffffu);           /* AND 0 XOR 1: white */
    CHECK(page16[0][4] == 0x1234u);           /* AND 1 XOR 0: kept */
    CHECK(page16[0][5] == (0x1234u ^ 0xffffu)); /* AND 1 XOR 1: inverted */
    CHECK(page16[1][2] == 0x0000u && page16[2][2] == 0x0000u);
    CHECK(page16[0][1] == 0x1234u && page16[3][2] == 0x1234u &&
          page16[1][3] == 0x1234u);

    /* 32 bpp: white and the inversion keep the top byte's zero. */
    for (y = 0u; y < PAGE_H; ++y) {
        for (x = 0u; x < PAGE_W; ++x) {
            page32[y][x] = 0x00123456ul;
        }
    }
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page32,
                               PAGE_W * 4u, 4u, PAGE_W, PAGE_H) == 5u);
    CHECK(page32[0][2] == 0x00000000ul && page32[0][3] == 0x00fffffful &&
          page32[0][4] == 0x00123456ul && page32[0][5] == 0x00edcba9ul);

    /* Clipped at the left and top. Hot spot at (0, 0): the shape at
     * (-1, -2), so its only written pixel on a visible row, row 2's x 0,
     * is at (-1, 0), off the page. At (1, 1): the shape at (0, -1), rows 1
     * and 2's x 0 at (0, 0) and (0, 1). */
    for (y = 0u; y < PAGE_H; ++y) {
        for (x = 0u; x < PAGE_W; ++x) {
            page16[y][x] = 0x1234u;
        }
    }
    cursor.x = 0;
    cursor.y = 0;
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page16,
                               PAGE_W * 2u, 2u, PAGE_W, PAGE_H) == 0u);
    cursor.x = 1;
    cursor.y = 1;
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page16,
                               PAGE_W * 2u, 2u, PAGE_W, PAGE_H) == 2u);
    CHECK(page16[0][0] == 0x0000u && page16[1][0] == 0x0000u &&
          page16[2][0] == 0x1234u);

    /* Clipped at the right and bottom: hot spot at (8, 7) puts the shape
     * at (7, 5): row 0's x 0 at (7, 5) only. */
    cursor.x = 8;
    cursor.y = 7;
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page16,
                               PAGE_W * 2u, 2u, PAGE_W, PAGE_H) == 1u);
    CHECK(page16[5][7] == 0x0000u);

    /* Not drawn: hidden, 8 bpp, or wholly off the page. */
    cursor.x = 3;
    cursor.y = 2;
    cursor.shown = 0u;
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page16,
                               PAGE_W * 2u, 2u, PAGE_W, PAGE_H) == 0u);
    cursor.shown = 1u;
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page16,
                               PAGE_W, 3u, PAGE_W, PAGE_H) == 0u);
    cursor.x = 400;
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page16,
                               PAGE_W * 2u, 2u, PAGE_W, PAGE_H) == 0u);
    cursor.x = -400;
    CHECK(v9x_flip_cursor_draw(&cursor, (v9x_u8 *)page16,
                               PAGE_W * 2u, 2u, PAGE_W, PAGE_H) == 0u);
}

/*
 * Drawing with the pixels underneath kept, and putting them back. FS98's
 * cockpit on M-P2BQPT's HD 7570 is not redrawn every frame, and kept every
 * arrow the HAL drew into it (2026-12-08); a page has to be as the program
 * drew it when it leaves the screen.
 */
static struct v9x_flip_cursor_under under;
static v9x_u16 before16[PAGE_H][PAGE_W];

static void fill_pattern16(void)
{
    v9x_u32 x;
    v9x_u32 y;

    for (y = 0u; y < PAGE_H; ++y) {
        for (x = 0u; x < PAGE_W; ++x) {
            page16[y][x] = (v9x_u16)(0x1000u + y * PAGE_W + x);
        }
    }
    memcpy(before16, page16, sizeof(page16));
}

static void test_draw_saving(void)
{
    v9x_u32 x;
    v9x_u32 y;
    int same;

    make_masks();
    CHECK(v9x_flip_cursor_take(&cursor, 1, 2, 4, 3, 4, 1u, 1u, mono) ==
          V9X_STATUS_OK);

    /* Drawn as v9x_flip_cursor_draw draws, then put back exactly. */
    fill_pattern16();
    cursor.x = 3;
    cursor.y = 2;
    memset(&under, 0xcc, sizeof(under));
    CHECK(v9x_flip_cursor_draw_saving(&cursor, &under, (v9x_u8 *)page16,
                                      PAGE_W * 2u, 2u, PAGE_W,
                                      PAGE_H) == 5u);
    CHECK(under.saved != 0u);
    CHECK(page16[0][2] == 0x0000u && page16[0][3] == 0xffffu);
    /* The mouse moves before the page leaves the screen: what is put back
     * is where the cursor was drawn, not where it is now. */
    cursor.x = 6;
    cursor.y = 5;
    CHECK(v9x_flip_cursor_restore(&under, (v9x_u8 *)page16, PAGE_W * 2u,
                                  2u, PAGE_W, PAGE_H) != 0u);
    CHECK(memcmp(page16, before16, sizeof(page16)) == 0);
    CHECK(under.saved == 0u);
    /* Once only. */
    CHECK(v9x_flip_cursor_restore(&under, (v9x_u8 *)page16, PAGE_W * 2u,
                                  2u, PAGE_W, PAGE_H) == 0u);

    /* Clipped at the right and bottom, and at the left and top. */
    cursor.x = 8;
    cursor.y = 7;
    CHECK(v9x_flip_cursor_draw_saving(&cursor, &under, (v9x_u8 *)page16,
                                      PAGE_W * 2u, 2u, PAGE_W,
                                      PAGE_H) == 1u);
    CHECK(v9x_flip_cursor_restore(&under, (v9x_u8 *)page16, PAGE_W * 2u,
                                  2u, PAGE_W, PAGE_H) != 0u);
    CHECK(memcmp(page16, before16, sizeof(page16)) == 0);
    cursor.x = 1;
    cursor.y = 1;
    CHECK(v9x_flip_cursor_draw_saving(&cursor, &under, (v9x_u8 *)page16,
                                      PAGE_W * 2u, 2u, PAGE_W,
                                      PAGE_H) == 2u);
    CHECK(v9x_flip_cursor_restore(&under, (v9x_u8 *)page16, PAGE_W * 2u,
                                  2u, PAGE_W, PAGE_H) != 0u);
    CHECK(memcmp(page16, before16, sizeof(page16)) == 0);

    /* A page of another shape (a mode change between): nothing written,
     * and nothing held after. */
    cursor.x = 3;
    cursor.y = 2;
    CHECK(v9x_flip_cursor_draw_saving(&cursor, &under, (v9x_u8 *)page16,
                                      PAGE_W * 2u, 2u, PAGE_W,
                                      PAGE_H) == 5u);
    CHECK(v9x_flip_cursor_restore(&under, (v9x_u8 *)page16, PAGE_W * 4u,
                                  2u, PAGE_W, PAGE_H) == 0u);
    CHECK(under.saved == 0u);
    CHECK(page16[0][2] == 0x0000u);

    /* Not drawn, nothing held: hidden, or another pixel size. */
    fill_pattern16();
    cursor.shown = 0u;
    CHECK(v9x_flip_cursor_draw_saving(&cursor, &under, (v9x_u8 *)page16,
                                      PAGE_W * 2u, 2u, PAGE_W,
                                      PAGE_H) == 0u);
    CHECK(under.saved == 0u);
    cursor.shown = 1u;
    CHECK(v9x_flip_cursor_draw_saving(&cursor, &under, (v9x_u8 *)page16,
                                      PAGE_W, 3u, PAGE_W, PAGE_H) == 0u);
    CHECK(under.saved == 0u);
    CHECK(memcmp(page16, before16, sizeof(page16)) == 0);

    /* 32 bpp round trip. */
    for (y = 0u; y < PAGE_H; ++y) {
        for (x = 0u; x < PAGE_W; ++x) {
            page32[y][x] = 0x00100000ul + y * PAGE_W + x;
        }
    }
    CHECK(v9x_flip_cursor_draw_saving(&cursor, &under, (v9x_u8 *)page32,
                                      PAGE_W * 4u, 4u, PAGE_W,
                                      PAGE_H) == 5u);
    CHECK(v9x_flip_cursor_restore(&under, (v9x_u8 *)page32, PAGE_W * 4u,
                                  4u, PAGE_W, PAGE_H) != 0u);
    same = 1;
    for (y = 0u; y < PAGE_H; ++y) {
        for (x = 0u; x < PAGE_W; ++x) {
            if (page32[y][x] != 0x00100000ul + y * PAGE_W + x) {
                same = 0;
            }
        }
    }
    CHECK(same);
}

/*
 * A program flipping between two or three pages, the scanout taking each
 * flip some time after it was asked for. Until it has, the page before is
 * what the monitor shows, and its pointer has to stay; once it has, that
 * page has to be as the program drew it. Settlers IV on M-VEYK4N lost its
 * pointer for the rest of every such refresh (2026-12-30).
 */
static v9x_u16 flip_fb[3][PAGE_H][PAGE_W];
static v9x_u16 flip_clean[3][PAGE_H][PAGE_W];
static struct v9x_flip_cursor_under flip_kept[V9X_FLIP_CURSOR_PAGES];

static void flip_paint(v9x_u32 page, v9x_u32 frame)
{
    v9x_u32 x;
    v9x_u32 y;

    for (y = 0u; y < PAGE_H; ++y) {
        for (x = 0u; x < PAGE_W; ++x) {
            flip_fb[page][y][x] = (v9x_u16)(0x2000u + frame * 0x100u +
                                            y * PAGE_W + x);
        }
    }
    memcpy(flip_clean[page], flip_fb[page], sizeof(flip_fb[page]));
}

static int flip_page_is_clean(v9x_u32 page)
{
    return memcmp(flip_fb[page], flip_clean[page],
                  sizeof(flip_fb[page])) == 0;
}

static void flip_settle(v9x_u32 newest)
{
    (void)v9x_flip_cursor_settle(flip_kept, newest, (v9x_u8 *)flip_fb,
                                 PAGE_W * 2u, 2u, PAGE_W, PAGE_H);
}

static void flip_to(v9x_u32 page, v9x_u32 *newest)
{
    v9x_u32 offset = page * (v9x_u32)sizeof(flip_fb[0]);

    v9x_flip_cursor_retire(flip_kept, newest, (v9x_u8 *)flip_fb, offset,
                           PAGE_W * 2u, 2u, PAGE_W, PAGE_H);
    flip_kept[*newest].offset = offset;
    CHECK(v9x_flip_cursor_draw_saving(&cursor, &flip_kept[*newest],
                                      (v9x_u8 *)flip_fb + offset,
                                      PAGE_W * 2u, 2u, PAGE_W,
                                      PAGE_H) != 0u);
}

static void test_pointer_stays_until_the_flip_is_done(v9x_u32 pages,
                                                      int repaints)
{
    v9x_u32 newest = 0ul;
    v9x_u32 frame;
    v9x_u32 page;

    make_masks();
    CHECK(v9x_flip_cursor_take(&cursor, 1, 2, 4, 3, 4, 1u, 1u, mono) ==
          V9X_STATUS_OK);
    cursor.y = 2;
    memset(flip_kept, 0, sizeof(flip_kept));
    for (page = 0ul; page < pages; ++page) {
        flip_paint(page, page);
    }

    for (frame = 0ul; frame < 9ul; ++frame) {
        page = frame % pages;
        cursor.x = (v9x_s16)(2 + (int)(frame % 3ul));
        if (repaints) {
            flip_paint(page, frame + 4ul);
        }
        flip_to(page, &newest);
        CHECK(!flip_page_is_clean(page));
        if (frame != 0ul) {
            v9x_u32 left = (frame - 1ul) % pages;

            CHECK(!flip_page_is_clean(left));
            flip_settle(newest);
            CHECK(flip_page_is_clean(left));
            CHECK(!flip_page_is_clean(page));
        }
        flip_settle(newest);
        CHECK(!flip_page_is_clean(page));
    }
}

/* Two flips with no word that the first was done, and a flip to the page
 * already shown: nothing of a pointer may stay behind in any page. */
static void test_pointer_leaves_nothing_behind(void)
{
    v9x_u32 newest = 0ul;

    memset(flip_kept, 0, sizeof(flip_kept));
    flip_paint(0ul, 1ul);
    flip_paint(1ul, 2ul);
    flip_paint(2ul, 3ul);
    cursor.x = 3;
    flip_to(0ul, &newest);
    flip_to(1ul, &newest);
    flip_to(2ul, &newest);
    CHECK(flip_page_is_clean(0ul));
    cursor.x = 4;
    flip_to(2ul, &newest);
    flip_settle(newest);
    CHECK(flip_page_is_clean(1ul));
    flip_settle(newest ^ 1ul);
    CHECK(flip_page_is_clean(2ul));
}

unsigned int v9x_run_flip_cursor_tests(void)
{
    failures = 0u;
    test_take();
    test_draw();
    test_draw_color();
    test_draw_8bpp();
    test_draw_saving();
    test_pointer_stays_until_the_flip_is_done(2ul, 1);
    test_pointer_stays_until_the_flip_is_done(2ul, 0);
    test_pointer_stays_until_the_flip_is_done(3ul, 1);
    test_pointer_stays_until_the_flip_is_done(3ul, 0);
    test_pointer_leaves_nothing_behind();
    return failures;
}
