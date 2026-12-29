#ifndef VELOCITY9X_I9XX_DX9_H
#define VELOCITY9X_I9XX_DX9_H

/*
 * DirectX 9's render and sampler states on Gen3 (step 5f of docs\plans\
 * directx9c-shader-model-3.md): the blend functions, the constant blend
 * colour, per-channel write disables, the depth offset, and the sampler's
 * LOD bias, anisotropy, border, mirror-once and per-axis addressing, with
 * a volume map's depth. 32-bit HAL and host tests only: I9XXCODE is full.
 *
 * All of it is passes over a block the state builders have just built, as
 * the retarget and stencil passes are, and packets sent ahead of it. A draw
 * that uses none of it sends the dwords it always sent.
 *
 * Every field is from Mesa gallium src\gallium\drivers\i915\i915_reg.h and
 * the state functions named beside it.
 */
#include "velocity9x/intel_gen3_3d.h"

#if V9X_I9XX_TWO_UNITS

/* S6_CBUF_BLEND_FUNC, beside V9X_I9XX_BLENDFUNC_ADD (0). */
#define V9X_I9XX_BLENDFUNC_SUBTRACT      ((v9x_u32)1ul)
#define V9X_I9XX_BLENDFUNC_REVSUBTRACT   ((v9x_u32)2ul)
#define V9X_I9XX_BLENDFUNC_MIN           ((v9x_u32)3ul)
#define V9X_I9XX_BLENDFUNC_MAX           ((v9x_u32)4ul)
#define V9X_I9XX_S6_BLEND_FUNC_MASK      ((v9x_u32)0x00007000ul)

/* S5_WRITEDISABLE_*; alpha's is V9X_I9XX_S5_WRITEDISABLE_ALPHA. */
#define V9X_I9XX_S5_WRITEDISABLE_RED     ((v9x_u32)0x40000000ul)
#define V9X_I9XX_S5_WRITEDISABLE_GREEN   ((v9x_u32)0x20000000ul)
#define V9X_I9XX_S5_WRITEDISABLE_BLUE    ((v9x_u32)0x10000000ul)
#define V9X_I9XX_S5_WRITEDISABLE_MASK    ((v9x_u32)0xf0000000ul)
#define V9X_I9XX_S5_DEPTH_OFFSET_ENABLE  ((v9x_u32)0x02000000ul)

/* _3DSTATE_CONST_BLEND_COLOR_CMD, then the colour as ARGB bytes
 * (i915_state_dynamic.c). */
#define V9X_I9XX_3DSTATE_CONST_BLEND     ((v9x_u32)0x7d880000ul)
/* _3DSTATE_DEPTH_OFFSET_SCALE, then the slope's factor as a float; and S7,
 * the constant part, loaded alone (i915_create_rasterizer_state). */
#define V9X_I9XX_3DSTATE_DEPTH_SCALE     ((v9x_u32)0x7d970000ul)
#define V9X_I9XX_I1_LOAD_S7              ((v9x_u32)0x00000800ul)
#define V9X_I9XX_LOAD_S7_DWORD \
    (V9X_I9XX_3DSTATE_LOAD_STATE_IMM1 | V9X_I9XX_I1_LOAD_S7)

/* SS2's LOD bias: signed, sixteenths of a level (i915_state.c,
 * i915_create_sampler_state). */
#define V9X_I9XX_SS2_LOD_BIAS_SHIFT      5u
#define V9X_I9XX_SS2_LOD_BIAS_FIELD      ((v9x_u32)0x1fful)
/* A filter field's three bits. */
#define V9X_I9XX_SS2_FILTER_FIELD        ((v9x_u32)7ul)
/* FILTER_ANISOTROPIC, and SS2's ratio bit: clear for 2:1, set for 4:1,
 * the most the part has. */
#define V9X_I9XX_FILTER_ANISOTROPIC      ((v9x_u32)2ul)
#define V9X_I9XX_SS2_MAX_ANISO_4         ((v9x_u32)0x00000008ul)
#define V9X_I9XX_ANISO_RATIO_MAX         ((v9x_u32)4ul)
/* TEXCOORDMODE_CLAMP_BORDER and _MIRROR_ONCE, beside WRAP, MIRROR and
 * CLAMP_EDGE. CUBE (3) is never sent: Mesa's cube sampler clamps. */
#define V9X_I9XX_TEXCOORDMODE_BORDER     ((v9x_u32)4ul)
#define V9X_I9XX_TEXCOORDMODE_MIRRORONCE ((v9x_u32)5ul)
#define V9X_I9XX_TEXCOORDMODE_FIELD      ((v9x_u32)7ul)
/* MS4_VOLUME_DEPTH: the slices less one. */
#define V9X_I9XX_MS4_VOLUME_DEPTH_MASK   ((v9x_u32)0x000000fful)

/* The draw's render states. All zero is a draw that uses none. */
struct v9x_i9xx_dx9_state {
    v9x_u32 blend_func;         /* V9X_I9XX_BLENDFUNC_* */
    v9x_u32 write_disable;      /* V9X_I9XX_S5_WRITEDISABLE_* */
    v9x_u32 blend_colour_set;   /* a factor reads blend_colour */
    v9x_u32 blend_colour;       /* ARGB bytes */
    v9x_u32 offset_set;         /* the depth offset is on */
    v9x_u32 offset_constant;    /* S7, a depth of 0 to 1, float bits */
    v9x_u32 offset_scale;       /* the slope's factor, float bits */
};

/* One sampler beyond what v9x_i9xx_texture states. `set` zero is the plain
 * sampler, the rest unread. */
struct v9x_i9xx_dx9_sampler {
    v9x_u32 set;
    v9x_u32 mode_u;             /* V9X_I9XX_TEXCOORDMODE_* */
    v9x_u32 mode_v;
    v9x_u32 mode_w;
    v9x_u32 lod_bias;           /* SS2's field, unshifted */
    v9x_u32 aniso;              /* 0, 2 or 4 */
    v9x_u32 border;             /* SS4, ARGB bytes */
    v9x_u32 depth;              /* a volume's slices less one, else 0 */
};

/* Whether every field is one the passes emit, for a draw that blends, or
 * tests depth, or neither. */
v9x_u16 v9x_i9xx_dx9_state_known(const struct v9x_i9xx_dx9_state *state,
                                 v9x_u32 blends, v9x_u32 depthed);
v9x_u16 v9x_i9xx_dx9_sampler_known(
    const struct v9x_i9xx_dx9_sampler *sampler);

/* The packets that go ahead of the state block: how many dwords, and the
 * dwords, or zero with nothing written when they do not fit. */
v9x_u32 v9x_i9xx_dx9_packet_dwords(const struct v9x_i9xx_dx9_state *state);
v9x_u32 v9x_i9xx_dx9_emit_packets(const struct v9x_i9xx_dx9_state *state,
                                  v9x_u32 *stream, v9x_u32 capacity);
/* S5 and S6 of the block `written` dwords long, whose last packet is its
 * S2..S6 load. After the retarget and stencil passes, which require S5 as
 * the builders left it. */
v9x_status v9x_i9xx_dx9_apply_state(const struct v9x_i9xx_dx9_state *state,
                                    v9x_u32 *stream, v9x_u32 written);

/* A plain sampler's SS2, SS3 and SS4 as this sampler has them. The builder
 * pass and the decoder both use it, so they cannot assemble it apart. */
void v9x_i9xx_dx9_sampler_words(const struct v9x_i9xx_dx9_sampler *sampler,
                                const v9x_u32 *plain, v9x_u32 *words);
/* The block's SAMPLER_STATE entries, and a volume's MS4, for the units in
 * the mask, samplers[N] being unit N's. */
v9x_status v9x_i9xx_dx9_apply_samplers(
    const struct v9x_i9xx_dx9_sampler *samplers, v9x_u32 units,
    v9x_u32 *stream, v9x_u32 written);

#endif /* V9X_I9XX_TWO_UNITS */

#endif /* VELOCITY9X_I9XX_DX9_H */
