/*
 * The software renderer's draws queued for several processors; see
 * d3d_soft_queue.h.
 */
#include "d3d_soft_queue.h"

#define V9X_SOFT_QUEUE_TRIANGLE_MASK (V9X_SOFT_QUEUE_TRIANGLES - 1ul)
#define V9X_SOFT_QUEUE_STATE_MASK (V9X_SOFT_QUEUE_STATES - 1ul)

int v9x_soft_queue_init(V9X_SOFT_QUEUE *queue, v9x_u32 cores)
{
    v9x_u32 index;

    if (queue == 0 || cores == 0ul || cores > V9X_SOFT_QUEUE_CORES) {
        return 0;
    }
    queue->ready = 0ul;
    queue->cores = cores;
    queue->states = 0ul;
    queue->written_count = 0ul;
    queue->read_count = 0ul;
    for (index = 0ul; index < V9X_SOFT_QUEUE_CORES; ++index) {
        queue->part[index].drawn = 0ul;
    }
    return 1;
}

/* The most triangles any processor still has to draw. */
static v9x_u32 v9x_soft_queue_behind(const V9X_SOFT_QUEUE *queue)
{
    v9x_u32 most = 0ul;
    v9x_u32 core;

    for (core = 0ul; core < queue->cores; ++core) {
        v9x_u32 behind = queue->ready - queue->part[core].drawn;

        if (behind > most) {
            most = behind;
        }
    }
    return most;
}

int v9x_soft_queue_empty(const V9X_SOFT_QUEUE *queue)
{
    return v9x_soft_queue_behind(queue) == 0ul;
}

/* ---- what may be queued together ---- */

static void v9x_soft_queue_range(V9X_SOFT_QUEUE_RANGE *range,
                                 const void *pixels, v9x_u32 pitch,
                                 v9x_u32 rows)
{
    range->start = (const v9x_u8 *)pixels;
    range->end = range->start + pitch * rows;
    range->pitch = pitch;
}

static int v9x_soft_queue_overlaps(const V9X_SOFT_QUEUE_RANGE *a,
                                   const V9X_SOFT_QUEUE_RANGE *b)
{
    return a->start < b->end && b->start < a->end;
}

/* The same rows at the same addresses. Then a cell is in the same band for
 * both draws, one processor owns it, and that one keeps their order. */
static int v9x_soft_queue_same_rows(const V9X_SOFT_QUEUE_RANGE *a,
                                    const V9X_SOFT_QUEUE_RANGE *b)
{
    return a->start == b->start && a->pitch == b->pitch;
}

/* Every level of a texture, one range each: they need not be neighbours. */
static v9x_u32 v9x_soft_queue_texture_ranges(
    const V9X_D3D_RASTER_TEXTURE *texture, V9X_SOFT_QUEUE_RANGE *ranges)
{
    v9x_u32 level;

    if (texture == 0) {
        return 0ul;
    }
    v9x_soft_queue_range(&ranges[0], texture->pixels, texture->pitch,
                         texture->height);
    for (level = 0ul; level < texture->mip_count; ++level) {
        v9x_soft_queue_range(&ranges[level + 1ul],
                             texture->mips[level].pixels,
                             texture->mips[level].pitch,
                             texture->mips[level].height);
    }
    return texture->mip_count + 1ul;
}

/* Whether a surface may be written while the queue runs. */
static int v9x_soft_queue_write_fits(const V9X_SOFT_QUEUE *queue,
                                     const V9X_SOFT_QUEUE_RANGE *range)
{
    v9x_u32 index;

    for (index = 0ul; index < queue->read_count; ++index) {
        if (v9x_soft_queue_overlaps(&queue->read[index], range)) {
            return 0;
        }
    }
    for (index = 0ul; index < queue->written_count; ++index) {
        if (v9x_soft_queue_overlaps(&queue->written[index], range) &&
            !v9x_soft_queue_same_rows(&queue->written[index], range)) {
            return 0;
        }
    }
    return 1;
}

/* Adds a range to a list that has room, or widens the one already there. */
static void v9x_soft_queue_remember(V9X_SOFT_QUEUE_RANGE *list,
                                    v9x_u32 *count,
                                    const V9X_SOFT_QUEUE_RANGE *range)
{
    v9x_u32 index;

    for (index = 0ul; index < *count; ++index) {
        if (v9x_soft_queue_same_rows(&list[index], range)) {
            if (range->end > list[index].end) {
                list[index].end = range->end;
            }
            return;
        }
    }
    list[*count] = *range;
    ++*count;
}

static int v9x_soft_queue_valid(const V9X_SOFT_QUEUE_DRAW *draw)
{
    if (!v9x_d3d_raster_target_valid(draw->target)) {
        return 0;
    }
    if (draw->depth != 0 &&
        !v9x_d3d_raster_depth_valid(draw->depth, draw->target)) {
        return 0;
    }
    if (draw->texture != 0 && !v9x_d3d_raster_texture_valid(draw->texture)) {
        return 0;
    }
    if (draw->texture1 != 0 &&
        (draw->texture == 0 ||
         !v9x_d3d_raster_texture_valid(draw->texture1))) {
        return 0;
    }
    if (draw->alpha != 0 && !v9x_d3d_raster_alpha_valid(draw->alpha)) {
        return 0;
    }
    if (draw->alpha_test != 0 &&
        !v9x_d3d_raster_alpha_test_valid(draw->alpha_test)) {
        return 0;
    }
    return draw->fog == 0 || v9x_d3d_raster_fog_valid(draw->fog);
}

static const V9X_D3D_RASTER_TEXTURE *v9x_soft_queue_keep_texture(
    const V9X_D3D_RASTER_TEXTURE *from, V9X_D3D_RASTER_TEXTURE *to,
    V9X_D3D_RASTER_LEVEL *mips)
{
    v9x_u32 level;

    if (from == 0) {
        return 0;
    }
    *to = *from;
    for (level = 0ul; level < from->mip_count; ++level) {
        mips[level] = from->mips[level];
    }
    if (from->mip_count != 0ul) {
        to->mips = mips;
    }
    return to;
}

static void v9x_soft_queue_keep(V9X_SOFT_QUEUE_STATE *state,
                                const V9X_SOFT_QUEUE_DRAW *draw)
{
    state->target = *draw->target;
    state->use.target = &state->target;
    state->use.depth = 0;
    if (draw->depth != 0) {
        state->depth = *draw->depth;
        state->use.depth = &state->depth;
    }
    state->use.texture = v9x_soft_queue_keep_texture(
        draw->texture, &state->texture, state->mips);
    state->use.texture1 = v9x_soft_queue_keep_texture(
        draw->texture1, &state->texture1, state->mips1);
    state->use.alpha = 0;
    if (draw->alpha != 0) {
        state->alpha = *draw->alpha;
        state->use.alpha = &state->alpha;
    }
    state->use.alpha_test = 0;
    if (draw->alpha_test != 0) {
        state->alpha_test = *draw->alpha_test;
        state->use.alpha_test = &state->alpha_test;
    }
    state->use.fog = 0;
    if (draw->fog != 0) {
        state->fog = *draw->fog;
        state->use.fog = &state->fog;
    }
}

v9x_u32 v9x_soft_queue_admit(V9X_SOFT_QUEUE *queue,
                             const V9X_SOFT_QUEUE_DRAW *draw)
{
    V9X_SOFT_QUEUE_RANGE reads[2ul * (V9X_D3D_RASTER_MIPS_MAX + 1ul)];
    V9X_SOFT_QUEUE_RANGE writes[2];
    V9X_SOFT_QUEUE_STATE *state;
    v9x_u32 read_count;
    v9x_u32 write_count = 1ul;
    v9x_u32 behind;
    v9x_u32 index;
    v9x_u32 other;

    if (!v9x_soft_queue_valid(draw)) {
        return V9X_SOFT_QUEUE_REFUSED;
    }
    v9x_soft_queue_range(&writes[0], draw->target->pixels,
                         draw->target->pitch, draw->target->height);
    if (draw->depth != 0) {
        v9x_soft_queue_range(&writes[1], draw->depth->pixels,
                             draw->depth->pitch, draw->target->height);
        write_count = 2ul;
        if (v9x_soft_queue_overlaps(&writes[0], &writes[1]) &&
            !v9x_soft_queue_same_rows(&writes[0], &writes[1])) {
            return V9X_SOFT_QUEUE_ALONE;
        }
    }
    read_count = v9x_soft_queue_texture_ranges(draw->texture, reads);
    read_count += v9x_soft_queue_texture_ranges(draw->texture1,
                                                &reads[read_count]);
    for (index = 0ul; index < read_count; ++index) {
        for (other = 0ul; other < write_count; ++other) {
            if (v9x_soft_queue_overlaps(&reads[index], &writes[other])) {
                return V9X_SOFT_QUEUE_ALONE;
            }
        }
    }

    behind = v9x_soft_queue_behind(queue);
    if (behind == 0ul) {
        /* Nothing is using any of it. */
        queue->written_count = 0ul;
        queue->read_count = 0ul;
    } else {
        for (index = 0ul; index < write_count; ++index) {
            if (!v9x_soft_queue_write_fits(queue, &writes[index])) {
                return V9X_SOFT_QUEUE_CONFLICT;
            }
        }
        for (index = 0ul; index < read_count; ++index) {
            for (other = 0ul; other < queue->written_count; ++other) {
                if (v9x_soft_queue_overlaps(&reads[index],
                                            &queue->written[other])) {
                    return V9X_SOFT_QUEUE_CONFLICT;
                }
            }
        }
        /* Counted as if none were known already: finishing the queue a
         * little early is cheap, and this cannot run past the lists. */
        if (queue->written_count + write_count > V9X_SOFT_QUEUE_WRITTEN ||
            queue->read_count + read_count > V9X_SOFT_QUEUE_READ) {
            return V9X_SOFT_QUEUE_CONFLICT;
        }
    }

    state = &queue->state[queue->states & V9X_SOFT_QUEUE_STATE_MASK];
    /* The slot's last user was STATES draws ago. Its triangles are drawn
     * when nobody is further behind than those handed over since. */
    if (queue->states >= V9X_SOFT_QUEUE_STATES &&
        behind > queue->ready - state->end) {
        return V9X_SOFT_QUEUE_FULL;
    }
    for (index = 0ul; index < write_count; ++index) {
        v9x_soft_queue_remember(queue->written, &queue->written_count,
                                &writes[index]);
    }
    for (index = 0ul; index < read_count; ++index) {
        v9x_soft_queue_remember(queue->read, &queue->read_count,
                                &reads[index]);
    }
    v9x_soft_queue_keep(state, draw);
    state->end = queue->ready;
    ++queue->states;
    return V9X_SOFT_QUEUE_ADMITTED;
}

V9X_D3D_RASTER_VERTEX *v9x_soft_queue_next(V9X_SOFT_QUEUE *queue)
{
    V9X_SOFT_QUEUE_TRIANGLE *triangle;
    v9x_u32 slot;

    if (queue->states == 0ul ||
        v9x_soft_queue_behind(queue) >= V9X_SOFT_QUEUE_TRIANGLES) {
        return 0;
    }
    slot = (queue->states - 1ul) & V9X_SOFT_QUEUE_STATE_MASK;
    triangle = &queue->triangle[queue->ready & V9X_SOFT_QUEUE_TRIANGLE_MASK];
    triangle->state = slot;
    queue->state[slot].end = queue->ready + 1ul;
    return triangle->vertex;
}

/* ---- on every processor ---- */

/* The target rows a triangle can touch, one too many at most: a processor
 * may look at a band for nothing, but never misses one. */
static void v9x_soft_queue_rows(const V9X_D3D_RASTER_TARGET *target,
                                const V9X_D3D_RASTER_VERTEX *vertices,
                                v9x_u32 *first, v9x_u32 *last)
{
    v9x_s32 low = vertices[0].y;
    v9x_s32 high = vertices[0].y;
    v9x_u32 index;

    for (index = 1ul; index < 3ul; ++index) {
        if (vertices[index].y < low) {
            low = vertices[index].y;
        }
        if (vertices[index].y > high) {
            high = vertices[index].y;
        }
    }
    /* The engine clamps to the target and the rasterizer refuses a negative
     * coordinate; this only keeps the shift below defined. */
    if (low < 0l) {
        low = 0l;
    }
    if (high < 0l) {
        high = 0l;
    }
    *first = (v9x_u32)low >> V9X_D3D_RASTER_SUBPIXEL_BITS;
    *last = ((v9x_u32)high + V9X_D3D_RASTER_SUBPIXEL_ONE - 1ul) >>
            V9X_D3D_RASTER_SUBPIXEL_BITS;
    if (*first < target->clip_top) {
        *first = target->clip_top;
    }
    if (*last > target->clip_bottom) {
        *last = target->clip_bottom;
    }
}

v9x_u32 v9x_soft_queue_touched(const V9X_D3D_RASTER_TARGET *target,
                               const V9X_D3D_RASTER_VERTEX *vertices,
                               v9x_u32 cores)
{
    v9x_u32 touched = 0ul;
    v9x_u32 first;
    v9x_u32 last;
    v9x_u32 band;
    v9x_u32 end;

    v9x_soft_queue_rows(target, vertices, &first, &last);
    if (first >= last) {
        return 0ul;
    }
    band = first >> V9X_SOFT_QUEUE_BAND_SHIFT;
    end = ((last - 1ul) >> V9X_SOFT_QUEUE_BAND_SHIFT) + 1ul;
    if (end - band > cores) {
        end = band + cores;
    }
    for (; band < end; ++band) {
        touched |= 1ul << (band % cores);
    }
    return touched;
}

void v9x_soft_queue_draw_bands(const V9X_SOFT_QUEUE_DRAW *draw,
                               const V9X_D3D_RASTER_VERTEX *vertices,
                               v9x_u32 core, v9x_u32 cores)
{
    V9X_D3D_RASTER_TARGET part;
    v9x_u32 first;
    v9x_u32 last;
    v9x_u32 band;

    v9x_soft_queue_rows(draw->target, vertices, &first, &last);
    if (first >= last) {
        return;
    }
    /* This processor's first band at or below the triangle's top. */
    band = first >> V9X_SOFT_QUEUE_BAND_SHIFT;
    band += (core + cores - band % cores) % cores;
    if ((band << V9X_SOFT_QUEUE_BAND_SHIFT) >= last) {
        return;
    }
    part = *draw->target;
    for (; (band << V9X_SOFT_QUEUE_BAND_SHIFT) < last; band += cores) {
        v9x_u32 top = band << V9X_SOFT_QUEUE_BAND_SHIFT;
        v9x_u32 bottom = top + V9X_SOFT_QUEUE_BAND_ROWS;

        part.clip_top = top > first ? top : first;
        part.clip_bottom = bottom < last ? bottom : last;
        /* Admission took the state and the engine clamps each vertex, so a
         * refusal would be a caller's error; it draws nothing on any
         * processor alike. */
        (void)v9x_d3d_raster_triangle2(&part, draw->depth, draw->texture,
                                       draw->texture1, draw->alpha,
                                       draw->alpha_test, draw->fog, vertices);
    }
}

int v9x_soft_queue_draw_next(const V9X_SOFT_QUEUE *queue, v9x_u32 core)
{
    v9x_u32 drawn = queue->part[core].drawn;
    const V9X_SOFT_QUEUE_TRIANGLE *triangle;

    if (drawn == queue->ready) {
        return 0;
    }
    triangle = &queue->triangle[drawn & V9X_SOFT_QUEUE_TRIANGLE_MASK];
    v9x_soft_queue_draw_bands(&queue->state[triangle->state].use,
                              triangle->vertex, core, queue->cores);
    return 1;
}
