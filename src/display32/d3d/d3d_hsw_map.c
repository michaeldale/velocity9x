/*
 * The Haswell engine's render-interface refusals. See d3d_hsw_map.h.
 */
#include "d3d_hsw_map.h"

v9x_u32 v9x_d3d_hsw_explicit_refusal(const V9X_R3D_DRAW *draw)
{
    /* The sampler reads surfaces in video memory; CPU levels have none, and
     * mapping them as untextured is the wrong picture, not a degraded one. */
    if (draw->texture.levels != 0 || draw->texture1.levels != 0) {
        return V9X_D3D_HSW_REFUSE_CPU_TEXTURE;
    }
    return 0ul;
}

/* The ABI's mask bits (r3d_abi.h V9X_R3D_ABI_WRITE_*). */
#define V9X_D3D_HSW_MASK_RED   1ul
#define V9X_D3D_HSW_MASK_GREEN 2ul
#define V9X_D3D_HSW_MASK_BLUE  4ul
/* BLEND_STATE DW1 27:24 (Vol 2d) as the nibble v9x_hsw_blend takes:
 * A 3, R 2, G 1, B 0. */
#define V9X_D3D_HSW_DISABLE_RED   4u
#define V9X_D3D_HSW_DISABLE_GREEN 2u
#define V9X_D3D_HSW_DISABLE_BLUE  1u

int v9x_d3d_hsw_unplaced_out_of_memory(v9x_u32 place_reason, int rgb)
{
    return place_reason == V9X_D3D_HSW_PLACE_ALLOC && !rgb;
}

v9x_u32 v9x_d3d_hsw_surface_room(v9x_u32 width, v9x_u32 height,
                                 v9x_u32 bits, int extra)
{
    v9x_u32 pitch;
    v9x_u32 bytes;

    if (bits == 0ul) {
        bits = 128ul;
    }
    pitch = (width * ((bits + 7ul) / 8ul) + 511ul) & ~511ul;
    bytes = pitch * ((height + 31ul) & ~31ul);
    return extra ? bytes + bytes / 2ul : bytes;
}

v9x_u8 v9x_d3d_hsw_write_disable(v9x_u32 write_mask)
{
    v9x_u8 disable = 0u;

    if ((write_mask & V9X_D3D_HSW_MASK_RED) == 0ul) {
        disable |= V9X_D3D_HSW_DISABLE_RED;
    }
    if ((write_mask & V9X_D3D_HSW_MASK_GREEN) == 0ul) {
        disable |= V9X_D3D_HSW_DISABLE_GREEN;
    }
    if ((write_mask & V9X_D3D_HSW_MASK_BLUE) == 0ul) {
        disable |= V9X_D3D_HSW_DISABLE_BLUE;
    }
    return disable;
}

#define V9X_D3D_HSW_DISABLE_ALPHA 8u

/* Vol 2a 3D_Color_Buffer_Blend_Factor. */
#define V9X_D3D_HSW_BF_ONE             0x01u
#define V9X_D3D_HSW_BF_SRC_COLOR       0x02u
#define V9X_D3D_HSW_BF_SRC_ALPHA       0x03u
#define V9X_D3D_HSW_BF_DST_ALPHA       0x04u
#define V9X_D3D_HSW_BF_DST_COLOR       0x05u
#define V9X_D3D_HSW_BF_SRC_ALPHA_SAT   0x06u
#define V9X_D3D_HSW_BF_CONST_COLOR     0x07u
#define V9X_D3D_HSW_BF_ZERO            0x11u
#define V9X_D3D_HSW_BF_INV_SRC_COLOR   0x12u
#define V9X_D3D_HSW_BF_INV_SRC_ALPHA   0x13u
#define V9X_D3D_HSW_BF_INV_DST_ALPHA   0x14u
#define V9X_D3D_HSW_BF_INV_DST_COLOR   0x15u
#define V9X_D3D_HSW_BF_INV_CONST_COLOR 0x17u

/* Vol 2a 3D_Color_Buffer_Blend_Function: ADD 0, SUBTRACT 1,
 * REVERSE_SUBTRACT 2, MIN 3, MAX 4. */
#define V9X_D3D_HSW_BLENDFN_MIN 3u
#define V9X_D3D_HSW_BLENDFN_MAX 4u

/* D3DRS_COLORWRITEENABLE's channels (d3d9types.h). */
#define V9X_D3D_HSW_CWE_RED   1ul
#define V9X_D3D_HSW_CWE_GREEN 2ul
#define V9X_D3D_HSW_CWE_BLUE  4ul
#define V9X_D3D_HSW_CWE_ALPHA 8ul

/*
 * Direct3D's blend factors (V9X_R3D_BLEND_*) as Gen's; 0 for one this
 * engine does not take. On an A8R8G8B8 target (target_alpha, framebuffer
 * alpha) DESTALPHA and INVDESTALPHA read the target's alpha. Elsewhere
 * they are ONE and ZERO: no other target keeps alpha for Direct3D (565
 * has none, XRGB8888's is written off, X1R5G5B5's X bit is the shader's
 * last alpha), and 1 is what Direct3D gives such a target, as on the
 * Oland (slice 5f1).
 */
static v9x_u8 v9x_d3d_hsw_factor(v9x_u32 factor, v9x_u32 target_alpha)
{
    switch (factor) {
    case V9X_R3D_BLEND_INVDESTALPHA:
        return target_alpha != 0ul ? V9X_D3D_HSW_BF_INV_DST_ALPHA
                                   : V9X_D3D_HSW_BF_ZERO;
    case V9X_R3D_BLEND_DESTALPHA:
        return target_alpha != 0ul ? V9X_D3D_HSW_BF_DST_ALPHA
                                   : V9X_D3D_HSW_BF_ONE;
    case V9X_R3D_BLEND_ZERO:
        return V9X_D3D_HSW_BF_ZERO;
    case V9X_R3D_BLEND_ONE:
        return V9X_D3D_HSW_BF_ONE;
    case V9X_R3D_BLEND_SRCCOLOR:
        return V9X_D3D_HSW_BF_SRC_COLOR;
    case V9X_R3D_BLEND_INVSRCCOLOR:
        return V9X_D3D_HSW_BF_INV_SRC_COLOR;
    case V9X_R3D_BLEND_SRCALPHA:
        return V9X_D3D_HSW_BF_SRC_ALPHA;
    case V9X_R3D_BLEND_INVSRCALPHA:
        return V9X_D3D_HSW_BF_INV_SRC_ALPHA;
    case V9X_R3D_BLEND_DESTCOLOR:
        return V9X_D3D_HSW_BF_DST_COLOR;
    case V9X_R3D_BLEND_INVDESTCOLOR:
        return V9X_D3D_HSW_BF_INV_DST_COLOR;
    case V9X_R3D_BLEND_SRCALPHASAT:
        return V9X_D3D_HSW_BF_SRC_ALPHA_SAT;
    case V9X_R3D_BLEND_BLENDFACTOR:
        return V9X_D3D_HSW_BF_CONST_COLOR;
    case V9X_R3D_BLEND_INVBLENDFACTOR:
        return V9X_D3D_HSW_BF_INV_CONST_COLOR;
    default:
        return 0u;
    }
}

/* A float's bits, and a float from its bits, as Direct3D states a float
 * render state and Gen's state takes one. */
static v9x_u32 v9x_d3d_hsw_float_bits(float value)
{
    union {
        float f;
        v9x_u32 u;
    } converted;

    converted.f = value;
    return converted.u;
}

static float v9x_d3d_hsw_bits_float(v9x_u32 bits)
{
    union {
        float f;
        v9x_u32 u;
    } converted;

    converted.u = bits;
    return converted.f;
}

/* Float to a whole number by the FPU's own store: the HAL links with no
 * runtime, and a cast would pull in Watcom's __CHP helper (as
 * d3d_vi_map.c's). */
#ifdef __WATCOMC__
static long v9x_d3d_hsw_to_long(float value);
#pragma aux v9x_d3d_hsw_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long v9x_d3d_hsw_to_long(float value)
{
    return (long)value;
}
#endif

/* A channel of D3DRS_BLENDFACTOR's D3DCOLOR as the float COLOR_CALC_STATE
 * holds, as its bits: n / 255, exact for 0 and 255. Through long, which
 * converts by fild; an unsigned conversion would want a helper. */
static v9x_u32 v9x_d3d_hsw_unit_bits(v9x_u32 channel)
{
    return v9x_d3d_hsw_float_bits((float)(long)channel / 255.0f);
}

/* 3DSTATE_SF DW4's constant counts steps of the depth format, 2^-16 for
 * D16_UNORM and 2^-24 for D24_UNORM_X8; Direct3D's DEPTHBIAS is in depth
 * itself, so it is scaled by the steps, as the Oland's is (slice 5f2).
 * Mesa's i965 writes GL's units times 2 there, GL's r being two steps. */
#define V9X_D3D_HSW_Z16_STEPS 65536.0f
#define V9X_D3D_HSW_Z24_STEPS 16777216.0f

int v9x_d3d_hsw_depth_offset(v9x_u32 depth_bias, v9x_u32 slope_bias,
                             v9x_u32 cell_bytes, v9x_u32 *constant,
                             v9x_u32 *scale)
{
    float steps = cell_bytes == 4ul ? V9X_D3D_HSW_Z24_STEPS
                                    : V9X_D3D_HSW_Z16_STEPS;

    *constant = 0ul;
    *scale = 0ul;
    if (depth_bias == 0ul && slope_bias == 0ul) {
        return 0;
    }
    *constant = v9x_d3d_hsw_float_bits(v9x_d3d_hsw_bits_float(depth_bias) *
                                       steps);
    /* The scale multiplies the largest depth slope, as Direct3D's
     * SLOPESCALEDEPTHBIAS does; Mesa writes GL's factor unchanged. */
    *scale = slope_bias;
    return 1;
}

/* SAMPLER_STATE DW3 (Vol 2d): TCX Address Control Mode 8:6, TCY 5:3, TCZ
 * 2:0, TEXCOORDMODE WRAP 0, MIRROR 1, CLAMP 2, CLAMP_BORDER 4,
 * MIRROR_ONCE 5; Maximum Anisotropy 21:19, ANISORATIO_2 0 to ANISORATIO_16
 * 7 in steps of 2 (genxml gen75.xml and Mesa's GEN7 sampler, from memory,
 * not read in the PRM here). */
#define V9X_D3D_HSW_TCX_SHIFT        6u
#define V9X_D3D_HSW_TCY_SHIFT        3u
#define V9X_D3D_HSW_TC_MODE_WRAP     0ul
#define V9X_D3D_HSW_TC_MODE_MIRROR   1ul
#define V9X_D3D_HSW_TC_MODE_CLAMP    2ul
#define V9X_D3D_HSW_TC_MODE_BORDER   4ul
#define V9X_D3D_HSW_TC_MODE_MIRROR1  5ul
#define V9X_D3D_HSW_ANISO_SHIFT      19u
#define V9X_D3D_HSW_ANISO_RATIO_MAX  16ul

/* One axis's D3DTADDRESS (V9X_R3D_ADDRESS_*) as a TEXCOORDMODE; 0 for
 * one this engine does not take, with *mode untouched. */
static int v9x_d3d_hsw_tc_mode(v9x_u32 address, v9x_u32 *mode)
{
    switch (address) {
    case V9X_R3D_ADDRESS_WRAP:
        *mode = V9X_D3D_HSW_TC_MODE_WRAP;
        return 1;
    case V9X_R3D_ADDRESS_MIRROR:
        *mode = V9X_D3D_HSW_TC_MODE_MIRROR;
        return 1;
    case V9X_R3D_ADDRESS_CLAMP:
        *mode = V9X_D3D_HSW_TC_MODE_CLAMP;
        return 1;
    case V9X_R3D_ADDRESS_BORDER:
        *mode = V9X_D3D_HSW_TC_MODE_BORDER;
        return 1;
    case V9X_R3D_ADDRESS_MIRRORONCE:
        *mode = V9X_D3D_HSW_TC_MODE_MIRROR1;
        return 1;
    default:
        return 0;
    }
}

int v9x_d3d_hsw_sampler_dw3(const V9X_R3D_TEXTURE *texture, v9x_u32 *dw3)
{
    v9x_u32 u;
    v9x_u32 v;
    v9x_u32 w;
    v9x_u32 ratio = texture->anisotropy;

    /* Each axis its own state where stated (slice 5f3's address_u and
     * address_v), else the combined one; the third axis the combined. */
    if (!v9x_d3d_hsw_tc_mode(texture->address_u != 0ul ? texture->address_u
                                                        : texture->address,
                             &u) ||
        !v9x_d3d_hsw_tc_mode(texture->address_v != 0ul ? texture->address_v
                                                        : texture->address,
                             &v) ||
        !v9x_d3d_hsw_tc_mode(texture->address, &w)) {
        return 0;
    }
    *dw3 = (u << V9X_D3D_HSW_TCX_SHIFT) | (v << V9X_D3D_HSW_TCY_SHIFT) | w;
    if (ratio >= 2ul) {
        if (ratio > V9X_D3D_HSW_ANISO_RATIO_MAX) {
            ratio = V9X_D3D_HSW_ANISO_RATIO_MAX;
        }
        /* 2:1 is 0, each two more one more: an odd ratio rounds down. */
        *dw3 |= (ratio / 2ul - 1ul) << V9X_D3D_HSW_ANISO_SHIFT;
    }
    return 1;
}

void v9x_d3d_hsw_border_floats(v9x_u32 colour, v9x_u32 out[4])
{
    out[0] = v9x_d3d_hsw_unit_bits((colour >> 16) & 0xfful);
    out[1] = v9x_d3d_hsw_unit_bits((colour >> 8) & 0xfful);
    out[2] = v9x_d3d_hsw_unit_bits(colour & 0xfful);
    out[3] = v9x_d3d_hsw_unit_bits((colour >> 24) & 0xfful);
}

/* Direct3D's comparisons 1-8 as 3D_Compare_Function: NEVER to GEQUAL
 * keep their numbers, ALWAYS is 0; 8 for one past the list. */
static v9x_u8 v9x_d3d_hsw_stencil_compare(v9x_u32 func)
{
    if (func == V9X_R3D_CMP_ALWAYS) {
        return 0u;
    }
    if (func < V9X_R3D_CMP_NEVER || func > V9X_R3D_CMP_ALWAYS) {
        return 8u;
    }
    return (v9x_u8)func;
}

/* D3DSTENCILOP 1-8 as 3D_Stencil_Operation: KEEP 0, ZERO 1, REPLACE 2,
 * INCRSAT 3, DECRSAT 4 in order, then Direct3D's INVERT 6 is Gen's 7 and
 * its wrapping INCR 7 and DECR 8 Gen's 5 and 6. 8 for one past the list. */
static v9x_u8 v9x_d3d_hsw_stencil_op(v9x_u32 op)
{
    switch (op) {
    case V9X_R3D_STENCILOP_KEEP:
    case V9X_R3D_STENCILOP_ZERO:
    case V9X_R3D_STENCILOP_REPLACE:
    case V9X_R3D_STENCILOP_INCRSAT:
    case V9X_R3D_STENCILOP_DECRSAT:
        return (v9x_u8)(op - V9X_R3D_STENCILOP_KEEP);
    case V9X_R3D_STENCILOP_INVERT:
        return 7u;
    case V9X_R3D_STENCILOP_INCR:
        return 5u;
    case V9X_R3D_STENCILOP_DECR:
        return 6u;
    default:
        return 8u;
    }
}

int v9x_d3d_hsw_stencil(const V9X_R3D_STENCIL *in, int front_ccw,
                        struct v9x_hsw_stencil *out, v9x_u8 *ref)
{
    v9x_u8 f[4];
    v9x_u8 b[4];
    v9x_u32 n;

    out->enable = 0u;
    out->two_sided = 0u;
    out->function = 0u;
    out->fail = 0u;
    out->depth_fail = 0u;
    out->pass = 0u;
    out->back_function = 0u;
    out->back_fail = 0u;
    out->back_depth_fail = 0u;
    out->back_pass = 0u;
    out->test_mask = 0u;
    out->write_mask = 0u;
    *ref = 0u;
    if (in->enable == 0ul) {
        return 1;
    }
    f[0] = v9x_d3d_hsw_stencil_compare(in->func);
    f[1] = v9x_d3d_hsw_stencil_op(in->fail);
    f[2] = v9x_d3d_hsw_stencil_op(in->zfail);
    f[3] = v9x_d3d_hsw_stencil_op(in->pass);
    b[0] = f[0];
    b[1] = f[1];
    b[2] = f[2];
    b[3] = f[3];
    if (in->two_sided != 0ul) {
        b[0] = v9x_d3d_hsw_stencil_compare(in->ccw_func);
        b[1] = v9x_d3d_hsw_stencil_op(in->ccw_fail);
        b[2] = v9x_d3d_hsw_stencil_op(in->ccw_zfail);
        b[3] = v9x_d3d_hsw_stencil_op(in->ccw_pass);
    }
    for (n = 0ul; n < 4ul; ++n) {
        if (f[n] > 7u || b[n] > 7u) {
            return 0;
        }
    }
    /* The hardware's front face is clockwise unless SF was told CCW (a
     * draw culling clockwise); Direct3D's clockwise ops go to whichever
     * face that is, its CCW ones to the other. */
    if (front_ccw && in->two_sided != 0ul) {
        for (n = 0ul; n < 4ul; ++n) {
            v9x_u8 t = f[n];

            f[n] = b[n];
            b[n] = t;
        }
    }
    out->enable = 1u;
    out->two_sided = in->two_sided != 0ul ? 1u : 0u;
    out->function = f[0];
    out->fail = f[1];
    out->depth_fail = f[2];
    out->pass = f[3];
    out->back_function = b[0];
    out->back_fail = b[1];
    out->back_depth_fail = b[2];
    out->back_pass = b[3];
    out->test_mask = (v9x_u8)(in->mask & 0xfful);
    out->write_mask = (v9x_u8)(in->write_mask & 0xfful);
    *ref = (v9x_u8)(in->ref & 0xfful);
    return 1;
}

/* SAMPLER_STATE DW0 13:1, Texture LOD Bias, S4.8 (Vol 2d): -16 to just
 * under 16. A NaN fails both comparisons and is no bias. */
#define V9X_D3D_HSW_LOD_BIAS_MIN (-16.0f)
#define V9X_D3D_HSW_LOD_BIAS_MAX (4095.0f / 256.0f)
#define V9X_D3D_HSW_LOD_BIAS_ONE 256.0f
#define V9X_D3D_HSW_LOD_BIAS_MASK 0x1fffu

v9x_u16 v9x_d3d_hsw_lod_bias(v9x_u32 bits)
{
    float bias = v9x_d3d_hsw_bits_float(bits);
    long fixed;

    if (!(bias >= V9X_D3D_HSW_LOD_BIAS_MIN)) {
        bias = bias < 0.0f ? V9X_D3D_HSW_LOD_BIAS_MIN : 0.0f;
    }
    if (bias > V9X_D3D_HSW_LOD_BIAS_MAX) {
        bias = V9X_D3D_HSW_LOD_BIAS_MAX;
    }
    fixed = v9x_d3d_hsw_to_long(bias * V9X_D3D_HSW_LOD_BIAS_ONE);
    return (v9x_u16)((v9x_u32)fixed & V9X_D3D_HSW_LOD_BIAS_MASK);
}

int v9x_d3d_hsw_blend(const V9X_R3D_DRAW *draw, struct v9x_hsw_blend *blend,
                      v9x_u32 constant[4])
{
    v9x_u32 src = draw->src_blend;
    v9x_u32 dst = draw->dst_blend;
    v9x_u32 op = draw->blend_op;
    v9x_u32 off = draw->color_write_off;

    constant[0] = v9x_d3d_hsw_unit_bits((draw->blend_factor >> 16) & 0xfful);
    constant[1] = v9x_d3d_hsw_unit_bits((draw->blend_factor >> 8) & 0xfful);
    constant[2] = v9x_d3d_hsw_unit_bits(draw->blend_factor & 0xfful);
    constant[3] = v9x_d3d_hsw_unit_bits((draw->blend_factor >> 24) & 0xfful);

    /* COLORWRITEENABLE's channels left alone, into the nibble beside what
     * the target and an explicit draw's mask already turned off. */
    if ((off & V9X_D3D_HSW_CWE_RED) != 0ul) {
        blend->write_disable |= V9X_D3D_HSW_DISABLE_RED;
    }
    if ((off & V9X_D3D_HSW_CWE_GREEN) != 0ul) {
        blend->write_disable |= V9X_D3D_HSW_DISABLE_GREEN;
    }
    if ((off & V9X_D3D_HSW_CWE_BLUE) != 0ul) {
        blend->write_disable |= V9X_D3D_HSW_DISABLE_BLUE;
    }
    if ((off & V9X_D3D_HSW_CWE_ALPHA) != 0ul) {
        blend->write_disable |= V9X_D3D_HSW_DISABLE_ALPHA;
    }

    if (draw->blend_enable == 0ul) {
        return 1;
    }

    /* BOTH* as a source states both factors; the destination is unread. */
    if (src == V9X_R3D_BLEND_BOTHSRCALPHA) {
        src = V9X_R3D_BLEND_SRCALPHA;
        dst = V9X_R3D_BLEND_INVSRCALPHA;
    } else if (src == V9X_R3D_BLEND_BOTHINVSRCALPHA) {
        src = V9X_R3D_BLEND_INVSRCALPHA;
        dst = V9X_R3D_BLEND_SRCALPHA;
    }
    if (op == 0ul) {
        op = V9X_R3D_BLENDOP_ADD;
    }
    if (op > V9X_R3D_BLENDOP_MAX) {
        return 0;
    }
    blend->src_factor = v9x_d3d_hsw_factor(src, draw->target_alpha);
    blend->dst_factor = v9x_d3d_hsw_factor(dst, draw->target_alpha);
    if (blend->src_factor == 0u || blend->dst_factor == 0u) {
        return 0;
    }
    /* D3DBLENDOP 1-5 are Gen's functions 0-4 in the same order. Direct3D
     * takes MIN and MAX of the colours unscaled; the factors are set to ONE
     * for them, as Mesa's i965 does for GL's, rather than trusting the
     * hardware to ignore them. */
    blend->color_function = (v9x_u8)(op - V9X_R3D_BLENDOP_ADD);
    if (blend->color_function == V9X_D3D_HSW_BLENDFN_MIN ||
        blend->color_function == V9X_D3D_HSW_BLENDFN_MAX) {
        blend->src_factor = V9X_D3D_HSW_BF_ONE;
        blend->dst_factor = V9X_D3D_HSW_BF_ONE;
    }
    blend->enable = 1u;
    return 1;
}

int v9x_d3d_hsw_luminance_format(v9x_u32 flags, v9x_u32 fourcc,
                                 v9x_u32 bits, v9x_u32 mask,
                                 v9x_u16 *format, int *has_alpha,
                                 v9x_u32 *bytes)
{
    v9x_u32 d3d = 0ul;

    if ((flags & (V9X_D3D_HSW_DDPF_D3DFORMAT | V9X_D3D_HSW_DDPF_FOURCC)) !=
        0ul) {
        d3d = fourcc;
    } else if ((flags & V9X_D3D_HSW_DDPF_LUMINANCE) != 0ul &&
               (flags & V9X_D3D_HSW_DDPF_ALPHAPIXELS) == 0ul &&
               bits == 16ul && mask == 0x0000fffful) {
        d3d = V9X_D3D_HSW_D3DFMT_L16;
    }
    if (d3d != V9X_D3D_HSW_D3DFMT_L16) {
        return 0;
    }
    *format = V9X_HSW_FMT_L16_UNORM;
    *has_alpha = 0;
    *bytes = 2ul;
    return 1;
}

int v9x_d3d_hsw_float_format(v9x_u32 flags, v9x_u32 fourcc,
                             v9x_u16 *format, int *has_alpha,
                             v9x_u32 *bytes)
{
    static const v9x_u16 formats[6] = {
        V9X_HSW_FMT_R16_FLOAT, V9X_HSW_FMT_R16G16_FLOAT,
        V9X_HSW_FMT_R16G16B16A16_FLOAT, V9X_HSW_FMT_R32_FLOAT,
        V9X_HSW_FMT_R32G32_FLOAT, V9X_HSW_FMT_R32G32B32A32_FLOAT
    };
    static const v9x_u8 sizes[6] = { 2u, 4u, 8u, 4u, 8u, 16u };
    v9x_u32 index;

    if ((flags & (V9X_D3D_HSW_DDPF_D3DFORMAT | V9X_D3D_HSW_DDPF_FOURCC)) ==
            0ul ||
        fourcc < V9X_D3D_HSW_D3DFMT_R16F ||
        fourcc > V9X_D3D_HSW_D3DFMT_A32B32G32R32F) {
        return 0;
    }
    index = fourcc - V9X_D3D_HSW_D3DFMT_R16F;
    *format = formats[index];
    *has_alpha = index == 2ul || index == 5ul;
    *bytes = (v9x_u32)sizes[index];
    return 1;
}

int v9x_d3d_hsw_target(v9x_u32 r3d_format, v9x_u32 target_alpha,
                       v9x_u16 *format, v9x_u8 *write_disable)
{
    if (r3d_format == V9X_R3D_FORMAT_RGB565) {
        *format = V9X_HSW_FMT_B5G6R5_UNORM;
        *write_disable = 0u;
    } else if (r3d_format == V9X_R3D_FORMAT_XRGB1555) {
        /* The A1 form, which renders; the display ignores the top bit. */
        *format = V9X_HSW_FMT_B5G5R5A1_UNORM;
        *write_disable = 0u;
    } else if (r3d_format == V9X_R3D_FORMAT_XRGB8888) {
        /* An A8R8G8B8 target's alpha is Direct3D's to write and read. */
        *format = V9X_HSW_FMT_B8G8R8A8_UNORM;
        *write_disable =
            target_alpha != 0ul ? 0u : V9X_D3D_HSW_DISABLE_ALPHA;
    } else if (r3d_format >= V9X_R3D_FORMAT_R16F &&
               r3d_format <= V9X_R3D_FORMAT_A32B32G32R32F) {
        /* The float targets as the sampler's float formats (Vol 2a
         * SURFACE_FORMAT: each renders and blends on Gen7.5); the
         * channels a format lacks are not written. */
        static const v9x_u16 floats[6] = {
            V9X_HSW_FMT_R16_FLOAT, V9X_HSW_FMT_R16G16_FLOAT,
            V9X_HSW_FMT_R16G16B16A16_FLOAT, V9X_HSW_FMT_R32_FLOAT,
            V9X_HSW_FMT_R32G32_FLOAT, V9X_HSW_FMT_R32G32B32A32_FLOAT
        };

        *format = floats[r3d_format - V9X_R3D_FORMAT_R16F];
        *write_disable = 0u;
    } else {
        return 0;
    }
    return 1;
}

int v9x_d3d_hsw_texel_format(v9x_u32 bits, int alpha_pixels, v9x_u32 red,
                             v9x_u32 green, v9x_u32 blue, v9x_u32 alpha,
                             v9x_u16 *format, int *has_alpha,
                             v9x_u32 *bytes)
{
    static const struct {
        v9x_u32 bits;
        int alpha_pixels;
        v9x_u32 red;
        v9x_u32 green;
        v9x_u32 blue;
        v9x_u32 alpha;
        v9x_u16 format;
    } layouts[] = {
        { 16ul, 0, 0x0000f800ul, 0x000007e0ul, 0x0000001ful, 0ul,
          V9X_HSW_FMT_B5G6R5_UNORM },
        { 16ul, 1, 0x00007c00ul, 0x000003e0ul, 0x0000001ful, 0x00008000ul,
          V9X_HSW_FMT_B5G5R5A1_UNORM },
        { 16ul, 1, 0x00000f00ul, 0x000000f0ul, 0x0000000ful, 0x0000f000ul,
          V9X_HSW_FMT_B4G4R4A4_UNORM },
        { 32ul, 1, 0x00ff0000ul, 0x0000ff00ul, 0x000000fful, 0xff000000ul,
          V9X_HSW_FMT_B8G8R8A8_UNORM },
        { 32ul, 0, 0x00ff0000ul, 0x0000ff00ul, 0x000000fful, 0ul,
          V9X_HSW_FMT_B8G8R8X8_UNORM }
    };
    unsigned int index;

    /* A layout without the alpha flag has no alpha mask to compare: DDRAW
     * leaves it whatever the caller passed, so it is read as 0. */
    if (!alpha_pixels) {
        alpha = 0ul;
    }
    for (index = 0u; index < sizeof(layouts) / sizeof(layouts[0]); ++index) {
        if (layouts[index].bits == bits &&
            (layouts[index].alpha_pixels != 0) == (alpha_pixels != 0) &&
            layouts[index].red == red && layouts[index].green == green &&
            layouts[index].blue == blue && layouts[index].alpha == alpha) {
            *format = layouts[index].format;
            *has_alpha = layouts[index].alpha_pixels != 0;
            *bytes = bits / 8ul;
            return 1;
        }
    }
    return 0;
}

int v9x_d3d_hsw_depth_format(v9x_u32 cell_bytes, v9x_u8 *format)
{
    if (cell_bytes == 2ul) {
        *format = V9X_HSW_DEPTH_D16_UNORM;
    } else if (cell_bytes == 4ul) {
        *format = V9X_HSW_DEPTH_D24_UNORM_X8;
    } else {
        return 0;
    }
    return 1;
}

float v9x_d3d_hsw_fill_z(v9x_u32 value, v9x_u32 cell_bytes)
{
    /* Computed in double: a float's 24-bit mantissa holds the 24-bit
     * quotient's numerator but not the division's rounding. */
    if (cell_bytes == 4ul) {
        return (float)((double)(value & 0x00fffffful) / 16777215.0);
    }
    return (float)((double)(value & 0xfffful) / 65535.0);
}

/* A unit's colour combine as the generator's general op; zero for the
 * render interface's BLEND, which needs the environment colour the
 * generator does not take. */
static int v9x_d3d_hsw_color_op(v9x_u32 op, v9x_u8 *colour)
{
    if (op == V9X_R3D_ABI_COLOROP_REPLACE) {
        *colour = V9X_HSW_PS_OP_REPLACE;
    } else if (op == V9X_R3D_ABI_COLOROP_MODULATE) {
        *colour = V9X_HSW_PS_OP_MODULATE;
    } else if (op == V9X_R3D_COLOROP_ADD) {
        *colour = V9X_HSW_PS_OP_ADD;
    } else if (op == V9X_R3D_COLOROP_MODULATE2X) {
        *colour = V9X_HSW_PS_OP_MODULATE2X;
    } else if (op == V9X_R3D_ABI_COLOROP_DECALALPHA) {
        *colour = V9X_HSW_PS_OP_DECALALPHA;
    } else if (op == V9X_R3D_COLOROP_INPUT) {
        *colour = V9X_HSW_PS_OP_INPUT;
    } else {
        return 0;
    }
    return 1;
}

/* A unit's alpha combine as the generator's general op. */
static int v9x_d3d_hsw_alpha_op(v9x_u32 op, v9x_u8 *alpha)
{
    if (op == V9X_R3D_ABI_ALPHAOP_FRAGMENT) {
        *alpha = V9X_HSW_PS_AOP_INPUT;
    } else if (op == V9X_R3D_ABI_ALPHAOP_REPLACE) {
        *alpha = V9X_HSW_PS_AOP_REPLACE;
    } else if (op == V9X_R3D_ABI_ALPHAOP_MODULATE) {
        *alpha = V9X_HSW_PS_AOP_MODULATE;
    } else {
        return 0;
    }
    return 1;
}

v9x_u32 v9x_d3d_hsw_two_unit_stages(v9x_u32 color0, v9x_u32 alpha0,
                                    int has_alpha0, v9x_u32 color1,
                                    v9x_u32 alpha1, int has_alpha1,
                                    v9x_u8 *stage0, v9x_u8 *stage1)
{
    v9x_u8 colour;
    v9x_u8 alpha;

    /* Without texture alpha the sampler returns At = 1, so "keep the
     * fragment's alpha" and "multiply by the texture's" are the same, and
     * REPLACE and MODULATE of alpha coincide only when Af = 1, which is not
     * known: those two stay apart. */
    if (!has_alpha0 && alpha0 == V9X_R3D_ABI_ALPHAOP_MODULATE) {
        alpha0 = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    }
    if (!has_alpha1 && alpha1 == V9X_R3D_ABI_ALPHAOP_FRAGMENT) {
        alpha1 = V9X_R3D_ABI_ALPHAOP_MODULATE;
    }

    /* Unit 0, against the generator's stage 0 (intel_hsw_eu.h): a named
     * code where there is one, so the render interface's kernels and their
     * slots are what they were, else a general combine. */
    if (color0 == V9X_R3D_COLOROP_ADD &&
        alpha0 == V9X_R3D_ABI_ALPHAOP_MODULATE) {
        *stage0 = V9X_HSW_PS_ADD;                /* Cf + Ct, Af At */
    } else if (color0 == V9X_R3D_ABI_COLOROP_REPLACE &&
        alpha0 == V9X_R3D_ABI_ALPHAOP_REPLACE) {
        *stage0 = V9X_HSW_PS_TEXTURE;            /* Ct, At */
    } else if (color0 == V9X_R3D_ABI_COLOROP_REPLACE &&
               alpha0 == V9X_R3D_ABI_ALPHAOP_FRAGMENT) {
        *stage0 = V9X_HSW_PS_DECAL;              /* Ct, Af */
    } else if (color0 == V9X_R3D_ABI_COLOROP_MODULATE &&
               alpha0 == V9X_R3D_ABI_ALPHAOP_MODULATE) {
        *stage0 = V9X_HSW_PS_MODULATE;           /* Cf Ct, Af At */
    } else if (color0 == V9X_R3D_ABI_COLOROP_MODULATE &&
               alpha0 == V9X_R3D_ABI_ALPHAOP_REPLACE) {
        *stage0 = V9X_HSW_PS_MODULATE_TEXALPHA;  /* Cf Ct, At */
    } else if (color0 == V9X_R3D_ABI_COLOROP_MODULATE &&
               alpha0 == V9X_R3D_ABI_ALPHAOP_FRAGMENT && !has_alpha0) {
        *stage0 = V9X_HSW_PS_MODULATE;           /* At = 1 */
    } else if (v9x_d3d_hsw_color_op(color0, &colour) &&
               v9x_d3d_hsw_alpha_op(alpha0, &alpha)) {
        *stage0 = V9X_HSW_PS_STAGE0_OPS(colour, alpha);
    } else {
        return V9X_D3D_HSW_REFUSE_COMBINE;
    }

    /* Unit 1: multiply everything, the render interface's one second
     * stage, or a general combine with stage 0's result - every pair the
     * Direct3D core makes of two stages (d3d_state.c). */
    if (color1 == V9X_R3D_ABI_COLOROP_MODULATE &&
        alpha1 == V9X_R3D_ABI_ALPHAOP_MODULATE) {
        *stage1 = V9X_HSW_PS_MODULATE_TEX1;      /* C0 Ct1, A0 At1 */
    } else if (v9x_d3d_hsw_color_op(color1, &colour) &&
               v9x_d3d_hsw_alpha_op(alpha1, &alpha)) {
        *stage1 = V9X_HSW_PS_STAGE1_OPS(colour, alpha);
    } else {
        return V9X_D3D_HSW_REFUSE_COMBINE;
    }
    return 0ul;
}

int v9x_d3d_hsw_modulate2x_stage(v9x_u32 texop, int has_alpha,
                                 v9x_u8 *stage0)
{
    if (texop == V9X_R3D_TEXOP_MODULATE) {
        /* D3D's rule, as for MODULATE: the texture's alpha when it has
         * one, else the vertex's. */
        *stage0 = V9X_HSW_PS_STAGE0_OPS(V9X_HSW_PS_OP_MODULATE2X,
                                        has_alpha ? V9X_HSW_PS_AOP_REPLACE
                                                  : V9X_HSW_PS_AOP_INPUT);
        return 1;
    }
    if (texop == V9X_R3D_TEXOP_MODULATEALPHA) {
        *stage0 = V9X_HSW_PS_STAGE0_OPS(V9X_HSW_PS_OP_MODULATE2X,
                                        V9X_HSW_PS_AOP_MODULATE);
        return 1;
    }
    return 0;
}

int v9x_d3d_hsw_scissor(const V9X_R3D_DRAW *draw, v9x_u32 rect[4])
{
    v9x_u32 left = 0ul;
    v9x_u32 top = 0ul;
    v9x_u32 right = draw->target.width;
    v9x_u32 bottom = draw->target.height;

    /* Only an explicit draw states one; its right and bottom are
     * exclusive, the drawing rectangle's inclusive. */
    if (draw->explicit_state != 0ul) {
        left = draw->scissor_left;
        top = draw->scissor_top;
        if (draw->scissor_right < right) {
            right = draw->scissor_right;
        }
        if (draw->scissor_bottom < bottom) {
            bottom = draw->scissor_bottom;
        }
    }
    if (left >= right || top >= bottom) {
        return 0;
    }
    rect[0] = left;
    rect[1] = top;
    rect[2] = right - 1ul;
    rect[3] = bottom - 1ul;
    return 1;
}

/* DDPF_BUMPDUDV's du and dv masks for V8U8 (ddraw.h's dwBumpDuBitMask and
 * dwBumpDvBitMask, where the red and green masks are). */
#define V9X_D3D_HSW_V8U8_DU 0x000000fful
#define V9X_D3D_HSW_V8U8_DV 0x0000ff00ul

int v9x_d3d_hsw_signed_format(v9x_u32 flags, v9x_u32 fourcc, v9x_u32 bits,
                              v9x_u32 first, v9x_u32 second, v9x_u32 third,
                              v9x_u16 *format, int *has_alpha,
                              v9x_u32 *bytes)
{
    v9x_u32 d3d = 0ul;

    if ((flags & (V9X_D3D_HSW_DDPF_D3DFORMAT | V9X_D3D_HSW_DDPF_FOURCC)) !=
        0ul) {
        d3d = fourcc;
    } else if ((flags & V9X_D3D_HSW_DDPF_BUMPDUDV) != 0ul && bits == 16ul &&
               first == V9X_D3D_HSW_V8U8_DU &&
               second == V9X_D3D_HSW_V8U8_DV && third == 0ul) {
        d3d = V9X_D3D_HSW_D3DFMT_V8U8;
    } else if ((flags & V9X_D3D_HSW_DDPF_BUMPDUDV) != 0ul && bits == 32ul &&
               first == V9X_D3D_HSW_V8U8_DU &&
               second == V9X_D3D_HSW_V8U8_DV && third == 0x00ff0000ul) {
        /* The two with a luminance, as the DirectX 8 runtime hands a
         * texture of them to the driver: BUMPDUDV and BUMPLUMINANCE with
         * masks, no code (the 4570, boot 260, V9XPS.LOG). */
        d3d = V9X_D3D_HSW_D3DFMT_X8L8V8U8;
    } else if ((flags & V9X_D3D_HSW_DDPF_BUMPDUDV) != 0ul && bits == 16ul &&
               first == 0x0000001ful && second == 0x000003e0ul &&
               third == 0x0000fc00ul) {
        d3d = V9X_D3D_HSW_D3DFMT_L6V5U5;
    }
    if (d3d == V9X_D3D_HSW_D3DFMT_Q8W8V8U8) {
        *format = V9X_HSW_FMT_R8G8B8A8_SNORM;
        *has_alpha = 1;
        *bytes = 4ul;
        return 1;
    }
    if (d3d == V9X_D3D_HSW_D3DFMT_V8U8) {
        *format = V9X_HSW_FMT_R8G8_SNORM;
        *has_alpha = 0;
        *bytes = 2ul;
        return 1;
    }
    /* With a luminance. */
    if (d3d == V9X_D3D_HSW_D3DFMT_L6V5U5) {
        *format = V9X_HSW_FMT_R5G5_SNORM_B6_UNORM;
        *has_alpha = 0;
        *bytes = 2ul;
        return 1;
    }
    if (d3d == V9X_D3D_HSW_D3DFMT_X8L8V8U8) {
        *format = V9X_HSW_FMT_X8B8_UNORM_G8R8_SNORM;
        *has_alpha = 0;
        *bytes = 4ul;
        return 1;
    }
    return 0;
}

int v9x_d3d_hsw_bc_format(v9x_u32 flags, v9x_u32 fourcc, v9x_u16 *format,
                          int *has_alpha, v9x_u32 *block_bytes)
{
    v9x_u16 bc;
    v9x_u32 bytes;

    if ((flags & (V9X_D3D_HSW_DDPF_D3DFORMAT | V9X_D3D_HSW_DDPF_FOURCC)) ==
        0ul) {
        return 0;
    }
    switch (fourcc) {
    case V9X_D3D_HSW_FOURCC_DXT1:
        bc = V9X_HSW_FMT_BC1_UNORM;
        bytes = 8ul;
        break;
    case V9X_D3D_HSW_FOURCC_DXT3:
        bc = V9X_HSW_FMT_BC2_UNORM;
        bytes = 16ul;
        break;
    case V9X_D3D_HSW_FOURCC_DXT5:
        bc = V9X_HSW_FMT_BC3_UNORM;
        bytes = 16ul;
        break;
    default:
        return 0;
    }
    *format = bc;
    *has_alpha = 1;
    *block_bytes = bytes;
    return 1;
}

int v9x_d3d_hsw_key_refused(v9x_u32 color_key_enable, int keyed0,
                            int keyed1)
{
    return color_key_enable != 0ul && (keyed0 || keyed1);
}

v9x_u32 v9x_d3d_hsw_color_key(v9x_u16 format, v9x_u32 key)
{
    switch (format) {
    case V9X_HSW_FMT_B5G6R5_UNORM:
        return V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_565, key & 0xfffful);
    case V9X_HSW_FMT_B5G5R5A1_UNORM:
        return V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_555, key & 0x7ffful);
    case V9X_HSW_FMT_B4G4R4A4_UNORM:
        return V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_444, key & 0x0ffful);
    case V9X_HSW_FMT_B8G8R8A8_UNORM:
    case V9X_HSW_FMT_B8G8R8X8_UNORM:
        return V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_888, key & 0x00fffffful);
    default:
        return 0ul;
    }
}
