/*
 * The neutral draw description to the GT218's Tesla 3D state.
 *
 * Pure: no DDHAL header, so scripts\build-host.ps1 compiles it and
 * tests\host\test_d3d_nv50_map.c holds it to its rules. What depends on
 * DirectDraw surfaces - a texture's format, size, pitch and offset -
 * arrives resolved by d3d_nv50.c, which owns them. Step 5a of
 * docs\plans\nvidia-gt218-3d-z.md: linear targets, no depth buffer yet.
 *
 * Accepted is what nv50_d3d.c's programs and state express. Everything
 * else is a refusal with a reason, Direct3D's skip-and-count.
 *
 * Addresses: the channel's VM is the identity over video memory and BAR1
 * maps it from 0, so a surface's offset from the framebuffer mapping is
 * its VM address (eng_nv50.c).
 */
#ifndef VELOCITY9X_D3D_NV50_MAP_H
#define VELOCITY9X_D3D_NV50_MAP_H

#include "velocity9x/types.h"
#include "velocity9x/nv50_d3d.h"
#include "../r3d/r3d.h"

/* The render interface's write-mask bits (r3d_abi.h V9X_R3D_ABI_WRITE_*). */
#define V9X_D3D_NV50_WRITE_RED   1ul
#define V9X_D3D_NV50_WRITE_GREEN 2ul
#define V9X_D3D_NV50_WRITE_BLUE  4ul

/* A texture format nothing here samples. */
#define V9X_D3D_NV50_TEXTURE_UNKNOWN 0ul

/* The bound texture as d3d_nv50.c resolved it: format V9X_NV50_D3D_TEX_*
 * or UNKNOWN, level 0's size, its row pitch in bytes and its offset, and
 * the source colour key when the surface has one. */
typedef struct v9x_d3d_nv50_texture {
    v9x_u32 format;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 pitch;
    v9x_u32 offset;
    v9x_u32 has_key;
    v9x_u32 key;
    /* A cube map: the VM address of its tiled level-0 copy (nv50_d3d.h's
     * cube layout), sampled in place of the linear face at offset; 0 for
     * any other texture. */
    v9x_u32 cube_address;
    /* A mipmapped texture with a tiled copy of its chain in the pool
     * (docs\plans\nvidia-gt218-mipmaps.md): the copy's VM address, its
     * level count and level 0's tile mode; mip_address 0 for any other.
     * Read only when the stage's min filter is a mip filter. */
    v9x_u32 mip_address;
    v9x_u32 mip_levels;
    v9x_u32 mip_tile_mode;
    /* A cube's tiled copy: its levels per face and level 0's tile mode
     * (nv50_d3d.h's cube layout). Read with cube_address. */
    v9x_u32 cube_levels;
    v9x_u32 cube_tile_mode;
} V9X_D3D_NV50_TEXTURE;

#define V9X_D3D_NV50_REFUSE_NONE            0ul
#define V9X_D3D_NV50_REFUSE_TARGET          1ul  /* format, pitch or base */
#define V9X_D3D_NV50_REFUSE_EXPLICIT        2ul  /* a render-interface draw */
#define V9X_D3D_NV50_REFUSE_DEPTH_FUNC      3ul
#define V9X_D3D_NV50_REFUSE_BLEND           4ul
#define V9X_D3D_NV50_REFUSE_ALPHA_FUNC      5ul
#define V9X_D3D_NV50_REFUSE_DEPTH_SURFACE   6ul  /* no shadow target yet */
#define V9X_D3D_NV50_REFUSE_COLOR_KEY       8ul  /* no kill in the programs */
#define V9X_D3D_NV50_REFUSE_TEXTURE_FORMAT  9ul
#define V9X_D3D_NV50_REFUSE_TEXTURE_SHAPE   10ul
#define V9X_D3D_NV50_REFUSE_TEXTURE_OP      11ul
#define V9X_D3D_NV50_REFUSE_TEXTURE_ADDRESS 12ul
#define V9X_D3D_NV50_REFUSE_TEXTURE_FILTER  13ul
#define V9X_D3D_NV50_REFUSE_STATE           15ul /* the engine refused */
#define V9X_D3D_NV50_REFUSE_OVERFLOW        17ul /* the push outgrew its area */
#define V9X_D3D_NV50_REFUSE_PROGRAMS        18ul /* the two-unit cache is full */
/* Not a refusal: one triangle dropped as past the guard band or not
 * finite (d3d_nv50.c), counted with the refusals. */
#define V9X_D3D_NV50_DROP_GUARD             19ul
/* A stencil-tested draw with no stencil in its Z buffer, or an op or
 * function this does not know. Code 7 was free; the snapshot counts codes
 * below 20 (M64Policy07). */
#define V9X_D3D_NV50_REFUSE_STENCIL         7ul

/*
 * Placement rules every surface the engine binds keeps: rows on 64 bytes
 * and bases on 256, which is what every surface measured so far had. The
 * hardware's own minimum is not measured; a surface off these is refused
 * rather than drawn on a guess.
 */
#define V9X_D3D_NV50_PITCH_ALIGN     64ul
#define V9X_D3D_NV50_SURFACE_ALIGN   256ul
#define V9X_D3D_NV50_TEXTURE_SIDE_MAX 2048ul

/*
 * Step 5b's shadow targets (docs\plans\nvidia-gt218-3d-z.md, option A):
 * a pitch-linear target cannot have a Z buffer, so a Z-tested draw goes
 * to a tiled colour shadow of its target, which d3d_nv50.c places beside
 * each Z buffer and copies to and from the linear target. Both are tiled
 * (V9X_D3D_NV50_TILE_MODE), the colour addressed through the kind-70h
 * window and the Z through its format's, and both are the Z buffer's
 * size, at least the target's.
 */
#define V9X_D3D_NV50_TILE_MODE       0x10ul  /* two GOBs, 8 rows a block */
#define V9X_D3D_NV50_TILE_ROWS       8ul
#define V9X_D3D_NV50_TILE_ROW_BYTES  64ul

typedef struct v9x_d3d_nv50_shadow_view {
    struct v9x_nv50_surface colour;
    struct v9x_nv50_surface zeta;
    v9x_u32 zeta_format;
    /* Zero when the shadow holds the target but this draw has no Z
     * buffer of its own: it draws into the shadow, untested. */
    v9x_u32 with_zeta;
    /* The application's cell: 2 for a 16-bit Z buffer (Z16, or Z24S8 on
     * the G96, which has no Z16), 4 for D24X8 and D24S8 (Z24S8); zero is
     * read as 2. stencil is nonzero for D24S8 alone. */
    v9x_u32 cell_bytes;
    v9x_u32 stencil;
} V9X_D3D_NV50_SHADOW_VIEW;

/* A tiled surface's row bytes and rows, as placed: rows of 64 bytes and
 * whole 8-row blocks, for tile mode V9X_D3D_NV50_TILE_MODE. */
void v9x_d3d_nv50_tiled_layout(v9x_u32 width, v9x_u32 height, v9x_u32 bytes,
                               v9x_u32 *pitch, v9x_u32 *rows);

/*
 * One draw: the state (the fragment program's register count from
 * fp_registers, indexed by variant), the texture's TIC and TSC words when
 * it is textured, and whether the vertices carry specular. shadow is null
 * for a draw straight into the linear target. Returns a
 * V9X_D3D_NV50_REFUSE_* reason; nothing is meaningful on a refusal.
 *
 * A two-unit draw (texcoords1 set; step 5 of nvidia-gt218-ps11.md) reads
 * texture[1] as unit 1's and writes its tables after unit 0's, so texture
 * names two and tic and tsc have room for two entries each. It sets
 * state->two_units and state->combine; the program's start and register
 * count are the caller's (its program cache).
 */
v9x_u32 v9x_d3d_nv50_map_draw(const V9X_R3D_DRAW *draw,
                              const V9X_D3D_NV50_TEXTURE *texture,
                              const V9X_D3D_NV50_SHADOW_VIEW *shadow,
                              const v9x_u32 *fp_registers,
                              struct v9x_nv50_d3d_state *state,
                              v9x_u32 *tic, v9x_u32 *tsc,
                              v9x_u32 *with_specular);

/*
 * One pixel shader stage's texture (sampler as the draw describes it,
 * resolved as texture) into its TIC and TSC words, by the same rules as a
 * fixed-function draw's: a V9X_D3D_NV50_REFUSE_* reason.
 */
v9x_u32 v9x_d3d_nv50_map_unit(const V9X_R3D_TEXTURE *sampler,
                              const V9X_D3D_NV50_TEXTURE *texture,
                              v9x_u32 *tic, v9x_u32 *tsc);

/*
 * A fill of [left, right) by [top, bottom) of the shadow view's Z buffer,
 * as a draw: two triangles, depth test ALWAYS, every colour channel
 * masked, the shadow's colour as the target it does not write. value is
 * the cell as the HAL composes it: the 16-bit full scale for a 2-byte
 * cell; for a 4-byte one the depth in the low 24 bits on their own full
 * scale and a D24S8's stencil in the top byte. parts says what is
 * written: FILL_DEPTH writes the depth (else depth writes are off), and
 * FILL_STENCIL the stencil, by an ALWAYS test replacing all eight bits
 * (only on a view with stencil). Fills state and six vertices; zero for
 * no part, a stencil part without a stencil, or a rectangle that is empty
 * or past the buffer.
 */
#define V9X_D3D_NV50_FILL_DEPTH      1ul
#define V9X_D3D_NV50_FILL_STENCIL    2ul
int v9x_d3d_nv50_depth_fill_draw(const V9X_D3D_NV50_SHADOW_VIEW *shadow,
                                 v9x_u32 left, v9x_u32 top, v9x_u32 right,
                                 v9x_u32 bottom, v9x_u32 value,
                                 v9x_u32 parts,
                                 const v9x_u32 *fp_registers,
                                 struct v9x_nv50_d3d_state *state,
                                 V9X_R3D_VERTEX *vertices);

#endif
