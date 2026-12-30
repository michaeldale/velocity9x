/*
 * The vbe screen shadow's rectangle arithmetic. Pure; see
 * include\velocity9x\shadow.h for what it is for and why the DIB Engine's
 * rectangle is read as inclusive.
 */
#include "velocity9x/shadow.h"
#include "velocity9x/leaf16.h"

void v9x_shadow_dirty_clear(struct v9x_shadow_dirty *dirty)
{
    dirty->rect.left = 0;
    dirty->rect.top = 0;
    dirty->rect.right = 0;
    dirty->rect.bottom = 0;
    dirty->pending = V9X_FALSE;
}

/* Clip to [0, width) x [0, height) and union into what is pending. */
static void v9x_shadow_union(struct v9x_shadow_dirty *dirty,
                             v9x_s32 left, v9x_s32 top,
                             v9x_s32 right, v9x_s32 bottom,
                             v9x_u16 width, v9x_u16 height)
{
    if (left < 0) {
        left = 0;
    }
    if (top < 0) {
        top = 0;
    }
    if (right > (v9x_s32)width) {
        right = (v9x_s32)width;
    }
    if (bottom > (v9x_s32)height) {
        bottom = (v9x_s32)height;
    }
    if (right <= left || bottom <= top) {
        return;
    }

    if (dirty->pending == V9X_FALSE) {
        dirty->rect.left = (v9x_s16)left;
        dirty->rect.top = (v9x_s16)top;
        dirty->rect.right = (v9x_s16)right;
        dirty->rect.bottom = (v9x_s16)bottom;
        dirty->pending = V9X_TRUE;
        return;
    }

    if (left < (v9x_s32)dirty->rect.left) {
        dirty->rect.left = (v9x_s16)left;
    }
    if (top < (v9x_s32)dirty->rect.top) {
        dirty->rect.top = (v9x_s16)top;
    }
    if (right > (v9x_s32)dirty->rect.right) {
        dirty->rect.right = (v9x_s16)right;
    }
    if (bottom > (v9x_s32)dirty->rect.bottom) {
        dirty->rect.bottom = (v9x_s16)bottom;
    }
}

void v9x_shadow_dirty_add_all(struct v9x_shadow_dirty *dirty,
                              v9x_u16 width, v9x_u16 height)
{
    v9x_shadow_union(dirty, 0, 0, (v9x_s32)width, (v9x_s32)height,
                     width, height);
}

void v9x_shadow_dirty_add(struct v9x_shadow_dirty *dirty,
                          v9x_s16 left, v9x_s16 top,
                          v9x_s16 right, v9x_s16 bottom,
                          v9x_u16 width, v9x_u16 height)
{
    if (right < left || bottom < top) {
        v9x_shadow_dirty_add_all(dirty, width, height);
        return;
    }

    /* Inclusive, so one past each far edge. In 32 bits: 32767 + 1 must not
     * wrap to the far left. */
    v9x_shadow_union(dirty, (v9x_s32)left, (v9x_s32)top,
                     (v9x_s32)right + 1l, (v9x_s32)bottom + 1l,
                     width, height);
}

void v9x_shadow_dirty_add_within(struct v9x_shadow_dirty *dirty,
                                 v9x_s16 left, v9x_s16 top,
                                 v9x_s16 right, v9x_s16 bottom,
                                 const struct v9x_shadow_rect *bound,
                                 v9x_u16 width, v9x_u16 height)
{
    v9x_s32 l;
    v9x_s32 t;
    v9x_s32 r;
    v9x_s32 b;

    if (bound == 0) {
        v9x_shadow_dirty_add(dirty, left, top, right, bottom, width, height);
        return;
    }
    if (right < left || bottom < top) {
        v9x_shadow_dirty_add_rect(dirty, bound, width, height);
        return;
    }

    l = (v9x_s32)left;
    t = (v9x_s32)top;
    r = (v9x_s32)right + 1l;
    b = (v9x_s32)bottom + 1l;
    if (l < (v9x_s32)bound->left) {
        l = (v9x_s32)bound->left;
    }
    if (t < (v9x_s32)bound->top) {
        t = (v9x_s32)bound->top;
    }
    if (r > (v9x_s32)bound->right) {
        r = (v9x_s32)bound->right;
    }
    if (b > (v9x_s32)bound->bottom) {
        b = (v9x_s32)bound->bottom;
    }
    v9x_shadow_union(dirty, l, t, r, b, width, height);
}

v9x_u16 v9x_shadow_output_bound(v9x_u16 style, v9x_u16 count,
                                const v9x_s16 *points,
                                struct v9x_shadow_rect *bound)
{
    v9x_s32 left;
    v9x_s32 top;
    v9x_s32 right;
    v9x_s32 bottom;
    v9x_u16 index;

    if (style == V9X_SHADOW_OS_BEGINNSCAN || style == V9X_SHADOW_OS_ENDNSCAN) {
        bound->left = 0;
        bound->top = 0;
        bound->right = 0;
        bound->bottom = 0;
        return V9X_TRUE;
    }
    if (points == 0) {
        return V9X_FALSE;
    }

    if (style == V9X_SHADOW_OS_POLYLINE && count != 0u) {
        left = right = (v9x_s32)points[0];
        top = bottom = (v9x_s32)points[1];
        for (index = 1u; index < count; ++index) {
            v9x_s32 x = (v9x_s32)points[2u * index];
            v9x_s32 y = (v9x_s32)points[2u * index + 1u];

            if (x < left) {
                left = x;
            }
            if (x > right) {
                right = x;
            }
            if (y < top) {
                top = y;
            }
            if (y > bottom) {
                bottom = y;
            }
        }
    } else if (style == V9X_SHADOW_OS_SCANLINES && count >= 2u) {
        top = bottom = (v9x_s32)points[1];
        left = (v9x_s32)points[2];
        right = (v9x_s32)points[3];
        for (index = 1u; index < count; ++index) {
            v9x_s32 x0 = (v9x_s32)points[2u * index];
            v9x_s32 x1 = (v9x_s32)points[2u * index + 1u];

            if (x0 < left) {
                left = x0;
            }
            if (x1 < left) {
                left = x1;
            }
            if (x0 > right) {
                right = x0;
            }
            if (x1 > right) {
                right = x1;
            }
        }
    } else if (style == V9X_SHADOW_OS_POLYSCANLINE && count != 0u) {
        const v9x_s16 *scan = points;
        v9x_u16 record;

        left = 32767l;
        right = -32768l;
        top = 32767l;
        bottom = -32768l;
        for (record = 0u; record < count; ++record) {
            v9x_u16 xs = (v9x_u16)scan[0];

            if (xs == 0u || (xs & 1u) != 0u) {
                return V9X_FALSE;
            }
            if ((v9x_s32)scan[1] < top) {
                top = (v9x_s32)scan[1];
            }
            /* Exclusive here; one row less, as the inclusive edge below
             * adds it back. */
            if ((v9x_s32)scan[2] - 1l > bottom) {
                bottom = (v9x_s32)scan[2] - 1l;
            }
            for (index = 0u; index < xs; ++index) {
                v9x_s32 x = (v9x_s32)scan[3u + index];

                if (x < left) {
                    left = x;
                }
                if (x > right) {
                    right = x;
                }
            }
            scan += 4u + xs;
        }
        if (right < left || bottom < top) {
            return V9X_FALSE;
        }
    } else {
        return V9X_FALSE;
    }

    /* Inclusive, as the access rectangle is read: one past each far edge,
     * saturated rather than wrapped. */
    right += 1l;
    bottom += 1l;
    if (right > 32767l) {
        right = 32767l;
    }
    if (bottom > 32767l) {
        bottom = 32767l;
    }
    bound->left = (v9x_s16)left;
    bound->top = (v9x_s16)top;
    bound->right = (v9x_s16)right;
    bound->bottom = (v9x_s16)bottom;
    return V9X_TRUE;
}

void v9x_shadow_dirty_add_rect(struct v9x_shadow_dirty *dirty,
                               const struct v9x_shadow_rect *rect,
                               v9x_u16 width, v9x_u16 height)
{
    v9x_shadow_union(dirty, (v9x_s32)rect->left, (v9x_s32)rect->top,
                     (v9x_s32)rect->right, (v9x_s32)rect->bottom,
                     width, height);
}

void v9x_shadow_cursor_rect(v9x_s16 x, v9x_s16 y,
                            v9x_s16 hot_x, v9x_s16 hot_y,
                            v9x_u16 shape_width, v9x_u16 shape_height,
                            struct v9x_shadow_rect *rect)
{
    v9x_s32 left = (v9x_s32)x - (v9x_s32)hot_x;
    v9x_s32 top = (v9x_s32)y - (v9x_s32)hot_y;
    v9x_s32 right = left + (v9x_s32)shape_width;
    v9x_s32 bottom = top + (v9x_s32)shape_height;

    if (shape_width == 0u || shape_height == 0u) {
        rect->left = 0;
        rect->top = 0;
        rect->right = 0;
        rect->bottom = 0;
        return;
    }

    /* Saturate rather than wrap: the result is clipped to the screen later,
     * and a wrapped edge would clip to the wrong side. */
    if (left < -32768l) {
        left = -32768l;
    }
    if (top < -32768l) {
        top = -32768l;
    }
    if (right > 32767l) {
        right = 32767l;
    }
    if (bottom > 32767l) {
        bottom = 32767l;
    }
    rect->left = (v9x_s16)left;
    rect->top = (v9x_s16)top;
    rect->right = (v9x_s16)right;
    rect->bottom = (v9x_s16)bottom;
}

/* One axis of v9x_shadow_cursor_block: `before` pixels ahead of `first`,
 * `size` long at least, slid inside 0 to `limit`. */
static void v9x_shadow_cursor_block_axis(v9x_s16 first, v9x_s16 last,
                                         v9x_s16 before, v9x_s16 size,
                                         v9x_u16 limit, v9x_s16 *start,
                                         v9x_s16 *end)
{
    v9x_s32 from = (v9x_s32)first - (v9x_s32)before;
    v9x_s32 to = (v9x_s32)last + (v9x_s32)before;

    if (from > (v9x_s32)limit - (v9x_s32)size) {
        from = (v9x_s32)limit - (v9x_s32)size;
    }
    if (from < 0l) {
        from = 0l;
    }
    if (to < from + (v9x_s32)size) {
        to = from + (v9x_s32)size;
    }
    if (to > (v9x_s32)limit) {
        to = (v9x_s32)limit;
    }
    *start = (v9x_s16)from;
    *end = (v9x_s16)to;
}

void v9x_shadow_cursor_block(const struct v9x_shadow_rect *rect,
                             v9x_u16 width, v9x_u16 height,
                             struct v9x_shadow_rect *block)
{
    if (rect->right <= rect->left || rect->bottom <= rect->top) {
        block->left = 0;
        block->top = 0;
        block->right = 0;
        block->bottom = 0;
        return;
    }
    v9x_shadow_cursor_block_axis(rect->left, rect->right,
                                 V9X_SHADOW_CURSOR_BLOCK_LEFT,
                                 V9X_SHADOW_CURSOR_BLOCK_WIDTH, width,
                                 &block->left, &block->right);
    v9x_shadow_cursor_block_axis(rect->top, rect->bottom,
                                 V9X_SHADOW_CURSOR_BLOCK_TOP,
                                 V9X_SHADOW_CURSOR_BLOCK_HEIGHT, height,
                                 &block->top, &block->bottom);
}

v9x_u16 v9x_shadow_lift_mark(const v9x_u8 *page, const v9x_u8 *shadow,
                             v9x_u16 pixels, v9x_u16 bytes_per_pixel,
                             v9x_u8 *changed)
{
    v9x_u16 index;
    v9x_u16 pixel;
    v9x_u16 at = 0u;
    v9x_u16 any = V9X_FALSE;

    for (index = 0u; index < V9X_SHADOW_LIFT_MARK_BYTES; ++index) {
        changed[index] = 0u;
    }
    for (pixel = 0u; pixel < pixels; ++pixel) {
        for (index = 0u; index < bytes_per_pixel; ++index) {
            if (page[at + index] != shadow[at + index]) {
                changed[pixel >> 3] = (v9x_u8)(changed[pixel >> 3] |
                                               (1u << (pixel & 7u)));
                any = V9X_TRUE;
                break;
            }
        }
        at = (v9x_u16)(at + bytes_per_pixel);
    }
    return any;
}

v9x_u16 v9x_shadow_lift_keep(const v9x_u8 *page, v9x_u8 *shadow,
                             v9x_u16 pixels, v9x_u16 bytes_per_pixel,
                             const v9x_u8 *changed)
{
    v9x_u16 index;
    v9x_u16 pixel;
    v9x_u16 at = 0u;
    v9x_u16 any = V9X_FALSE;

    for (pixel = 0u; pixel < pixels; ++pixel) {
        if ((changed[pixel >> 3] & (1u << (pixel & 7u))) != 0u) {
            for (index = 0u; index < bytes_per_pixel; ++index) {
                shadow[at + index] = page[at + index];
            }
            any = V9X_TRUE;
        }
        at = (v9x_u16)(at + bytes_per_pixel);
    }
    return any;
}

v9x_u16 v9x_shadow_span(const struct v9x_shadow_rect *rect,
                        v9x_u16 bits_per_pixel, v9x_u32 pitch,
                        struct v9x_shadow_span *span)
{
    v9x_u32 bytes_per_pixel;
    v9x_u32 start;
    v9x_u32 end;

    if (bits_per_pixel != 8u && bits_per_pixel != 16u &&
        bits_per_pixel != 24u && bits_per_pixel != 32u) {
        return V9X_FALSE;
    }
    if (rect->left < 0 || rect->top < 0 ||
        rect->right <= rect->left || rect->bottom <= rect->top) {
        return V9X_FALSE;
    }
    /* The multiplies below are 16 x 16 bits (leaf16.h: this file can sit in
     * LEAFCODE, away from the runtime's 32-bit multiply). Coordinates are
     * 16-bit already; a pitch is far below this limit on every mode. */
    if (pitch > 0xfffful) {
        return V9X_FALSE;
    }

    bytes_per_pixel = (v9x_u32)bits_per_pixel / 8ul;
    start = V9X_LEAF_MUL16(rect->left, bytes_per_pixel);
    end = V9X_LEAF_MUL16(rect->right, bytes_per_pixel);
    start &= ~(v9x_u32)(V9X_SHADOW_ALIGN_BYTES - 1u);
    end = (end + (V9X_SHADOW_ALIGN_BYTES - 1u)) &
          ~(v9x_u32)(V9X_SHADOW_ALIGN_BYTES - 1u);
    if (end > pitch) {
        end = pitch;
    }
    if (end <= start) {
        return V9X_FALSE;
    }

    span->offset = V9X_LEAF_MUL16(rect->top, pitch) + start;
    span->row_bytes = (v9x_u16)(end - start);
    span->rows = (v9x_u16)(rect->bottom - rect->top);
    return V9X_TRUE;
}

/* The overlap of a held stale rectangle and an access, in out; V9X_TRUE
 * when it is not empty. */
static v9x_u16 v9x_shadow_overlap(const struct v9x_shadow_rect *held,
                                  const struct v9x_shadow_rect *access,
                                  struct v9x_shadow_rect *out)
{
    out->left = held->left > access->left ? held->left : access->left;
    out->top = held->top > access->top ? held->top : access->top;
    out->right = held->right < access->right ? held->right : access->right;
    out->bottom = held->bottom < access->bottom ? held->bottom :
                                                  access->bottom;
    return out->right > out->left && out->bottom > out->top;
}

v9x_u16 v9x_shadow_stale_take(struct v9x_shadow_dirty *stale,
                              const struct v9x_shadow_rect *access,
                              struct v9x_shadow_rect *fetch)
{
    struct v9x_shadow_rect held;
    struct v9x_shadow_rect overlap;

    if (stale->pending == V9X_FALSE) {
        return V9X_FALSE;
    }
    /* Read once: the HAL may widen it from another thread meanwhile. */
    held = stale->rect;
    if (v9x_shadow_overlap(&held, access, &overlap) == V9X_FALSE) {
        return V9X_FALSE;
    }
    stale->pending = V9X_FALSE;
    *fetch = held;
    return V9X_TRUE;
}

v9x_u16 v9x_shadow_stale_overlap(const struct v9x_shadow_dirty *stale,
                                 const struct v9x_shadow_rect *access,
                                 struct v9x_shadow_rect *fetch)
{
    struct v9x_shadow_rect held;

    if (stale->pending == V9X_FALSE) {
        return V9X_FALSE;
    }
    held = stale->rect;
    return v9x_shadow_overlap(&held, access, fetch);
}

void v9x_shadow_trail_clear(struct v9x_shadow_trail *trail)
{
    v9x_shadow_dirty_clear(&trail->since_drawn);
    trail->deferred = V9X_FALSE;
}

v9x_u16 v9x_shadow_trail_moved(struct v9x_shadow_trail *trail,
                               const struct v9x_shadow_rect *was,
                               const struct v9x_shadow_rect *now,
                               v9x_u16 busy, v9x_u16 width, v9x_u16 height,
                               struct v9x_shadow_rect *copy)
{
    v9x_u16 pending;

    /* Every rectangle since the last draw: the pointer is still drawn at
     * the first of them while the screen is busy. */
    v9x_shadow_dirty_add_rect(&trail->since_drawn, was, width, height);
    v9x_shadow_dirty_add_rect(&trail->since_drawn, now, width, height);
    if (busy != V9X_FALSE) {
        trail->deferred = V9X_TRUE;
        return V9X_FALSE;
    }

    /* Free: the DIB Engine lifts it wherever it was and draws it at now.
     * After a deferral the copy covers both; without one, was and now are
     * all there is and the caller copies them. The trail restarts from
     * now. */
    *copy = trail->since_drawn.rect;
    pending = trail->deferred != V9X_FALSE ? trail->since_drawn.pending
                                           : V9X_FALSE;
    v9x_shadow_dirty_clear(&trail->since_drawn);
    v9x_shadow_dirty_add_rect(&trail->since_drawn, now, width, height);
    trail->deferred = V9X_FALSE;
    return pending;
}

v9x_u16 v9x_shadow_trail_span(const struct v9x_shadow_trail *trail,
                              const struct v9x_shadow_rect *was,
                              const struct v9x_shadow_rect *now,
                              v9x_u16 width, v9x_u16 height,
                              struct v9x_shadow_rect *span)
{
    struct v9x_shadow_dirty all = trail->since_drawn;

    if (trail->deferred == V9X_FALSE) {
        return V9X_FALSE;
    }
    v9x_shadow_dirty_add_rect(&all, was, width, height);
    v9x_shadow_dirty_add_rect(&all, now, width, height);
    *span = all.rect;
    return all.pending;
}

v9x_u16 v9x_shadow_trail_checked(struct v9x_shadow_trail *trail,
                                 const struct v9x_shadow_rect *now,
                                 v9x_u16 busy, v9x_u16 width, v9x_u16 height,
                                 struct v9x_shadow_rect *copy)
{
    return v9x_shadow_trail_moved(trail, now, now, busy, width, height,
                                  copy);
}

void v9x_shadow_redirect_clear(struct v9x_shadow_redirect *redirect)
{
    redirect->serial_seen = 0ul;
    redirect->quiet_draws = 0u;
    redirect->page = 0u;
}

v9x_u16 v9x_shadow_redirect_draw(struct v9x_shadow_redirect *redirect,
                                 v9x_u32 hold, v9x_u32 front,
                                 v9x_u32 serial, v9x_u32 limit)
{
    /* GDI's own page on screen, or a page this cannot reach: nothing to
     * do, and a later hold counts its draws from zero. */
    if (hold == 0ul || front == 0ul ||
        (front & ((1ul << V9X_SHADOW_REDIRECT_PAGE_SHIFT) - 1ul)) != 0ul ||
        front >= V9X_SHADOW_REDIRECT_PAGE_LIMIT || front >= limit) {
        redirect->serial_seen = serial;
        redirect->quiet_draws = 0u;
        redirect->page = 0u;
        return 0u;
    }

    /* A flip since the last draw: the program is presenting. */
    if (serial != redirect->serial_seen) {
        redirect->serial_seen = serial;
        redirect->quiet_draws = 0u;
        redirect->page = 0u;
        return 0u;
    }

    if (redirect->quiet_draws < V9X_SHADOW_REDIRECT_DRAWS) {
        ++redirect->quiet_draws;
    }
    if (redirect->quiet_draws >= V9X_SHADOW_REDIRECT_DRAWS) {
        redirect->page = (v9x_u16)(front >> V9X_SHADOW_REDIRECT_PAGE_SHIFT);
    }
    return redirect->page;
}

void v9x_shadow_rest_clear(struct v9x_shadow_rest *rest)
{
    rest->serial_seen = 0ul;
    rest->quiet_calls = 0u;
}

v9x_u16 v9x_shadow_cursor_rests(struct v9x_shadow_rest *rest, v9x_u32 hold,
                                v9x_u32 draws, v9x_u32 front, v9x_u16 page,
                                v9x_u32 serial)
{
    if (serial != rest->serial_seen || hold == 0ul || draws == 0ul) {
        rest->serial_seen = serial;
        rest->quiet_calls = 0u;
    }
    if (hold == 0ul || draws == 0ul) {
        return V9X_FALSE;
    }
    if (((v9x_u32)page << V9X_SHADOW_REDIRECT_PAGE_SHIFT) != front) {
        return V9X_TRUE;
    }
    if (rest->quiet_calls >= V9X_SHADOW_REST_CALLS) {
        return V9X_FALSE;
    }
    ++rest->quiet_calls;
    return V9X_TRUE;
}

v9x_u16 v9x_shadow_blit_settles(v9x_u32 hold, v9x_u32 front,
                                v9x_u32 destination, v9x_u32 visible,
                                v9x_u16 cursor_shown)
{
    /* Off-screen memory: GDI reads none of it. */
    if (destination >= visible) {
        return V9X_FALSE;
    }

    /* GDI has the screen. */
    if (hold == 0ul) {
        return V9X_TRUE;
    }

    /* A program has it: only the cursor over GDI's own page. */
    return front == 0ul && cursor_shown != 0u ? V9X_TRUE : V9X_FALSE;
}

v9x_u16 v9x_shadow_held_want(const struct v9x_shadow_dirty *pending,
                             const struct v9x_shadow_rect *access,
                             struct v9x_shadow_rect *want)
{
    if (access->right <= access->left || access->bottom <= access->top) {
        return V9X_FALSE;
    }
    *want = *access;
    if (pending->pending == V9X_FALSE) {
        return V9X_TRUE;
    }

    /* Inside what this nest has read back already. */
    if (access->left >= pending->rect.left &&
        access->top >= pending->rect.top &&
        access->right <= pending->rect.right &&
        access->bottom <= pending->rect.bottom) {
        return V9X_FALSE;
    }

    if (pending->rect.left < want->left) {
        want->left = pending->rect.left;
    }
    if (pending->rect.top < want->top) {
        want->top = pending->rect.top;
    }
    if (pending->rect.right > want->right) {
        want->right = pending->rect.right;
    }
    if (pending->rect.bottom > want->bottom) {
        want->bottom = pending->rect.bottom;
    }
    return V9X_TRUE;
}
