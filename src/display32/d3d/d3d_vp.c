/*
 * Hardware vertex processing's chip-neutral front end (d3d_vp.h): DirectX
 * 9 declarations and the bytes of each stream a draw reads. Pure; host-
 * tested in tests\host\test_d3d_vp.c.
 */
#include "d3d_vp.h"

/* D3DVERTEXELEMENT9 is eight bytes: WORD Stream, WORD Offset, BYTE Type,
 * BYTE Method, BYTE Usage, BYTE UsageIndex (d3d9types.h). */
#define V9X_VP_ELEMENT_BYTES 8u

/* D3DDECL_END's stream. */
#define V9X_VP_END_STREAM 0xFFu

/* Bytes per D3DDECLTYPE, in its order (d3d9types.h): four floats, the
 * colour, UBYTE4, SHORT2 and 4, the normalised bytes and shorts, the two
 * 10-bit packings and the two half-float types. */
static const v9x_u8 v9x_vp_type_size[V9X_VP_TYPE_UNUSED] = {
    4u, 8u, 12u, 16u,
    4u,
    4u, 4u, 8u,
    4u, 4u, 8u, 4u, 8u,
    4u, 4u,
    4u, 8u
};

static v9x_u32 v9x_vp_read16(const v9x_u8 *at)
{
    return (v9x_u32)at[0] | ((v9x_u32)at[1] << 8);
}

static v9x_u32 v9x_vp_read32(const v9x_u8 *at)
{
    return (v9x_u32)at[0] | ((v9x_u32)at[1] << 8) |
           ((v9x_u32)at[2] << 16) | ((v9x_u32)at[3] << 24);
}

v9x_u32 v9x_vp_type_bytes(v9x_u32 type)
{
    if (type >= V9X_VP_TYPE_UNUSED) {
        return 0u;
    }
    return v9x_vp_type_size[type];
}

/* D3DFVF bits (d3d9types.h) and the element types and usages they
 * become (D3DDECLTYPE, D3DDECLUSAGE). */
#define V9X_VP_FVF_POSITION_MASK   0x400Eul
#define V9X_VP_FVF_XYZ             0x0002ul
#define V9X_VP_FVF_XYZRHW          0x0004ul
#define V9X_VP_FVF_XYZB1           0x0006ul
#define V9X_VP_FVF_XYZB5           0x000Eul
#define V9X_VP_FVF_XYZW            0x4002ul
#define V9X_VP_FVF_NORMAL          0x0010ul
#define V9X_VP_FVF_PSIZE           0x0020ul
#define V9X_VP_FVF_DIFFUSE         0x0040ul
#define V9X_VP_FVF_SPECULAR        0x0080ul
#define V9X_VP_FVF_TEXCOUNT_SHIFT  8u
#define V9X_VP_FVF_LASTBETA_UBYTE4 0x1000ul
#define V9X_VP_FVF_LASTBETA_COLOR  0x8000ul
#define V9X_VP_FVF_TEXSIZE_SHIFT   16u
#define V9X_VP_DT_FLOAT1   0u
#define V9X_VP_DT_FLOAT3   2u
#define V9X_VP_DT_FLOAT4   3u
#define V9X_VP_DT_D3DCOLOR 4u
#define V9X_VP_DT_UBYTE4   5u
#define V9X_VP_DU_POSITION     0u
#define V9X_VP_DU_BLENDWEIGHT  1u
#define V9X_VP_DU_BLENDINDICES 2u
#define V9X_VP_DU_NORMAL       3u
#define V9X_VP_DU_PSIZE        4u
#define V9X_VP_DU_TEXCOORD     5u
#define V9X_VP_DU_POSITIONT    9u
#define V9X_VP_DU_COLOR        10u

static void v9x_vp_fvf_element(V9X_VP_DECL *out, v9x_u32 *offset,
                               v9x_u32 type, v9x_u32 usage, v9x_u32 index)
{
    V9X_VP_ELEMENT *element = &out->elements[out->count++];

    element->stream = 0u;
    element->offset = (v9x_u16)*offset;
    element->type = (v9x_u8)type;
    element->method = V9X_VP_METHOD_DEFAULT;
    element->usage = (v9x_u8)usage;
    element->usage_index = (v9x_u8)index;
    *offset += v9x_vp_type_size[type];
    out->extent[0] = *offset;
    out->streams_used = 1ul;
}

v9x_u32 v9x_vp_fvf_decl(v9x_u32 fvf, V9X_VP_DECL *out)
{
    v9x_u32 position = fvf & V9X_VP_FVF_POSITION_MASK;
    v9x_u32 offset = 0u;
    v9x_u32 betas = 0u;
    v9x_u32 sets;
    v9x_u32 n;

    if (out == 0) {
        return V9X_VP_INVALID;
    }
    out->count = 0u;
    out->streams_used = 0ul;
    for (n = 0u; n < V9X_VP_STREAMS; ++n) {
        out->extent[n] = 0u;
    }

    if (position == V9X_VP_FVF_XYZ) {
        v9x_vp_fvf_element(out, &offset, V9X_VP_DT_FLOAT3,
                           V9X_VP_DU_POSITION, 0u);
    } else if (position == V9X_VP_FVF_XYZW) {
        v9x_vp_fvf_element(out, &offset, V9X_VP_DT_FLOAT4,
                           V9X_VP_DU_POSITION, 0u);
    } else if (position == V9X_VP_FVF_XYZRHW) {
        v9x_vp_fvf_element(out, &offset, V9X_VP_DT_FLOAT4,
                           V9X_VP_DU_POSITIONT, 0u);
    } else if (position >= V9X_VP_FVF_XYZB1 &&
               position <= V9X_VP_FVF_XYZB5) {
        /* XYZB1-5: one to five betas after the position; with a
         * LASTBETA flag the last is the blend indices, the rest the
         * weights (FLOAT1 to FLOAT4 by their count). */
        v9x_vp_fvf_element(out, &offset, V9X_VP_DT_FLOAT3,
                           V9X_VP_DU_POSITION, 0u);
        betas = (position - V9X_VP_FVF_XYZB1) / 2u + 1u;
        if ((fvf & (V9X_VP_FVF_LASTBETA_UBYTE4 |
                    V9X_VP_FVF_LASTBETA_COLOR)) != 0ul) {
            --betas;
        }
        if (betas > 4u) {
            return V9X_VP_UNSUPPORTED;
        }
        if (betas != 0u) {
            v9x_vp_fvf_element(out, &offset, V9X_VP_DT_FLOAT1 + betas - 1u,
                               V9X_VP_DU_BLENDWEIGHT, 0u);
        }
        if ((fvf & V9X_VP_FVF_LASTBETA_UBYTE4) != 0ul) {
            v9x_vp_fvf_element(out, &offset, V9X_VP_DT_UBYTE4,
                               V9X_VP_DU_BLENDINDICES, 0u);
        } else if ((fvf & V9X_VP_FVF_LASTBETA_COLOR) != 0ul) {
            v9x_vp_fvf_element(out, &offset, V9X_VP_DT_D3DCOLOR,
                               V9X_VP_DU_BLENDINDICES, 0u);
        }
    } else {
        return V9X_VP_UNSUPPORTED;
    }

    if ((fvf & V9X_VP_FVF_NORMAL) != 0ul) {
        v9x_vp_fvf_element(out, &offset, V9X_VP_DT_FLOAT3, V9X_VP_DU_NORMAL,
                           0u);
    }
    if ((fvf & V9X_VP_FVF_PSIZE) != 0ul) {
        v9x_vp_fvf_element(out, &offset, V9X_VP_DT_FLOAT1, V9X_VP_DU_PSIZE,
                           0u);
    }
    if ((fvf & V9X_VP_FVF_DIFFUSE) != 0ul) {
        v9x_vp_fvf_element(out, &offset, V9X_VP_DT_D3DCOLOR,
                           V9X_VP_DU_COLOR, 0u);
    }
    if ((fvf & V9X_VP_FVF_SPECULAR) != 0ul) {
        v9x_vp_fvf_element(out, &offset, V9X_VP_DT_D3DCOLOR,
                           V9X_VP_DU_COLOR, 1u);
    }
    /* Coordinate set n's size in bits 16 + 2n: 0 two floats, 1 three,
     * 2 four, 3 one (D3DFVF_TEXCOORDSIZEn). */
    sets = (fvf >> V9X_VP_FVF_TEXCOUNT_SHIFT) & 0xFul;
    if (sets > 8u) {
        return V9X_VP_UNSUPPORTED;
    }
    for (n = 0u; n < sets; ++n) {
        static const v9x_u32 type[4] = { 1u, 2u, 3u, 0u };

        v9x_vp_fvf_element(out, &offset,
                           type[(fvf >> (V9X_VP_FVF_TEXSIZE_SHIFT + 2u * n)) &
                                3ul],
                           V9X_VP_DU_TEXCOORD, n);
    }
    return V9X_VP_OK;
}

v9x_u32 v9x_vp_decl_parse(const v9x_u8 *payload, v9x_u32 bytes,
                          V9X_VP_DECL *out)
{
    v9x_u32 count;
    v9x_u32 index;
    v9x_u32 stream;

    if (payload == 0 || out == 0 || bytes < 4u) {
        return V9X_VP_INVALID;
    }
    count = v9x_vp_read32(payload);
    if (count > V9X_VP_ELEMENTS ||
        bytes - 4u < count * V9X_VP_ELEMENT_BYTES) {
        return V9X_VP_INVALID;
    }

    out->count = 0u;
    out->streams_used = 0ul;
    for (stream = 0u; stream < V9X_VP_STREAMS; ++stream) {
        out->extent[stream] = 0u;
    }

    for (index = 0u; index < count; ++index) {
        const v9x_u8 *at = payload + 4u + index * V9X_VP_ELEMENT_BYTES;
        V9X_VP_ELEMENT *element = &out->elements[out->count];
        v9x_u32 end;

        element->stream = (v9x_u16)v9x_vp_read16(at);
        element->offset = (v9x_u16)v9x_vp_read16(at + 2u);
        element->type = at[4];
        element->method = at[5];
        element->usage = at[6];
        element->usage_index = at[7];

        /* D3DDECL_END inside the count ends it: the count is the
         * runtime's, and the end marker is the declaration's own. */
        if (element->stream == V9X_VP_END_STREAM &&
            element->type == V9X_VP_TYPE_UNUSED) {
            break;
        }
        if (element->stream >= V9X_VP_STREAMS ||
            element->type >= V9X_VP_TYPE_UNUSED) {
            return V9X_VP_INVALID;
        }
        if (element->method != V9X_VP_METHOD_DEFAULT) {
            return V9X_VP_UNSUPPORTED;
        }

        end = (v9x_u32)element->offset + v9x_vp_type_size[element->type];
        if (end > out->extent[element->stream]) {
            out->extent[element->stream] = end;
        }
        out->streams_used |= 1ul << element->stream;
        ++out->count;
    }
    return V9X_VP_OK;
}

/*
 * D3DVSD tokens (d3d8types.h). The token type is bits 31:29. STREAM's
 * stream number is 3:0, with bit 28 for the tessellator's stream.
 * STREAMDATA loads register 4:0 with type 19:16, or with bit 28 set skips
 * 19:16 DWORDs (bytes when bit 27 is also set). CONSTMEM is followed by
 * count (28:25) registers of four DWORDs, and EXT by count (28:24) DWORDs.
 * STREAM, STREAMDATA and END were measured in 3DMark 2001 SE's
 * declarations on the t630 (2026-12-21); SKIP, CONSTMEM and EXT are
 * recalled.
 */
#define V9X_VP_VSD_TYPE(token)     ((token) >> 29)
#define V9X_VP_VSD_NOP             0u
#define V9X_VP_VSD_STREAM          1u
#define V9X_VP_VSD_STREAMDATA      2u
#define V9X_VP_VSD_TESSELLATOR     3u
#define V9X_VP_VSD_CONSTMEM        4u
#define V9X_VP_VSD_EXT             5u
#define V9X_VP_VSD_END             0xFFFFFFFFul
#define V9X_VP_VSD_STREAM_TESS     0x10000000ul
#define V9X_VP_VSD_STREAM_MASK     0x0000000Ful
#define V9X_VP_VSD_SKIP            0x10000000ul
#define V9X_VP_VSD_SKIP_BYTES      0x08000000ul
#define V9X_VP_VSD_DATA_TYPE(t)    (((t) >> 16) & 0xFul)
#define V9X_VP_VSD_REGISTER(t)     ((t) & 0x1Ful)
#define V9X_VP_VSD_CONST_COUNT(t)  (((t) >> 25) & 0xFul)
#define V9X_VP_VSD_EXT_COUNT(t)    (((t) >> 24) & 0x1Ful)

/* DirectX 8's input registers (v0-v15) and its eight D3DVSDT types,
 * which are D3DDECLTYPE's first eight. */
#define V9X_VP_DX8_REGISTERS 16u
#define V9X_VP_DX8_TYPES     8u

v9x_u32 v9x_vp_decl_parse_dx8(const v9x_u8 *tokens, v9x_u32 bytes,
                              V9X_VP_DECL *out, v9x_u32 *constants)
{
    v9x_u32 words;
    v9x_u32 at = 0u;
    v9x_u32 stream = V9X_VP_NONE;
    v9x_u32 position = 0u;
    v9x_u32 index;

    if (tokens == 0 || out == 0 || constants == 0) {
        return V9X_VP_INVALID;
    }
    words = bytes / 4u;
    out->count = 0u;
    out->streams_used = 0ul;
    for (index = 0u; index < V9X_VP_STREAMS; ++index) {
        out->extent[index] = 0u;
    }
    *constants = 0u;

    while (at < words) {
        v9x_u32 token = v9x_vp_read32(tokens + at * 4u);
        v9x_u32 kind;

        ++at;
        if (token == V9X_VP_VSD_END) {
            return V9X_VP_OK;
        }
        kind = V9X_VP_VSD_TYPE(token);

        if (kind == V9X_VP_VSD_NOP) {
            continue;
        }
        if (kind == V9X_VP_VSD_STREAM) {
            if ((token & V9X_VP_VSD_STREAM_TESS) != 0ul) {
                return V9X_VP_UNSUPPORTED;
            }
            stream = token & V9X_VP_VSD_STREAM_MASK;
            if (token != (((v9x_u32)V9X_VP_VSD_STREAM << 29) | stream)) {
                return V9X_VP_INVALID;
            }
            position = 0u;
            continue;
        }
        if (kind == V9X_VP_VSD_STREAMDATA) {
            V9X_VP_ELEMENT *element;
            v9x_u32 type;
            v9x_u32 reg;
            v9x_u32 end;

            if (stream == V9X_VP_NONE) {
                return V9X_VP_INVALID;
            }
            if ((token & V9X_VP_VSD_SKIP) != 0ul) {
                position += (token & V9X_VP_VSD_SKIP_BYTES) != 0ul
                                ? V9X_VP_VSD_DATA_TYPE(token)
                                : V9X_VP_VSD_DATA_TYPE(token) * 4u;
                continue;
            }
            type = V9X_VP_VSD_DATA_TYPE(token);
            reg = V9X_VP_VSD_REGISTER(token);
            if (type >= V9X_VP_DX8_TYPES || reg >= V9X_VP_DX8_REGISTERS ||
                out->count >= V9X_VP_ELEMENTS) {
                return V9X_VP_INVALID;
            }
            element = &out->elements[out->count];
            element->stream = (v9x_u16)stream;
            element->offset = (v9x_u16)position;
            element->type = (v9x_u8)type;
            element->method = V9X_VP_METHOD_DEFAULT;
            element->usage = V9X_VP_USAGE_REGISTER;
            element->usage_index = (v9x_u8)reg;
            end = position + v9x_vp_type_size[type];
            if (end > out->extent[stream]) {
                out->extent[stream] = end;
            }
            out->streams_used |= 1ul << stream;
            position = end;
            ++out->count;
            continue;
        }
        if (kind == V9X_VP_VSD_TESSELLATOR) {
            return V9X_VP_UNSUPPORTED;
        }
        if (kind == V9X_VP_VSD_CONSTMEM) {
            v9x_u32 count = V9X_VP_VSD_CONST_COUNT(token);

            if (words - at < count * 4u) {
                return V9X_VP_INVALID;
            }
            *constants += count;
            at += count * 4u;
            continue;
        }
        if (kind == V9X_VP_VSD_EXT) {
            v9x_u32 count = V9X_VP_VSD_EXT_COUNT(token);

            if (words - at < count) {
                return V9X_VP_INVALID;
            }
            at += count;
            continue;
        }
        return V9X_VP_INVALID;
    }
    /* No END within the bytes given. */
    return V9X_VP_INVALID;
}

/* The fetch's offsets are MUBUF's 12 bits; a vertex longer than that is
 * left to the CPU. */
#define V9X_VP_FETCH_OFFSET_MAX 0x00000FFFul

/* One quad fetched from offset as type. */
static void v9x_vp_plan_quad(V9X_VP_WIDE9_PLAN *plan, v9x_u32 quad,
                             v9x_u32 offset, v9x_u32 type)
{
    plan->loaded |= 1ul << quad;
    plan->offset[quad] = offset;
    plan->type[quad] = type;
}

/* A colour's type: a D3DCOLOR (0 floats, an FVF's) or 1-4 floats. */
static v9x_u32 v9x_vp_colour_type(v9x_u32 floats)
{
    return floats == 0u ? V9X_VP_TYPE_D3DCOLOR
                        : V9X_VP_TYPE_FLOAT1 + floats - 1u;
}

v9x_u32 v9x_vp_wide9_plan(const V9X_DP2_FVF *layout,
                          const v9x_u32 sets[V9X_VP_WIDE9_SETS],
                          V9X_VP_WIDE9_PLAN *plan)
{
    v9x_u32 n;

    if (layout == 0 || sets == 0 || plan == 0) {
        return V9X_VP_INVALID;
    }
    if (layout->stride > V9X_VP_FETCH_OFFSET_MAX ||
        layout->diffuse_floats > 4u || layout->specular_floats > 4u) {
        return V9X_VP_UNSUPPORTED;
    }
    plan->loaded = 0ul;
    plan->stride = layout->stride;
    for (n = 0u; n < V9X_VP_WIDE9_QUADS; ++n) {
        plan->offset[n] = 0u;
        plan->type[n] = V9X_VP_TYPE_UNUSED;
    }

    /* XYZRHW leads every layout the core accepts (v9x_dp2_fvf_layout,
     * v9x_dp2_decl_layout). */
    v9x_vp_plan_quad(plan, V9X_VP_WIDE9_POSITION, 0u, V9X_VP_TYPE_FLOAT4);
    if (layout->diffuse != V9X_DP2_FVF_ABSENT) {
        v9x_vp_plan_quad(plan, V9X_VP_WIDE9_DIFFUSE, layout->diffuse,
                         v9x_vp_colour_type(layout->diffuse_floats));
    }
    if (layout->specular != V9X_DP2_FVF_ABSENT) {
        v9x_vp_plan_quad(plan, V9X_VP_WIDE9_SPECULAR, layout->specular,
                         v9x_vp_colour_type(layout->specular_floats));
    }
    if (layout->fog != V9X_DP2_FVF_ABSENT) {
        v9x_vp_plan_quad(plan, V9X_VP_WIDE9_FOG, layout->fog,
                         V9X_VP_TYPE_FLOAT1);
    }

    /* Each coordinate quad by its stage's set, as the CPU reads it: a set
     * past the layout's, or one it does not hold, is the default; past
     * four floats only the first four are read. */
    for (n = 0u; n < V9X_VP_WIDE9_SETS; ++n) {
        v9x_u32 s = sets[n];
        v9x_u32 floats;

        if (s >= layout->tex_sets || s >= V9X_VP_WIDE9_SETS ||
            layout->tex[s] == V9X_DP2_FVF_ABSENT ||
            layout->tex_floats[s] == 0u) {
            continue;
        }
        floats = layout->tex_floats[s] > 4u ? 4u : layout->tex_floats[s];
        v9x_vp_plan_quad(plan, V9X_VP_WIDE9_T0 + n, layout->tex[s],
                         V9X_VP_TYPE_FLOAT1 + floats - 1u);
    }
    return V9X_VP_OK;
}

/* The largest vertex span 16-bit indices can name. */
#define V9X_VP_INDEX16_SPAN 0x10000ul
/* v9x_dp2_draw's limit on primitives in one draw. */
#define V9X_VP_DRAW_MAX_PRIMITIVES 0x00fffffful

/* Index at of the draw's index buffer, as stored. */
static v9x_u32 v9x_vp_index_at(const V9X_DP2_DRAW *draw, v9x_u32 at)
{
    const v9x_u8 *p = draw->indices + at * draw->index_bytes;

    if (draw->index_bytes == 4u) {
        return (v9x_u32)p[0] | ((v9x_u32)p[1] << 8) |
               ((v9x_u32)p[2] << 16) | ((v9x_u32)p[3] << 24);
    }
    return (v9x_u32)p[0] | ((v9x_u32)p[1] << 8);
}

/*
 * The lowest and highest index of span indices from the draw's first, as
 * stored, each checked as the walker's v9x_dp2_draw_number checks it:
 * vertex number = index + base, within the pool. A negative base takes
 * *below off; a positive one adds *above, so an index must be under
 * vertex_count - above. V9X_VP_INVALID for a draw the walker finds
 * malformed.
 *
 * Every index is within those bounds exactly when the lowest and highest
 * are, so the loop only finds the two, one loop per index size: a call
 * per index (v9x_vp_index_at) with this and the copy after it was 15.7 %
 * of 3DMark03 on the t630 under hardware vertex processing
 * (docs\decisions\2026-12-21-gcn-hwvp-claim-first-3dmark03.md). The
 * indices are read as little-endian words, which x86, the one target
 * and host, stores them as.
 */
static v9x_u32 v9x_vp_index_span(const V9X_DP2_DRAW *draw, v9x_u32 span,
                                 v9x_u32 *low, v9x_u32 *high,
                                 v9x_u32 *below, v9x_u32 *above)
{
    v9x_u32 limit;
    v9x_u32 i;

    *low = 0xffffffffu;
    *high = 0u;
    *below = 0u;
    *above = 0u;
    if ((draw->index_bytes != 2u && draw->index_bytes != 4u) ||
        draw->first > draw->index_count ||
        span > draw->index_count - draw->first) {
        return V9X_VP_INVALID;
    }
    if (draw->base < 0l) {
        *below = (v9x_u32)(-(draw->base + 1l)) + 1u;
        limit = draw->vertex_count;
        if (limit > 0xffffffffu - *below) {
            limit = 0xffffffffu;
        } else {
            limit += *below;
        }
    } else {
        *above = (v9x_u32)draw->base;
        if (*above >= draw->vertex_count) {
            return V9X_VP_INVALID;
        }
        limit = draw->vertex_count - *above;
    }
    if (draw->index_bytes == 2u) {
        const v9x_u16 *p = (const v9x_u16 *)draw->indices + draw->first;
        v9x_u32 lo = 0xffffu;
        v9x_u32 hi = 0u;

        for (i = 0u; i < span; ++i) {
            v9x_u32 raw = p[i];

            if (raw < lo) {
                lo = raw;
            }
            if (raw > hi) {
                hi = raw;
            }
        }
        *low = lo;
        *high = hi;
    } else {
        const v9x_u32 *p = (const v9x_u32 *)draw->indices + draw->first;
        v9x_u32 lo = 0xffffffffu;
        v9x_u32 hi = 0u;

        for (i = 0u; i < span; ++i) {
            v9x_u32 raw = p[i];

            if (raw < lo) {
                lo = raw;
            }
            if (raw > hi) {
                hi = raw;
            }
        }
        *low = lo;
        *high = hi;
    }
    if (span != 0u && (*low < *below || *high >= limit)) {
        return V9X_VP_INVALID;
    }
    return V9X_VP_OK;
}

/* span indices from the draw's first, less low, into out. */
static void v9x_vp_index_rebase(const V9X_DP2_DRAW *draw, v9x_u32 span,
                                v9x_u32 low, v9x_u16 *out)
{
    v9x_u32 i;

    if (draw->index_bytes == 2u) {
        const v9x_u16 *p = (const v9x_u16 *)draw->indices + draw->first;

        for (i = 0u; i < span; ++i) {
            out[i] = (v9x_u16)(p[i] - low);
        }
        return;
    }
    {
        const v9x_u32 *p = (const v9x_u32 *)draw->indices + draw->first;

        for (i = 0u; i < span; ++i) {
            out[i] = (v9x_u16)(p[i] - low);
        }
    }
}

/*
 * The draw as the GPU draws it: its own primitive, its vertex range and
 * its indices rebased to that range, in their own order. A strip or fan
 * stays one (the VGT makes its triangles as Direct3D does), so nothing is
 * rebuilt into a list.
 *
 * This replaces two passes of the core's walker over every corner, each
 * with a callback and a divide, which with the depth check were 27-32 % of
 * 3DMark03's shader tests on the t630 (docs\decisions\2026-12-21-gcn-
 * 3dmark03-where-the-frame-goes.md). The range is found from the indices,
 * not taken from DRAWINDEXEDPRIMITIVE2's MinIndex and NumVertices, which
 * Direct3D calls hints. Every vertex number is checked as the walker's
 * v9x_dp2_draw_number checks it, so a draw the walker finds malformed is
 * malformed here.
 */

v9x_u32 v9x_vp_fetch_draw(const V9X_DP2_DRAW *draw, v9x_u16 *indices,
                          v9x_u32 max_indices, V9X_VP_FETCH_DRAW *out)
{
    v9x_u32 span;
    v9x_u32 below = 0u;
    v9x_u32 above = 0u;
    v9x_u32 low = 0xffffffffu;
    v9x_u32 high = 0u;

    if (draw == 0 || out == 0 || draw->vertex_stride == 0u) {
        return V9X_VP_INVALID;
    }
    if (draw->primitive != V9X_D3DPT_TRIANGLELIST &&
        draw->primitive != V9X_D3DPT_TRIANGLESTRIP &&
        draw->primitive != V9X_D3DPT_TRIANGLEFAN) {
        return V9X_VP_UNSUPPORTED;
    }
    if (draw->count == 0u) {
        return V9X_VP_EMPTY;
    }
    if (draw->count > V9X_VP_DRAW_MAX_PRIMITIVES) {
        return V9X_VP_INVALID;
    }
    span = draw->primitive == V9X_D3DPT_TRIANGLELIST ? 3u * draw->count
                                                     : draw->count + 2u;
    out->primitive = draw->primitive;
    out->triangles = draw->count;
    out->index_count = 0u;
    out->point_corners = 0u;

    /* Without indices: vertices first to first + span - 1, in order. */
    if (draw->indices == 0) {
        if (draw->first >= draw->vertex_count ||
            span > draw->vertex_count - draw->first) {
            return V9X_VP_INVALID;
        }
        out->first = draw->first;
        out->vertices = span;
        return V9X_VP_OK;
    }

    if (v9x_vp_index_span(draw, span, &low, &high, &below, &above) !=
        V9X_VP_OK) {
        return V9X_VP_INVALID;
    }
    out->first = low - below + above;
    out->vertices = high - low + 1u;
    if (out->vertices > V9X_VP_INDEX16_SPAN || indices == 0 ||
        span > max_indices) {
        return V9X_VP_UNSUPPORTED;
    }
    v9x_vp_index_rebase(draw, span, low, indices);
    out->index_count = span;
    return V9X_VP_OK;
}

/* A point's two triangles, by corner: 0 top left, 1 top right, 2 bottom
 * left, 3 bottom right (corner bit 0 right, bit 1 bottom). */
static const v9x_u8 v9x_vp_point_corners[V9X_VP_POINT_INDICES] = {
    0u, 1u, 2u, 2u, 1u, 3u
};

v9x_u32 v9x_vp_point_piece(v9x_u32 left, v9x_u32 max_indices)
{
    v9x_u32 most = max_indices / V9X_VP_POINT_INDICES;

    if (most > V9X_VP_POINT_SPAN) {
        most = V9X_VP_POINT_SPAN;
    }
    if (most == 0u) {
        most = 1u;
    }
    return left < most ? left : most;
}

v9x_u32 v9x_vp_fetch_points_lines(const V9X_DP2_DRAW *draw,
                                  v9x_u16 *indices, v9x_u32 max_indices,
                                  V9X_VP_FETCH_DRAW *out)
{
    v9x_u32 span;
    v9x_u32 below = 0u;
    v9x_u32 above = 0u;
    v9x_u32 low;
    v9x_u32 high;
    v9x_u32 i;
    v9x_u32 c;
    int points;

    if (draw == 0 || out == 0 || draw->vertex_stride == 0u) {
        return V9X_VP_INVALID;
    }
    if (draw->primitive != V9X_D3DPT_POINTLIST &&
        draw->primitive != V9X_D3DPT_LINELIST &&
        draw->primitive != V9X_D3DPT_LINESTRIP) {
        return V9X_VP_UNSUPPORTED;
    }
    if (draw->count == 0u) {
        return V9X_VP_EMPTY;
    }
    if (draw->count > V9X_VP_DRAW_MAX_PRIMITIVES) {
        return V9X_VP_INVALID;
    }
    points = draw->primitive == V9X_D3DPT_POINTLIST;
    span = points ? draw->count
                  : (draw->primitive == V9X_D3DPT_LINELIST
                         ? 2u * draw->count : draw->count + 1u);
    out->primitive = points ? V9X_D3DPT_TRIANGLELIST : draw->primitive;
    out->triangles = points ? 2u * draw->count : draw->count;
    out->index_count = 0u;
    out->point_corners = points ? 1u : 0u;

    if (draw->indices == 0) {
        if (draw->first >= draw->vertex_count ||
            span > draw->vertex_count - draw->first) {
            return V9X_VP_INVALID;
        }
        low = draw->first;
        high = draw->first + span - 1u;
        out->first = draw->first;
    } else {
        if (v9x_vp_index_span(draw, span, &low, &high, &below, &above) !=
            V9X_VP_OK) {
            return V9X_VP_INVALID;
        }
        out->first = low - below + above;
    }
    out->vertices = high - low + 1u;

    /* Lines: the draw's own, its indices rebased as a triangle draw's. */
    if (!points) {
        if (draw->indices == 0) {
            return V9X_VP_OK;
        }
        if (out->vertices > V9X_VP_INDEX16_SPAN || indices == 0 ||
            span > max_indices) {
            return V9X_VP_UNSUPPORTED;
        }
        v9x_vp_index_rebase(draw, span, low, indices);
        out->index_count = span;
        return V9X_VP_OK;
    }

    /* Points: six indices each, vertex * 8 + corner. */
    if (out->vertices > V9X_VP_POINT_SPAN || indices == 0 ||
        span > max_indices / V9X_VP_POINT_INDICES) {
        return V9X_VP_UNSUPPORTED;
    }
    for (i = 0u; i < span; ++i) {
        v9x_u32 v = draw->indices != 0
                        ? v9x_vp_index_at(draw, draw->first + i) - low
                        : i;

        for (c = 0u; c < V9X_VP_POINT_INDICES; ++c) {
            indices[V9X_VP_POINT_INDICES * i + c] =
                (v9x_u16)(v * V9X_VP_POINT_STEP + v9x_vp_point_corners[c]);
        }
    }
    out->index_count = V9X_VP_POINT_INDICES * span;
    return V9X_VP_OK;
}

/* A map entry: its generation in the high half, the new vertex in the
 * low. */
#define V9X_VP_COMPACT_GENERATIONS 0xffffu

v9x_u32 v9x_vp_compact(v9x_u16 *indices, v9x_u32 count, v9x_u32 shift,
                       v9x_u32 *map, v9x_u32 map_size,
                       v9x_u32 *generation, v9x_u16 *order,
                       v9x_u32 max_unique, v9x_u32 *unique)
{
    v9x_u32 low_mask = (1u << shift) - 1u;
    v9x_u32 stamp;
    v9x_u32 found = 0u;
    v9x_u32 i;

    if (indices == 0 || map == 0 || generation == 0 || order == 0 ||
        unique == 0 || max_unique > 0x10000u) {
        return V9X_VP_INVALID;
    }
    if (*generation >= V9X_VP_COMPACT_GENERATIONS) {
        for (i = 0u; i < map_size; ++i) {
            map[i] = 0u;
        }
        *generation = 0u;
    }
    stamp = ++*generation;
    for (i = 0u; i < count; ++i) {
        v9x_u32 vertex = (v9x_u32)indices[i] >> shift;
        v9x_u32 entry;

        if (vertex >= map_size) {
            return V9X_VP_UNSUPPORTED;
        }
        entry = map[vertex];
        if ((entry >> 16) != stamp) {
            if (found >= max_unique) {
                return V9X_VP_UNSUPPORTED;
            }
            order[found] = (v9x_u16)vertex;
            entry = (stamp << 16) | found;
            map[vertex] = entry;
            ++found;
        }
        indices[i] = (v9x_u16)(((entry & 0xffffu) << shift) |
                               ((v9x_u32)indices[i] & low_mask));
    }
    *unique = found;
    return V9X_VP_OK;
}

v9x_u32 v9x_vp_prim_vertices(v9x_u32 type, v9x_u32 primitives)
{
    if (primitives == 0u) {
        return 0u;
    }
    switch (type) {
    case V9X_VP_PRIM_POINTLIST:
        return primitives;
    case V9X_VP_PRIM_LINELIST:
        return primitives * 2u;
    case V9X_VP_PRIM_LINESTRIP:
        return primitives + 1u;
    case V9X_VP_PRIM_TRIANGLELIST:
        return primitives * 3u;
    case V9X_VP_PRIM_TRIANGLESTRIP:
    case V9X_VP_PRIM_TRIANGLEFAN:
        return primitives + 2u;
    default:
        return 0u;
    }
}

/*
 * One stream's range. The arithmetic is checked in 32 bits at each step:
 * first * stride, the offset added, and the span after it can each pass
 * 4 GiB for a hostile record, and a wrapped start would copy the wrong
 * bytes rather than none.
 */
static v9x_u32 v9x_vp_stream_range(const V9X_VP_STREAM *stream,
                                   v9x_u32 extent, v9x_s32 first,
                                   v9x_u32 vertices, V9X_VP_RANGE *range)
{
    v9x_u32 start;
    v9x_u32 span;
    v9x_u32 skip;

    if (stream->stride == 0u) {
        /* Every vertex reads the same bytes: one record, no bias. */
        start = stream->offset;
        span = extent;
        range->bias_vertices = 0u;
        range->vertices = 1u;
    } else {
        if (first < 0l) {
            return V9X_VP_OUTSIDE;
        }
        if ((v9x_u32)first > 0xFFFFFFFFul / stream->stride) {
            return V9X_VP_OUTSIDE;
        }
        skip = (v9x_u32)first * stream->stride;
        if (skip > 0xFFFFFFFFul - stream->offset) {
            return V9X_VP_OUTSIDE;
        }
        start = stream->offset + skip;
        if (vertices - 1u > (0xFFFFFFFFul - extent) / stream->stride) {
            return V9X_VP_OUTSIDE;
        }
        span = (vertices - 1u) * stream->stride + extent;
        range->bias_vertices = (v9x_u32)first;
        range->vertices = vertices;
    }

    if (start >= stream->buffer_bytes) {
        return V9X_VP_OUTSIDE;
    }
    /* Past the end is cut: the fetch's bound reads zeros there, where
     * Direct3D leaves the result undefined. */
    if (span > stream->buffer_bytes - start) {
        span = stream->buffer_bytes - start;
    }
    range->used = 1u;
    range->from = start;
    range->bytes = span;
    return V9X_VP_OK;
}

v9x_u32 v9x_vp_draw_ranges(const V9X_VP_DECL *decl,
                           const V9X_VP_STREAM streams[V9X_VP_STREAMS],
                           v9x_s32 first, v9x_u32 vertices,
                           V9X_VP_RANGE ranges[V9X_VP_STREAMS])
{
    v9x_u32 index;
    v9x_u32 result;

    if (decl == 0 || streams == 0 || ranges == 0) {
        return V9X_VP_INVALID;
    }
    for (index = 0u; index < V9X_VP_STREAMS; ++index) {
        ranges[index].used = 0u;
        ranges[index].from = 0u;
        ranges[index].bytes = 0u;
        ranges[index].bias_vertices = 0u;
        ranges[index].vertices = 0u;
    }
    if (vertices == 0u) {
        return V9X_VP_EMPTY;
    }

    for (index = 0u; index < V9X_VP_STREAMS; ++index) {
        if ((decl->streams_used & (1ul << index)) == 0ul) {
            continue;
        }
        if (streams[index].bound == 0u) {
            return V9X_VP_UNBOUND;
        }
        result = v9x_vp_stream_range(&streams[index], decl->extent[index],
                                     first, vertices, &ranges[index]);
        if (result != V9X_VP_OK) {
            return result;
        }
    }
    return V9X_VP_OK;
}

/* DP2 records the state keeps (d3dhal.h; d3d_dp2.h's V9X_DP2OP_*). DX8's
 * vertex shader records name a shader whose declaration the state keeps
 * in the same slots as DX9's declarations: no runtime sends both kinds
 * to one context. */
#define V9X_VP_OP_CREATESHADER      45u
#define V9X_VP_OP_DELETESHADER      46u
#define V9X_VP_OP_SETSHADER         47u
#define V9X_VP_OP_SETSTREAMSOURCE   49u
#define V9X_VP_OP_SETSTREAMSOURCEUM 50u
#define V9X_VP_OP_SETINDICES        51u
#define V9X_VP_OP_CREATEDECL        71u
#define V9X_VP_OP_DELETEDECL        72u
#define V9X_VP_OP_SETDECL           73u
#define V9X_VP_OP_SETSTREAMSOURCE2  80u
#define V9X_VP_OP_SETVSCONST        48u
#define V9X_VP_OP_SETVSCONSTI       77u
#define V9X_VP_OP_SETVSCONSTB       83u
#define V9X_VP_OP_CREATEFUNC        74u
#define V9X_VP_OP_DELETEFUNC        75u
#define V9X_VP_OP_SETFUNC           76u
#define V9X_VP_OP_TEXTURESTAGESTATE 16u
/* D3DTEXTURESTAGESTATETYPE (d3d9types.h). */
#define V9X_VP_TSS_TEXCOORDINDEX          11u
#define V9X_VP_TSS_TEXTURETRANSFORMFLAGS  24u
/* CREATEVERTEXSHADERFUNC's {handle, size}; SETVERTEXSHADERCONST's
 * {register, count}. */
#define V9X_VP_FUNC_HEAD  8u
#define V9X_VP_CONST_HEAD 8u

/* Fixed record sizes: D3DHAL_DP2SETSTREAMSOURCE {stream, handle,
 * stride}, ...UM {stream, stride}, SETINDICES {handle, stride},
 * SETSTREAMSOURCE2 {stream, handle, offset, stride}, and the one-DWORD
 * handle records. CREATEVERTEXSHADERDECL is {handle, count} and count
 * elements. */
#define V9X_VP_SS_BYTES   12u
#define V9X_VP_SSUM_BYTES 8u
#define V9X_VP_SI_BYTES   8u
#define V9X_VP_SS2_BYTES  16u
#define V9X_VP_DECL_HEAD  8u

/* "A legacy FVF handle or a DX9 declaration handle. Bit 0 is set for DX9
 * declaration" (d3dhal.h, SETVERTEXSHADERDECL). */
#define V9X_VP_DECL_HANDLE_BIT 1ul

/*
 * The next serial or version, from one count over every state. The
 * caches these key (d3d_core.c's programs, the engine's code and
 * constant block) tell states apart by address, and a new device's state
 * is often put where the last one's was: counted from 1 per state, its
 * first shader was taken for the last device's first (the t630,
 * 2026-12-23). The HAL's data is one copy for all processes, so neither
 * is another program's taken. Kept below the ranges d3d_core.c gives its
 * own serials (V9X_D3D_FF9_SERIAL_FIRST on).
 */
#define V9X_VP_SERIAL_LAST 0x7ffffffful

static v9x_u32 v9x_vp_serials;

static v9x_u32 v9x_vp_next_serial(void)
{
    v9x_vp_serials = v9x_vp_serials >= V9X_VP_SERIAL_LAST
                         ? 1ul : v9x_vp_serials + 1ul;
    return v9x_vp_serials;
}

void v9x_vp_state_init(V9X_VP_STATE *state)
{
    v9x_u32 index;

    for (index = 0u; index < V9X_VP_STREAMS; ++index) {
        state->stream_handle[index] = 0u;
        state->streams[index].bound = 0u;
        state->streams[index].buffer_bytes = 0u;
        state->streams[index].offset = 0u;
        state->streams[index].stride = 0u;
    }
    state->stream_user = 0ul;
    state->index_handle = 0u;
    state->index_bytes = 0u;
    for (index = 0u; index < V9X_VP_DECLS; ++index) {
        state->decl_handle[index] = 0u;
        state->decl_parsed[index] = 0u;
        state->decls[index].count = 0u;
        state->decls[index].streams_used = 0ul;
    }
    state->current = V9X_VP_NONE;
    state->fvf = 0u;
    state->fvf_decl_for = 0u;
    state->refused = 0u;
    state->full = 0u;
    state->deleted = 0u;
    for (index = 0u; index < V9X_VP_FUNCS; ++index) {
        state->func_handle[index] = 0u;
        state->func_dwords[index] = 0u;
        state->func_serial[index] = 0u;
        state->func_at[index] = 0u;
    }
    state->func_used = 0u;
    state->func_live = 0u;
    state->func_kept = 0u;
    state->func_full = 0u;
    state->func_current = V9X_VP_NONE;
    state->func_unkept = 0u;
    for (index = 0u; index < V9X_VP_VS_CONSTANTS; ++index) {
        state->vs_const[index][0] = 0u;
        state->vs_const[index][1] = 0u;
        state->vs_const[index][2] = 0u;
        state->vs_const[index][3] = 0u;
    }
    state->vs_const_version = v9x_vp_next_serial();
    for (index = 0u; index < V9X_VP_VS_INTS; ++index) {
        state->vs_int[index][0] = 0;
        state->vs_int[index][1] = 0;
        state->vs_int[index][2] = 0;
        state->vs_int[index][3] = 0;
        state->vs_bool[index] = 0u;
    }
    v9x_d3d_tnl_init(&state->tnl);
    state->tnl_version = v9x_vp_next_serial();
    /* Direct3D's defaults: stage n reads set n, nothing transformed. */
    for (index = 0u; index < V9X_VP_FF_STAGES; ++index) {
        state->tex_index[index] = index;
        state->tex_ttff[index] = 0u;
    }
}

/* D3DDECLUSAGE (d3d9types.h). */
#define V9X_VP_USAGE_POSITION     0u
#define V9X_VP_USAGE_BLENDWEIGHT  1u
#define V9X_VP_USAGE_BLENDINDICES 2u
#define V9X_VP_USAGE_NORMAL       3u
#define V9X_VP_USAGE_TEXCOORD     5u
#define V9X_VP_USAGE_POSITIONT    9u
#define V9X_VP_USAGE_COLOR        10u

v9x_u32 v9x_vp_ff_layout(const V9X_VP_STATE *state, const V9X_VP_DECL *decl,
                         V9X_D3D_TNL_LAYOUT *layout)
{
    v9x_u32 position = 0u;
    v9x_u32 sets = 0u;
    v9x_u32 blended = 0u;
    v9x_u32 i;

    if (state == 0 || decl == 0 || layout == 0) {
        return V9X_VP_EMPTY;
    }
    layout->stride = 0u;
    layout->normal = V9X_D3D_TNL_ABSENT;
    layout->diffuse = V9X_D3D_TNL_ABSENT;
    layout->specular = V9X_D3D_TNL_ABSENT;
    for (i = 0u; i < 8u; ++i) {
        layout->tex[i] = V9X_D3D_TNL_ABSENT;
        layout->tex_floats[i] = 0u;
    }

    for (i = 0u; i < decl->count && i < V9X_VP_ELEMENTS; ++i) {
        const V9X_VP_ELEMENT *e = &decl->elements[i];

        switch (e->usage) {
        case V9X_VP_USAGE_POSITIONT:
            return V9X_VP_EMPTY;
        case V9X_VP_USAGE_POSITION:
            if (e->usage_index == 0u) {
                position = 1u;
            }
            break;
        case V9X_VP_USAGE_BLENDWEIGHT:
        case V9X_VP_USAGE_BLENDINDICES:
            blended = 1u;
            break;
        case V9X_VP_USAGE_NORMAL:
            if (e->usage_index == 0u) {
                layout->normal = e->offset;
            }
            break;
        case V9X_VP_USAGE_COLOR:
            if (e->usage_index == 0u) {
                layout->diffuse = e->offset;
            } else if (e->usage_index == 1u) {
                layout->specular = e->offset;
            }
            break;
        case V9X_VP_USAGE_TEXCOORD:
            if (e->usage_index < 8u) {
                layout->tex[e->usage_index] = e->offset;
            }
            break;
        default:
            break;
        }
    }
    if (position == 0u) {
        return V9X_VP_EMPTY;
    }
    while (sets < 8u && layout->tex[sets] != V9X_D3D_TNL_ABSENT) {
        ++sets;
    }
    layout->sets = sets;
    if (blended != 0u) {
        return V9X_VP_UNSUPPORTED;
    }
    /* Coordinates the program does not make: generated (the high word
     * of TEXCOORDINDEX), transformed, or a stage among the sets reading
     * another set. */
    for (i = 0u; i < V9X_VP_FF_STAGES; ++i) {
        if ((state->tex_index[i] & 0xFFFF0000ul) != 0ul ||
            state->tex_ttff[i] != 0u ||
            (i < sets && (state->tex_index[i] & 0xFFFFul) != i)) {
            return V9X_VP_UNSUPPORTED;
        }
    }
    return V9X_VP_OK;
}

/* The next version of a counter that is never 0. */
static void v9x_vp_tnl_moved(V9X_VP_STATE *state)
{
    state->tnl_version = v9x_vp_next_serial();
}

void v9x_vp_tnl_render_state(V9X_VP_STATE *state, v9x_u32 rs,
                             v9x_u32 value)
{
    if (state != 0 && v9x_d3d_tnl_render_state(&state->tnl, rs, value, 1)) {
        v9x_vp_tnl_moved(state);
    }
}

/* The slot holding function handle, or with make a free one for it;
 * NONE when there is neither. Its home slot first, as v9x_vp_decl_slot
 * and for its reason. */
static v9x_u32 v9x_vp_func_slot(const V9X_VP_STATE *state, v9x_u32 handle,
                                int make)
{
    v9x_u32 slot;
    v9x_u32 home = handle & (V9X_VP_FUNCS - 1u);
    v9x_u32 free_slot = V9X_VP_NONE;

    if (handle == 0u) {
        return V9X_VP_NONE;
    }
    if (state->func_handle[home] == handle) {
        return home;
    }
    if (make && state->func_handle[home] == 0u) {
        free_slot = home;
    }
    for (slot = 0u; slot < V9X_VP_FUNCS; ++slot) {
        if (state->func_handle[slot] == handle) {
            return slot;
        }
        if (make && free_slot == V9X_VP_NONE &&
            state->func_handle[slot] == 0u) {
            free_slot = slot;
        }
    }
    return free_slot;
}

/* The slot emptied, its tokens' room dead until the pool is closed up. */
static void v9x_vp_func_drop(V9X_VP_STATE *state, v9x_u32 slot)
{
    if (state->func_handle[slot] != 0u) {
        state->func_handle[slot] = 0u;
        state->func_live -= state->func_dwords[slot];
        --state->func_kept;
    }
}

/* The live functions' tokens moved down over the dead ones', lowest
 * first so none is written over before it is moved. */
static void v9x_vp_func_close_up(V9X_VP_STATE *state)
{
    v9x_u32 to = 0u;
    v9x_u32 done = 0u;
    v9x_u32 left;
    v9x_u32 slot;
    v9x_u32 lowest;
    v9x_u32 i;

    for (left = state->func_kept; left != 0u; --left) {
        lowest = V9X_VP_NONE;
        for (slot = 0u; slot < V9X_VP_FUNCS; ++slot) {
            if (state->func_handle[slot] != 0u &&
                state->func_at[slot] >= done &&
                (lowest == V9X_VP_NONE ||
                 state->func_at[slot] < state->func_at[lowest])) {
                lowest = slot;
            }
        }
        if (lowest == V9X_VP_NONE) {
            break;
        }
        done = state->func_at[lowest] + state->func_dwords[lowest];
        for (i = 0u; i < state->func_dwords[lowest]; ++i) {
            state->func_pool[to + i] =
                state->func_pool[state->func_at[lowest] + i];
        }
        state->func_at[lowest] = to;
        to += state->func_dwords[lowest];
    }
    state->func_used = to;
}

/* CREATEVERTEXSHADERFUNC: count entries of {handle, size} and size bytes
 * of tokens each (d3dhal.h D3DHAL_DP2CREATEVERTEXSHADERFUNC). Each is
 * kept whole or not at all; a slot reused takes a new serial, so nothing
 * made from the old tokens is taken for the new. */
static v9x_u32 v9x_vp_create_funcs(V9X_VP_STATE *state, v9x_u32 count,
                                   const v9x_u8 *payload, v9x_u32 bytes)
{
    v9x_u32 at = 0u;
    v9x_u32 entry;
    v9x_u32 i;

    for (entry = 0u; entry < count; ++entry) {
        v9x_u32 handle;
        v9x_u32 size;
        v9x_u32 slot;

        if (at > bytes || bytes - at < V9X_VP_FUNC_HEAD) {
            ++state->refused;
            return V9X_VP_INVALID;
        }
        handle = v9x_vp_read32(payload + at);
        size = v9x_vp_read32(payload + at + 4u);
        at += V9X_VP_FUNC_HEAD;
        if (size > bytes - at || (size & 3u) != 0u) {
            ++state->refused;
            return V9X_VP_INVALID;
        }
        /* Made again under a handle still kept: the old one goes. */
        slot = v9x_vp_func_slot(state, handle, 0);
        if (slot != V9X_VP_NONE) {
            v9x_vp_func_drop(state, slot);
        }
        slot = v9x_vp_func_slot(state, handle, 1);
        if (slot == V9X_VP_NONE || size == 0u ||
            size / 4u > V9X_VP_FUNC_POOL - state->func_live) {
            /* Not kept: a draw under it finds no function. */
            ++state->func_full;
            ++state->refused;
        } else {
            if (size / 4u > V9X_VP_FUNC_POOL - state->func_used) {
                v9x_vp_func_close_up(state);
            }
            for (i = 0u; i < size / 4u; ++i) {
                state->func_pool[state->func_used + i] =
                    v9x_vp_read32(payload + at + 4u * i);
            }
            state->func_handle[slot] = handle;
            state->func_dwords[slot] = size / 4u;
            state->func_serial[slot] = v9x_vp_next_serial();
            state->func_at[slot] = state->func_used;
            state->func_used += size / 4u;
            state->func_live += size / 4u;
            ++state->func_kept;
        }
        at += size;
    }
    return V9X_VP_OK;
}

/* SETVERTEXSHADERCONST: count entries of {register, count} and four
 * floats a register. Registers past c255 are dropped. */
static v9x_u32 v9x_vp_set_consts(V9X_VP_STATE *state, v9x_u32 count,
                                 const v9x_u8 *payload, v9x_u32 bytes)
{
    v9x_u32 at = 0u;
    v9x_u32 entry;

    for (entry = 0u; entry < count; ++entry) {
        v9x_u32 reg;
        v9x_u32 n;
        v9x_u32 r;
        v9x_u32 k;

        if (at > bytes || bytes - at < V9X_VP_CONST_HEAD) {
            ++state->refused;
            return V9X_VP_INVALID;
        }
        reg = v9x_vp_read32(payload + at);
        n = v9x_vp_read32(payload + at + 4u);
        at += V9X_VP_CONST_HEAD;
        if (n > (bytes - at) / 16u) {
            ++state->refused;
            return V9X_VP_INVALID;
        }
        for (r = 0u; r < n; ++r) {
            if (reg + r >= V9X_VP_VS_CONSTANTS || reg + r < reg) {
                break;
            }
            for (k = 0u; k < 4u; ++k) {
                state->vs_const[reg + r][k] =
                    v9x_vp_read32(payload + at + 16u * r + 4u * k);
            }
        }
        at += 16u * n;
        state->vs_const_version = v9x_vp_next_serial();
    }
    return V9X_VP_OK;
}

/* SETVERTEXSHADERCONSTI / B: entries of {register, count}, then count
 * registers of four ints (16 bytes) or one BOOL (4 bytes) each, the
 * pixel side's layout (d3d_core.c's v9x_d3d_ps9_set_ints_bools). */
static v9x_u32 v9x_vp_set_ints_bools(V9X_VP_STATE *state, int ints,
                                     v9x_u32 count, const v9x_u8 *payload,
                                     v9x_u32 bytes)
{
    v9x_u32 size = ints ? 16u : 4u;
    v9x_u32 at = 0u;
    v9x_u32 entry;

    for (entry = 0u; entry < count; ++entry) {
        v9x_u32 reg;
        v9x_u32 n;
        v9x_u32 r;
        v9x_u32 k;

        if (at > bytes || bytes - at < V9X_VP_CONST_HEAD) {
            ++state->refused;
            return V9X_VP_INVALID;
        }
        reg = v9x_vp_read32(payload + at);
        n = v9x_vp_read32(payload + at + 4u);
        at += V9X_VP_CONST_HEAD;
        if (n > (bytes - at) / size) {
            ++state->refused;
            return V9X_VP_INVALID;
        }
        for (r = 0u; r < n; ++r) {
            if (reg + r >= V9X_VP_VS_INTS || reg + r < reg) {
                break;
            }
            if (!ints) {
                state->vs_bool[reg + r] =
                    v9x_vp_read32(payload + at + 4u * r) != 0u ? 1u : 0u;
                continue;
            }
            for (k = 0u; k < 4u; ++k) {
                state->vs_int[reg + r][k] =
                    (v9x_s32)v9x_vp_read32(payload + at + 16u * r + 4u * k);
            }
        }
        at += size * n;
    }
    return V9X_VP_OK;
}

int v9x_vp_current_func(const V9X_VP_STATE *state, const v9x_u32 **tokens,
                        v9x_u32 *dwords, v9x_u32 *serial)
{
    v9x_u32 slot;

    if (state == 0 || state->func_current == V9X_VP_NONE) {
        return 0;
    }
    slot = state->func_current;
    if (state->func_handle[slot] == 0u) {
        return 0;
    }
    *tokens = state->func_pool + state->func_at[slot];
    *dwords = state->func_dwords[slot];
    *serial = state->func_serial[slot];
    return 1;
}

int v9x_vp_func_unkept(const V9X_VP_STATE *state)
{
    return state != 0 && state->func_unkept != 0u;
}

/* A stream bound to a buffer (handle 0 unbinds it) or, for user, to the
 * call's own vertices. */
static v9x_u32 v9x_vp_bind(V9X_VP_STATE *state, v9x_u32 stream,
                           v9x_u32 handle, v9x_u32 offset, v9x_u32 stride,
                           int user)
{
    if (stream >= V9X_VP_STREAMS) {
        ++state->refused;
        return V9X_VP_INVALID;
    }
    state->stream_handle[stream] = user ? 0u : handle;
    state->streams[stream].bound = (user || handle != 0u) ? 1u : 0u;
    state->streams[stream].offset = offset;
    state->streams[stream].stride = stride;
    if (user) {
        state->stream_user |= 1ul << stream;
    } else {
        state->stream_user &= ~(1ul << stream);
    }
    return V9X_VP_OK;
}

/* The slot holding handle, or a free one, or NONE. A handle is looked for
 * first at its home slot (its low bits; V9X_VP_DECLS is a power of two),
 * and a new one goes there when it is free: SETDECL comes with every draw
 * batch, and a scan of all the slots each time would cost more than the
 * draw's own state work. Only a miss at home scans, so a handle that had
 * to go elsewhere is still found, and never stored twice. */
static v9x_u32 v9x_vp_decl_slot(const V9X_VP_STATE *state, v9x_u32 handle,
                                int free_too)
{
    v9x_u32 slot;
    v9x_u32 home = handle & (V9X_VP_DECLS - 1u);
    v9x_u32 free_slot = V9X_VP_NONE;

    if (state->decl_handle[home] == handle) {
        return home;
    }
    if (free_too && state->decl_handle[home] == 0u) {
        free_slot = home;
    }
    for (slot = 0u; slot < V9X_VP_DECLS; ++slot) {
        if (state->decl_handle[slot] == handle) {
            return slot;
        }
        if (free_too && free_slot == V9X_VP_NONE &&
            state->decl_handle[slot] == 0u) {
            free_slot = slot;
        }
    }
    return free_slot;
}

/* A CREATEVERTEXSHADERDECL run: each entry parsed into its slot. One that
 * does not parse keeps the handle with no valid declaration, so selecting
 * it selects nothing rather than an older declaration. */
static v9x_u32 v9x_vp_create_decls(V9X_VP_STATE *state, v9x_u32 count,
                                   const v9x_u8 *payload, v9x_u32 bytes)
{
    v9x_u32 at = 0u;
    v9x_u32 entry;

    for (entry = 0u; entry < count; ++entry) {
        v9x_u32 handle;
        v9x_u32 elements;
        v9x_u32 size;
        v9x_u32 slot;

        if (bytes - at < V9X_VP_DECL_HEAD) {
            ++state->refused;
            return V9X_VP_INVALID;
        }
        handle = v9x_vp_read32(payload + at);
        elements = v9x_vp_read32(payload + at + 4u);
        if (elements > V9X_VP_ELEMENTS ||
            bytes - at - V9X_VP_DECL_HEAD <
                elements * V9X_VP_ELEMENT_BYTES) {
            ++state->refused;
            return V9X_VP_INVALID;
        }
        size = V9X_VP_DECL_HEAD + elements * V9X_VP_ELEMENT_BYTES;

        slot = v9x_vp_decl_slot(state, handle, 1);
        if (slot == V9X_VP_NONE) {
            ++state->full;
        } else {
            state->decl_handle[slot] = handle;
            state->decl_parsed[slot] = 0u;
            /* The parser takes the count and the elements: the entry
             * less its handle. */
            if (v9x_vp_decl_parse(payload + at + 4u, size - 4u,
                                  &state->decls[slot]) == V9X_VP_OK) {
                state->decl_parsed[slot] = 1u;
            }
        }
        at += size;
    }
    return V9X_VP_OK;
}

/* A DX8 CREATEVERTEXSHADER run: each entry is {handle, declaration bytes,
 * code bytes}, the declaration's D3DVSD tokens, then the code. The
 * declaration goes into the shader handle's slot; the code is step 4's. */
#define V9X_VP_SHADER_HEAD 12u

static v9x_u32 v9x_vp_create_shaders(V9X_VP_STATE *state, v9x_u32 count,
                                     const v9x_u8 *payload, v9x_u32 bytes)
{
    v9x_u32 at = 0u;
    v9x_u32 entry;

    for (entry = 0u; entry < count; ++entry) {
        v9x_u32 handle;
        v9x_u32 decl_bytes;
        v9x_u32 code_bytes;
        v9x_u32 constants;
        v9x_u32 slot;

        if (bytes - at < V9X_VP_SHADER_HEAD) {
            ++state->refused;
            return V9X_VP_INVALID;
        }
        handle = v9x_vp_read32(payload + at);
        decl_bytes = v9x_vp_read32(payload + at + 4u);
        code_bytes = v9x_vp_read32(payload + at + 8u);
        if (decl_bytes > bytes - at - V9X_VP_SHADER_HEAD ||
            code_bytes > bytes - at - V9X_VP_SHADER_HEAD - decl_bytes) {
            ++state->refused;
            return V9X_VP_INVALID;
        }

        slot = v9x_vp_decl_slot(state, handle, 1);
        if (slot == V9X_VP_NONE) {
            ++state->full;
        } else {
            state->decl_handle[slot] = handle;
            state->decl_parsed[slot] = 0u;
            if (v9x_vp_decl_parse_dx8(payload + at + V9X_VP_SHADER_HEAD,
                                      decl_bytes, &state->decls[slot],
                                      &constants) == V9X_VP_OK) {
                state->decl_parsed[slot] = 1u;
            }
        }
        at += V9X_VP_SHADER_HEAD + decl_bytes + code_bytes;
    }
    return V9X_VP_OK;
}

v9x_u32 v9x_vp_record(V9X_VP_STATE *state, v9x_u32 op, v9x_u32 count,
                      const v9x_u8 *payload, v9x_u32 bytes)
{
    v9x_u32 entry;
    v9x_u32 result = V9X_VP_OK;
    v9x_u32 size;

    if (state == 0 || (payload == 0 && count != 0u)) {
        return V9X_VP_INVALID;
    }

    /* TEXTURESTAGESTATE: wStage, TSState (WORDs), dwValue; the two the
     * fixed-function coordinates read. The software path's handling of
     * the record is its own. */
    if (op == V9X_VP_OP_TEXTURESTAGESTATE) {
        for (entry = 0u; entry < count && (entry + 1u) * 8u <= bytes;
             ++entry) {
            const v9x_u8 *at = payload + entry * 8u;
            v9x_u32 stage = (v9x_u32)at[0] | ((v9x_u32)at[1] << 8);
            v9x_u32 tss = (v9x_u32)at[2] | ((v9x_u32)at[3] << 8);

            if (stage >= V9X_VP_FF_STAGES) {
                continue;
            }
            if (tss == V9X_VP_TSS_TEXCOORDINDEX) {
                state->tex_index[stage] = v9x_vp_read32(at + 4u);
            } else if (tss == V9X_VP_TSS_TEXTURETRANSFORMFLAGS) {
                state->tex_ttff[stage] = v9x_vp_read32(at + 4u);
            }
        }
        return V9X_VP_OK;
    }

    /* The T&L device's records: kept as the DDI 7 device keeps them. */
    if (v9x_d3d_tnl_record(&state->tnl, op, count, payload, bytes)) {
        v9x_vp_tnl_moved(state);
        return V9X_VP_OK;
    }

    switch (op) {
    case V9X_VP_OP_SETSTREAMSOURCE:
        size = V9X_VP_SS_BYTES;
        break;
    case V9X_VP_OP_SETSTREAMSOURCEUM:
        size = V9X_VP_SSUM_BYTES;
        break;
    case V9X_VP_OP_SETINDICES:
        size = V9X_VP_SI_BYTES;
        break;
    case V9X_VP_OP_SETSTREAMSOURCE2:
        size = V9X_VP_SS2_BYTES;
        break;
    case V9X_VP_OP_DELETEDECL:
    case V9X_VP_OP_SETDECL:
    case V9X_VP_OP_DELETESHADER:
    case V9X_VP_OP_SETSHADER:
        size = 4u;
        break;
    case V9X_VP_OP_CREATEDECL:
        return v9x_vp_create_decls(state, count, payload, bytes);
    case V9X_VP_OP_CREATESHADER:
        return v9x_vp_create_shaders(state, count, payload, bytes);
    case V9X_VP_OP_CREATEFUNC:
        return v9x_vp_create_funcs(state, count, payload, bytes);
    case V9X_VP_OP_SETVSCONST:
        return v9x_vp_set_consts(state, count, payload, bytes);
    case V9X_VP_OP_SETVSCONSTI:
    case V9X_VP_OP_SETVSCONSTB:
        return v9x_vp_set_ints_bools(state, op == V9X_VP_OP_SETVSCONSTI,
                                     count, payload, bytes);
    case V9X_VP_OP_DELETEFUNC:
    case V9X_VP_OP_SETFUNC:
        size = 4u;
        break;
    default:
        return V9X_VP_OK;
    }

    /* Every fixed-size run: whole before any entry is applied. */
    if (count > bytes / size) {
        ++state->refused;
        return V9X_VP_INVALID;
    }

    for (entry = 0u; entry < count; ++entry) {
        const v9x_u8 *at = payload + entry * size;
        v9x_u32 word0 = v9x_vp_read32(at);
        v9x_u32 slot;

        switch (op) {
        case V9X_VP_OP_SETSTREAMSOURCE:
            if (v9x_vp_bind(state, word0, v9x_vp_read32(at + 4u), 0u,
                            v9x_vp_read32(at + 8u), 0) != V9X_VP_OK) {
                result = V9X_VP_INVALID;
            }
            break;
        case V9X_VP_OP_SETSTREAMSOURCEUM:
            if (v9x_vp_bind(state, word0, 0u, 0u, v9x_vp_read32(at + 4u),
                            1) != V9X_VP_OK) {
                result = V9X_VP_INVALID;
            }
            break;
        case V9X_VP_OP_SETSTREAMSOURCE2:
            if (v9x_vp_bind(state, word0, v9x_vp_read32(at + 4u),
                            v9x_vp_read32(at + 8u), v9x_vp_read32(at + 12u),
                            0) != V9X_VP_OK) {
                result = V9X_VP_INVALID;
            }
            break;
        case V9X_VP_OP_SETINDICES:
        {
            v9x_u32 stride = v9x_vp_read32(at + 4u);

            /* Handle 0 unbinds, whatever its stride says. */
            if (word0 != 0u && stride != 2u && stride != 4u) {
                ++state->refused;
                result = V9X_VP_INVALID;
                break;
            }
            state->index_handle = word0;
            state->index_bytes = word0 != 0u ? stride : 0u;
            break;
        }
        case V9X_VP_OP_DELETEDECL:
        case V9X_VP_OP_DELETESHADER:
            slot = v9x_vp_decl_slot(state, word0, 0);
            if (slot != V9X_VP_NONE && word0 != 0u) {
                ++state->deleted;
                state->decl_handle[slot] = 0u;
                state->decl_parsed[slot] = 0u;
                if (state->current == slot) {
                    state->current = V9X_VP_NONE;
                }
            }
            break;
        case V9X_VP_OP_SETDECL:
        case V9X_VP_OP_SETSHADER:
            /* DX8's SETVERTEXSHADER the same way: bit 0 set is a shader
             * handle, clear an FVF code (d3d_core.c's dx8 sink). */
            if ((word0 & V9X_VP_DECL_HANDLE_BIT) == 0ul) {
                state->current = V9X_VP_NONE;
                state->fvf = word0;
                /* The FVF's elements, for a shader or fixed function
                 * reading it by usage (v9x_vp_current_decl). */
                state->fvf_decl_for =
                    word0 != 0u &&
                            v9x_vp_fvf_decl(word0, &state->fvf_decl) ==
                                V9X_VP_OK
                        ? word0
                        : 0u;
                break;
            }
            state->fvf = 0u;
            slot = v9x_vp_decl_slot(state, word0, 0);
            state->current = slot;
            break;
        case V9X_VP_OP_DELETEFUNC:
            slot = v9x_vp_func_slot(state, word0, 0);
            if (slot != V9X_VP_NONE) {
                v9x_vp_func_drop(state, slot);
                if (state->func_current == slot) {
                    state->func_current = V9X_VP_NONE;
                }
            }
            break;
        case V9X_VP_OP_SETFUNC:
            /* Handle 0 is none: fixed function. One never kept is none
             * too, counted. */
            state->func_current = word0 != 0u
                                      ? v9x_vp_func_slot(state, word0, 0)
                                      : V9X_VP_NONE;
            state->func_unkept = 0u;
            if (word0 != 0u && state->func_current == V9X_VP_NONE) {
                state->func_unkept = 1u;
                ++state->refused;
            }
            break;
        default:
            break;
        }
    }
    return result;
}

const V9X_VP_DECL *v9x_vp_current_decl(const V9X_VP_STATE *state)
{
    if (state != 0 && state->current == V9X_VP_NONE && state->fvf != 0u &&
        state->fvf_decl_for == state->fvf) {
        return &state->fvf_decl;
    }
    if (state == 0 || state->current >= V9X_VP_DECLS ||
        state->decl_parsed[state->current] == 0u) {
        return 0;
    }
    return &state->decls[state->current];
}

v9x_u32 v9x_vp_decls_parsed(const V9X_VP_STATE *state)
{
    v9x_u32 slot;
    v9x_u32 count = 0u;

    for (slot = 0u; state != 0 && slot < V9X_VP_DECLS; ++slot) {
        count += state->decl_parsed[slot];
    }
    return count;
}

v9x_u32 v9x_vp_index_range(v9x_u32 buffer_bytes, v9x_u32 index_bytes,
                           v9x_u32 start_index, v9x_u32 indices,
                           v9x_u32 *from, v9x_u32 *bytes)
{
    v9x_u32 start;
    v9x_u32 span;

    if (from == 0 || bytes == 0 || (index_bytes != 2u && index_bytes != 4u)) {
        return V9X_VP_INVALID;
    }
    if (indices == 0u) {
        return V9X_VP_EMPTY;
    }
    if (start_index > 0xFFFFFFFFul / index_bytes) {
        return V9X_VP_OUTSIDE;
    }
    start = start_index * index_bytes;
    if (start >= buffer_bytes) {
        return V9X_VP_OUTSIDE;
    }
    span = buffer_bytes - start;
    if (indices <= span / index_bytes) {
        span = indices * index_bytes;
    }
    *from = start;
    *bytes = span;
    return V9X_VP_OK;
}

v9x_u32 v9x_vp_vs_inputs(const V9X_SM_PROGRAM *program,
                         const V9X_VP_DECL *decl, V9X_VP_VS_INPUTS *out)
{
    v9x_u32 i;
    v9x_u32 e;

    if (program == 0 || decl == 0 || out == 0 || program->pixel != 0u ||
        (program->major != 1u && program->major != 2u)) {
        return V9X_VP_UNSUPPORTED;
    }
    out->inputs = 0u;
    out->defaulted = 0u;
    out->missing = 0u;
    for (i = 0u; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        v9x_u32 n = inst->dst.index;

        if (inst->op != V9X_SM_OP_DCL ||
            inst->dst.file != V9X_SM_FILE_INPUT) {
            continue;
        }
        if (n >= V9X_VP_VS_INPUT_REGS) {
            return V9X_VP_UNSUPPORTED;
        }
        for (e = 0u; e < decl->count; ++e) {
            const V9X_VP_ELEMENT *element = &decl->elements[e];

            if (element->usage == inst->imm[0] &&
                element->usage_index == inst->imm[1]) {
                break;
            }
        }
        if (e == decl->count) {
            out->defaulted |= 1ul << n;
            continue;
        }
        if (decl->elements[e].method != V9X_VP_METHOD_DEFAULT) {
            out->missing = (inst->imm[0] << 8) | (inst->imm[1] & 0xFFu) |
                           0x10000ul;
            return V9X_VP_UNSUPPORTED;
        }
        out->inputs |= 1ul << n;
        out->stream[n] = decl->elements[e].stream;
        out->offset[n] = decl->elements[e].offset;
        out->type[n] = decl->elements[e].type;
    }
    return V9X_VP_OK;
}
