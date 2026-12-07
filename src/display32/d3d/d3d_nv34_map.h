/*
 * The neutral draw description to the GeForce FX 5200's (NV34, Rankine)
 * 3D builder state.
 *
 * Pure: no DDHAL header, so scripts\build-host.ps1 compiles it and
 * tests\host\test_d3d_nv34_map.c holds it to its rules. What depends on
 * DirectDraw surfaces - a texture's format, size and where its swizzled
 * copy is - arrives already resolved by d3d_nv34.c, which owns them.
 * d3d_rv280_map.h is the model.
 *
 * Accepted is what the builder (src\chipsets\nvidia\nv34\nv34_3d.c)
 * expresses and the V9XN343D probes drew right on M-28DFMK at 16 and
 * 32 bpp (docs\decisions\2026-12-06-nv34-3d-phase3.md): Gouraud TL
 * vertices through the fixed-function path, which divides by w, Z16 with
 * an R5G6B5 target and Z24S8 with X8R8G8B8, the depth test with every
 * function (LESS measured), the blend factors (SRCALPHA / INVSRCALPHA
 * measured), the alpha test (GREATER measured), swizzled textures in
 * R5G6B5, A1R5G5B5, A4R4G4B4, A8R8G8B8 and X8R8G8B8, nearest (measured)
 * or bilinear, wrapped (measured) or clamped, the DX5 texture blends by
 * the keyed fragment program, specular, and fog whose factor goes in
 * texture coordinate set 7 (the specular alpha reads 1.0 on this path).
 * Flat shading is the back end's: it sends every vertex of a triangle the
 * first one's colours. Everything else is a refusal with a reason.
 *
 * Mip chains are sampled under a mip min filter (the GL mip codes).
 * Source colour keys by a keyed copy and the alpha test (below).
 * DXT, a second unit (v9x_d3d_nv34_map_draw2), and the front-face
 * stencil on the Z24S8 cell.
 * Not yet: the render interface's explicit draws.
 */
#ifndef VELOCITY9X_D3D_NV34_MAP_H
#define VELOCITY9X_D3D_NV34_MAP_H

#include "velocity9x/types.h"
#include "velocity9x/nv34_3d.h"
#include "../r3d/r3d.h"

/* A texture format no NV34 path here samples. */
#define V9X_D3D_NV34_TEXTURE_UNKNOWN 0xfffffffful

/* The bound texture as the engine resolved it: its V9X_NV34_3D_TEXFMT_*
 * (or UNKNOWN), whether it has alpha, its power-of-two size, and the
 * video-memory offset of the swizzled copy the engine samples (from the
 * start of video memory, as every offset in a draw is). */
typedef struct v9x_d3d_nv34_texture {
    v9x_u32 format;
    int has_alpha;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 offset;
    /* The surface has a source colour key (DDRAWISURF_HASCKEYSRCBLT). */
    int has_key;
    /* Levels in the copy, packed at v9x_nv34_3d_level_offset; 0 or 1 for
     * level 0 alone. */
    v9x_u32 levels;
    /* The source key's low value, in the texture's own format. */
    v9x_u32 key;
} V9X_D3D_NV34_TEXTURE;

/*
 * Source colour keys, by the alpha test. The engine samples a swizzled
 * copy the HAL builds, never the application's texels, so a keyed draw
 * asks for a keyed copy: the texels whose colour bits equal the key get
 * alpha 0, the rest keep their alpha or get alpha 1. A copy of a format
 * without alpha is built in the nearest one with it: R5G6B5 as A1R5G5B5
 * (green loses its low bit), X8R8G8B8 as A8R8G8B8. An unkeyed draw asks
 * for the plain copy again. The RV280 keys the same way, in place
 * (d3d_rv280_map.h); a copy leaves what the application wrote alone.
 */
v9x_u32 v9x_d3d_nv34_key_format(v9x_u32 format);
/* One texel of `format` in the keyed copy, in v9x_d3d_nv34_key_format's
 * format; 16-bit texels in the low half. */
v9x_u32 v9x_d3d_nv34_key_texel(v9x_u32 format, v9x_u32 key, v9x_u32 texel);

#define V9X_D3D_NV34_REFUSE_NONE            0ul
#define V9X_D3D_NV34_REFUSE_TARGET          1ul  /* not RGB565/XRGB8888 */
#define V9X_D3D_NV34_REFUSE_EXPLICIT        2ul  /* an explicit draw, CPU
                                                    levels or a second
                                                    unit */
#define V9X_D3D_NV34_REFUSE_DEPTH_FUNC      3ul
#define V9X_D3D_NV34_REFUSE_BLEND           4ul
#define V9X_D3D_NV34_REFUSE_ALPHA_FUNC      5ul
#define V9X_D3D_NV34_REFUSE_DEPTH_SURFACE   6ul  /* not the target's depth */
#define V9X_D3D_NV34_REFUSE_SHADE           7ul
#define V9X_D3D_NV34_REFUSE_COLOR_KEY       8ul
#define V9X_D3D_NV34_REFUSE_TEXTURE_FORMAT  9ul
#define V9X_D3D_NV34_REFUSE_TEXTURE_SHAPE   10ul
#define V9X_D3D_NV34_REFUSE_TEXTURE_OP      11ul /* DECALMASK and the like */
#define V9X_D3D_NV34_REFUSE_TEXTURE_ADDRESS 12ul
#define V9X_D3D_NV34_REFUSE_TEXTURE_FILTER  13ul
#define V9X_D3D_NV34_REFUSE_STENCIL         14ul
#define V9X_D3D_NV34_REFUSE_STATE           16ul /* the builder refused */

/* One draw's builder state. The program comes from key through
 * v9x_nv34_ffp_build. depth_func, alpha_func and the blend factors are the
 * builder's GL codes. flat: send each triangle's first vertex's colour
 * and specular with all three. */
typedef struct v9x_d3d_nv34_state {
    struct v9x_nv34_3d_target target;
    struct v9x_nv34_ffp_key key;
    v9x_u32 depth_test;
    v9x_u32 depth_write;
    v9x_u32 depth_func;
    v9x_u32 blend;
    v9x_u32 src_blend;
    v9x_u32 dst_blend;
    v9x_u32 alpha_test;
    v9x_u32 alpha_func;
    v9x_u32 alpha_ref;
    v9x_u32 textured;
    struct v9x_nv34_3d_texture texture;
    v9x_u32 flat;
    /* A keyed draw: sample the copy keyed for colour_key. */
    v9x_u32 key_draw;
    v9x_u32 colour_key;
    /* Unit 1, D3D's stage 1, when textured1 is set (key.stage1 too). */
    v9x_u32 textured1;
    struct v9x_nv34_3d_texture texture1;
    /* The front-face stencil test and ops; enable 0 when off. */
    struct v9x_nv34_3d_stencil stencil;
} V9X_D3D_NV34_STATE;

/* GL comparison codes for V9X_R3D_CMP_* (200h never .. 207h always), and
 * the blend factors; 0 when there is none. */
v9x_u32 v9x_d3d_nv34_compare(v9x_u32 cmp, v9x_u32 *code);
v9x_u32 v9x_d3d_nv34_factor(v9x_u32 factor, v9x_u32 *code);

/*
 * One draw's builder state. depth_bytes is the bound depth surface's
 * bytes per pixel, 0 when none is bound. resolved may be null for an
 * untextured draw. Returns a V9X_D3D_NV34_REFUSE_* reason; on NONE,
 * state is ready for v9x_nv34_3d_build_init and the program build.
 */
v9x_u32 v9x_d3d_nv34_map_draw(const V9X_R3D_DRAW *draw,
                              const V9X_D3D_NV34_TEXTURE *resolved,
                              v9x_u32 depth_bytes,
                              V9X_D3D_NV34_STATE *state);
/* The same with a second unit: resolved1 is texture1's, null when the
 * draw has none. A draw with texcoords1 is refused without it. */
v9x_u32 v9x_d3d_nv34_map_draw2(const V9X_R3D_DRAW *draw,
                               const V9X_D3D_NV34_TEXTURE *resolved,
                               const V9X_D3D_NV34_TEXTURE *resolved1,
                               v9x_u32 depth_bytes,
                               V9X_D3D_NV34_STATE *state);

#endif
