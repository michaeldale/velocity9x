/*
 * The neutral draw description to Carrizo (GFX8) batch state.
 *
 * Pure: no DDHAL header, so scripts\build-host.ps1 compiles it and
 * tests\host\test_d3d_vi_map.c holds it to its rules. What depends on
 * DirectDraw surfaces - a texture's format, size, pitch and offset -
 * arrives resolved by d3d_vi.c, which owns them.
 *
 * Accepted is what vi_3d.c's TL-vertex draw and vi_shader.c's shaders
 * express, all of which ran on M-XP7053's R7E through V9XCZ3D
 * (docs\decisions\2026-10-28-carrizo-gouraud.md, -depth.md and
 * -texture-modulate.md): 16 and 32 bpp targets, Z16 with any function,
 * RGB565 and ARGB8888 textures, point or bilinear, clamp, wrap or mirror,
 * replace, modulate and decal-alpha, and specular added after them, which DirectX 5
 * and 6 enable by default. Everything else is a refusal with a reason,
 * Direct3D's skip-and-count. Plan: docs\plans\ati-carrizo-gfx8-3d.md,
 * Phase 5 step 1.
 *
 * The vertices need no translation: the VS fetches V9X_R3D_VERTEX as it
 * is (vi_shader.c, v9x_vi_shader_tl_vs).
 */
#ifndef VELOCITY9X_D3D_VI_MAP_H
#define VELOCITY9X_D3D_VI_MAP_H

#include "velocity9x/types.h"
#include "velocity9x/vi_3d.h"
#include "velocity9x/vi_shader.h"
#include "../r3d/r3d.h"

/* The render interface's write-mask bits (r3d_abi.h V9X_R3D_ABI_WRITE_*),
 * and the CB_TARGET_MASK bits that hold each channel in memory order. */
#define V9X_D3D_VI_WRITE_RED   1ul
#define V9X_D3D_VI_WRITE_GREEN 2ul
#define V9X_D3D_VI_WRITE_BLUE  4ul
#define V9X_D3D_VI_WRITE_ALPHA 8ul
/* CB_TARGET_MASK's alpha bit, written only to an A8R8G8B8 target. */
#define V9X_D3D_VI_CB_MASK_A   8ul
#define V9X_D3D_VI_CB_MASK_B   1ul
#define V9X_D3D_VI_CB_MASK_G   2ul
#define V9X_D3D_VI_CB_MASK_R   4ul

/* A texture format no Carrizo path here samples. */
#define V9X_D3D_VI_TEXTURE_UNKNOWN 0xfffffffful

/* The bound texture as the engine resolved it: format V9X_VI_IMG_FORMAT_*
 * or UNKNOWN, has_alpha for a format whose texels carry it, level 0's
 * pitch in texels, its offset from the framebuffer mapping as every
 * surface offset in a draw is, and whether it has a source colour key.
 * levels: 1, or a chain's count laid out by v9x_vi_3d_mip_layout from
 * offset, sampled across under a mip filter. */
typedef struct v9x_d3d_vi_texture {
    v9x_u32 levels;
    v9x_u32 format;
    v9x_u32 has_alpha;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 pitch_texels;
    v9x_u32 offset;
    v9x_u32 has_key;
    v9x_u32 key;                /* the source key, in the texture's format */
    /* Step 6: a cube the engine placed (its six faces at offset, laid out
     * by v9x_vi_3d_cube_layout, levels each), and signed texels
     * (v9x_d3d_vi_signed_format). Only a pixel shader stage samples
     * either; the fixed-function map refuses both. */
    v9x_u32 cube;
    v9x_u32 snorm;
    /* Slice 5f5: a volume the engine placed, depth slices at level 0,
     * laid out by v9x_vi_3d_volume_layout. Only a pixel shader samples
     * one. */
    v9x_u32 volume;
    v9x_u32 depth;
} V9X_D3D_VI_TEXTURE;

/*
 * A signed (bump) texture format a pixel shader reads, from a surface's
 * pixel format: Direct3D's Q8W8V8U8 (63) as 8_8_8_8 and V8U8 (60) as 8_8,
 * both SNORM, bytes U V W Q from the lowest, by D3DFORMAT under
 * DDPF_D3DFORMAT or DDPF_FOURCC (the runtime hands Q8W8V8U8 as FourCC 3Fh
 * with no bit count, the HD 4600's boot 133), or V8U8 by DirectX 7's
 * DDPF_BUMPDUDV, 16 bits, du FFh and dv FF00h. Fills *format
 * (V9X_VI_IMG_FORMAT_*) and *bytes; nonzero for one of these.
 */
#define V9X_D3D_VI_DDPF_FOURCC     0x00000004ul
#define V9X_D3D_VI_DDPF_BUMPDUDV   0x00080000ul
#define V9X_D3D_VI_DDPF_D3DFORMAT  0x00200000ul
#define V9X_D3D_VI_D3DFMT_V8U8     60ul
#define V9X_D3D_VI_D3DFMT_Q8W8V8U8 63ul
int v9x_d3d_vi_signed_format(v9x_u32 flags, v9x_u32 fourcc, v9x_u32 bits,
                             v9x_u32 du_mask, v9x_u32 dv_mask,
                             v9x_u32 third_mask, v9x_u32 *format,
                             v9x_u32 *bytes);
/*
 * A luminance texture by its pixel format: Direct3D's L16 (81) as
 * IMG_DATA_FORMAT_16, UNORM, two bytes, by D3DFORMAT under DDPF_D3DFORMAT
 * or DDPF_FOURCC, or by DDPF_LUMINANCE with 16 bits and a mask of FFFFh
 * and no alpha. 3DMark03 makes 128-cubed L16 volumes (3DMark03.exe
 * 0x4d3207, 0x4d3dc1). Fills *format and *bytes; nonzero for one.
 */
#define V9X_D3D_VI_DDPF_LUMINANCE  0x00020000ul
#define V9X_D3D_VI_D3DFMT_L16      81ul
int v9x_d3d_vi_luminance_format(v9x_u32 flags, v9x_u32 fourcc,
                                v9x_u32 bits, v9x_u32 mask,
                                v9x_u32 *format, v9x_u32 *bytes);

#define V9X_D3D_VI_REFUSE_NONE            0ul
#define V9X_D3D_VI_REFUSE_TARGET          1ul  /* format, pitch or alignment */
#define V9X_D3D_VI_REFUSE_EXPLICIT        2ul  /* a render-interface draw */
#define V9X_D3D_VI_REFUSE_DEPTH_FUNC      3ul
#define V9X_D3D_VI_REFUSE_BLEND           4ul  /* not built yet */
#define V9X_D3D_VI_REFUSE_ALPHA_TEST      5ul  /* not built yet */
#define V9X_D3D_VI_REFUSE_DEPTH_SURFACE   6ul  /* not Z16 as placed */
#define V9X_D3D_VI_REFUSE_FOG             7ul  /* not built yet */
#define V9X_D3D_VI_REFUSE_COLOR_KEY       8ul  /* not built yet */
#define V9X_D3D_VI_REFUSE_TEXTURE_FORMAT  9ul
#define V9X_D3D_VI_REFUSE_TEXTURE_SHAPE   10ul
#define V9X_D3D_VI_REFUSE_TEXTURE_OP      11ul
#define V9X_D3D_VI_REFUSE_TEXTURE_ADDRESS 12ul
#define V9X_D3D_VI_REFUSE_TEXTURE_FILTER  13ul
#define V9X_D3D_VI_REFUSE_STATE           15ul /* the builder refused */
#define V9X_D3D_VI_REFUSE_ADDRESS         16ul /* the heap not located */
#define V9X_D3D_VI_REFUSE_OVERFLOW        17ul /* the stream outgrew its buffer */
#define V9X_D3D_VI_REFUSE_STENCIL         18ul /* a stencil state not drawn */

/*
 * Where a D24S8's stencil plane starts in the block d3d_vi.c places for
 * it (slice 5f4): after the depth's 1D tiles, pitch_bytes a row (of 32-bit
 * cells) and rows padded to the 8-row tile, on 256 bytes. The plane is a
 * byte a pixel in the same tile mode, pitch_bytes / 4 x rows.
 */
#define V9X_D3D_VI_STENCIL_OFFSET(pitch_bytes, rows) \
    (((pitch_bytes) * (rows) + V9X_D3D_VI_SURFACE_ALIGN - 1ul) & \
     ~(V9X_D3D_VI_SURFACE_ALIGN - 1ul))

/* The pixel shader a draw takes (vi_shader.h, v9x_vi_shader_d3d_ps): each
 * op, then each op with Direct3D's specular added. */
#define V9X_D3D_VI_PS_GOURAUD           0ul
#define V9X_D3D_VI_PS_TEXTURE           1ul
#define V9X_D3D_VI_PS_MODULATE          2ul
#define V9X_D3D_VI_PS_GOURAUD_SPECULAR  3ul
#define V9X_D3D_VI_PS_TEXTURE_SPECULAR  4ul
#define V9X_D3D_VI_PS_MODULATE_SPECULAR 5ul
#define V9X_D3D_VI_PS_COUNT             6ul
#define V9X_D3D_VI_PS_SPECULAR          3ul /* added to an op's number */
/* The alpha test, fog or a colour key: a PS built for the draw from
 * *built (vi_shader.h, v9x_vi_shader_d3d_ps_built), its constants in its
 * code, which the engine sends with the batch. */
#define V9X_D3D_VI_PS_BUILT             6ul
/* DECALALPHA, which has no slot: only ever on the way to _BUILT. */
#define V9X_D3D_VI_PS_DECALALPHA        7ul
/* A decal stage (COLOROP_INPUT): likewise only built. */
#define V9X_D3D_VI_PS_INPUT             8ul

/*
 * One draw's batch state, without what the engine alone knows: the shader,
 * vertex and fence addresses and the vertex count, which it fills. Every
 * surface offset is moved by the heap's GPU address, heap_high:heap_low;
 * a surface the low half would carry out of is refused. depth_bytes is the
 * bound depth surface's bytes per pixel, 0 when none is bound. Fills out
 * and *ps (V9X_D3D_VI_PS_*), and *built when *ps is V9X_D3D_VI_PS_BUILT;
 * returns a V9X_D3D_VI_REFUSE_* reason.
 *
 * A two-unit draw (texcoords1 set; step 4 of docs\plans\ati-gcn-ps11.md)
 * takes texture1 and unit1, null from an engine that draws one unit, which
 * then refuses it. Unit 0's texture fields go in out and unit 1's in
 * unit1, for the engine to turn into the two-unit PS's table
 * (v9x_vi_3d_texture_sharps); *built then has two_units and both
 * combines, and *ps is V9X_D3D_VI_PS_BUILT.
 */
v9x_u32 v9x_d3d_vi_map_draw(const V9X_R3D_DRAW *draw,
                            const V9X_D3D_VI_TEXTURE *texture,
                            const V9X_D3D_VI_TEXTURE *texture1,
                            v9x_u32 heap_high,
                            v9x_u32 heap_low,
                            v9x_u32 depth_bytes,
                            struct v9x_vi_tl_draw *out,
                            struct v9x_vi_tl_draw *unit1,
                            v9x_u32 *ps,
                            struct v9x_vi_d3d_ps *built);

/*
 * A pixel shader stage's texture (step 5 of docs\plans\ati-gcn-ps11.md):
 * sampler resolved as texture into out's texture fields by the one-unit
 * rules, with texture_rgba set, for v9x_vi_3d_texture_sharps to write the
 * stage's T# and S# into a vi_ps11.h table. A V9X_D3D_VI_REFUSE_* reason.
 */
v9x_u32 v9x_d3d_vi_map_shader_unit(const V9X_R3D_TEXTURE *sampler,
                                   const V9X_D3D_VI_TEXTURE *texture,
                                   v9x_u32 heap_high, v9x_u32 heap_low,
                                   struct v9x_vi_tl_draw *out);

/*
 * GFX9 (the Cezanne), after v9x_d3d_vi_map_draw or _map_shader_unit on
 * out: a texture sampled linear (SW_MODE 0, word 3's 24:20, where VI has
 * the tile index) with anisotropy off, its T# in GFX9's layout
 * (texture_gfx9), a chain's pitch field its rows (epitch, vi_3d.h); a
 * cube or volume in v9x_d3d_vi_gfx9_layout's layers; a BC texture
 * refused, which GFX9 does not take linear; a depth buffer's height aligned to its SW_4KB_Z block
 * (gfx9_zorder.h), its pitch already on the block or refused. A
 * V9X_D3D_VI_REFUSE_* reason.
 */
v9x_u32 v9x_d3d_vi_map_gfx9(struct v9x_vi_tl_draw *out);

/*
 * GFX9's linear (SW_LINEAR) texture layout, Mesa addrlib's
 * Gfx9Lib::ComputeSurfaceLinearPadding: every level's rows the base width
 * aligned up to 256 bytes, the levels stacked one under another from
 * level 0 at offset 0, each height half the last rounded up. offsets and
 * pitches (V9X_VI_MIP_LEVELS_MAX each) and total in bytes. V9X_FALSE for
 * bytes other than 1, 2, 4, 8 or 16, a zero side, or levels 0 or past
 * V9X_VI_MIP_LEVELS_MAX. On M-VEYK4N VI's narrower rows read a texture's
 * second row as its first (boot 209, V9XD32 T6 and T22).
 */
v9x_u32 v9x_d3d_vi_gfx9_linear_chain(v9x_u32 bytes, v9x_u32 width,
                                     v9x_u32 height, v9x_u32 levels,
                                     v9x_u32 *offsets, v9x_u32 *pitches,
                                     v9x_u32 *total);

/*
 * GFX9's linear layout of a texture of `layers` layers: 1 for a 2D
 * texture, 6 for a cube's faces, the depth for a volume (Phase 5b
 * slices c and d of docs\plans\ati-cezanne-gfx9-3d.md). addrlib's
 * ComputeSurfaceLinearPadding with numSlices: every layer holds the whole
 * chain as v9x_d3d_vi_gfx9_linear_chain lays it, the layers one after
 * another, sliceSize = pitch x the chain's rows; a 3D level keeps every
 * slice of level 0's spacing (its mipInfo depth is numSlices), so layer
 * s of level n is at offsets[n] + s * *layer_bytes for a cube and a
 * volume alike. offsets and pitches per level, *layer_bytes and *total
 * in bytes; V9X_FALSE as the chain's, or for no layers. Not for DXT:
 * addrlib takes no linear BC texture on GFX9.
 */
/*
 * A DXT texture of width x height texels on GFX9 (Phase 5b slice c):
 * placed as its whole chain, every level its edges allow (*levels), in
 * SW_4KB_S over its 4x4 blocks of block_bytes (8 for DXT1, 16 for DXT3
 * and 5), by gfx9_standard.h's port of addrlib. A GFX9 tiled chain's
 * layout depends on its level count, which the T# states as MAX_MIP, so
 * placing every chain whole lets create_surface, the resolve and the map
 * agree on it whatever levels the runtime made. offsets per level from
 * the chain's base (level 0's is not 0 when the chain sits in one
 * block's mip tail), *chain_pitch in blocks, *pitch_field the T#'s PITCH
 * plus one, *slice_bytes the chain's size. V9X_FALSE for another block
 * size or a side gfx9_standard.h refuses.
 */
v9x_u32 v9x_d3d_vi_gfx9_bc_chain(v9x_u32 block_bytes, v9x_u32 width,
                                 v9x_u32 height, v9x_u32 *levels,
                                 v9x_u32 *offsets, v9x_u32 *chain_pitch,
                                 v9x_u32 *pitch_field, v9x_u32 *slice_bytes);

/*
 * A linear cube on GFX9 of side x side texels and `levels` levels:
 * level-major, each level's six faces slices[n] apart from offsets[n],
 * each level's rows v9x_d3d_vi_gfx9_linear_chain's for that level alone;
 * pitches in bytes. M-VEYK4N read an 8 x 8 two-level cube's level-0
 * faces one level-0 face (2048 bytes) apart (V9XD32 T19 Cube, boot 229),
 * not a whole chain apart as addrlib's linear padding has it; where the
 * sampler looks for level 1 was not measured, so such a cube is sampled
 * at level 0 alone (d3d_vi.c), its other levels placed for the runtime.
 * V9X_FALSE as the chain's.
 */
v9x_u32 v9x_d3d_vi_gfx9_cube_layout(v9x_u32 bytes, v9x_u32 side,
                                    v9x_u32 levels, v9x_u32 *offsets,
                                    v9x_u32 *slices, v9x_u32 *pitches,
                                    v9x_u32 *total);

v9x_u32 v9x_d3d_vi_gfx9_layout(v9x_u32 bytes, v9x_u32 width,
                               v9x_u32 height, v9x_u32 layers,
                               v9x_u32 levels, v9x_u32 *offsets,
                               v9x_u32 *pitches, v9x_u32 *layer_bytes,
                               v9x_u32 *total);

/* Placement d3d_vi.c gives what it binds: every surface on 256 bytes;
 * colour targets and textures in rows of whole 64 bytes (linear aligned,
 * tile index 8); a Z16's rows whole 64 bytes as well, which the core's
 * depth bind wants, and padded to the 8-row tile the DB reads (tile index
 * 5, 1D). */
#define V9X_D3D_VI_SURFACE_ALIGN    256ul
#define V9X_D3D_VI_ROW_ALIGN        64ul
#define V9X_D3D_VI_DEPTH_TILE_ROWS  8ul
#define V9X_D3D_VI_DEPTH_PITCH_UNIT 16ul /* 8 pixels of Z16 */
/* Textures to 4096 a side, the PS 3.0 list's minimum (slice 5f3b of
 * docs\plans\directx9c-shader-model-3.md); it was 2048, which the first
 * Carrizo bring-up chose and recorded no reason for. The T# takes 16384. */
#define V9X_D3D_VI_TEXTURE_SIDE_MAX 4096ul

#endif
