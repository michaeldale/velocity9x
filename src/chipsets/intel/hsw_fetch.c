/*
 * Haswell: Direct3D 9 vertices drawn from the runtime's own layout.
 * velocity9x\intel_hsw_fetch.h says what each function answers and why.
 */
#include "velocity9x/intel_hsw_fetch.h"
#include "velocity9x/intel_hsw.h"
#include "velocity9x/intel_hsw_pipe.h"

v9x_u16 v9x_intel_hsw_arena_slot(v9x_u32 pool_offset, v9x_u32 heap_bytes,
                                 v9x_u32 slot, v9x_u32 *offset,
                                 v9x_u32 *bytes)
{
    v9x_u32 share = V9X_INTEL_HSW_ARENA_BYTES / V9X_HSW_PIPE_SLOTS;

    *offset = 0ul;
    *bytes = 0ul;
    if (heap_bytes !=
            V9X_INTEL_HSW_ARENA_POOL_BYTES - V9X_INTEL_HSW_ARENA_BYTES ||
        pool_offset > V9X_INTEL_HSW_POOL_MAPPED_BYTES -
                          V9X_INTEL_HSW_ARENA_POOL_BYTES ||
        slot >= V9X_HSW_PIPE_SLOTS) {
        return V9X_FALSE;
    }
    *offset = pool_offset + heap_bytes + slot * share;
    *bytes = share;
    return V9X_TRUE;
}

/* D3DDECLTYPE's FLOAT1 to FLOAT4 and D3DCOLOR, the types a pre-transformed
 * vertex's plan is made of (v9x_vp_wide9_plan): the format, and how many
 * components it has. B8G8R8A8_UNORM is D3DCOLOR's byte order. */
#define V9X_HSW_FETCH_TYPES       5u
#define V9X_HSW_FETCH_TYPE_FLOAT4 3u
#define V9X_HSW_FETCH_TYPE_COLOR  4u

static const v9x_u16 v9x_hsw_fetch_formats[V9X_HSW_FETCH_TYPES] = {
    V9X_HSW_FMT_R32_FLOAT, V9X_HSW_FMT_R32G32_FLOAT,
    V9X_HSW_FMT_R32G32B32_FLOAT, V9X_HSW_FMT_R32G32B32A32_FLOAT,
    V9X_HSW_FMT_B8G8R8A8_UNORM
};
static const v9x_u8 v9x_hsw_fetch_components[V9X_HSW_FETCH_TYPES] = {
    1u, 2u, 3u, 4u, 4u
};

/* The plan's quads whose defaults are not (0, 0, 0, 1). */
#define V9X_HSW_FETCH_QUAD_DIFFUSE  1u
#define V9X_HSW_FETCH_QUAD_SPECULAR 2u
#define V9X_HSW_FETCH_QUAD_FOG      11u

/* VERTEX_ELEMENT_STATE's Source Element Offset, 11:0, of which
 * v9x_intel_hsw_vertex_elements takes 2047. */
#define V9X_HSW_FETCH_OFFSET_MAX 0x7fful

v9x_u16 v9x_intel_hsw_fetch_elements(
    v9x_u32 loaded, const v9x_u32 *offset, const v9x_u32 *type,
    struct v9x_hsw_vertex_element *elements)
{
    struct v9x_hsw_vertex_element *e;
    v9x_u32 quad;
    v9x_u32 have;
    v9x_u32 i;

    /* The VUE header, all zeros. */
    e = &elements[0];
    e->buffer = 0u;
    e->format = V9X_HSW_FMT_R32G32B32A32_FLOAT;
    e->offset = 0u;
    for (i = 0ul; i < 4ul; ++i) {
        e->component[i] = V9X_HSW_VFCOMP_STORE_0;
    }

    for (quad = 0ul; quad < V9X_HSW_FETCH_QUADS; ++quad) {
        e = &elements[1ul + quad];
        e->buffer = 0u;
        e->format = V9X_HSW_FMT_R32G32B32A32_FLOAT;
        e->offset = 0u;
        have = 0ul;
        if ((loaded & (1ul << quad)) != 0ul) {
            if (type[quad] >= V9X_HSW_FETCH_TYPES ||
                offset[quad] > V9X_HSW_FETCH_OFFSET_MAX) {
                return V9X_FALSE;
            }
            e->format = v9x_hsw_fetch_formats[type[quad]];
            e->offset = (v9x_u16)offset[quad];
            have = v9x_hsw_fetch_components[type[quad]];
        }
        for (i = 0ul; i < 4ul; ++i) {
            e->component[i] = i < have ? V9X_HSW_VFCOMP_STORE_SRC :
                              i == 3ul ? V9X_HSW_VFCOMP_STORE_1_FP
                                       : V9X_HSW_VFCOMP_STORE_0;
        }
    }

    if ((loaded & (1ul << V9X_HSW_FETCH_QUAD_DIFFUSE)) == 0ul) {
        for (i = 0ul; i < 3ul; ++i) {
            elements[1u + V9X_HSW_FETCH_QUAD_DIFFUSE].component[i] =
                V9X_HSW_VFCOMP_STORE_1_FP;
        }
    }

    /* Fog is x alone. Without its own element it is the specular's alpha:
     * a D3DCOLOR's fourth byte, a FLOAT4's fourth float, and otherwise the
     * 1 the missing alpha reads as. */
    e = &elements[1u + V9X_HSW_FETCH_QUAD_FOG];
    e->component[1] = V9X_HSW_VFCOMP_STORE_0;
    e->component[2] = V9X_HSW_VFCOMP_STORE_0;
    e->component[3] = V9X_HSW_VFCOMP_STORE_0;
    if ((loaded & (1ul << V9X_HSW_FETCH_QUAD_FOG)) == 0ul) {
        v9x_u32 from = offset[V9X_HSW_FETCH_QUAD_SPECULAR];
        v9x_u32 kind = (loaded & (1ul << V9X_HSW_FETCH_QUAD_SPECULAR)) != 0ul
                           ? type[V9X_HSW_FETCH_QUAD_SPECULAR]
                           : V9X_HSW_FETCH_TYPES;

        e->component[0] = V9X_HSW_VFCOMP_STORE_1_FP;
        if (kind == V9X_HSW_FETCH_TYPE_COLOR) {
            e->format = V9X_HSW_FMT_R8_UNORM;
            from += 3ul;
            e->component[0] = V9X_HSW_VFCOMP_STORE_SRC;
        } else if (kind == V9X_HSW_FETCH_TYPE_FLOAT4) {
            e->format = V9X_HSW_FMT_R32_FLOAT;
            from += 12ul;
            e->component[0] = V9X_HSW_VFCOMP_STORE_SRC;
        }
        if (e->component[0] == V9X_HSW_VFCOMP_STORE_SRC) {
            if (from > V9X_HSW_FETCH_OFFSET_MAX) {
                return V9X_FALSE;
            }
            e->offset = (v9x_u16)from;
        }
    }
    return V9X_TRUE;
}

/*
 * The band's compares on the floats' bits: less their sign they order as
 * integers, and infinities and NaN come out above every finite value, which
 * x87 compares do not give under Open Watcom (docs\decisions\
 * 2026-09-25-nan-detection-in-the-z-conversion.md).
 */
#define V9X_HSW_FETCH_MAGNITUDE 0x7ffffffful
#define V9X_HSW_FETCH_8192      0x46000000ul
#define V9X_HSW_FETCH_4096      0x45800000ul
#define V9X_HSW_FETCH_ONE       0x3f800000ul
#define V9X_HSW_FETCH_MINUS_0   0x80000000ul
#define V9X_HSW_FETCH_SPAN      8192.0f

/* Whether vertex positions span the limit in x or y. */
static int v9x_hsw_fetch_wide(const v9x_u32 *from, v9x_u32 vertices,
                              v9x_u32 step)
{
    float low[2];
    float high[2];
    v9x_u32 i;
    v9x_u32 axis;

    low[0] = high[0] = ((const float *)from)[0];
    low[1] = high[1] = ((const float *)from)[1];
    for (i = 1ul; i < vertices; ++i) {
        from += step;
        for (axis = 0ul; axis < 2ul; ++axis) {
            float value = ((const float *)from)[axis];

            if (value < low[axis]) {
                low[axis] = value;
            }
            if (value > high[axis]) {
                high[axis] = value;
            }
        }
    }
    return !(high[0] - low[0] < V9X_HSW_FETCH_SPAN &&
             high[1] - low[1] < V9X_HSW_FETCH_SPAN);
}

v9x_u16 v9x_intel_hsw_fetch_copy(v9x_u32 *to, const v9x_u32 *from,
                                 v9x_u32 vertices, v9x_u32 stride,
                                 float centre, int z_clip)
{
    const v9x_u32 *source = from;
    v9x_u32 step = stride / 4ul;
    v9x_u32 largest = 0ul;
    v9x_u32 i;
    v9x_u32 k;
    v9x_u32 bits;
    v9x_u16 answer = V9X_HSW_FETCH_COPIED;
    union {
        float value;
        v9x_u32 bits;
    } moved;

    /* Every vertex, whatever the answer: a draw to cut keeps the triangles
     * that need none, and they read these. */
    for (i = 0ul; i < vertices; ++i) {
        for (k = 0ul; k < 2ul; ++k) {
            moved.value = ((const float *)source)[k] + centre;
            /* The sign goes in a variable of its own: masking the union, Open
             * Watcom changes one byte in memory and loads all four back,
             * which waits for the store (docs\decisions\
             * 2026-12-22-haswell-depth-and-band-cut-profile.md). */
            bits = moved.bits;
            to[k] = bits;
            bits &= V9X_HSW_FETCH_MAGNITUDE;
            if (bits > largest) {
                largest = bits;
            }
        }
        if (z_clip && source[2] > V9X_HSW_FETCH_ONE &&
            source[2] != V9X_HSW_FETCH_MINUS_0) {
            answer = V9X_HSW_FETCH_CUT;
        }
        for (k = 2ul; k < step; ++k) {
            to[k] = source[k];
        }
        to += step;
        source += step;
    }
    /* All inside +/-4096: no two can be 8192 apart. */
    if (largest >= V9X_HSW_FETCH_8192 ||
        (largest >= V9X_HSW_FETCH_4096 && answer == V9X_HSW_FETCH_COPIED &&
         v9x_hsw_fetch_wide(from, vertices, step))) {
        return V9X_HSW_FETCH_CUT;
    }
    return answer;
}

/* A cache line of 16-bit indices, as dwords. */
#define V9X_HSW_FETCH_LINE_DWORDS 16ul

void v9x_intel_hsw_fetch_indices(v9x_u32 *to, const v9x_u16 *from,
                                 v9x_u32 count)
{
    v9x_u32 pairs = count / 2ul;
    v9x_u32 i;

    for (i = 0ul; i < pairs; ++i) {
        to[i] = (v9x_u32)from[2ul * i] | ((v9x_u32)from[2ul * i + 1ul] << 16);
    }
    if ((count & 1ul) != 0ul) {
        to[i++] = (v9x_u32)from[count - 1ul];
    }
    while ((i & (V9X_HSW_FETCH_LINE_DWORDS - 1ul)) != 0ul) {
        to[i++] = 0ul;
    }
}
