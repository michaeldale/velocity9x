/*
 * The neutral draw to the GeForce FX 5200's builder state; see
 * d3d_nv34_map.h for what is accepted and why.
 */
#include "d3d_nv34_map.h"
#include "velocity9x/r3d_abi.h"

/* GL's comparison codes start at NEVER = 200h in V9X_R3D_CMP_*'s order
 * (nv30-40_3d.xml.h DEPTH_FUNC; Direct3D's D3DCMP_* run NEVER 1 to
 * ALWAYS 8 in the same order). */
#define V9X_D3D_NV34_GL_NEVER   0x00000200ul

v9x_u32 v9x_d3d_nv34_compare(v9x_u32 cmp, v9x_u32 *code)
{
    if (cmp < V9X_R3D_CMP_NEVER || cmp > V9X_R3D_CMP_ALWAYS) {
        return 0ul;
    }
    *code = V9X_D3D_NV34_GL_NEVER + (cmp - V9X_R3D_CMP_NEVER);
    return 1ul;
}

/* Direct3D's blend factors as GL's (nv30-40_3d.xml.h BLEND_FUNC_*): ZERO
 * 0, ONE 1, SRC_COLOR 300h, ONE_MINUS_SRC_COLOR 301h, SRC_ALPHA 302h,
 * ONE_MINUS_SRC_ALPHA 303h, DST_ALPHA 304h, ONE_MINUS_DST_ALPHA 305h,
 * DST_COLOR 306h, ONE_MINUS_DST_COLOR 307h, SRC_ALPHA_SATURATE 308h.
 * Direct3D's BOTHSRCALPHA pair has no GL factor and is refused. */
v9x_u32 v9x_d3d_nv34_factor(v9x_u32 factor, v9x_u32 *code)
{
    switch (factor) {
    case V9X_R3D_BLEND_ZERO:         *code = 0x0000ul; return 1ul;
    case V9X_R3D_BLEND_ONE:          *code = 0x0001ul; return 1ul;
    case V9X_R3D_BLEND_SRCCOLOR:     *code = 0x0300ul; return 1ul;
    case V9X_R3D_BLEND_INVSRCCOLOR:  *code = 0x0301ul; return 1ul;
    case V9X_R3D_BLEND_SRCALPHA:     *code = 0x0302ul; return 1ul;
    case V9X_R3D_BLEND_INVSRCALPHA:  *code = 0x0303ul; return 1ul;
    case V9X_R3D_BLEND_DESTALPHA:    *code = 0x0304ul; return 1ul;
    case V9X_R3D_BLEND_INVDESTALPHA: *code = 0x0305ul; return 1ul;
    case V9X_R3D_BLEND_DESTCOLOR:    *code = 0x0306ul; return 1ul;
    case V9X_R3D_BLEND_INVDESTCOLOR: *code = 0x0307ul; return 1ul;
    case V9X_R3D_BLEND_SRCALPHASAT:  *code = 0x0308ul; return 1ul;
    }
    return 0ul;
}

/* A colour byte as the float the program's constant holds. */
static v9x_u32 v9x_d3d_nv34_unit(v9x_u32 byte)
{
    union {
        float f;
        v9x_u32 u;
    } value;

    value.f = (float)(byte & 0xfful) / 255.0f;
    return value.u;
}

/*
 * Direct3D's DX5 texture blends as stage 0's ops (the keyed program):
 * DECAL and COPY take the texel's colour and alpha (a texture without
 * alpha samples alpha 1). MODULATE multiplies the colours and takes the
 * texel's alpha when it has one, the vertex's otherwise. MODULATEALPHA
 * multiplies both. DECALALPHA blends the texel over the vertex colour by
 * its alpha, and ADD adds the colours; both keep the vertex's alpha, as
 * DirectX 5 defines them. alpha_diffuse (a DX6+ stage whose alpha selects
 * the vertex's, r3d.h) takes the vertex's alpha everywhere.
 */
static int v9x_d3d_nv34_ops(v9x_u32 op, int has_alpha, v9x_u32 alpha_diffuse,
                            struct v9x_nv34_ffp_key *key)
{
    switch (op) {
    case V9X_R3D_TEXOP_DECAL:
    case V9X_R3D_TEXOP_COPY:
        key->colour_op = V9X_NV34_FFP_TEXTURE;
        key->alpha_op = V9X_NV34_FFP_TEXTURE;
        break;
    case V9X_R3D_TEXOP_MODULATE:
        key->colour_op = V9X_NV34_FFP_MODULATE;
        key->alpha_op = has_alpha ? V9X_NV34_FFP_TEXTURE
                                  : V9X_NV34_FFP_DIFFUSE;
        break;
    case V9X_R3D_TEXOP_MODULATEALPHA:
        key->colour_op = V9X_NV34_FFP_MODULATE;
        key->alpha_op = V9X_NV34_FFP_MODULATE;
        break;
    case V9X_R3D_TEXOP_DECALALPHA:
        key->colour_op = V9X_NV34_FFP_BLEND_TEXTURE_ALPHA;
        key->alpha_op = V9X_NV34_FFP_DIFFUSE;
        break;
    case V9X_R3D_TEXOP_ADD:
        key->colour_op = V9X_NV34_FFP_ADD;
        key->alpha_op = V9X_NV34_FFP_DIFFUSE;
        break;
    default:
        return 0;
    }
    if (alpha_diffuse != 0ul) {
        key->alpha_op = V9X_NV34_FFP_DIFFUSE;
    }
    return 1;
}

/*
 * A filter as TEX_FILTER's code (nv30-40_3d.xml.h): nearest 1, linear 2,
 * and with more than one level the GL mip codes. D3D's names give the
 * filter between levels first, then the texel filter (the DDK's reading,
 * V9XDDP's ChainLin check): MIPNEAREST 3 (NEAREST_MIPMAP_NEAREST, phase
 * 3's C2 measured it), MIPLINEAR 4 (LINEAR_MIPMAP_NEAREST),
 * LINEARMIPNEAREST 5 (NEAREST_MIPMAP_LINEAR), LINEARMIPLINEAR 6 - the
 * same numbers as V9X_R3D_FILTER_*. Boot 37 had 4 and 5 swapped and
 * failed ChainLin. A texture of one level draws a mip filter as its
 * texel filter. The mag filter has no mip codes.
 */
static int v9x_d3d_nv34_filter_code(v9x_u32 filter, v9x_u32 levels,
                                    v9x_u32 *code)
{
    int mip = levels > 1ul;

    switch (filter) {
    case V9X_R3D_FILTER_NEAREST:
        *code = 1ul;
        return 1;
    case V9X_R3D_FILTER_LINEAR:
        *code = 2ul;
        return 1;
    case V9X_R3D_FILTER_MIPNEAREST:
        *code = mip ? 3ul : 1ul;
        return 1;
    case V9X_R3D_FILTER_MIPLINEAR:
        *code = mip ? 4ul : 2ul;
        return 1;
    case V9X_R3D_FILTER_LINEARMIPNEAREST:
        *code = mip ? 5ul : 1ul;
        return 1;
    case V9X_R3D_FILTER_LINEARMIPLINEAR:
        *code = mip ? 6ul : 2ul;
        return 1;
    }
    return 0;
}

/* Whether the min filter reads between levels. */
static int v9x_d3d_nv34_filter_is_mip(v9x_u32 filter)
{
    return filter == V9X_R3D_FILTER_MIPNEAREST ||
           filter == V9X_R3D_FILTER_LINEARMIPNEAREST ||
           filter == V9X_R3D_FILTER_MIPLINEAR ||
           filter == V9X_R3D_FILTER_LINEARMIPLINEAR;
}

static int v9x_d3d_nv34_address_code(v9x_u32 address, v9x_u32 *code)
{
    switch (address) {
    case V9X_R3D_ADDRESS_WRAP:
        *code = V9X_NV34_3D_WRAP_CODE_REPEAT;
        return 1;
    case V9X_R3D_ADDRESS_MIRROR:
        *code = V9X_NV34_3D_WRAP_CODE_MIRROR;
        return 1;
    case V9X_R3D_ADDRESS_CLAMP:
        *code = V9X_NV34_3D_WRAP_CODE_CLAMP_EDGE;
        return 1;
    }
    return 0;
}

v9x_u32 v9x_d3d_nv34_key_format(v9x_u32 format)
{
    if (format == V9X_NV34_3D_TEXFMT_R5G6B5) {
        return V9X_NV34_3D_TEXFMT_A1R5G5B5;
    }
    if (format == V9X_NV34_3D_TEXFMT_X8R8G8B8) {
        return V9X_NV34_3D_TEXFMT_A8R8G8B8;
    }
    return format;
}

v9x_u32 v9x_d3d_nv34_key_texel(v9x_u32 format, v9x_u32 key, v9x_u32 texel)
{
    v9x_u32 colour;

    switch (format) {
    case V9X_NV34_3D_TEXFMT_R5G6B5:
        texel &= 0xfffful;
        colour = ((texel >> 1) & 0x7c00ul) | ((texel >> 1) & 0x03e0ul) |
                 (texel & 0x001ful);
        return texel == (key & 0xfffful) ? colour : colour | 0x8000ul;
    case V9X_NV34_3D_TEXFMT_A1R5G5B5:
        colour = texel & 0x7ffful;
        return colour == (key & 0x7ffful) ? colour : texel & 0xfffful;
    case V9X_NV34_3D_TEXFMT_A4R4G4B4:
        colour = texel & 0x0ffful;
        return colour == (key & 0x0ffful) ? colour : texel & 0xfffful;
    case V9X_NV34_3D_TEXFMT_X8R8G8B8:
        colour = texel & 0x00fffffful;
        return colour == (key & 0x00fffffful) ? colour
                                                : colour | 0xff000000ul;
    case V9X_NV34_3D_TEXFMT_A8R8G8B8:
        colour = texel & 0x00fffffful;
        return colour == (key & 0x00fffffful) ? colour : texel;
    }
    return texel;
}

/* Whether the application's alpha test already fails alpha 0, so the
 * key's alpha 0 fails it too (d3d_rv280_map.c's rule). */
static int v9x_d3d_nv34_test_fails_zero(v9x_u32 func, v9x_u32 ref)
{
    switch (func) {
    case V9X_R3D_CMP_NEVER:
    case V9X_R3D_CMP_GREATER:
        return 1;
    case V9X_R3D_CMP_GREATEREQUAL:
    case V9X_R3D_CMP_EQUAL:
        return ref != 0ul;
    case V9X_R3D_CMP_NOTEQUAL:
    case V9X_R3D_CMP_LESS:
        return ref == 0ul;
    }
    return 0;
}

/*
 * A keyed draw: the keyed copy's format, and a texel alpha that reaches
 * the alpha test. A stage whose alpha is the vertex's hides the texel's:
 * on a texture without alpha its texels' alpha is 1 outside the key, so
 * multiplying gives the vertex's alpha there and 0 on the key - the same
 * draw, keyed. On a texture with alpha that would change unkeyed texels,
 * so it is refused, as is an application alpha test that passes 0.
 */
static v9x_u32 v9x_d3d_nv34_map_key(const V9X_R3D_DRAW *draw,
                                    const V9X_D3D_NV34_TEXTURE *resolved,
                                    V9X_D3D_NV34_STATE *state)
{
    /* DXT has no copy to key: the engine samples the levels themselves. */
    if (resolved->format == V9X_NV34_3D_TEXFMT_DXT1 ||
        resolved->format == V9X_NV34_3D_TEXFMT_DXT3 ||
        resolved->format == V9X_NV34_3D_TEXFMT_DXT5) {
        return V9X_D3D_NV34_REFUSE_COLOR_KEY;
    }
    if (state->key.alpha_op == V9X_NV34_FFP_DIFFUSE) {
        if (resolved->has_alpha) {
            return V9X_D3D_NV34_REFUSE_COLOR_KEY;
        }
        state->key.alpha_op = V9X_NV34_FFP_MODULATE;
    }
    if (state->alpha_test != 0ul) {
        if (!v9x_d3d_nv34_test_fails_zero(draw->alpha_func,
                                          draw->alpha_ref & 0xfful)) {
            return V9X_D3D_NV34_REFUSE_COLOR_KEY;
        }
    } else {
        (void)v9x_d3d_nv34_compare(V9X_R3D_CMP_GREATER, &state->alpha_func);
        state->alpha_test = 1ul;
        state->alpha_ref = 0ul;
    }
    state->key_draw = 1ul;
    state->colour_key = resolved->key;
    state->texture.format = v9x_d3d_nv34_key_format(resolved->format);
    return V9X_D3D_NV34_REFUSE_NONE;
}

static int v9x_d3d_nv34_power_of_two(v9x_u32 edge)
{
    return edge != 0ul && edge <= 2048ul && (edge & (edge - 1ul)) == 0ul;
}

/*
 * One unit's sampling - the resolved texture's format and shape, the
 * sampler's filters and address - into the builder's texture. The
 * combines are the caller's.
 */
static v9x_u32 v9x_d3d_nv34_map_unit(const V9X_R3D_TEXTURE *sampler,
                                     const V9X_D3D_NV34_TEXTURE *resolved,
                                     struct v9x_nv34_3d_texture *texture)
{
    v9x_u32 min_code;
    v9x_u32 mag_code;
    v9x_u32 address;
    v9x_u32 levels;

    if (resolved == 0 || resolved->format == V9X_D3D_NV34_TEXTURE_UNKNOWN) {
        return V9X_D3D_NV34_REFUSE_TEXTURE_FORMAT;
    }
    if (!v9x_d3d_nv34_power_of_two(resolved->width) ||
        !v9x_d3d_nv34_power_of_two(resolved->height)) {
        return V9X_D3D_NV34_REFUSE_TEXTURE_SHAPE;
    }
    /* The chain is sampled only under a mip min filter: under a plain one
     * the engine reads level 0, the chain's first. */
    levels = resolved->levels == 0ul ? 1ul : resolved->levels;
    if (!v9x_d3d_nv34_filter_is_mip(sampler->min_filter)) {
        levels = 1ul;
    }
    if (!v9x_d3d_nv34_filter_code(sampler->min_filter, levels, &min_code) ||
        !v9x_d3d_nv34_filter_code(sampler->mag_filter, 1ul, &mag_code)) {
        return V9X_D3D_NV34_REFUSE_TEXTURE_FILTER;
    }
    /* WRAPU/WRAPV's cylindrical wrapping is not the address mode. Their
     * own fields, as the RV280 map reads them: wrap_either is the ViRGE's
     * "tiles" flag, 1 by default on a DDI 8 context (d3d_core.c), and
     * testing it refused every DDI 8 textured draw (M-28DFMK, boot 43). */
    if (sampler->wrap_u != 0ul || sampler->wrap_v != 0ul ||
        !v9x_d3d_nv34_address_code(sampler->address, &address)) {
        return V9X_D3D_NV34_REFUSE_TEXTURE_ADDRESS;
    }
    texture->offset = resolved->offset;
    texture->format = resolved->format;
    texture->width = resolved->width;
    texture->height = resolved->height;
    texture->pitch_bytes = 0ul;
    texture->levels = levels;
    texture->filter = (mag_code << 24) | (min_code << 16) | 0x2000ul;
    texture->wrap = address | (address << 8) | (address << 16);
    return V9X_D3D_NV34_REFUSE_NONE;
}

static v9x_u32 v9x_d3d_nv34_map_texture(const V9X_R3D_DRAW *draw,
                                        const V9X_D3D_NV34_TEXTURE *resolved,
                                        V9X_D3D_NV34_STATE *state)
{
    v9x_u32 reason;

    if (resolved == 0 || resolved->format == V9X_D3D_NV34_TEXTURE_UNKNOWN) {
        return V9X_D3D_NV34_REFUSE_TEXTURE_FORMAT;
    }
    if (!v9x_d3d_nv34_power_of_two(resolved->width) ||
        !v9x_d3d_nv34_power_of_two(resolved->height)) {
        return V9X_D3D_NV34_REFUSE_TEXTURE_SHAPE;
    }
    if (!v9x_d3d_nv34_ops(draw->texture.op, resolved->has_alpha,
                          draw->texture.alpha_diffuse, &state->key)) {
        return V9X_D3D_NV34_REFUSE_TEXTURE_OP;
    }
    reason = v9x_d3d_nv34_map_unit(&draw->texture, resolved,
                                   &state->texture);
    if (reason != V9X_D3D_NV34_REFUSE_NONE) {
        return reason;
    }
    state->textured = 1ul;
    /* A colour key enabled with no key on the texture means nothing. */
    if (draw->color_key_enable != 0ul && resolved->has_key) {
        return v9x_d3d_nv34_map_key(draw, resolved, state);
    }
    return V9X_D3D_NV34_REFUSE_NONE;
}

/*
 * A unit's combines in the render interface's vocabulary (r3d.h), which
 * the core states for a two-unit draw, as the builder's ops: C = Ct
 * (REPLACE), Cin Ct (MODULATE), Cin (1 - At) + Ct At (DECALALPHA), Cin +
 * Ct (ADD); A = Ain (FRAGMENT), At (REPLACE), Ain At (MODULATE). Cin and
 * Ain are the vertex's on unit 0 and unit 0's result on unit 1, which is
 * what the builder's DIFFUSE means on each (nv34_3d.h). BLEND, GL's
 * environment colour, has no op here.
 */
static int v9x_d3d_nv34_interface_ops(const V9X_R3D_TEXTURE *sampler,
                                      unsigned long *colour,
                                      unsigned long *alpha)
{
    switch (sampler->color_op) {
    case V9X_R3D_ABI_COLOROP_REPLACE:
        *colour = V9X_NV34_FFP_TEXTURE;
        break;
    case V9X_R3D_ABI_COLOROP_MODULATE:
        *colour = V9X_NV34_FFP_MODULATE;
        break;
    case V9X_R3D_ABI_COLOROP_DECALALPHA:
        *colour = V9X_NV34_FFP_BLEND_TEXTURE_ALPHA;
        break;
    case V9X_R3D_COLOROP_ADD:
        *colour = V9X_NV34_FFP_ADD;
        break;
    default:
        return 0;
    }
    switch (sampler->alpha_op) {
    case V9X_R3D_ABI_ALPHAOP_FRAGMENT:
        *alpha = V9X_NV34_FFP_DIFFUSE;
        break;
    case V9X_R3D_ABI_ALPHAOP_REPLACE:
        *alpha = V9X_NV34_FFP_TEXTURE;
        break;
    case V9X_R3D_ABI_ALPHAOP_MODULATE:
        *alpha = V9X_NV34_FFP_MODULATE;
        break;
    default:
        return 0;
    }
    return 1;
}

/*
 * Two units: D3D's stages 0 and 1 in one pass, the builder's stage1
 * (phase 3's ST probe drew it on M-28DFMK). A colour key with either
 * texture keyed is refused: the keyed copy's alpha would have to survive
 * both stages' alpha ops.
 */
static v9x_u32 v9x_d3d_nv34_map_two(const V9X_R3D_DRAW *draw,
                                    const V9X_D3D_NV34_TEXTURE *resolved,
                                    const V9X_D3D_NV34_TEXTURE *resolved1,
                                    V9X_D3D_NV34_STATE *state)
{
    v9x_u32 reason;

    reason = v9x_d3d_nv34_map_unit(&draw->texture, resolved,
                                   &state->texture);
    if (reason == V9X_D3D_NV34_REFUSE_NONE) {
        reason = v9x_d3d_nv34_map_unit(&draw->texture1, resolved1,
                                       &state->texture1);
    }
    if (reason != V9X_D3D_NV34_REFUSE_NONE) {
        return reason;
    }
    if (draw->color_key_enable != 0ul &&
        (resolved->has_key || resolved1->has_key)) {
        return V9X_D3D_NV34_REFUSE_COLOR_KEY;
    }
    if (!v9x_d3d_nv34_interface_ops(&draw->texture, &state->key.colour_op,
                                    &state->key.alpha_op) ||
        !v9x_d3d_nv34_interface_ops(&draw->texture1,
                                    &state->key.stage1_colour_op,
                                    &state->key.stage1_alpha_op)) {
        return V9X_D3D_NV34_REFUSE_TEXTURE_OP;
    }
    state->key.stage1 = 1ul;
    state->textured = 1ul;
    state->textured1 = 1ul;
    return V9X_D3D_NV34_REFUSE_NONE;
}

/* A Direct3D stencil op (V9X_R3D_STENCILOP_*, D3DSTENCILOP's numbers) as
 * the GL code the builder sends: INCRSAT and DECRSAT are GL's INCR and
 * DECR, INCR and DECR its wrapping pair. 0 when there is none. */
static int v9x_d3d_nv34_stencil_op(v9x_u32 op, unsigned long *code)
{
    switch (op) {
    case V9X_R3D_STENCILOP_KEEP:
        *code = V9X_NV34_3D_STENCIL_KEEP;
        return 1;
    case V9X_R3D_STENCILOP_ZERO:
        *code = V9X_NV34_3D_STENCIL_ZERO;
        return 1;
    case V9X_R3D_STENCILOP_REPLACE:
        *code = V9X_NV34_3D_STENCIL_REPLACE;
        return 1;
    case V9X_R3D_STENCILOP_INCRSAT:
        *code = V9X_NV34_3D_STENCIL_INCR;
        return 1;
    case V9X_R3D_STENCILOP_DECRSAT:
        *code = V9X_NV34_3D_STENCIL_DECR;
        return 1;
    case V9X_R3D_STENCILOP_INVERT:
        *code = V9X_NV34_3D_STENCIL_INVERT;
        return 1;
    case V9X_R3D_STENCILOP_INCR:
        *code = V9X_NV34_3D_STENCIL_INCR_WRAP;
        return 1;
    case V9X_R3D_STENCILOP_DECR:
        *code = V9X_NV34_3D_STENCIL_DECR_WRAP;
        return 1;
    }
    return 0;
}

/*
 * The stencil test and ops (the core states them only where the depth
 * surface has a stencil, d3d_state.c), front faces only, as D3D's DX6-8
 * stencil is one-sided. They write once the init sends 03B0h (M-28DFMK
 * boot 46, V9XN343D /p3d /s3b0). The Z24S8 cell must be bound even with
 * the depth test off, so the target names it either way.
 */
static v9x_u32 v9x_d3d_nv34_map_stencil(const V9X_R3D_DRAW *draw,
                                        v9x_u32 depth_bytes,
                                        V9X_D3D_NV34_STATE *state)
{
    v9x_u32 func;

    if (draw->stencil.enable == 0ul) {
        return V9X_D3D_NV34_REFUSE_NONE;
    }
    if (draw->depth.object == 0 || draw->depth.pitch == 0ul ||
        depth_bytes != 4ul) {
        return V9X_D3D_NV34_REFUSE_STENCIL;
    }
    if (!v9x_d3d_nv34_compare(draw->stencil.func, &func) ||
        !v9x_d3d_nv34_stencil_op(draw->stencil.fail, &state->stencil.fail) ||
        !v9x_d3d_nv34_stencil_op(draw->stencil.zfail,
                                 &state->stencil.zfail) ||
        !v9x_d3d_nv34_stencil_op(draw->stencil.pass,
                                 &state->stencil.zpass)) {
        return V9X_D3D_NV34_REFUSE_STENCIL;
    }
    state->target.depth_bytes_per_pixel = depth_bytes;
    state->target.depth_offset = draw->depth.offset;
    state->target.depth_pitch_bytes = draw->depth.pitch;
    state->stencil.enable = 1ul;
    state->stencil.func = func;
    state->stencil.ref = draw->stencil.ref & 0xfful;
    state->stencil.read_mask = draw->stencil.mask & 0xfful;
    state->stencil.write_mask = draw->stencil.write_mask & 0xfful;
    return V9X_D3D_NV34_REFUSE_NONE;
}

v9x_u32 v9x_d3d_nv34_map_draw(const V9X_R3D_DRAW *draw,
                              const V9X_D3D_NV34_TEXTURE *resolved,
                              v9x_u32 depth_bytes,
                              V9X_D3D_NV34_STATE *state)
{
    return v9x_d3d_nv34_map_draw2(draw, resolved, 0, depth_bytes, state);
}

v9x_u32 v9x_d3d_nv34_map_draw2(const V9X_R3D_DRAW *draw,
                               const V9X_D3D_NV34_TEXTURE *resolved,
                               const V9X_D3D_NV34_TEXTURE *resolved1,
                               v9x_u32 depth_bytes,
                               V9X_D3D_NV34_STATE *state)
{
    int two_units;
    v9x_u32 reason;
    v9x_u32 i;

    if (draw == 0 || state == 0) {
        return V9X_D3D_NV34_REFUSE_STATE;
    }
    {
        unsigned char *bytes = (unsigned char *)state;

        for (i = 0ul; i < sizeof(*state); ++i) {
            bytes[i] = 0u;
        }
    }

    /* The render interface's draws (OpenGL, Glide, 3DCIF) state a scissor
     * and a write mask, which this back end does not send yet; levels in
     * CPU memory are not sampled. A second unit is drawn when both units'
     * textures are surfaces and its pairs come with the draw. */
    two_units = draw->texcoords1 != 0;
    if (draw->explicit_state != 0ul || draw->texture.levels != 0 ||
        draw->texture.level_count != 0ul || draw->texture1.levels != 0 ||
        draw->texture1.level_count != 0ul ||
        (two_units && (draw->texture.object == 0 ||
                       draw->texture1.object == 0 || resolved1 == 0)) ||
        (!two_units && draw->texture1.object != 0)) {
        return V9X_D3D_NV34_REFUSE_EXPLICIT;
    }
    switch (draw->target.format) {
    case V9X_R3D_FORMAT_RGB565:
        state->target.bytes_per_pixel = 2ul;
        break;
    case V9X_R3D_FORMAT_XRGB8888:
        state->target.bytes_per_pixel = 4ul;
        break;
    default:
        return V9X_D3D_NV34_REFUSE_TARGET;
    }
    if (draw->shade_mode != V9X_R3D_SHADE_GOURAUD &&
        draw->shade_mode != V9X_R3D_SHADE_FLAT) {
        return V9X_D3D_NV34_REFUSE_SHADE;
    }
    state->flat = draw->shade_mode == V9X_R3D_SHADE_FLAT ? 1ul : 0ul;
    state->target.colour_offset = draw->target.offset;
    state->target.pitch_bytes = draw->target.pitch;
    state->target.width = draw->target.width;
    state->target.height = draw->target.height;

    /* Depth needs the state, a bound surface and a pitch: Z16 or the
     * 32-bit Z24S8 cell under either target. Mesa pairs Z16 with R5G6B5
     * and Z24S8 with X8R8G8B8; Z16 under X8R8G8B8 was measured (V9XN343D
     * /p3 /zmix, boot 36), Z24S8 under R5G6B5 is what V9XD32 /z24 at 16
     * bpp draws. */
    if (draw->depth_enable != 0ul && draw->depth.object != 0 &&
        draw->depth.pitch != 0ul) {
        if (depth_bytes != 2ul && depth_bytes != 4ul) {
            return V9X_D3D_NV34_REFUSE_DEPTH_SURFACE;
        }
        state->target.depth_bytes_per_pixel = depth_bytes;
        if (!v9x_d3d_nv34_compare(draw->depth_func, &state->depth_func)) {
            return V9X_D3D_NV34_REFUSE_DEPTH_FUNC;
        }
        state->depth_test = 1ul;
        state->depth_write = draw->depth_write != 0ul ? 1ul : 0ul;
        state->target.depth_offset = draw->depth.offset;
        state->target.depth_pitch_bytes = draw->depth.pitch;
    } else {
        state->depth_func = V9X_D3D_NV34_GL_NEVER + 7ul;
    }
    reason = v9x_d3d_nv34_map_stencil(draw, depth_bytes, state);
    if (reason != V9X_D3D_NV34_REFUSE_NONE) {
        return reason;
    }
    if (draw->alpha_test_enable != 0ul) {
        if (!v9x_d3d_nv34_compare(draw->alpha_func, &state->alpha_func)) {
            return V9X_D3D_NV34_REFUSE_ALPHA_FUNC;
        }
        state->alpha_test = 1ul;
        state->alpha_ref = draw->alpha_ref & 0xfful;
    }
    if (draw->blend_enable != 0ul) {
        if (!v9x_d3d_nv34_factor(draw->src_blend, &state->src_blend) ||
            !v9x_d3d_nv34_factor(draw->dst_blend, &state->dst_blend)) {
            return V9X_D3D_NV34_REFUSE_BLEND;
        }
        state->blend = 1ul;
    }

    /* The program: diffuse alone untextured; specular added; vertex fog
     * (the core puts table fog's factor in the specular alpha too)
     * towards the fog colour by the factor the back end copies into
     * texture coordinate set 7. */
    state->key.colour_op = V9X_NV34_FFP_DIFFUSE;
    state->key.alpha_op = V9X_NV34_FFP_DIFFUSE;
    state->key.specular = draw->specular_enable != 0ul ? 1ul : 0ul;
    if (draw->fog_enable != 0ul) {
        state->key.fog = 1ul;
        state->key.fog_source = V9X_NV34_FFP_FOG_TEX7;
        state->key.fog_colour[0] = v9x_d3d_nv34_unit(draw->fog_color >> 16);
        state->key.fog_colour[1] = v9x_d3d_nv34_unit(draw->fog_color >> 8);
        state->key.fog_colour[2] = v9x_d3d_nv34_unit(draw->fog_color);
        state->key.fog_colour[3] = v9x_d3d_nv34_unit(0xfful);
    }
    if (draw->texture.object == 0) {
        return V9X_D3D_NV34_REFUSE_NONE;
    }
    if (two_units) {
        return v9x_d3d_nv34_map_two(draw, resolved, resolved1, state);
    }
    return v9x_d3d_nv34_map_texture(draw, resolved, state);
}
