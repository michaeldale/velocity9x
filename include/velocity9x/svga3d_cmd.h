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
 *
 * The guest-backed objects are the second half of this file. There the
 * guest owns the memory: the object tables and each memory object (MOB) are
 * physical pages the host is told of, a surface or a context is bound to a
 * MOB, and UPDATE and READBACK say which side's copy is current. The state,
 * clear and draw commands are the legacy ones.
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
#define V9X_SVGA3D_CMD_SET_SHADER      1061ul
#define V9X_SVGA3D_CMD_DRAW_PRIMITIVES 1063ul
#define V9X_SVGA3D_CMD_SETSCISSORRECT  1064ul

/* SVGA3dSurfaceFormat. */
#define V9X_SVGA3D_X8R8G8B8            1ul
#define V9X_SVGA3D_A8R8G8B8            2ul
#define V9X_SVGA3D_R5G6B5              3ul
#define V9X_SVGA3D_X1R5G5B5            4ul
#define V9X_SVGA3D_A1R5G5B5            5ul
#define V9X_SVGA3D_A4R4G4B4            6ul
#define V9X_SVGA3D_LUMINANCE16         13ul
#define V9X_SVGA3D_DXT1                15ul
#define V9X_SVGA3D_DXT3                17ul
#define V9X_SVGA3D_DXT5                19ul
#define V9X_SVGA3D_BUMPX8L8V8U8        22ul
#define V9X_SVGA3D_V8U8                27ul
#define V9X_SVGA3D_Q8W8V8U8            28ul
#define V9X_SVGA3D_Z_D16               8ul
#define V9X_SVGA3D_Z_D24S8             9ul
#define V9X_SVGA3D_BUFFER              37ul

/* SVGA3dSurface1Flags: a cube of six faces, and hints. */
#define V9X_SVGA3D_SURFACE_CUBEMAP           0x00000001ul
#define V9X_SVGA3D_SURFACE_VOLUME            0x00008000ul
#define V9X_SVGA3D_SURFACE_HINT_VERTEXBUFFER 0x00000010ul
#define V9X_SVGA3D_SURFACE_HINT_TEXTURE      0x00000020ul
#define V9X_SVGA3D_SURFACE_HINT_RENDERTARGET 0x00000040ul
#define V9X_SVGA3D_SURFACE_HINT_DEPTHSTENCIL 0x00000080ul

#define V9X_SVGA3D_RT_DEPTH            0ul
#define V9X_SVGA3D_RT_STENCIL          1ul
#define V9X_SVGA3D_RT_COLOR0           2ul

#define V9X_SVGA3D_CLEAR_COLOR         1ul
#define V9X_SVGA3D_CLEAR_DEPTH         2ul
#define V9X_SVGA3D_CLEAR_STENCIL       4ul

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
#define V9X_SVGA3D_RS_STENCILREF           13ul
#define V9X_SVGA3D_RS_STENCILMASK          14ul
#define V9X_SVGA3D_RS_STENCILWRITEMASK     15ul
#define V9X_SVGA3D_RS_FOGCOLOR             25ul
#define V9X_SVGA3D_RS_FOGMODE              28ul
#define V9X_SVGA3D_RS_SRCBLEND             32ul
#define V9X_SVGA3D_RS_DSTBLEND             33ul
#define V9X_SVGA3D_RS_BLENDEQUATION        34ul
#define V9X_SVGA3D_RS_ZFUNC                36ul
#define V9X_SVGA3D_RS_ALPHAFUNC            37ul
#define V9X_SVGA3D_RS_STENCILFUNC          38ul
#define V9X_SVGA3D_RS_STENCILFAIL          39ul
#define V9X_SVGA3D_RS_STENCILZFAIL         40ul
#define V9X_SVGA3D_RS_STENCILPASS          41ul
#define V9X_SVGA3D_RS_ALPHAREF             42ul /* a float, 0 to 1 */
#define V9X_SVGA3D_RS_TEXTUREFACTOR        53ul
#define V9X_SVGA3D_RS_BLENDCOLOR           56ul
#define V9X_SVGA3D_RS_STENCILENABLE2SIDED  57ul
#define V9X_SVGA3D_RS_CCWSTENCILFUNC       58ul
#define V9X_SVGA3D_RS_CCWSTENCILFAIL       59ul
#define V9X_SVGA3D_RS_CCWSTENCILZFAIL      60ul
#define V9X_SVGA3D_RS_CCWSTENCILPASS       61ul
#define V9X_SVGA3D_RS_SLOPESCALEDEPTHBIAS  63ul /* floats, as Direct3D 9 */
#define V9X_SVGA3D_RS_DEPTHBIAS            64ul
#define V9X_SVGA3D_RS_WRAP0                69ul
#define V9X_SVGA3D_RS_COUNT                99ul /* SVGA3D_RS_MAX */

#define V9X_SVGA3D_BLENDEQ_ADD         1ul
/* SVGA3dBlendOp has no BOTH* factors, so these two are not Direct3D's 14
 * and 15. */
#define V9X_SVGA3D_BLEND_FACTOR        12ul
#define V9X_SVGA3D_BLEND_INVFACTOR     13ul
/* SVGA3dColorMask's bits: red 1, green 2, blue 4, alpha 8. */
#define V9X_SVGA3D_COLOR_WRITE_ALPHA   8ul
#define V9X_SVGA3D_COLOR_WRITE_ALL     15ul
/* SVGA3dFogMode: function PER_VERTEX (4), type VERTEX (1), base DEPTHBASED
 * (1). The factor is each vertex's specular alpha, as Direct3D's is for
 * transformed vertices. */
#define V9X_SVGA3D_FOG_PER_VERTEX      0x01010004ul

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
#define V9X_SVGA3D_TC_SELECTARG2       3ul
#define V9X_SVGA3D_TC_ADD              5ul
#define V9X_SVGA3D_TC_BLENDTEXTUREALPHA 8ul
#define V9X_SVGA3D_TS_BORDERCOLOR      13ul
#define V9X_SVGA3D_TS_LOD_BIAS         22ul /* a float */
#define V9X_SVGA3D_TS_ANISOTROPY       23ul
#define V9X_SVGA3D_TS_ADDRESSW         24ul
#define V9X_SVGA3D_TS_COUNT            33ul /* SVGA3D_TS_MAX */
#define V9X_SVGA3D_TEX_FILTER_LINEAR   2ul
#define V9X_SVGA3D_TA_PREVIOUS         2ul
#define V9X_SVGA3D_TA_TFACTOR          1ul
#define V9X_SVGA3D_TA_DIFFUSE          3ul
#define V9X_SVGA3D_TA_TEXTURE          4ul
#define V9X_SVGA3D_TEX_ADDRESS_WRAP    1ul
#define V9X_SVGA3D_TEX_ADDRESS_CLAMP   3ul
#define V9X_SVGA3D_TEX_FILTER_NONE     0ul
#define V9X_SVGA3D_TEX_FILTER_NEAREST  1ul
#define V9X_SVGA3D_TEX_FILTER_ANISOTROPIC 3ul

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

/* SVGA3dRect. */
struct v9x_svga3d_rect {
    v9x_u32 x;
    v9x_u32 y;
    v9x_u32 width;
    v9x_u32 height;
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
/* One rectangle of them, with a stencil value for V9X_SVGA3D_CLEAR_STENCIL.
 * Direct3D 9 holds a clear to the viewport, which the host is taken to. */
void v9x_svga3d_clear_rect(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                           v9x_u32 flags, v9x_u32 colour, v9x_u32 depth_bits,
                           v9x_u32 stencil,
                           const struct v9x_svga3d_rect *rect);
/* Applies while V9X_SVGA3D_RS_SCISSORTESTENABLE is on. */
void v9x_svga3d_set_scissor(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                            const struct v9x_svga3d_rect *rect);
void v9x_svga3d_surface_dma(struct v9x_svga3d_stream *stream,
                            const struct v9x_svga3d_dma *dma);
/* An unindexed triangle list from vertex 0 of `vertex_sid`. */
void v9x_svga3d_draw_triangles(struct v9x_svga3d_stream *stream, v9x_u32 cid,
                               v9x_u32 vertex_sid, v9x_u32 stride,
                               const struct v9x_svga3d_decl *decls,
                               v9x_u32 decl_count, v9x_u32 triangles);

/* Guest-backed objects. */
#define V9X_SVGA_CAP_GBOBJECTS              0x08000000ul
#define V9X_SVGA_REG_DEV_CAP                52ul
#define V9X_SVGA3D_DEVCAP_3D                0ul

#define V9X_SVGA3D_CMD_SET_OTABLE_BASE      1091ul
#define V9X_SVGA3D_CMD_DEFINE_GB_MOB        1093ul
#define V9X_SVGA3D_CMD_DESTROY_GB_MOB       1094ul
#define V9X_SVGA3D_CMD_DEFINE_GB_SURFACE    1097ul
#define V9X_SVGA3D_CMD_DESTROY_GB_SURFACE   1098ul
#define V9X_SVGA3D_CMD_BIND_GB_SURFACE      1099ul
#define V9X_SVGA3D_CMD_UPDATE_GB_IMAGE      1101ul
#define V9X_SVGA3D_CMD_UPDATE_GB_SURFACE    1102ul
#define V9X_SVGA3D_CMD_READBACK_GB_SURFACE  1104ul
#define V9X_SVGA3D_CMD_DEFINE_GB_CONTEXT    1107ul
#define V9X_SVGA3D_CMD_DESTROY_GB_CONTEXT   1108ul
#define V9X_SVGA3D_CMD_BIND_GB_CONTEXT      1109ul
#define V9X_SVGA3D_CMD_DEFINE_GB_SHADER     1112ul
#define V9X_SVGA3D_CMD_DESTROY_GB_SHADER    1113ul
#define V9X_SVGA3D_CMD_BIND_GB_SHADER       1114ul
#define V9X_SVGA3D_CMD_SET_GB_SHADERCONSTS_INLINE 1130ul
#define V9X_SVGA3D_CMD_BIND_GB_SURFACE_WITH_PITCH 1132ul

/* SVGAOTableType: the tables a Direct3D 9 class context needs, 0 to 3, and
 * the screen targets'. VMware 26 takes the visible screen away when the
 * fifth is set, so nothing here sets it (docs\decisions\
 * 2026-12-15-vm-3d-surfaces-live-in-ram.md). */
#define V9X_SVGA3D_OTABLE_MOB               0ul
#define V9X_SVGA3D_OTABLE_SURFACE           1ul
#define V9X_SVGA3D_OTABLE_CONTEXT           2ul
#define V9X_SVGA3D_OTABLE_SHADER            3ul
#define V9X_SVGA3D_OTABLE_SCREENTARGET      4ul
#define V9X_SVGA3D_OTABLE_COUNT             4ul /* those that are set */

/* SVGAMobFormat: how a base page number leads to the memory. PT_0 is the
 * one page itself; RANGE is contiguous pages from it. */
#define V9X_SVGA3D_MOBFMT_PT_0              0ul
#define V9X_SVGA3D_MOBFMT_RANGE             3ul
#define V9X_SVGA3D_MOBFMT_INVALID           0xfffffffful

/* Points an object table at `bytes` of guest memory from page `ppn`, none
 * of it valid yet. Format INVALID with zeroes takes the table away. */
void v9x_svga3d_set_otable(struct v9x_svga3d_stream *stream, v9x_u32 table,
                           v9x_u32 ppn, v9x_u32 bytes, v9x_u32 format);
void v9x_svga3d_define_mob(struct v9x_svga3d_stream *stream, v9x_u32 mobid,
                           v9x_u32 format, v9x_u32 ppn, v9x_u32 bytes);
void v9x_svga3d_destroy_mob(struct v9x_svga3d_stream *stream, v9x_u32 mobid);
/* `levels` mips, each half the last and at least one, which the MOB holds
 * one after another with no gap between them; not multisampled. */
void v9x_svga3d_define_gb_mipmap(struct v9x_svga3d_stream *stream,
                                 v9x_u32 sid, v9x_u32 flags, v9x_u32 format,
                                 v9x_u32 width, v9x_u32 height,
                                 v9x_u32 levels);
/* The same of `depth` slices, halved a level as the edges are: a level's
 * slices one after another, then the next level's. */
void v9x_svga3d_define_gb_volume(struct v9x_svga3d_stream *stream,
                                 v9x_u32 sid, v9x_u32 flags, v9x_u32 format,
                                 v9x_u32 width, v9x_u32 height,
                                 v9x_u32 depth, v9x_u32 levels);
/* One mip, not multisampled. */
void v9x_svga3d_define_gb_surface(struct v9x_svga3d_stream *stream,
                                  v9x_u32 sid, v9x_u32 flags, v9x_u32 format,
                                  v9x_u32 width, v9x_u32 height);
void v9x_svga3d_destroy_gb_surface(struct v9x_svga3d_stream *stream,
                                   v9x_u32 sid);
/* `mobid` V9X_SVGA3D_INVALID_ID unbinds. */
void v9x_svga3d_bind_gb_surface(struct v9x_svga3d_stream *stream, v9x_u32 sid,
                                v9x_u32 mobid);
/* The same for a MOB whose rows are `pitch` bytes apart rather than packed,
 * as a DirectDraw surface's are. */
void v9x_svga3d_bind_gb_surface_pitch(struct v9x_svga3d_stream *stream,
                                      v9x_u32 sid, v9x_u32 mobid,
                                      v9x_u32 pitch);
/* The guest wrote `bytes` of a buffer surface's MOB from `offset`; the host
 * must take those. */
void v9x_svga3d_update_gb_bytes(struct v9x_svga3d_stream *stream, v9x_u32 sid,
                                v9x_u32 offset, v9x_u32 bytes);
/* The guest wrote the surface's MOB; the host must take it. */
void v9x_svga3d_update_gb_surface(struct v9x_svga3d_stream *stream,
                                  v9x_u32 sid);
/* The host must write the surface back to its MOB. */
void v9x_svga3d_readback_gb_surface(struct v9x_svga3d_stream *stream,
                                    v9x_u32 sid);
/* Defines the context and binds it to a MOB holding nothing valid. */
void v9x_svga3d_define_gb_context(struct v9x_svga3d_stream *stream,
                                  v9x_u32 cid, v9x_u32 mobid);
void v9x_svga3d_destroy_gb_context(struct v9x_svga3d_stream *stream,
                                   v9x_u32 cid);

/* A pixel shader of `bytes` of Direct3D 9 tokens, at `offset` in a MOB
 * (SVGA3D_SHADERTYPE_PS is the only type here). */
void v9x_svga3d_define_gb_pixel_shader(struct v9x_svga3d_stream *stream,
                                       v9x_u32 shid, v9x_u32 bytes,
                                       v9x_u32 mobid, v9x_u32 offset);
void v9x_svga3d_destroy_gb_shader(struct v9x_svga3d_stream *stream,
                                  v9x_u32 shid);
/* `shid` V9X_SVGA3D_INVALID_ID returns to the texture stages. */
void v9x_svga3d_set_pixel_shader(struct v9x_svga3d_stream *stream,
                                 v9x_u32 cid, v9x_u32 shid);
/* `registers` pixel shader constants of a type from number `first`: four
 * words each, floats as their bits, and one for a boolean
 * (SVGA3dShaderConstType). */
#define V9X_SVGA3D_CONST_FLOAT 0ul
#define V9X_SVGA3D_CONST_INT   1ul
#define V9X_SVGA3D_CONST_BOOL  2ul
void v9x_svga3d_set_pixel_constants(struct v9x_svga3d_stream *stream,
                                    v9x_u32 cid, v9x_u32 type, v9x_u32 first,
                                    const v9x_u32 *values,
                                    v9x_u32 registers);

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
