/*
 * The vbe screen shadow's rectangle arithmetic (docs\plans\vbe-shadow-
 * framebuffer.md).
 *
 * The DIB Engine draws the desktop into a copy in system memory, and the
 * driver copies what changed to the frame buffer. Reads then stay in memory:
 * on the vbe family the frame buffer is write-combined, so writing to it is
 * fast and reading it runs at 5-6 MB/s on the AMD machines measured.
 *
 * This header and src\common\shadow.c decide what to copy. The 16-bit
 * driver (src\display16\shadow16.c) feeds them the rectangles the DIB Engine
 * passes to deBeginAccess and the cursor's position, and does the copy.
 *
 * Rectangles here are right and bottom exclusive. The DIB Engine's
 * deBeginAccess rectangle is not documented either way (DIBENG.INC and the
 * s3v sample's ACCESS.ASM only pass it on), so it is taken as inclusive: one
 * extra row and column copied when it is in fact exclusive, never one missed
 * when it is not.
 */
#ifndef VELOCITY9X_SHADOW_H
#define VELOCITY9X_SHADOW_H

#include "velocity9x/types.h"

/*
 * A copy is widened to whole dwords at both ends: the copy loop moves dwords,
 * and a write-combining buffer flushes whole dwords anyway. Pitches are
 * dword multiples on every VBE mode this family sets, so the widening never
 * leaves the row.
 */
#define V9X_SHADOW_ALIGN_BYTES 4u

struct v9x_shadow_rect {
    v9x_s16 left;
    v9x_s16 top;
    v9x_s16 right;
    v9x_s16 bottom;
};

/* What has been drawn since the last copy. */
struct v9x_shadow_dirty {
    struct v9x_shadow_rect rect;
    v9x_u16 pending;        /* V9X_TRUE when rect holds something */
    v9x_u16 depth;          /* deBeginAccess calls not yet ended  */
};

/* One copy: rows of row_bytes each, starting offset bytes into both the
 * shadow and the frame buffer, which share the pitch. */
struct v9x_shadow_span {
    v9x_u32 offset;
    v9x_u16 row_bytes;
    v9x_u16 rows;
};

/*
 * One entry of the shadow's event log (V9X_DD_SHARED.shadow_log): what
 * happened, a detail word (a bracket's flags, with the nesting depth
 * after it in the high byte for an end; an Output style) and a rectangle
 * (a cursor event's x, y in left, top).
 */
struct v9x_shadow_event {
    v9x_u16 kind;
    v9x_u16 detail;
    struct v9x_shadow_rect rect;
};

/* A power of two. 128 fits the shared block's 12 KiB with 236 bytes to
 * spare (2026-11-12: 10,516 bytes before the log). */
#define V9X_SHADOW_LOG_EVENTS       128u

#define V9X_SHADOW_EVENT_BEGIN      1u  /* deBeginAccess, as passed   */
#define V9X_SHADOW_EVENT_END        2u  /* deEndAccess, pending rect  */
#define V9X_SHADOW_EVENT_TAKE       3u  /* stale read back, all       */
#define V9X_SHADOW_EVENT_OVERLAP    4u  /* stale read back, cursor's  */
#define V9X_SHADOW_EVENT_COPY       5u  /* copied out to the screen   */
#define V9X_SHADOW_EVENT_OUTPUT     6u  /* Output, its bound          */
#define V9X_SHADOW_EVENT_CURSOR     7u  /* cursor set (0) or moved (1) */
#define V9X_SHADOW_EVENT_FLUSH_ALL  8u  /* mode restore               */
#define V9X_SHADOW_EVENT_STALE      9u  /* HAL marked stale           */

/* In an end's detail: the screen was still busy (DE_BUSY), so the DIB
 * Engine's cursor entries would have done nothing. */
#define V9X_SHADOW_EVENT_END_BUSY   0x0080u

void v9x_shadow_dirty_clear(struct v9x_shadow_dirty *dirty);

/*
 * Add a deBeginAccess rectangle, as the DIB Engine passed it, to what is
 * pending. Clipped to the screen. A rectangle whose right is left of its left
 * or whose bottom is above its top is taken as the whole screen: an argument
 * that cannot bound the change costs a full copy, never a missed one.
 */
void v9x_shadow_dirty_add(struct v9x_shadow_dirty *dirty,
                          v9x_s16 left, v9x_s16 top,
                          v9x_s16 right, v9x_s16 bottom,
                          v9x_u16 width, v9x_u16 height);

/* Add an exclusive rectangle (the cursor's), clipped to the screen. An empty
 * one adds nothing. */
void v9x_shadow_dirty_add_rect(struct v9x_shadow_dirty *dirty,
                               const struct v9x_shadow_rect *rect,
                               v9x_u16 width, v9x_u16 height);

/*
 * The same, cut to `bound` first when bound is not null: inside a call whose
 * own arguments bound what it draws (v9x_shadow_output_bound). An inverted
 * access rectangle, the whole screen on its own, becomes the bound.
 */
void v9x_shadow_dirty_add_within(struct v9x_shadow_dirty *dirty,
                                 v9x_s16 left, v9x_s16 top,
                                 v9x_s16 right, v9x_s16 bottom,
                                 const struct v9x_shadow_rect *bound,
                                 v9x_u16 width, v9x_u16 height);

/*
 * Output (ordinal 8) styles whose points bound what they draw, from
 * 98DDK\inc\win98\inc16\GDIDEFS.INC:1416-1435. The DIB Engine's deBeginAccess
 * rectangle does not bound an Output call: measured on the i5-4570
 * (2026-11-11), every line cost a whole-screen copy.
 *
 * Only these reach the driver to draw on this family: the DIB Engine's
 * GDIINFO claims LINECAPS 0x23 (thin, styled polylines) and POLYGONALCAPS
 * 0x08 (scanlines), with no wide lines and no curves, so GDI turns every
 * other shape into these.
 */
#define V9X_SHADOW_OS_SCANLINES     4u
#define V9X_SHADOW_OS_POLYSCANLINE  5u
#define V9X_SHADOW_OS_POLYLINE      18u
/* The start and end of a series of OS_SCANLINES calls. They draw nothing
 * (the s3v sample's BeginScan_S3 only prepares the engine,
 * SCANLINE.ASM:819-833), and the DIB Engine brackets the series with the
 * whole screen: a polygon or ellipse cost one whole-screen copy on the
 * i5-4570 until they were given an empty bound. */
#define V9X_SHADOW_OS_BEGINNSCAN    80u
#define V9X_SHADOW_OS_ENDNSCAN      81u

/*
 * The rectangle an Output call can draw in, from its points (x, y pairs).
 * OS_POLYLINE: the points' box, inclusive. OS_SCANLINES: one row at the
 * first point's y, spanning the x intervals of the points after it (each an
 * x0, x1 pair, 98DDK\src\display\mini\s3v\SCANLINE.ASM:217-232), inclusive.
 * OS_POLYSCANLINE: `count` SCAN records (GDIDEFS.INC:1368-1374, walked as
 * SCANLINE.ASM:339-412 does): x count, top, bottom (exclusive), the x pairs,
 * the count again; the box of all of them. OS_BEGINNSCAN, OS_ENDNSCAN: an
 * empty bound, points not read. V9X_FALSE, and no bound, for any other
 * style, too few points, or a record whose x count is zero or odd.
 */
v9x_u16 v9x_shadow_output_bound(v9x_u16 style, v9x_u16 count,
                                const v9x_s16 *points,
                                struct v9x_shadow_rect *bound);

/* Mark the whole screen pending. */
void v9x_shadow_dirty_add_all(struct v9x_shadow_dirty *dirty,
                              v9x_u16 width, v9x_u16 height);

/*
 * The cursor's rectangle when its hot spot is at (x, y): the shape is drawn
 * with its hot spot pixel there, so it starts hot_x left and hot_y above.
 * Empty when the shape has no width or height (no cursor).
 */
void v9x_shadow_cursor_rect(v9x_s16 x, v9x_s16 y,
                            v9x_s16 hot_x, v9x_s16 hot_y,
                            v9x_u16 shape_width, v9x_u16 shape_height,
                            struct v9x_shadow_rect *rect);

/*
 * The block the DIB Engine saves before it draws a pointer at `rect`, and
 * writes back whole when it lifts it: 48 x 34, from 8 pixels left of the
 * shape and 1 above, slid inside the screen (Windows 98 DIBENG.DLL,
 * DIB_MoveCursorExt). All of it has to be read back, not the shape's part
 * alone: a lift puts the rest over whatever was read back since. For a
 * rectangle over several places of the pointer, the blocks of all of them.
 * Empty when `rect` is.
 */
#define V9X_SHADOW_CURSOR_BLOCK_WIDTH  48
#define V9X_SHADOW_CURSOR_BLOCK_HEIGHT 34
#define V9X_SHADOW_CURSOR_BLOCK_LEFT   8
#define V9X_SHADOW_CURSOR_BLOCK_TOP    1

/*
 * The lift of a pointer over a page that a program may have redrawn since
 * the DIB Engine drew it there. The lift puts back what was under the
 * pointer when it was drawn, 48 x 34 pixels of an older picture. So before
 * it each row of the block in the frame buffer is compared with the shadow,
 * which still holds what was last copied out: v9x_shadow_lift_mark sets a
 * bit of `changed` for each pixel that differs, which the program has
 * written since. After it v9x_shadow_lift_keep takes those from the frame
 * buffer; the others are the DIB Engine's, right because nothing wrote them.
 * `pixels` at most V9X_SHADOW_CURSOR_BLOCK_WIDTH, `bytes_per_pixel` 1 to 4.
 * Both return whether any pixel is marked.
 */
#define V9X_SHADOW_LIFT_MARK_BYTES 6
#define V9X_SHADOW_LIFT_ROW_BYTES  192

v9x_u16 v9x_shadow_lift_mark(const v9x_u8 *page, const v9x_u8 *shadow,
                             v9x_u16 pixels, v9x_u16 bytes_per_pixel,
                             v9x_u8 *changed);
v9x_u16 v9x_shadow_lift_keep(const v9x_u8 *page, v9x_u8 *shadow,
                             v9x_u16 pixels, v9x_u16 bytes_per_pixel,
                             const v9x_u8 *changed);

void v9x_shadow_cursor_block(const struct v9x_shadow_rect *rect,
                             v9x_u16 width, v9x_u16 height,
                             struct v9x_shadow_rect *block);

/*
 * The byte span to copy for an exclusive rectangle already clipped to the
 * screen. V9X_FALSE, and nothing to copy, when the rectangle is empty or the
 * depth is not one this family draws (8, 16, 24, 32).
 */
v9x_u16 v9x_shadow_span(const struct v9x_shadow_rect *rect,
                        v9x_u16 bits_per_pixel, v9x_u32 pitch,
                        struct v9x_shadow_span *span);

/*
 * The deferred read-back (docs\decisions\2026-11-12-ati-screen-shadow.md).
 * On a chip with an engine, the HAL's engine copies to the visible screen
 * from video memory - windowed presents - write the frame buffer and not the
 * shadow. Reading each one back cost 340 ms a frame on Carrizo, so the HAL
 * adds its rectangle to `stale` instead, and the frame buffer stays the
 * truth there: GDI's own drawing is copied out before its call returns.
 *
 * Before GDI touches the screen, this says what to read back. When `access`
 * (exclusive, clipped) touches `stale` at all, fetch is the whole of
 * `stale`, `stale` is cleared, and the answer is V9X_TRUE. All of it, not
 * the overlap: GDI's accesses nest, and a later access in the same call
 * must not read back over pixels an earlier one drew and has not copied
 * out yet. With the whole rectangle read back at the first touch, nothing
 * is stale for the rest of the call. The same call before the copy out of
 * a pending union: what of the union is still stale, GDI did not draw.
 *
 * The rectangle is read once, before the clear, so a HAL adding to it
 * meanwhile at worst marks again what is about to be read back.
 */
v9x_u16 v9x_shadow_stale_take(struct v9x_shadow_dirty *stale,
                              const struct v9x_shadow_rect *access,
                              struct v9x_shadow_rect *fetch);

/*
 * The cursor's form, from the mouse interrupt, where a whole window's
 * read-back would be too long: fetch is the overlap of `stale` and `access`
 * only, and `stale` is left as it was. V9X_TRUE when they overlap. The DIB
 * Engine does not draw the cursor inside an access bracket, so this never
 * reads back over drawing still to be copied out.
 */
v9x_u16 v9x_shadow_stale_overlap(const struct v9x_shadow_dirty *stale,
                                 const struct v9x_shadow_rect *access,
                                 struct v9x_shadow_rect *fetch);

/*
 * The pointer's trail (docs\issues\2026-12-09-fs98-flip-cursor-trail.md).
 * While the screen is busy (DE_BUSY: DirectDraw has the primary, or an
 * accelerated GDI call runs) the DIB Engine leaves the pointer drawn where
 * it was and lifts it later, at a move or CheckCursor once the screen is
 * free; the lift is in the shadow only. The trail is the bounding
 * rectangle of every pointer rectangle since the pointer was last drawn,
 * so the copy out then covers where it really was. Rectangles are
 * exclusive and clipped to width x height.
 */
struct v9x_shadow_trail {
    struct v9x_shadow_dirty since_drawn;
    v9x_u16 deferred;       /* a move or check found the screen busy */
};

void v9x_shadow_trail_clear(struct v9x_shadow_trail *trail);

/* A move from was to now (MoveCursor or SetCursor). The trail takes both.
 * When the screen is free the DIB Engine draws at now. If a busy move or
 * check came since the last draw, copy is the trail (where the pointer was
 * left drawn included), and V9X_TRUE; otherwise V9X_FALSE, the caller's own
 * copies of was and now being all there is, and no bounding box between
 * them, which could span pixels another engine wrote and the shadow never
 * read back. Either way the trail then restarts from now alone. Busy:
 * V9X_FALSE, nothing drawn yet. */
v9x_u16 v9x_shadow_trail_moved(struct v9x_shadow_trail *trail,
                               const struct v9x_shadow_rect *was,
                               const struct v9x_shadow_rect *now,
                               v9x_u16 busy, v9x_u16 width, v9x_u16 height,
                               struct v9x_shadow_rect *copy);

/* CheckCursor, the pointer at now: as a move to now. */
v9x_u16 v9x_shadow_trail_checked(struct v9x_shadow_trail *trail,
                                 const struct v9x_shadow_rect *now,
                                 v9x_u16 busy, v9x_u16 width, v9x_u16 height,
                                 struct v9x_shadow_rect *copy);

/* Before the DIB Engine runs: what a move from was to now would copy, so
 * its stale part can be read back first. V9X_FALSE when nothing was
 * deferred, and so nothing beyond was and now will be copied. */
v9x_u16 v9x_shadow_trail_span(const struct v9x_shadow_trail *trail,
                              const struct v9x_shadow_rect *was,
                              const struct v9x_shadow_rect *now,
                              v9x_u16 width, v9x_u16 height,
                              struct v9x_shadow_rect *span);

/*
 * GDI drawing while a full-screen program has flipped away from the GDI
 * page (docs\issues\2026-12-19-cezanne-gta-sa-quits-before-menu.md).
 *
 * A program holding exclusive mode flips its chain's pages onto the
 * screen; GDI keeps drawing into the GDI page at offset 0, which is then
 * not on screen. GTA San Andreas plays its intro video through DirectShow's
 * renderer, which draws through GDI, after an odd number of flips: the
 * video plays unseen (M-VEYK4N boots 239 and 249). Hardware that flips by
 * copying shows it; this driver flips by moving the scanout.
 *
 * So once GDI has drawn V9X_SHADOW_REDIRECT_DRAWS times with no flip
 * between, the screen's copies go to the page on screen instead (and the
 * cursor's read-backs come from it), until the program flips again or
 * leaves exclusive mode. A program presenting normally flips between GDI's
 * draws and is never redirected; one that stops presenting while GDI draws
 * on is showing GDI's picture over its last frame, which is what the
 * renderer meant.
 *
 * The page is kept in 256-byte units in one word, so the mouse interrupt's
 * copies read it whole: offsets to 16 MiB, flip chains far below that.
 */
#define V9X_SHADOW_REDIRECT_DRAWS      16u
#define V9X_SHADOW_REDIRECT_PAGE_SHIFT 8
#define V9X_SHADOW_REDIRECT_PAGE_LIMIT 0x01000000ul

struct v9x_shadow_redirect {
    v9x_u32 serial_seen;  /* the flip serial at the last draw */
    v9x_u16 quiet_draws;  /* draws since a flip */
    v9x_u16 page;         /* the page copies go to, 0 for the GDI page */
};

void v9x_shadow_redirect_clear(struct v9x_shadow_redirect *redirect);

/* A GDI draw is about to be copied to the screen. HOLD: a program holds
 * exclusive mode and has not flipped back to GDI; FRONT: the offset of the
 * page it last flipped on screen; SERIAL: its flip count; LIMIT: the bytes
 * the screen selector maps. Returns the page, in 256-byte units, the copy
 * goes to: 0 for the GDI page. */
v9x_u16 v9x_shadow_redirect_draw(struct v9x_shadow_redirect *redirect,
                                 v9x_u32 hold, v9x_u32 front,
                                 v9x_u32 serial, v9x_u32 limit);

/*
 * Whether one of GDI's pointer calls leaves every page alone. A program holds
 * the screen and flips, and the HAL draws the pointer into each page it shows
 * (velocity9x\flip_cursor.h). A move that all the same reads the pointer's
 * block from GDI's page, draws and writes it back does harm: with that page
 * hidden the card is drawing the next picture into it, and what it paints
 * between the read and the write is lost to older pixels, black where the
 * program had just cleared (flipblk.c, 114 of 118 frames on the HD 5450,
 * docs\issues\2026-12-30-pointer-over-flipped-pages-square-and-missing.md).
 * With it shown the pointer is out of the picture for part of the 3.3 ms a
 * move takes. The next flip shows the new place anyway.
 *
 * So: never into a page that is not shown; and into the one shown only once
 * V9X_SHADOW_REST_CALLS calls came without a flip, a program that has paused
 * there, whose pointer has to go on moving.
 *
 * HOLD and FRONT and SERIAL as for v9x_shadow_redirect_draw; DRAWS: the HAL
 * draws the pointer at each flip; PAGE: where the copies go, in 256-byte
 * units.
 */
#define V9X_SHADOW_REST_CALLS 8u

struct v9x_shadow_rest {
    v9x_u32 serial_seen;  /* the flip serial at the last call */
    v9x_u16 quiet_calls;  /* calls since a flip */
};

void v9x_shadow_rest_clear(struct v9x_shadow_rest *rest);
v9x_u16 v9x_shadow_cursor_rests(struct v9x_shadow_rest *rest, v9x_u32 hold,
                                v9x_u32 draws, v9x_u32 front, v9x_u16 page,
                                v9x_u32 serial);

/*
 * Whether an engine copy or fill must be finished before Blt returns,
 * because something of GDI's reads the screen straight after it.
 *
 * With GDI on the screen (HOLD 0) that is GDI itself, for anything in the
 * visible bytes. While a program holds exclusive mode it is the software
 * cursor: DirectDraw brackets a clipped blit to the primary with a cursor
 * exclusion, and at its end the driver reads the cursor's rectangle back
 * from the frame buffer and draws the cursor on it. A blit still queued
 * then lands afterwards, over the pointer, and what was read back is the
 * picture before it: V9XCURSQ's queued copies on the HD 7570 left the last
 * frame's pixels under the cursor in 3 of 120 frames, and none once waited
 * for (docs\issues\2026-12-09-fs98-flip-cursor-trail.md).
 * Only for GDI's own page while it is the one shown (FRONT 0), and only
 * with a cursor set: a program that flips, or hides the pointer, keeps its
 * blits queued.
 */
v9x_u16 v9x_shadow_blit_settles(v9x_u32 hold, v9x_u32 front,
                                v9x_u32 destination, v9x_u32 visible,
                                v9x_u16 cursor_shown);

/*
 * GDI drawing while a program holds exclusive mode and copies its picture
 * to GDI's page (FS98). The program's pixels are in the frame buffer only,
 * so what GDI is about to touch is read back first, or the old pixels
 * around a thin outline are copied out with it: FS98's view, dragged,
 * tore the top of the screen into stripes
 * (docs\issues\2026-12-09-fs98-flip-cursor-trail.md).
 *
 * Only what is touched, not all of `stale` as v9x_shadow_stale_take has it:
 * the program marks the whole view again every frame. `stale` therefore
 * stays marked, and a later access in the same nest must not read back over
 * what an earlier one drew. So the caller copies `pending` out first, which
 * makes the frame buffer the truth for all of it, and then reads `want`:
 * the box of pending and access, because the copy at the end is that box.
 *
 * V9X_FALSE when nothing needs reading: the access is empty, or inside a
 * box already read.
 */
v9x_u16 v9x_shadow_held_want(const struct v9x_shadow_dirty *pending,
                             const struct v9x_shadow_rect *access,
                             struct v9x_shadow_rect *want);

#endif
