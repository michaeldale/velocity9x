#ifndef VELOCITY9X_D3D_I9XX_DX9_H
#define VELOCITY9X_D3D_I9XX_DX9_H

/*
 * DirectX 9's states as the render interface states them (r3d.h), in the
 * Gen3 sampler's and pipeline's own terms (velocity9x\i9xx_dx9.h), and
 * where a volume's slices sit. Pure logic, host-tested; the engine
 * (d3d_i9xx.c) binds the result.
 */
#include "../r3d/r3d.h"
#include "velocity9x/i9xx_dx9.h"
#include "d3d_i9xx_target.h"

/*
 * The draw's blend: S6 factor codes, both zero for an opaque draw, and the
 * function, constant colour and write disables in `state`, whose blend
 * fields it sets whole. target_alpha nonzero when the target keeps an
 * alpha. 0, with the draw opaque, for a factor or function Direct3D does
 * not define; the write disables stand either way.
 */
int v9x_d3d_i9xx_dx9_blend(const V9X_R3D_DRAW *draw, v9x_u16 target_alpha,
                           struct v9x_i9xx_dx9_state *state,
                           v9x_u32 *src_out, v9x_u32 *dst_out);

/* The draw's depth offset, none without a depth buffer (depthed zero).
 * Sets state's offset fields whole. */
void v9x_d3d_i9xx_dx9_offset(const V9X_R3D_DRAW *draw, int depthed,
                             struct v9x_i9xx_dx9_state *state);

/* Whether every address the texture states is one the sampler has. */
int v9x_d3d_i9xx_dx9_addresses(const V9X_R3D_TEXTURE *texture);

/*
 * The texture's sampler beyond the plain form, whose three axes are
 * plain_mode (V9X_I9XX_TEXCOORDMODE_*). clamp_only nonzero for a map that
 * only clamps: a cube, or edges that are not powers of two. depth is a
 * volume's slices, 0 for a 2D map or cube. `set` is zero when the plain
 * form says it all, so such a draw's stream does not change.
 */
void v9x_d3d_i9xx_dx9_sampler(const V9X_R3D_TEXTURE *texture,
                              v9x_u32 plain_mode, v9x_u32 clamp_only,
                              v9x_u32 depth,
                              struct v9x_i9xx_dx9_sampler *sampler);

/*
 * A volume as the sampler reads one, Mesa gallium's i945_texture_layout_3d:
 * a level's slices side by side, one to a row at level 0 and twice as many
 * each level down while a slice is over four texels wide, the rows of them
 * below each other. `stacked` is the 915's (i915_texture_layout_3d), where
 * each slice of level 0 heads a stack of nine levels' rows and level L's
 * slice z is in stack z. The pitch is level 0's row to four bytes, which
 * both take the slices' places from, so it is never widened.
 *
 * Edges powers of two to V9X_D3D_I9XX_VOLUME_EXTENT, 1 to log2(largest) + 1
 * levels, 2 or 4 bytes a texel; anything else V9X_FALSE, the tree zeroed.
 */
#define V9X_D3D_I9XX_VOLUME_EXTENT 256ul
#define V9X_D3D_I9XX_VOLUME_LEVELS 9ul

struct v9x_d3d_i9xx_voltree {
    v9x_u32 levels;
    v9x_u32 pitch;
    v9x_u32 rows;
    v9x_u32 depth;
    /* Each level's first row; a slice's step across in bytes, slices to a
     * row, and a row of slices' step down. */
    v9x_u32 first_row[V9X_D3D_I9XX_VOLUME_LEVELS];
    v9x_u32 across[V9X_D3D_I9XX_VOLUME_LEVELS];
    v9x_u32 per_row[V9X_D3D_I9XX_VOLUME_LEVELS];
    v9x_u32 down[V9X_D3D_I9XX_VOLUME_LEVELS];
};

v9x_u16 v9x_d3d_i9xx_layout_volume(v9x_u32 width, v9x_u32 height,
                                   v9x_u32 depth, v9x_u32 levels,
                                   v9x_u16 stacked, v9x_u32 texel_bytes,
                                   struct v9x_d3d_i9xx_voltree *tree);
/* Slice z of a level, in bytes from the block's start. The level is one of
 * the tree's and z within it, which the caller checks. */
v9x_u32 v9x_d3d_i9xx_volume_offset(const struct v9x_d3d_i9xx_voltree *tree,
                                   v9x_u32 level, v9x_u32 z);

/*
 * The layout for a volume a program may lock (D3DUSAGE_DYNAMIC). LockBox
 * answers one slice pitch for a level, and the 945's layout has no such
 * number for a level whose slices stand side by side. So level 0 keeps the
 * sampler's place, and the levels below follow it a slice under another:
 * the program can fill them all, and the sampler is to use level 0 alone.
 * The 915's stacks are even at every level and stay as they are.
 * *sampled is the levels the sampler may use.
 */
v9x_u16 v9x_d3d_i9xx_layout_volume_locked(
    v9x_u32 width, v9x_u32 height, v9x_u32 depth, v9x_u32 levels,
    v9x_u16 stacked, v9x_u32 texel_bytes, struct v9x_d3d_i9xx_voltree *tree,
    v9x_u32 *sampled);
/* A level's slice pitch in bytes, or 0 where its slices are not evenly
 * apart. */
v9x_u32 v9x_d3d_i9xx_volume_slice_pitch(
    const struct v9x_d3d_i9xx_voltree *tree, v9x_u32 level);

#endif /* VELOCITY9X_D3D_I9XX_DX9_H */
