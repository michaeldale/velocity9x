/*
 * Direct3D render state to the neutral draw description. See d3d_state.h.
 *
 * The numbers below are d3dtypes.h's, restated here rather than taken from
 * the Windows-facing ABI header so this file compiles on the host. The test
 * holds them to d3dtypes.h; the assertions hold r3d.h to them.
 */
#include "d3d_state.h"
#include "velocity9x/r3d_abi.h"

#define V9X_D3D_STATE_CMP_NEVER      1ul
#define V9X_D3D_STATE_CMP_ALWAYS     8ul
#define V9X_D3D_STATE_BLEND_ZERO     1ul
#define V9X_D3D_STATE_BLEND_SRCALPHASAT 11ul
#define V9X_D3D_STATE_FILTER_NEAREST 1ul
#define V9X_D3D_STATE_FILTER_LINEARMIPLINEAR 6ul
#define V9X_D3D_STATE_TADDRESS_WRAP  1ul
#define V9X_D3D_STATE_TADDRESS_BORDER 4ul
#define V9X_D3D_STATE_TBLEND_DECAL   1ul
#define V9X_D3D_STATE_TBLEND_ADD     8ul
#define V9X_D3D_STATE_SHADE_FLAT     1ul
#define V9X_D3D_STATE_SHADE_GOURAUD  2ul

/* The identity is a fact only while these hold. */
typedef char v9x_d3d_state_assert_cmp[
    (V9X_R3D_CMP_NEVER == V9X_D3D_STATE_CMP_NEVER &&
     V9X_R3D_CMP_ALWAYS == V9X_D3D_STATE_CMP_ALWAYS) ? 1 : -1];
typedef char v9x_d3d_state_assert_blend[
    (V9X_R3D_BLEND_ZERO == V9X_D3D_STATE_BLEND_ZERO &&
     V9X_R3D_BLEND_SRCALPHASAT == V9X_D3D_STATE_BLEND_SRCALPHASAT) ? 1 : -1];
typedef char v9x_d3d_state_assert_filter[
    (V9X_R3D_FILTER_NEAREST == V9X_D3D_STATE_FILTER_NEAREST &&
     V9X_R3D_FILTER_LINEARMIPLINEAR == V9X_D3D_STATE_FILTER_LINEARMIPLINEAR)
        ? 1 : -1];
typedef char v9x_d3d_state_assert_address[
    (V9X_R3D_ADDRESS_WRAP == V9X_D3D_STATE_TADDRESS_WRAP &&
     V9X_R3D_ADDRESS_BORDER == V9X_D3D_STATE_TADDRESS_BORDER) ? 1 : -1];
typedef char v9x_d3d_state_assert_texop[
    (V9X_R3D_TEXOP_DECAL == V9X_D3D_STATE_TBLEND_DECAL &&
     V9X_R3D_TEXOP_ADD == V9X_D3D_STATE_TBLEND_ADD) ? 1 : -1];
typedef char v9x_d3d_state_assert_shade[
    (V9X_R3D_SHADE_FLAT == V9X_D3D_STATE_SHADE_FLAT &&
     V9X_R3D_SHADE_GOURAUD == V9X_D3D_STATE_SHADE_GOURAUD) ? 1 : -1];

/* D3DSTENCILOP_KEEP 1 to DECR 8 (d3dtypes.h), which the neutral stencil
 * ops restate one to one. */
typedef char v9x_d3d_state_assert_stencilop[
    (V9X_R3D_STENCILOP_KEEP == 1ul && V9X_R3D_STENCILOP_ZERO == 2ul &&
     V9X_R3D_STENCILOP_REPLACE == 3ul && V9X_R3D_STENCILOP_INCRSAT == 4ul &&
     V9X_R3D_STENCILOP_DECRSAT == 5ul && V9X_R3D_STENCILOP_INVERT == 6ul &&
     V9X_R3D_STENCILOP_INCR == 7ul && V9X_R3D_STENCILOP_DECR == 8ul)
        ? 1 : -1];

/* One axis's address for a texture's address_u or address_v: WRAP to
 * MIRRORONCE as stated, anything else 0, the combined address. */
static v9x_u32 v9x_d3d_state_axis(v9x_u32 address)
{
    return address >= V9X_R3D_ADDRESS_WRAP &&
           address <= V9X_R3D_ADDRESS_MIRRORONCE ? address : 0ul;
}

void v9x_d3d_state_fill(const V9X_D3D_STATE_RAW *raw, V9X_R3D_DRAW *draw)
{
    draw->depth_enable = raw->z_enable;
    draw->depth_write = raw->z_write;
    draw->depth_func = raw->z_func;
    draw->texture.min_filter = raw->texture_min;
    draw->texture.mag_filter = raw->texture_mag;
    draw->texture.op = raw->texture_blend;
    /*
     * A value d3dtypes.h does not define is taken as CLAMP. Half-Life's
     * Direct3D renderer sets TEXTUREADDRESSU/V to 0 for its sky on the
     * Gateway's Mach64 (AddressSeenU/V, 2026-10-01); every engine refused 0
     * and a refused batch is drawn by nobody, so the sky showed old frames.
     * CLAMP is what the same game's OpenGL renderer asks for its sky.
     */
    draw->texture.address =
        raw->texture_address >= V9X_R3D_ADDRESS_WRAP &&
        raw->texture_address <= V9X_R3D_ADDRESS_BORDER
            ? raw->texture_address : V9X_R3D_ADDRESS_CLAMP;
    draw->texture.border = raw->texture_border;
    draw->texture.wrap_u = raw->wrap_u;
    draw->texture.wrap_v = raw->wrap_v;
    draw->texture.wrap_either = raw->texture_wrap;
    draw->blend_enable = raw->alpha_blend_enable;
    draw->src_blend = raw->src_blend;
    draw->dst_blend = raw->dest_blend;
    draw->blend_op = raw->blend_op;
    draw->blend_factor = raw->blend_factor;
    draw->color_write_off = ~raw->color_write & 0xful;
    draw->depth_bias = raw->depth_bias;
    draw->slope_bias = raw->slope_bias;
    draw->texture.lod_bias = raw->texture_lod_bias;
    draw->texture.srgb = 0ul;
    draw->texture.address_u = v9x_d3d_state_axis(raw->texture_address_u);
    draw->texture.address_v = v9x_d3d_state_axis(raw->texture_address_v);
    draw->texture.anisotropy = raw->texture_anisotropy;
    draw->alpha_test_enable = raw->alpha_test_enable;
    draw->alpha_func = raw->alpha_func;
    draw->alpha_ref = raw->alpha_ref;
    draw->shade_mode = raw->shade_mode;
    draw->specular_enable = raw->specular_enable;
    draw->fog_enable = raw->fog_enable;
    draw->fog_color = raw->fog_color;
    draw->color_key_enable = raw->color_key_enable;
    draw->alpha_force = raw->alpha_force;
    draw->texture.alpha_diffuse = raw->texture_alpha_diffuse;

    /*
     * Stencil only where the depth surface has one: a D16 or D24X8 buffer
     * has no byte to test, and an application may set the states anyway.
     * Every field is written either way - `draw` is the core's
     * uninitialised local - and zero with no buffer.
     */
    if (raw->stencil_bits == 0ul) {
        draw->stencil.enable = 0ul;
        draw->stencil.func = 0ul;
        draw->stencil.ref = 0ul;
        draw->stencil.fail = 0ul;
        draw->stencil.zfail = 0ul;
        draw->stencil.pass = 0ul;
        draw->stencil.mask = 0ul;
        draw->stencil.write_mask = 0ul;
        draw->stencil.two_sided = 0ul;
        draw->stencil.ccw_func = 0ul;
        draw->stencil.ccw_fail = 0ul;
        draw->stencil.ccw_zfail = 0ul;
        draw->stencil.ccw_pass = 0ul;
        return;
    }
    draw->stencil.two_sided = raw->stencil_two_sided != 0ul ? 1ul : 0ul;
    draw->stencil.ccw_func = raw->stencil_ccw_func;
    draw->stencil.ccw_fail = raw->stencil_ccw_fail;
    draw->stencil.ccw_zfail = raw->stencil_ccw_zfail;
    draw->stencil.ccw_pass = raw->stencil_ccw_pass;
    draw->stencil.enable = raw->stencil_enable != 0ul ? 1ul : 0ul;
    draw->stencil.func = raw->stencil_func;
    draw->stencil.ref = raw->stencil_ref;
    draw->stencil.fail = raw->stencil_fail;
    draw->stencil.zfail = raw->stencil_zfail;
    draw->stencil.pass = raw->stencil_pass;
    draw->stencil.mask = raw->stencil_mask;
    draw->stencil.write_mask = raw->stencil_write_mask;
}

v9x_u32 v9x_d3d_state_depth_fill(v9x_u32 value, v9x_u32 depth_bits,
                                 v9x_u32 shift)
{
    if (depth_bits < 32ul) {
        value &= (1ul << depth_bits) - 1ul;
    }
    return value >> shift;
}

void v9x_d3d_state_zs_layout(v9x_u32 depth32_bits, v9x_u32 stencil_bits,
                             v9x_u32 depth_shift, v9x_u32 *depth_mask,
                             v9x_u32 *stencil_mask, v9x_u32 *stencil_shift)
{
    v9x_u32 depth = depth32_bits >= 32ul ? 0xfffffffful
                                         : (1ul << depth32_bits) - 1ul;
    v9x_u32 stencil = stencil_bits >= 32ul ? 0xfffffffful
                                           : (1ul << stencil_bits) - 1ul;
    v9x_u32 at = depth_shift == 0ul ? depth32_bits : 0ul;

    *depth_mask = depth << depth_shift;
    *stencil_shift = at;
    *stencil_mask = at >= 32ul ? 0ul : stencil << at;
}

v9x_u32 v9x_d3d_state_depth_widen(v9x_u32 value, v9x_u32 from_bits,
                                  v9x_u32 to_bits)
{
    v9x_u32 gain;

    if (to_bits <= from_bits) {
        return value;
    }
    gain = to_bits - from_bits;
    return (value << gain) | (value >> (from_bits - gain));
}

v9x_u32 v9x_d3d_state_depth_rescale(v9x_u32 value, v9x_u32 from_bits,
                                    v9x_u32 to_bits)
{
    if (to_bits < from_bits) {
        return value >> (from_bits - to_bits);
    }
    return v9x_d3d_state_depth_widen(value, from_bits, to_bits);
}

v9x_u32 v9x_d3d_state_texel_alpha(v9x_u32 texop, v9x_u32 alpha_diffuse,
                                  v9x_u32 has_alpha)
{
    if (has_alpha == 0ul || alpha_diffuse != 0ul ||
        texop == V9X_R3D_TEXOP_DECALALPHA) {
        return V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    }
    return texop == V9X_R3D_TEXOP_MODULATEALPHA ? V9X_R3D_ABI_ALPHAOP_MODULATE
                                                : V9X_R3D_ABI_ALPHAOP_REPLACE;
}

v9x_u32 v9x_d3d_state_blend_pair(v9x_u32 src, v9x_u32 dst, v9x_u32 *src_out,
                                 v9x_u32 *dst_out)
{
    if (src == V9X_R3D_BLEND_BOTHSRCALPHA) {
        src = V9X_R3D_BLEND_SRCALPHA;
        dst = V9X_R3D_BLEND_INVSRCALPHA;
    } else if (src == V9X_R3D_BLEND_BOTHINVSRCALPHA) {
        src = V9X_R3D_BLEND_INVSRCALPHA;
        dst = V9X_R3D_BLEND_SRCALPHA;
    }
    if (src < V9X_R3D_BLEND_ZERO || src > V9X_R3D_BLEND_SRCALPHASAT ||
        dst < V9X_R3D_BLEND_ZERO || dst > V9X_R3D_BLEND_SRCALPHASAT) {
        return 0ul;
    }
    *src_out = src;
    *dst_out = dst;
    return 1ul;
}

v9x_u32 v9x_d3d_state_alpha_tests(v9x_u32 enable, v9x_u32 func)
{
    return enable != 0ul && func >= V9X_R3D_CMP_NEVER &&
           func < V9X_R3D_CMP_ALWAYS ? 1ul : 0ul;
}

v9x_u32 v9x_d3d_state_fog_folds(v9x_u32 fog_enable, v9x_u32 table_active,
                                v9x_u32 fog_per_pixel)
{
    return fog_enable != 0ul && table_active == 0ul &&
           fog_per_pixel == 0ul ? 1ul : 0ul;
}

v9x_u32 v9x_d3d_state_mip_select(v9x_u32 min_filter)
{
    if (min_filter == V9X_R3D_FILTER_MIPNEAREST ||
        min_filter == V9X_R3D_FILTER_MIPLINEAR) {
        return V9X_R3D_ABI_MIP_POINT;
    }
    if (min_filter == V9X_R3D_FILTER_LINEARMIPNEAREST ||
        min_filter == V9X_R3D_FILTER_LINEARMIPLINEAR) {
        return V9X_R3D_ABI_MIP_LINEAR;
    }
    return V9X_R3D_ABI_MIP_NONE;
}

/* An IEEE single's exponent field, and the exponents from which every value is
 * whole (2^23) and below which none but zero is (2^0). */
#define V9X_D3D_STATE_FLOAT_EXPONENT 0x7f800000ul
#define V9X_D3D_STATE_FLOAT_MANTISSA 0x007ffffful
#define V9X_D3D_STATE_FLOAT_BIAS     127ul
#define V9X_D3D_STATE_FLOAT_WHOLE    150ul

typedef union v9x_d3d_state_float {
    float value;
    v9x_u32 bits;
} V9X_D3D_STATE_FLOAT;

/* From the bits throughout: there is no runtime to floor with, and Open
 * Watcom's float compares do not see a NaN. */
float v9x_d3d_state_repeat_base(float a, float b, float c)
{
    V9X_D3D_STATE_FLOAT least;
    V9X_D3D_STATE_FLOAT corner[3];
    v9x_u32 exponent;
    v9x_u32 fraction;
    v9x_u32 index;

    corner[0].value = a;
    corner[1].value = b;
    corner[2].value = c;
    for (index = 0ul; index < 3ul; ++index) {
        if ((corner[index].bits & V9X_D3D_STATE_FLOAT_EXPONENT) ==
            V9X_D3D_STATE_FLOAT_EXPONENT) {
            return 0.0f;
        }
    }
    least = corner[0];
    if (corner[1].value < least.value) {
        least = corner[1];
    }
    if (corner[2].value < least.value) {
        least = corner[2];
    }

    exponent = (least.bits & V9X_D3D_STATE_FLOAT_EXPONENT) >> 23;
    if (exponent >= V9X_D3D_STATE_FLOAT_WHOLE) {
        return least.value;
    }
    if (exponent < V9X_D3D_STATE_FLOAT_BIAS) {
        return least.value < 0.0f ? -1.0f : 0.0f;
    }
    fraction = V9X_D3D_STATE_FLOAT_MANTISSA >>
               (exponent - V9X_D3D_STATE_FLOAT_BIAS);
    if ((least.bits & fraction) == 0ul) {
        return least.value;
    }
    /* Cut toward zero, which below zero is one too high. */
    least.bits &= ~fraction;
    return least.value < 0.0f ? least.value - 1.0f : least.value;
}

v9x_u32 v9x_d3d_state_depth_active(v9x_u32 z_enable, v9x_u32 depth_bound,
                                   v9x_u32 depth_pitch)
{
    if (z_enable == 0ul || depth_bound == 0ul || depth_pitch == 0ul) {
        return 0ul;
    }
    return 1ul;
}

/* d3dtypes.h's D3DTEXTUREOP and D3DTA_* values the two-stage rule reads;
 * a modifier (COMPLEMENT, ALPHAREPLICATE) is any bit above the selector. */
#define V9X_D3D_STATE_TOP_DISABLE    1ul
#define V9X_D3D_STATE_TOP_SELECTARG1 2ul
#define V9X_D3D_STATE_TOP_SELECTARG2 3ul
#define V9X_D3D_STATE_TOP_MODULATE   4ul
#define V9X_D3D_STATE_TOP_MODULATE2X 5ul
#define V9X_D3D_STATE_TOP_ADD        7ul
#define V9X_D3D_STATE_TOP_BLENDTEXTUREALPHA 13ul
#define V9X_D3D_STATE_TA_SELECTMASK  0x0000000ful
#define V9X_D3D_STATE_TA_DIFFUSE     0ul
#define V9X_D3D_STATE_TA_CURRENT     1ul
#define V9X_D3D_STATE_TA_TEXTURE     2ul

/* A stage's colour that hands its input on unchanged; no unit op says
 * that, so it is only ever an answer about the stage. */
#define V9X_D3D_STATE_COLOR_PASS     0xfffffffeul
#define V9X_D3D_STATE_NONE           0xfffffffful

static int v9x_d3d_state_arg_texture(v9x_u32 arg)
{
    return arg == V9X_D3D_STATE_TA_TEXTURE;
}

/* The stage's input: CURRENT, which at stage 0 is the vertex colour, so
 * DIFFUSE is the input there too. A modified argument is neither. */
static int v9x_d3d_state_arg_input(v9x_u32 arg, int stage)
{
    return arg == V9X_D3D_STATE_TA_CURRENT ||
           (stage == 0 && arg == V9X_D3D_STATE_TA_DIFFUSE);
}

/* The texel with the input, either way round. */
static int v9x_d3d_state_args_texture_input(v9x_u32 arg1, v9x_u32 arg2,
                                            int stage)
{
    return (v9x_d3d_state_arg_texture(arg1) &&
            v9x_d3d_state_arg_input(arg2, stage)) ||
           (v9x_d3d_state_arg_input(arg1, stage) &&
            v9x_d3d_state_arg_texture(arg2));
}

/* A stage's colour as a unit's colour op, COLOR_PASS, or NONE;
 * MODULATE2X only where the engine draws it. */
static v9x_u32 v9x_d3d_state_stage_color(const V9X_D3D_STATE_STAGE *stage,
                                         int index, int modulate2x)
{
    v9x_u32 arg1 = stage->color_arg1;
    v9x_u32 arg2 = stage->color_arg2;
    v9x_u32 selected;

    switch (stage->color_op) {
    case V9X_D3D_STATE_TOP_SELECTARG1:
    case V9X_D3D_STATE_TOP_SELECTARG2:
        selected = stage->color_op == V9X_D3D_STATE_TOP_SELECTARG1 ? arg1
                                                                    : arg2;
        if (v9x_d3d_state_arg_texture(selected)) {
            return V9X_R3D_ABI_COLOROP_REPLACE;
        }
        return v9x_d3d_state_arg_input(selected, index)
            ? V9X_D3D_STATE_COLOR_PASS : V9X_D3D_STATE_NONE;
    case V9X_D3D_STATE_TOP_MODULATE:
        return v9x_d3d_state_args_texture_input(arg1, arg2, index)
            ? V9X_R3D_ABI_COLOROP_MODULATE : V9X_D3D_STATE_NONE;
    case V9X_D3D_STATE_TOP_MODULATE2X:
        return modulate2x &&
               v9x_d3d_state_args_texture_input(arg1, arg2, index)
            ? V9X_R3D_COLOROP_MODULATE2X : V9X_D3D_STATE_NONE;
    case V9X_D3D_STATE_TOP_ADD:
        return v9x_d3d_state_args_texture_input(arg1, arg2, index)
            ? V9X_R3D_COLOROP_ADD : V9X_D3D_STATE_NONE;
    case V9X_D3D_STATE_TOP_BLENDTEXTUREALPHA:
        /* Arg1 At + Arg2 (1 - At): the unit's DECALALPHA only with the
         * texel as Arg1. */
        return v9x_d3d_state_arg_texture(arg1) &&
               v9x_d3d_state_arg_input(arg2, index)
            ? V9X_R3D_ABI_COLOROP_DECALALPHA : V9X_D3D_STATE_NONE;
    default:
        return V9X_D3D_STATE_NONE;
    }
}

/* A stage's alpha as a unit's alpha op, or NONE. DISABLE under an enabled
 * colour is taken as the input passed on. */
static v9x_u32 v9x_d3d_state_stage_alpha(const V9X_D3D_STATE_STAGE *stage,
                                         int index)
{
    v9x_u32 selected;

    switch (stage->alpha_op) {
    case V9X_D3D_STATE_TOP_DISABLE:
        return V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    case V9X_D3D_STATE_TOP_SELECTARG1:
    case V9X_D3D_STATE_TOP_SELECTARG2:
        selected = stage->alpha_op == V9X_D3D_STATE_TOP_SELECTARG1
            ? stage->alpha_arg1 : stage->alpha_arg2;
        if (v9x_d3d_state_arg_texture(selected)) {
            return V9X_R3D_ABI_ALPHAOP_REPLACE;
        }
        return v9x_d3d_state_arg_input(selected, index)
            ? V9X_R3D_ABI_ALPHAOP_FRAGMENT : V9X_D3D_STATE_NONE;
    case V9X_D3D_STATE_TOP_MODULATE:
        return v9x_d3d_state_args_texture_input(stage->alpha_arg1,
                                                stage->alpha_arg2, index)
            ? V9X_R3D_ABI_ALPHAOP_MODULATE : V9X_D3D_STATE_NONE;
    default:
        return V9X_D3D_STATE_NONE;
    }
}

int v9x_d3d_state_stage0_modulate2x(const V9X_D3D_STATE_STAGE *stage0)
{
    return stage0->color_op == V9X_D3D_STATE_TOP_MODULATE2X &&
           v9x_d3d_state_args_texture_input(stage0->color_arg1,
                                            stage0->color_arg2, 0);
}

int v9x_d3d_state_stage0_color_input(const V9X_D3D_STATE_STAGE *stage0,
                                     v9x_u32 *alpha_op)
{
    int colour_input;

    /* The colour: the vertex's, selected as it is. */
    if (stage0->color_op == V9X_D3D_STATE_TOP_SELECTARG1) {
        colour_input = v9x_d3d_state_arg_input(stage0->color_arg1, 0);
    } else if (stage0->color_op == V9X_D3D_STATE_TOP_SELECTARG2) {
        colour_input = v9x_d3d_state_arg_input(stage0->color_arg2, 0);
    } else {
        colour_input = 0;
    }
    if (!colour_input) {
        return 0;
    }

    /* The alpha: the texture's, or the texture's times the vertex's. */
    if ((stage0->alpha_op == V9X_D3D_STATE_TOP_SELECTARG1 &&
         v9x_d3d_state_arg_texture(stage0->alpha_arg1)) ||
        (stage0->alpha_op == V9X_D3D_STATE_TOP_SELECTARG2 &&
         v9x_d3d_state_arg_texture(stage0->alpha_arg2))) {
        *alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
        return 1;
    }
    if (stage0->alpha_op == V9X_D3D_STATE_TOP_MODULATE &&
        v9x_d3d_state_args_texture_input(stage0->alpha_arg1,
                                         stage0->alpha_arg2, 0)) {
        *alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
        return 1;
    }
    return 0;
}

v9x_u32 v9x_d3d_state_stages(const V9X_D3D_STATE_STAGE *stage0,
                             const V9X_D3D_STATE_STAGE *stage1,
                             V9X_R3D_TEXTURE *unit0, V9X_R3D_TEXTURE *unit1,
                             int modulate2x)
{
    v9x_u32 color0;
    v9x_u32 alpha0;
    v9x_u32 color1;
    v9x_u32 alpha1;

    /* A disabled stage ends the cascade there. */
    if (stage0->color_op == V9X_D3D_STATE_TOP_DISABLE ||
        stage1->color_op == V9X_D3D_STATE_TOP_DISABLE) {
        return V9X_D3D_STAGES_ONE;
    }
    color1 = v9x_d3d_state_stage_color(stage1, 1, modulate2x);
    alpha1 = v9x_d3d_state_stage_alpha(stage1, 1);
    if (color1 == V9X_D3D_STATE_COLOR_PASS &&
        alpha1 == V9X_R3D_ABI_ALPHAOP_FRAGMENT) {
        return V9X_D3D_STAGES_ONE;
    }
    /* A passed colour under a changed alpha has no unit op; nor does a
     * stage 0 that samples nothing under a stage 1 that does - the
     * hardware runs unit 1 only behind unit 0. */
    color0 = v9x_d3d_state_stage_color(stage0, 0, modulate2x);
    alpha0 = v9x_d3d_state_stage_alpha(stage0, 0);
    if (color1 == V9X_D3D_STATE_NONE || color1 == V9X_D3D_STATE_COLOR_PASS ||
        alpha1 == V9X_D3D_STATE_NONE || color0 == V9X_D3D_STATE_NONE ||
        color0 == V9X_D3D_STATE_COLOR_PASS || alpha0 == V9X_D3D_STATE_NONE) {
        return V9X_D3D_STAGES_REFUSE;
    }
    unit0->color_op = color0;
    unit0->alpha_op = alpha0;
    unit1->color_op = color1;
    unit1->alpha_op = alpha1;
    return V9X_D3D_STAGES_TWO;
}

v9x_u32 v9x_d3d_state_stage2_fold(V9X_D3D_STATE_STAGE *stage0,
                                  const V9X_D3D_STATE_STAGE *stage1,
                                  const V9X_D3D_STATE_STAGE *stage2)
{
    v9x_u32 a1 = stage2->color_arg1;
    v9x_u32 a2 = stage2->color_arg2;
    int alpha_passed;
    int texel_selected;

    /* Stage 2: the input times the vertex colour, exactly. */
    if (stage2->color_op != V9X_D3D_STATE_TOP_MODULATE ||
        !((a1 == V9X_D3D_STATE_TA_CURRENT && a2 == V9X_D3D_STATE_TA_DIFFUSE) ||
          (a1 == V9X_D3D_STATE_TA_DIFFUSE && a2 == V9X_D3D_STATE_TA_CURRENT))) {
        return 0ul;
    }

    /* Its alpha handed on unchanged: disabled under an enabled colour, as
     * v9x_d3d_state_stage_alpha takes it, or CURRENT selected. */
    alpha_passed =
        stage2->alpha_op == V9X_D3D_STATE_TOP_DISABLE ||
        (stage2->alpha_op == V9X_D3D_STATE_TOP_SELECTARG1 &&
         stage2->alpha_arg1 == V9X_D3D_STATE_TA_CURRENT) ||
        (stage2->alpha_op == V9X_D3D_STATE_TOP_SELECTARG2 &&
         stage2->alpha_arg2 == V9X_D3D_STATE_TA_CURRENT);
    if (!alpha_passed) {
        return 0ul;
    }

    /* Stage 1 a product, and stage 0 the bare texel: only then does the
     * vertex colour commute down to stage 0. A stage 0 that already
     * multiplies by it would need d squared. */
    if (stage1->color_op != V9X_D3D_STATE_TOP_MODULATE ||
        !v9x_d3d_state_args_texture_input(stage1->color_arg1,
                                          stage1->color_arg2, 1)) {
        return 0ul;
    }
    texel_selected =
        (stage0->color_op == V9X_D3D_STATE_TOP_SELECTARG1 &&
         v9x_d3d_state_arg_texture(stage0->color_arg1)) ||
        (stage0->color_op == V9X_D3D_STATE_TOP_SELECTARG2 &&
         v9x_d3d_state_arg_texture(stage0->color_arg2));
    if (!texel_selected) {
        return 0ul;
    }

    stage0->color_op = V9X_D3D_STATE_TOP_MODULATE;
    stage0->color_arg1 = V9X_D3D_STATE_TA_TEXTURE;
    stage0->color_arg2 = V9X_D3D_STATE_TA_DIFFUSE;
    return 1ul;
}

/* A flag as bit `shift`, a field cut to `mask` at `shift`. */
static v9x_u32 v9x_d3d_state_bit(v9x_u32 value, unsigned int shift)
{
    return (value != 0ul ? 1ul : 0ul) << shift;
}

static v9x_u32 v9x_d3d_state_field(v9x_u32 value, v9x_u32 mask,
                                   unsigned int shift)
{
    return (value & mask) << shift;
}

v9x_u32 v9x_d3d_state_census_key(const V9X_R3D_DRAW *draw)
{
    v9x_u32 key = 0ul;

    if (draw->texture.object != 0) {
        key |= v9x_d3d_state_field(draw->texture.op, 0xful, 0) |
               v9x_d3d_state_bit(1ul, 4);
    }
    key |= v9x_d3d_state_bit(draw->texture.alpha_diffuse, 5) |
           v9x_d3d_state_bit(draw->blend_enable, 6) |
           v9x_d3d_state_field(draw->src_blend, 0xful, 7) |
           v9x_d3d_state_field(draw->dst_blend, 0xful, 11) |
           v9x_d3d_state_bit(draw->fog_enable, 15) |
           v9x_d3d_state_bit(draw->specular_enable, 16) |
           v9x_d3d_state_bit(draw->shade_mode == V9X_R3D_SHADE_FLAT, 17) |
           v9x_d3d_state_bit(draw->alpha_test_enable, 18) |
           v9x_d3d_state_bit(draw->color_key_enable, 19) |
           v9x_d3d_state_bit(draw->depth_enable, 20) |
           v9x_d3d_state_bit(draw->depth_write, 21) |
           v9x_d3d_state_field(draw->texture.address, 0x7ul, 22) |
           v9x_d3d_state_field(draw->texture.min_filter, 0x7ul, 25) |
           v9x_d3d_state_field(draw->texture.mag_filter, 0x3ul, 28) |
           v9x_d3d_state_bit(draw->texture1.object != 0, 31);
    return key;
}

int v9x_d3d_state_stage0_alpha_lost(const V9X_D3D_STATE_STAGE *stage0)
{
    v9x_u32 alpha = v9x_d3d_state_stage_alpha(stage0, 0);

    switch (v9x_d3d_state_stage_color(stage0, 0, 1)) {
    case V9X_R3D_ABI_COLOROP_REPLACE:
        return alpha != V9X_R3D_ABI_ALPHAOP_REPLACE;
    case V9X_R3D_ABI_COLOROP_MODULATE:
    case V9X_R3D_COLOROP_MODULATE2X:
        return alpha == V9X_D3D_STATE_NONE;
    case V9X_R3D_ABI_COLOROP_DECALALPHA:
        return alpha != V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    default:
        return 0;
    }
}

v9x_u32 v9x_d3d_state_stage0_alpha_diffuse(const V9X_D3D_STATE_STAGE *stage0)
{
    int textured;
    int vertex_alpha;

    /* The colour the DX5 blend would draw with the texel's alpha:
     * MODULATE of the texture with the input, or the texture selected. */
    switch (stage0->color_op) {
    case V9X_D3D_STATE_TOP_MODULATE:
        textured = v9x_d3d_state_args_texture_input(stage0->color_arg1,
                                                    stage0->color_arg2, 0);
        break;
    case V9X_D3D_STATE_TOP_SELECTARG1:
        textured = v9x_d3d_state_arg_texture(stage0->color_arg1);
        break;
    case V9X_D3D_STATE_TOP_SELECTARG2:
        textured = v9x_d3d_state_arg_texture(stage0->color_arg2);
        break;
    default:
        textured = 0;
        break;
    }
    if (!textured) {
        return 0ul;
    }

    switch (stage0->alpha_op) {
    case V9X_D3D_STATE_TOP_SELECTARG1:
        vertex_alpha = v9x_d3d_state_arg_input(stage0->alpha_arg1, 0);
        break;
    case V9X_D3D_STATE_TOP_SELECTARG2:
        vertex_alpha = v9x_d3d_state_arg_input(stage0->alpha_arg2, 0);
        break;
    default:
        vertex_alpha = 0;
        break;
    }
    return vertex_alpha ? 1ul : 0ul;
}
