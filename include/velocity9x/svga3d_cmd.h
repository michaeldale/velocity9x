/*
 * The legacy SVGA3D commands, as FIFO words (docs\plans\vm-family.md,
 * Phase 5a): surfaces, contexts, DMA, clear, state and draw, from VMware's
 * svga3d_cmd.h and svga3d_types.h (MIT, the copy in Mesa pinned by
 * docs\decisions\2026-12-14-vm-phase0-survey.md).
 *
 * Pure word building into a caller's buffer, no FIFO and no I/O, so the
 * host tests hold every layout to the header's. Floats are passed as their
 * bits: the 32-bit HAL has no floating point runtime to lean on.
 *
 * "Legacy" is the pre-guest-backed-object command set: the host owns the
 * surfaces, the guest names them by id and moves pixels by SURFACE_DMA.
 */
#ifndef VELOCITY9X_SVGA3D_CMD_H
#define VELOCITY9X_SVGA3D_CMD_H

#include "velocity9x/types.h"

/* FIFO register indices past those in vm.h (svga_reg.h). */
#define V9X_SVGA_FIFO_FENCE            6u
#define V9X_SVGA_FIFO_3D_HWVERSION     7u
#define V9X_SVGA_FIFO_3D_HWVERSION_REVISED 17u
#define V9X_SVGA_FIFO_3D_CAPS          32u
#define V9X_SVGA_FIFO_GUEST_3D_HWVERSION 288u

/* SVGA3D_HWVERSION_CURRENT, WS8_B1: major 2, minor 1. */
#define V9X_SVGA3D_HWVERSION_CURRENT   0x00020001ul

#define V9X_SVGA_CMD_FENCE             30ul
#define V9X_SVGA_GMR_FRAMEBUFFER       0xfffffffeul
#define V9X_SVGA3D_INVALID_ID          0xfffffffful

#define V9X_SVGA3D_CMD_SURFACE_DEFINE  1040ul
#define V9X_SVGA3D_CMD_SURFACE_DESTROY 1041ul
#define V9X_SVGA3D_CMD_SURFACE_DMA     1044ul
#define V9X_SVGA3D_CMD_CONTEXT_DEFINE  1045ul
#define V9X_SVGA3D_CMD_CONTEXT_DESTROY 1046ul
#define V9X_SVGA3D_CMD_SETZRANGE       1048ul
#define V9X_SVGA3D_CMD_SETRENDERSTATE  1049ul
#define V9X_SVGA3D_CMD_SETRENDERTARGET 1050ul
#define V9X_SVGA3D_CMD_SETTEXTURESTATE 1051ul
#define V9X_SVGA3D_CMD_SETVIEWPORT     1055ul
#define V9X_SVGA3D_CMD_CLEAR           1057ul
#define V9X_SVGA3D_CMD_DRAW_PRIMITIVES 1063ul

/* SVGA3dSurfaceFormat. */
#define V9X_SVGA3D_X8R8G8B8            1ul
#define V9X_SVGA3D_A8R8G8B8            2ul
#define V9X_SVGA3D_BUFFER              37ul

/* SVGA3dSurface1Flags: hints only. */
#define V9X_SVGA3D_SURFACE_HINT_VERTEXBUFFER 0x00000010ul
#define V9X_SVGA3D_SURFACE_HINT_TEXTURE      0x00000020ul
#define V9X_SVGA3D_SURFACE_HINT_RENDERTARGET 0x00000040ul

#define V9X_SVGA3D_RT_DEPTH            0ul
#define V9X_SVGA3D_RT_STENCIL          1ul
#define V9X_SVGA3D_RT_COLOR0           2ul

#define V9X_SVGA3D_CLEAR_COLOR         1ul
#define V9X_SVGA3D_CLEAR_DEPTH         2ul

#define V9X_SVGA3D_WRITE_HOST_VRAM     1ul
#define V9X_SVGA3D_READ_HOST_VRAM      2ul

/* SVGA3dRenderStateName. */
#define V9X_SVGA3D_RS_ZENABLE              1ul
#define V9X_SVGA3D_RS_ZWRITEENABLE         2ul
#define V9X_SVGA3D_RS_ALPHATESTENABLE      3ul
#define V9X_SVGA3D_RS_DITHERENABLE         4ul
#define V9X_SVGA3D_RS_BLENDENABLE          5ul
#define V9X_SVGA3D_RS_FOGENABLE            6ul
#define V9X_SVGA3D_RS_SPECULARENABLE       7ul
#define V9X_SVGA3D_RS_STENCILENABLE        8ul
#define V9X_SVGA3D_RS_LIGHTINGENABLE       9ul
#define V9X_SVGA3D_RS_CLIPPLANEENABLE      27ul
#define V9X_SVGA3D_RS_FILLMODE             29ul
#define V9X_SVGA3D_RS_SHADEMODE            30ul
#define V9X_SVGA3D_RS_CULLMODE             35ul
#define V9X_SVGA3D_RS_FRONTWINDING         43ul
#define V9X_SVGA3D_RS_COORDINATETYPE       44ul
#define V9X_SVGA3D_RS_COLORWRITEENABLE     47ul
#define V9X_SVGA3D_RS_VERTEXMATERIALENABLE 48ul
#define V9X_SVGA3D_RS_SCISSORTESTENABLE    55ul

/* Their values: SVGA3D_FILLMODE_FILL on SVGA3D_FACE_FRONT_BACK, SMOOTH,
 * SVGA3D_FACE_NONE, FRONTWINDING_CW, COORDINATE_LEFTHANDED. */
#define V9X_SVGA3D_FILL_SOLID_BOTH     0x00040003ul
#define V9X_SVGA3D_SHADE_SMOOTH        2ul
#define V9X_SVGA3D_CULL_NONE           1ul
#define V9X_SVGA3D_WINDING_CW          1ul
#define V9X_SVGA3D_LEFTHANDED          1ul

/* SVGA3dTextureStateName, combiners and arguments. */
#define V9X_SVGA3D_TS_BIND_TEXTURE     1ul
#define V9X_SVGA3D_TS_COLOROP          2ul
#define V9X_SVGA3D_TS_COLORARG1        3ul
#define V9X_SVGA3D_TS_COLORARG2        4ul
#define V9X_SVGA3D_TS_ALPHAOP          5ul
#define V9X_SVGA3D_TS_ALPHAARG1        6ul
#define V9X_SVGA3D_TS_ALPHAARG2        7ul
#define V9X_SVGA3D_TS_ADDRESSU         8ul
#define V9X_SVGA3D_TS_ADDRESSV         9ul
#define V9X_SVGA3D_TS_MIPFILTER        10ul
#define V9X_SVGA3D_TS_MAGFILTER        11ul
#define V9X_SVGA3D_TS_MINFILTER        12ul
#define V9X_SVGA3D_TC_DISABLE          1ul
#define V9X_SVGA3D_TC_SELECTARG1       2ul
#define V9X_SVGA3D_TC_MODULATE         4ul
#define V9X_SVGA3D_TA_DIFFUSE          3ul
#define V9X_SVGA3D_TA_TEXTURE          4ul
#define V9X_SVGA3D_TEX_ADDRESS_WRAP    1ul
#define V9X_SVGA3D_TEX_FILTER_NONE     0ul
#define V9X_SVGA3D_TEX_FILTER_NEAREST  1ul

/* SVGA3dDeclType and SVGA3dDeclUsage. */
#define V9X_SVGA3D_DECLTYPE_FLOAT2     1ul
#define V9X_SVGA3D_DECLTYPE_FLOAT4     3ul
#define V9X_SVGA3D_DECLTYPE_D3DCOLOR   4ul
#define V9X_SVGA3D_DECLUSAGE_TEXCOORD  5ul
#define V9X_SVGA3D_DECLUSAGE_POSITIONT 9ul
#define V9X_SVGA3D_DECLUSAGE_COLOR     10ul

#define V9X_SVGA3D_PRIMITIVE_TRIANGLELIST 1ul

/* A command stream being built. `overflow` is set, and nothing more is
 * written, once a command would not fit whole. */
struct v9x_svga3d_stream {
    v9x_u32 *words;
    v9x_u32 capacity;
    v9x_u32 count;
    v9x_u16 overflow;
};

/* One vertex array of a draw: all arrays share the draw's vertex buffer
 * and stride. */
struct v9x_svga3d_decl {
    v9x_u32 type;
    v9x_u32 usage;
    v9x_u32 usage_index;
    v9x_u32 offset;
};

/* A SURFACE_DMA between frame buffer memory at `guest_offset` and mip 0 of
 * surface `sid`, for a width x height box at the surface's origin. Bytes
 * from `guest_offset` on that the host may touch: `guest_bytes`. */
struct v9x_svga3d_dma {
    v9x_u32 sid;
    v9x_u32 transfer;
    v9x_u32 guest_offset;
    v9x_u32 guest_pitch;
    v9x_u32 guest_bytes;
    v9x_u32 width;
    v9x_u32 height;
};

void v9x_svga3d_begin(struct v9x_svga3d_stream *stream, v9x_u32 *words,
                      v9x_u32 capacity);
void v9x_svga3d_fence(struct v9x_svga3d_stream *stream, v9x_u32 value);
void v9x_svga3d_define_surface(struct v9x_svga3d_stream *stream, v9x_u32 sid,
                               v9x_u32 flags, v9x_u32 format, v9x_u32 width,
                               v9x_u32 height);
void v9x_svga3d_destroy_surface(struct v9x_svga3d_stream *stream,
                                v9x_u32 sid);
void v9x_svga3d_define_context(struct v9x_svga3d_stream *stream, v9x_u32 cid);
void v9x_svga3d_destroy_context(struct v9x_svga3d_stream *stream,
                                v9x_u32 cid);
/* `sid` V9X_SVGA3D_INVALID_ID unbinds the target. */
void v9x_svga3d_set_render_target(struct v9x_svga3d_stream *stream,
                                  v9x_u32 cid, v9x_u32 type, v9x_u32 sid);
void v9x_svga3d_set_viewport(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                             v9x_u32 width, v9x_u32 height);
void v9x_svga3d_set_zrange(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                           v9x_u32 min_bits, v9x_u32 max_bits);
/* `pairs` is name, value, ... */
void v9x_svga3d_set_render_states(struct v9x_svga3d_stream *stream,
                                  v9x_u32 cid, const v9x_u32 *pairs,
                                  v9x_u32 states);
/* `triples` is stage, name, value, ... */
void v9x_svga3d_set_texture_states(struct v9x_svga3d_stream *stream,
                                   v9x_u32 cid, const v9x_u32 *triples,
                                   v9x_u32 states);
/* The whole width x height of the bound targets. */
void v9x_svga3d_clear(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                      v9x_u32 flags, v9x_u32 colour, v9x_u32 depth_bits,
                      v9x_u32 width, v9x_u32 height);
void v9x_svga3d_surface_dma(struct v9x_svga3d_stream *stream,
                            const struct v9x_svga3d_dma *dma);
/* An unindexed triangle list from vertex 0 of `vertex_sid`. */
void v9x_svga3d_draw_triangles(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                               v9x_u32 vertex_sid, v9x_u32 stride,
                               const struct v9x_svga3d_decl *decls,
                               v9x_u32 decl_count, v9x_u32 triangles);

/*
 * Fences filling what is left of a lap of a FIFO ring of `ring_words`
 * after `used_words`, up to this stream's capacity; returns the words left
 * after it. A writer beside the 16-bit driver must bring NEXT_CMD back to
 * where it found it: vm_hw16.c keeps its own copy of the offset. An odd
 * count cannot be made of two-word fences, so one five-word
 * SVGA_CMD_UPDATE of a single pixel goes first.
 */
v9x_u32 v9x_svga3d_pad_lap(struct v9x_svga3d_stream *stream,
                           v9x_u32 used_words, v9x_u32 ring_words,
                           v9x_u32 fence);

#endif
