/*
 * The neutral draw description to Evergreen batch state; see d3d_eg_map.h.
 * The register words are eg_3d.c's; the factor, function and filter codes
 * are evergreend.h's.
 */
#include "d3d_eg_map.h"
#include "velocity9x/eg_shader.h"

#define V9X_D3D_EG_ALPHA_REF_MASK 0xfful
/*
 * The polygon offset's units, GCN's (d3d_vi_map.c, measured there): the
 * slope scale times 16; the constant in the format's own steps, with the
 * depth's bits negated as a byte. Mesa scales both chips' alike.
 */
#define V9X_D3D_EG_POLY_SCALE    16.0f
#define V9X_D3D_EG_Z16_STEPS     65536.0f
#define V9X_D3D_EG_Z16_NEG_BITS  0xf0ul
#define V9X_D3D_EG_Z24_STEPS     16777216.0f
#define V9X_D3D_EG_Z24_NEG_BITS  0xe8ul
/* A level's bias: the sampler's 5.8 fixed point, held to what Mesa allows. */
#define V9X_D3D_EG_LOD_BIAS_LIMIT 16.0f
#define V9X_D3D_EG_LOD_BIAS_ONE   256.0f
#define V9X_D3D_EG_LOD_BIAS_MASK  0x3ffful
/* The border colours the sampler has itself, as D3DCOLORs. */
#define V9X_D3D_EG_BORDER_TRANS_BLACK  0x00000000ul
#define V9X_D3D_EG_BORDER_OPAQUE_BLACK 0xff000000ul
#define V9X_D3D_EG_BORDER_OPAQUE_WHITE 0xfffffffful

static float v9x_d3d_eg_float(v9x_u32 bits)
{
    union {
        float value;
        v9x_u32 bits;
    } converted;

    converted.bits = bits;
    return converted.value;
}

static v9x_u32 v9x_d3d_eg_bits(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } converted;

    converted.value = value;
    return converted.bits;
}

/* The nearest whole number, by the FPU's own store: the HAL links with no
 * runtime, and a cast would call Watcom's (d3d_vi_map.c's). */
#ifdef __WATCOMC__
static long v9x_d3d_eg_to_long(float value);
#pragma aux v9x_d3d_eg_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long v9x_d3d_eg_to_long(float value)
{
    return (long)value;
}
#endif

/* D3DTSS_MIPMAPLODBIAS's float as the sampler's; a NaN is no bias. */
static v9x_u32 v9x_d3d_eg_lod_bias(v9x_u32 bits)
{
    float bias = v9x_d3d_eg_float(bits);

    if (!(bias >= -V9X_D3D_EG_LOD_BIAS_LIMIT)) {
        bias = bias < 0.0f ? -V9X_D3D_EG_LOD_BIAS_LIMIT : 0.0f;
    }
    if (bias > V9X_D3D_EG_LOD_BIAS_LIMIT) {
        bias = V9X_D3D_EG_LOD_BIAS_LIMIT;
    }
    return (v9x_u32)v9x_d3d_eg_to_long(bias * V9X_D3D_EG_LOD_BIAS_ONE) &
           V9X_D3D_EG_LOD_BIAS_MASK;
}

/* A D3DCOLOR as four floats' bits, blue first, as it lies in memory. */
static void v9x_d3d_eg_color(v9x_u32 color, v9x_u32 *out)
{
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        out[c] = v9x_eg_unorm_float_bits((color >> (8ul * c)) & 0xfful,
                                         255ul);
    }
}

/* D3DTSS_MAXANISOTROPY's ratio as the sampler's: 0 below 2, then the
 * largest power of two at or below it, 2x 1 to 16x 4. */
static v9x_u32 v9x_d3d_eg_aniso(v9x_u32 ratio)
{
    v9x_u32 code = 0ul;

    while (code < 4ul && ratio >= (2ul << code)) {
        ++code;
    }
    return code;
}

/* Direct3D's compare functions, NEVER to ALWAYS, are the chip's ZFUNC and
 * ALPHA_FUNC codes plus one. */
static int v9x_d3d_eg_compare(v9x_u32 func, v9x_u32 *code)
{
    if (func < V9X_R3D_CMP_NEVER || func > V9X_R3D_CMP_ALWAYS) {
        return 0;
    }
    *code = func - V9X_R3D_CMP_NEVER;
    return 1;
}

/* D3DSTENCILOP_KEEP to _DECR as the DB's. */
static int v9x_d3d_eg_stencil_op(v9x_u32 op, v9x_u32 *code)
{
    static const v9x_u32 ops[8] = {
        V9X_EG_STENCIL_KEEP, V9X_EG_STENCIL_ZERO, V9X_EG_STENCIL_REPLACE,
        V9X_EG_STENCIL_INCR, V9X_EG_STENCIL_DECR, V9X_EG_STENCIL_INVERT,
        V9X_EG_STENCIL_INCR_WRAP, V9X_EG_STENCIL_DECR_WRAP
    };

    if (op < V9X_R3D_STENCILOP_KEEP || op > V9X_R3D_STENCILOP_DECR) {
        return 0;
    }
    *code = ops[op - V9X_R3D_STENCILOP_KEEP];
    return 1;
}

/* One face's test and operations as DB_DEPTH_CONTROL's bits. */
static int v9x_d3d_eg_stencil_face(v9x_u32 back, v9x_u32 func, v9x_u32 fail,
                                   v9x_u32 zfail, v9x_u32 pass,
                                   v9x_u32 *control)
{
    if (!v9x_d3d_eg_compare(func, &func) ||
        !v9x_d3d_eg_stencil_op(fail, &fail) ||
        !v9x_d3d_eg_stencil_op(zfail, &zfail) ||
        !v9x_d3d_eg_stencil_op(pass, &pass)) {
        return 0;
    }
    *control |= v9x_eg_3d_stencil(back, func, fail, zfail, pass);
    return 1;
}

/* The stencil test onto a state whose depth buffer is bound. Direct3D's
 * front face is the clockwise one, the default state's. */
static v9x_u32 v9x_d3d_eg_map_stencil(const V9X_R3D_DRAW *draw,
                                      struct v9x_eg_3d_state *state)
{
    const V9X_R3D_STENCIL *s = &draw->stencil;

    if (state->depth_32 == 0ul ||
        !v9x_d3d_eg_stencil_face(0ul, s->func, s->fail, s->zfail, s->pass,
                                 &state->depth_control) ||
        (s->two_sided != 0ul &&
         !v9x_d3d_eg_stencil_face(1ul, s->ccw_func, s->ccw_fail,
                                  s->ccw_zfail, s->ccw_pass,
                                  &state->depth_control))) {
        return V9X_D3D_EG_REFUSE_STENCIL;
    }
    state->has_stencil = 1ul;
    state->stencil_gpu = state->depth_gpu +
                         V9X_D3D_EG_STENCIL_OFFSET(draw->depth.pitch,
                                                   state->depth_height);
    state->stencil_ref = s->ref & 0xfful;
    state->stencil_mask = s->mask & 0xfful;
    state->stencil_write_mask = s->write_mask & 0xfful;
    return V9X_D3D_EG_REFUSE_NONE;
}

/*
 * Direct3D's blend factors to the CB's. An A8R8G8B8 target (alpha) keeps the
 * alpha drawn into it. RGB565 has none, and an XRGB8888 target's top byte is
 * whatever was last written, so there destination alpha is the 1 Direct3D
 * gives such a target. SRCALPHASAT is a source factor only, and BOTH* are
 * the caller's.
 */
static int v9x_d3d_eg_factor(v9x_u32 factor, int source, v9x_u32 alpha,
                             v9x_u32 *code)
{
    switch (factor) {
    case V9X_R3D_BLEND_DESTALPHA:
        *code = alpha != 0ul ? V9X_EG_BLEND_DST_ALPHA : V9X_EG_BLEND_ONE;
        return 1;
    case V9X_R3D_BLEND_INVDESTALPHA:
        *code = alpha != 0ul ? V9X_EG_BLEND_ONE_MINUS_DST_ALPHA
                             : V9X_EG_BLEND_ZERO;
        return 1;
    case V9X_R3D_BLEND_BLENDFACTOR:
        *code = V9X_EG_BLEND_CONSTANT;
        return 1;
    case V9X_R3D_BLEND_INVBLENDFACTOR:
        *code = V9X_EG_BLEND_ONE_MINUS_CONSTANT;
        return 1;
    case V9X_R3D_BLEND_ZERO:
        *code = V9X_EG_BLEND_ZERO;
        return 1;
    case V9X_R3D_BLEND_ONE:
        *code = V9X_EG_BLEND_ONE;
        return 1;
    case V9X_R3D_BLEND_SRCCOLOR:
        *code = V9X_EG_BLEND_SRC_COLOR;
        return 1;
    case V9X_R3D_BLEND_INVSRCCOLOR:
        *code = V9X_EG_BLEND_ONE_MINUS_SRC_COLOR;
        return 1;
    case V9X_R3D_BLEND_SRCALPHA:
        *code = V9X_EG_BLEND_SRC_ALPHA;
        return 1;
    case V9X_R3D_BLEND_INVSRCALPHA:
        *code = V9X_EG_BLEND_ONE_MINUS_SRC_ALPHA;
        return 1;
    case V9X_R3D_BLEND_DESTCOLOR:
        *code = V9X_EG_BLEND_DST_COLOR;
        return 1;
    case V9X_R3D_BLEND_INVDESTCOLOR:
        *code = V9X_EG_BLEND_ONE_MINUS_DST_COLOR;
        return 1;
    case V9X_R3D_BLEND_SRCALPHASAT:
        if (source) {
            *code = V9X_EG_BLEND_SRC_ALPHA_SATURATE;
            return 1;
        }
        return 0;
    }
    return 0;
}

/* Whether the target is an A8R8G8B8, whose alpha is the application's. */
static v9x_u32 v9x_d3d_eg_target_alpha(const V9X_R3D_DRAW *draw)
{
    return draw->target_alpha != 0ul &&
           draw->target.format == V9X_R3D_FORMAT_XRGB8888 ? 1ul : 0ul;
}

/* The draw's blending. MIN and MAX take the two colours unscaled, so their
 * factors are ONE, as Mesa sets them; BOTHSRCALPHA and BOTHINVSRCALPHA as
 * the source set the destination's too (d3d9types.h). */
static int v9x_d3d_eg_map_blend(const V9X_R3D_DRAW *draw,
                                struct v9x_eg_3d_state *state)
{
    v9x_u32 comb = V9X_EG_COMB_ADD;
    v9x_u32 alpha = v9x_d3d_eg_target_alpha(draw);
    v9x_u32 src;
    v9x_u32 dst;

    if (draw->src_blend == V9X_R3D_BLEND_BOTHSRCALPHA) {
        src = V9X_EG_BLEND_SRC_ALPHA;
        dst = V9X_EG_BLEND_ONE_MINUS_SRC_ALPHA;
    } else if (draw->src_blend == V9X_R3D_BLEND_BOTHINVSRCALPHA) {
        src = V9X_EG_BLEND_ONE_MINUS_SRC_ALPHA;
        dst = V9X_EG_BLEND_SRC_ALPHA;
    } else if (!v9x_d3d_eg_factor(draw->src_blend, 1, alpha, &src) ||
               !v9x_d3d_eg_factor(draw->dst_blend, 0, alpha, &dst)) {
        return 0;
    }
    switch (draw->blend_op) {
    case 0ul:       /* not stated: every caller but Direct3D's */
    case V9X_R3D_BLENDOP_ADD:
        break;
    case V9X_R3D_BLENDOP_SUBTRACT:
        comb = V9X_EG_COMB_SRC_MINUS_DST;
        break;
    case V9X_R3D_BLENDOP_REVSUBTRACT:
        comb = V9X_EG_COMB_DST_MINUS_SRC;
        break;
    case V9X_R3D_BLENDOP_MIN:
    case V9X_R3D_BLENDOP_MAX:
        comb = draw->blend_op == V9X_R3D_BLENDOP_MIN ? V9X_EG_COMB_MIN
                                                     : V9X_EG_COMB_MAX;
        src = V9X_EG_BLEND_ONE;
        dst = V9X_EG_BLEND_ONE;
        break;
    default:
        return 0;
    }
    state->blend_control = v9x_eg_3d_blend(1ul, src, dst) |
                           v9x_eg_3d_blend_comb(comb);
    if (src == V9X_EG_BLEND_CONSTANT ||
        src == V9X_EG_BLEND_ONE_MINUS_CONSTANT ||
        dst == V9X_EG_BLEND_CONSTANT ||
        dst == V9X_EG_BLEND_ONE_MINUS_CONSTANT) {
        state->blend_constant = 1ul;
        v9x_d3d_eg_color(draw->blend_factor, state->blend_color);
    }
    return 1;
}

/*
 * Direct3D's filters as the filter within a level and the filter between
 * levels: MIPNEAREST point and nearest level, MIPLINEAR bilinear and
 * nearest level, LINEARMIPNEAREST point between two levels,
 * LINEARMIPLINEAR trilinear (the r128 engine reads them the same way, after
 * Mesa). A magnification filter is NEAREST or LINEAR, with no mip filter.
 */
static int v9x_d3d_eg_filter(v9x_u32 filter, int magnify, v9x_u32 *bilinear,
                             v9x_u32 *mip)
{
    *mip = V9X_EG_MIP_NONE;
    switch (filter) {
    case V9X_R3D_FILTER_NEAREST:
        *bilinear = 0ul;
        return 1;
    case V9X_R3D_FILTER_LINEAR:
        *bilinear = 1ul;
        return 1;
    case V9X_R3D_FILTER_MIPNEAREST:
        *bilinear = 0ul;
        *mip = V9X_EG_MIP_POINT;
        return !magnify;
    case V9X_R3D_FILTER_MIPLINEAR:
        *bilinear = 1ul;
        *mip = V9X_EG_MIP_POINT;
        return !magnify;
    case V9X_R3D_FILTER_LINEARMIPNEAREST:
        *bilinear = 0ul;
        *mip = V9X_EG_MIP_LINEAR;
        return !magnify;
    case V9X_R3D_FILTER_LINEARMIPLINEAR:
        *bilinear = 1ul;
        *mip = V9X_EG_MIP_LINEAR;
        return !magnify;
    }
    return 0;
}

static int v9x_d3d_eg_address(v9x_u32 address, v9x_u32 *clamp)
{
    switch (address) {
    case V9X_R3D_ADDRESS_WRAP:
        *clamp = V9X_EG_TEX_WRAP;
        return 1;
    case V9X_R3D_ADDRESS_MIRROR:
        *clamp = V9X_EG_TEX_MIRROR;
        return 1;
    case V9X_R3D_ADDRESS_CLAMP:
        *clamp = V9X_EG_TEX_CLAMP_LAST_TEXEL;
        return 1;
    case V9X_R3D_ADDRESS_BORDER:
        *clamp = V9X_EG_TEX_CLAMP_BORDER;
        return 1;
    case V9X_R3D_ADDRESS_MIRRORONCE:
        *clamp = V9X_EG_TEX_MIRROR_ONCE;
        return 1;
    }
    return 0;
}

/*
 * Direct3D's DX5 texture blends to a pixel shader. DECAL and COPY take the
 * texel's colour and alpha (REPLACE). MODULATEALPHA multiplies colour and
 * alpha (MODULATE). MODULATE takes the texel's alpha when the texture has
 * one and the vertex's otherwise: without alpha the sampler reads alpha as
 * 1 and the product is the vertex's; with it, the product differs from
 * Direct3D only where the vertex's alpha is below 1. DECALALPHA, ADD and
 * the mask forms are not built.
 */
static int v9x_d3d_eg_op(v9x_u32 op, v9x_u32 *shader_op)
{
    switch (op) {
    case V9X_R3D_TEXOP_DECAL:
    case V9X_R3D_TEXOP_COPY:
        *shader_op = V9X_EG_D3D_OP_REPLACE;
        return 1;
    case V9X_R3D_TEXOP_MODULATE:
    case V9X_R3D_TEXOP_MODULATEALPHA:
        *shader_op = V9X_EG_D3D_OP_MODULATE;
        return 1;
    }
    return 0;
}

/*
 * A colour key in its texture's format as the floats the sampler returns
 * for B, G and R: each field's value over its maximum. The tolerance is
 * half a step of the finest of the three, so a texel the sampler read
 * point-for-point matches exactly one key. A 1555 or 4444 key's alpha is
 * not compared: Direct3D keys on colour.
 */
static void v9x_d3d_eg_key(v9x_u32 format, v9x_u32 key, V9X_D3D_EG_LIT *lit)
{
    v9x_u32 shift_g;
    v9x_u32 shift_r;
    v9x_u32 max_b;
    v9x_u32 max_g;
    v9x_u32 max_r;

    switch (format) {
    case V9X_EG_COLOR_5_6_5:
        shift_g = 5ul;
        shift_r = 11ul;
        max_b = 31ul;
        max_g = 63ul;
        max_r = 31ul;
        break;
    case V9X_EG_COLOR_1_5_5_5:
        shift_g = 5ul;
        shift_r = 10ul;
        max_b = 31ul;
        max_g = 31ul;
        max_r = 31ul;
        break;
    case V9X_EG_COLOR_4_4_4_4:
        shift_g = 4ul;
        shift_r = 8ul;
        max_b = 15ul;
        max_g = 15ul;
        max_r = 15ul;
        break;
    case V9X_EG_COLOR_8_8_8_8:
        shift_g = 8ul;
        shift_r = 16ul;
        max_b = 255ul;
        max_g = 255ul;
        max_r = 255ul;
        break;
    default:
        return;
    }
    lit->color_key = 1ul;
    lit->key[0] = v9x_eg_unorm_float_bits(key & max_b, max_b);
    lit->key[1] = v9x_eg_unorm_float_bits((key >> shift_g) & max_g, max_g);
    lit->key[2] = v9x_eg_unorm_float_bits((key >> shift_r) & max_r, max_r);
    lit->key_tolerance = v9x_eg_unorm_float_bits(1ul, 2ul * max_g);
}

/* A float's bits for ref / 255, the SX's alpha reference. */
static v9x_u32 v9x_d3d_eg_alpha_ref(v9x_u32 ref)
{
    return v9x_d3d_eg_bits(
        (float)(long)(ref & V9X_D3D_EG_ALPHA_REF_MASK) / 255.0f);
}

/* The colour past the edges, for a sampler with a border address: one of
 * the sampler's three, or its own, red first. */
static void v9x_d3d_eg_border(v9x_u32 color, struct v9x_eg_3d_texture *unit)
{
    v9x_u32 type = V9X_EG_BORDER_REGISTER;
    v9x_u32 blue;

    if (color == V9X_D3D_EG_BORDER_TRANS_BLACK) {
        type = V9X_EG_BORDER_TRANS_BLACK;
    } else if (color == V9X_D3D_EG_BORDER_OPAQUE_BLACK) {
        type = V9X_EG_BORDER_OPAQUE_BLACK;
    } else if (color == V9X_D3D_EG_BORDER_OPAQUE_WHITE) {
        type = V9X_EG_BORDER_OPAQUE_WHITE;
    }
    unit->sampler_word0 |= v9x_eg_3d_sampler_border(type);
    v9x_d3d_eg_color(color, unit->border);
    blue = unit->border[0];
    unit->border[0] = unit->border[2];
    unit->border[2] = blue;
}

/* One unit's texture as the builder takes it, whatever is done with the
 * texel. A signed one, a cube or a volume is the caller's to refuse. */
static v9x_u32 v9x_d3d_eg_map_unit(const V9X_R3D_TEXTURE *sampler,
                                   const V9X_D3D_EG_TEXTURE *texture,
                                   v9x_u32 heap_gpu,
                                   struct v9x_eg_3d_texture *unit)
{
    v9x_u32 mag;
    v9x_u32 min;
    v9x_u32 mip;
    v9x_u32 u;
    v9x_u32 v;

    if (texture == 0 || texture->format == V9X_D3D_EG_TEXTURE_UNKNOWN) {
        return V9X_D3D_EG_REFUSE_TEXTURE_FORMAT;
    }
    if (texture->width == 0ul || texture->height == 0ul ||
        texture->width > V9X_D3D_EG_TEXTURE_SIDE_MAX ||
        texture->height > V9X_D3D_EG_TEXTURE_SIDE_MAX ||
        texture->pitch_texels < texture->width ||
        v9x_eg_3d_texture_pitch(texture->format, texture->pitch_texels) !=
            texture->pitch_texels ||
        ((heap_gpu + texture->offset) &
         (V9X_D3D_EG_SURFACE_ALIGN - 1ul)) != 0ul) {
        return V9X_D3D_EG_REFUSE_TEXTURE_SHAPE;
    }
    /* The cylindrical WRAPU/WRAPV states have no sampler function. An axis
     * whose own address is stated has that in place of the shared one. */
    if (sampler->wrap_u != 0ul || sampler->wrap_v != 0ul ||
        !v9x_d3d_eg_address(sampler->address_u != 0ul ? sampler->address_u :
                                                        sampler->address,
                            &u) ||
        !v9x_d3d_eg_address(sampler->address_v != 0ul ? sampler->address_v :
                                                        sampler->address,
                            &v)) {
        return V9X_D3D_EG_REFUSE_TEXTURE_ADDRESS;
    }
    if (!v9x_d3d_eg_filter(sampler->mag_filter, 1, &mag, &mip) ||
        !v9x_d3d_eg_filter(sampler->min_filter, 0, &min, &mip)) {
        return V9X_D3D_EG_REFUSE_TEXTURE_FILTER;
    }
    /* A chain is sampled across its levels under a mip filter; one level,
     * or a plain filter, reads level 0 alone. */
    if (texture->levels > 1ul && mip != V9X_EG_MIP_NONE) {
        unit->levels = texture->levels;
        unit->mip_gpu = heap_gpu + texture->mip_offset;
        unit->mip_filter = mip;
    } else {
        unit->levels = 1ul;
        unit->mip_gpu = 0ul;
        unit->mip_filter = V9X_EG_MIP_NONE;
    }
    unit->gpu = heap_gpu + texture->offset;
    unit->width = texture->width;
    unit->height = texture->height;
    unit->pitch = texture->pitch_texels;
    unit->format = texture->format;
    unit->opaque = texture->has_alpha == 0ul ? 1ul : 0ul;
    unit->snorm = texture->snorm;
    unit->cube = texture->cube;
    unit->depth = texture->depth;
    /* The CUBE instruction's coordinates are a face's own: a filter at its
     * edge takes the last texel, not the opposite edge's. */
    if (texture->cube != 0ul) {
        u = V9X_EG_TEX_CLAMP_LAST_TEXEL;
        v = V9X_EG_TEX_CLAMP_LAST_TEXEL;
    }
    unit->sampler_word0 = v9x_eg_3d_sampler(mag, min, u, v) |
                          v9x_eg_3d_sampler_aniso(
                              v9x_d3d_eg_aniso(sampler->anisotropy));
    /* Direct3D's third axis has no state of its own here: as the first. */
    if (texture->depth != 0ul) {
        unit->sampler_word0 = (unit->sampler_word0 & ~0x1c0ul) | (u << 6);
    }
    unit->lod_bias = v9x_d3d_eg_lod_bias(sampler->lod_bias);
    if (u == V9X_EG_TEX_CLAMP_BORDER || v == V9X_EG_TEX_CLAMP_BORDER) {
        v9x_d3d_eg_border(sampler->border, unit);
    }
    return V9X_D3D_EG_REFUSE_NONE;
}

static v9x_u32 v9x_d3d_eg_map_texture(const V9X_R3D_DRAW *draw,
                                      const V9X_D3D_EG_TEXTURE *texture,
                                      v9x_u32 heap_gpu,
                                      struct v9x_eg_3d_state *state,
                                      v9x_u32 *ps_slot)
{
    struct v9x_eg_3d_texture unit;
    v9x_u32 shader_op;
    v9x_u32 reason;

    reason = v9x_d3d_eg_map_unit(&draw->texture, texture, heap_gpu, &unit);
    if (reason != V9X_D3D_EG_REFUSE_NONE) {
        return reason;
    }
    if (unit.snorm != 0ul) {
        return V9X_D3D_EG_REFUSE_TEXTURE_FORMAT;
    }
    if (unit.cube != 0ul || unit.depth != 0ul) {
        return V9X_D3D_EG_REFUSE_TEXTURE_SHAPE;
    }
    if (!v9x_d3d_eg_op(draw->texture.op, &shader_op)) {
        return V9X_D3D_EG_REFUSE_TEXTURE_OP;
    }
    state->has_texture = 1ul;
    state->texture_gpu = unit.gpu;
    state->texture_width = unit.width;
    state->texture_height = unit.height;
    state->texture_pitch = unit.pitch;
    state->texture_format = unit.format;
    state->texture_opaque = unit.opaque;
    state->sampler_word0 = unit.sampler_word0;
    state->lod_bias = unit.lod_bias;
    if (((unit.sampler_word0 >> 20) & 3ul) == V9X_EG_BORDER_REGISTER) {
        /* These shaders have blue in x, and the border's colour is not
         * swizzled with the texel's. */
        state->border[0] = unit.border[2];
        state->border[1] = unit.border[1];
        state->border[2] = unit.border[0];
        state->border[3] = unit.border[3];
    }
    state->texture_levels = unit.levels;
    state->texture_mip_gpu = unit.mip_gpu;
    state->mip_filter = unit.mip_filter;
    state->vs_gprs = 3ul;
    state->ps_gprs = 2ul;
    state->interpolants = 2ul;
    *ps_slot = V9X_EG_SLOT_PS_FIRST + shader_op;
    return V9X_D3D_EG_REFUSE_NONE;
}

/*
 * The state cleared, then what every draw has whatever its shaders: the
 * target, the scissor and write mask, depth, blend and the alpha test.
 */
static v9x_u32 v9x_d3d_eg_map_output(const V9X_R3D_DRAW *draw,
                                     v9x_u32 heap_gpu, v9x_u32 depth_bytes,
                                     struct v9x_eg_3d_state *state)
{
    unsigned char *bytes = (unsigned char *)state;
    v9x_u32 bytes_per_pixel;
    v9x_u32 index;
    v9x_u32 code;

    for (index = 0ul; index < sizeof(*state); ++index) {
        bytes[index] = 0u;
    }

    /* The target: RGB565 or XRGB8888, linear general, its pitch a whole
     * number of 8-pixel tiles and its base on 256 bytes. */
    if (draw->target.format == V9X_R3D_FORMAT_RGB565) {
        bytes_per_pixel = 2ul;
        state->target_format = V9X_EG_COLOR_5_6_5;
    } else if (draw->target.format == V9X_R3D_FORMAT_XRGB8888) {
        /* The X byte is not the application's to have drawn: alpha
         * writes off, as Gen3's (V9XD32 at 32 bpp). */
        bytes_per_pixel = 4ul;
        state->target_format = V9X_EG_COLOR_8_8_8_8;
    } else {
        return V9X_D3D_EG_REFUSE_TARGET;
    }
    if (draw->target.width == 0ul || draw->target.height == 0ul ||
        (draw->target.pitch % (8ul * bytes_per_pixel)) != 0ul ||
        draw->target.pitch / bytes_per_pixel < draw->target.width ||
        ((heap_gpu + draw->target.offset) &
         (V9X_D3D_EG_SURFACE_ALIGN - 1ul)) != 0ul) {
        return V9X_D3D_EG_REFUSE_TARGET;
    }
    state->target_gpu = heap_gpu + draw->target.offset;
    state->target_pitch = draw->target.pitch / bytes_per_pixel;
    state->target_height = draw->target.height;
    state->scissor_right = draw->target.width;
    state->scissor_bottom = draw->target.height;

    /* An explicit draw's scissor must be a non-empty rectangle inside the
     * target; one that is not goes to the fallback rather than be clamped.
     * Its write mask names the channels written. */
    if (draw->explicit_state != 0ul) {
        if (draw->scissor_left >= draw->scissor_right ||
            draw->scissor_top >= draw->scissor_bottom ||
            draw->scissor_right > draw->target.width ||
            draw->scissor_bottom > draw->target.height) {
            return V9X_D3D_EG_REFUSE_EXPLICIT;
        }
        state->scissor_left = draw->scissor_left;
        state->scissor_top = draw->scissor_top;
        state->scissor_right = draw->scissor_right;
        state->scissor_bottom = draw->scissor_bottom;
        if ((draw->write_mask & V9X_D3D_EG_WRITE_RED) == 0ul) {
            state->masked_channels |= V9X_EG_CHANNEL_RED;
        }
        if ((draw->write_mask & V9X_D3D_EG_WRITE_GREEN) == 0ul) {
            state->masked_channels |= V9X_EG_CHANNEL_GREEN;
        }
        if ((draw->write_mask & V9X_D3D_EG_WRITE_BLUE) == 0ul) {
            state->masked_channels |= V9X_EG_CHANNEL_BLUE;
        }
    }

    /* COLORWRITEENABLE's channels left alone. Alpha is written only to an
     * A8R8G8B8 target. */
    if (v9x_d3d_eg_target_alpha(draw) != 0ul &&
        (draw->color_write_off & V9X_D3D_EG_WRITE_ALPHA) == 0ul) {
        state->write_alpha = 1ul;
    }
    if ((draw->color_write_off & V9X_D3D_EG_WRITE_RED) != 0ul) {
        state->masked_channels |= V9X_EG_CHANNEL_RED;
    }
    if ((draw->color_write_off & V9X_D3D_EG_WRITE_GREEN) != 0ul) {
        state->masked_channels |= V9X_EG_CHANNEL_GREEN;
    }
    if ((draw->color_write_off & V9X_D3D_EG_WRITE_BLUE) != 0ul) {
        state->masked_channels |= V9X_EG_CHANNEL_BLUE;
    }

    /* Depth, when it or the stencil is enabled and bound: Z16 or Z24 as
     * d3d_eg.c places it, rows padded to the tile. With neither the DB has
     * no buffer and neither tests nor writes; with the stencil alone the
     * depth always passes and is not written, Direct3D's ZENABLE FALSE. */
    if ((draw->depth_enable != 0ul || draw->stencil.enable != 0ul) &&
        draw->depth.object != 0 && draw->depth.pitch != 0ul) {
        if ((depth_bytes != 2ul && depth_bytes != 4ul) ||
            (draw->depth.pitch %
             (V9X_D3D_EG_DEPTH_TILE_PIXELS * depth_bytes)) != 0ul ||
            draw->depth.pitch / depth_bytes < draw->target.width ||
            draw->depth.height < draw->target.height ||
            ((heap_gpu + draw->depth.offset) &
             (V9X_D3D_EG_SURFACE_ALIGN - 1ul)) != 0ul) {
            return V9X_D3D_EG_REFUSE_DEPTH_SURFACE;
        }
        if (!v9x_d3d_eg_compare(draw->depth_func, &code)) {
            return V9X_D3D_EG_REFUSE_DEPTH_FUNC;
        }
        state->has_depth = 1ul;
        state->depth_gpu = heap_gpu + draw->depth.offset;
        state->depth_32 = depth_bytes == 4ul ? 1ul : 0ul;
        state->depth_pitch = draw->depth.pitch / depth_bytes;
        state->depth_height =
            (draw->depth.height + V9X_D3D_EG_DEPTH_TILE_ROWS - 1ul) &
            ~(V9X_D3D_EG_DEPTH_TILE_ROWS - 1ul);
        if (draw->depth_enable != 0ul) {
            state->depth_control =
                v9x_eg_3d_depth_control(1ul, draw->depth_write, code);
        }
        if (draw->stencil.enable != 0ul) {
            code = v9x_d3d_eg_map_stencil(draw, state);
            if (code != V9X_D3D_EG_REFUSE_NONE) {
                return code;
            }
        }
        if (draw->depth_bias != 0ul || draw->slope_bias != 0ul) {
            state->poly_offset = 1ul;
            state->poly_scale = v9x_d3d_eg_bits(
                v9x_d3d_eg_float(draw->slope_bias) * V9X_D3D_EG_POLY_SCALE);
            state->poly_units = v9x_d3d_eg_bits(
                v9x_d3d_eg_float(draw->depth_bias) *
                (depth_bytes == 4ul ? V9X_D3D_EG_Z24_STEPS
                                    : V9X_D3D_EG_Z16_STEPS));
            state->poly_db_bits = depth_bytes == 4ul
                                      ? V9X_D3D_EG_Z24_NEG_BITS
                                      : V9X_D3D_EG_Z16_NEG_BITS;
        }
    }

    if (draw->blend_enable != 0ul) {
        if (!v9x_d3d_eg_map_blend(draw, state)) {
            return V9X_D3D_EG_REFUSE_BLEND;
        }
    } else {
        state->blend_control = v9x_eg_3d_blend(0ul, 0ul, 0ul);
    }
    if (draw->alpha_test_enable != 0ul) {
        if (!v9x_d3d_eg_compare(draw->alpha_func, &code)) {
            return V9X_D3D_EG_REFUSE_ALPHA_FUNC;
        }
        state->alpha_test_control = v9x_eg_3d_alpha_test(1ul, code);
        state->alpha_ref = v9x_d3d_eg_alpha_ref(draw->alpha_ref);
    } else {
        state->alpha_test_control =
            v9x_eg_3d_alpha_test(0ul, V9X_EG_FUNC_ALWAYS);
    }

    /* rhw in w, perspective-correct; pixel centres at whole coordinates,
     * Direct3D's. */
    state->perspective = 1ul;
    state->own_vertices = 0ul;
    state->pixel_centre_half = 0ul;
    return V9X_D3D_EG_REFUSE_NONE;
}

v9x_u32 v9x_d3d_eg_map_draw(const V9X_R3D_DRAW *draw,
                            const V9X_D3D_EG_TEXTURE *texture,
                            v9x_u32 heap_gpu,
                            v9x_u32 depth_bytes,
                            struct v9x_eg_3d_state *state,
                            v9x_u32 *vs_slot,
                            v9x_u32 *ps_slot,
                            V9X_D3D_EG_LIT *lit)
{
    v9x_u32 reason;
    v9x_u32 textured;

    reason = v9x_d3d_eg_map_output(draw, heap_gpu, depth_bytes, state);
    /* The render interface's explicit draws (OpenGL, Glide) are drawn with
     * their scissor and write mask. Levels in CPU memory are not sampled,
     * and a second unit is v9x_d3d_eg_map_two's: the fallback draws
     * those. */
    if (draw->texture.levels != 0 || draw->texcoords1 != 0 ||
        draw->texture1.object != 0) {
        return V9X_D3D_EG_REFUSE_EXPLICIT;
    }
    if (reason != V9X_D3D_EG_REFUSE_NONE) {
        return reason;
    }

    textured = draw->texture.object != 0 ? 1ul : 0ul;
    if (!textured) {
        state->vs_gprs = 2ul;
        state->ps_gprs = 1ul;
        state->interpolants = 1ul;
        *vs_slot = V9X_EG_SLOT_VS;
        *ps_slot = V9X_EG_SLOT_PS_FIRST + V9X_EG_D3D_OP_NONE;
    } else {
        *vs_slot = V9X_EG_SLOT_VS_TEXTURED;
        reason = v9x_d3d_eg_map_texture(draw, texture, heap_gpu, state,
                                        ps_slot);
        if (reason != V9X_D3D_EG_REFUSE_NONE) {
            return reason;
        }
    }

    /* Specular and fog, vertex or table: the core leaves the factor in
     * the specular alpha either way (d3d_fog.h), and the lit PS blends by
     * it. SPECULARENABLE defaults on, so most Direct3D draws take this. */
    lit->specular = draw->specular_enable != 0ul ? 1ul : 0ul;
    lit->fog = draw->fog_enable != 0ul ? 1ul : 0ul;
    lit->fog_color = draw->fog_color;
    lit->op = *ps_slot - V9X_EG_SLOT_PS_FIRST;
    lit->color_key = 0ul;
    lit->key[0] = 0ul;
    lit->key[1] = 0ul;
    lit->key[2] = 0ul;
    lit->key_tolerance = 0ul;
    /* A source colour key, when enabled and the texture has one: the PS
     * kills texels that match it. */
    if (textured && draw->color_key_enable != 0ul && texture->has_key) {
        /* A key is a texel value; a DXT block has none to compare. */
        if (V9X_EG_FORMAT_IS_BC(texture->format)) {
            return V9X_D3D_EG_REFUSE_COLOR_KEY;
        }
        v9x_d3d_eg_key(texture->format, texture->key, lit);
        state->kill = 1ul;
    }
    /* DX5 MODULATE on a texture with alpha takes the texel's alpha alone,
     * unless the core says the stage's alpha is the diffuse's; the
     * modulate slot multiplies all four, which is MODULATEALPHA (the
     * Oland's Nature leaves vanished so, docs\issues\2026-11-17-oland-
     * nature-tree-leaves-missing-most-frames.md). Only the alpha test, a
     * blend or a target with alpha takes the alpha, so only those draws
     * take the lit PS. */
    if (textured && draw->texture.op == V9X_R3D_TEXOP_MODULATE &&
        draw->texture.alpha_diffuse == 0ul && texture->has_alpha != 0ul &&
        (draw->alpha_test_enable != 0ul || draw->blend_enable != 0ul ||
         state->write_alpha != 0ul)) {
        lit->op = V9X_EG_D3D_OP_MODULATE_RGB;
    }
    /* A decal stage the core stated (limits->color_input): the vertex's
     * colour, the texel's alpha alone or times the vertex's. The DX5 op
     * beside it is the default MODULATE, so this comes after it. */
    if (textured && draw->texture.color_op == V9X_R3D_COLOROP_INPUT) {
        if (draw->texture.alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE) {
            lit->op = V9X_EG_D3D_OP_INPUT;
        } else if (draw->texture.alpha_op == V9X_R3D_ABI_ALPHAOP_MODULATE) {
            lit->op = V9X_EG_D3D_OP_INPUT_MODULATE;
        } else {
            return V9X_D3D_EG_REFUSE_TEXTURE_OP;
        }
    }
    /* The ops past MODULATE have no slot. */
    if (lit->specular != 0ul || lit->fog != 0ul || lit->color_key != 0ul ||
        lit->op > V9X_EG_D3D_OP_MODULATE) {
        state->vs_gprs = 4ul;
        state->ps_gprs = V9X_EG_D3D_PS_GPRS(lit->color_key);
        state->interpolants = V9X_EG_D3D_INTERPOLANTS(textured);
        *vs_slot = textured ? V9X_EG_SLOT_VS_LIT_TEXTURED : V9X_EG_SLOT_VS_LIT;
        *ps_slot = V9X_D3D_EG_PS_LIT;
    }
    return V9X_D3D_EG_REFUSE_NONE;
}

/* One unit's ops as combine carries them; 0 for one not drawn here. */
static int v9x_d3d_eg_combine_unit(const V9X_R3D_TEXTURE *sampler,
                                   v9x_u32 unit, v9x_u32 *combine)
{
    if (sampler->color_op != V9X_R3D_ABI_COLOROP_REPLACE &&
        sampler->color_op != V9X_R3D_ABI_COLOROP_MODULATE &&
        sampler->color_op != V9X_R3D_ABI_COLOROP_DECALALPHA &&
        sampler->color_op != V9X_R3D_COLOROP_ADD) {
        return 0;
    }
    if (sampler->alpha_op != V9X_R3D_ABI_ALPHAOP_FRAGMENT &&
        sampler->alpha_op != V9X_R3D_ABI_ALPHAOP_REPLACE &&
        sampler->alpha_op != V9X_R3D_ABI_ALPHAOP_MODULATE) {
        return 0;
    }
    *combine |= (sampler->color_op << V9X_D3D_EG_COMBINE_COLOR(unit)) |
                (sampler->alpha_op << V9X_D3D_EG_COMBINE_ALPHA(unit));
    return 1;
}

v9x_u32 v9x_d3d_eg_map_two(const V9X_R3D_DRAW *draw,
                           const V9X_D3D_EG_TEXTURE *texture,
                           v9x_u32 heap_gpu, v9x_u32 depth_bytes,
                           struct v9x_eg_3d_state *state,
                           struct v9x_eg_3d_ps11 *ps11, v9x_u32 *combine)
{
    const V9X_R3D_TEXTURE *sampler;
    v9x_u32 reason;
    v9x_u32 unit;

    reason = v9x_d3d_eg_map_output(draw, heap_gpu, depth_bytes, state);
    if (draw->texcoords1 == 0 || draw->texture.object == 0 ||
        draw->texture1.object == 0 || draw->texture.levels != 0 ||
        draw->texture1.levels != 0) {
        return V9X_D3D_EG_REFUSE_EXPLICIT;
    }
    if (reason != V9X_D3D_EG_REFUSE_NONE) {
        return reason;
    }
    *combine = draw->specular_enable != 0ul ? V9X_D3D_EG_COMBINE_SPECULAR
                                            : 0ul;
    ps11->textures = 3ul;
    for (unit = 0ul; unit < 2ul; ++unit) {
        sampler = unit == 0ul ? &draw->texture : &draw->texture1;
        reason = v9x_d3d_eg_map_unit(sampler, &texture[unit], heap_gpu,
                                     &ps11->texture[unit]);
        if (reason != V9X_D3D_EG_REFUSE_NONE) {
            return reason;
        }
        if (ps11->texture[unit].snorm != 0ul) {
            return V9X_D3D_EG_REFUSE_TEXTURE_FORMAT;
        }
        if (ps11->texture[unit].cube != 0ul ||
            ps11->texture[unit].depth != 0ul) {
            return V9X_D3D_EG_REFUSE_TEXTURE_SHAPE;
        }
        if (!v9x_d3d_eg_combine_unit(sampler, unit, combine)) {
            return V9X_D3D_EG_REFUSE_TEXTURE_OP;
        }
        /* The combine programs have no kill. */
        if (draw->color_key_enable != 0ul && texture[unit].has_key != 0ul) {
            return V9X_D3D_EG_REFUSE_COLOR_KEY;
        }
    }
    state->vs_gprs = V9X_EG_TWO_VS_GPRS;
    state->vertex_stride = V9X_EG_TWO_STRIDE;
    state->interpolants = 1ul;      /* v9x_eg_3d_build_ps11 gives the rest */
    return V9X_D3D_EG_REFUSE_NONE;
}

/* The two below: stages samplers of them. The vertex shader is theirs. */
static v9x_u32 v9x_d3d_eg_map_stages(const V9X_R3D_DRAW *draw,
                                     const V9X_R3D_TEXTURE *sampler,
                                     const V9X_D3D_EG_TEXTURE *texture,
                                     v9x_u32 stages, v9x_u32 bound,
                                     v9x_u32 heap_gpu, v9x_u32 depth_bytes,
                                     struct v9x_eg_3d_state *state,
                                     struct v9x_eg_3d_ps11 *ps11)
{
    v9x_u32 reason;
    v9x_u32 stage;

    reason = v9x_d3d_eg_map_output(draw, heap_gpu, depth_bytes, state);
    if (reason != V9X_D3D_EG_REFUSE_NONE) {
        return reason;
    }
    ps11->textures = bound;
    for (stage = 0ul; stage < stages; ++stage) {
        if ((bound & (1ul << stage)) == 0ul) {
            continue;
        }
        reason = v9x_d3d_eg_map_unit(&sampler[stage], &texture[stage],
                                     heap_gpu, &ps11->texture[stage]);
        if (reason != V9X_D3D_EG_REFUSE_NONE) {
            return reason;
        }
    }
    state->interpolants = 1ul;      /* v9x_eg_3d_build_ps11 gives the rest */
    return V9X_D3D_EG_REFUSE_NONE;
}

v9x_u32 v9x_d3d_eg_map_shader(const V9X_R3D_DRAW *draw,
                              const V9X_R3D_TEXTURE *sampler,
                              const V9X_D3D_EG_TEXTURE *texture,
                              v9x_u32 bound, v9x_u32 heap_gpu,
                              v9x_u32 depth_bytes,
                              struct v9x_eg_3d_state *state,
                              struct v9x_eg_3d_ps11 *ps11)
{
    v9x_u32 reason = v9x_d3d_eg_map_stages(
        draw, sampler, texture, V9X_R3D_SHADER_STAGES, bound, heap_gpu,
        depth_bytes, state, ps11);
    v9x_u32 stage;

    for (stage = 0ul; stage < V9X_R3D_SHADER_STAGES; ++stage) {
        if (reason == V9X_D3D_EG_REFUSE_NONE &&
            (bound & (1ul << stage)) != 0ul && texture[stage].depth != 0ul) {
            reason = V9X_D3D_EG_REFUSE_TEXTURE_SHAPE;
        }
    }
    state->vs_gprs = V9X_EG_WIDE_VS_GPRS;
    state->vertex_stride = V9X_EG_WIDE_STRIDE;
    return reason;
}

v9x_u32 v9x_d3d_eg_map_shader9(const V9X_R3D_DRAW *draw,
                               const V9X_R3D_TEXTURE *sampler,
                               const V9X_D3D_EG_TEXTURE *texture,
                               v9x_u32 bound, v9x_u32 heap_gpu,
                               v9x_u32 depth_bytes,
                               struct v9x_eg_3d_state *state,
                               struct v9x_eg_3d_ps11 *ps11)
{
    v9x_u32 reason = v9x_d3d_eg_map_stages(
        draw, sampler, texture, V9X_R3D_SHADER9_SAMPLERS, bound, heap_gpu,
        depth_bytes, state, ps11);

    state->vs_gprs = V9X_EG_WIDE9_VS_GPRS;
    state->vertex_stride = V9X_EG_WIDE9_STRIDE;
    return reason;
}

/* Swizzles, two bits an output channel. */
#define V9X_D3D_EG_XYZW 0xe4u
#define V9X_D3D_EG_WWWW 0xffu
#define V9X_D3D_EG_RGB  0x7u
#define V9X_D3D_EG_A    0x8u

/* The program's next instruction, with no source yet. */
static V9X_PS11_INST *v9x_d3d_eg_inst(V9X_PS11_PROGRAM *program, v9x_u8 op,
                                      v9x_u8 file, v9x_u8 reg, v9x_u8 mask)
{
    V9X_PS11_INST *inst = &program->inst[program->count++];

    inst->op = op;
    inst->dst_file = file;
    inst->dst_reg = reg;
    inst->dst_mask = mask;
    return inst;
}

static void v9x_d3d_eg_source(V9X_PS11_INST *inst, v9x_u8 file, v9x_u8 reg,
                              v9x_u8 swizzle)
{
    V9X_PS11_SRC *source = &inst->src[inst->sources++];

    source->file = file;
    source->reg = reg;
    source->swizzle = swizzle;
}

void v9x_d3d_eg_combine_program(v9x_u32 combine, V9X_PS11_PROGRAM *program)
{
    unsigned char *bytes = (unsigned char *)program;
    V9X_PS11_INST *inst;
    v9x_u32 index;
    v9x_u32 op;
    v9x_u8 unit;
    v9x_u8 in;

    for (index = 0ul; index < sizeof(*program); ++index) {
        bytes[index] = 0u;
    }
    program->version = 0x0101ul;
    program->samples = 3ul;
    program->coords = 3ul;
    program->inputs = (combine & V9X_D3D_EG_COMBINE_SPECULAR) != 0ul ? 3ul
                                                                     : 1ul;
    for (unit = 0u; unit < 2u; ++unit) {
        (void)v9x_d3d_eg_inst(program, V9X_PS11_TEX, V9X_PS11_FILE_TEXTURE,
                              unit, 0xfu);
    }
    for (unit = 0u; unit < 2u; ++unit) {
        /* What the unit's texel is combined with: v0, then r0. */
        in = unit == 0u ? V9X_PS11_FILE_INPUT : V9X_PS11_FILE_TEMP;
        op = (combine >> V9X_D3D_EG_COMBINE_COLOR(unit)) & 0xful;
        inst = v9x_d3d_eg_inst(
            program, op == V9X_R3D_ABI_COLOROP_REPLACE ? V9X_PS11_MOV :
                     op == V9X_R3D_ABI_COLOROP_MODULATE ? V9X_PS11_MUL :
                     op == V9X_R3D_ABI_COLOROP_DECALALPHA ? V9X_PS11_LRP
                                                          : V9X_PS11_ADD,
            V9X_PS11_FILE_TEMP, 0u, V9X_D3D_EG_RGB);
        if (op == V9X_R3D_ABI_COLOROP_DECALALPHA) {
            v9x_d3d_eg_source(inst, V9X_PS11_FILE_TEXTURE, unit,
                              V9X_D3D_EG_WWWW);
        }
        v9x_d3d_eg_source(inst, V9X_PS11_FILE_TEXTURE, unit,
                          V9X_D3D_EG_XYZW);
        if (op != V9X_R3D_ABI_COLOROP_REPLACE) {
            v9x_d3d_eg_source(inst, in, 0u, V9X_D3D_EG_XYZW);
        }
        inst->saturate = op == V9X_R3D_COLOROP_ADD ? 1u : 0u;

        op = (combine >> V9X_D3D_EG_COMBINE_ALPHA(unit)) & 0xful;
        if (op == V9X_R3D_ABI_ALPHAOP_FRAGMENT && unit != 0u) {
            continue;       /* r0's alpha as it is */
        }
        inst = v9x_d3d_eg_inst(
            program, op == V9X_R3D_ABI_ALPHAOP_MODULATE ? V9X_PS11_MUL
                                                        : V9X_PS11_MOV,
            V9X_PS11_FILE_TEMP, 0u, V9X_D3D_EG_A);
        if (op != V9X_R3D_ABI_ALPHAOP_FRAGMENT) {
            v9x_d3d_eg_source(inst, V9X_PS11_FILE_TEXTURE, unit,
                              V9X_D3D_EG_XYZW);
        }
        if (op != V9X_R3D_ABI_ALPHAOP_REPLACE) {
            v9x_d3d_eg_source(inst, in, 0u, V9X_D3D_EG_XYZW);
        }
    }
    if ((combine & V9X_D3D_EG_COMBINE_SPECULAR) != 0ul) {
        inst = v9x_d3d_eg_inst(program, V9X_PS11_ADD, V9X_PS11_FILE_TEMP, 0u,
                               V9X_D3D_EG_RGB);
        v9x_d3d_eg_source(inst, V9X_PS11_FILE_TEMP, 0u, V9X_D3D_EG_XYZW);
        v9x_d3d_eg_source(inst, V9X_PS11_FILE_INPUT, 1u, V9X_D3D_EG_XYZW);
        inst->saturate = 1u;
    }
}

int v9x_d3d_eg_depth_fill_draw(v9x_u32 offset, v9x_u32 pitch,
                               v9x_u32 width, v9x_u32 height,
                               v9x_u32 bytes_per_pixel,
                               v9x_u32 left, v9x_u32 top,
                               v9x_u32 right, v9x_u32 bottom,
                               v9x_u32 value, void *object,
                               V9X_R3D_DRAW *draw, V9X_R3D_VERTEX *vertices)
{
    unsigned char *bytes = (unsigned char *)draw;
    v9x_u32 index;
    float z;

    if (left >= right || top >= bottom || right > width || bottom > height ||
        (bytes_per_pixel != 2ul && bytes_per_pixel != 4ul)) {
        return 0;
    }
    for (index = 0ul; index < sizeof(*draw); ++index) {
        bytes[index] = 0u;
    }
    draw->target.offset = offset;
    draw->target.pitch = pitch;
    draw->target.width = width;
    draw->target.height = height;
    draw->target.format = bytes_per_pixel == 4ul ? V9X_R3D_FORMAT_XRGB8888
                                                 : V9X_R3D_FORMAT_RGB565;
    draw->target.object = object;
    draw->depth = draw->target;
    draw->depth.format = bytes_per_pixel == 4ul ? V9X_R3D_DEPTH_Z24X8
                                                : V9X_R3D_DEPTH_Z16;
    draw->depth_enable = 1ul;
    draw->depth_write = 1ul;
    draw->depth_func = V9X_R3D_CMP_ALWAYS;
    draw->src_blend = V9X_R3D_BLEND_ONE;
    draw->dst_blend = V9X_R3D_BLEND_ZERO;
    draw->alpha_func = V9X_R3D_CMP_ALWAYS;
    draw->shade_mode = V9X_R3D_SHADE_GOURAUD;
    draw->explicit_state = 1ul;
    draw->scissor_left = left;
    draw->scissor_top = top;
    draw->scissor_right = right;
    draw->scissor_bottom = bottom;
    draw->write_mask = 0ul;

    /* Computed in double, as d3d_hsw_map.c's fill does: the VS passes sz
     * through as Z (VTX_Z_FMT), so the far plane is exactly 1.0. */
    z = bytes_per_pixel == 4ul
            ? (float)((double)(value & 0x00fffffful) / 16777215.0)
            : (float)((double)(value & 0xfffful) / 65535.0);
    for (index = 0ul; index < 6ul; ++index) {
        vertices[index].sz = z;
        vertices[index].rhw = 1.0f;
        vertices[index].color = 0ul;
        vertices[index].specular = 0ul;
        vertices[index].tu = 0.0f;
        vertices[index].tv = 0.0f;
    }
    vertices[0].sx = (float)left;
    vertices[0].sy = (float)top;
    vertices[1].sx = (float)right;
    vertices[1].sy = (float)top;
    vertices[2].sx = (float)left;
    vertices[2].sy = (float)bottom;
    vertices[3].sx = (float)right;
    vertices[3].sy = (float)top;
    vertices[4].sx = (float)right;
    vertices[4].sy = (float)bottom;
    vertices[5].sx = (float)left;
    vertices[5].sy = (float)bottom;
    return 1;
}

void v9x_d3d_eg_stencil_fill(V9X_R3D_DRAW *draw, v9x_u32 value,
                             v9x_u32 depth, v9x_u32 stencil)
{
    if (depth == 0ul) {
        draw->depth_write = 0ul;
    }
    if (stencil == 0ul) {
        return;
    }
    draw->stencil.enable = 1ul;
    draw->stencil.func = V9X_R3D_CMP_ALWAYS;
    draw->stencil.fail = V9X_R3D_STENCILOP_REPLACE;
    draw->stencil.zfail = V9X_R3D_STENCILOP_REPLACE;
    draw->stencil.pass = V9X_R3D_STENCILOP_REPLACE;
    draw->stencil.ref = value >> 24;
    draw->stencil.mask = 0xfful;
    draw->stencil.write_mask = 0xfful;
}
