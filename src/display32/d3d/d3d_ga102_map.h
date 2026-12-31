/*
 * The neutral draw description to the GA102's Direct3D state.
 *
 * Pure: no DDHAL header, so scripts\build-host.ps1 compiles it and
 * tests\host\test_d3d_ga102_map.c holds it to its rules. What depends on
 * DirectDraw surfaces - a texture's format, size, pitch and address, the
 * tiled copy of the target and the Z buffer - arrives resolved by
 * d3d_ga102.c, which owns them. Step 5 of docs\plans\nvidia-ga102-3d.md.
 *
 * Accepted is what ga102_d3d.c's programs and state express. Everything
 * else is a refusal with a reason, Direct3D's skip-and-count.
 */
#ifndef VELOCITY9X_D3D_GA102_MAP_H
#define VELOCITY9X_D3D_GA102_MAP_H

#include "velocity9x/types.h"
#include "velocity9x/ga102_d3d.h"
#include "../r3d/r3d.h"

/* What a linear texture's rows are placed on. The table takes 32; 128 is
 * what the 2D class needs of the source of a copy. */
#define V9X_D3D_GA102_PITCH_ALIGN    128ul
#define V9X_D3D_GA102_SURFACE_ALIGN  256ul
#define V9X_D3D_GA102_TEXTURE_SIDE_MAX 4096ul

/* The bound texture as d3d_ga102.c resolved it: format V9X_GA102_D3D_TEX_*,
 * level 0's size, its row pitch in bytes and its address as the channel
 * sees it, and the source colour key when the surface has one. */
typedef struct v9x_d3d_ga102_texture {
    v9x_u32 format;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 pitch;
    v9x_u32 address;
    v9x_u32 has_key;
    v9x_u32 key;
    /* The tiled copy of the whole chain, 0 without one: how a mipmapped or
     * a DXT texture is sampled. */
    v9x_u32 tiled_address;
    v9x_u32 tiled_levels;
    v9x_u32 tiled_block;
    /* A cube map, its tiled copy all six faces'. */
    v9x_u32 cube;
    /* A volume's slices, its tiled copy v9x_ga102_d3d_volume's; else 0. */
    v9x_u32 depth;
} V9X_D3D_GA102_TEXTURE;

/* Where the draw goes: the tiled copy of its target, and the tiled Z when
 * it has one. */
typedef struct v9x_d3d_ga102_view {
    struct v9x_ga102_d3d_surface colour;
    struct v9x_ga102_d3d_surface zeta;
    v9x_u32 zeta_bytes;      /* 2 for Z16, 4 for S8Z24 */
    v9x_u32 with_zeta;
} V9X_D3D_GA102_VIEW;

/* The NV50's numbers where they mean the same, so the counters read alike. */
#define V9X_D3D_GA102_REFUSE_NONE            0ul
#define V9X_D3D_GA102_REFUSE_TARGET          1ul
#define V9X_D3D_GA102_REFUSE_EXPLICIT        2ul  /* a render-interface draw */
#define V9X_D3D_GA102_REFUSE_DEPTH_FUNC      3ul
#define V9X_D3D_GA102_REFUSE_BLEND           4ul
#define V9X_D3D_GA102_REFUSE_ALPHA_FUNC      5ul
#define V9X_D3D_GA102_REFUSE_DEPTH_SURFACE   6ul
/* The Z buffer has no stencil, or a state is not one of Direct3D's. */
#define V9X_D3D_GA102_REFUSE_STENCIL         7ul
#define V9X_D3D_GA102_REFUSE_COLOR_KEY       8ul
#define V9X_D3D_GA102_REFUSE_TEXTURE_FORMAT  9ul
#define V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE   10ul
#define V9X_D3D_GA102_REFUSE_TEXTURE_OP      11ul
#define V9X_D3D_GA102_REFUSE_TEXTURE_ADDRESS 12ul
#define V9X_D3D_GA102_REFUSE_TEXTURE_FILTER  13ul
#define V9X_D3D_GA102_REFUSE_STATE           15ul /* the engine refused */
#define V9X_D3D_GA102_REFUSE_OVERFLOW        17ul /* no room for the draw */
#define V9X_D3D_GA102_REFUSE_PROGRAMS        18ul
/* Not a refusal: a triangle past the guard band or not finite. */
#define V9X_D3D_GA102_DROP_GUARD             19ul

/*
 * One draw. texture has an entry for each unit the draw uses. view may be 0
 * to ask only whether the draw can be drawn: the state's surfaces are then
 * empty. headers and samplers take V9X_GA102_TABLE_WORDS a unit. Returns a
 * V9X_D3D_GA102_REFUSE_* reason; nothing is meaningful on a refusal.
 */
v9x_u32 v9x_d3d_ga102_map_draw(const V9X_R3D_DRAW *draw,
                               const V9X_D3D_GA102_TEXTURE *texture,
                               const V9X_D3D_GA102_VIEW *view,
                               struct v9x_ga102_d3d_state *state,
                               v9x_u32 *headers, v9x_u32 *samplers);

/*
 * One texture alone, a pixel shader's stage: sampler's state and the
 * surface resolved as texture, into their two table entries. The signed
 * formats are taken here only. A V9X_D3D_GA102_REFUSE_* reason.
 */
v9x_u32 v9x_d3d_ga102_map_texture(const V9X_R3D_TEXTURE *sampler,
                                  const V9X_D3D_GA102_TEXTURE *texture,
                                  v9x_u32 *header, v9x_u32 *words);

/*
 * One triangle as the engine should get it. width and height are unit 0's
 * texture when it is point-sampled, else 0. Only a triangle whose corners
 * share one 1/w is changed: 1/w becomes 1, and a coordinate that starts and
 * ends on texel centres moves back by 1/128 of a texel.
 */
void v9x_d3d_ga102_screen_triangle(V9X_R3D_VERTEX *out,
                                   const V9X_R3D_VERTEX *in,
                                   v9x_u32 width, v9x_u32 height);

/* A Z buffer's cell as the HAL composes it, of 2 bytes or 4 (the low 24
 * bits), as the bits of the float the tiled Z holds. */
v9x_u32 v9x_d3d_ga102_depth_bits(v9x_u32 value, v9x_u32 cell_bytes);

/* A V9X_R3D_FORMAT_* target as the engine draws it, a state's
 * target_format; V9X_GA102_D3D_TEX_NONE for one it does not. */
v9x_u32 v9x_d3d_ga102_target_format(v9x_u32 format);

/* A pixel as the HAL packs a clear's, R5G6B5 of 2 bytes or A8R8G8B8 of 4,
 * as red, green, blue and alpha, floats' bits. */
void v9x_d3d_ga102_clear_colour(v9x_u32 pixel, v9x_u32 bytes, v9x_u32 *rgba);

/* The V9X_GA102_D3D_CLEAR_* parts of a cell that mask's bits are, 0 for all
 * of it: a 32-bit cell's depth is its low 24 bits, its stencil the top
 * byte. 0 for a mask that is part of either. */
v9x_u32 v9x_d3d_ga102_fill_parts(v9x_u32 mask, v9x_u32 cell_bytes);

#endif
