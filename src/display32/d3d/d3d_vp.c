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

/* DP2 records the state keeps (d3dhal.h; d3d_dp2.h's V9X_DP2OP_*). */
#define V9X_VP_OP_SETSTREAMSOURCE   49u
#define V9X_VP_OP_SETSTREAMSOURCEUM 50u
#define V9X_VP_OP_SETINDICES        51u
#define V9X_VP_OP_CREATEDECL        71u
#define V9X_VP_OP_DELETEDECL        72u
#define V9X_VP_OP_SETDECL           73u
#define V9X_VP_OP_SETSTREAMSOURCE2  80u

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
        state->decls[index].count = 0u;
        state->decls[index].streams_used = 0ul;
    }
    state->decl_valid = 0ul;
    state->current = V9X_VP_NONE;
    state->fvf = 0u;
    state->refused = 0u;
    state->full = 0u;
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

/* The slot holding handle, or a free one, or NONE. */
static v9x_u32 v9x_vp_decl_slot(const V9X_VP_STATE *state, v9x_u32 handle,
                                int free_too)
{
    v9x_u32 slot;
    v9x_u32 free_slot = V9X_VP_NONE;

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
            state->decl_valid &= ~(1ul << slot);
            /* The parser takes the count and the elements: the entry
             * less its handle. */
            if (v9x_vp_decl_parse(payload + at + 4u, size - 4u,
                                  &state->decls[slot]) == V9X_VP_OK) {
                state->decl_valid |= 1ul << slot;
            }
        }
        at += size;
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
        size = 4u;
        break;
    case V9X_VP_OP_CREATEDECL:
        return v9x_vp_create_decls(state, count, payload, bytes);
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
            slot = v9x_vp_decl_slot(state, word0, 0);
            if (slot != V9X_VP_NONE && word0 != 0u) {
                state->decl_handle[slot] = 0u;
                state->decl_valid &= ~(1ul << slot);
                if (state->current == slot) {
                    state->current = V9X_VP_NONE;
                }
            }
            break;
        case V9X_VP_OP_SETDECL:
            if ((word0 & V9X_VP_DECL_HANDLE_BIT) == 0ul) {
                state->current = V9X_VP_NONE;
                state->fvf = word0;
                break;
            }
            state->fvf = 0u;
            slot = v9x_vp_decl_slot(state, word0, 0);
            state->current = slot;
            break;
        default:
            break;
        }
    }
    return result;
}

const V9X_VP_DECL *v9x_vp_current_decl(const V9X_VP_STATE *state)
{
    if (state == 0 || state->current >= V9X_VP_DECLS ||
        (state->decl_valid & (1ul << state->current)) == 0ul) {
        return 0;
    }
    return &state->decls[state->current];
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
