/*
 * The legacy SVGA3D commands as FIFO words; velocity9x\svga3d_cmd.h has the
 * source of each layout. Every 3D command is its id, the byte count of what
 * follows the count, and the body (SVGA3dCmdHeader).
 */
#include "velocity9x/svga3d_cmd.h"
#include "velocity9x/vm.h"

/* Body sizes in words. */
#define V9X_SVGA3D_FACES             6ul
#define V9X_SVGA3D_HEADER_WORDS      2ul
#define V9X_SVGA3D_DMA_WORDS         (7ul + 9ul + 3ul)
#define V9X_SVGA3D_DMA_SUFFIX_BYTES  12ul
#define V9X_SVGA3D_DECL_WORDS        9ul
#define V9X_SVGA3D_RANGE_WORDS       7ul
#define V9X_SVGA_FENCE_WORDS         2ul
#define V9X_SVGA_UPDATE_WORDS        5ul

#define V9X_SVGA3D_SHADERTYPE_PS     2ul

void v9x_svga3d_begin(struct v9x_svga3d_stream *stream, v9x_u32 *words,
                      v9x_u32 capacity)
{
    stream->words = words;
    stream->capacity = capacity;
    stream->count = 0ul;
    stream->overflow = V9X_FALSE;
}

/* Room for a whole command, or the stream is closed: half a command in the
 * FIFO would have the host read the next one as its body. */
static v9x_u16 v9x_svga3d_room(struct v9x_svga3d_stream *stream,
                               v9x_u32 words)
{
    if (stream->overflow != V9X_FALSE ||
        stream->capacity - stream->count < words) {
        stream->overflow = V9X_TRUE;
        return V9X_FALSE;
    }
    return V9X_TRUE;
}

static void v9x_svga3d_put(struct v9x_svga3d_stream *stream, v9x_u32 value)
{
    stream->words[stream->count] = value;
    ++stream->count;
}

static v9x_u16 v9x_svga3d_command(struct v9x_svga3d_stream *stream,
                                  v9x_u32 id, v9x_u32 body_words)
{
    if (v9x_svga3d_room(stream, body_words + V9X_SVGA3D_HEADER_WORDS) ==
        V9X_FALSE) {
        return V9X_FALSE;
    }
    v9x_svga3d_put(stream, id);
    v9x_svga3d_put(stream, body_words * 4ul);
    return V9X_TRUE;
}

/* A 2D command: no byte count. */
void v9x_svga3d_fence(struct v9x_svga3d_stream *stream, v9x_u32 value)
{
    if (v9x_svga3d_room(stream, V9X_SVGA_FENCE_WORDS) == V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, V9X_SVGA_CMD_FENCE);
    v9x_svga3d_put(stream, value);
}

void v9x_svga3d_define_surface(struct v9x_svga3d_stream *stream, v9x_u32 sid,
                               v9x_u32 flags, v9x_u32 format, v9x_u32 width,
                               v9x_u32 height)
{
    v9x_u32 face;

    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_SURFACE_DEFINE,
                           3ul + V9X_SVGA3D_FACES + 3ul) == V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, sid);
    v9x_svga3d_put(stream, flags);
    v9x_svga3d_put(stream, format);
    /* One mip on the first face; a surface that is not a cube map has none
     * on the others. */
    for (face = 0ul; face < V9X_SVGA3D_FACES; ++face) {
        v9x_svga3d_put(stream, face == 0ul ? 1ul : 0ul);
    }
    v9x_svga3d_put(stream, width);
    v9x_svga3d_put(stream, height);
    v9x_svga3d_put(stream, 1ul);
}

static void v9x_svga3d_one_word(struct v9x_svga3d_stream *stream, v9x_u32 id,
                                v9x_u32 value)
{
    if (v9x_svga3d_command(stream, id, 1ul) == V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, value);
}

void v9x_svga3d_destroy_surface(struct v9x_svga3d_stream *stream,
                                v9x_u32 sid)
{
    v9x_svga3d_one_word(stream, V9X_SVGA3D_CMD_SURFACE_DESTROY, sid);
}

void v9x_svga3d_define_context(struct v9x_svga3d_stream *stream, v9x_u32 cid)
{
    v9x_svga3d_one_word(stream, V9X_SVGA3D_CMD_CONTEXT_DEFINE, cid);
}

void v9x_svga3d_destroy_context(struct v9x_svga3d_stream *stream,
                                v9x_u32 cid)
{
    v9x_svga3d_one_word(stream, V9X_SVGA3D_CMD_CONTEXT_DESTROY, cid);
}

void v9x_svga3d_set_render_target(struct v9x_svga3d_stream *stream,
                                  v9x_u32 cid, v9x_u32 type, v9x_u32 sid)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_SETRENDERTARGET, 5ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, cid);
    v9x_svga3d_put(stream, type);
    v9x_svga3d_put(stream, sid);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);
}

void v9x_svga3d_set_viewport(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                             v9x_u32 width, v9x_u32 height)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_SETVIEWPORT, 5ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, cid);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, width);
    v9x_svga3d_put(stream, height);
}

void v9x_svga3d_set_zrange(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                           v9x_u32 min_bits, v9x_u32 max_bits)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_SETZRANGE, 3ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, cid);
    v9x_svga3d_put(stream, min_bits);
    v9x_svga3d_put(stream, max_bits);
}

static void v9x_svga3d_state_list(struct v9x_svga3d_stream *stream,
                                  v9x_u32 id, v9x_u32 cid,
                                  const v9x_u32 *words, v9x_u32 count)
{
    v9x_u32 index;

    if (v9x_svga3d_command(stream, id, 1ul + count) == V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, cid);
    for (index = 0ul; index < count; ++index) {
        v9x_svga3d_put(stream, words[index]);
    }
}

void v9x_svga3d_set_render_states(struct v9x_svga3d_stream *stream,
                                  v9x_u32 cid, const v9x_u32 *pairs,
                                  v9x_u32 states)
{
    v9x_svga3d_state_list(stream, V9X_SVGA3D_CMD_SETRENDERSTATE, cid, pairs,
                          states * 2ul);
}

void v9x_svga3d_set_texture_states(struct v9x_svga3d_stream *stream,
                                   v9x_u32 cid, const v9x_u32 *triples,
                                   v9x_u32 states)
{
    v9x_svga3d_state_list(stream, V9X_SVGA3D_CMD_SETTEXTURESTATE, cid,
                          triples, states * 3ul);
}

void v9x_svga3d_clear(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                      v9x_u32 flags, v9x_u32 colour, v9x_u32 depth_bits,
                      v9x_u32 width, v9x_u32 height)
{
    struct v9x_svga3d_rect rect;

    rect.x = 0ul;
    rect.y = 0ul;
    rect.width = width;
    rect.height = height;
    v9x_svga3d_clear_rect(stream, cid, flags, colour, depth_bits, 0ul, &rect);
}

void v9x_svga3d_clear_rect(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                           v9x_u32 flags, v9x_u32 colour, v9x_u32 depth_bits,
                           v9x_u32 stencil,
                           const struct v9x_svga3d_rect *rect)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_CLEAR, 5ul + 4ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, cid);
    v9x_svga3d_put(stream, flags);
    v9x_svga3d_put(stream, colour);
    v9x_svga3d_put(stream, depth_bits);
    v9x_svga3d_put(stream, stencil);
    v9x_svga3d_put(stream, rect->x);        /* the one SVGA3dRect */
    v9x_svga3d_put(stream, rect->y);
    v9x_svga3d_put(stream, rect->width);
    v9x_svga3d_put(stream, rect->height);
}

void v9x_svga3d_set_scissor(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                            const struct v9x_svga3d_rect *rect)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_SETSCISSORRECT, 5ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, cid);
    v9x_svga3d_put(stream, rect->x);
    v9x_svga3d_put(stream, rect->y);
    v9x_svga3d_put(stream, rect->width);
    v9x_svga3d_put(stream, rect->height);
}

void v9x_svga3d_surface_dma(struct v9x_svga3d_stream *stream,
                            const struct v9x_svga3d_dma *dma)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_SURFACE_DMA,
                           V9X_SVGA3D_DMA_WORDS) == V9X_FALSE) {
        return;
    }
    /* SVGAGuestImage, SVGA3dSurfaceImageId, the direction. */
    v9x_svga3d_put(stream, V9X_SVGA_GMR_FRAMEBUFFER);
    v9x_svga3d_put(stream, dma->guest_offset);
    v9x_svga3d_put(stream, dma->guest_pitch);
    v9x_svga3d_put(stream, dma->sid);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, dma->transfer);
    /* One SVGA3dCopyBox: x, y, z, w, h, d, then the guest's x, y, z. */
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, dma->width);
    v9x_svga3d_put(stream, dma->height);
    v9x_svga3d_put(stream, 1ul);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);
    /* SVGA3dCmdSurfaceDMASuffix: its size, the furthest byte, no flags. */
    v9x_svga3d_put(stream, V9X_SVGA3D_DMA_SUFFIX_BYTES);
    v9x_svga3d_put(stream, dma->guest_bytes);
    v9x_svga3d_put(stream, 0ul);
}

void v9x_svga3d_draw_triangles(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                               v9x_u32 vertex_sid, v9x_u32 stride,
                               const struct v9x_svga3d_decl *decls,
                               v9x_u32 decl_count, v9x_u32 triangles)
{
    v9x_u32 index;

    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_DRAW_PRIMITIVES,
                           3ul + decl_count * V9X_SVGA3D_DECL_WORDS +
                               V9X_SVGA3D_RANGE_WORDS) == V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, cid);
    v9x_svga3d_put(stream, decl_count);
    v9x_svga3d_put(stream, 1ul);
    for (index = 0ul; index < decl_count; ++index) {
        v9x_svga3d_put(stream, decls[index].type);
        v9x_svga3d_put(stream, 0ul);        /* SVGA3D_DECLMETHOD_DEFAULT */
        v9x_svga3d_put(stream, decls[index].usage);
        v9x_svga3d_put(stream, decls[index].usage_index);
        v9x_svga3d_put(stream, vertex_sid);
        v9x_svga3d_put(stream, decls[index].offset);
        v9x_svga3d_put(stream, stride);
        v9x_svga3d_put(stream, 0ul);        /* the range hint: none */
        v9x_svga3d_put(stream, 0ul);
    }
    v9x_svga3d_put(stream, V9X_SVGA3D_PRIMITIVE_TRIANGLELIST);
    v9x_svga3d_put(stream, triangles);
    v9x_svga3d_put(stream, V9X_SVGA3D_INVALID_ID);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);            /* index width, index bias */
    v9x_svga3d_put(stream, 0ul);
}

void v9x_svga3d_set_otable(struct v9x_svga3d_stream *stream, v9x_u32 table,
                           v9x_u32 ppn, v9x_u32 bytes, v9x_u32 format)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_SET_OTABLE_BASE, 5ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, table);
    v9x_svga3d_put(stream, ppn);
    v9x_svga3d_put(stream, bytes);
    v9x_svga3d_put(stream, 0ul);            /* validSizeInBytes */
    v9x_svga3d_put(stream, format);
}

void v9x_svga3d_define_mob(struct v9x_svga3d_stream *stream, v9x_u32 mobid,
                           v9x_u32 format, v9x_u32 ppn, v9x_u32 bytes)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_DEFINE_GB_MOB, 4ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, mobid);
    v9x_svga3d_put(stream, format);
    v9x_svga3d_put(stream, ppn);
    v9x_svga3d_put(stream, bytes);
}

void v9x_svga3d_destroy_mob(struct v9x_svga3d_stream *stream, v9x_u32 mobid)
{
    v9x_svga3d_one_word(stream, V9X_SVGA3D_CMD_DESTROY_GB_MOB, mobid);
}

void v9x_svga3d_define_gb_surface(struct v9x_svga3d_stream *stream,
                                  v9x_u32 sid, v9x_u32 flags, v9x_u32 format,
                                  v9x_u32 width, v9x_u32 height)
{
    v9x_svga3d_define_gb_mipmap(stream, sid, flags, format, width, height,
                                1ul);
}

void v9x_svga3d_define_gb_mipmap(struct v9x_svga3d_stream *stream,
                                 v9x_u32 sid, v9x_u32 flags, v9x_u32 format,
                                 v9x_u32 width, v9x_u32 height,
                                 v9x_u32 levels)
{
    v9x_svga3d_define_gb_volume(stream, sid, flags, format, width, height,
                                1ul, levels);
}

void v9x_svga3d_define_gb_volume(struct v9x_svga3d_stream *stream,
                                 v9x_u32 sid, v9x_u32 flags, v9x_u32 format,
                                 v9x_u32 width, v9x_u32 height,
                                 v9x_u32 depth, v9x_u32 levels)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_DEFINE_GB_SURFACE, 9ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, sid);
    v9x_svga3d_put(stream, flags);
    v9x_svga3d_put(stream, format);
    v9x_svga3d_put(stream, levels);
    v9x_svga3d_put(stream, 0ul);            /* multisampleCount */
    v9x_svga3d_put(stream, 0ul);            /* autogenFilter: none */
    v9x_svga3d_put(stream, width);
    v9x_svga3d_put(stream, height);
    v9x_svga3d_put(stream, depth);
}

void v9x_svga3d_destroy_gb_surface(struct v9x_svga3d_stream *stream,
                                   v9x_u32 sid)
{
    v9x_svga3d_one_word(stream, V9X_SVGA3D_CMD_DESTROY_GB_SURFACE, sid);
}

void v9x_svga3d_bind_gb_surface(struct v9x_svga3d_stream *stream, v9x_u32 sid,
                                v9x_u32 mobid)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_BIND_GB_SURFACE, 2ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, sid);
    v9x_svga3d_put(stream, mobid);
}

void v9x_svga3d_bind_gb_surface_pitch(struct v9x_svga3d_stream *stream,
                                      v9x_u32 sid, v9x_u32 mobid,
                                      v9x_u32 pitch)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_BIND_GB_SURFACE_WITH_PITCH,
                           3ul) == V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, sid);
    v9x_svga3d_put(stream, mobid);
    v9x_svga3d_put(stream, pitch);
}

void v9x_svga3d_update_gb_bytes(struct v9x_svga3d_stream *stream, v9x_u32 sid,
                                v9x_u32 offset, v9x_u32 bytes)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_UPDATE_GB_IMAGE, 9ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, sid);            /* SVGA3dSurfaceImageId */
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, offset);         /* SVGA3dBox: x y z, w h d */
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, 0ul);
    v9x_svga3d_put(stream, bytes);
    v9x_svga3d_put(stream, 1ul);
    v9x_svga3d_put(stream, 1ul);
}

void v9x_svga3d_update_gb_surface(struct v9x_svga3d_stream *stream,
                                  v9x_u32 sid)
{
    v9x_svga3d_one_word(stream, V9X_SVGA3D_CMD_UPDATE_GB_SURFACE, sid);
}

void v9x_svga3d_readback_gb_surface(struct v9x_svga3d_stream *stream,
                                    v9x_u32 sid)
{
    v9x_svga3d_one_word(stream, V9X_SVGA3D_CMD_READBACK_GB_SURFACE, sid);
}

void v9x_svga3d_define_gb_context(struct v9x_svga3d_stream *stream,
                                  v9x_u32 cid, v9x_u32 mobid)
{
    v9x_svga3d_one_word(stream, V9X_SVGA3D_CMD_DEFINE_GB_CONTEXT, cid);
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_BIND_GB_CONTEXT, 3ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, cid);
    v9x_svga3d_put(stream, mobid);
    v9x_svga3d_put(stream, 0ul);            /* validContents */
}

void v9x_svga3d_destroy_gb_context(struct v9x_svga3d_stream *stream,
                                   v9x_u32 cid)
{
    v9x_svga3d_one_word(stream, V9X_SVGA3D_CMD_DESTROY_GB_CONTEXT, cid);
}

void v9x_svga3d_define_gb_pixel_shader(struct v9x_svga3d_stream *stream,
                                       v9x_u32 shid, v9x_u32 bytes,
                                       v9x_u32 mobid, v9x_u32 offset)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_DEFINE_GB_SHADER, 3ul) !=
        V9X_FALSE) {
        v9x_svga3d_put(stream, shid);
        v9x_svga3d_put(stream, V9X_SVGA3D_SHADERTYPE_PS);
        v9x_svga3d_put(stream, bytes);
    }
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_BIND_GB_SHADER, 3ul) !=
        V9X_FALSE) {
        v9x_svga3d_put(stream, shid);
        v9x_svga3d_put(stream, mobid);
        v9x_svga3d_put(stream, offset);
    }
}

void v9x_svga3d_destroy_gb_shader(struct v9x_svga3d_stream *stream,
                                  v9x_u32 shid)
{
    v9x_svga3d_one_word(stream, V9X_SVGA3D_CMD_DESTROY_GB_SHADER, shid);
}

void v9x_svga3d_set_pixel_shader(struct v9x_svga3d_stream *stream,
                                 v9x_u32 cid, v9x_u32 shid)
{
    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_SET_SHADER, 3ul) ==
        V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, cid);
    v9x_svga3d_put(stream, V9X_SVGA3D_SHADERTYPE_PS);
    v9x_svga3d_put(stream, shid);
}

void v9x_svga3d_set_pixel_constants(struct v9x_svga3d_stream *stream,
                                    v9x_u32 cid, v9x_u32 type, v9x_u32 first,
                                    const v9x_u32 *values,
                                    v9x_u32 registers)
{
    v9x_u32 words = type == V9X_SVGA3D_CONST_BOOL ? registers
                                                  : registers * 4ul;
    v9x_u32 index;

    if (v9x_svga3d_command(stream, V9X_SVGA3D_CMD_SET_GB_SHADERCONSTS_INLINE,
                           4ul + words) == V9X_FALSE) {
        return;
    }
    v9x_svga3d_put(stream, cid);
    v9x_svga3d_put(stream, first);
    v9x_svga3d_put(stream, V9X_SVGA3D_SHADERTYPE_PS);
    v9x_svga3d_put(stream, type);
    for (index = 0ul; index < words; ++index) {
        v9x_svga3d_put(stream, values[index]);
    }
}

v9x_u32 v9x_svga3d_pad_lap(struct v9x_svga3d_stream *stream,
                           v9x_u32 used_words, v9x_u32 ring_words,
                           v9x_u32 fence)
{
    v9x_u32 left = used_words % ring_words;

    left = left == 0ul ? 0ul : ring_words - left;
    if ((left & 1ul) != 0ul) {
        /* Too few words for the update: go round once more. */
        if (left < V9X_SVGA_UPDATE_WORDS) {
            left += ring_words;
        }
        if (v9x_svga3d_room(stream, V9X_SVGA_UPDATE_WORDS) == V9X_FALSE) {
            return left;
        }
        v9x_svga3d_put(stream, V9X_SVGA_CMD_UPDATE);
        v9x_svga3d_put(stream, 0ul);
        v9x_svga3d_put(stream, 0ul);
        v9x_svga3d_put(stream, 1ul);
        v9x_svga3d_put(stream, 1ul);
        left -= V9X_SVGA_UPDATE_WORDS;
    }
    while (left >= V9X_SVGA_FENCE_WORDS &&
           stream->capacity - stream->count >= V9X_SVGA_FENCE_WORDS) {
        v9x_svga3d_fence(stream, fence);
        left -= V9X_SVGA_FENCE_WORDS;
    }
    return left;
}
