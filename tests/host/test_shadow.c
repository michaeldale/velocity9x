/*
 * Tests for the vbe screen shadow's rectangle arithmetic.
 *
 * What matters is the direction of every error: a rectangle may come out
 * larger than what was drawn, costing a copy, but never smaller, which would
 * leave the screen behind the shadow with nothing to show for it but a stale
 * patch of desktop.
 */
#include <stdio.h>

#include "velocity9x/shadow.h"

static unsigned int shadow_failures = 0u;

#define SHCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++shadow_failures; \
    } \
} while (0)

#define SH_W 1024u
#define SH_H 768u

static int shadow_rect_is(const struct v9x_shadow_rect *rect,
                          int left, int top, int right, int bottom)
{
    return rect->left == left && rect->top == top &&
           rect->right == right && rect->bottom == bottom;
}

static void test_a_cleared_dirty_holds_nothing(void)
{
    struct v9x_shadow_dirty dirty;

    dirty.pending = V9X_TRUE;
    v9x_shadow_dirty_clear(&dirty);
    SHCHECK(dirty.pending == V9X_FALSE);
}

/* The DIB Engine's rectangle is read as inclusive: one column and one row
 * more than an exclusive reading. */
static void test_an_access_rect_is_taken_as_inclusive(void)
{
    struct v9x_shadow_dirty dirty;

    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add(&dirty, 10, 20, 30, 40, SH_W, SH_H);
    SHCHECK(dirty.pending == V9X_TRUE);
    SHCHECK(shadow_rect_is(&dirty.rect, 10, 20, 31, 41));

    /* A single pixel is a 1x1 rectangle, not an empty one. */
    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add(&dirty, 5, 6, 5, 6, SH_W, SH_H);
    SHCHECK(dirty.pending == V9X_TRUE);
    SHCHECK(shadow_rect_is(&dirty.rect, 5, 6, 6, 7));
}

static void test_access_rects_union(void)
{
    struct v9x_shadow_dirty dirty;

    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add(&dirty, 100, 100, 109, 109, SH_W, SH_H);
    v9x_shadow_dirty_add(&dirty, 50, 200, 59, 209, SH_W, SH_H);
    SHCHECK(shadow_rect_is(&dirty.rect, 50, 100, 110, 210));
}

static void test_access_rects_clip_to_the_screen(void)
{
    struct v9x_shadow_dirty dirty;

    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add(&dirty, -20, -5, 2000, 900, SH_W, SH_H);
    SHCHECK(shadow_rect_is(&dirty.rect, 0, 0, (int)SH_W, (int)SH_H));

    /* Wholly off screen adds nothing. */
    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add(&dirty, 2000, 10, 2100, 20, SH_W, SH_H);
    SHCHECK(dirty.pending == V9X_FALSE);
    v9x_shadow_dirty_add(&dirty, -50, 10, -1, 20, SH_W, SH_H);
    SHCHECK(dirty.pending == V9X_FALSE);

    /* The inclusive edge at the largest coordinate does not wrap. */
    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add(&dirty, 1000, 700, 32767, 32767, SH_W, SH_H);
    SHCHECK(shadow_rect_is(&dirty.rect, 1000, 700, (int)SH_W, (int)SH_H));
}

/* An argument that cannot bound the change costs the whole screen. */
static void test_an_inverted_access_rect_is_the_whole_screen(void)
{
    struct v9x_shadow_dirty dirty;

    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add(&dirty, 30, 10, 20, 40, SH_W, SH_H);
    SHCHECK(shadow_rect_is(&dirty.rect, 0, 0, (int)SH_W, (int)SH_H));

    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add(&dirty, 10, 40, 20, 30, SH_W, SH_H);
    SHCHECK(shadow_rect_is(&dirty.rect, 0, 0, (int)SH_W, (int)SH_H));
}

/*
 * What the DIB Engine saves under the pointer and puts back: 48 x 34 from 8
 * left of the shape and 1 above, slid inside the screen. A read-back of the
 * shape alone left the rest of the block old, and the next small move put
 * those pixels over the place just read back.
 */
static void test_the_cursor_block_is_what_the_dib_engine_saves(void)
{
    struct v9x_shadow_rect rect;
    struct v9x_shadow_rect block;

    v9x_shadow_cursor_rect(300, 200, 0, 0, 32u, 32u, &rect);
    v9x_shadow_cursor_block(&rect, SH_W, SH_H, &block);
    SHCHECK(shadow_rect_is(&block, 292, 199, 340, 233));

    /* Partly off the top left, then off the bottom right: whole blocks. */
    v9x_shadow_cursor_rect(0, 0, 10, 10, 32u, 32u, &rect);
    v9x_shadow_cursor_block(&rect, SH_W, SH_H, &block);
    SHCHECK(shadow_rect_is(&block, 0, 0, 48, 34));
    v9x_shadow_cursor_rect((v9x_s16)(SH_W - 1), (v9x_s16)(SH_H - 1), 0, 0,
                           32u, 32u, &rect);
    v9x_shadow_cursor_block(&rect, SH_W, SH_H, &block);
    SHCHECK(shadow_rect_is(&block, (int)SH_W - 48, (int)SH_H - 34,
                           (int)SH_W, (int)SH_H));

    /* A small shape still has the whole block. */
    v9x_shadow_cursor_rect(300, 200, 0, 0, 16u, 16u, &rect);
    v9x_shadow_cursor_block(&rect, SH_W, SH_H, &block);
    SHCHECK(shadow_rect_is(&block, 292, 199, 340, 233));

    /* A trail of several places: the blocks of the first and the last. */
    rect.left = 100;
    rect.top = 100;
    rect.right = 200;
    rect.bottom = 150;
    v9x_shadow_cursor_block(&rect, SH_W, SH_H, &block);
    SHCHECK(shadow_rect_is(&block, 92, 99, 208, 151));

    /* No pointer, no block. */
    v9x_shadow_cursor_rect(300, 200, 0, 0, 0u, 0u, &rect);
    v9x_shadow_cursor_block(&rect, SH_W, SH_H, &block);
    SHCHECK(block.right <= block.left || block.bottom <= block.top);
}

static void test_the_cursor_rect_starts_at_the_hot_spot(void)
{
    struct v9x_shadow_rect rect;
    struct v9x_shadow_dirty dirty;

    v9x_shadow_cursor_rect(100, 200, 4, 7, 32u, 32u, &rect);
    SHCHECK(shadow_rect_is(&rect, 96, 193, 128, 225));

    /* At the top-left corner the shape is partly off screen; clipping keeps
     * the visible part. */
    v9x_shadow_cursor_rect(0, 0, 10, 10, 32u, 32u, &rect);
    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add_rect(&dirty, &rect, SH_W, SH_H);
    SHCHECK(shadow_rect_is(&dirty.rect, 0, 0, 22, 22));

    /* No shape, no rectangle. */
    v9x_shadow_cursor_rect(100, 200, 0, 0, 0u, 32u, &rect);
    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add_rect(&dirty, &rect, SH_W, SH_H);
    SHCHECK(dirty.pending == V9X_FALSE);
}

static void test_spans_cover_the_rect_in_whole_dwords(void)
{
    struct v9x_shadow_rect rect;
    struct v9x_shadow_span span;

    /* 16 bpp, pitch 2048: pixels 3..9 are bytes 6..19, widened to 4..20. */
    rect.left = 3;
    rect.top = 10;
    rect.right = 10;
    rect.bottom = 12;
    SHCHECK(v9x_shadow_span(&rect, 16u, 2048ul, &span) == V9X_TRUE);
    SHCHECK(span.offset == 10ul * 2048ul + 4ul);
    SHCHECK(span.row_bytes == 16u);
    SHCHECK(span.rows == 2u);

    /* 8 bpp: pixel 5 alone is byte 5, widened to 4..8. */
    rect.left = 5;
    rect.top = 0;
    rect.right = 6;
    rect.bottom = 1;
    SHCHECK(v9x_shadow_span(&rect, 8u, 1024ul, &span) == V9X_TRUE);
    SHCHECK(span.offset == 4ul);
    SHCHECK(span.row_bytes == 4u);

    /* 24 bpp: pixels 1..2 are bytes 3..8, widened to 0..12. */
    rect.left = 1;
    rect.right = 3;
    SHCHECK(v9x_shadow_span(&rect, 24u, 3072ul, &span) == V9X_TRUE);
    SHCHECK(span.offset == 0ul);
    SHCHECK(span.row_bytes == 12u);

    /* 32 bpp, the whole of a 1920-wide row. */
    rect.left = 0;
    rect.right = 1920;
    rect.top = 1439;
    rect.bottom = 1440;
    SHCHECK(v9x_shadow_span(&rect, 32u, 7680ul, &span) == V9X_TRUE);
    SHCHECK(span.offset == 1439ul * 7680ul);
    SHCHECK(span.row_bytes == 7680u);
    SHCHECK(span.rows == 1u);
}

/* The dword widening never runs past the row into the next one. */
static void test_spans_stop_at_the_pitch(void)
{
    struct v9x_shadow_rect rect;
    struct v9x_shadow_span span;

    /* 24 bpp, 1023 pixels wide with a 3070-byte row the BIOS did not pad:
     * the last pixel ends at byte 3069, which widens to 3072. */
    rect.left = 1022;
    rect.top = 0;
    rect.right = 1023;
    rect.bottom = 1;
    SHCHECK(v9x_shadow_span(&rect, 24u, 3070ul, &span) == V9X_TRUE);
    SHCHECK(span.offset == 3064ul);
    SHCHECK(span.row_bytes == 6u);
}

static void test_empty_and_unknown_spans_copy_nothing(void)
{
    struct v9x_shadow_rect rect;
    struct v9x_shadow_span span;

    rect.left = 10;
    rect.top = 10;
    rect.right = 10;
    rect.bottom = 20;
    SHCHECK(v9x_shadow_span(&rect, 16u, 2048ul, &span) == V9X_FALSE);

    rect.right = 20;
    SHCHECK(v9x_shadow_span(&rect, 4u, 2048ul, &span) == V9X_FALSE);
    SHCHECK(v9x_shadow_span(&rect, 15u, 2048ul, &span) == V9X_FALSE);

    /* The offset is a 16 x 16-bit multiply in LEAFCODE (leaf16.h), so a
     * pitch past 16 bits is refused rather than wrapped. */
    SHCHECK(v9x_shadow_span(&rect, 16u, 0x10000ul, &span) == V9X_FALSE);
}

/* A polyline is bounded by its points, inclusive of the last. */
static void test_a_polyline_is_bounded_by_its_points(void)
{
    static const v9x_s16 points[] = { 100, 50, 20, 300, 400, 120 };
    struct v9x_shadow_rect bound;

    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_POLYLINE, 3u, points,
                                    &bound) == V9X_TRUE);
    SHCHECK(shadow_rect_is(&bound, 20, 50, 401, 301));
}

/* A scanline call is one row: y in the first point, then x intervals. */
static void test_scanlines_are_one_row(void)
{
    static const v9x_s16 points[] = { 0, 77, 10, 20, 300, 310, 5, 6 };
    struct v9x_shadow_rect bound;

    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_SCANLINES, 4u, points,
                                    &bound) == V9X_TRUE);
    SHCHECK(shadow_rect_is(&bound, 5, 77, 311, 78));
}

/* A poly-scanline call is a list of SCAN records: x count, top, bottom
 * (exclusive), the x pairs, the count again. */
static void test_polyscanlines_are_bounded_by_their_scans(void)
{
    static const v9x_s16 scans[] = {
        2, 10, 12, 40, 60, 2,
        4, 12, 20, 30, 35, 70, 90, 4
    };
    static const v9x_s16 odd[] = { 3, 10, 12, 40, 60, 70, 3 };
    static const v9x_s16 none[] = { 0, 10, 12, 0 };
    struct v9x_shadow_rect bound;

    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_POLYSCANLINE, 2u, scans,
                                    &bound) == V9X_TRUE);
    /* Rows 10 to 19: the SCAN bottom is already exclusive
     * (GDIDEFS.INC:1370), so only the x edge gains one. */
    SHCHECK(shadow_rect_is(&bound, 30, 10, 91, 20));

    /* A record a SCAN cannot be is not guessed at. */
    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_POLYSCANLINE, 1u, odd,
                                    &bound) == V9X_FALSE);
    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_POLYSCANLINE, 1u, none,
                                    &bound) == V9X_FALSE);
    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_POLYSCANLINE, 0u, scans,
                                    &bound) == V9X_FALSE);
}

/* The start and end of a scanline series draw nothing: an empty bound, so
 * the series' own bracket, which spans the screen, copies nothing. Their
 * points are not read. */
static void test_a_scan_series_bracket_is_empty(void)
{
    struct v9x_shadow_rect bound;
    struct v9x_shadow_dirty dirty;

    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_BEGINNSCAN, 0u, 0,
                                    &bound) == V9X_TRUE);
    SHCHECK(bound.right <= bound.left);
    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_ENDNSCAN, 0u, 0,
                                    &bound) == V9X_TRUE);
    SHCHECK(bound.right <= bound.left);

    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add_within(&dirty, 0, 0, 1023, 767, &bound,
                                SH_W, SH_H);
    v9x_shadow_dirty_add_within(&dirty, 9, 9, 0, 0, &bound, SH_W, SH_H);
    SHCHECK(dirty.pending == V9X_FALSE);
}

/* Anything else, or too few points to say, is not bounded: the access
 * rectangle stands. */
static void test_other_outputs_are_not_bounded(void)
{
    static const v9x_s16 points[] = { 0, 77, 10, 20 };
    struct v9x_shadow_rect bound;

    SHCHECK(v9x_shadow_output_bound(3u, 2u, points, &bound) == V9X_FALSE);
    SHCHECK(v9x_shadow_output_bound(8u, 2u, points, &bound) == V9X_FALSE);
    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_POLYLINE, 0u, points,
                                    &bound) == V9X_FALSE);
    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_SCANLINES, 1u, points,
                                    &bound) == V9X_FALSE);
    SHCHECK(v9x_shadow_output_bound(V9X_SHADOW_OS_POLYLINE, 2u, 0,
                                    &bound) == V9X_FALSE);
}

/* Inside a bounded call the access rectangle is cut to the bound; an
 * inverted one, which alone means the whole screen, becomes the bound. */
static void test_a_bound_cuts_the_access_rect(void)
{
    struct v9x_shadow_dirty dirty;
    struct v9x_shadow_rect bound;

    bound.left = 100;
    bound.top = 200;
    bound.right = 150;
    bound.bottom = 201;

    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add_within(&dirty, 0, 0, 1023, 767, &bound,
                                SH_W, SH_H);
    SHCHECK(shadow_rect_is(&dirty.rect, 100, 200, 150, 201));

    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add_within(&dirty, 30, 10, 20, 5, &bound, SH_W, SH_H);
    SHCHECK(shadow_rect_is(&dirty.rect, 100, 200, 150, 201));

    /* An access rectangle smaller than the bound stays as it is. */
    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add_within(&dirty, 110, 200, 119, 200, &bound,
                                SH_W, SH_H);
    SHCHECK(shadow_rect_is(&dirty.rect, 110, 200, 120, 201));

    /* Disjoint: nothing. */
    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add_within(&dirty, 500, 500, 600, 600, &bound,
                                SH_W, SH_H);
    SHCHECK(dirty.pending == V9X_FALSE);

    /* No bound is the plain add. */
    v9x_shadow_dirty_clear(&dirty);
    v9x_shadow_dirty_add_within(&dirty, 10, 20, 30, 40, 0, SH_W, SH_H);
    SHCHECK(shadow_rect_is(&dirty.rect, 10, 20, 31, 41));
}

static void shadow_stale_set(struct v9x_shadow_dirty *stale,
                             int left, int top, int right, int bottom)
{
    struct v9x_shadow_rect rect;

    v9x_shadow_dirty_clear(stale);
    rect.left = (v9x_s16)left;
    rect.top = (v9x_s16)top;
    rect.right = (v9x_s16)right;
    rect.bottom = (v9x_s16)bottom;
    v9x_shadow_dirty_add_rect(stale, &rect, SH_W, SH_H);
}

/* Nothing stale: an access reads nothing back. */
static void test_nothing_stale_reads_nothing_back(void)
{
    struct v9x_shadow_dirty stale;
    struct v9x_shadow_rect access;
    struct v9x_shadow_rect fetch;

    v9x_shadow_dirty_clear(&stale);
    access.left = 0;
    access.top = 0;
    access.right = 100;
    access.bottom = 100;
    SHCHECK(v9x_shadow_stale_take(&stale, &access, &fetch) == V9X_FALSE);
}

/* An access away from the engine's window reads nothing back and leaves the
 * window stale. */
static void test_a_disjoint_access_reads_nothing_back(void)
{
    struct v9x_shadow_dirty stale;
    struct v9x_shadow_rect access;
    struct v9x_shadow_rect fetch;

    shadow_stale_set(&stale, 100, 100, 740, 580);
    access.left = 0;
    access.top = 740;
    access.right = 1024;
    access.bottom = 768;
    SHCHECK(v9x_shadow_stale_take(&stale, &access, &fetch) == V9X_FALSE);
    SHCHECK(stale.pending == V9X_TRUE);
    SHCHECK(shadow_rect_is(&stale.rect, 100, 100, 740, 580));
}

/* A GDI access touching part of the window reads back all of it and clears
 * it, so no later access in the same call reads over what this one drew. */
static void test_a_partial_access_reads_back_all_of_it(void)
{
    struct v9x_shadow_dirty stale;
    struct v9x_shadow_rect access;
    struct v9x_shadow_rect fetch;

    shadow_stale_set(&stale, 100, 100, 740, 580);
    access.left = 90;
    access.top = 300;
    access.right = 122;
    access.bottom = 332;
    SHCHECK(v9x_shadow_stale_take(&stale, &access, &fetch) == V9X_TRUE);
    SHCHECK(shadow_rect_is(&fetch, 100, 100, 740, 580));
    SHCHECK(stale.pending == V9X_FALSE);
}

/* The cursor over the window: only the overlap is read back, and the rest
 * of the window stays stale. */
static void test_the_cursor_reads_back_only_the_overlap(void)
{
    struct v9x_shadow_dirty stale;
    struct v9x_shadow_rect access;
    struct v9x_shadow_rect fetch;

    shadow_stale_set(&stale, 100, 100, 740, 580);
    access.left = 90;
    access.top = 300;
    access.right = 122;
    access.bottom = 332;
    SHCHECK(v9x_shadow_stale_overlap(&stale, &access, &fetch) == V9X_TRUE);
    SHCHECK(shadow_rect_is(&fetch, 100, 300, 122, 332));
    SHCHECK(stale.pending == V9X_TRUE);
    SHCHECK(shadow_rect_is(&stale.rect, 100, 100, 740, 580));

    access.left = 0;
    access.top = 0;
    access.right = 32;
    access.bottom = 32;
    SHCHECK(v9x_shadow_stale_overlap(&stale, &access, &fetch) == V9X_FALSE);

    v9x_shadow_dirty_clear(&stale);
    access.left = 90;
    access.top = 300;
    access.right = 122;
    access.bottom = 332;
    SHCHECK(v9x_shadow_stale_overlap(&stale, &access, &fetch) == V9X_FALSE);
}

/* USER repainting the whole window after the game closes: all of it is read
 * back and nothing is stale any more. */
static void test_a_covering_access_clears_the_stale_rect(void)
{
    struct v9x_shadow_dirty stale;
    struct v9x_shadow_rect access;
    struct v9x_shadow_rect fetch;

    shadow_stale_set(&stale, 100, 100, 740, 580);
    access.left = 0;
    access.top = 0;
    access.right = 1024;
    access.bottom = 768;
    SHCHECK(v9x_shadow_stale_take(&stale, &access, &fetch) == V9X_TRUE);
    SHCHECK(shadow_rect_is(&fetch, 100, 100, 740, 580));
    SHCHECK(stale.pending == V9X_FALSE);
}

/* An empty access reads nothing back. */
static void test_an_empty_access_reads_nothing_back(void)
{
    struct v9x_shadow_dirty stale;
    struct v9x_shadow_rect access;
    struct v9x_shadow_rect fetch;

    shadow_stale_set(&stale, 100, 100, 740, 580);
    access.left = 200;
    access.top = 200;
    access.right = 200;
    access.bottom = 300;
    SHCHECK(v9x_shadow_stale_take(&stale, &access, &fetch) == V9X_FALSE);
    SHCHECK(stale.pending == V9X_TRUE);
}

/*
 * The pointer trail (docs\issues\2026-12-09-fs98-flip-cursor-trail.md,
 * M-P2BQPT's real-mouse run of 2026-12-12): while the screen is busy the
 * DIB Engine leaves the pointer drawn where it was and lifts it later, at
 * a move or CheckCursor when the screen is free. The trail keeps every
 * pointer rectangle since the pointer was last drawn, so the copy then
 * covers where it really was, not only the last requested place.
 */
static struct v9x_shadow_rect sh_rect(int left, int top, int right,
                                      int bottom)
{
    struct v9x_shadow_rect rect;

    rect.left = (v9x_s16)left;
    rect.top = (v9x_s16)top;
    rect.right = (v9x_s16)right;
    rect.bottom = (v9x_s16)bottom;
    return rect;
}

/* Free moves, nothing deferred: the caller's own copies of the old and new
 * rectangles are the whole story, and the trail adds nothing. A far jump
 * (V9XWPRS's, from inside its window to the screen's corner) must not copy
 * the bounding box between them: it spans pixels DirectDraw presented and
 * the shadow never read back (M-P2BQPT, boots 74-75). */
static void test_a_free_move_copies_old_and_new(void)
{
    struct v9x_shadow_trail trail;
    struct v9x_shadow_rect a = sh_rect(100, 100, 132, 132);
    struct v9x_shadow_rect b = sh_rect(110, 100, 142, 132);
    struct v9x_shadow_rect far_away = sh_rect(990, 0, 1022, 32);
    struct v9x_shadow_rect copy;

    v9x_shadow_trail_clear(&trail);
    SHCHECK(v9x_shadow_trail_moved(&trail, &a, &b, V9X_FALSE, SH_W, SH_H,
                                   &copy) == V9X_FALSE);
    SHCHECK(v9x_shadow_trail_moved(&trail, &b, &far_away, V9X_FALSE, SH_W,
                                   SH_H, &copy) == V9X_FALSE);
    SHCHECK(v9x_shadow_trail_span(&trail, &b, &far_away, SH_W, SH_H,
                                  &copy) == V9X_FALSE);
}

static void test_busy_moves_keep_where_it_was_drawn(void)
{
    struct v9x_shadow_trail trail;
    struct v9x_shadow_rect p0 = sh_rect(300, 200, 332, 232);
    struct v9x_shadow_rect p1 = sh_rect(320, 205, 352, 237);
    struct v9x_shadow_rect p2 = sh_rect(350, 210, 382, 242);
    struct v9x_shadow_rect copy;

    v9x_shadow_trail_clear(&trail);
    /* Drawn at p0 by a free move. */
    (void)v9x_shadow_trail_moved(&trail, &p0, &p0, V9X_FALSE, SH_W, SH_H,
                                 &copy);
    /* Two moves while busy: nothing drawn, p0 still on the screen. */
    (void)v9x_shadow_trail_moved(&trail, &p0, &p1, V9X_TRUE, SH_W, SH_H,
                                 &copy);
    (void)v9x_shadow_trail_moved(&trail, &p1, &p2, V9X_TRUE, SH_W, SH_H,
                                 &copy);
    /* Before the engine runs, what the copy will cover, for its stale
     * part to be read back first. */
    SHCHECK(v9x_shadow_trail_span(&trail, &p2, &p2, SH_W, SH_H, &copy) !=
            V9X_FALSE);
    SHCHECK(shadow_rect_is(&copy, 300, 200, 382, 242));
    /* CheckCursor with the screen free: lifted at p0, drawn at p2; the
     * copy covers both, not p2 alone (the bug). */
    SHCHECK(v9x_shadow_trail_checked(&trail, &p2, V9X_FALSE, SH_W, SH_H,
                                     &copy) != V9X_FALSE);
    SHCHECK(shadow_rect_is(&copy, 300, 200, 382, 242));
    /* Drawn at p2 now, nothing deferred: no trail copy after. */
    SHCHECK(v9x_shadow_trail_checked(&trail, &p2, V9X_FALSE, SH_W, SH_H,
                                     &copy) == V9X_FALSE);
}

static void test_a_busy_check_keeps_the_trail(void)
{
    struct v9x_shadow_trail trail;
    struct v9x_shadow_rect p0 = sh_rect(10, 10, 42, 42);
    struct v9x_shadow_rect p1 = sh_rect(60, 10, 92, 42);
    struct v9x_shadow_rect copy;

    v9x_shadow_trail_clear(&trail);
    (void)v9x_shadow_trail_moved(&trail, &p0, &p0, V9X_FALSE, SH_W, SH_H,
                                 &copy);
    (void)v9x_shadow_trail_moved(&trail, &p0, &p1, V9X_TRUE, SH_W, SH_H,
                                 &copy);
    /* Still busy at CheckCursor: the DIB Engine draws nothing yet, so p0
     * stays in the trail for the free one after. */
    (void)v9x_shadow_trail_checked(&trail, &p1, V9X_TRUE, SH_W, SH_H, &copy);
    SHCHECK(v9x_shadow_trail_checked(&trail, &p1, V9X_FALSE, SH_W, SH_H,
                                     &copy) != V9X_FALSE);
    SHCHECK(shadow_rect_is(&copy, 10, 10, 92, 42));
}

/* GTA San Andreas's video under its flipped chain (M-VEYK4N): the second
 * page at 001E7800h on screen, GDI drawing frame after frame with no
 * flip. */
#define SH_FRONT  0x001e7800ul
#define SH_LIMIT  0x04000000ul

static void test_draws_without_flips_go_to_the_page_on_screen(void)
{
    struct v9x_shadow_redirect redirect;
    v9x_u16 draw;

    v9x_shadow_redirect_clear(&redirect);
    /* The first draw seen sets the serial; the next fifteen count. */
    for (draw = 0u; draw < V9X_SHADOW_REDIRECT_DRAWS; ++draw) {
        SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, SH_FRONT, 653ul,
                                         SH_LIMIT) == 0u);
    }
    SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, SH_FRONT, 653ul,
                                     SH_LIMIT) == 0x1e78u);
    SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, SH_FRONT, 653ul,
                                     SH_LIMIT) == 0x1e78u);

    /* The program flips again: back to the GDI page, counted afresh. */
    SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, 0ul, 654ul,
                                     SH_LIMIT) == 0u);
    SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, SH_FRONT, 655ul,
                                     SH_LIMIT) == 0u);
    SHCHECK(redirect.quiet_draws == 0u);
}

static void test_a_presenting_program_is_never_redirected(void)
{
    struct v9x_shadow_redirect redirect;
    v9x_u32 serial;

    /* A flip between every two draws, for longer than the threshold. */
    v9x_shadow_redirect_clear(&redirect);
    for (serial = 1ul; serial < 100ul; ++serial) {
        SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, SH_FRONT, serial,
                                         SH_LIMIT) == 0u);
        SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, SH_FRONT, serial,
                                         SH_LIMIT) == 0u);
    }
}

static void test_no_redirect_without_a_hold_or_a_reachable_page(void)
{
    struct v9x_shadow_redirect redirect;
    v9x_u16 draw;

    v9x_shadow_redirect_clear(&redirect);
    for (draw = 0u; draw < 40u; ++draw) {
        /* No program holds the screen. */
        SHCHECK(v9x_shadow_redirect_draw(&redirect, 0ul, SH_FRONT, 7ul,
                                         SH_LIMIT) == 0u);
        /* GDI's own page is the one on screen. */
        SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, 0ul, 7ul,
                                         SH_LIMIT) == 0u);
        /* A page the screen selector does not reach, or not on a 256-byte
         * boundary, or past what one word holds. */
        SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, SH_FRONT, 7ul,
                                         0x00100000ul) == 0u);
        SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, SH_FRONT + 4ul, 7ul,
                                         SH_LIMIT) == 0u);
        SHCHECK(v9x_shadow_redirect_draw(&redirect, 1ul, 0x01000000ul, 7ul,
                                         SH_LIMIT) == 0u);
    }
}

/* GDI's pointer calls leave the pages alone while a program flips and the
 * HAL draws the pointer. */
static void test_the_pointer_rests_while_a_program_flips(void)
{
    struct v9x_shadow_rest rest;
    v9x_u16 call;

    v9x_shadow_rest_clear(&rest);
    /* The desktop, and a program whose pages get no pointer of the HAL's:
     * as before. */
    SHCHECK(v9x_shadow_cursor_rests(&rest, 0ul, 1ul, 0ul, 0u, 7ul) ==
            V9X_FALSE);
    SHCHECK(v9x_shadow_cursor_rests(&rest, 1ul, 0ul, SH_FRONT, 0u, 7ul) ==
            V9X_FALSE);

    /* Another page is shown: GDI's is being drawn, however slowly. */
    for (call = 0u; call < 40u; ++call) {
        SHCHECK(v9x_shadow_cursor_rests(&rest, 1ul, 1ul, SH_FRONT, 0u,
                                        8ul) != V9X_FALSE);
    }
    /* GDI's own is shown by the next flip: at rest, until the program has
     * paused there. */
    for (call = 0u; call < V9X_SHADOW_REST_CALLS; ++call) {
        SHCHECK(v9x_shadow_cursor_rests(&rest, 1ul, 1ul, 0ul, 0u, 9ul) !=
                V9X_FALSE);
    }
    SHCHECK(v9x_shadow_cursor_rests(&rest, 1ul, 1ul, 0ul, 0u, 9ul) ==
            V9X_FALSE);
    SHCHECK(v9x_shadow_cursor_rests(&rest, 1ul, 1ul, 0ul, 0u, 9ul) ==
            V9X_FALSE);
    /* It flips on. */
    SHCHECK(v9x_shadow_cursor_rests(&rest, 1ul, 1ul, 0ul, 0u, 10ul) !=
            V9X_FALSE);
    /* GDI draws on over a program that stopped at another page: the copies
     * go to that page (v9x_shadow_redirect_draw), and the pointer after the
     * same pause. */
    for (call = 0u; call < V9X_SHADOW_REST_CALLS; ++call) {
        SHCHECK(v9x_shadow_cursor_rests(
                    &rest, 1ul, 1ul, SH_FRONT,
                    (v9x_u16)(SH_FRONT >> V9X_SHADOW_REDIRECT_PAGE_SHIFT),
                    11ul) != V9X_FALSE);
    }
    SHCHECK(v9x_shadow_cursor_rests(
                &rest, 1ul, 1ul, SH_FRONT,
                (v9x_u16)(SH_FRONT >> V9X_SHADOW_REDIRECT_PAGE_SHIFT),
                11ul) == V9X_FALSE);
}

/* An engine blit to the screen is waited for when GDI, or its cursor, is
 * about to read what it wrote. */
static void test_a_blit_under_the_cursor_settles(void)
{
    /* GDI owns the screen: anything visible, cursor or not. */
    SHCHECK(v9x_shadow_blit_settles(0ul, 0ul, 0ul, 0x258000ul, 0u) !=
            V9X_FALSE);
    /* FS98: exclusive, GDI's page shown, the pointer over it. */
    SHCHECK(v9x_shadow_blit_settles(1ul, 0ul, 0ul, 0x258000ul, 1u) !=
            V9X_FALSE);
    SHCHECK(v9x_shadow_blit_settles(1ul, 0ul, 0x257ffcul, 0x258000ul, 1u) !=
            V9X_FALSE);
}

static void test_other_blits_stay_queued(void)
{
    /* Off-screen memory, whoever owns the screen. */
    SHCHECK(v9x_shadow_blit_settles(0ul, 0ul, 0x258000ul, 0x258000ul, 1u) ==
            V9X_FALSE);
    SHCHECK(v9x_shadow_blit_settles(1ul, 0ul, 0x258000ul, 0x258000ul, 1u) ==
            V9X_FALSE);
    /* A game with the pointer hidden. */
    SHCHECK(v9x_shadow_blit_settles(1ul, 0ul, 0ul, 0x258000ul, 0u) ==
            V9X_FALSE);
    /* A flipped page is on screen, so GDI's is a back buffer. */
    SHCHECK(v9x_shadow_blit_settles(1ul, 0x258000ul, 0ul, 0x258000ul, 1u) ==
            V9X_FALSE);
}

/* A drawing nest under a program that holds the screen: what each access
 * has to read back. */
static void test_held_access_reads_the_box_it_will_copy(void)
{
    struct v9x_shadow_dirty pending;
    struct v9x_shadow_rect access;
    struct v9x_shadow_rect want;

    v9x_shadow_dirty_clear(&pending);
    pending.depth = 0u;
    access.left = 40;
    access.top = 100;
    access.right = 680;
    access.bottom = 101;

    /* The first access: itself. */
    SHCHECK(v9x_shadow_held_want(&pending, &access, &want) != V9X_FALSE);
    SHCHECK(want.left == 40 && want.top == 100 && want.right == 680 &&
            want.bottom == 101);

    /* The outline's side, in the same nest: the box of both, since the box
     * is what the end copies out. */
    v9x_shadow_dirty_add_rect(&pending, &access, 1024u, 768u);
    access.right = 41;
    access.bottom = 400;
    SHCHECK(v9x_shadow_held_want(&pending, &access, &want) != V9X_FALSE);
    SHCHECK(want.left == 40 && want.top == 100 && want.right == 680 &&
            want.bottom == 400);
}

static void test_held_access_never_reads_over_its_own_drawing(void)
{
    struct v9x_shadow_dirty pending;
    struct v9x_shadow_rect access;
    struct v9x_shadow_rect want;

    v9x_shadow_dirty_clear(&pending);
    access.left = 10;
    access.top = 10;
    access.right = 200;
    access.bottom = 200;
    v9x_shadow_dirty_add_rect(&pending, &access, 1024u, 768u);

    /* The same box again, and one inside it: already read, and drawn on. */
    SHCHECK(v9x_shadow_held_want(&pending, &access, &want) == V9X_FALSE);
    access.left = 20;
    access.right = 30;
    SHCHECK(v9x_shadow_held_want(&pending, &access, &want) == V9X_FALSE);

    /* Nothing to draw, nothing to read. */
    v9x_shadow_dirty_clear(&pending);
    access.right = 20;
    SHCHECK(v9x_shadow_held_want(&pending, &access, &want) == V9X_FALSE);
}

/*
 * One row under the pointer, `bytes` a pixel: the picture `under` when the
 * DIB Engine drew the pointer (pixels 10 to 19) and copied it out, then what
 * the program wrote since, then the lift. The frame buffer has to come back
 * as the program's picture without a pointer.
 */
static void shadow_lift_case(v9x_u16 bytes, int first_written,
                             int past_written)
{
    v9x_u8 page[V9X_SHADOW_LIFT_ROW_BYTES];
    v9x_u8 shadow[V9X_SHADOW_LIFT_ROW_BYTES];
    v9x_u8 saved[V9X_SHADOW_LIFT_ROW_BYTES];
    v9x_u8 want[V9X_SHADOW_LIFT_ROW_BYTES];
    v9x_u8 changed[V9X_SHADOW_LIFT_MARK_BYTES];
    int total = 48 * (int)bytes;
    int i;
    int wrong = 0;
    int written;

    for (i = 0; i < total; ++i) {
        int pixel = i / (int)bytes;

        saved[i] = (v9x_u8)(0x20 + pixel);
        shadow[i] = pixel >= 10 && pixel < 20 ? 0xffu : saved[i];
        page[i] = shadow[i];
        want[i] = saved[i];
        if (pixel >= first_written && pixel < past_written) {
            /* Only the last byte of a pixel differs from the old picture,
             * so a pixel has to be compared whole. */
            page[i] = i % (int)bytes == (int)bytes - 1 ?
                          (v9x_u8)(0x80 + pixel) : saved[i];
            want[i] = page[i];
        }
    }

    written = past_written > first_written;
    SHCHECK(v9x_shadow_lift_mark(page, shadow, 48u, bytes, changed) ==
            (written ? V9X_TRUE : V9X_FALSE));
    for (i = 0; i < total; ++i) {
        shadow[i] = saved[i];
    }
    SHCHECK(v9x_shadow_lift_keep(page, shadow, 48u, bytes, changed) ==
            (written ? V9X_TRUE : V9X_FALSE));
    for (i = 0; i < total; ++i) {
        if (shadow[i] != want[i]) {
            ++wrong;
        }
    }
    SHCHECK(wrong == 0);
}

static void test_a_lift_keeps_what_the_program_drew_since(void)
{
    v9x_u16 bytes;

    for (bytes = 1u; bytes <= 4u; ++bytes) {
        shadow_lift_case(bytes, 0, 48);  /* the whole page redrawn */
        shadow_lift_case(bytes, 0, 0);   /* nothing: the lift is right */
        shadow_lift_case(bytes, 15, 33); /* across the pointer's edge */
        shadow_lift_case(bytes, 47, 48);
    }
}

unsigned int v9x_run_shadow_tests(void)
{
    test_a_lift_keeps_what_the_program_drew_since();
    test_held_access_reads_the_box_it_will_copy();
    test_held_access_never_reads_over_its_own_drawing();
    test_a_blit_under_the_cursor_settles();
    test_the_pointer_rests_while_a_program_flips();
    test_other_blits_stay_queued();
    test_draws_without_flips_go_to_the_page_on_screen();
    test_a_presenting_program_is_never_redirected();
    test_no_redirect_without_a_hold_or_a_reachable_page();
    test_a_free_move_copies_old_and_new();
    test_busy_moves_keep_where_it_was_drawn();
    test_a_busy_check_keeps_the_trail();
    test_nothing_stale_reads_nothing_back();
    test_a_disjoint_access_reads_nothing_back();
    test_a_partial_access_reads_back_all_of_it();
    test_the_cursor_reads_back_only_the_overlap();
    test_a_covering_access_clears_the_stale_rect();
    test_an_empty_access_reads_nothing_back();
    test_a_polyline_is_bounded_by_its_points();
    test_scanlines_are_one_row();
    test_polyscanlines_are_bounded_by_their_scans();
    test_a_scan_series_bracket_is_empty();
    test_other_outputs_are_not_bounded();
    test_a_bound_cuts_the_access_rect();
    test_a_cleared_dirty_holds_nothing();
    test_an_access_rect_is_taken_as_inclusive();
    test_access_rects_union();
    test_access_rects_clip_to_the_screen();
    test_an_inverted_access_rect_is_the_whole_screen();
    test_the_cursor_rect_starts_at_the_hot_spot();
    test_the_cursor_block_is_what_the_dib_engine_saves();
    test_spans_cover_the_rect_in_whole_dwords();
    test_spans_stop_at_the_pitch();
    test_empty_and_unknown_spans_copy_nothing();
    return shadow_failures;
}
