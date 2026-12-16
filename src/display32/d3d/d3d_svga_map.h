/*
 * The neutral draw description to SVGA3D's render and texture states
 * (docs\plans\vm-family.md, Phase 5).
 *
 * Pure: no DDHAL header, so scripts\build-host.ps1 compiles it and
 * tests\host\test_d3d_svga_map.c holds it to its rules. What depends on
 * DirectDraw surfaces arrives already resolved by d3d_svga.c, which owns
 * the host's surfaces and binds them.
 *
 * SVGA3D's fixed function is Direct3D 9's, and most of its numbers are
 * Direct3D's too: compare functions, blend factors, stencil operations and
 * texture addresses pass unchanged. What is translated is the DirectX 5
 * texture blend, into stage 0's combiners, and the source colour key,
 * which the host is not asked for: d3d_svga.c gives a keyed texture's copy
 * an alpha of 0 in the key's texels, and the draw tests for it.
 *
 * One texture unit or two, with their mip chains. Anything else is a
 * refusal with a reason, Direct3D's skip-and-count.
 */
#ifndef VELOCITY9X_D3D_SVGA_MAP_H
#define VELOCITY9X_D3D_SVGA_MAP_H

#include "velocity9x/types.h"
#include "velocity9x/svga3d_cmd.h"
#include "../r3d/r3d.h"

#define V9X_D3D_SVGA_REFUSE_NONE     0ul
#define V9X_D3D_SVGA_REFUSE_TARGET   1ul  /* not 565, 1555 or 8888 */
#define V9X_D3D_SVGA_REFUSE_EXPLICIT 2ul  /* a bad scissor, CPU levels or
                                             a second unit without its
                                             coordinates or a first */
#define V9X_D3D_SVGA_REFUSE_DEPTH    3ul  /* a compare out of range */
#define V9X_D3D_SVGA_REFUSE_BLEND    4ul
#define V9X_D3D_SVGA_REFUSE_ALPHA    5ul
#define V9X_D3D_SVGA_REFUSE_STENCIL  6ul
#define V9X_D3D_SVGA_REFUSE_SHADE    7ul
#define V9X_D3D_SVGA_REFUSE_KEY      8ul  /* a key the alpha test cannot
                                             express beside the
                                             application's own */
#define V9X_D3D_SVGA_REFUSE_FORMAT   9ul  /* a texture not sampled */
#define V9X_D3D_SVGA_REFUSE_PROGRAM  10ul /* a pixel shader not built, or
                                             no room for it */
#define V9X_D3D_SVGA_REFUSE_OP       11ul
#define V9X_D3D_SVGA_REFUSE_ADDRESS  12ul
#define V9X_D3D_SVGA_REFUSE_FILTER   13ul
#define V9X_D3D_SVGA_REFUSE_MEMORY   14ul /* d3d_svga.c's: no room for a
                                             surface's copy */

/* The bound texture as the engine resolved it. */
typedef struct v9x_d3d_svga_texture {
    int known;              /* a format this engine samples */
    int has_alpha;          /* the application's own format has alpha */
    int has_key;            /* the surface carries a source colour key */
    v9x_u32 levels;         /* of its mip chain, 1 for level 0 alone */
    int cube;               /* six faces */
    int volume;             /* slices, addressed in w as in u */
} V9X_D3D_SVGA_TEXTURE;

/* The fixed function's units, and the stages a pixel shader samples. */
#define V9X_D3D_SVGA_UNITS       2u
#define V9X_D3D_SVGA_STAGES      16u

#define V9X_D3D_SVGA_RENDER_MAX  80u
#define V9X_D3D_SVGA_TEXTURE_MAX 16u

/* One draw's states, name and value, every one stated on every draw: what
 * has not changed since the last is the engine's to leave out. */
typedef struct v9x_d3d_svga_state {
    v9x_u32 render[V9X_D3D_SVGA_RENDER_MAX * 2u];
    v9x_u32 render_count;
    v9x_u32 texture[V9X_D3D_SVGA_STAGES][V9X_D3D_SVGA_TEXTURE_MAX * 2u];
    v9x_u32 texture_count[V9X_D3D_SVGA_STAGES];
    v9x_u32 textured;       /* units drawn with: 0, 1 or 2 */
    v9x_u32 keyed;          /* sample the keyed copy */
    v9x_u32 uses_depth;     /* the depth surface is read or written */
    v9x_u32 scissor_enable;
    struct v9x_svga3d_rect scissor;
    v9x_u32 overflow;       /* a list above was too short: a bug */
} V9X_D3D_SVGA_STATE;

/* resolved is V9X_D3D_SVGA_UNITS long, or null for an untextured draw. */
v9x_u32 v9x_d3d_svga_map_draw(const V9X_R3D_DRAW *draw,
                              const V9X_D3D_SVGA_TEXTURE *resolved,
                              V9X_D3D_SVGA_STATE *state);

/* The same for a draw under a pixel shader: `draw` as the engine passes it
 * has no texture, fog, specular or key, which are the program's, and the
 * stages of `bound` are sampled as `textures` says. Both are
 * V9X_D3D_SVGA_STAGES long. */
v9x_u32 v9x_d3d_svga_map_shader(const V9X_R3D_DRAW *draw,
                                const V9X_R3D_TEXTURE *textures,
                                const V9X_D3D_SVGA_TEXTURE *resolved,
                                v9x_u32 bound, V9X_D3D_SVGA_STATE *state);

/* One texel of `bytes` (2 or 4) and the colour masks of its format, as the
 * keyed copy holds it: A8R8G8B8, alpha 0 where its colour is the key's and
 * otherwise its own (FFh for a format without). */
typedef struct v9x_d3d_svga_layout {
    v9x_u32 bytes;
    v9x_u32 red_mask;
    v9x_u32 green_mask;
    v9x_u32 blue_mask;
    v9x_u32 alpha_mask;     /* 0 for none */
} V9X_D3D_SVGA_LAYOUT;

v9x_u32 v9x_d3d_svga_key_texel(const V9X_D3D_SVGA_LAYOUT *layout,
                               v9x_u32 key, v9x_u32 texel);

/* A target's fill value, in its own format, as CLEAR takes a colour. */
v9x_u32 v9x_d3d_svga_fill_colour(v9x_u32 format, v9x_u32 value);

#endif
