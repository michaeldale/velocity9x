/*
 * The vbe screen shadow, 16-bit half (docs\plans\vbe-shadow-framebuffer.md).
 *
 * The screen PDEVICE's bits point at a copy of the desktop in locked system
 * memory, so everything the DIB Engine reads stays in memory. What it writes
 * is copied to the frame buffer here, at two kinds of moment:
 *
 *  - When the DIB Engine ends an access. It brackets its screen work with the
 *    PDEVICE's deBeginAccess(device, left, top, right, bottom, flags) and
 *    deEndAccess(device, flags) - the same callback it lifts the software
 *    cursor with, which is why the rectangle has to bound what it touches
 *    (98DDK\src\display\mini\s3v\ACCESS.ASM:55-120). The rectangles of a
 *    bracket are collected and the union is copied when the outermost one
 *    ends.
 *  - When the cursor is set, moved or checked. The DIB Engine draws the
 *    software cursor into the shadow from the mouse interrupt, outside any
 *    bracket, so the cursor thunks copy its old and new rectangles.
 *
 * The rectangle arithmetic is src\common\shadow.c, host-tested. This file
 * keeps state and calls the copy in runtime.asm. Nothing here touches a file
 * or a port, allocates, or waits: the cursor half runs at interrupt time.
 */
#include "velocity9x/shadow.h"
#ifdef V9X_DCE_CURSOR
#include "velocity9x/dce_cursor.h"
#endif
#include "win9x_display_abi.h"
#include "shadow16.h"
#ifdef V9X_CONVERT_16BPP
#include "velocity9x/convert16.h"
#endif

/* ddi.c's screen PDEVICE, already external for dib_thunks.asm's cursor and
 * PDevice forwards; null while the display is disabled. */
extern V9X_DIB_ENGINE FAR *v9x_driver_pdevice;

extern WORD FAR PASCAL V9xShadowAlloc(DWORD bytes);
extern void FAR PASCAL V9xShadowFree(void);
extern DWORD FAR PASCAL V9xShadowLinear(void);
extern void FAR PASCAL V9xShadowFlush(DWORD offset, WORD row_bytes,
                                      WORD rows, DWORD pitch);
extern void FAR PASCAL V9xShadowFetch(DWORD offset, WORD row_bytes,
                                      WORD rows, DWORD pitch);
extern void FAR PASCAL V9xShadowRow(DWORD offset, WORD bytes, void FAR *row,
                                    WORD way);
extern void FAR PASCAL V9xShadowZero(void);
#ifdef V9X_CONVERT_16BPP
extern DWORD FAR PASCAL V9xPhysicalRam(void);
extern void FAR PASCAL V9xShadowConvert(WORD convert, DWORD source,
                                        DWORD screen, WORD count, WORD rows,
                                        DWORD source_pitch,
                                        DWORD screen_pitch);
#endif
extern WORD FAR PASCAL V9xDibBeginAccessRect(void FAR *device,
                                             WORD left, WORD top,
                                             WORD right, WORD bottom,
                                             WORD flags);
extern WORD FAR PASCAL V9xDibEndAccessRect(void FAR *device, WORD flags);
extern void FAR PASCAL V9xDibCheckCursorCall(void FAR *device);
extern WORD FAR PASCAL V9xDibOutputCall(void FAR *device, WORD style,
                                        WORD count, void FAR *points,
                                        void FAR *pen, void FAR *brush,
                                        void FAR *draw_mode,
                                        void FAR *clip);

/* The DDK's cursorShape header (98DDK\inc\win98\inc16\WINDEFS.INC:110-116):
 * hot spot, the shape's size in pixels, bytes a mask row, planes and bits a
 * pixel; the AND mask then the XOR mask follow it. The shadow reads the
 * first four words; the flipped-page cursor reads it all. The shape's
 * top-left is the position less the hot spot, as the XGA sample places its
 * sprite (98DDK\src\display\mini\xga\CURSOR.ASM:535-546). */
typedef struct v9x_cursor_shape {
    short csHotX;
    short csHotY;
    short csWidth;
    short csHeight;
    short csWidthBytes;
    BYTE csPlanes;
    BYTE csBitsPixel;
} V9X_CURSOR_SHAPE;

typedef char v9x_cursor_shape_is_12_bytes[
    sizeof(V9X_CURSOR_SHAPE) == 12u ? 1 : -1];

/* The largest shape the flipped-page cursor is handed: 32 rows of at most
 * 32 pixels of 4 bytes. v9x_flip_cursor_take refuses anything else too;
 * this keeps the offsets it computes inside 16 bits. */
#define V9X_FLIP_CURSOR_ROWS_MAX ((short)V9X_FLIP_CURSOR_SIDE)
#define V9X_FLIP_CURSOR_GDI_ROW_MAX ((short)V9X_FLIP_CURSOR_COLOR_ROW_BYTES)

static WORD v9x_shadow_on;
static WORD v9x_shadow_width;
static WORD v9x_shadow_height;
static WORD v9x_shadow_bpp;
static DWORD v9x_shadow_pitch;
static struct v9x_shadow_dirty v9x_shadow_pending;

#ifdef V9X_CONVERT_16BPP
/*
 * A converted 16 bpp mode (velocity9x\convert16.h): the block is then the
 * frame buffer GDI and DirectDraw both use, not a copy of one, and a copy
 * out converts it to the 32 bpp screen. So nothing is ever stale in it and
 * nothing is read back. A copied mode is the same without the conversion.
 * The screen's pitch, 0 in every other mode.
 */
static DWORD v9x_convert_screen_pitch;

/* V9X_TRUE while the pixels are 5:6:5 and the screen's are 8:8:8; a copied
 * mode has the block and the screen at one depth. */
static WORD v9x_convert_565_to_888;

/* The mode of the first shadow since Windows started: the desktop's, which
 * is a copied one only where the row asks and the RAM allows. */
static WORD v9x_first_width;
static WORD v9x_first_height;
static WORD v9x_first_bpp;

/*
 * The size of the block once a converted mode has taken one, 0 before.
 * DirectDraw programs hold pointers into it, and one that writes a surface
 * after its mode has ended would fault on freed memory, where a card's video
 * memory takes the write. So the block outlives the mode: the ordinary
 * shadow of the next one is taken from it when it fits.
 */
static DWORD v9x_convert_kept;
#endif

/* While an Output call whose points bound it is in the DIB Engine, its
 * access rectangles are cut to that bound (V9xShadowOutput). */
static struct v9x_shadow_rect v9x_shadow_bound;
static WORD v9x_shadow_bounded;

/* The cursor as last set and moved. Written by the mouse interrupt; a torn
 * read costs a copy of the wrong 32x32, never a missed drawing call. */
static short v9x_cursor_x;
static short v9x_cursor_y;
static short v9x_cursor_hot_x;
static short v9x_cursor_hot_y;
static WORD v9x_cursor_width;
static WORD v9x_cursor_height;

/* Every pointer rectangle since the DIB Engine last drew the pointer
 * (shadow.h's trail): with the screen busy it leaves the pointer where it
 * was and lifts it later, in the shadow only. */
static struct v9x_shadow_trail v9x_cursor_trail;

/* What the HAL's engine copies left stale, in the DirectDraw shared block
 * (V9X_DD_SHARED.shadow_stale); null until dd16.c attaches it. */
static struct v9x_shadow_dirty FAR *v9x_shadow_stale;

/* The event log beside it (V9X_DD_SHARED.shadow_log), for V9XFBCMP. */
static struct v9x_shadow_event FAR *v9x_shadow_log;
static DWORD FAR *v9x_shadow_log_count;

/* And the count of entries that arrived with the direction flag set
 * (V9X_DD_SHARED.shadow_direction_set). */
static DWORD FAR *v9x_shadow_direction_set;

/* The HAL's word that a process holds exclusive mode and GDI is off the
 * screen (V9X_DD_SHARED.shadow_hold); null until dd16.c attaches it. */
static DWORD FAR *v9x_shadow_hold;

/* GDI's cursor for the HAL's flipped pages (V9X_DD_SHARED.flip_cursor);
 * null until dd16.c attaches it. */
static struct v9x_flip_cursor FAR *v9x_flip_cursor;

/* What the HAL's own cursors in flipped pages cover, V9X_FLIP_CURSOR_PAGES
 * of them (V9X_DD_SHARED.flip_cursor_under); null until dd16.c attaches
 * it. */
static struct v9x_flip_cursor_under FAR *v9x_flip_under;

/* The HAL's page on screen and flip count (V9X_DD_SHARED.present_front_
 * offset, present_flip_serial), null until dd16.c attaches them, and the
 * bytes the screen selector maps. */
static DWORD FAR *v9x_shadow_front;
static DWORD FAR *v9x_shadow_serial;
static DWORD v9x_shadow_mapped;
static struct v9x_shadow_redirect v9x_shadow_redirect_state;

/* Whether the HAL draws the pointer at each flip, and which of its two
 * records is the page shown last (V9X_DD_SHARED.flip_cursor_draws, _newest);
 * null until dd16.c attaches them. */
static DWORD FAR *v9x_flip_draws;
static DWORD FAR *v9x_flip_newest;
static struct v9x_shadow_rest v9x_shadow_rest_state;

/* The pointer call under way leaves the pages alone: decided before the DIB
 * Engine runs, held to after it. */
static WORD v9x_shadow_resting;

/* The HAL's record taken out of the page by the lift under way, or
 * V9X_FLIP_CURSOR_PAGES for none. */
static WORD v9x_shadow_lifted_slot;

/*
 * The page, in 256-byte units, that V9xShadowFlush copies to and
 * V9xShadowFetch reads from (runtime.asm): 0 for the GDI page. One word,
 * written whole, because the mouse interrupt's copies read it. Set at each
 * GDI draw by v9x_shadow_redirect_now.
 */
WORD v9x_shadow_page;

/* A GDI draw is about to be copied out: which page it goes to. */
static void v9x_shadow_redirect_now(void)
{
    if (v9x_shadow_front == 0 || v9x_shadow_serial == 0 ||
        v9x_shadow_hold == 0) {
        v9x_shadow_page = 0u;
        return;
    }
    v9x_shadow_page = v9x_shadow_redirect_draw(&v9x_shadow_redirect_state,
                                               *v9x_shadow_hold,
                                               *v9x_shadow_front,
                                               *v9x_shadow_serial,
                                               v9x_shadow_mapped);
}

/* Append one event. No lock: the log is diagnostic, and an event lost to
 * the mouse interrupt or the HAL writing at the same moment costs a line. */
static void v9x_shadow_note(WORD kind, WORD detail,
                            const struct v9x_shadow_rect *rect)
{
    struct v9x_shadow_event FAR *event;

    if (v9x_shadow_log == 0 || v9x_shadow_log_count == 0) {
        return;
    }
    event = &v9x_shadow_log[(WORD)*v9x_shadow_log_count &
                            (V9X_SHADOW_LOG_EVENTS - 1u)];
    ++*v9x_shadow_log_count;
    event->kind = kind;
    event->detail = detail;
    if (rect != 0) {
        event->rect = *rect;
    } else {
        event->rect.left = 0;
        event->rect.top = 0;
        event->rect.right = 0;
        event->rect.bottom = 0;
    }
}

/* The same with a rectangle given by its sides. */
static void v9x_shadow_note_sides(WORD kind, WORD detail, v9x_s16 left,
                                  v9x_s16 top, v9x_s16 right, v9x_s16 bottom)
{
    struct v9x_shadow_rect rect;

    rect.left = left;
    rect.top = top;
    rect.right = right;
    rect.bottom = bottom;
    v9x_shadow_note(kind, detail, &rect);
}

/* deBeginAccess's flags (98DDK\inc\win98\inc16\DIBENG.INC:124-127): the
 * caller reads or writes the frame buffer, as against only excluding the
 * cursor (CURSOREXCLUDE, 8). The DDK samples' own engine drawing passes
 * CURSOREXCLUDE alone (s3v\RECT.ASM, framebuf\SPECIAL.ASM). */
#define V9X_SHADOW_FB_ACCESS 0x0001u
#define V9X_SHADOW_CURSOR_EXCLUDE 0x0008u

/* A bracket with FB_ACCESS began since the nest was last empty: what is
 * pending holds GDI drawing, not only cursor rectangles. */
static WORD v9x_shadow_drew;

/* A drawing access of this nest began under a program that holds the screen
 * on GDI's page: its read-backs follow v9x_shadow_held_want to the end of
 * the nest. */
static WORD v9x_shadow_drew_held;

/*
 * Non-zero while one of the DIB Engine's cursor entries runs. Each brackets
 * itself with deBeginAccess and FB_ACCESS, but its rectangle is not one: an
 * empty one from SetCursor, and from MoveCursor a point made of the pointer's
 * x and what looks like a selector (HD 7570, 2026-12-29). The cursor thunks
 * read back and copy out what the pointer touches, so such a bracket is
 * passed on and nothing else: taken for drawing, a mouse interrupt inside
 * GDI's own nest added that point to what the nest copies out, without the
 * read-back for the box of both.
 */
static WORD v9x_shadow_in_cursor;

/* A copy out is widened to whole dwords (v9x_shadow_span): up to three
 * pixels at 8 bpp either side. What is read back for it is widened as far,
 * so the widening never writes a stale pixel out. */
#define V9X_SHADOW_WIDEN_PIXELS 4

/*
 * Read a rectangle from the frame buffer into the shadow, exactly: not
 * widened to dwords as a copy out is, because a pixel beside the rectangle
 * may hold drawing not yet copied out. The products are 16 x 16 bits
 * (leaf16.h).
 */
static void v9x_shadow_fetch(const struct v9x_shadow_rect *rect)
{
    WORD bytes = (WORD)(v9x_shadow_bpp / 8u);

#ifdef V9X_CONVERT_16BPP
    if (v9x_convert_screen_pitch != 0ul) {
        return;
    }
#endif
    if (rect->right <= rect->left || rect->bottom <= rect->top) {
        return;
    }
    V9xShadowFetch(V9X_LEAF_MUL16(rect->top, v9x_shadow_pitch) +
                       V9X_LEAF_MUL16(rect->left, bytes),
                   (WORD)V9X_LEAF_MUL16(rect->right - rect->left, bytes),
                   (WORD)(rect->bottom - rect->top), v9x_shadow_pitch);
}

/* A rectangle widened by V9X_SHADOW_WIDEN_PIXELS across, clipped. */
static void v9x_shadow_widen(const struct v9x_shadow_rect *rect,
                             struct v9x_shadow_rect *out)
{
    *out = *rect;
    out->left = (v9x_s16)(rect->left > V9X_SHADOW_WIDEN_PIXELS ?
                          rect->left - V9X_SHADOW_WIDEN_PIXELS : 0);
    out->right = (v9x_s16)(rect->right + V9X_SHADOW_WIDEN_PIXELS);
    if (out->right > (v9x_s16)v9x_shadow_width) {
        out->right = (v9x_s16)v9x_shadow_width;
    }
}

/* GDI is about to read or draw `rect`, or copy it out: when that touches
 * the stale rectangle, read all of it back (v9x_shadow_stale_take). */
static void v9x_shadow_take_stale(const struct v9x_shadow_rect *rect)
{
    struct v9x_shadow_rect wide;
    struct v9x_shadow_rect fetch;

    if (v9x_shadow_stale == 0) {
        return;
    }
    v9x_shadow_widen(rect, &wide);
    if (v9x_shadow_stale_take(v9x_shadow_stale, &wide, &fetch) !=
        V9X_FALSE) {
        v9x_shadow_note(V9X_SHADOW_EVENT_TAKE, 0u, &fetch);
        v9x_shadow_fetch(&fetch);
    }
}

/* A program holds the screen and GDI's page is the one shown. */
static WORD v9x_shadow_held_on_front(void)
{
    return v9x_shadow_hold != 0 && *v9x_shadow_hold != 0ul &&
           v9x_shadow_front != 0 && *v9x_shadow_front == 0ul
               ? V9X_TRUE : V9X_FALSE;
}

static void v9x_shadow_copy(const struct v9x_shadow_rect *rect);
static void v9x_shadow_lift_hal(void);
static void v9x_shadow_copy_cursor(void);

/*
 * `rect` is about to be read back inside a drawing nest: what the nest has
 * drawn of it is in the shadow only, so that part goes out first and the
 * read-back finds it in the frame buffer. An operation the DIB Engine has
 * half done is copied half done, and again whole at the nest's end.
 */
static void v9x_shadow_copy_drawn(const struct v9x_shadow_rect *rect)
{
    struct v9x_shadow_rect part;

    if (v9x_shadow_drew != V9X_FALSE &&
        v9x_shadow_stale_overlap(&v9x_shadow_pending, rect, &part) !=
            V9X_FALSE) {
        v9x_shadow_copy(&part);
    }
}

/* The cursor is about to be drawn or lifted over `rect`: read back the
 * stale part of it only (v9x_shadow_stale_overlap); interrupt time.
 *
 * Inside a drawing nest under a program that holds the screen `stale` stays
 * marked (v9x_shadow_held_want), so what GDI has drawn there goes out first.
 */
static void v9x_shadow_overlap_stale(const struct v9x_shadow_rect *rect)
{
    struct v9x_shadow_rect wide;
    struct v9x_shadow_rect fetch;

    if (v9x_shadow_stale == 0) {
        return;
    }
    v9x_shadow_widen(rect, &wide);
    if (v9x_shadow_stale_overlap(v9x_shadow_stale, &wide, &fetch) !=
        V9X_FALSE) {
        if (v9x_shadow_drew_held != V9X_FALSE) {
            v9x_shadow_copy_drawn(&fetch);
        }
        v9x_shadow_note(V9X_SHADOW_EVENT_OVERLAP, 0u, &fetch);
        v9x_shadow_fetch(&fetch);
    }
}

/* The same for the cursor's own rectangle, where the read-back for a held
 * screen follows (v9x_shadow_fetch_cursor_if_held): that one reads all of
 * it, and once is enough. Twice cost FS98 a quarter of its frames. */
static void v9x_shadow_overlap_cursor(const struct v9x_shadow_rect *rect)
{
    struct v9x_shadow_rect block;

    if (v9x_shadow_held_on_front() == V9X_FALSE) {
        v9x_shadow_cursor_block(rect, v9x_shadow_width, v9x_shadow_height,
                                &block);
        v9x_shadow_overlap_stale(&block);
    }
}

/*
 * While a process holds exclusive mode the HAL stops keeping the shadow in
 * step with the primary, and the application's picture is in the frame
 * buffer only. The cursor's rectangle is then read back from the frame
 * buffer before the DIB Engine saves the pixels under the cursor or draws
 * it, so the copy out that follows carries the application's picture with
 * the cursor on it. Without this every cursor move copied a cursor-sized
 * square of the stale desktop over a full-screen game (B6,
 * docs\decisions\2026-11-25-1.0-b6-oland-cursor-square.md). Hiding the
 * cursor instead would take the pointer from games that use Windows' own.
 *
 * While a drawing bracket is open its drawing is in the shadow only, so that
 * is copied out first. Skipping the read-back there instead, as this did,
 * left the copy out that follows every cursor call to put a cursor-sized
 * square of old pixels on the screen, for each mouse interrupt that arrived
 * while GDI was drawing. With another page than GDI's on screen it is still
 * skipped: that drawing goes to a page chosen at the nest's end.
 *
 * What is read is the block the DIB Engine saves and puts back, not the
 * pointer's rectangle alone (v9x_shadow_cursor_block): the rest of the block
 * stayed old, and the lift of a small move wrote it over the place just read
 * back. FS98 with its menu open showed a band of its first picture along the
 * mouse's path (HD 7570, 2026-12-29).
 * Interrupt time; reads the bus. Returns whether it read anything back.
 */
static WORD v9x_shadow_fetch_cursor_if_held(const struct v9x_shadow_rect *rect)
{
    struct v9x_shadow_rect block;
    struct v9x_shadow_dirty one;

#ifdef V9X_CONVERT_16BPP
    if (v9x_convert_screen_pitch != 0ul) {
        return V9X_FALSE;
    }
#endif
    if (v9x_shadow_hold == 0 || *v9x_shadow_hold == 0ul) {
        return V9X_FALSE;
    }
    v9x_shadow_lift_hal();
    if (v9x_shadow_drew != V9X_FALSE &&
        v9x_shadow_held_on_front() == V9X_FALSE) {
        return V9X_FALSE;
    }
    v9x_shadow_cursor_block(rect, v9x_shadow_width, v9x_shadow_height,
                            &block);
    v9x_shadow_dirty_clear(&one);
    v9x_shadow_dirty_add_rect(&one, &block, v9x_shadow_width,
                              v9x_shadow_height);
    if (one.pending == V9X_FALSE) {
        return V9X_FALSE;
    }
    v9x_shadow_copy_drawn(&one.rect);
    v9x_shadow_note(V9X_SHADOW_EVENT_OVERLAP, 1u, &one.rect);
    v9x_shadow_fetch(&one.rect);
    return V9X_TRUE;
}

#ifdef V9X_CONVERT_16BPP
/* Convert or copy a rectangle of the page at `page` to the screen. The
 * products are 16 x 16 bits (leaf16.h). Interrupt time. */
static void v9x_convert_out(const struct v9x_shadow_rect *rect, DWORD page)
{
    WORD bytes = (WORD)(v9x_shadow_bpp / 8u);
    WORD screen_bytes = v9x_convert_565_to_888 != V9X_FALSE ? 4u : bytes;
    WORD count = (WORD)(rect->right - rect->left);

    if (rect->right <= rect->left || rect->bottom <= rect->top) {
        return;
    }
    /* Pixels to convert, or bytes to copy. */
    if (v9x_convert_565_to_888 == V9X_FALSE) {
        count = (WORD)V9X_LEAF_MUL16(count, bytes);
    }
    V9xShadowConvert(v9x_convert_565_to_888,
                     page + V9X_LEAF_MUL16(rect->top, v9x_shadow_pitch) +
                         V9X_LEAF_MUL16(rect->left, bytes),
                     V9X_LEAF_MUL16(rect->top, v9x_convert_screen_pitch) +
                         V9X_LEAF_MUL16(rect->left, screen_bytes),
                     count, (WORD)(rect->bottom - rect->top),
                     v9x_shadow_pitch, v9x_convert_screen_pitch);
}

/* The page on screen under a program holding exclusive mode, 0 otherwise.
 * During a mode change the HAL's offset is still the old mode's, so one
 * whose page does not lie inside the block is not believed. */
static DWORD v9x_convert_front(void)
{
    DWORD visible;

    if (v9x_shadow_hold == 0 || *v9x_shadow_hold == 0ul ||
        v9x_shadow_front == 0) {
        return 0ul;
    }
    visible = V9X_LEAF_MUL16(v9x_shadow_pitch, v9x_shadow_height);
    if (*v9x_shadow_front > v9x_convert_kept - visible) {
        return 0ul;
    }
    return *v9x_shadow_front;
}
#endif

static void v9x_shadow_copy(const struct v9x_shadow_rect *rect)
{
    struct v9x_shadow_span span;

#ifdef V9X_CONVERT_16BPP
    if (v9x_convert_screen_pitch != 0ul) {
        /* GDI draws at offset 0, and that page may not be the one shown. */
        if (v9x_convert_gdi_shows(v9x_shadow_hold != 0 ? *v9x_shadow_hold
                                                       : 0ul,
                                  v9x_convert_front(), v9x_shadow_page) !=
            V9X_FALSE) {
            v9x_convert_out(rect, 0ul);
        }
        return;
    }
#endif
    if (v9x_shadow_span(rect, v9x_shadow_bpp, v9x_shadow_pitch, &span) ==
        V9X_FALSE) {
        return;
    }
    V9xShadowFlush(span.offset, span.row_bytes, span.rows,
                   v9x_shadow_pitch);
}

/* Copy one rectangle on its own, without touching what a drawing call has
 * pending: this is the interrupt-time path. */
static void v9x_shadow_copy_alone(const struct v9x_shadow_rect *rect)
{
    struct v9x_shadow_dirty one;

    v9x_shadow_dirty_clear(&one);
    v9x_shadow_dirty_add_rect(&one, rect, v9x_shadow_width,
                              v9x_shadow_height);
    if (one.pending != V9X_FALSE) {
        v9x_shadow_copy(&one.rect);
    }
}

/* V9xShadowRow's ways (runtime.asm). */
#define V9X_SHADOW_ROW_PAGE_READ    0u
#define V9X_SHADOW_ROW_SHADOW_READ  1u
#define V9X_SHADOW_ROW_PAGE_WRITE   2u
#define V9X_SHADOW_ROW_SHADOW_WRITE 3u

/* Whether the DIB Engine found the screen busy, and so left the pointer
 * where it was: the flag it tests (DIBENG.INC BUSY), which DirectDraw
 * sets while it has the primary. */
static WORD v9x_shadow_screen_busy(void)
{
    return v9x_driver_pdevice != 0 &&
           (v9x_driver_pdevice->deFlags & V9X_DE_BUSY) != 0u
               ? V9X_TRUE : V9X_FALSE;
}

/*
 * A lift under way: the block it is in and the pixels of it the program has
 * written since the pointer was drawn (v9x_shadow_lift_mark). Static, not on
 * the mouse interrupt's stack; one at a time, as the interrupt can arrive in
 * GDI's, and then reads back as before (v9x_shadow_fetch_cursor_if_held).
 */
static WORD v9x_lift_open;
static struct v9x_shadow_rect v9x_lift_block;
static BYTE v9x_lift_changed[V9X_SHADOW_CURSOR_BLOCK_HEIGHT]
                            [V9X_SHADOW_LIFT_MARK_BYTES];
static BYTE v9x_lift_page_row[V9X_SHADOW_LIFT_ROW_BYTES];
static BYTE v9x_lift_shadow_row[V9X_SHADOW_LIFT_ROW_BYTES];

/* Put back what one of the HAL's cursors covers, if it is in the page the
 * copies go to. */
static void v9x_shadow_lift_hal_one(struct v9x_flip_cursor_under FAR *under)
{
    WORD bytes = (WORD)(v9x_shadow_bpp / 8u);
    WORD row_bytes;
    WORD row;
    DWORD offset;

    if (under->saved == 0ul ||
        under->offset != (DWORD)v9x_shadow_page <<
                             V9X_SHADOW_REDIRECT_PAGE_SHIFT) {
        return;
    }
    under->saved = 0ul;
    if (under->pitch != v9x_shadow_pitch ||
        under->bytes_per_pixel != (DWORD)bytes ||
        under->width != (DWORD)v9x_shadow_width ||
        under->height != (DWORD)v9x_shadow_height) {
        return;
    }
    row_bytes = (WORD)V9X_LEAF_MUL16(under->columns, bytes);
    offset = V9X_LEAF_MUL16(under->top, v9x_shadow_pitch) +
             V9X_LEAF_MUL16(under->left, bytes);
    for (row = 0u; row < (WORD)under->rows; ++row) {
        V9xShadowRow(offset, row_bytes,
                     (void FAR *)&under->pixels[
                         (WORD)V9X_LEAF_MUL16(row, row_bytes)],
                     V9X_SHADOW_ROW_PAGE_WRITE);
        offset += v9x_shadow_pitch;
    }
}

/* Take the HAL's own cursor out of the page the copies go to: what is read
 * back there next has to be the program's picture. That page can be the one
 * a flip shows or the one it is taking off the screen. */
static void v9x_shadow_lift_hal(void)
{
    WORD page;

    if (v9x_flip_under == 0) {
        return;
    }
    for (page = 0u; page < V9X_FLIP_CURSOR_PAGES; ++page) {
        if (v9x_flip_under[page].saved != 0ul &&
            v9x_flip_under[page].offset ==
                (DWORD)v9x_shadow_page << V9X_SHADOW_REDIRECT_PAGE_SHIFT) {
            v9x_shadow_lifted_slot = page;
        }
        v9x_shadow_lift_hal_one(&v9x_flip_under[page]);
    }
}

/*
 * The DIB Engine may be about to lift the pointer while a program holds the
 * screen. The lift writes back what was under the pointer when it was drawn;
 * a program that has painted its next picture over it since then got a
 * 48 x 34 block of an older one, and a shape changed in place handed that
 * block on from draw to draw until it was black (HP t630, 2026-12-30,
 * docs\issues\2026-12-30-pointer-over-flipped-pages-square-and-missing.md).
 * So what the program has written is marked here and kept in
 * v9x_shadow_lift_close, after the lift.
 *
 * Outside any bracket only, and with the pointer drawn at one known place.
 * Otherwise V9X_FALSE, and the caller reads the block back beforehand.
 */
static WORD v9x_shadow_lift_begin(void)
{
    struct v9x_shadow_rect now;
    WORD bytes = (WORD)(v9x_shadow_bpp / 8u);
    WORD pixels;
    WORD row;
    DWORD offset;

#ifdef V9X_CONVERT_16BPP
    if (v9x_convert_screen_pitch != 0ul) {
        return V9X_FALSE;
    }
#endif
    if (v9x_shadow_hold == 0 || *v9x_shadow_hold == 0ul ||
        v9x_lift_open != V9X_FALSE || v9x_shadow_in_cursor != 0u ||
        v9x_shadow_pending.depth != 0u || v9x_shadow_drew != V9X_FALSE ||
        v9x_cursor_trail.deferred != V9X_FALSE ||
        v9x_shadow_screen_busy() != V9X_FALSE) {
        return V9X_FALSE;
    }
    v9x_shadow_cursor_rect(v9x_cursor_x, v9x_cursor_y, v9x_cursor_hot_x,
                           v9x_cursor_hot_y, v9x_cursor_width,
                           v9x_cursor_height, &now);
    v9x_shadow_cursor_block(&now, v9x_shadow_width, v9x_shadow_height,
                            &v9x_lift_block);
    pixels = (WORD)(v9x_lift_block.right - v9x_lift_block.left);
    if (pixels != V9X_SHADOW_CURSOR_BLOCK_WIDTH ||
        v9x_lift_block.bottom - v9x_lift_block.top !=
            V9X_SHADOW_CURSOR_BLOCK_HEIGHT) {
        return V9X_FALSE;
    }

    v9x_lift_open = V9X_TRUE;
    v9x_shadow_lift_hal();
    v9x_shadow_note(V9X_SHADOW_EVENT_OVERLAP, 2u, &v9x_lift_block);
    offset = V9X_LEAF_MUL16(v9x_lift_block.top, v9x_shadow_pitch) +
             V9X_LEAF_MUL16(v9x_lift_block.left, bytes);
    for (row = 0u; row < V9X_SHADOW_CURSOR_BLOCK_HEIGHT; ++row) {
        V9xShadowRow(offset, (WORD)(pixels * bytes),
                     (void FAR *)v9x_lift_page_row,
                     V9X_SHADOW_ROW_PAGE_READ);
        V9xShadowRow(offset, (WORD)(pixels * bytes),
                     (void FAR *)v9x_lift_shadow_row,
                     V9X_SHADOW_ROW_SHADOW_READ);
        (void)v9x_shadow_lift_mark(v9x_lift_page_row, v9x_lift_shadow_row,
                                   pixels, bytes, v9x_lift_changed[row]);
        offset += v9x_shadow_pitch;
    }
    return V9X_TRUE;
}

/* The DIB Engine has lifted the pointer, or left it: the program's own
 * pixels back into the shadow. Whether it lifted is the same here, as a
 * pointer it left is still in both. */
static void v9x_shadow_lift_close(void)
{
    WORD bytes = (WORD)(v9x_shadow_bpp / 8u);
    WORD row_bytes = (WORD)(V9X_SHADOW_CURSOR_BLOCK_WIDTH * bytes);
    WORD row;
    DWORD offset = V9X_LEAF_MUL16(v9x_lift_block.top, v9x_shadow_pitch) +
                   V9X_LEAF_MUL16(v9x_lift_block.left, bytes);

    for (row = 0u; row < V9X_SHADOW_CURSOR_BLOCK_HEIGHT; ++row) {
        V9xShadowRow(offset, row_bytes, (void FAR *)v9x_lift_page_row,
                     V9X_SHADOW_ROW_PAGE_READ);
        V9xShadowRow(offset, row_bytes, (void FAR *)v9x_lift_shadow_row,
                     V9X_SHADOW_ROW_SHADOW_READ);
        if (v9x_shadow_lift_keep(v9x_lift_page_row, v9x_lift_shadow_row,
                                 V9X_SHADOW_CURSOR_BLOCK_WIDTH, bytes,
                                 v9x_lift_changed[row]) != V9X_FALSE) {
            V9xShadowRow(offset, row_bytes, (void FAR *)v9x_lift_shadow_row,
                         V9X_SHADOW_ROW_SHADOW_WRITE);
        }
        offset += v9x_shadow_pitch;
    }
    v9x_lift_open = V9X_FALSE;
}

/*
 * Before one of the DIB Engine's cursor calls under a program that holds the
 * screen: lift the pointer on its own, with an empty cursor exclusion, put
 * the program's pixels right and copy the pointer's place out. The call that follows
 * then finds no pointer drawn and saves what is under the new one from the
 * shadow; with one drawn it takes what the two blocks share from its own
 * old save (DIBENG.DLL 4.10, DIB_BeginAccess and DIB_MoveCursorExt).
 * V9X_FALSE when it was not done; the caller then reads back beforehand.
 */
static WORD v9x_shadow_lift_held(void)
{
    v9x_shadow_lifted_slot = V9X_FLIP_CURSOR_PAGES;
    if (v9x_shadow_lift_begin() == V9X_FALSE) {
        return V9X_FALSE;
    }
    ++v9x_shadow_in_cursor;
    V9xDibBeginAccessRect((void FAR *)v9x_driver_pdevice,
                          (WORD)v9x_lift_block.left,
                          (WORD)v9x_lift_block.top,
                          (WORD)(v9x_lift_block.right - 1),
                          (WORD)(v9x_lift_block.bottom - 1),
                          V9X_SHADOW_CURSOR_EXCLUDE);
    V9xDibEndAccessRect((void FAR *)v9x_driver_pdevice,
                        V9X_SHADOW_CURSOR_EXCLUDE);
    --v9x_shadow_in_cursor;
    v9x_shadow_lift_close();
    /* The pointer's own rectangle, not the block: a copy out is widened to
     * whole dwords, and beside the block the shadow is old. */
    v9x_shadow_copy_cursor();
    return V9X_TRUE;
}

/* What the pointer will be drawn over at (x, y), read back: the block the
 * DIB Engine saves. After v9x_shadow_lift_held, so no pointer is in it. */
static void v9x_shadow_fetch_block(short x, short y, short hot_x,
                                   short hot_y, WORD width, WORD height)
{
    struct v9x_shadow_rect rect;
    struct v9x_shadow_rect block;

    v9x_shadow_cursor_rect(x, y, hot_x, hot_y, width, height, &rect);
    v9x_shadow_cursor_block(&rect, v9x_shadow_width, v9x_shadow_height,
                            &block);
    v9x_shadow_note(V9X_SHADOW_EVENT_OVERLAP, 1u, &block);
    v9x_shadow_fetch(&block);
}

/*
 * The pointer is about to be drawn at (x, y) into the page on screen while a
 * paused program's page is there: what it covers goes into the HAL's record,
 * so that the HAL takes it out again once the program has flipped that page
 * away. The pointer calls leave the page alone from then on
 * (v9x_shadow_cursor_rests), and a program that does not repaint it would keep
 * the arrow. From the shadow, where the block has just been put right.
 */
static void v9x_shadow_keep_under(short x, short y, short hot_x, short hot_y,
                                  WORD width, WORD height)
{
    struct v9x_flip_cursor_under FAR *under;
    struct v9x_shadow_rect rect;
    WORD slot = v9x_shadow_lifted_slot;
    WORD bytes = (WORD)(v9x_shadow_bpp / 8u);
    WORD row_bytes;
    WORD row;
    DWORD offset;

    if (v9x_flip_under == 0 || v9x_flip_draws == 0 || v9x_flip_newest == 0 ||
        *v9x_flip_draws == 0ul || width == 0u || height == 0u ||
        (bytes != 1u && bytes != 2u && bytes != 4u)) {
        return;
    }
    if (slot >= V9X_FLIP_CURSOR_PAGES) {
        slot = (WORD)*v9x_flip_newest & 1u;
        if (v9x_flip_under[slot].saved != 0ul) {
            return;
        }
    }
    rect.left = (v9x_s16)(x - hot_x);
    rect.top = (v9x_s16)(y - hot_y);
    rect.right = (v9x_s16)(rect.left + (v9x_s16)V9X_FLIP_CURSOR_SIDE);
    rect.bottom = (v9x_s16)(rect.top + (v9x_s16)V9X_FLIP_CURSOR_SIDE);
    if (rect.left < 0) {
        rect.left = 0;
    }
    if (rect.top < 0) {
        rect.top = 0;
    }
    if (rect.right > (v9x_s16)v9x_shadow_width) {
        rect.right = (v9x_s16)v9x_shadow_width;
    }
    if (rect.bottom > (v9x_s16)v9x_shadow_height) {
        rect.bottom = (v9x_s16)v9x_shadow_height;
    }
    if (rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }

    under = &v9x_flip_under[slot];
    under->offset = (DWORD)v9x_shadow_page << V9X_SHADOW_REDIRECT_PAGE_SHIFT;
    under->pitch = v9x_shadow_pitch;
    under->bytes_per_pixel = bytes;
    under->width = v9x_shadow_width;
    under->height = v9x_shadow_height;
    under->left = rect.left;
    under->top = rect.top;
    under->columns = (DWORD)(WORD)(rect.right - rect.left);
    under->rows = (DWORD)(WORD)(rect.bottom - rect.top);
    row_bytes = (WORD)V9X_LEAF_MUL16(rect.right - rect.left, bytes);
    offset = V9X_LEAF_MUL16(rect.top, v9x_shadow_pitch) +
             V9X_LEAF_MUL16(rect.left, bytes);
    for (row = 0u; row < (WORD)(rect.bottom - rect.top); ++row) {
        V9xShadowRow(offset, row_bytes,
                     (void FAR *)&under->pixels[
                         (WORD)V9X_LEAF_MUL16(row, row_bytes)],
                     V9X_SHADOW_ROW_SHADOW_READ);
        offset += v9x_shadow_pitch;
    }
    under->saved = 1ul;
}

/* Before each of the DIB Engine's pointer calls. */
static WORD v9x_shadow_rests(void)
{
    v9x_shadow_resting = V9X_FALSE;
#ifdef V9X_CONVERT_16BPP
    if (v9x_convert_screen_pitch != 0ul) {
        return V9X_FALSE;
    }
#endif
    if (v9x_flip_draws == 0 || v9x_shadow_hold == 0 ||
        v9x_shadow_front == 0 || v9x_shadow_serial == 0) {
        return V9X_FALSE;
    }
    v9x_shadow_resting = v9x_shadow_cursor_rests(
        &v9x_shadow_rest_state, *v9x_shadow_hold, *v9x_flip_draws,
        *v9x_shadow_front, v9x_shadow_page, *v9x_shadow_serial);
    return v9x_shadow_resting;
}

static void v9x_shadow_copy_cursor(void)
{
    struct v9x_shadow_rect rect;

    if (v9x_shadow_resting != V9X_FALSE) {
        return;
    }

    v9x_shadow_cursor_rect(v9x_cursor_x, v9x_cursor_y,
                           v9x_cursor_hot_x, v9x_cursor_hot_y,
                           v9x_cursor_width, v9x_cursor_height, &rect);
    v9x_shadow_copy_alone(&rect);
}

/* The pointer's current rectangle. */
static void v9x_shadow_cursor_now(struct v9x_shadow_rect *rect)
{
    v9x_shadow_cursor_rect(v9x_cursor_x, v9x_cursor_y,
                           v9x_cursor_hot_x, v9x_cursor_hot_y,
                           v9x_cursor_width, v9x_cursor_height, rect);
}

/* After the DIB Engine moved, set or checked the pointer: when it drew,
 * copy out everything since it last drew, where it lifted the pointer
 * included (M-P2BQPT, 2026-12-12: only the requested rectangles were
 * copied, and every place the pointer had been left drawn while the
 * screen was busy kept an arrow). */
static void v9x_shadow_copy_trail(const struct v9x_shadow_rect *was,
                                  const struct v9x_shadow_rect *now)
{
    struct v9x_shadow_rect copy;

    if (v9x_shadow_trail_moved(&v9x_cursor_trail, was, now,
                               v9x_shadow_screen_busy(), v9x_shadow_width,
                               v9x_shadow_height, &copy) != V9X_FALSE &&
        v9x_shadow_resting == V9X_FALSE) {
        v9x_shadow_note(V9X_SHADOW_EVENT_COPY, 4u, &copy);
        v9x_shadow_copy_alone(&copy);
    }
}

/* Before the DIB Engine runs: the stale part of what the trail's copy will
 * cover read back, as for the cursor's own rectangles, so the copy never
 * puts an engine-written picture's old pixels back over it. Nothing when
 * nothing was deferred: then only was and now are copied.
 *
 * Under a program that holds the screen that is the whole of it, since not
 * all of its writes are marked stale. Not while the screen is busy: nothing
 * is lifted or copied then, and the trail grows with every move. */
static void v9x_shadow_trail_overlap(const struct v9x_shadow_rect *was,
                                     const struct v9x_shadow_rect *now)
{
    struct v9x_shadow_rect span;

    if (v9x_shadow_trail_span(&v9x_cursor_trail, was, now, v9x_shadow_width,
                              v9x_shadow_height, &span) != V9X_FALSE) {
        v9x_shadow_overlap_cursor(&span);
        if (v9x_shadow_screen_busy() == V9X_FALSE) {
            (void)v9x_shadow_fetch_cursor_if_held(&span);
        }
    }
}

static void v9x_shadow_start(WORD width, WORD height, WORD bits_per_pixel,
                             DWORD pitch);

WORD V9X_LEAF_FAR v9x_shadow16_enable(WORD width, WORD height,
                                      WORD bits_per_pixel, DWORD pitch)
{
    WORD selector;
    /* 16 x 16 bits, inline (leaf16.h): a mode's pitch and height. */
    DWORD bytes = V9X_LEAF_MUL16(pitch, height);

    v9x_shadow_on = V9X_FALSE;
#ifdef V9X_CONVERT_16BPP
    v9x_convert_screen_pitch = 0ul;
    if (bytes <= v9x_convert_kept) {
        bytes = v9x_convert_kept;
    } else {
        v9x_convert_kept = 0ul;
    }
#endif
    selector = V9xShadowAlloc(bytes);
    if (selector == 0u) {
        return 0u;
    }
    v9x_shadow_start(width, height, bits_per_pixel, pitch);
    return selector;
}

#ifdef V9X_CONVERT_16BPP
/* Hold a block for `visible` bytes of page, the kept one when it is large
 * enough: a program may still hold pointers into it. With flips != 0 only a
 * block with room for a back buffer will do. 0 when there is none. */
static WORD v9x_convert_take(DWORD visible, WORD flips)
{
    WORD selector = 0u;
    WORD attempt;
    DWORD bytes = v9x_convert_kept;
    DWORD limit;

    v9x_shadow_on = V9X_FALSE;
    if (bytes != 0ul && bytes >= visible) {
        if (flips != 0u &&
            v9x_convert_room_to_flip(visible, bytes) == V9X_FALSE) {
            return 0u;
        }
        selector = V9xShadowAlloc(bytes);
    }
    limit = v9x_convert_block_limit(V9xPhysicalRam(),
                                    V9X_CONVERT_BLOCK_BYTES);
    for (attempt = 0u; selector == 0u; ++attempt) {
        bytes = v9x_convert_block_bytes(visible, limit, attempt);
        if (bytes == 0ul ||
            (flips != 0u &&
             v9x_convert_room_to_flip(visible, bytes) == V9X_FALSE)) {
            v9x_convert_kept = 0ul;
            return 0u;
        }
        selector = V9xShadowAlloc(bytes);
    }
    v9x_convert_kept = bytes;
    return selector;
}

WORD V9X_LEAF_FAR v9x_shadow16_enable_convert(WORD width, WORD height,
                                              DWORD pitch,
                                              DWORD screen_pitch)
{
    WORD selector = v9x_convert_take(V9X_LEAF_MUL16(pitch, height), 0u);

    if (selector != 0u) {
        v9x_convert_screen_pitch = screen_pitch;
        v9x_convert_565_to_888 = V9X_TRUE;
        v9x_shadow_start(width, height, 16u, pitch);
    }
    return selector;
}

WORD V9X_LEAF_FAR v9x_shadow16_enable_copy(WORD width, WORD height,
                                           WORD bits_per_pixel, DWORD pitch,
                                           WORD first_too)
{
    WORD selector;

    if ((v9x_first_bpp == 0u ||
         (v9x_first_width == width && v9x_first_height == height &&
          v9x_first_bpp == bits_per_pixel)) &&
        (first_too == 0u ||
         v9x_convert_in_first_mode(V9xPhysicalRam()) == V9X_FALSE)) {
        return 0u;
    }
    selector = v9x_convert_take(V9X_LEAF_MUL16(pitch, height), 1u);
    if (selector != 0u) {
        v9x_convert_screen_pitch = pitch;
        v9x_convert_565_to_888 = V9X_FALSE;
        v9x_shadow_start(width, height, bits_per_pixel, pitch);
    }
    return selector;
}

WORD V9X_LEAF_FAR v9x_shadow16_convert_bits(void)
{
    return v9x_convert_565_to_888 != V9X_FALSE ? 32u : v9x_shadow_bpp;
}

DWORD V9X_LEAF_FAR v9x_shadow16_convert_linear(void)
{
    if (v9x_shadow_on == V9X_FALSE || v9x_convert_screen_pitch == 0ul) {
        return 0ul;
    }
    return V9xShadowLinear();
}

DWORD V9X_LEAF_FAR v9x_shadow16_convert_bytes(void)
{
    return v9x_convert_kept;
}
#endif

/* The block is held: take the mode's geometry, and clear it and the screen
 * to agree. */
static void v9x_shadow_start(WORD width, WORD height, WORD bits_per_pixel,
                             DWORD pitch)
{
    v9x_shadow_width = width;
    v9x_shadow_height = height;
    v9x_shadow_bpp = bits_per_pixel;
    v9x_shadow_pitch = pitch;
#ifdef V9X_CONVERT_16BPP
    if (v9x_first_bpp == 0u) {
        v9x_first_width = width;
        v9x_first_height = height;
        v9x_first_bpp = bits_per_pixel;
    }
#endif
    v9x_shadow_dirty_clear(&v9x_shadow_pending);
    v9x_shadow_pending.depth = 0u;
    v9x_shadow_drew_held = V9X_FALSE;
    v9x_shadow_in_cursor = 0u;
    v9x_shadow_trail_clear(&v9x_cursor_trail);
    if (v9x_shadow_stale != 0) {
        v9x_shadow_stale->pending = V9X_FALSE;
    }

    /* Black in both, so they agree before the first repaint: whatever the
     * mode set left in the frame buffer is not in the shadow. */
    V9xShadowZero();
    v9x_shadow_on = V9X_TRUE;
    v9x_shadow16_flush_all();
}

void V9X_LEAF_FAR v9x_shadow16_disable(void)
{
    v9x_shadow_on = V9X_FALSE;
#ifdef V9X_CONVERT_16BPP
    v9x_convert_screen_pitch = 0ul;
    v9x_convert_kept = 0ul;
#endif
    V9xShadowFree();
}

WORD V9X_LEAF_FAR v9x_shadow16_active(void)
{
    return v9x_shadow_on;
}

DWORD V9X_LEAF_FAR v9x_shadow16_linear(void)
{
    if (v9x_shadow_on == V9X_FALSE) {
        return 0ul;
    }
#ifdef V9X_CONVERT_16BPP
    /* The frame buffer itself then, not a copy the HAL must keep in step
     * (v9x_shadow16_convert_linear). */
    if (v9x_convert_screen_pitch != 0ul) {
        return 0ul;
    }
#endif
    return V9xShadowLinear();
}

void V9X_LEAF_FAR v9x_shadow16_flush_all(void)
{
    struct v9x_shadow_dirty all;

    if (v9x_shadow_on == V9X_FALSE) {
        return;
    }
    /* A mode restore: the frame buffer lost what it held, stale parts
     * included, so they are not read back. USER repaints the desktop and an
     * application its window. */
    if (v9x_shadow_stale != 0) {
        v9x_shadow_stale->pending = V9X_FALSE;
    }
    v9x_shadow_dirty_clear(&all);
    v9x_shadow_dirty_add_all(&all, v9x_shadow_width, v9x_shadow_height);
    v9x_shadow_note(V9X_SHADOW_EVENT_FLUSH_ALL, 0u, &all.rect);
#ifdef V9X_CONVERT_16BPP
    if (v9x_convert_screen_pitch != 0ul) {
        /* The page that was on screen, which this memory still holds. */
        v9x_convert_out(&all.rect, v9x_convert_front());
        return;
    }
#endif
    v9x_shadow_copy(&all.rect);
}

void V9X_LEAF_FAR v9x_shadow16_attach_stale(
    struct v9x_shadow_dirty FAR *stale, struct v9x_shadow_event FAR *log,
    DWORD FAR *log_count, DWORD FAR *direction_set, DWORD FAR *hold)
{
    if (stale != 0) {
        v9x_shadow_dirty_clear(stale);
    }
    v9x_shadow_stale = stale;
    v9x_shadow_log = log;
    v9x_shadow_log_count = log_count;
    v9x_shadow_direction_set = direction_set;
    v9x_shadow_hold = hold;
}

void V9X_LEAF_FAR v9x_shadow16_attach_flip_cursor(
    struct v9x_flip_cursor FAR *cursor,
    struct v9x_flip_cursor_under FAR *under, DWORD FAR *newest,
    DWORD FAR *draws)
{
    v9x_flip_newest = newest;
    v9x_flip_draws = draws;
    v9x_shadow_rest_clear(&v9x_shadow_rest_state);
    v9x_shadow_resting = V9X_FALSE;
    v9x_flip_cursor = cursor;
    v9x_flip_under = under;
}

void V9X_LEAF_FAR v9x_shadow16_attach_present(DWORD FAR *front,
                                              DWORD FAR *serial,
                                              DWORD mapped)
{
    v9x_shadow_page = 0u;
    v9x_shadow_front = front;
    v9x_shadow_serial = serial;
    v9x_shadow_mapped = mapped;
    v9x_shadow_redirect_clear(&v9x_shadow_redirect_state);
}

/*
 * The flipped-page cursor's serial: odd while the fields below it are
 * being written (velocity9x\flip_cursor.h). Through a volatile pointer, so
 * the two increments stay either side of the writes they bracket.
 */
static void v9x_flip_cursor_bump(void)
{
    volatile v9x_u32 FAR *serial = &v9x_flip_cursor->serial;

    *serial = *serial + 1ul;
}

/* GDI's new shape, or none: kept for the HAL whether or not the shadow is
 * on, since the flipped pages are drawn either way. */
static void v9x_flip_cursor_note_shape(void FAR *shape)
{
    const V9X_CURSOR_SHAPE FAR *cursor = (const V9X_CURSOR_SHAPE FAR *)shape;
    const v9x_u16 FAR *header = (const v9x_u16 FAR *)shape;
    v9x_status status = V9X_STATUS_UNSUPPORTED;
    v9x_u16 word;

    if (v9x_flip_cursor == 0) {
        return;
    }
    v9x_flip_cursor_bump();
    ++v9x_flip_cursor->shapes;
    if (cursor == 0) {
        ++v9x_flip_cursor->nulls;
        v9x_flip_cursor->shown = 0u;
        v9x_flip_cursor_bump();
        return;
    }

    for (word = 0u; word < 6u; ++word) {
        v9x_flip_cursor->header[word] = header[word];
    }
    if (cursor->csHeight > 0 &&
        cursor->csHeight <= V9X_FLIP_CURSOR_ROWS_MAX &&
        cursor->csWidthBytes > 0 &&
        cursor->csWidthBytes <= V9X_FLIP_CURSOR_GDI_ROW_MAX) {
        /* The AND mask then the XOR image follow the header. */
        status = v9x_flip_cursor_take(v9x_flip_cursor, cursor->csHotX,
                                      cursor->csHotY, cursor->csWidth,
                                      cursor->csHeight, cursor->csWidthBytes,
                                      cursor->csPlanes, cursor->csBitsPixel,
                                      (const v9x_u8 FAR *)(cursor + 1));
    }
    if (status != V9X_STATUS_OK) {
        ++v9x_flip_cursor->refused;
        v9x_flip_cursor->shown = 0u;
    }
    v9x_flip_cursor_bump();
}

/* The hot spot's new position, from the mouse interrupt. */
static void v9x_flip_cursor_note_position(WORD x, WORD y)
{
    if (v9x_flip_cursor == 0) {
        return;
    }
    v9x_flip_cursor_bump();
    v9x_flip_cursor->x = (v9x_s16)x;
    v9x_flip_cursor->y = (v9x_s16)y;
    v9x_flip_cursor_bump();
}

/*
 * Where a bracket about to begin may lift the pointer from. Not where it was
 * last moved to: a move that finds the screen busy leaves it drawn at the
 * place before, and the DIB Engine lifts it there without looking at DE_BUSY
 * (DIB_BeginAccess). The trail holds every place since it was drawn.
 */
static void v9x_shadow_lift_rect(struct v9x_shadow_rect *rect)
{
    struct v9x_shadow_rect now;

    v9x_shadow_cursor_now(&now);
    if (v9x_shadow_trail_span(&v9x_cursor_trail, &now, &now,
                              v9x_shadow_width, v9x_shadow_height, rect) ==
        V9X_FALSE) {
        *rect = now;
    }
}

/*
 * Just after the DIB Engine's deBeginAccess, when `lifted`
 * (v9x_shadow_lift_rect) was read back for it (held): copy that rectangle
 * out, so the cursor the DIB Engine has just lifted leaves the frame buffer
 * too.
 *
 * While exclusive mode is held, every later read-back of the cursor's
 * rectangle (at the end of an exclusion, at CheckCursor, at a move) takes
 * the frame buffer for the truth, and the DIB Engine saves what is under
 * the cursor from it. Its lift is in the shadow only until a copy out, so
 * wherever the program's own drawing misses that rectangle the frame
 * buffer still shows the cursor, the read-back takes it for background,
 * and the next move puts it back for good. On the HD 7570 that left a
 * pointer wherever it rested in FS98
 * (docs\issues\2026-12-09-fs98-flip-cursor-trail.md). With the lift copied
 * out now, the frame buffer is without the cursor until the DIB Engine
 * draws it again, as a software cursor on the screen would be. A cursor
 * the DIB Engine did not lift is copied out as it was read back: no
 * change.
 */
static void v9x_shadow_copy_lift_if(WORD held,
                                    const struct v9x_shadow_rect *lifted)
{
    if (held == V9X_FALSE) {
        return;
    }
    v9x_shadow_note(V9X_SHADOW_EVENT_COPY, 3u, lifted);
    v9x_shadow_copy_alone(lifted);
}

/*
 * GDI is about to draw over `rect` while a program holds the screen: read
 * back the stale part of what this nest will copy out (v9x_shadow_held_want,
 * velocity9x\shadow.h). What the nest drew so far goes out first, so the
 * read-back finds it in the frame buffer.
 */
static void v9x_shadow_take_held(const struct v9x_shadow_rect *rect)
{
    struct v9x_shadow_rect want;
    struct v9x_shadow_rect wide;
    struct v9x_shadow_rect fetch;

    if (v9x_shadow_stale == 0 ||
        v9x_shadow_held_want(&v9x_shadow_pending, rect, &want) ==
            V9X_FALSE) {
        return;
    }
    v9x_shadow_widen(&want, &wide);
    if (v9x_shadow_stale_overlap(v9x_shadow_stale, &wide, &fetch) ==
        V9X_FALSE) {
        return;
    }
    if (v9x_shadow_pending.pending != V9X_FALSE) {
        v9x_shadow_copy(&v9x_shadow_pending.rect);
    }
    v9x_shadow_note(V9X_SHADOW_EVENT_TAKE, 1u, &fetch);
    v9x_shadow_fetch(&fetch);
}

/* GDI is about to draw over `rect`: read back what is stale, by the rule
 * for whoever has the screen. v9x_shadow_drew is set already. */
static void v9x_shadow_take(const struct v9x_shadow_rect *rect)
{
    if (v9x_shadow_held_on_front() != V9X_FALSE) {
        v9x_shadow_drew_held = V9X_TRUE;
    }
    if (v9x_shadow_drew_held != V9X_FALSE) {
        v9x_shadow_take_held(rect);
    } else {
        v9x_shadow_take_stale(rect);
    }
}

/* The DIB Engine's cursor entry has returned. Guarded: a mode change inside
 * one starts the count again. */
static void v9x_shadow_cursor_left(void)
{
    if (v9x_shadow_in_cursor != 0u) {
        --v9x_shadow_in_cursor;
    }
}

static WORD v9x_shadow_begin_access(void FAR *device,
                                     WORD left, WORD top,
                                     WORD right, WORD bottom,
                                     WORD flags)
{
    struct v9x_shadow_dirty access;
    struct v9x_shadow_rect cursor;
    struct v9x_shadow_rect lifted;
    WORD held;
    WORD lift;
    WORD result;

    if (v9x_shadow_in_cursor != 0u) {
        return V9xDibBeginAccessRect(device, left, top, right, bottom,
                                     flags);
    }
    if (v9x_shadow_on != V9X_FALSE) {
        v9x_shadow_note_sides(V9X_SHADOW_EVENT_BEGIN, flags, (v9x_s16)left,
                              (v9x_s16)top, (v9x_s16)right, (v9x_s16)bottom);
    }
    if (v9x_shadow_on != V9X_FALSE &&
        (flags & V9X_SHADOW_FB_ACCESS) == 0u) {
        /* A cursor exclusion and nothing else: DirectDraw's around a blit
         * or Lock of the primary (the DDK's deCursorExclude is this entry),
         * or a driver's own engine drawing. The DIB Engine changes only the
         * cursor's pixels in the shadow, so only its rectangle is read back
         * and copied out. Treated as drawing over the whole access, every
         * windowed present read its window back: 5.0 fps in windowed
         * Quake 3 on Carrizo against 18.7 without the shadow. */
        v9x_shadow_cursor_rect(v9x_cursor_x, v9x_cursor_y, v9x_cursor_hot_x,
                               v9x_cursor_hot_y, v9x_cursor_width,
                               v9x_cursor_height, &cursor);
        v9x_shadow_lift_rect(&lifted);
        v9x_shadow_overlap_cursor(&lifted);
        lift = v9x_shadow_lift_begin();
        held = lift != V9X_FALSE ? V9X_TRUE :
                                   v9x_shadow_fetch_cursor_if_held(&lifted);
        v9x_shadow_dirty_add_rect(&v9x_shadow_pending, &cursor,
                                  v9x_shadow_width, v9x_shadow_height);
        ++v9x_shadow_pending.depth;
        result = V9xDibBeginAccessRect(device, left, top, right, bottom,
                                       flags);
        if (lift != V9X_FALSE) {
            v9x_shadow_lift_close();
        }
        v9x_shadow_copy_lift_if(held, &lifted);
        return result;
    }
    if (v9x_shadow_on != V9X_FALSE) {
        /* The outermost drawing bracket while exclusive mode is held: the
         * same rule as the exclusion above, for the same reason. The DIB
         * Engine lifts the cursor here in the shadow only and draws it
         * again later, at CheckCursor, whose read-back would otherwise take
         * the cursor still on the frame buffer for background. On the HD
         * 7570 FS98's tooltips and gauges, drawn through GDI under the
         * pointer, left a whole pointer at every place it rested. Read
         * before v9x_shadow_drew is set, which stops any read-back. */
        v9x_shadow_lift_rect(&lifted);
        lift = v9x_shadow_lift_begin();
        held = lift != V9X_FALSE ? V9X_TRUE :
                                   v9x_shadow_fetch_cursor_if_held(&lifted);
        /* Before the DIB Engine lifts the cursor or reads anything: what an
         * engine left stale under this access comes back first. */
        v9x_shadow_drew = V9X_TRUE;
        v9x_shadow_dirty_clear(&access);
        v9x_shadow_dirty_add_within(&access, (v9x_s16)left, (v9x_s16)top,
                                    (v9x_s16)right, (v9x_s16)bottom,
                                    v9x_shadow_bounded != V9X_FALSE ?
                                        &v9x_shadow_bound : 0,
                                    v9x_shadow_width, v9x_shadow_height);
        if (access.pending != V9X_FALSE) {
            v9x_shadow_take(&access.rect);
        }
        v9x_shadow_dirty_add_within(&v9x_shadow_pending,
                                    (v9x_s16)left, (v9x_s16)top,
                                    (v9x_s16)right, (v9x_s16)bottom,
                                    v9x_shadow_bounded != V9X_FALSE ?
                                        &v9x_shadow_bound : 0,
                                    v9x_shadow_width, v9x_shadow_height);
        ++v9x_shadow_pending.depth;
        result = V9xDibBeginAccessRect(device, left, top, right, bottom,
                                       flags);
        if (lift != V9X_FALSE) {
            v9x_shadow_lift_close();
        }
        v9x_shadow_copy_lift_if(held, &lifted);
        return result;
    }
    return V9xDibBeginAccessRect(device, left, top, right, bottom, flags);
}

static void v9x_shadow_redraw_cursor(void);

static WORD v9x_shadow_end_access(void FAR *device, WORD flags)
{
    WORD result;
    struct v9x_shadow_rect cursor;

    if (v9x_shadow_in_cursor != 0u) {
        return V9xDibEndAccessRect(device, flags);
    }

    /* The end of a cursor exclusion: whatever wrote the screen meanwhile
     * (DirectDraw's blit) left the cursor's rectangle stale, and the DIB
     * Engine is about to save it again from the shadow to put the cursor
     * back, so the stale part comes back first. */
    if (v9x_shadow_on != V9X_FALSE &&
        (flags & V9X_SHADOW_FB_ACCESS) == 0u) {
        v9x_shadow_cursor_rect(v9x_cursor_x, v9x_cursor_y, v9x_cursor_hot_x,
                               v9x_cursor_hot_y, v9x_cursor_width,
                               v9x_cursor_height, &cursor);
        v9x_shadow_overlap_cursor(&cursor);
        v9x_shadow_fetch_cursor_if_held(&cursor);
    }

    /* The DIB Engine first. This only allows the cursor again; what the
     * begin lifted is still lifted in the shadow, and copied below. */
    result = V9xDibEndAccessRect(device, flags);
    if (v9x_shadow_on == V9X_FALSE) {
        return result;
    }

    if (v9x_shadow_pending.depth != 0u) {
        --v9x_shadow_pending.depth;
    }
    v9x_shadow_note(V9X_SHADOW_EVENT_END,
                    (WORD)((flags & 0x007fu) |
                           (v9x_shadow_screen_busy() != V9X_FALSE ?
                                V9X_SHADOW_EVENT_END_BUSY : 0u) |
                           (v9x_shadow_pending.depth << 8)),
                    v9x_shadow_pending.pending != V9X_FALSE ?
                        &v9x_shadow_pending.rect : 0);
    /*
     * Copied at every end, nested or not, and cleared only at the outermost:
     * an inner end must not drop what the outer bracket drew before it, and
     * an end that never sees its begin (a depth that leaked) still copies
     * rather than freezing the screen.
     */
    if (v9x_shadow_pending.pending != V9X_FALSE) {
        /* A union of drawing accesses can span stale pixels no access
         * touched. A nest of cursor exclusions only holds cursor
         * rectangles, already read back above, and one under a program that
         * holds the screen read the union as it grew: `stale` is still
         * marked there, and reading it now would undo the drawing. */
        if (v9x_shadow_drew != V9X_FALSE &&
            v9x_shadow_drew_held == V9X_FALSE) {
            v9x_shadow_take_stale(&v9x_shadow_pending.rect);
        }
        v9x_shadow_note(V9X_SHADOW_EVENT_COPY, v9x_shadow_drew,
                        &v9x_shadow_pending.rect);
        if (v9x_shadow_drew != V9X_FALSE) {
            v9x_shadow_redirect_now();
        }
        v9x_shadow_copy(&v9x_shadow_pending.rect);
        if (v9x_shadow_pending.depth == 0u) {
            v9x_shadow_dirty_clear(&v9x_shadow_pending);
            v9x_shadow_drew = V9X_FALSE;
            v9x_shadow_drew_held = V9X_FALSE;
        }
    } else if (v9x_shadow_pending.depth == 0u) {
        /* The outermost end of a nest that drew nothing on screen: the
         * DIB Engine brackets an empty rectangle (0,0,0,0) around its own
         * SetCursor. Left set, the flag outlived the nest, and the next
         * bracket skipped the read-back and the lift's copy out
         * (v9x_shadow_copy_lift_if): FS98's tooltips on the HD 7570 still
         * left a pointer about every other time
         * (docs\issues\2026-12-09-fs98-flip-cursor-trail.md). */
        v9x_shadow_drew = V9X_FALSE;
        v9x_shadow_drew_held = V9X_FALSE;
    }
    if ((flags & V9X_SHADOW_FB_ACCESS) == 0u &&
        v9x_shadow_pending.depth == 0u) {
        v9x_shadow_redraw_cursor();
    }
    return result;
}

/*
 * Ordinal 8, reached from the Output thunk in dib_thunks.asm with Output's
 * own frame. The DIB Engine brackets an Output call with a rectangle that
 * does not bound it: on the i5-4570 every line cost a copy of the whole
 * screen (2026-11-11). For the styles whose points do bound it, the
 * brackets inside the call are cut to that bound; every other style keeps
 * the DIB Engine's rectangle.
 */
static WORD v9x_shadow_output(void FAR *device, WORD style,
                               WORD count, void FAR *points,
                               void FAR *pen, void FAR *brush,
                               void FAR *draw_mode,
                               void FAR *clip)
{
    WORD result;

    /* GDI calls this for the driver's own device bitmaps too. Only the
     * screen draws into the shadow, so only the screen is bounded or
     * copied; a bitmap's call passes straight through. */
    if (device != (void FAR *)v9x_driver_pdevice) {
        return V9xDibOutputCall(device, style, count, points, pen, brush,
                                draw_mode, clip);
    }

    if (v9x_shadow_on != V9X_FALSE &&
        v9x_shadow_output_bound(style, count, (const v9x_s16 FAR *)points,
                                &v9x_shadow_bound) != V9X_FALSE) {
        v9x_shadow_bounded = V9X_TRUE;
        v9x_shadow_drew = V9X_TRUE;
        v9x_shadow_note(V9X_SHADOW_EVENT_OUTPUT, style, &v9x_shadow_bound);
        /* Its own bound is added to what is pending below without passing
         * through an access, so it is read back here. */
        v9x_shadow_take(&v9x_shadow_bound);
        /* Added here as well as through the brackets inside the call, so a
         * scanline drawn inside a series bracket (which adds nothing, see
         * shadow.h) is copied whether or not it has a bracket of its own. */
        v9x_shadow_dirty_add_rect(&v9x_shadow_pending, &v9x_shadow_bound,
                                  v9x_shadow_width, v9x_shadow_height);
    }
    result = V9xDibOutputCall(device, style, count, points, pen, brush,
                              draw_mode, clip);
    v9x_shadow_bounded = V9X_FALSE;

    /* Outside any bracket, nothing else will copy it: do it now. Inside one,
     * its end does. */
    if (v9x_shadow_on != V9X_FALSE && v9x_shadow_pending.depth == 0u &&
        v9x_shadow_pending.pending != V9X_FALSE) {
        /* Under a held screen `stale` is still marked, as at a nest's end. */
        if (v9x_shadow_drew_held == V9X_FALSE) {
            v9x_shadow_take_stale(&v9x_shadow_pending.rect);
        }
        v9x_shadow_note(V9X_SHADOW_EVENT_COPY, 2u, &v9x_shadow_pending.rect);
        v9x_shadow_redirect_now();
        v9x_shadow_copy(&v9x_shadow_pending.rect);
        v9x_shadow_dirty_clear(&v9x_shadow_pending);
        v9x_shadow_drew = V9X_FALSE;
        v9x_shadow_drew_held = V9X_FALSE;
    }
    return result;
}

/*
 * Before the DIB Engine draws or lifts the cursor: it saves the pixels under
 * the shape from the shadow and puts them back from there, so an engine's
 * stale pixels under the old and new rectangles come back first. Called by
 * the cursor thunks ahead of the DIB Engine, from the mouse interrupt.
 */
static void v9x_shadow_cursor_overlap(short x, short y, short hot_x,
                                      short hot_y, WORD width, WORD height)
{
    struct v9x_shadow_rect rect;

    v9x_shadow_cursor_rect(x, y, hot_x, hot_y, width, height, &rect);
    v9x_shadow_overlap_cursor(&rect);
    v9x_shadow_fetch_cursor_if_held(&rect);
}

static void v9x_shadow_before_set_cursor(void FAR *shape)
{
    const V9X_CURSOR_SHAPE FAR *cursor = (const V9X_CURSOR_SHAPE FAR *)shape;
    struct v9x_shadow_rect was;
    struct v9x_shadow_rect now;

    if (v9x_shadow_on == V9X_FALSE) {
        return;
    }
    v9x_shadow_note_sides(V9X_SHADOW_EVENT_CURSOR, 0u, v9x_cursor_x,
                          v9x_cursor_y,
                          (v9x_s16)(cursor != 0 ? cursor->csWidth : 0),
                          (v9x_s16)(cursor != 0 ? cursor->csHeight : 0));
    if (v9x_shadow_rests() != V9X_FALSE) {
        return;
    }
    if (v9x_shadow_lift_held() != V9X_FALSE) {
        if (cursor != 0 && cursor->csWidth > 0 && cursor->csHeight > 0) {
            v9x_shadow_fetch_block(v9x_cursor_x, v9x_cursor_y,
                                   cursor->csHotX, cursor->csHotY,
                                   (WORD)cursor->csWidth,
                                   (WORD)cursor->csHeight);
            v9x_shadow_keep_under(v9x_cursor_x, v9x_cursor_y,
                                  cursor->csHotX, cursor->csHotY,
                                  (WORD)cursor->csWidth,
                                  (WORD)cursor->csHeight);
        }
        return;
    }
    v9x_shadow_cursor_overlap(v9x_cursor_x, v9x_cursor_y, v9x_cursor_hot_x,
                              v9x_cursor_hot_y, v9x_cursor_width,
                              v9x_cursor_height);
    if (cursor != 0 && cursor->csWidth > 0 && cursor->csHeight > 0) {
        v9x_shadow_cursor_overlap(v9x_cursor_x, v9x_cursor_y,
                                  cursor->csHotX, cursor->csHotY,
                                  (WORD)cursor->csWidth,
                                  (WORD)cursor->csHeight);
    }
    /* SetCursor copies the trail out too (v9x_shadow_set_cursor). */
    v9x_shadow_cursor_now(&was);
    if (cursor != 0 && cursor->csWidth > 0 && cursor->csHeight > 0) {
        v9x_shadow_cursor_rect(v9x_cursor_x, v9x_cursor_y, cursor->csHotX,
                               cursor->csHotY, (WORD)cursor->csWidth,
                               (WORD)cursor->csHeight, &now);
    } else {
        now = was;
    }
    v9x_shadow_trail_overlap(&was, &now);
}

static void v9x_shadow_before_move_cursor(WORD x, WORD y)
{
    struct v9x_shadow_rect was;
    struct v9x_shadow_rect now;

    if (v9x_shadow_on == V9X_FALSE) {
        return;
    }
    v9x_shadow_note_sides(V9X_SHADOW_EVENT_CURSOR, 1u, (v9x_s16)x,
                          (v9x_s16)y, 0, 0);
    if (v9x_shadow_rests() != V9X_FALSE) {
        return;
    }
    if (v9x_shadow_lift_held() != V9X_FALSE) {
        v9x_shadow_fetch_block((short)x, (short)y, v9x_cursor_hot_x,
                               v9x_cursor_hot_y, v9x_cursor_width,
                               v9x_cursor_height);
        v9x_shadow_keep_under((short)x, (short)y, v9x_cursor_hot_x,
                              v9x_cursor_hot_y, v9x_cursor_width,
                              v9x_cursor_height);
        return;
    }
    v9x_shadow_cursor_overlap(v9x_cursor_x, v9x_cursor_y, v9x_cursor_hot_x,
                              v9x_cursor_hot_y, v9x_cursor_width,
                              v9x_cursor_height);
    v9x_shadow_cursor_overlap((short)x, (short)y, v9x_cursor_hot_x,
                              v9x_cursor_hot_y, v9x_cursor_width,
                              v9x_cursor_height);
    v9x_shadow_cursor_now(&was);
    v9x_shadow_cursor_rect((short)x, (short)y, v9x_cursor_hot_x,
                           v9x_cursor_hot_y, v9x_cursor_width,
                           v9x_cursor_height, &now);
    v9x_shadow_trail_overlap(&was, &now);
}

static void v9x_shadow_before_check_cursor(void)
{
    struct v9x_shadow_rect now;

    if (v9x_shadow_on == V9X_FALSE || v9x_shadow_rests() != V9X_FALSE) {
        return;
    }
    if (v9x_shadow_lift_held() != V9X_FALSE) {
        v9x_shadow_keep_under(v9x_cursor_x, v9x_cursor_y, v9x_cursor_hot_x,
                              v9x_cursor_hot_y, v9x_cursor_width,
                              v9x_cursor_height);
        return;
    }
    v9x_shadow_cursor_overlap(v9x_cursor_x, v9x_cursor_y, v9x_cursor_hot_x,
                              v9x_cursor_hot_y, v9x_cursor_width,
                              v9x_cursor_height);
    v9x_shadow_cursor_now(&now);
    v9x_shadow_trail_overlap(&now, &now);
}

static void v9x_shadow_set_cursor(void FAR *shape)
{
    const V9X_CURSOR_SHAPE FAR *cursor = (const V9X_CURSOR_SHAPE FAR *)shape;
    struct v9x_shadow_rect was;
    struct v9x_shadow_rect now;

    if (v9x_shadow_on == V9X_FALSE) {
        return;
    }

    /* Where the old shape was, then where the new one is. */
    v9x_shadow_cursor_now(&was);
    v9x_shadow_copy_cursor();
    if (cursor == 0 || cursor->csWidth <= 0 || cursor->csHeight <= 0) {
        v9x_cursor_width = 0u;
        v9x_cursor_height = 0u;
        v9x_shadow_cursor_now(&now);
        v9x_shadow_copy_trail(&was, &now);
        return;
    }
    v9x_cursor_hot_x = cursor->csHotX;
    v9x_cursor_hot_y = cursor->csHotY;
    v9x_cursor_width = (WORD)cursor->csWidth;
    v9x_cursor_height = (WORD)cursor->csHeight;
    v9x_shadow_copy_cursor();
    v9x_shadow_cursor_now(&now);
    v9x_shadow_copy_trail(&was, &now);
}

static void v9x_shadow_move_cursor(WORD x, WORD y)
{
    struct v9x_shadow_rect was;
    struct v9x_shadow_rect now;

    if (v9x_shadow_on == V9X_FALSE) {
        return;
    }

    v9x_shadow_cursor_now(&was);
    v9x_shadow_copy_cursor();
    v9x_cursor_x = (short)x;
    v9x_cursor_y = (short)y;
    v9x_shadow_copy_cursor();
    v9x_shadow_cursor_now(&now);
    v9x_shadow_copy_trail(&was, &now);
}

/* CheckCursor is where the DIB Engine draws a cursor it had to leave lifted,
 * so the current rectangle is copied whether or not anything changed: two
 * kilobytes or so, a few times a second. The trail adds where it was left
 * drawn while the screen was busy. */
static void v9x_shadow_check_cursor(void)
{
    struct v9x_shadow_rect now;

    if (v9x_shadow_on == V9X_FALSE) {
        return;
    }
    v9x_shadow_copy_cursor();
    v9x_shadow_cursor_now(&now);
    v9x_shadow_copy_trail(&now, &now);
}

/*
 * CheckCursor, at the outermost end of a cursor exclusion.
 *
 * Ending an exclusion does not draw the cursor again: the DIB Engine does
 * that at its next CheckCursor, a few times a second, and there only while
 * the screen is not busy. DirectDraw holds it busy for the whole of each
 * clipped blit to the primary, so a program that copies every frame there
 * lifts the pointer again long before a check gets through: FS98's was on
 * the screen, and in the shadow, 1 % of the time over its 3D view (HD 7570,
 * 2026-12-28, docs\issues\2026-12-09-fs98-flip-cursor-trail.md).
 *
 * The flag is lifted for this one check and put back for DirectDraw, which
 * clears it itself. It guards a frame buffer someone else is writing; that
 * writing is over (the exclusion has ended, and the HAL waited for a blit
 * under the cursor), and the DIB Engine draws here in system memory. A
 * mouse interrupt in between meets the DIB Engine's own lock, as always.
 */
static void v9x_shadow_redraw_cursor(void)
{
    WORD busy;

    if (v9x_driver_pdevice == 0) {
        return;
    }
    busy = v9x_shadow_screen_busy();
    if (busy != V9X_FALSE) {
        v9x_driver_pdevice->deFlags &= (WORD)~V9X_DE_BUSY;
    }
    v9x_shadow_before_check_cursor();
    ++v9x_shadow_in_cursor;
    V9xDibCheckCursorCall((void FAR *)v9x_driver_pdevice);
    v9x_shadow_cursor_left();
    v9x_shadow_check_cursor();
    if (busy != V9X_FALSE) {
        v9x_driver_pdevice->deFlags |= V9X_DE_BUSY;
    }
}

/*
 * The entries the DIB Engine and the mouse interrupt call, around the
 * bodies above.
 *
 * Each saves the flags, clears the direction flag and puts the flags back
 * on the way out. Compiled C assumes the direction flag clear - Watcom
 * copies a structure with MOVSW - and the DIB Engine does not always call
 * with it clear: on M-XP7053 (boot 58, 2026-11-12) a deEndAccess arrived
 * with it set, v9x_shadow_widen's four MOVSWs ran downwards over its own
 * return address, and Quake 3 faulted in V9XDISP.DRV at LEAFCODE 1068h.
 * The copy loops in runtime.asm have always begun with CLD. The flags are
 * restored rather than left clear because the caller set them.
 */
static WORD v9x_shadow_flags_clear_direction(void);
#pragma aux v9x_shadow_flags_clear_direction = \
    "pushf" \
    "pop ax" \
    "cld" \
    value [ax] \
    modify exact [ax];

static void v9x_shadow_flags_restore(WORD flags);
#pragma aux v9x_shadow_flags_restore = \
    "push ax" \
    "popf" \
    parm [ax] \
    modify exact [];

/* The direction flag in the saved flags word. */
#define V9X_SHADOW_FLAGS_DIRECTION 0x0400u

/* Clear the direction flag on entry, and count it when it was set. */
static WORD v9x_shadow_enter(void)
{
    WORD saved = v9x_shadow_flags_clear_direction();

    if ((saved & V9X_SHADOW_FLAGS_DIRECTION) != 0u &&
        v9x_shadow_direction_set != 0) {
        ++*v9x_shadow_direction_set;
    }
    return saved;
}

WORD __loadds FAR PASCAL V9xShadowBeginAccess(void FAR *device,
                                              WORD left, WORD top,
                                              WORD right, WORD bottom,
                                              WORD flags)
{
    WORD saved = v9x_shadow_enter();
    WORD result = v9x_shadow_begin_access(device, left, top, right, bottom,
                                          flags);

    v9x_shadow_flags_restore(saved);
    return result;
}

WORD __loadds FAR PASCAL V9xShadowEndAccess(void FAR *device, WORD flags)
{
    WORD saved = v9x_shadow_enter();
    WORD result = v9x_shadow_end_access(device, flags);

    v9x_shadow_flags_restore(saved);
    return result;
}

WORD __loadds FAR PASCAL V9xShadowOutput(void FAR *device, WORD style,
                                         WORD count, void FAR *points,
                                         void FAR *pen, void FAR *brush,
                                         void FAR *draw_mode,
                                         void FAR *clip)
{
    WORD saved = v9x_shadow_enter();
    WORD result = v9x_shadow_output(device, style, count, points, pen,
                                    brush, draw_mode, clip);

    v9x_shadow_flags_restore(saved);
    return result;
}

#ifdef V9X_DCE_CURSOR
/* dce_cursor16.c. */
extern WORD V9X_LEAF_FAR v9x_pointer_set(const void FAR *shape);
extern void V9X_LEAF_FAR v9x_pointer_move(WORD x, WORD y);
/* Whose the screen is; dce_cursor16.c may not read Windows' structures. */
WORD V9X_LEAF_FAR v9x_pointer_screen(void)
{
    if (v9x_driver_pdevice == 0) {
        return V9X_POINTER_SCREEN_NONE;
    }
    return (v9x_driver_pdevice->deFlags & V9X_DE_BUSY) != 0u
               ? V9X_POINTER_SCREEN_BUSY : V9X_POINTER_SCREEN_OURS;
}

/* The last shape is the display engine's: to everyone else there is none. */
static WORD v9x_shadow_pointer_taken;

void FAR * __loadds FAR PASCAL V9xShadowBeforeSetCursor(void FAR *shape)
{
    WORD saved = v9x_shadow_enter();

    v9x_shadow_pointer_taken = v9x_shadow_on != V9X_FALSE
                                   ? v9x_pointer_set(shape) : 0u;
    if (v9x_shadow_pointer_taken != 0u) {
        shape = 0;
    }
    v9x_shadow_before_set_cursor(shape);
    ++v9x_shadow_in_cursor;
    v9x_shadow_flags_restore(saved);
    return shape;
}
#else
void __loadds FAR PASCAL V9xShadowBeforeSetCursor(void FAR *shape)
{
    WORD saved = v9x_shadow_enter();

    v9x_shadow_before_set_cursor(shape);
    ++v9x_shadow_in_cursor;
    v9x_shadow_flags_restore(saved);
}
#endif

void __loadds FAR PASCAL V9xShadowBeforeMoveCursor(WORD x, WORD y)
{
    WORD saved = v9x_shadow_enter();

#ifdef V9X_DCE_CURSOR
    v9x_pointer_move(x, y);
#endif
    v9x_shadow_before_move_cursor(x, y);
    ++v9x_shadow_in_cursor;
    v9x_shadow_flags_restore(saved);
}

void __loadds FAR PASCAL V9xShadowBeforeCheckCursor(void)
{
    WORD saved = v9x_shadow_enter();

    v9x_shadow_before_check_cursor();
    ++v9x_shadow_in_cursor;
    v9x_shadow_flags_restore(saved);
}

void __loadds FAR PASCAL V9xShadowSetCursor(void FAR *shape)
{
    WORD saved = v9x_shadow_enter();

#ifdef V9X_DCE_CURSOR
    if (v9x_shadow_pointer_taken != 0u) {
        shape = 0;
    }
#endif
    v9x_shadow_cursor_left();
    v9x_shadow_set_cursor(shape);
    v9x_flip_cursor_note_shape(shape);
    v9x_shadow_flags_restore(saved);
}

void __loadds FAR PASCAL V9xShadowMoveCursor(WORD x, WORD y)
{
    WORD saved = v9x_shadow_enter();

    v9x_shadow_cursor_left();
    v9x_shadow_move_cursor(x, y);
    v9x_flip_cursor_note_position(x, y);
    v9x_shadow_flags_restore(saved);
}

void __loadds FAR PASCAL V9xShadowCheckCursor(void)
{
    WORD saved = v9x_shadow_enter();

    v9x_shadow_cursor_left();
    v9x_shadow_check_cursor();
    v9x_shadow_flags_restore(saved);
}
