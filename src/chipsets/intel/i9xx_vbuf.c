/*
 * Gen3 vertices from a buffer (velocity9x\i9xx_vbuf.h): the packets, the
 * chip's own cull, and the copy that fills the buffer. 32-bit HAL and host
 * tests only.
 */
#include "velocity9x/i9xx_vbuf.h"

#if V9X_I9XX_TWO_UNITS

#define V9X_I9XX_VBUF_SIGN     ((v9x_u32)0x80000000ul)
#define V9X_I9XX_VBUF_INFINITY ((v9x_u32)0x7f800000ul)
#define V9X_I9XX_VBUF_ONE      ((v9x_u32)0x3f800000ul)

/* Dwords of the vertex the copy reads, V9X_R3D_VERTEX's. */
#define V9X_I9XX_VBUF_SOURCE_DWORDS 8u

v9x_status v9x_i9xx_build_vertex_buffer(v9x_u32 address,
                                        v9x_u32 vertex_dwords,
                                        v9x_u32 *stream, v9x_u32 capacity,
                                        v9x_u32 *written)
{
    if (written == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *written = 0ul;
    if (stream == 0 || (address & ~V9X_I9XX_S0_ADDRESS_MASK) != 0ul ||
        vertex_dwords == 0ul || vertex_dwords > V9X_I9XX_S1_DWORDS_MAX) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (capacity < V9X_I9XX_VBUF_STATE_DWORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }

    stream[0] = V9X_I9XX_3DSTATE_LOAD_STATE_IMM1 | V9X_I9XX_I1_LOAD_S0 |
                V9X_I9XX_I1_LOAD_S1 | 1ul;
    stream[1] = address;
    stream[2] = (vertex_dwords << V9X_I9XX_S1_WIDTH_SHIFT) |
                (vertex_dwords << V9X_I9XX_S1_PITCH_SHIFT);
    *written = V9X_I9XX_VBUF_STATE_DWORDS;
    return V9X_STATUS_OK;
}

v9x_status v9x_i9xx_build_sequential(v9x_u32 first, v9x_u32 count,
                                     v9x_u32 *stream, v9x_u32 capacity,
                                     v9x_u32 *written)
{
    if (written == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *written = 0ul;
    if (stream == 0 || count == 0ul || count > V9X_I9XX_VBUF_COUNT_MAX ||
        count % 3ul != 0ul || first > V9X_I9XX_VBUF_VERTICES_MAX - count) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (capacity < 2ul) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }

    stream[0] = V9X_I9XX_3DPRIMITIVE_INLINE | V9X_I9XX_PRIM3D_TRILIST |
                V9X_I9XX_PRIM3D_INDIRECT | count;
    stream[1] = first;
    *written = 2ul;
    return V9X_STATUS_OK;
}

v9x_status v9x_i9xx_build_indexed(const v9x_u16 *indices,
                                  v9x_u32 first_triangle, v9x_u32 triangles,
                                  v9x_u32 form, v9x_u32 rebase,
                                  v9x_u32 *stream, v9x_u32 capacity,
                                  v9x_u32 *written)
{
    v9x_u32 count;
    v9x_u32 triangle;
    v9x_u32 half = 0ul;         /* 16-bit halves written so far */
    v9x_u32 corner;

    if (written == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *written = 0ul;
    if (stream == 0 || triangles == 0ul || form > V9X_I9XX_VBUF_FAN ||
        triangles > V9X_I9XX_VBUF_COUNT_MAX / 3ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* With no indices a corner is its own number, which must fit 16 bits;
     * the last triangle's last corner is the highest. */
    if (indices == 0 &&
        (first_triangle > V9X_I9XX_VBUF_VERTICES_MAX ||
         (form == V9X_I9XX_VBUF_LIST
              ? (first_triangle + triangles) * 3ul
              : first_triangle + triangles + 2ul) >
             V9X_I9XX_VBUF_VERTICES_MAX)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    count = triangles * 3ul;
    if (capacity < 1ul + (count + 1ul) / 2ul) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }

    for (triangle = 0ul; triangle < triangles; ++triangle) {
        v9x_u32 at = first_triangle + triangle;
        v9x_u32 named[3];

        if (form == V9X_I9XX_VBUF_STRIP) {
            /* The odd triangle's last two swapped, as the core's own
             * walker (d3d_dp2.c): one winding for the whole strip, which
             * the chip's cull reads. */
            v9x_u32 odd = at & 1ul;

            named[0] = at;
            named[1] = at + 1ul + odd;
            named[2] = at + 2ul - odd;
        } else if (form == V9X_I9XX_VBUF_FAN) {
            /* The hub last, as the walker. */
            named[0] = at + 1ul;
            named[1] = at + 2ul;
            named[2] = 0ul;
        } else {
            named[0] = at * 3ul;
            named[1] = at * 3ul + 1ul;
            named[2] = at * 3ul + 2ul;
        }
        if (indices != 0) {
            named[0] = indices[named[0]];
            named[1] = indices[named[1]];
            named[2] = indices[named[2]];
        }
        for (corner = 0ul; corner < 3ul; ++corner) {
            if (named[corner] < rebase) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
            if ((half & 1ul) == 0ul) {
                stream[1ul + half / 2ul] = named[corner] - rebase;
            } else {
                stream[1ul + half / 2ul] |= (named[corner] - rebase) << 16;
            }
            ++half;
        }
    }
    stream[0] = V9X_I9XX_3DPRIMITIVE_INLINE | V9X_I9XX_PRIM3D_TRILIST |
                V9X_I9XX_PRIM3D_INDIRECT | V9X_I9XX_PRIM3D_ELTS | count;
    *written = 1ul + (count + 1ul) / 2ul;
    return V9X_STATUS_OK;
}

v9x_status v9x_i9xx_cull_state(v9x_u32 *stream, v9x_u32 written,
                               v9x_u32 cull)
{
    v9x_u32 index;

    if (stream == 0 || written < 6ul ||
        (cull != V9X_I9XX_S4_CULLMODE_CW &&
         cull != V9X_I9XX_S4_CULLMODE_CCW)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    /* The S2..S6 load ends the block, as the stencil's patch finds it. */
    index = written - 6ul;
    if (stream[index] != (V9X_I9XX_3DSTATE_LOAD_STATE_IMM1 |
                          V9X_I9XX_I1_LOAD_S2 | V9X_I9XX_I1_LOAD_S3 |
                          V9X_I9XX_I1_LOAD_S4 | V9X_I9XX_I1_LOAD_S5 |
                          V9X_I9XX_I1_LOAD_S6 | 4ul)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    stream[index + 3ul] =
        (stream[index + 3ul] & ~V9X_I9XX_S4_CULLMODE_MASK) | cull;
    return V9X_STATUS_OK;
}

v9x_u32 v9x_i9xx_copy_dwords(const struct v9x_i9xx_copy *copy)
{
    return V9X_I9XX_VERTEX_DWORDS + (copy->specular != 0ul ? 1ul : 0ul) +
           (copy->textured != 0ul ? 2ul : 0ul) +
           (copy->pairs != 0 ? 2ul : 0ul);
}

/* v9x_i9xx_float_in_span, here so the copy makes no call per vertex. */
#define V9X_I9XX_VBUF_OUTSIDE(bits, upper, lower) \
    (((bits) & V9X_I9XX_VBUF_SIGN) == 0ul \
         ? (bits) > (upper) \
         : ((lower) == 0ul || ((bits) & ~V9X_I9XX_VBUF_SIGN) > (lower)))
/* Not v9x_i9xx_float_finite. */
#define V9X_I9XX_VBUF_NOT_FINITE(bits) \
    (((bits) & ~V9X_I9XX_VBUF_SIGN) >= V9X_I9XX_VBUF_INFINITY)

/* A coordinate moved by the centre, as its bits. */
static v9x_u32 v9x_i9xx_vbuf_moved(v9x_u32 bits, float centre)
{
    union {
        v9x_u32 bits;
        float value;
    } moved;

    moved.bits = bits;
    moved.value += centre;
    return moved.bits;
}

v9x_u16 v9x_i9xx_copy_vertices(struct v9x_i9xx_copy *copy,
                               const v9x_u32 *source, v9x_u32 count,
                               volatile v9x_u32 *target)
{
    const v9x_u32 right = copy->band.right_bits;
    const v9x_u32 bottom = copy->band.bottom_bits;
    const v9x_u32 lower = copy->band.band_bits;
    const v9x_u32 *pairs = copy->pairs;
    const int moves = copy->centre != 0.0f;

    while (count-- != 0ul) {
        v9x_u32 x = source[0];
        v9x_u32 y = source[1];
        v9x_u32 z = source[2];
        v9x_u32 rhw = source[3];

        /* Moved first: the band is about where the chip is sent. An
         * infinity or a NaN stays one, and the band refuses it. */
        if (moves) {
            x = v9x_i9xx_vbuf_moved(x, copy->centre);
            y = v9x_i9xx_vbuf_moved(y, copy->centre);
        }
        if (V9X_I9XX_VBUF_OUTSIDE(x, right, lower) ||
            V9X_I9XX_VBUF_OUTSIDE(y, bottom, lower)) {
            return V9X_I9XX_COPY_BAND;
        }
        /* Unsigned, so a negative depth is past the limit too. */
        if (z > V9X_I9XX_VBUF_ONE) {
            z = v9x_i9xx_float_depth_edge(z);
            if (z > V9X_I9XX_VBUF_ONE) {
                return V9X_I9XX_COPY_Z;
            }
            ++copy->z_edged;
        }
        /* v9x_i9xx_float_positive_finite in one comparison: zero wraps. */
        if (rhw - 1ul >= V9X_I9XX_VBUF_INFINITY - 1ul) {
            return V9X_I9XX_COPY_RHW;
        }
        /* Ascending, one write each: the arena is write-combined. */
        *target++ = x;
        *target++ = y;
        *target++ = z;
        *target++ = rhw;
        *target++ = source[4];
        if (copy->specular != 0ul) {
            *target++ = source[5] | copy->specular_or;
        }
        if (copy->textured != 0ul) {
            v9x_u32 u = source[6];
            v9x_u32 v = source[7];

            if (V9X_I9XX_VBUF_NOT_FINITE(u)) {
                u = 0ul;
                ++copy->uv_zeroed;
            }
            if (V9X_I9XX_VBUF_NOT_FINITE(v)) {
                v = 0ul;
                ++copy->uv_zeroed;
            }
            *target++ = u;
            *target++ = v;
        }
        if (pairs != 0) {
            v9x_u32 u = pairs[0];
            v9x_u32 v = pairs[1];

            if (V9X_I9XX_VBUF_NOT_FINITE(u)) {
                u = 0ul;
                ++copy->uv_zeroed;
            }
            if (V9X_I9XX_VBUF_NOT_FINITE(v)) {
                v = 0ul;
                ++copy->uv_zeroed;
            }
            *target++ = u;
            *target++ = v;
            pairs += 2;
        }
        source += V9X_I9XX_VBUF_SOURCE_DWORDS;
    }
    return V9X_I9XX_COPY_OK;
}

/* The plan's quads and types (d3d_vp.h: V9X_VP_WIDE9_*, V9X_VP_TYPE_*). */
#define V9X_I9XX_VBUF_QUADS     12ul
#define V9X_I9XX_VBUF_QUAD_POS  0ul
#define V9X_I9XX_VBUF_QUAD_DIFF 1ul
#define V9X_I9XX_VBUF_QUAD_SPEC 2ul
#define V9X_I9XX_VBUF_QUAD_T0   3ul
#define V9X_I9XX_VBUF_QUAD_FOG  11ul
#define V9X_I9XX_VBUF_FLOAT4    3ul
#define V9X_I9XX_VBUF_D3DCOLOR  4ul
#define V9X_I9XX_VBUF_SETS_MAX  8ul

typedef union v9x_i9xx_vbuf_float {
    v9x_u32 bits;
    float value;
} V9X_I9XX_VBUF_FLOAT;

/*
 * A colour channel's float as a byte: [0, 1] to 0-255, rounded, NaN 0, as
 * the inline run's v9x_i9xx_shader_byte. Compared by bits, which order
 * NaN; and rounded by adding 1.5 * 2^23, after which the low bits of the
 * stored float are the whole number: a cast would pull in a runtime the
 * HAL does not link.
 */
static v9x_u32 v9x_i9xx_vbuf_byte(v9x_u32 bits)
{
    V9X_I9XX_VBUF_FLOAT whole;

    if (bits == 0ul || bits > V9X_I9XX_VBUF_INFINITY) {
        return 0ul;
    }
    if (bits >= V9X_I9XX_VBUF_ONE) {
        return 255ul;
    }
    whole.bits = bits;
    whole.value = whole.value * 255.0f + 12582912.0f;
    return whole.bits & 0xfful;
}

/* A colour element as the vertex's ARGB dword; a missing float is 0, or 1
 * for alpha. */
static v9x_u32 v9x_i9xx_vbuf_colour(const v9x_u32 *from, v9x_u32 type)
{
    if (type == V9X_I9XX_VBUF_D3DCOLOR) {
        return from[0];
    }
    return (v9x_i9xx_vbuf_byte(type >= 3ul ? from[3]
                                           : V9X_I9XX_VBUF_ONE) << 24) |
           (v9x_i9xx_vbuf_byte(from[0]) << 16) |
           ((type >= 1ul ? v9x_i9xx_vbuf_byte(from[1]) : 0ul) << 8) |
           (type >= 2ul ? v9x_i9xx_vbuf_byte(from[2]) : 0ul);
}

v9x_u16 v9x_i9xx_shader_copy_takes(const struct v9x_i9xx_shader_copy *copy)
{
    v9x_u32 quad;

    if (copy->stride < 16ul || (copy->stride & 3ul) != 0ul ||
        copy->sets > V9X_I9XX_VBUF_SETS_MAX ||
        (copy->fog_set != V9X_I9XX_COPY_NO_FOG &&
         copy->fog_set >= copy->sets) ||
        (copy->loaded & 1ul) == 0ul ||
        copy->offset[V9X_I9XX_VBUF_QUAD_POS] != 0ul ||
        copy->type[V9X_I9XX_VBUF_QUAD_POS] != V9X_I9XX_VBUF_FLOAT4) {
        return V9X_FALSE;
    }
    for (quad = 1ul; quad < V9X_I9XX_VBUF_QUADS; ++quad) {
        v9x_u32 type = copy->type[quad];
        v9x_u32 bytes;

        if ((copy->loaded & (1ul << quad)) == 0ul) {
            continue;
        }
        if (type == V9X_I9XX_VBUF_D3DCOLOR) {
            if (quad != V9X_I9XX_VBUF_QUAD_DIFF &&
                quad != V9X_I9XX_VBUF_QUAD_SPEC) {
                return V9X_FALSE;
            }
            bytes = 4ul;
        } else if (type <= V9X_I9XX_VBUF_FLOAT4) {
            bytes = 4ul * (type + 1ul);
        } else {
            return V9X_FALSE;
        }
        if ((copy->offset[quad] & 3ul) != 0ul ||
            copy->offset[quad] > copy->stride ||
            bytes > copy->stride - copy->offset[quad]) {
            return V9X_FALSE;
        }
    }
    return V9X_TRUE;
}

/* The fog factor's bits: its own element, else the specular's alpha, else
 * 1; not finite, 0. */
static v9x_u32 v9x_i9xx_vbuf_fog(const struct v9x_i9xx_shader_copy *copy,
                                 const v9x_u8 *source)
{
    V9X_I9XX_VBUF_FLOAT fog;
    v9x_u32 type = copy->type[V9X_I9XX_VBUF_QUAD_SPEC];

    fog.bits = V9X_I9XX_VBUF_ONE;
    if ((copy->loaded & (1ul << V9X_I9XX_VBUF_QUAD_FOG)) != 0ul) {
        fog.bits = *(const v9x_u32 *)(source +
                                      copy->offset[V9X_I9XX_VBUF_QUAD_FOG]);
    } else if ((copy->loaded & (1ul << V9X_I9XX_VBUF_QUAD_SPEC)) != 0ul) {
        const v9x_u32 *from = (const v9x_u32 *)(
            source + copy->offset[V9X_I9XX_VBUF_QUAD_SPEC]);

        if (type == V9X_I9XX_VBUF_D3DCOLOR) {
            fog.value = (float)(from[0] >> 24) / 255.0f;
        } else if (type == V9X_I9XX_VBUF_FLOAT4) {
            fog.bits = from[3];
        }
    }
    return V9X_I9XX_VBUF_NOT_FINITE(fog.bits) ? 0ul : fog.bits;
}

v9x_u16 v9x_i9xx_copy_shader_vertices(struct v9x_i9xx_shader_copy *copy,
                                      const v9x_u8 *source, v9x_u32 count,
                                      volatile v9x_u32 *target)
{
    const v9x_u32 right = copy->band.right_bits;
    const v9x_u32 bottom = copy->band.bottom_bits;
    const v9x_u32 lower = copy->band.band_bits;
    const v9x_u32 sets = copy->sets;

    for (; count != 0ul; --count, source += copy->stride) {
        const v9x_u32 *position = (const v9x_u32 *)source;
        v9x_u32 x = v9x_i9xx_vbuf_moved(position[0], copy->centre);
        v9x_u32 y = v9x_i9xx_vbuf_moved(position[1], copy->centre);
        v9x_u32 z = position[2];
        v9x_u32 rhw = position[3];
        v9x_u32 set;
        v9x_u32 k;
        v9x_u16 stop = V9X_I9XX_COPY_OK;

        if (V9X_I9XX_VBUF_OUTSIDE(x, right, lower) ||
            V9X_I9XX_VBUF_OUTSIDE(y, bottom, lower)) {
            stop = V9X_I9XX_COPY_BAND;
        } else if (z > V9X_I9XX_VBUF_ONE) {
            z = v9x_i9xx_float_depth_edge(z);
            if (z > V9X_I9XX_VBUF_ONE) {
                stop = V9X_I9XX_COPY_Z;
            } else {
                ++copy->z_edged;
            }
        }
        if (stop == V9X_I9XX_COPY_OK &&
            rhw - 1ul >= V9X_I9XX_VBUF_INFINITY - 1ul) {
            stop = V9X_I9XX_COPY_RHW;
        }
        if (stop != V9X_I9XX_COPY_OK) {
            if (copy->cut == 0ul) {
                return stop;
            }
            *target++ = 0ul;
            *target++ = 0ul;
            *target++ = 0ul;
            *target++ = V9X_I9XX_VBUF_ONE;
            for (k = 2ul + 4ul * sets; k != 0ul; --k) {
                *target++ = 0ul;
            }
            ++copy->unnamed;
            continue;
        }

        /* Ascending, one write each: the arena is write-combined. */
        *target++ = x;
        *target++ = y;
        *target++ = z;
        *target++ = rhw;
        *target++ = (copy->loaded & (1ul << V9X_I9XX_VBUF_QUAD_DIFF)) != 0ul
            ? v9x_i9xx_vbuf_colour(
                  (const v9x_u32 *)(source +
                                    copy->offset[V9X_I9XX_VBUF_QUAD_DIFF]),
                  copy->type[V9X_I9XX_VBUF_QUAD_DIFF])
            : 0xfffffffful;
        *target++ = (copy->loaded & (1ul << V9X_I9XX_VBUF_QUAD_SPEC)) != 0ul
            ? v9x_i9xx_vbuf_colour(
                  (const v9x_u32 *)(source +
                                    copy->offset[V9X_I9XX_VBUF_QUAD_SPEC]),
                  copy->type[V9X_I9XX_VBUF_QUAD_SPEC])
            : 0xff000000ul;
        for (set = 0ul; set < sets; ++set) {
            v9x_u32 quad = V9X_I9XX_VBUF_QUAD_T0 + set;
            v9x_u32 have = (copy->loaded & (1ul << quad)) != 0ul
                               ? copy->type[quad] + 1ul : 0ul;
            const v9x_u32 *from = (const v9x_u32 *)(source +
                                                    copy->offset[quad]);

            if (set == copy->fog_set) {
                *target++ = v9x_i9xx_vbuf_fog(copy, source);
                *target++ = 0ul;
                *target++ = 0ul;
                *target++ = V9X_I9XX_VBUF_ONE;
                continue;
            }
            for (k = 0ul; k < 4ul; ++k) {
                v9x_u32 value = k < have ? from[k]
                              : (k == 3ul ? V9X_I9XX_VBUF_ONE : 0ul);

                if (V9X_I9XX_VBUF_NOT_FINITE(value)) {
                    value = 0ul;
                    ++copy->uv_zeroed;
                }
                *target++ = value;
            }
        }
    }
    return V9X_I9XX_COPY_OK;
}

v9x_u16 v9x_i9xx_shader_list_sound(const struct v9x_i9xx_shader_copy *copy,
                                   const v9x_u8 *source, v9x_u32 count,
                                   const v9x_u16 *indices,
                                   v9x_u32 index_count)
{
    v9x_u32 n;

    for (n = 0ul; n < index_count; ++n) {
        const v9x_u32 *position;

        if (indices[n] >= count) {
            continue;
        }
        /* The rules of v9x_i9xx_copy_shader_vertices. */
        position = (const v9x_u32 *)(source + indices[n] * copy->stride);
        if (V9X_I9XX_VBUF_OUTSIDE(
                v9x_i9xx_vbuf_moved(position[0], copy->centre),
                copy->band.right_bits, copy->band.band_bits) ||
            V9X_I9XX_VBUF_OUTSIDE(
                v9x_i9xx_vbuf_moved(position[1], copy->centre),
                copy->band.bottom_bits, copy->band.band_bits) ||
            v9x_i9xx_float_depth_edge(position[2]) > V9X_I9XX_VBUF_ONE ||
            position[3] - 1ul >= V9X_I9XX_VBUF_INFINITY - 1ul) {
            return V9X_FALSE;
        }
    }
    return V9X_TRUE;
}

#endif /* V9X_I9XX_TWO_UNITS */
