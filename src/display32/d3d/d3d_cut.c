/*
 * The cut for draws read in place; d3d_cut.h says what and why.
 */
#include "d3d_cut.h"

#define V9X_CUT_FLOATS (4u * V9X_VP_WIDE9_QUADS)

/* The planes a polygon goes through, in order; each adds a corner at most.
 * The first four attributes are x, y, z and rhw. */
#define V9X_CUT_NEAR   0ul
#define V9X_CUT_FAR    1ul
#define V9X_CUT_LEFT   2ul
#define V9X_CUT_RIGHT  3ul
#define V9X_CUT_TOP    4ul
#define V9X_CUT_BOTTOM 5ul
#define V9X_CUT_PLANES 6ul
#define V9X_CUT_X      0u
#define V9X_CUT_Y      1u
#define V9X_CUT_Z      2u
#define V9X_CUT_RHW    3u

/* Static, as the other clips' buffers are: HAL callbacks run on small
 * stacks, one at a time under the Win16 lock. */
#define V9X_CUT_ROOM (V9X_D3D_CUT_VERTICES + 1ul)
static float v9x_d3d_cut_buffers[2][V9X_CUT_ROOM * V9X_CUT_FLOATS];

/* Floats by their bits: past the sign they order as integers, NaN and
 * infinity above every finite value (docs\decisions\2026-09-25-nan-
 * detection-in-the-z-conversion.md). */
#define V9X_CUT_ONE      0x3f800000ul
#define V9X_CUT_SIGN     0x80000000ul
#define V9X_CUT_INFINITY 0x7f800000ul

/* Where a corner is by depth, and what becomes of a triangle. */
#define V9X_CUT_IN     0ul
#define V9X_CUT_BELOW  1ul
#define V9X_CUT_ABOVE  2ul
#define V9X_CUT_DROP   0ul
#define V9X_CUT_WHOLE  1ul
#define V9X_CUT_CROSS  2ul
#define V9X_CUT_REFUSE 3ul

static int v9x_d3d_cut_finite(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } stored;

    stored.value = value;
    return (stored.bits & ~V9X_CUT_SIGN) < V9X_CUT_INFINITY;
}

/* z and rhw finite. A vertex behind the eye has a negative rhw, which puts
 * its z past 1 (or, for some projections, below 0); it is on the near side
 * all the same. */
static v9x_u32 v9x_d3d_cut_side(const float *vertex)
{
    float z = vertex[V9X_CUT_Z];

    if (z >= 0.0f && z <= 1.0f) {
        return V9X_CUT_IN;
    }
    return z < 0.0f || vertex[V9X_CUT_RHW] < 0.0f ? V9X_CUT_BELOW
                                                  : V9X_CUT_ABOVE;
}

static v9x_u32 v9x_d3d_cut_triangles(const V9X_D3D_CUT *cut)
{
    v9x_u32 corners = cut->indices != 0 ? cut->index_count
                                        : cut->vertex_count;

    if (corners < 3ul) {
        return 0ul;
    }
    return cut->primitive == V9X_D3DPT_TRIANGLELIST ? corners / 3ul
                                                    : corners - 2ul;
}

/* Triangle n's vertices, as the core's walker makes them: a strip's odd
 * triangles with their first two swapped, a fan about vertex 0. */
static void v9x_d3d_cut_corners(const V9X_D3D_CUT *cut, v9x_u32 n,
                                v9x_u32 corner[3])
{
    v9x_u32 k;

    if (cut->primitive == V9X_D3DPT_TRIANGLELIST) {
        corner[0] = 3ul * n;
        corner[1] = 3ul * n + 1ul;
    } else if (cut->primitive == V9X_D3DPT_TRIANGLESTRIP) {
        corner[0] = n + (n & 1ul);
        corner[1] = n + 1ul - (n & 1ul);
    } else {
        corner[0] = 0ul;
        corner[1] = n + 1ul;
    }
    corner[2] = cut->primitive == V9X_D3DPT_TRIANGLELIST ? 3ul * n + 2ul
                                                         : n + 2ul;
    if (cut->indices != 0) {
        for (k = 0ul; k < 3ul; ++k) {
            corner[k] = cut->indices[corner[k]];
        }
    }
}

/* What becomes of a triangle. */
static v9x_u32 v9x_d3d_cut_kind(const V9X_D3D_CUT *cut,
                                const v9x_u32 corner[3])
{
    float low[2];
    float high[2];
    float edge = cut->band * 0.5f;
    v9x_u32 every = V9X_CUT_BELOW | V9X_CUT_ABOVE;
    v9x_u32 any = V9X_CUT_IN;
    int behind = 0;
    v9x_u32 k;
    v9x_u32 axis;

    for (k = 0ul; k < 3ul; ++k) {
        const float *vertex =
            (const float *)(cut->vertices + corner[k] * cut->plan->stride);

        for (axis = 0ul; axis < 2ul; ++axis) {
            float value = vertex[axis] + cut->centre;

            if (!v9x_d3d_cut_finite(value)) {
                return V9X_CUT_REFUSE;
            }
            if (k == 0ul || value < low[axis]) {
                low[axis] = value;
            }
            if (k == 0ul || value > high[axis]) {
                high[axis] = value;
            }
        }
        if (cut->z_clip) {
            v9x_u32 side;

            if (!v9x_d3d_cut_finite(vertex[V9X_CUT_Z]) ||
                !v9x_d3d_cut_finite(vertex[V9X_CUT_RHW])) {
                return V9X_CUT_REFUSE;
            }
            side = v9x_d3d_cut_side(vertex);
            every &= side;
            any |= side;
            if (side != V9X_CUT_IN && vertex[V9X_CUT_RHW] < 0.0f) {
                behind = 1;
            }
        }
    }
    if (cut->z_clip && every != 0ul) {
        return V9X_CUT_DROP;
    }
    if (any == V9X_CUT_IN && low[0] >= -cut->band && high[0] < cut->band &&
        low[1] >= -cut->band && high[1] < cut->band &&
        high[0] - low[0] < cut->band && high[1] - low[1] < cut->band) {
        return V9X_CUT_WHOLE;
    }
    /* Off one side of anything drawn. Not asked of a corner behind the
     * eye, whose x and y are mirrored. */
    if (!behind && (high[0] <= -edge || low[0] >= edge ||
                    high[1] <= -edge || low[1] >= edge)) {
        return V9X_CUT_DROP;
    }
    return V9X_CUT_CROSS;
}

v9x_u16 v9x_d3d_cut_measure(const V9X_D3D_CUT *cut, v9x_u32 *inside,
                            v9x_u32 *crossing)
{
    v9x_u32 triangles = v9x_d3d_cut_triangles(cut);
    v9x_u32 corner[3];
    v9x_u32 kind;
    v9x_u32 n;

    *inside = 0ul;
    *crossing = 0ul;
    for (n = 0ul; n < triangles; ++n) {
        v9x_d3d_cut_corners(cut, n, corner);
        kind = v9x_d3d_cut_kind(cut, corner);
        if (kind == V9X_CUT_REFUSE) {
            return V9X_FALSE;
        }
        if (kind == V9X_CUT_WHOLE) {
            ++*inside;
        } else if (kind == V9X_CUT_CROSS) {
            ++*crossing;
        }
    }
    return V9X_TRUE;
}

/* A vertex's quads as floats, four each; a colour's bytes as 0-255 in
 * their own order, which v9x_d3d_cut_pack puts back. */
static void v9x_d3d_cut_unpack(const V9X_VP_WIDE9_PLAN *plan,
                               const v9x_u8 *from, float *to)
{
    v9x_u32 quad;
    v9x_u32 k;

    for (quad = 0ul; quad < V9X_VP_WIDE9_QUADS; ++quad) {
        const v9x_u8 *at = from + plan->offset[quad];
        v9x_u32 type = plan->type[quad];

        for (k = 0ul; k < 4ul; ++k) {
            float value = 0.0f;

            if ((plan->loaded & (1ul << quad)) != 0ul) {
                if (type == V9X_VP_TYPE_D3DCOLOR) {
                    value = (float)at[k];
                } else if (k <= type) {
                    value = ((const float *)at)[k];
                }
            }
            to[4ul * quad + k] = value;
        }
    }
}

/* To the nearest whole number by the FPU's own store: the HAL links with no
 * runtime, and a cast would pull in Watcom's __CHP helper (as
 * d3d_hsw_map.c's). Never negative here. */
#ifdef __WATCOMC__
static long v9x_d3d_cut_to_long(float value);
#pragma aux v9x_d3d_cut_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long v9x_d3d_cut_to_long(float value)
{
    return (long)(value + 0.5f);
}
#endif

static void v9x_d3d_cut_pack(const V9X_VP_WIDE9_PLAN *plan,
                             const float *from, v9x_u8 *to)
{
    v9x_u32 quad;
    v9x_u32 k;

    for (quad = 0ul; quad < V9X_VP_WIDE9_QUADS; ++quad) {
        v9x_u8 *at = to + plan->offset[quad];
        v9x_u32 type = plan->type[quad];

        if ((plan->loaded & (1ul << quad)) == 0ul) {
            continue;
        }
        for (k = 0ul; k < 4ul; ++k) {
            float value = from[4ul * quad + k];

            if (type == V9X_VP_TYPE_D3DCOLOR) {
                /* Between two bytes but for rounding. */
                at[k] = value <= 0.0f ? 0u :
                        value >= 255.0f ? 255u
                                        : (v9x_u8)v9x_d3d_cut_to_long(value);
            } else if (k <= type) {
                ((float *)at)[k] = value;
            }
        }
    }
}

/*
 * Between two corners in front of the eye, amount of the way from first:
 * v9x_r3d_lerp_wide's arithmetic (r3d_clip.c), so that a mesh another pass
 * sends the CPU path is cut to the same depths.
 */
static void v9x_d3d_cut_lerp(float *result, const float *first,
                             const float *second, float amount)
{
    float a = first[V9X_CUT_RHW];
    float b = second[V9X_CUT_RHW];
    float inverse;
    v9x_u32 k;

    for (k = 0ul; k <= V9X_CUT_RHW; ++k) {
        result[k] = first[k] + (second[k] - first[k]) * amount;
    }
    if (a != b && a > 0.0f && b > 0.0f && result[V9X_CUT_RHW] > 0.0f) {
        inverse = 1.0f / result[V9X_CUT_RHW];
        for (; k < V9X_CUT_FLOATS; ++k) {
            float start = first[k] * a;

            result[k] = (start + (second[k] * b - start) * amount) * inverse;
        }
        return;
    }
    for (; k < V9X_CUT_FLOATS; ++k) {
        result[k] = first[k] + (second[k] - first[k]) * amount;
    }
}

/*
 * Where the edge from a corner in front of the eye to one behind it meets
 * the near plane. On the screen such an edge runs through infinity, so it
 * is cut in clip space, where everything is linear. V9X_FALSE when it does
 * not come out in front, which no projection with a near plane gives.
 */
static v9x_u16 v9x_d3d_cut_near(float *result, const float *front,
                                const float *back)
{
    float w;
    float back_w;
    float depth;
    float apart;
    float amount;
    float made;
    v9x_u32 k;

    if (!(front[V9X_CUT_RHW] > 0.0f)) {
        return V9X_FALSE;
    }
    w = 1.0f / front[V9X_CUT_RHW];
    back_w = 1.0f / back[V9X_CUT_RHW];
    depth = front[V9X_CUT_Z] * w;
    apart = depth - back[V9X_CUT_Z] * back_w;
    if (!(apart > 0.0f)) {
        return V9X_FALSE;
    }
    amount = depth / apart;
    made = w + (back_w - w) * amount;
    if (!(made > 0.0f)) {
        return V9X_FALSE;
    }
    for (k = 0ul; k < V9X_CUT_Z; ++k) {
        float start = front[k] * w;

        result[k] = (start + (back[k] * back_w - start) * amount) / made;
    }
    result[V9X_CUT_Z] = 0.0f;
    result[V9X_CUT_RHW] = 1.0f / made;
    for (k = V9X_CUT_RHW + 1u; k < V9X_CUT_FLOATS; ++k) {
        result[k] = front[k] + (back[k] - front[k]) * amount;
    }
    return V9X_TRUE;
}

static int v9x_d3d_cut_inside(const float *vertex, v9x_u32 plane, float edge)
{
    switch (plane) {
    case V9X_CUT_NEAR:
        return v9x_d3d_cut_side(vertex) != V9X_CUT_BELOW;
    case V9X_CUT_FAR:
        return vertex[V9X_CUT_Z] <= 1.0f;
    case V9X_CUT_LEFT:
        return vertex[V9X_CUT_X] >= -edge;
    case V9X_CUT_RIGHT:
        return vertex[V9X_CUT_X] <= edge;
    case V9X_CUT_TOP:
        return vertex[V9X_CUT_Y] >= -edge;
    default:
        return vertex[V9X_CUT_Y] <= edge;
    }
}

/* The triangle in the first buffer cut to every plane; the polygon and its
 * corner count, V9X_FALSE when the near cut fails. */
static v9x_u16 v9x_d3d_cut_polygon(const V9X_D3D_CUT *cut,
                                   const float **polygon, v9x_u32 *corners)
{
    float edge = cut->band * 0.5f;
    float *input = v9x_d3d_cut_buffers[0];
    float *output = v9x_d3d_cut_buffers[1];
    v9x_u32 count = 3ul;
    v9x_u32 plane;
    v9x_u32 n;
    v9x_u32 k;

    for (plane = cut->z_clip ? V9X_CUT_NEAR : V9X_CUT_LEFT;
         plane < V9X_CUT_PLANES && count != 0ul; ++plane) {
        v9x_u32 axis = plane < V9X_CUT_LEFT ? V9X_CUT_Z :
                       plane < V9X_CUT_TOP ? V9X_CUT_X : V9X_CUT_Y;
        float boundary = plane == V9X_CUT_NEAR ? 0.0f :
                         plane == V9X_CUT_FAR ? 1.0f :
                         (plane & 1ul) != 0ul ? edge : -edge;
        const float *previous = input + (count - 1ul) * V9X_CUT_FLOATS;
        int previous_inside = v9x_d3d_cut_inside(previous, plane, edge);
        v9x_u32 made = 0ul;
        float *swap;

        for (n = 0ul; n < count; ++n) {
            const float *current = input + n * V9X_CUT_FLOATS;
            int current_inside = v9x_d3d_cut_inside(current, plane, edge);

            /* A convex polygon gains one corner a plane, so there is room;
             * rounding is not trusted to keep it convex. */
            if (made + 2ul > V9X_CUT_ROOM) {
                return V9X_FALSE;
            }
            if (current_inside != previous_inside) {
                const float *front = current_inside ? current : previous;
                const float *back = current_inside ? previous : current;
                float *corner = output + made * V9X_CUT_FLOATS;

                if (plane == V9X_CUT_NEAR && back[V9X_CUT_RHW] < 0.0f) {
                    if (!v9x_d3d_cut_near(corner, front, back)) {
                        return V9X_FALSE;
                    }
                } else {
                    v9x_d3d_cut_lerp(corner, previous, current,
                                     (boundary - previous[axis]) /
                                         (current[axis] - previous[axis]));
                    corner[axis] = boundary;
                }
                ++made;
            }
            if (current_inside) {
                for (k = 0ul; k < V9X_CUT_FLOATS; ++k) {
                    output[made * V9X_CUT_FLOATS + k] = current[k];
                }
                ++made;
            }
            previous = current;
            previous_inside = current_inside;
        }
        count = made;
        swap = input;
        input = output;
        output = swap;
    }
    *polygon = input;
    *corners = count;
    return count <= V9X_D3D_CUT_VERTICES ? V9X_TRUE : V9X_FALSE;
}

v9x_u16 v9x_d3d_cut_build(const V9X_D3D_CUT *cut, v9x_u8 *added,
                          v9x_u16 *indices, v9x_u32 *added_count,
                          v9x_u32 *index_count)
{
    const V9X_VP_WIDE9_PLAN *plan = cut->plan;
    v9x_u32 triangles = v9x_d3d_cut_triangles(cut);
    v9x_u32 made = 0ul;
    v9x_u32 listed = 0ul;
    v9x_u32 corner[3];
    v9x_u32 n;
    v9x_u32 k;
    v9x_u32 i;

    *added_count = 0ul;
    *index_count = 0ul;
    for (n = 0ul; n < triangles; ++n) {
        const v9x_u32 *whole;
        const float *polygon;
        v9x_u32 count;
        v9x_u32 kind;

        v9x_d3d_cut_corners(cut, n, corner);
        kind = v9x_d3d_cut_kind(cut, corner);
        if (kind == V9X_CUT_REFUSE) {
            return V9X_FALSE;
        }
        if (kind == V9X_CUT_WHOLE) {
            for (k = 0ul; k < 3ul; ++k) {
                indices[listed++] = (v9x_u16)corner[k];
            }
        }
        if (kind != V9X_CUT_CROSS) {
            continue;
        }

        for (k = 0ul; k < 3ul; ++k) {
            float *vertex = v9x_d3d_cut_buffers[0] + k * V9X_CUT_FLOATS;

            v9x_d3d_cut_unpack(plan, cut->vertices + corner[k] * plan->stride,
                               vertex);
            vertex[V9X_CUT_X] += cut->centre;
            vertex[V9X_CUT_Y] += cut->centre;
        }
        if (!v9x_d3d_cut_polygon(cut, &polygon, &count)) {
            return V9X_FALSE;
        }
        if (count < 3ul) {
            continue;
        }
        /* What the plan does not read is the first corner's. */
        whole = (const v9x_u32 *)(cut->vertices + corner[0] * plan->stride);
        for (k = 0ul; k < count; ++k) {
            const float *vertex = polygon + k * V9X_CUT_FLOATS;
            v9x_u8 *to = added + (made + k) * plan->stride;

            if (!v9x_d3d_cut_finite(vertex[V9X_CUT_X]) ||
                !v9x_d3d_cut_finite(vertex[V9X_CUT_Y])) {
                return V9X_FALSE;
            }
            for (i = 0ul; i < plan->stride / 4ul; ++i) {
                ((v9x_u32 *)to)[i] = whole[i];
            }
            v9x_d3d_cut_pack(plan, vertex, to);
        }
        for (k = 1ul; k + 1ul < count; ++k) {
            indices[listed++] = (v9x_u16)(cut->vertex_count + made);
            indices[listed++] = (v9x_u16)(cut->vertex_count + made + k);
            indices[listed++] = (v9x_u16)(cut->vertex_count + made + k + 1ul);
        }
        made += count;
    }
    *added_count = made;
    *index_count = listed;
    return V9X_TRUE;
}
