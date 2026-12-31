/*
 * Screen-space clipping and the triangle-list builder, moved out of
 * d3d_core.c in Phase 1a of the OpenGL plan with the arithmetic unchanged.
 * The target size was the D3D context's there and is an argument here. The
 * batch sink and the cull decision are callbacks, because where a
 * batch goes and what "culled" means are the front end's.
 *
 * No DDHAL or OS header: this file compiles on the host and
 * tests\host\test_r3d_clip.c holds it to what d3d_core.c did.
 */
#include "r3d.h"

/*
 * Float to long, rounding to nearest under the default control word.
 *
 * The HAL links with no runtime, so a plain cast would pull in Watcom's
 * __CHP helper and fail the link; d3d_zfixed.c carries the same four
 * instructions for the same reason. The host build under another compiler
 * takes the C below, which rounds half to even as fistp does, so the byte
 * lerp gives the same answer on both.
 */
#ifdef __WATCOMC__
static long v9x_r3d_float_to_long(float value);
#pragma aux v9x_r3d_float_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long v9x_r3d_float_to_long(float value)
{
    long whole = (long)value;
    float fraction = value - (float)whole;

    if (fraction > 0.5f || (fraction == 0.5f && (whole & 1l) != 0l)) {
        ++whole;
    } else if (fraction < -0.5f || (fraction == -0.5f && (whole & 1l) != 0l)) {
        --whole;
    }
    return whole;
}
#endif

static v9x_u8 v9x_r3d_lerp_byte(v9x_u8 first, v9x_u8 second, float amount)
{
    return (v9x_u8)v9x_r3d_float_to_long((float)first +
        ((float)second - (float)first) * amount);
}

static v9x_u32 v9x_r3d_lerp_color(v9x_u32 first, v9x_u32 second, float amount)
{
    return ((v9x_u32)v9x_r3d_lerp_byte((v9x_u8)(first >> 24),
                                       (v9x_u8)(second >> 24), amount) << 24) |
           ((v9x_u32)v9x_r3d_lerp_byte((v9x_u8)(first >> 16),
                                       (v9x_u8)(second >> 16), amount) << 16) |
           ((v9x_u32)v9x_r3d_lerp_byte((v9x_u8)(first >> 8),
                                       (v9x_u8)(second >> 8), amount) << 8) |
           (v9x_u32)v9x_r3d_lerp_byte((v9x_u8)first, (v9x_u8)second, amount);
}

/*
 * Where an edge is cut, and its corner's sx sy sz rhw: one arithmetic for a
 * plain vertex and a wide one, since a surface's two passes may come as one
 * of each and have to meet in the depth buffer. The steps are volatile so
 * that each is rounded to a float: x87 code keeps more bits of whichever the
 * compiler leaves in a register, which differed between the two clippers
 * (docs\issues\2026-12-29-two-passes-cut-apart.md).
 */
static float v9x_r3d_cut_amount(float first, float second, float boundary)
{
    volatile float reach = boundary - first;
    volatile float length = second - first;
    volatile float amount = reach / length;

    return amount;
}

#define V9X_R3D_POSITION_FLOATS 4u

static void v9x_r3d_cut_position(float *result, const float *first,
                                 const float *second, float amount)
{
    volatile float step;
    v9x_u32 k;

    for (k = 0ul; k < V9X_R3D_POSITION_FLOATS; ++k) {
        step = second[k] - first[k];
        step = step * amount;
        result[k] = first[k] + step;
    }
}

/* The position is the vertex's first four floats. */
typedef char v9x_r3d_assert_position[
    sizeof(V9X_R3D_VERTEX) == 32 && V9X_R3D_POSITION_FLOATS == 4u ? 1 : -1];

static void v9x_r3d_lerp_vertex(V9X_R3D_VERTEX *result,
                                const V9X_R3D_VERTEX *first,
                                const V9X_R3D_VERTEX *second,
                                float amount)
{
    v9x_r3d_cut_position(&result->sx, &first->sx, &second->sx, amount);
    result->color = v9x_r3d_lerp_color(first->color, second->color, amount);
    result->specular = v9x_r3d_lerp_color(first->specular,
                                          second->specular, amount);
    /*
     * Texture coordinates are not linear in screen space unless both ends
     * have the same rhw. rhw is, and so is tu * rhw, so the coordinate at the
     * cut is their quotient. Blending tu itself put every clipped vertex of a
     * receding polygon too far along the texture - on 3DMark 99's tunnel,
     * whose walls are clipped at every screen edge, that squeezed the whole
     * texture into the visible part of the wall and drove the mip level to
     * the bottom of the chain. Colour, depth and rhw stay linear: the engines
     * interpolate them that way.
     *
     * Equal rhw keeps the plain blend, so an affine triangle is cut exactly
     * as before, bit for bit.
     */
    if (first->rhw != second->rhw && first->rhw > 0.0f &&
        second->rhw > 0.0f && result->rhw > 0.0f) {
        float first_u = first->tu * first->rhw;
        float first_v = first->tv * first->rhw;
        float inverse = 1.0f / result->rhw;

        result->tu = (first_u +
                      (second->tu * second->rhw - first_u) * amount) * inverse;
        result->tv = (first_v +
                      (second->tv * second->rhw - first_v) * amount) * inverse;
    } else {
        result->tu = first->tu + (second->tu - first->tu) * amount;
        result->tv = first->tv + (second->tv - first->tv) * amount;
    }
}

/*
 * Whether a screen coordinate is finite, from its bits: an all-ones exponent
 * is NaN or infinity.
 *
 * No float comparison can be trusted to refuse a NaN under Open Watcom. It
 * branches on `fcomp; fnstsw; sahf` without testing PF, so an unordered
 * result reads as below and equal at once, and whether a range test passes a
 * NaN depends on which way round each comparison happened to be compiled
 * (docs\decisions\2026-09-25-nan-detection-in-the-z-conversion.md). An
 * infinity is refused here too; the range tests would have refused it anyway.
 */
#define V9X_R3D_FLOAT_EXPONENT_MASK 0x7f800000ul

static int v9x_r3d_coordinate_finite(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } stored;

    stored.value = value;
    return (stored.bits & V9X_R3D_FLOAT_EXPONENT_MASK) !=
           V9X_R3D_FLOAT_EXPONENT_MASK ? 1 : 0;
}

/*
 * Whether a vertex may be cut: finite, and within the clipper's own reach
 * (V9X_R3D_CLIP_REACH). The finite test comes first, from the bits, since
 * the range test cannot be trusted with a NaN.
 */
static int v9x_r3d_in_reach(float x, float y)
{
    if (!v9x_r3d_coordinate_finite(x) || !v9x_r3d_coordinate_finite(y)) {
        return 0;
    }
    return x >= -V9X_R3D_CLIP_REACH && x < V9X_R3D_CLIP_REACH &&
           y >= -V9X_R3D_CLIP_REACH && y < V9X_R3D_CLIP_REACH;
}

int v9x_r3d_clip_triangle(const V9X_R3D_VERTEX *triangle,
                          float width,
                          float height,
                          V9X_R3D_VERTEX *result)
{
    V9X_R3D_RECT rect;

    rect.left = 0.0f;
    rect.top = 0.0f;
    rect.right = width;
    rect.bottom = height;
    return v9x_r3d_clip_triangle_rect(triangle, &rect, result);
}

/* The edge-th side of rect, in the order left, right, top, bottom. */
static float v9x_r3d_rect_edge(const V9X_R3D_RECT *rect, v9x_u32 edge)
{
    switch (edge) {
    case 0ul:
        return rect->left;
    case 1ul:
        return rect->right;
    case 2ul:
        return rect->top;
    default:
        return rect->bottom;
    }
}

int v9x_r3d_clip_triangle_rect(const V9X_R3D_VERTEX *triangle,
                               const V9X_R3D_RECT *rect,
                               V9X_R3D_VERTEX *result)
{
    V9X_R3D_VERTEX buffers[2][V9X_R3D_CLIP_MAX_VERTICES];
    V9X_R3D_VERTEX *input = buffers[0];
    V9X_R3D_VERTEX *output = buffers[1];
    v9x_u32 count = 3ul;
    v9x_u32 edge;
    v9x_u32 index;

    /* The engine's coordinate range is no reason to refuse a vertex here:
     * every vertex that leaves is on rect, so none reaches the engine's
     * fixed-point conversion from outside it. Until 2026-12-23 one past
     * that range was refused, and the triangle was missing from the screen
     * (docs\issues\2026-12-23-gen3-dx8-drops-triangles-past-the-
     * limit.md). */
    for (index = 0ul; index < 3ul; ++index) {
        if (!v9x_r3d_in_reach(triangle[index].sx, triangle[index].sy)) {
            return -1;
        }
        input[index] = triangle[index];
    }
    for (edge = 0ul; edge < 4ul && count != 0ul; ++edge) {
        V9X_R3D_VERTEX previous = input[count - 1ul];
        int previous_inside;
        v9x_u32 output_count = 0ul;
        /*
         * The right and bottom edges are the viewport's, width and height,
         * not the last pixel's. A full-screen quad is 0..640 in Direct3D's
         * convention, and cut at 639 its spans end one column early on an
         * engine that fills [ceil(x1), ceil(x2)) - a black line down the
         * right and along the bottom of every full-screen plane. The pixel
         * past the edge is the hardware clip rectangle's to discard: S3's
         * own driver sets cmdHWCLIP_EN with CLIP_L_R at width - 1
         * (98DDK s3v\D3DRENDR.C:64, 399-427) and so does this one, and the
         * CPU rasterizer clamps to extent - 1 on its own.
         */
        float boundary = v9x_r3d_rect_edge(rect, edge);

        if (edge < 2ul) {
            previous_inside = edge == 0ul ? previous.sx >= boundary
                                          : previous.sx <= boundary;
        } else {
            previous_inside = edge == 2ul ? previous.sy >= boundary
                                          : previous.sy <= boundary;
        }
        for (index = 0ul; index < count; ++index) {
            V9X_R3D_VERTEX current = input[index];
            int current_inside;

            if (edge < 2ul) {
                current_inside = edge == 0ul ? current.sx >= boundary
                                             : current.sx <= boundary;
            } else {
                current_inside = edge == 2ul ? current.sy >= boundary
                                             : current.sy <= boundary;
            }
            if (current_inside != previous_inside) {
                float from = edge < 2ul ? previous.sx : previous.sy;
                float to = edge < 2ul ? current.sx : current.sy;

                if (to != from && output_count < V9X_R3D_CLIP_MAX_VERTICES) {
                    v9x_r3d_lerp_vertex(&output[output_count], &previous,
                                        &current,
                                        v9x_r3d_cut_amount(from, to,
                                                           boundary));
                    if (edge < 2ul) {
                        output[output_count].sx = boundary;
                    } else {
                        output[output_count].sy = boundary;
                    }
                    ++output_count;
                }
            }
            if (current_inside && output_count < V9X_R3D_CLIP_MAX_VERTICES) {
                output[output_count++] = current;
            }
            previous = current;
            previous_inside = current_inside;
        }
        count = output_count;
        {
            V9X_R3D_VERTEX *swap = input;
            input = output;
            output = swap;
        }
    }
    for (index = 0ul; index < count; ++index) {
        result[index] = input[index];
    }
    return (int)count;
}

/* The wide vertex: sx sy sz rhw, then the attributes. */
#define V9X_R3D_WIDE_RHW        3u
#define V9X_R3D_WIDE_ATTRIBUTES 4u

static void v9x_r3d_copy_wide(float *to, const float *from, v9x_u32 floats)
{
    v9x_u32 k;

    for (k = 0ul; k < floats; ++k) {
        to[k] = from[k];
    }
}

/* As v9x_r3d_lerp_vertex, with every attribute treated as tu is there. */
static void v9x_r3d_lerp_wide(float *result, const float *first,
                              const float *second, float amount,
                              v9x_u32 floats)
{
    float rhw;
    float inverse;
    v9x_u32 k;

    v9x_r3d_cut_position(result, first, second, amount);
    rhw = result[V9X_R3D_WIDE_RHW];
    if (first[V9X_R3D_WIDE_RHW] != second[V9X_R3D_WIDE_RHW] &&
        first[V9X_R3D_WIDE_RHW] > 0.0f && second[V9X_R3D_WIDE_RHW] > 0.0f &&
        rhw > 0.0f) {
        inverse = 1.0f / rhw;
        for (k = V9X_R3D_WIDE_ATTRIBUTES; k < floats; ++k) {
            float a = first[k] * first[V9X_R3D_WIDE_RHW];

            result[k] = (a + (second[k] * second[V9X_R3D_WIDE_RHW] - a) *
                                 amount) * inverse;
        }
        return;
    }
    for (k = V9X_R3D_WIDE_ATTRIBUTES; k < floats; ++k) {
        result[k] = first[k] + (second[k] - first[k]) * amount;
    }
}

/* Whether a wide vertex is inside edge (left, right, top, bottom). */
static int v9x_r3d_wide_inside(const float *vertex, v9x_u32 edge,
                               float boundary)
{
    switch (edge) {
    case 0ul:
        return vertex[0] >= boundary;
    case 1ul:
        return vertex[0] <= boundary;
    case 2ul:
        return vertex[1] >= boundary;
    default:
        return vertex[1] <= boundary;
    }
}

int v9x_r3d_clip_triangle_uv1(const V9X_R3D_VERTEX *triangle,
                              const float *uv1, float width, float height,
                              V9X_R3D_VERTEX *scratch,
                              V9X_R3D_VERTEX *result, float *result_uv1)
{
    V9X_R3D_VERTEX *second = scratch;
    V9X_R3D_VERTEX *second_out = scratch + 3;
    int count;
    int index;

    count = v9x_r3d_clip_triangle(triangle, width, height, result);
    if (count <= 0) {
        return count;
    }
    for (index = 0; index < 3; ++index) {
        second[index] = triangle[index];
        second[index].tu = uv1[2 * index];
        second[index].tv = uv1[2 * index + 1];
    }
    /* The same positions take the same cuts in the same order. */
    if (v9x_r3d_clip_triangle(second, width, height, second_out) != count) {
        return -1;
    }
    for (index = 0; index < count; ++index) {
        result_uv1[2 * index] = second_out[index].tu;
        result_uv1[2 * index + 1] = second_out[index].tv;
    }
    return count;
}

int v9x_r3d_clip_wide(const float *triangle, float width, float height,
                      float *scratch, float *result)
{
    V9X_R3D_RECT rect;

    rect.left = 0.0f;
    rect.top = 0.0f;
    rect.right = width;
    rect.bottom = height;
    return v9x_r3d_clip_wide_rect(triangle, &rect, scratch, result);
}

int v9x_r3d_clip_wide_rect(const float *triangle, const V9X_R3D_RECT *rect,
                           float *scratch, float *result)
{
    return v9x_r3d_clip_wide_floats(triangle, V9X_R3D_SHADER_FLOATS, rect,
                                    scratch, result);
}

int v9x_r3d_clip_wide_floats(const float *triangle, v9x_u32 floats,
                             const V9X_R3D_RECT *rect, float *scratch,
                             float *result)
{
    float *input = scratch;
    float *output = scratch + V9X_R3D_CLIP_MAX_VERTICES * floats;
    v9x_u32 count = 3ul;
    v9x_u32 edge;
    v9x_u32 index;

    if (floats <= V9X_R3D_WIDE_ATTRIBUTES ||
        floats > V9X_R3D_WIDE_MAX_FLOATS) {
        return -1;
    }

    /* What may be cut, as v9x_r3d_clip_triangle. */
    for (index = 0ul; index < 3ul; ++index) {
        const float *vertex = triangle + index * floats;

        if (!v9x_r3d_in_reach(vertex[0], vertex[1])) {
            return -1;
        }
        v9x_r3d_copy_wide(input + index * floats, vertex, floats);
    }
    for (edge = 0ul; edge < 4ul && count != 0ul; ++edge) {
        /* The rectangle's edges, right and bottom included, as there. */
        float boundary = v9x_r3d_rect_edge(rect, edge);
        v9x_u32 axis = edge < 2ul ? 0ul : 1ul;
        const float *previous = input + (count - 1ul) * floats;
        int previous_inside = v9x_r3d_wide_inside(previous, edge, boundary);
        v9x_u32 output_count = 0ul;

        for (index = 0ul; index < count; ++index) {
            const float *current = input + index * floats;
            int current_inside = v9x_r3d_wide_inside(current, edge, boundary);

            if (current_inside != previous_inside) {
                if (current[axis] != previous[axis] &&
                    output_count < V9X_R3D_CLIP_MAX_VERTICES) {
                    float *made = output +
                                  output_count * floats;

                    v9x_r3d_lerp_wide(made, previous, current,
                                      v9x_r3d_cut_amount(previous[axis],
                                                         current[axis],
                                                         boundary), floats);
                    made[axis] = boundary;
                    ++output_count;
                }
            }
            if (current_inside && output_count < V9X_R3D_CLIP_MAX_VERTICES) {
                v9x_r3d_copy_wide(output + output_count *
                                               floats,
                                  current, floats);
                ++output_count;
            }
            previous = current;
            previous_inside = current_inside;
        }
        count = output_count;
        {
            float *swap = input;

            input = output;
            output = swap;
        }
    }
    for (index = 0ul; index < count * floats; ++index) {
        result[index] = input[index];
    }
    return (int)count;
}

/* 1.0f's bits: a non-negative float is at most 1 exactly when its bits
 * are at most these. */
#define V9X_R3D_FLOAT_ONE_BITS 0x3f800000ul
#define V9X_R3D_FLOAT_SIGN     0x80000000ul

/* Whether sz is in [0, 1], -0 included, from its bits: a NaN is not. */
static int v9x_r3d_depth_in_range(float sz)
{
    union {
        float value;
        v9x_u32 bits;
    } stored;

    stored.value = sz;
    if ((stored.bits & ~V9X_R3D_FLOAT_SIGN) == 0ul) {
        return 1;
    }
    return (stored.bits & V9X_R3D_FLOAT_SIGN) == 0ul &&
           stored.bits <= V9X_R3D_FLOAT_ONE_BITS;
}

/* A vertex behind the eye: rhw below zero, -0 not (2026-12-19). Its
 * sx sy are mirrored through the centre and no cut in screen space
 * mends that, so a triangle with one is dropped whole - a projection
 * done right never sends one. A zero rhw is left alone: programs send
 * it for 2D. */
static int v9x_r3d_behind_eye(float rhw)
{
    union {
        float value;
        v9x_u32 bits;
    } stored;

    stored.value = rhw;
    return (stored.bits & V9X_R3D_FLOAT_SIGN) != 0ul &&
           (stored.bits & ~V9X_R3D_FLOAT_SIGN) != 0ul;
}

/*
 * How far past the near or far plane a corner still counts as on it: eight
 * float steps above 1. A corner meant for the plane comes out of the divide
 * by w a step or so off (3DMark03's fill-rate tests: one, docs\issues\
 * 2026-12-30-rtx3080-3dmark03-fill-rate-glitches.md), and cutting there takes
 * visible slivers off a surface that lies in the plane.
 */
#define V9X_R3D_DEPTH_ROUNDING (1.0f / 1048576.0f)

/* sz, or the plane it is past by no more than rounding; sz finite. */
static float v9x_r3d_depth_rounded(float sz)
{
    if (sz > 1.0f && sz <= 1.0f + V9X_R3D_DEPTH_ROUNDING) {
        return 1.0f;
    }
    if (sz < 0.0f && sz >= -V9X_R3D_DEPTH_ROUNDING) {
        return 0.0f;
    }
    return sz;
}

/* Inside plane 0 (sz >= 0) or plane 1 (sz <= 1); sz finite. */
static int v9x_r3d_depth_side(float sz, v9x_u32 plane)
{
    return plane == 0ul ? sz >= 0.0f : sz <= 1.0f;
}

int v9x_r3d_depth_inside(const V9X_R3D_VERTEX *vertices, v9x_u32 count)
{
    v9x_u32 index;

    for (index = 0ul; index < count; ++index) {
        if (!v9x_r3d_depth_in_range(vertices[index].sz) ||
            v9x_r3d_behind_eye(vertices[index].rhw)) {
            return 0;
        }
    }
    return 1;
}

int v9x_r3d_clip_depth(const V9X_R3D_VERTEX *triangle,
                       V9X_R3D_VERTEX *result)
{
    V9X_R3D_VERTEX buffers[2][V9X_R3D_CLIP_MAX_VERTICES];
    V9X_R3D_VERTEX *input = buffers[0];
    V9X_R3D_VERTEX *output = buffers[1];
    v9x_u32 count = 3ul;
    v9x_u32 plane;
    v9x_u32 index;

    for (index = 0ul; index < 3ul; ++index) {
        if (!v9x_r3d_coordinate_finite(triangle[index].sz) ||
            v9x_r3d_behind_eye(triangle[index].rhw)) {
            return -1;
        }
        input[index] = triangle[index];
        input[index].sz = v9x_r3d_depth_rounded(triangle[index].sz);
    }
    for (plane = 0ul; plane < 2ul && count != 0ul; ++plane) {
        float boundary = plane == 0ul ? 0.0f : 1.0f;
        V9X_R3D_VERTEX previous = input[count - 1ul];
        int previous_inside = v9x_r3d_depth_side(previous.sz, plane);
        v9x_u32 output_count = 0ul;

        for (index = 0ul; index < count; ++index) {
            V9X_R3D_VERTEX current = input[index];
            int current_inside = v9x_r3d_depth_side(current.sz, plane);

            if (current_inside != previous_inside &&
                current.sz != previous.sz &&
                output_count < V9X_R3D_CLIP_MAX_VERTICES) {
                v9x_r3d_lerp_vertex(&output[output_count], &previous,
                                    &current,
                                    v9x_r3d_cut_amount(previous.sz,
                                                       current.sz,
                                                       boundary));
                output[output_count].sz = boundary;
                ++output_count;
            }
            if (current_inside && output_count < V9X_R3D_CLIP_MAX_VERTICES) {
                output[output_count++] = current;
            }
            previous = current;
            previous_inside = current_inside;
        }
        count = output_count;
        {
            V9X_R3D_VERTEX *swap = input;

            input = output;
            output = swap;
        }
    }
    for (index = 0ul; index < count; ++index) {
        result[index] = input[index];
    }
    return (int)count;
}

int v9x_r3d_depth_inside_wide(const float *vertices, v9x_u32 count,
                              v9x_u32 floats)
{
    v9x_u32 index;

    for (index = 0ul; index < count; ++index) {
        if (!v9x_r3d_depth_in_range(vertices[index * floats + 2ul]) ||
            v9x_r3d_behind_eye(vertices[index * floats + 3ul])) {
            return 0;
        }
    }
    return 1;
}

int v9x_r3d_clip_depth_wide(const float *triangle, v9x_u32 floats,
                            float *scratch, float *result)
{
    float *input = scratch;
    float *output = scratch + V9X_R3D_CLIP_MAX_VERTICES * floats;
    v9x_u32 count = 3ul;
    v9x_u32 plane;
    v9x_u32 index;

    if (floats <= V9X_R3D_WIDE_ATTRIBUTES ||
        floats > V9X_R3D_WIDE_MAX_FLOATS) {
        return -1;
    }
    for (index = 0ul; index < 3ul; ++index) {
        if (!v9x_r3d_coordinate_finite(triangle[index * floats + 2ul]) ||
            v9x_r3d_behind_eye(triangle[index * floats + 3ul])) {
            return -1;
        }
        v9x_r3d_copy_wide(input + index * floats, triangle + index * floats,
                          floats);
        input[index * floats + 2ul] =
            v9x_r3d_depth_rounded(triangle[index * floats + 2ul]);
    }
    for (plane = 0ul; plane < 2ul && count != 0ul; ++plane) {
        float boundary = plane == 0ul ? 0.0f : 1.0f;
        const float *previous = input + (count - 1ul) * floats;
        int previous_inside = v9x_r3d_depth_side(previous[2], plane);
        v9x_u32 output_count = 0ul;

        for (index = 0ul; index < count; ++index) {
            const float *current = input + index * floats;
            int current_inside = v9x_r3d_depth_side(current[2], plane);

            if (current_inside != previous_inside &&
                current[2] != previous[2] &&
                output_count < V9X_R3D_CLIP_MAX_VERTICES) {
                float *made = output + output_count * floats;

                v9x_r3d_lerp_wide(made, previous, current,
                                  v9x_r3d_cut_amount(previous[2], current[2],
                                                     boundary), floats);
                made[2] = boundary;
                ++output_count;
            }
            if (current_inside && output_count < V9X_R3D_CLIP_MAX_VERTICES) {
                v9x_r3d_copy_wide(output + output_count * floats, current,
                                  floats);
                ++output_count;
            }
            previous = current;
            previous_inside = current_inside;
        }
        count = output_count;
        {
            float *swap = input;

            input = output;
            output = swap;
        }
    }
    for (index = 0ul; index < count * floats; ++index) {
        result[index] = input[index];
    }
    return (int)count;
}

/*
 * Whether all three vertices lie on the render target, edges included.
 *
 * A NaN coordinate answers no and goes to the clipper, whose finite test
 * refuses it, rather than answering yes and reaching the engine's fixed-point
 * conversion. That is decided from the bits: the range test below, compiled
 * by Open Watcom, passed a NaN on all four comparisons.
 */
int v9x_r3d_triangle_on_target(const V9X_R3D_VERTEX *triangle,
                               float width,
                               float height)
{
    V9X_R3D_RECT rect;

    rect.left = 0.0f;
    rect.top = 0.0f;
    rect.right = width;
    rect.bottom = height;
    return v9x_r3d_triangle_on_rect(triangle, &rect);
}

int v9x_r3d_triangle_on_rect(const V9X_R3D_VERTEX *triangle,
                             const V9X_R3D_RECT *rect)
{
    v9x_u32 index;

    for (index = 0ul; index < 3ul; ++index) {
        if (!v9x_r3d_coordinate_finite(triangle[index].sx) ||
            !v9x_r3d_coordinate_finite(triangle[index].sy)) {
            return 0;
        }
        if (!(triangle[index].sx >= rect->left &&
              triangle[index].sx <= rect->right &&
              triangle[index].sy >= rect->top &&
              triangle[index].sy <= rect->bottom)) {
            return 0;
        }
    }
    return 1;
}

/*
 * A triangle list, clipped where the engine needs it, then drawn.
 *
 * The engine contract says the core hands over vertices already clipped, and
 * until 2026-09-23 only RenderPrimitive did. DrawOnePrimitive, DrawPrimitives
 * and DrawOneIndexedPrimitive passed the application's vertices straight
 * through, and the S3D emitter declines any triangle with a vertex off the
 * target, so every triangle that crossed the screen edge was dropped whole.
 * On the Trio3D/2X that was 3DMark 99's fill-rate test drawn entirely black -
 * its planes are full-screen quads ending exactly at 640.0 - the filtering
 * tunnel reduced to one or two walls, and 66,990 declined triangles in one
 * run (build\driver-results\3dmark99-640-20260923-run2).
 *
 * Triangles already on the target go through as runs, windows on the
 * caller's array, so the common case costs one bounds test per triangle and
 * no copy. Only a triangle that crosses an edge is cut, and its fan is drawn
 * on its own between the runs either side of it. A refused triangle - past
 * the clipper's reach, or one the sink declines - is counted by the caller as a
 * refused batch and the rest of the list is still drawn.
 *
 * A culled triangle ends the run the same way a clipped one does, and is then
 * simply not drawn. That holds for an engine that clips for itself too, which
 * is why the clip_in_core test is inside the loop rather than a shortcut
 * around it.
 */
static int v9x_r3d_list_batch(const V9X_R3D_LIST *list,
                              const V9X_R3D_VERTEX *vertices,
                              v9x_u32 triangle_count)
{
    if (list->stats != 0) {
        ++list->stats->sink_batches;
    }
    return list->batch(list->user, vertices, triangle_count);
}

static void v9x_r3d_list_copy_triangle(V9X_R3D_VERTEX *destination,
                                       const V9X_R3D_VERTEX *source)
{
    destination[0] = source[0];
    destination[1] = source[1];
    destination[2] = source[2];
}

static void v9x_r3d_list_append(const V9X_R3D_LIST *list,
                                const V9X_R3D_VERTEX *triangle,
                                v9x_u32 *staged, int *ok)
{
    if (*staged == list->staging_triangles) {
        if (!v9x_r3d_list_batch(list, list->staging, *staged)) {
            *ok = 0;
        }
        *staged = 0ul;
    }
    v9x_r3d_list_copy_triangle(&list->staging[*staged * 3ul], triangle);
    ++*staged;
}

#define V9X_R3D_SPECULAR_COLOR 0x00fffffful
#define V9X_R3D_WIDE_COLORS    4u   /* diffuse, then specular's r, g, b */
#define V9X_R3D_WIDE_COLOR_END 11u

void v9x_r3d_flat_triangle(V9X_R3D_VERTEX *triangle)
{
    v9x_u32 corner;

    for (corner = 1ul; corner < 3ul; ++corner) {
        triangle[corner].color = triangle[0].color;
        triangle[corner].specular =
            (triangle[corner].specular & ~V9X_R3D_SPECULAR_COLOR) |
            (triangle[0].specular & V9X_R3D_SPECULAR_COLOR);
    }
}

void v9x_r3d_flat_wide(float *triangle, v9x_u32 floats)
{
    v9x_u32 index;

    for (index = V9X_R3D_WIDE_COLORS; index < V9X_R3D_WIDE_COLOR_END;
         ++index) {
        triangle[floats + index] = triangle[index];
        triangle[2ul * floats + index] = triangle[index];
    }
}

int v9x_r3d_draw_list(const V9X_R3D_LIST *list,
                      const V9X_R3D_VERTEX *vertices,
                      v9x_u32 triangle_count)
{
    V9X_R3D_VERTEX clipped[V9X_R3D_CLIP_MAX_VERTICES];
    V9X_R3D_VERTEX fan_list[V9X_R3D_MAX_FAN_TRIANGLES * 3u];
    V9X_R3D_VERTEX moved[3];
    V9X_R3D_RECT target;
    v9x_u32 run_start = 0ul;
    v9x_u32 staged = 0ul;
    v9x_u32 index;
    int moving = list->pixel_offset != 0.0f || list->flat != 0ul;
    int staging_used = 0;
    int ok = 1;

    /* The clip rectangle, or the target. */
    if (list->clip_rect != 0) {
        target = *list->clip_rect;
    } else {
        target.left = 0.0f;
        target.top = 0.0f;
        target.right = list->width;
        target.bottom = list->height;
    }
    if (list->stats != 0) {
        list->stats->triangles_in = triangle_count;
        list->stats->triangles_culled = 0ul;
        list->stats->triangles_clipped = 0ul;
        list->stats->sink_batches = 0ul;
        list->stats->triangles_refused = 0ul;
    }
    /* A moved or flat triangle is a copy, so it leaves through staging:
     * every triangle goes there from the start. Without staging there is
     * nowhere to put one, and the caller's array is not written. */
    if (moving) {
        if (list->staging == 0 || list->staging_triangles == 0ul) {
            return triangle_count == 0ul;
        }
        staging_used = 1;
    }

    for (index = 0ul; index < triangle_count; ++index) {
        const V9X_R3D_VERTEX *triangle = &vertices[index * 3ul];
        v9x_u32 fan_triangles = 0ul;
        int culled = list->culled(list->user, triangle);
        int clipped_count;
        int fan;

        if (moving) {
            v9x_u32 corner;

            for (corner = 0ul; corner < 3ul; ++corner) {
                moved[corner] = triangle[corner];
                moved[corner].sx += list->pixel_offset;
                moved[corner].sy += list->pixel_offset;
            }
            if (list->flat != 0ul) {
                v9x_r3d_flat_triangle(moved);
            }
            triangle = moved;
        }

        if (!culled && ((list->clip_in_core == 0ul && list->clip_rect == 0) ||
                        v9x_r3d_triangle_on_rect(triangle, &target))) {
            if (staging_used) {
                v9x_r3d_list_append(list, triangle, &staged, &ok);
            }
            continue;
        }
        if (culled && list->stats != 0) {
            ++list->stats->triangles_culled;
        } else if (!culled && list->stats != 0) {
            ++list->stats->triangles_clipped;
        }
        if (list->staging != 0 && list->staging_triangles != 0ul) {
            if (!staging_used) {
                v9x_u32 pending;

                staging_used = 1;
                for (pending = run_start; pending < index; ++pending) {
                    v9x_r3d_list_append(list, &vertices[pending * 3ul],
                                        &staged, &ok);
                }
            }
        } else if (index > run_start &&
                   !v9x_r3d_list_batch(list, &vertices[run_start * 3ul],
                                       index - run_start)) {
            ok = 0;
        }
        run_start = index + 1ul;
        if (culled) {
            continue;
        }

        clipped_count = v9x_r3d_clip_triangle_rect(triangle, &target,
                                                   clipped);
        if (clipped_count < 0) {
            if (list->stats != 0) {
                ++list->stats->triangles_refused;
                v9x_r3d_list_copy_triangle(list->stats->refused, triangle);
            }
            ok = 0;
            continue;
        }
        for (fan = 1; fan + 1 < clipped_count; ++fan) {
            fan_list[fan_triangles * 3ul] = clipped[0];
            fan_list[fan_triangles * 3ul + 1ul] = clipped[fan];
            fan_list[fan_triangles * 3ul + 2ul] = clipped[fan + 1];
            ++fan_triangles;
        }
        if (staging_used) {
            v9x_u32 fan_index;

            for (fan_index = 0ul; fan_index < fan_triangles; ++fan_index) {
                v9x_r3d_list_append(list, &fan_list[fan_index * 3ul],
                                    &staged, &ok);
            }
        } else if (fan_triangles != 0ul &&
                   !v9x_r3d_list_batch(list, fan_list, fan_triangles)) {
            ok = 0;
        }
    }
    if (staging_used) {
        if (staged != 0ul &&
            !v9x_r3d_list_batch(list, list->staging, staged)) {
            ok = 0;
        }
    } else if (run_start < triangle_count &&
               !v9x_r3d_list_batch(list, &vertices[run_start * 3ul],
                                   triangle_count - run_start)) {
        ok = 0;
    }
    return ok;
}
