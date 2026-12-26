/*
 * The neutral draw description to Carrizo batch state; see d3d_vi_map.h.
 */
#include "d3d_vi_map.h"
#include "velocity9x/r3d_abi.h"
#include "velocity9x/vi_shader.h"
#include "velocity9x/gfx9_standard.h"
#include "velocity9x/gfx9_zorder.h"

/* The target's bytes per pixel and CB format; 0 for a format not drawn.
 * alpha: an A8R8G8B8 target (V9X_R3D_DRAW.target_alpha). */
static v9x_u32 v9x_d3d_vi_target(v9x_u32 format, v9x_u32 alpha,
                                 v9x_u32 *cb_format, v9x_u32 *mask)
{
    if (format == V9X_R3D_FORMAT_RGB565) {
        *cb_format = V9X_VI_CB_FORMAT_5_6_5;
        *mask = 0xful;
        return 2ul;
    }
    if (format == V9X_R3D_FORMAT_XRGB8888) {
        /* The X byte is not the application's to have drawn: alpha
         * writes off, as Cedar's and Gen3's - unless the target is
         * A8R8G8B8, whose alpha is (framebuffer alpha). */
        *cb_format = V9X_VI_CB_FORMAT_8_8_8_8;
        *mask = alpha != 0ul ? 0xful : 0x7ul;
        return 4ul;
    }
    return 0ul;
}

/* A surface at offset from the heap, as a GPU address's low half, on 256
 * bytes and not carrying into the high half. */
static int v9x_d3d_vi_address(v9x_u32 heap_low, v9x_u32 offset,
                              v9x_u32 *low)
{
    *low = heap_low + offset;
    return *low >= heap_low && (*low & (V9X_D3D_VI_SURFACE_ALIGN - 1ul)) == 0ul;
}

/* A float's bits, for the built PS's literals. */
static v9x_u32 v9x_d3d_vi_float_bits(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } converted;

    converted.value = value;
    return converted.bits;
}

/*
 * The polygon offset's units. The slope scale times 16, radeonsi's
 * (si_create_rs_state). The constant in the format's own steps, 2^bits a
 * depth unit, with DB_FMT_CNTL's POLY_OFFSET_NEG_NUM_DB_BITS -16 or -24
 * as a byte: measured on the Oland (V9XD9 Bias9's sweep, docs\decisions\
 * 2026-12-07-ps30-caps-5f2-bias.md). radeonsi's further x4 for Z16 and x2
 * for Z24 scale GL's units, and put Direct3D's bias four and two times
 * too far there.
 */
#define V9X_D3D_VI_POLY_SCALE     16.0f
#define V9X_D3D_VI_Z16_STEPS      65536.0f
#define V9X_D3D_VI_Z16_NEG_BITS   0xf0ul
#define V9X_D3D_VI_Z24_STEPS      16777216.0f
#define V9X_D3D_VI_Z24_NEG_BITS   0xe8ul

static int v9x_d3d_vi_compare(v9x_u32 func, v9x_u32 *code);

/* Direct3D's D3DSTENCILOP (KEEP 1 .. DECR 8) as the DB's op. */
static int v9x_d3d_vi_stencil_op(v9x_u32 op, v9x_u32 *code)
{
    static const v9x_u32 ops[8] = {
        V9X_VI_STENCIL_KEEP, V9X_VI_STENCIL_ZERO,
        V9X_VI_STENCIL_REPLACE_TEST, V9X_VI_STENCIL_ADD_CLAMP,
        V9X_VI_STENCIL_SUB_CLAMP, V9X_VI_STENCIL_INVERT,
        V9X_VI_STENCIL_ADD_WRAP, V9X_VI_STENCIL_SUB_WRAP
    };

    if (op < V9X_R3D_STENCILOP_KEEP || op > V9X_R3D_STENCILOP_DECR) {
        return 0;
    }
    *code = ops[op - V9X_R3D_STENCILOP_KEEP];
    return 1;
}

/*
 * The stencil test onto a draw whose depth buffer out already binds
 * (slice 5f4): the plane at V9X_D3D_VI_STENCIL_OFFSET from the depth, the
 * function and ops, the low bytes of reference and masks, and the back
 * face's from the CCW states when two-sided. Only a 32-bit cell has a
 * stencil plane here.
 */
static v9x_u32 v9x_d3d_vi_map_stencil(const V9X_R3D_DRAW *draw,
                                      v9x_u32 depth_bytes,
                                      struct v9x_vi_tl_draw *out)
{
    const V9X_R3D_STENCIL *s = &draw->stencil;

    if (depth_bytes != 4ul ||
        !v9x_d3d_vi_compare(s->func, &out->stencil_func) ||
        !v9x_d3d_vi_stencil_op(s->fail, &out->stencil_fail) ||
        !v9x_d3d_vi_stencil_op(s->zfail, &out->stencil_zfail) ||
        !v9x_d3d_vi_stencil_op(s->pass, &out->stencil_pass)) {
        return V9X_D3D_VI_REFUSE_STENCIL;
    }
    if (s->two_sided != 0ul &&
        (!v9x_d3d_vi_compare(s->ccw_func, &out->stencil_bf_func) ||
         !v9x_d3d_vi_stencil_op(s->ccw_fail, &out->stencil_bf_fail) ||
         !v9x_d3d_vi_stencil_op(s->ccw_zfail, &out->stencil_bf_zfail) ||
         !v9x_d3d_vi_stencil_op(s->ccw_pass, &out->stencil_bf_pass))) {
        return V9X_D3D_VI_REFUSE_STENCIL;
    }
    out->stencil_low = out->depth_low +
                       V9X_D3D_VI_STENCIL_OFFSET(draw->depth.pitch,
                                                 out->depth_height);
    out->stencil_enable = 1ul;
    out->stencil_two_sided = s->two_sided != 0ul ? 1ul : 0ul;
    out->stencil_ref = s->ref & 0xfful;
    out->stencil_mask = s->mask & 0xfful;
    out->stencil_write_mask = s->write_mask & 0xfful;
    return V9X_D3D_VI_REFUSE_NONE;
}

/* A float from its bits, as Direct3D states a float render state. */
static float v9x_d3d_vi_bits_float(v9x_u32 bits)
{
    union {
        float value;
        v9x_u32 bits;
    } converted;

    converted.bits = bits;
    return converted.value;
}

/*
 * D3DTSS_MIPMAPLODBIAS's float as the S#'s LOD_BIAS: clamped to [-16, 16]
 * as radeonsi clamps GL's, then signed 5.8 fixed point in 14 bits. A NaN
 * fails both comparisons and is no bias.
 */
#define V9X_D3D_VI_LOD_BIAS_LIMIT 16.0f
#define V9X_D3D_VI_LOD_BIAS_ONE   256.0f

/* Float to the nearest whole number by the FPU's own store: the HAL links
 * with no runtime, and a cast would pull in Watcom's __CHP helper (as
 * d3d_sis6326_map.c's). */
#ifdef __WATCOMC__
static long v9x_d3d_vi_to_long(float value);
#pragma aux v9x_d3d_vi_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long v9x_d3d_vi_to_long(float value)
{
    return (long)value;
}
#endif

static v9x_u32 v9x_d3d_vi_lod_bias(v9x_u32 bits)
{
    float bias = v9x_d3d_vi_bits_float(bits);
    long fixed;

    if (!(bias >= -V9X_D3D_VI_LOD_BIAS_LIMIT)) {
        bias = bias < 0.0f ? -V9X_D3D_VI_LOD_BIAS_LIMIT : 0.0f;
    }
    if (bias > V9X_D3D_VI_LOD_BIAS_LIMIT) {
        bias = V9X_D3D_VI_LOD_BIAS_LIMIT;
    }
    fixed = v9x_d3d_vi_to_long(bias * V9X_D3D_VI_LOD_BIAS_ONE);
    return (v9x_u32)fixed & 0x3ffful;
}

/* field / max as a float's bits: a channel as the sampler or the CB has
 * it. */
static v9x_u32 v9x_d3d_vi_unorm(v9x_u32 field, v9x_u32 max)
{
    return v9x_d3d_vi_float_bits((float)(long)field / (float)(long)max);
}

/* Direct3D's blend factors to CB_BLEND0_CONTROL's. A target without
 * alpha (XRGB8888, whose alpha writes are off, or RGB565) has the 1
 * Direct3D gives it: DESTALPHA is ONE and INVDESTALPHA ZERO (slice 5f1).
 * An A8R8G8B8 target (alpha) keeps its alpha and the factors read it.
 * SRCALPHASAT is a source factor only; BOTH* are handled by the caller;
 * BLENDFACTOR is the constant colour. */
static int v9x_d3d_vi_factor(v9x_u32 factor, int source, v9x_u32 alpha,
                             v9x_u32 *code)
{
    switch (factor) {
    case V9X_R3D_BLEND_DESTALPHA:
        *code = alpha != 0ul ? V9X_VI_BLEND_DST_ALPHA : V9X_VI_BLEND_ONE;
        return 1;
    case V9X_R3D_BLEND_INVDESTALPHA:
        *code = alpha != 0ul ? V9X_VI_BLEND_ONE_MINUS_DST_ALPHA
                             : V9X_VI_BLEND_ZERO;
        return 1;
    case V9X_R3D_BLEND_BLENDFACTOR:
        *code = V9X_VI_BLEND_CONSTANT_COLOR;
        return 1;
    case V9X_R3D_BLEND_INVBLENDFACTOR:
        *code = V9X_VI_BLEND_ONE_MINUS_CONSTANT_COLOR;
        return 1;
    case V9X_R3D_BLEND_ZERO:
        *code = V9X_VI_BLEND_ZERO;
        return 1;
    case V9X_R3D_BLEND_ONE:
        *code = V9X_VI_BLEND_ONE;
        return 1;
    case V9X_R3D_BLEND_SRCCOLOR:
        *code = V9X_VI_BLEND_SRC_COLOR;
        return 1;
    case V9X_R3D_BLEND_INVSRCCOLOR:
        *code = V9X_VI_BLEND_ONE_MINUS_SRC_COLOR;
        return 1;
    case V9X_R3D_BLEND_SRCALPHA:
        *code = V9X_VI_BLEND_SRC_ALPHA;
        return 1;
    case V9X_R3D_BLEND_INVSRCALPHA:
        *code = V9X_VI_BLEND_ONE_MINUS_SRC_ALPHA;
        return 1;
    case V9X_R3D_BLEND_DESTCOLOR:
        *code = V9X_VI_BLEND_DST_COLOR;
        return 1;
    case V9X_R3D_BLEND_INVDESTCOLOR:
        *code = V9X_VI_BLEND_ONE_MINUS_DST_COLOR;
        return 1;
    case V9X_R3D_BLEND_SRCALPHASAT:
        if (source) {
            *code = V9X_VI_BLEND_SRC_ALPHA_SATURATE;
            return 1;
        }
        return 0;
    }
    return 0;
}

/* Direct3D's D3DCMPFUNC (1..8) to the PS's v_cmpx, "alpha FUNC ref". */
static int v9x_d3d_vi_alpha_compare(v9x_u32 func, v9x_u32 *op)
{
    static const v9x_u32 ops[8] = {
        V9X_VI_VOPC_CMPX_F_F32, V9X_VI_VOPC_CMPX_LT_F32,
        V9X_VI_VOPC_CMPX_EQ_F32, V9X_VI_VOPC_CMPX_LE_F32,
        V9X_VI_VOPC_CMPX_GT_F32, V9X_VI_VOPC_CMPX_NEQ_F32,
        V9X_VI_VOPC_CMPX_GE_F32, V9X_VI_VOPC_CMPX_TRU_F32
    };

    if (func < V9X_R3D_CMP_NEVER || func > V9X_R3D_CMP_ALWAYS) {
        return 0;
    }
    *op = ops[func - V9X_R3D_CMP_NEVER];
    return 1;
}

/*
 * A colour key in its texture's format as the floats the sampler returns
 * for B, G and R, memory order: each field's value over its maximum. The
 * tolerance is half a step of the finest of the three, so a texel the
 * sampler read point-for-point matches exactly one key; the PS compares
 * the squared distance, so it is squared here. A 1555 or 4444 key's alpha
 * is not compared: Direct3D keys on colour. Cedar's rule (d3d_eg_map.c).
 */
static void v9x_d3d_vi_key(v9x_u32 format, v9x_u32 key,
                           struct v9x_vi_d3d_ps *built)
{
    v9x_u32 shift_g = 8ul;
    v9x_u32 shift_r = 16ul;
    v9x_u32 max_b = 255ul;
    v9x_u32 max_g = 255ul;
    v9x_u32 max_r = 255ul;
    float tolerance;

    if (format == V9X_VI_IMG_FORMAT_5_6_5) {
        shift_g = 5ul;
        shift_r = 11ul;
        max_b = 31ul;
        max_g = 63ul;
        max_r = 31ul;
    } else if (format == V9X_VI_IMG_FORMAT_1_5_5_5) {
        shift_g = 5ul;
        shift_r = 10ul;
        max_b = 31ul;
        max_g = 31ul;
        max_r = 31ul;
    } else if (format == V9X_VI_IMG_FORMAT_4_4_4_4) {
        shift_g = 4ul;
        shift_r = 8ul;
        max_b = 15ul;
        max_g = 15ul;
        max_r = 15ul;
    }
    built->key = 1ul;
    built->key_colour[0] = v9x_d3d_vi_unorm(key & max_b, max_b);
    built->key_colour[1] = v9x_d3d_vi_unorm((key >> shift_g) & max_g, max_g);
    built->key_colour[2] = v9x_d3d_vi_unorm((key >> shift_r) & max_r, max_r);
    tolerance = 1.0f / (float)(long)(2ul * max_g);
    built->key_tolerance2 = v9x_d3d_vi_float_bits(tolerance * tolerance);
}

/* Direct3D's D3DCMPFUNC (1..8) to ZFUNC (FRAG_NEVER..FRAG_ALWAYS). */
static int v9x_d3d_vi_compare(v9x_u32 func, v9x_u32 *code)
{
    if (func < V9X_R3D_CMP_NEVER || func > V9X_R3D_CMP_ALWAYS) {
        return 0;
    }
    *code = func - V9X_R3D_CMP_NEVER;
    return 1;
}

/* A filter's within-level half (non-zero for bilinear) and its mip filter,
 * as Cedar's map reads Direct3D's names: MIPNEAREST point and the nearest
 * level, MIPLINEAR bilinear and the nearest level, LINEARMIPNEAREST point
 * between two levels, LINEARMIPLINEAR trilinear. */
static int v9x_d3d_vi_filter(v9x_u32 filter, v9x_u32 *bilinear,
                             v9x_u32 *mip)
{
    *mip = V9X_VI_MIP_FILTER_NONE;
    switch (filter) {
    case V9X_R3D_FILTER_NEAREST:
        *bilinear = 0ul;
        return 1;
    case V9X_R3D_FILTER_LINEAR:
        *bilinear = 1ul;
        return 1;
    case V9X_R3D_FILTER_MIPNEAREST:
        *bilinear = 0ul;
        *mip = V9X_VI_MIP_FILTER_POINT;
        return 1;
    case V9X_R3D_FILTER_MIPLINEAR:
        *bilinear = 1ul;
        *mip = V9X_VI_MIP_FILTER_POINT;
        return 1;
    case V9X_R3D_FILTER_LINEARMIPNEAREST:
        *bilinear = 0ul;
        *mip = V9X_VI_MIP_FILTER_LINEAR;
        return 1;
    case V9X_R3D_FILTER_LINEARMIPLINEAR:
        *bilinear = 1ul;
        *mip = V9X_VI_MIP_FILTER_LINEAR;
        return 1;
    }
    return 0;
}

static int v9x_d3d_vi_address_mode(v9x_u32 address, v9x_u32 *mode)
{
    switch (address) {
    case V9X_R3D_ADDRESS_WRAP:
        *mode = V9X_VI_TEX_ADDRESS_WRAP;
        return 1;
    case V9X_R3D_ADDRESS_MIRROR:
        *mode = V9X_VI_TEX_ADDRESS_MIRROR;
        return 1;
    case V9X_R3D_ADDRESS_CLAMP:
        *mode = V9X_VI_TEX_ADDRESS_CLAMP;
        return 1;
    case V9X_R3D_ADDRESS_BORDER:
        *mode = V9X_VI_TEX_ADDRESS_BORDER;
        return 1;
    case V9X_R3D_ADDRESS_MIRRORONCE:
        *mode = V9X_VI_TEX_ADDRESS_MIRROR_ONCE;
        return 1;
    }
    return 0;
}

/* D3DTSS_MAXANISOTROPY's ratio as MAX_ANISO_RATIO: 0 for none or 1x,
 * then the largest power of two at or below it, 2x 1 to 16x 4. */
static v9x_u32 v9x_d3d_vi_aniso(v9x_u32 ratio)
{
    v9x_u32 code = 0ul;

    while (code < 4ul && ratio >= (2ul << code)) {
        ++code;
    }
    return code;
}

/* The border colours the S# has presets for, as D3DCOLORs. */
#define V9X_D3D_VI_BORDER_TRANS_BLACK  0x00000000ul
#define V9X_D3D_VI_BORDER_OPAQUE_BLACK 0xff000000ul
#define V9X_D3D_VI_BORDER_OPAQUE_WHITE 0xfffffffful

/*
 * Direct3D's DX5 texture blends to a pixel shader, as Cedar's map does.
 * DECAL and COPY take the texel's colour and alpha (the texture PS).
 * MODULATEALPHA multiplies colour and alpha (the modulate PS). MODULATE
 * takes the texel's alpha when the texture has one and the vertex's
 * otherwise: without alpha the sampler reads alpha as 1 and the product is
 * the vertex's; with it, the product differs from Direct3D only where the
 * vertex's alpha is below 1. DECALALPHA blends the diffuse colour to the
 * texel's by the texel's alpha and keeps the diffuse alpha, in a PS built
 * for the draw (it has no slot); a texture without alpha samples W as 1,
 * so it draws the texel, as Direct3D's reference does. ADD and the mask
 * forms are not built.
 */
static int v9x_d3d_vi_op(v9x_u32 op, v9x_u32 *ps)
{
    switch (op) {
    case V9X_R3D_TEXOP_DECAL:
    case V9X_R3D_TEXOP_COPY:
        *ps = V9X_D3D_VI_PS_TEXTURE;
        return 1;
    case V9X_R3D_TEXOP_MODULATE:
    case V9X_R3D_TEXOP_MODULATEALPHA:
        *ps = V9X_D3D_VI_PS_MODULATE;
        return 1;
    case V9X_R3D_TEXOP_DECALALPHA:
        *ps = V9X_D3D_VI_PS_DECALALPHA;
        return 1;
    }
    return 0;
}

/* A two-unit draw's unit combine (r3d_abi.h's colour and alpha ops, and
 * r3d.h's ADD) as vi_shader.h numbers them; 0 for one the two-unit PS
 * does not draw, MODULATE2X among them (the limits do not claim it). The
 * Tesla map's table (d3d_nv50_map.c). */
static int v9x_d3d_vi_combine_ops(v9x_u32 color_op, v9x_u32 alpha_op,
                                  v9x_u32 *color, v9x_u32 *alpha)
{
    switch (color_op) {
    case V9X_R3D_ABI_COLOROP_REPLACE:
        *color = V9X_VI_COMBINE_COLOR_REPLACE;
        break;
    case V9X_R3D_ABI_COLOROP_MODULATE:
        *color = V9X_VI_COMBINE_COLOR_MODULATE;
        break;
    case V9X_R3D_ABI_COLOROP_DECALALPHA:
        *color = V9X_VI_COMBINE_COLOR_DECAL;
        break;
    case V9X_R3D_COLOROP_ADD:
        *color = V9X_VI_COMBINE_COLOR_ADD;
        break;
    default:
        return 0;
    }
    switch (alpha_op) {
    case V9X_R3D_ABI_ALPHAOP_FRAGMENT:
        *alpha = V9X_VI_COMBINE_ALPHA_FRAGMENT;
        return 1;
    case V9X_R3D_ABI_ALPHAOP_REPLACE:
        *alpha = V9X_VI_COMBINE_ALPHA_REPLACE;
        return 1;
    case V9X_R3D_ABI_ALPHAOP_MODULATE:
        *alpha = V9X_VI_COMBINE_ALPHA_MODULATE;
        return 1;
    default:
        return 0;
    }
}

/* sampler's texture, resolved as texture, into out's texture fields. ps
 * is the one-unit draw's PS from sampler's DX5 op, or null for a unit of
 * a two-unit draw, whose combine is its color_op and alpha_op instead.
 * shader: a pixel shader stage, the only one that samples a cube or a
 * signed format (step 6); the fixed-function PSs read neither. */
static v9x_u32 v9x_d3d_vi_map_unit(const V9X_R3D_TEXTURE *sampler,
                                   const V9X_D3D_VI_TEXTURE *texture,
                                   v9x_u32 heap_high, v9x_u32 heap_low,
                                   struct v9x_vi_tl_draw *out, v9x_u32 *ps,
                                   int shader);

static v9x_u32 v9x_d3d_vi_map_texture(const V9X_R3D_DRAW *draw,
                                      const V9X_D3D_VI_TEXTURE *texture,
                                      v9x_u32 heap_high, v9x_u32 heap_low,
                                      struct v9x_vi_tl_draw *out,
                                      v9x_u32 *ps)
{
    return v9x_d3d_vi_map_unit(&draw->texture, texture, heap_high, heap_low,
                               out, ps, 0);
}

static v9x_u32 v9x_d3d_vi_map_unit(const V9X_R3D_TEXTURE *sampler,
                                   const V9X_D3D_VI_TEXTURE *texture,
                                   v9x_u32 heap_high, v9x_u32 heap_low,
                                   struct v9x_vi_tl_draw *out, v9x_u32 *ps,
                                   int shader)
{
    v9x_u32 bytes;
    v9x_u32 low;
    v9x_u32 mag;
    v9x_u32 min;
    v9x_u32 mode;
    v9x_u32 mode_v;
    v9x_u32 mag_mip;
    v9x_u32 mip;

    if (texture == 0 || (texture->snorm != 0ul && !shader)) {
        return V9X_D3D_VI_REFUSE_TEXTURE_FORMAT;
    }
    if ((texture->cube != 0ul || texture->volume != 0ul) && !shader) {
        return V9X_D3D_VI_REFUSE_TEXTURE_SHAPE;
    }
    if (texture->format == V9X_VI_IMG_FORMAT_8_8_8_8) {
        bytes = 4ul;
    } else if (texture->format == V9X_VI_IMG_FORMAT_5_6_5 ||
               texture->format == V9X_VI_IMG_FORMAT_1_5_5_5 ||
               texture->format == V9X_VI_IMG_FORMAT_4_4_4_4 ||
               (texture->format == V9X_VI_IMG_FORMAT_8_8 &&
                texture->snorm != 0ul) ||
               (texture->format == V9X_VI_IMG_FORMAT_16 &&
                texture->snorm == 0ul)) {
        bytes = 2ul;
    } else if (V9X_VI_IMG_FORMAT_IS_BC(texture->format)) {
        /* In 1D-thin tiles of 8 x 8 blocks, so its pitch (in texels) is
         * whole tiles rather than whole 64 bytes. */
        bytes = 0ul;
    } else {
        return V9X_D3D_VI_REFUSE_TEXTURE_FORMAT;
    }
    if (texture->width == 0ul || texture->height == 0ul ||
        texture->width > V9X_D3D_VI_TEXTURE_SIDE_MAX ||
        texture->height > V9X_D3D_VI_TEXTURE_SIDE_MAX ||
        texture->pitch_texels < texture->width ||
        (bytes != 0ul &&
         ((texture->pitch_texels * bytes) % V9X_D3D_VI_ROW_ALIGN) != 0ul) ||
        (bytes == 0ul &&
         (texture->pitch_texels % (V9X_VI_BC_TILE_BLOCKS * 4ul)) != 0ul) ||
        !v9x_d3d_vi_address(heap_low, texture->offset, &low)) {
        return V9X_D3D_VI_REFUSE_TEXTURE_SHAPE;
    }
    if (ps != 0 && !v9x_d3d_vi_op(sampler->op, ps)) {
        return V9X_D3D_VI_REFUSE_TEXTURE_OP;
    }
    /* The cylindrical WRAPU/WRAPV states have no sampler function. Each
     * axis its own address where the stage states one (slice 5f3). */
    if (sampler->wrap_u != 0ul || sampler->wrap_v != 0ul ||
        !v9x_d3d_vi_address_mode(sampler->address_u != 0ul
                                     ? sampler->address_u : sampler->address,
                                 &mode) ||
        !v9x_d3d_vi_address_mode(sampler->address_v != 0ul
                                     ? sampler->address_v : sampler->address,
                                 &mode_v)) {
        return V9X_D3D_VI_REFUSE_TEXTURE_ADDRESS;
    }
    /* The S# takes one within-level filter for both here: the
     * magnification filter's, which a texture mapped near 1:1 shows. The
     * mip filter is the minification filter's, over a chain the engine
     * resolved; a magnification filter has none. */
    if (!v9x_d3d_vi_filter(sampler->mag_filter, &mag, &mag_mip) ||
        !v9x_d3d_vi_filter(sampler->min_filter, &min, &mip)) {
        return V9X_D3D_VI_REFUSE_TEXTURE_FILTER;
    }
    if (texture->levels > 1ul && mip != V9X_VI_MIP_FILTER_NONE) {
        if (texture->levels > V9X_VI_MIP_LEVELS_MAX) {
            return V9X_D3D_VI_REFUSE_TEXTURE_SHAPE;
        }
        out->texture_last_level = texture->levels - 1ul;
        out->texture_mip_filter = mip;
    }
    out->texture_low = low;
    out->texture_high = heap_high;
    out->texture_width = texture->width;
    out->texture_height = texture->height;
    out->texture_pitch = texture->pitch_texels;
    out->texture_format = texture->format;
    out->texture_opaque =
        texture->format == V9X_VI_IMG_FORMAT_8_8_8_8 && texture->has_alpha == 0ul
        ? 1ul : 0ul;
    out->texture_tile_mode_index = bytes == 0ul ? V9X_VI_TILE_BC
                                                : V9X_VI_TILE_LINEAR_ALIGNED;
    out->texture_bilinear = mag;
    out->texture_lod_bias = v9x_d3d_vi_lod_bias(sampler->lod_bias);
    out->texture_address = mode;
    if (mode_v != mode) {
        out->texture_address_v_set = 1ul;
        out->texture_address_v = mode_v;
    }
    out->texture_aniso = v9x_d3d_vi_aniso(sampler->anisotropy);
    /* A border's colour: a preset where the D3DCOLOR is one, else a
     * REGISTER entry the engine writes into the draw's table and points
     * texture_border_ptr at. Read only when an axis borders. */
    if (mode == V9X_VI_TEX_ADDRESS_BORDER ||
        mode_v == V9X_VI_TEX_ADDRESS_BORDER) {
        if (sampler->border == V9X_D3D_VI_BORDER_TRANS_BLACK) {
            out->texture_border_type = V9X_VI_BORDER_TRANS_BLACK;
        } else if (sampler->border == V9X_D3D_VI_BORDER_OPAQUE_BLACK) {
            out->texture_border_type = V9X_VI_BORDER_OPAQUE_BLACK;
        } else if (sampler->border == V9X_D3D_VI_BORDER_OPAQUE_WHITE) {
            out->texture_border_type = V9X_VI_BORDER_OPAQUE_WHITE;
        } else {
            out->texture_border_type = V9X_VI_BORDER_REGISTER;
            out->texture_border_color = sampler->border;
        }
    }
    out->texture_signed = texture->snorm != 0ul ? 1ul : 0ul;
    /* A cube's face coordinates are on [0, 1] (v_cube* in vi_ps11.c):
     * clamped, so a texel at a face edge does not wrap to the other. */
    /* A volume (slice 5f5): the 3D T# and its slices. */
    if (texture->volume != 0ul) {
        out->texture_volume = 1ul;
        out->texture_depth = texture->depth;
    }
    if (texture->cube != 0ul) {
        out->texture_cube = 1ul;
        out->texture_address = V9X_VI_TEX_ADDRESS_CLAMP;
        out->texture_address_v_set = 0ul;
        out->texture_address_v = 0ul;
        out->texture_border_type = 0ul;
        out->texture_border_color = 0ul;
    }
    if (ps != 0) {
        out->ps_vgprs = *ps == V9X_D3D_VI_PS_TEXTURE
                            ? V9X_VI_TEXTURE_PS_VGPRS
                            : V9X_VI_MODULATE_PS_VGPRS;
    }
    return V9X_D3D_VI_REFUSE_NONE;
}

int v9x_d3d_vi_signed_format(v9x_u32 flags, v9x_u32 fourcc, v9x_u32 bits,
                             v9x_u32 du_mask, v9x_u32 dv_mask,
                             v9x_u32 third_mask, v9x_u32 *format,
                             v9x_u32 *bytes)
{
    v9x_u32 d3d = 0ul;

    if ((flags & (V9X_D3D_VI_DDPF_D3DFORMAT | V9X_D3D_VI_DDPF_FOURCC)) !=
        0ul) {
        d3d = fourcc;
    } else if ((flags & V9X_D3D_VI_DDPF_BUMPDUDV) != 0ul && bits == 16ul &&
               du_mask == 0x00fful && dv_mask == 0xff00ul &&
               third_mask == 0ul) {
        d3d = V9X_D3D_VI_D3DFMT_V8U8;
    }
    if (d3d == V9X_D3D_VI_D3DFMT_Q8W8V8U8) {
        *format = V9X_VI_IMG_FORMAT_8_8_8_8;
        *bytes = 4ul;
        return 1;
    }
    if (d3d == V9X_D3D_VI_D3DFMT_V8U8) {
        *format = V9X_VI_IMG_FORMAT_8_8;
        *bytes = 2ul;
        return 1;
    }
    return 0;
}

int v9x_d3d_vi_luminance_format(v9x_u32 flags, v9x_u32 fourcc,
                                v9x_u32 bits, v9x_u32 mask,
                                v9x_u32 *format, v9x_u32 *bytes)
{
    v9x_u32 d3d = 0ul;

    if ((flags & (V9X_D3D_VI_DDPF_D3DFORMAT | V9X_D3D_VI_DDPF_FOURCC)) !=
        0ul) {
        d3d = fourcc;
    } else if ((flags & V9X_D3D_VI_DDPF_LUMINANCE) != 0ul &&
               (flags & 0x00000001ul) == 0ul && bits == 16ul &&
               mask == 0x0000fffful) {
        /* DDPF_ALPHAPIXELS (1) clear: L16 has no alpha. */
        d3d = V9X_D3D_VI_D3DFMT_L16;
    }
    if (d3d != V9X_D3D_VI_D3DFMT_L16) {
        return 0;
    }
    *format = V9X_VI_IMG_FORMAT_16;
    *bytes = 2ul;
    return 1;
}

/* A draw's state cleared, a dword at a time (its fields are all dwords):
 * by bytes this was 6 % of AquaMark 3's time on the t630, once a draw and
 * once a sampler. */
typedef char v9x_d3d_vi_map_dwords[
    (sizeof(struct v9x_vi_tl_draw) & 3u) == 0u ? 1 : -1];

static void v9x_d3d_vi_map_clear(struct v9x_vi_tl_draw *out)
{
    v9x_u32 *words = (v9x_u32 *)out;
    v9x_u32 index;

    for (index = 0ul; index < sizeof(*out) / 4ul; ++index) {
        words[index] = 0ul;
    }
}

v9x_u32 v9x_d3d_vi_map_shader_unit(const V9X_R3D_TEXTURE *sampler,
                                   const V9X_D3D_VI_TEXTURE *texture,
                                   v9x_u32 heap_high, v9x_u32 heap_low,
                                   struct v9x_vi_tl_draw *out)
{
    v9x_u32 reason;

    v9x_d3d_vi_map_clear(out);
    reason = v9x_d3d_vi_map_unit(sampler, texture, heap_high, heap_low, out,
                                 0, 1);
    out->texture_rgba = 1ul;
    return reason;
}

v9x_u32 v9x_d3d_vi_map_draw(const V9X_R3D_DRAW *draw,
                            const V9X_D3D_VI_TEXTURE *texture,
                            const V9X_D3D_VI_TEXTURE *texture1,
                            v9x_u32 heap_high,
                            v9x_u32 heap_low,
                            v9x_u32 depth_bytes,
                            struct v9x_vi_tl_draw *out,
                            struct v9x_vi_tl_draw *unit1,
                            v9x_u32 *ps,
                            struct v9x_vi_d3d_ps *built)
{
    v9x_u32 bytes_per_pixel;
    v9x_u32 index;
    v9x_u32 code;
    v9x_u32 low;

    v9x_d3d_vi_map_clear(out);
    if (unit1 != 0) {
        v9x_d3d_vi_map_clear(unit1);
    }
    *ps = V9X_D3D_VI_PS_GOURAUD;
    /* The render interface's explicit draws (OpenGL, Glide) are drawn with
     * their scissor and write mask (below), as Cedar's. Levels in CPU
     * memory are not sampled, and a second unit comes with its
     * coordinates, on unit 0, to an engine that takes two (unit1 given),
     * or not at all: the fallback draws those. */
    if (draw->texture.levels != 0 || draw->texture1.levels != 0 ||
        (draw->texcoords1 == 0 && draw->texture1.object != 0) ||
        (draw->texcoords1 != 0 &&
         (unit1 == 0 || texture1 == 0 || draw->texture.object == 0 ||
          draw->texture1.object == 0))) {
        return V9X_D3D_VI_REFUSE_EXPLICIT;
    }

    /* The target: linear aligned, rows of whole 64 bytes and whole 8-pixel
     * tiles, its base on 256 bytes, its slice whole 64-pixel tiles. */
    bytes_per_pixel = v9x_d3d_vi_target(draw->target.format,
                                        draw->target_alpha, &out->format,
                                        &out->target_mask);
    if (bytes_per_pixel == 0ul || draw->target.width == 0ul ||
        draw->target.height == 0ul ||
        (draw->target.pitch % V9X_D3D_VI_ROW_ALIGN) != 0ul ||
        (draw->target.pitch % (8ul * bytes_per_pixel)) != 0ul ||
        draw->target.pitch / bytes_per_pixel < draw->target.width ||
        ((draw->target.pitch / bytes_per_pixel) * draw->target.height) %
            64ul != 0ul ||
        !v9x_d3d_vi_address(heap_low, draw->target.offset, &low)) {
        return V9X_D3D_VI_REFUSE_TARGET;
    }
    out->target_low = low;
    out->target_high = heap_high;
    out->pitch_pixels = draw->target.pitch / bytes_per_pixel;
    out->height = draw->target.height;
    out->tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    out->d3d_pixel_centres = 1ul;
    /* Rows longer than the target is wide: clipped at the width, as Cedar's
     * and the R600's are. The builder's own scissors reach the row's end,
     * and a pixel there has no depth of its own when the Z buffer's rows
     * are shorter: the DB wraps it onto the next tile row's first columns.
     * 800x600's 832-pixel flip chain over an 800-pixel Z buffer drew
     * x 0-31 against such depth (M-JJN1ZZ, 2026-12-24). */
    if (out->pitch_pixels > draw->target.width) {
        out->scissor_right = draw->target.width;
        out->scissor_bottom = draw->target.height;
    }

    /* An explicit draw's scissor must be a non-empty rectangle inside the
     * target; one that is not goes to the fallback rather than be clamped.
     * Its write mask names the colour channels written, which are B, G, R
     * as CB_TARGET_MASK's bits 0, 1, 2 in memory order; none written is
     * target_mask_none, since a zero mask means all. */
    if (draw->explicit_state != 0ul) {
        if (draw->scissor_left >= draw->scissor_right ||
            draw->scissor_top >= draw->scissor_bottom ||
            draw->scissor_right > draw->target.width ||
            draw->scissor_bottom > draw->target.height) {
            return V9X_D3D_VI_REFUSE_EXPLICIT;
        }
        out->scissor_left = draw->scissor_left;
        out->scissor_top = draw->scissor_top;
        out->scissor_right = draw->scissor_right;
        out->scissor_bottom = draw->scissor_bottom;
        if ((draw->write_mask & V9X_D3D_VI_WRITE_BLUE) == 0ul) {
            out->target_mask &= ~V9X_D3D_VI_CB_MASK_B;
        }
        if ((draw->write_mask & V9X_D3D_VI_WRITE_GREEN) == 0ul) {
            out->target_mask &= ~V9X_D3D_VI_CB_MASK_G;
        }
        if ((draw->write_mask & V9X_D3D_VI_WRITE_RED) == 0ul) {
            out->target_mask &= ~V9X_D3D_VI_CB_MASK_R;
        }
        if ((out->target_mask & 0x7ul) == 0ul) {
            out->target_mask_none = 1ul;
        }
    }

    /* Depth, when enabled and bound: Z16, or Z24 in a 32-bit cell, as
     * d3d_vi.c places it, its rows padded to the tile and its pitch whole
     * 8-pixel tiles at the cell's size. Disabled, the DB has no buffer and
     * neither tests nor writes, which is Direct3D's ZENABLE FALSE. */
    /* Stencil on with depth off keeps the buffer bound, its depth test
     * ALWAYS and no depth written (slice 5f4), as Gen3's does. */
    if ((draw->depth_enable != 0ul || draw->stencil.enable != 0ul) &&
        draw->depth.object != 0 && draw->depth.pitch != 0ul) {
        if ((depth_bytes != 2ul && depth_bytes != 4ul) ||
            (draw->depth.pitch %
             (V9X_D3D_VI_DEPTH_PITCH_UNIT / 2ul * depth_bytes)) != 0ul ||
            draw->depth.pitch / depth_bytes < draw->target.width ||
            draw->depth.height < draw->target.height ||
            !v9x_d3d_vi_address(heap_low, draw->depth.offset, &low)) {
            return V9X_D3D_VI_REFUSE_DEPTH_SURFACE;
        }
        if (!v9x_d3d_vi_compare(draw->depth_func, &code)) {
            return V9X_D3D_VI_REFUSE_DEPTH_FUNC;
        }
        out->depth_low = low;
        out->depth_high = heap_high;
        out->depth_func = code;
        out->depth_write = draw->depth_write != 0ul ? 1ul : 0ul;
        if (draw->depth_enable == 0ul) {
            out->depth_func = V9X_VI_ZFUNC_ALWAYS;
            out->depth_write = 0ul;
        }
        out->depth_pitch = draw->depth.pitch / depth_bytes;
        out->depth_32 = depth_bytes == 4ul ? 1ul : 0ul;
        out->depth_height =
            (draw->depth.height + V9X_D3D_VI_DEPTH_TILE_ROWS - 1ul) &
            ~(V9X_D3D_VI_DEPTH_TILE_ROWS - 1ul);
        if (draw->stencil.enable != 0ul) {
            v9x_u32 reason = v9x_d3d_vi_map_stencil(draw, depth_bytes, out);

            if (reason != V9X_D3D_VI_REFUSE_NONE) {
                return reason;
            }
        }
        /* Direct3D's depth bias (slice 5f2) as the PA's polygon offset:
         * the slope scale times 16; the constant, which Direct3D states
         * in depth units, in the format's steps, with the bit count
         * negated in DB_FMT_CNTL (the units above). */
        if (draw->depth_bias != 0ul || draw->slope_bias != 0ul) {
            float units = v9x_d3d_vi_bits_float(draw->depth_bias);

            out->poly_offset = 1ul;
            out->poly_scale = v9x_d3d_vi_float_bits(
                v9x_d3d_vi_bits_float(draw->slope_bias) *
                V9X_D3D_VI_POLY_SCALE);
            if (depth_bytes == 4ul) {
                out->poly_units = v9x_d3d_vi_float_bits(
                    units * V9X_D3D_VI_Z24_STEPS);
                out->poly_db_bits = V9X_D3D_VI_Z24_NEG_BITS;
            } else {
                out->poly_units = v9x_d3d_vi_float_bits(
                    units * V9X_D3D_VI_Z16_STEPS);
                out->poly_db_bits = V9X_D3D_VI_Z16_NEG_BITS;
            }
        }
    }

    /* COLORWRITEENABLE: the channels left alone come off the B, G, R bits
     * (memory order, as an explicit draw's); all three off is no write.
     * Alpha is written only to an A8R8G8B8 target, and there ALPHA off
     * takes it away and it alone is still a write. */
    if ((draw->color_write_off & V9X_D3D_VI_WRITE_RED) != 0ul) {
        out->target_mask &= ~V9X_D3D_VI_CB_MASK_R;
    }
    if ((draw->color_write_off & V9X_D3D_VI_WRITE_GREEN) != 0ul) {
        out->target_mask &= ~V9X_D3D_VI_CB_MASK_G;
    }
    if ((draw->color_write_off & V9X_D3D_VI_WRITE_BLUE) != 0ul) {
        out->target_mask &= ~V9X_D3D_VI_CB_MASK_B;
    }
    if (draw->target_alpha != 0ul &&
        draw->target.format == V9X_R3D_FORMAT_XRGB8888 &&
        (draw->color_write_off & V9X_D3D_VI_WRITE_ALPHA) != 0ul) {
        out->target_mask &= ~V9X_D3D_VI_CB_MASK_A;
    }
    if ((out->target_mask & 0x7ul) == 0ul &&
        (draw->target_alpha == 0ul ||
         (out->target_mask & V9X_D3D_VI_CB_MASK_A) == 0ul)) {
        out->target_mask_none = 1ul;
    }

    /* Blending: the colour's and the alpha's factors alike. BOTHSRCALPHA
     * and BOTHINVSRCALPHA as the source set both and the destination is
     * not read (d3d9types.h); MIN and MAX take the colours unscaled, so
     * the factors are ONE, as radeonsi sets them for GL's. A BLENDFACTOR
     * factor puts the D3DCOLOR in the constant, B G R A as the
     * fixed-function PS exports; a shader draw exports R G B A and
     * exchanges red and blue (d3d_vi.c). */
    if (draw->blend_enable != 0ul) {
        v9x_u32 alpha = draw->target_alpha != 0ul &&
                                draw->target.format == V9X_R3D_FORMAT_XRGB8888
                            ? 1ul : 0ul;
        v9x_u32 src;
        v9x_u32 dst;
        v9x_u32 fcn;

        if (draw->src_blend == V9X_R3D_BLEND_BOTHSRCALPHA) {
            src = V9X_VI_BLEND_SRC_ALPHA;
            dst = V9X_VI_BLEND_ONE_MINUS_SRC_ALPHA;
        } else if (draw->src_blend == V9X_R3D_BLEND_BOTHINVSRCALPHA) {
            src = V9X_VI_BLEND_ONE_MINUS_SRC_ALPHA;
            dst = V9X_VI_BLEND_SRC_ALPHA;
        } else if (!v9x_d3d_vi_factor(draw->src_blend, 1, alpha, &src) ||
                   !v9x_d3d_vi_factor(draw->dst_blend, 0, alpha, &dst)) {
            return V9X_D3D_VI_REFUSE_BLEND;
        }
        switch (draw->blend_op) {
        case 0ul:
        case V9X_R3D_BLENDOP_ADD:
            fcn = 0ul;
            break;
        case V9X_R3D_BLENDOP_SUBTRACT:
            fcn = V9X_VI_BLEND_FCN_SRC_MINUS_DST;
            break;
        case V9X_R3D_BLENDOP_REVSUBTRACT:
            fcn = V9X_VI_BLEND_FCN_DST_MINUS_SRC;
            break;
        case V9X_R3D_BLENDOP_MIN:
            fcn = V9X_VI_BLEND_FCN_MIN;
            src = V9X_VI_BLEND_ONE;
            dst = V9X_VI_BLEND_ONE;
            break;
        case V9X_R3D_BLENDOP_MAX:
            fcn = V9X_VI_BLEND_FCN_MAX;
            src = V9X_VI_BLEND_ONE;
            dst = V9X_VI_BLEND_ONE;
            break;
        default:
            return V9X_D3D_VI_REFUSE_BLEND;
        }
        out->blend_control = v9x_vi_3d_blend(src, dst) |
                             V9X_VI_BLEND_COMB(fcn);
        if (src == V9X_VI_BLEND_CONSTANT_COLOR ||
            src == V9X_VI_BLEND_ONE_MINUS_CONSTANT_COLOR ||
            dst == V9X_VI_BLEND_CONSTANT_COLOR ||
            dst == V9X_VI_BLEND_ONE_MINUS_CONSTANT_COLOR) {
            out->blend_constant = 1ul;
            out->blend_red = v9x_d3d_vi_unorm(draw->blend_factor & 0xfful,
                                              255ul);
            out->blend_green =
                v9x_d3d_vi_unorm((draw->blend_factor >> 8) & 0xfful, 255ul);
            out->blend_blue =
                v9x_d3d_vi_unorm((draw->blend_factor >> 16) & 0xfful, 255ul);
            out->blend_alpha =
                v9x_d3d_vi_unorm((draw->blend_factor >> 24) & 0xfful, 255ul);
        }
    }

    /* The built PS's options: nothing yet, then whatever below needs. */
    for (index = 0ul; index < sizeof(*built); ++index) {
        ((unsigned char *)built)[index] = 0u;
    }
    if (draw->alpha_test_enable != 0ul) {
        if (!v9x_d3d_vi_alpha_compare(draw->alpha_func, &code)) {
            return V9X_D3D_VI_REFUSE_ALPHA_TEST;
        }
        built->alpha_test = 1ul;
        built->alpha_func = code;
        built->alpha_ref = v9x_d3d_vi_unorm(draw->alpha_ref & 0xfful, 255ul);
    }
    /* Fog towards the D3DCOLOR, its B, G, R in memory order. */
    if (draw->fog_enable != 0ul) {
        built->fog = 1ul;
        built->fog_colour[0] = v9x_d3d_vi_unorm(draw->fog_color & 0xfful,
                                                255ul);
        built->fog_colour[1] =
            v9x_d3d_vi_unorm((draw->fog_color >> 8) & 0xfful, 255ul);
        built->fog_colour[2] =
            v9x_d3d_vi_unorm((draw->fog_color >> 16) & 0xfful, 255ul);
    }

    /* Two units: each unit's texture, unit 0's into out and unit 1's
     * into unit1, which the engine turns into the PS's table, then each
     * unit's combine (vi_shader.h). The colour key would need its test on
     * one unit's texel, which the two-unit PS does not make. */
    if (draw->texcoords1 != 0) {
        if (draw->color_key_enable != 0ul &&
            (texture->has_key != 0ul || texture1->has_key != 0ul)) {
            return V9X_D3D_VI_REFUSE_COLOR_KEY;
        }
        for (index = 0ul; index < 2ul; ++index) {
            const V9X_R3D_TEXTURE *sampler =
                index == 0ul ? &draw->texture : &draw->texture1;

            code = v9x_d3d_vi_map_unit(sampler,
                                       index == 0ul ? texture : texture1,
                                       heap_high, heap_low,
                                       index == 0ul ? out : unit1, 0, 0);
            if (code != V9X_D3D_VI_REFUSE_NONE) {
                return code;
            }
            if (!v9x_d3d_vi_combine_ops(sampler->color_op, sampler->alpha_op,
                                        &built->color_op[index],
                                        &built->alpha_op[index])) {
                return V9X_D3D_VI_REFUSE_TEXTURE_OP;
            }
        }
        built->two_units = 1ul;
        built->specular = draw->specular_enable != 0ul ? 1ul : 0ul;
        out->ps_vgprs = V9X_VI_TWO_UNIT_PS_VGPRS;
        out->ps_kill = built->alpha_test;
        *ps = V9X_D3D_VI_PS_BUILT;
        return V9X_D3D_VI_REFUSE_NONE;
    }

    if (draw->texture.object != 0) {
        code = v9x_d3d_vi_map_texture(draw, texture, heap_high, heap_low,
                                      out, ps);
        if (code != V9X_D3D_VI_REFUSE_NONE) {
            return code;
        }
        if (draw->color_key_enable != 0ul && texture->has_key != 0ul) {
            /* A key is a texel value; a DXT block has none to compare. */
            if (V9X_VI_IMG_FORMAT_IS_BC(texture->format)) {
                return V9X_D3D_VI_REFUSE_COLOR_KEY;
            }
            v9x_d3d_vi_key(texture->format, texture->key, built);
        }
        /* DX5 MODULATE on a texture with alpha takes the texel's alpha
         * alone, unless the core says the stage's alpha is the diffuse's.
         * The modulate slot PS multiplies all four channels, which is
         * MODULATEALPHA: Nature's leaves, whose diffuse alpha swings below
         * the alpha test's reference, vanished in two frames of three
         * (docs\issues\2026-11-17-oland-nature-tree-leaves-missing-most-
         * frames.md). The alpha only reaches the picture through the
         * alpha test or a blend, so only those draws take the built PS. */
        if (draw->texture.op == V9X_R3D_TEXOP_MODULATE &&
            texture->has_alpha != 0ul &&
            draw->texture.alpha_diffuse == 0ul) {
            built->alpha_texel = 1ul;
        }
        /* A decal stage the core stated (limits->color_input): the
         * vertex's colour, the texel's alpha alone or times the vertex's.
         * The DX5 op beside it is the default MODULATE and is not read. */
        if (draw->texture.color_op == V9X_R3D_COLOROP_INPUT) {
            if (draw->texture.alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE) {
                built->alpha_texel = 1ul;
            } else if (draw->texture.alpha_op ==
                       V9X_R3D_ABI_ALPHAOP_MODULATE) {
                built->alpha_texel = 0ul;
            } else {
                return V9X_D3D_VI_REFUSE_TEXTURE_OP;
            }
            *ps = V9X_D3D_VI_PS_INPUT;
        }
    } else {
        out->ps_vgprs = 0ul;
    }

    /* Any of the three, DECALALPHA, or a texel alpha that a blend reads:
     * the PS built for this draw, with the op and the specular as the slot
     * shader would have had them. */
    if (built->alpha_test != 0ul || built->fog != 0ul || built->key != 0ul ||
        *ps == V9X_D3D_VI_PS_DECALALPHA || *ps == V9X_D3D_VI_PS_INPUT ||
        (built->alpha_texel != 0ul && draw->blend_enable != 0ul)) {
        built->op = *ps == V9X_D3D_VI_PS_TEXTURE ? V9X_VI_PS_TEXTURE :
                    *ps == V9X_D3D_VI_PS_MODULATE ? V9X_VI_PS_MODULATE :
                    *ps == V9X_D3D_VI_PS_DECALALPHA ? V9X_VI_PS_DECALALPHA :
                    *ps == V9X_D3D_VI_PS_INPUT ? V9X_VI_PS_INPUT :
                    V9X_VI_PS_COLOUR;
        built->specular = draw->specular_enable != 0ul ? 1ul : 0ul;
        out->ps_vgprs = V9X_VI_D3D_PS_BUILT_VGPRS;
        out->ps_kill = built->alpha_test != 0ul || built->key != 0ul ? 1ul
                                                                     : 0ul;
        *ps = V9X_D3D_VI_PS_BUILT;
        return V9X_D3D_VI_REFUSE_NONE;
    }

    /* Specular, which DirectX 5 and 6 enable by default: each PS's
     * variant that adds it, with its VGPRs. */
    if (draw->specular_enable != 0ul) {
        if (*ps == V9X_D3D_VI_PS_GOURAUD) {
            out->ps_vgprs = V9X_VI_GOURAUD_PS_SPECULAR_VGPRS;
        } else if (*ps == V9X_D3D_VI_PS_TEXTURE) {
            out->ps_vgprs = V9X_VI_TEXTURE_PS_SPECULAR_VGPRS;
        } else {
            out->ps_vgprs = V9X_VI_MODULATE_PS_SPECULAR_VGPRS;
        }
        *ps += V9X_D3D_VI_PS_SPECULAR;
    }
    return V9X_D3D_VI_REFUSE_NONE;
}

v9x_u32 v9x_d3d_vi_map_gfx9(struct v9x_vi_tl_draw *out)
{
    v9x_u32 pitch;
    v9x_u32 height;
    v9x_u32 bytes;

    if (out->texture_low != 0ul) {
        /* Cubes and volumes in GFX9's linear layout as
         * v9x_d3d_vi_gfx9_layout places them: a cube's faces and a
         * volume's slices are layers of one chain, which the T#'s TYPE
         * and DEPTH describe (vi_3d.c), so the pitch field is the same
         * as a 2D texture's. DXT in SW_4KB_S: addrlib takes no linear
         * BC texture on GFX9 (Gfx9Lib::ValidateSwModeParams, "isBc &&
         * texture"); placed as its whole chain (v9x_d3d_vi_gfx9_bc_chain),
         * whose last level is MAX_MIP and whose epitch is the pitch
         * field; a DXT cube the same chain six times, a thin 2D array
         * (addrlib's mipChainSlice). A DXT volume would be thick 3D
         * blocks, not ported; the Oland takes none either. Anisotropy
         * stays: GFX9's S# keeps VI's fields (gfx9.json
         * SQ_IMG_SAMP_WORD0, WORD2). */
        if (V9X_VI_IMG_FORMAT_IS_BC(out->texture_format)) {
            v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
            v9x_u32 levels;
            v9x_u32 chain_pitch;
            v9x_u32 field;
            v9x_u32 slice;

            if (out->texture_volume != 0ul ||
                v9x_d3d_vi_gfx9_bc_chain(
                    out->texture_format == V9X_VI_IMG_FORMAT_BC1 ? 8ul
                                                                 : 16ul,
                    out->texture_width, out->texture_height, &levels,
                    offsets, &chain_pitch, &field, &slice) == V9X_FALSE ||
                out->texture_last_level >= levels) {
                return V9X_D3D_VI_REFUSE_TEXTURE_SHAPE;
            }
            out->texture_tile_mode_index = V9X_GFX9_SW_4KB_S;
            out->texture_gfx9 = 1ul;
            out->texture_pitch = field;
            out->texture_max_mip = levels - 1ul;
        } else if (out->texture_tile_mode_index == V9X_VI_TILE_BC) {
            return V9X_D3D_VI_REFUSE_TEXTURE_SHAPE;
        } else {
            out->texture_tile_mode_index = 0ul;
            out->texture_gfx9 = 1ul;
        }
        /* A linear chain: the T#'s pitch field holds its rows, addrlib's
         * epitchIsHeight for a linear surface of more than one level
         * (Mesa ac_surface.c: epitch = mipChainHeight - 1), each level
         * half the last rounded up, as v9x_d3d_vi_gfx9_linear_chain
         * places them. */
        if (out->texture_last_level != 0ul &&
            !V9X_VI_IMG_FORMAT_IS_BC(out->texture_format)) {
            v9x_u32 rows = 0ul;
            v9x_u32 level_height = out->texture_height;
            v9x_u32 level;

            for (level = 0ul; level <= out->texture_last_level; ++level) {
                rows += level_height;
                level_height = (level_height >> 1) + (level_height & 1ul);
            }
            out->texture_pitch = rows;
        }
    }
    if (out->depth_low != 0ul) {
        if (v9x_gfx9_zorder_surface(out->depth_32 != 0ul ? 2ul : 1ul,
                                    out->depth_pitch, out->depth_height,
                                    &pitch, &height, &bytes) == V9X_FALSE ||
            pitch != out->depth_pitch) {
            return V9X_D3D_VI_REFUSE_DEPTH_SURFACE;
        }
        out->depth_height = height;
        /* A D24S8's stencil plane where d3d_vi.c places it on GFX9:
         * after the SW_4KB_Z depth's whole blocks (gfx9_zorder.h). */
        if (out->stencil_low != 0ul) {
            v9x_u32 stencil_offset;
            v9x_u32 stencil_pitch;
            v9x_u32 stencil_total;

            if (out->depth_32 == 0ul ||
                v9x_gfx9_zorder_stencil(out->depth_pitch, out->depth_height,
                                        &stencil_offset, &stencil_pitch,
                                        &stencil_total) == V9X_FALSE) {
                return V9X_D3D_VI_REFUSE_STENCIL;
            }
            out->stencil_low = out->depth_low + stencil_offset;
        }
    }
    return V9X_D3D_VI_REFUSE_NONE;
}

/* addrlib's linear pitch alignment on GFX9, in bytes. */
#define V9X_D3D_VI_GFX9_LINEAR_ALIGN 256ul

v9x_u32 v9x_d3d_vi_gfx9_linear_chain(v9x_u32 bytes, v9x_u32 width,
                                     v9x_u32 height, v9x_u32 levels,
                                     v9x_u32 *offsets, v9x_u32 *pitches,
                                     v9x_u32 *total)
{
    v9x_u32 pitch;
    v9x_u32 rows = 0ul;
    v9x_u32 level;

    if ((bytes != 1ul && bytes != 2ul && bytes != 4ul && bytes != 8ul &&
         bytes != 16ul) ||
        width == 0ul || height == 0ul || levels == 0ul ||
        levels > V9X_VI_MIP_LEVELS_MAX) {
        return V9X_FALSE;
    }
    pitch = (width * bytes + V9X_D3D_VI_GFX9_LINEAR_ALIGN - 1ul) &
            ~(V9X_D3D_VI_GFX9_LINEAR_ALIGN - 1ul);
    for (level = 0ul; level < levels; ++level) {
        offsets[level] = pitch * rows;
        pitches[level] = pitch;
        rows += height;
        height = (height >> 1) + (height & 1ul);
    }
    *total = pitch * rows;
    return V9X_TRUE;
}

v9x_u32 v9x_d3d_vi_gfx9_bc_chain(v9x_u32 block_bytes, v9x_u32 width,
                                 v9x_u32 height, v9x_u32 *levels,
                                 v9x_u32 *offsets, v9x_u32 *chain_pitch,
                                 v9x_u32 *pitch_field, v9x_u32 *slice_bytes)
{
    v9x_u32 longest = width > height ? width : height;
    v9x_u32 bytes_log2;

    if (block_bytes == 8ul) {
        bytes_log2 = 3ul;
    } else if (block_bytes == 16ul) {
        bytes_log2 = 4ul;
    } else {
        return V9X_FALSE;
    }
    /* Every level the texel edges allow, as Direct3D counts a full chain;
     * addrlib takes the count with the edges in blocks. */
    *levels = 1ul;
    while (longest > 1ul && *levels < V9X_VI_MIP_LEVELS_MAX) {
        longest >>= 1;
        ++*levels;
    }
    return v9x_gfx9_standard_chain(bytes_log2, (width + 3ul) / 4ul,
                                   (height + 3ul) / 4ul, *levels, offsets,
                                   chain_pitch, pitch_field, slice_bytes);
}

v9x_u32 v9x_d3d_vi_gfx9_cube_layout(v9x_u32 bytes, v9x_u32 side,
                                    v9x_u32 levels, v9x_u32 *offsets,
                                    v9x_u32 *slices, v9x_u32 *pitches,
                                    v9x_u32 *total)
{
    v9x_u32 offset = 0ul;
    v9x_u32 level;

    if (levels == 0ul || levels > V9X_VI_MIP_LEVELS_MAX) {
        return V9X_FALSE;
    }
    for (level = 0ul; level < levels; ++level) {
        v9x_u32 edge = (side >> level) != 0ul ? side >> level : 1ul;
        v9x_u32 one_offset;

        if (side == 0ul ||
            v9x_d3d_vi_gfx9_linear_chain(bytes, edge, edge, 1ul, &one_offset,
                                         &pitches[level], &slices[level]) ==
                V9X_FALSE) {
            return V9X_FALSE;
        }
        offsets[level] = offset;
        offset += slices[level] * V9X_VI_CUBE_FACES;
    }
    *total = offset;
    return V9X_TRUE;
}

v9x_u32 v9x_d3d_vi_gfx9_layout(v9x_u32 bytes, v9x_u32 width,
                               v9x_u32 height, v9x_u32 layers,
                               v9x_u32 levels, v9x_u32 *offsets,
                               v9x_u32 *pitches, v9x_u32 *layer_bytes,
                               v9x_u32 *total)
{
    if (layers == 0ul) {
        return V9X_FALSE;
    }
    if (v9x_d3d_vi_gfx9_linear_chain(bytes, width, height, levels, offsets,
                                     pitches, layer_bytes) == V9X_FALSE) {
        return V9X_FALSE;
    }
    *total = *layer_bytes * layers;
    return V9X_TRUE;
}
