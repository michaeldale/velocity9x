/*
 * The neutral draw to SVGA3D states; see d3d_svga_map.h for what is
 * accepted and why.
 */
#include "d3d_svga_map.h"
#include "velocity9x/r3d_abi.h"

/* The render interface's write mask has SVGA3D's bits (r3d_abi.h). */
#define V9X_D3D_SVGA_ALPHA_REF_MASK 0xfful

static void v9x_d3d_svga_render(V9X_D3D_SVGA_STATE *state, v9x_u32 name,
                                v9x_u32 value)
{
    if (state->render_count >= V9X_D3D_SVGA_RENDER_MAX) {
        state->overflow = 1ul;
        return;
    }
    state->render[state->render_count * 2ul] = name;
    state->render[state->render_count * 2ul + 1ul] = value;
    ++state->render_count;
}

static void v9x_d3d_svga_stage(V9X_D3D_SVGA_STATE *state, v9x_u32 unit,
                               v9x_u32 name, v9x_u32 value)
{
    v9x_u32 at = state->texture_count[unit];

    if (at >= V9X_D3D_SVGA_TEXTURE_MAX) {
        state->overflow = 1ul;
        return;
    }
    state->texture[unit][at * 2ul] = name;
    state->texture[unit][at * 2ul + 1ul] = value;
    state->texture_count[unit] = at + 1ul;
}

static int v9x_d3d_svga_compare_ok(v9x_u32 func)
{
    return func >= V9X_R3D_CMP_NEVER && func <= V9X_R3D_CMP_ALWAYS;
}

static int v9x_d3d_svga_stencil_op_ok(v9x_u32 op)
{
    return op >= V9X_R3D_STENCILOP_KEEP && op <= V9X_R3D_STENCILOP_DECR;
}

static v9x_u32 v9x_d3d_svga_float_bits(float value)
{
    union {
        float number;
        v9x_u32 bits;
    } both;

    both.number = value;
    return both.bits;
}

/* Whether the application's alpha test already discards alpha 0, so a
 * keyed texel needs no test of its own. */
static int v9x_d3d_svga_fails_zero(v9x_u32 func, v9x_u32 ref)
{
    switch (func) {
    case V9X_R3D_CMP_NEVER:
    case V9X_R3D_CMP_GREATER:
        return 1;
    case V9X_R3D_CMP_GREATEREQUAL:
    case V9X_R3D_CMP_EQUAL:
        return ref != 0ul;
    case V9X_R3D_CMP_NOTEQUAL:
        return ref == 0ul;
    }
    return 0;
}

/* Direct3D's filters as the one within a level and the one between
 * levels. D3DFILTER names the level first: MIPLINEAR is the nearest level
 * read bilinearly, LINEARMIPNEAREST two levels each point-sampled, as the
 * other engines here read them. */
static int v9x_d3d_svga_filter(v9x_u32 filter, v9x_u32 *within,
                               v9x_u32 *between)
{
    *between = V9X_SVGA3D_TEX_FILTER_NONE;
    switch (filter) {
    case V9X_R3D_FILTER_NEAREST:
        *within = V9X_SVGA3D_TEX_FILTER_NEAREST;
        return 1;
    case V9X_R3D_FILTER_LINEAR:
        *within = V9X_SVGA3D_TEX_FILTER_LINEAR;
        return 1;
    case V9X_R3D_FILTER_MIPNEAREST:
        *within = V9X_SVGA3D_TEX_FILTER_NEAREST;
        *between = V9X_SVGA3D_TEX_FILTER_NEAREST;
        return 1;
    case V9X_R3D_FILTER_MIPLINEAR:
        *within = V9X_SVGA3D_TEX_FILTER_LINEAR;
        *between = V9X_SVGA3D_TEX_FILTER_NEAREST;
        return 1;
    case V9X_R3D_FILTER_LINEARMIPNEAREST:
        *within = V9X_SVGA3D_TEX_FILTER_NEAREST;
        *between = V9X_SVGA3D_TEX_FILTER_LINEAR;
        return 1;
    case V9X_R3D_FILTER_LINEARMIPLINEAR:
        *within = V9X_SVGA3D_TEX_FILTER_LINEAR;
        *between = V9X_SVGA3D_TEX_FILTER_LINEAR;
        return 1;
    }
    return 0;
}

/* A unit of a two-unit draw, whose combine the core states apart
 * (r3d.h), argument 2 being the unit before's result. The limits do not
 * claim MODULATE2X, and OpenGL's BLEND needs the environment colour. */
static int v9x_d3d_svga_combine_unit(const V9X_R3D_TEXTURE *sampler,
                                     v9x_u32 *colour, v9x_u32 *alpha)
{
    switch (sampler->color_op) {
    case V9X_R3D_ABI_COLOROP_REPLACE:
        *colour = V9X_SVGA3D_TC_SELECTARG1;
        break;
    case V9X_R3D_ABI_COLOROP_MODULATE:
        *colour = V9X_SVGA3D_TC_MODULATE;
        break;
    case V9X_R3D_ABI_COLOROP_DECALALPHA:
        *colour = V9X_SVGA3D_TC_BLENDTEXTUREALPHA;
        break;
    case V9X_R3D_COLOROP_ADD:
        *colour = V9X_SVGA3D_TC_ADD;
        break;
    default:
        return 0;
    }
    switch (sampler->alpha_op) {
    case V9X_R3D_ABI_ALPHAOP_FRAGMENT:
        *alpha = V9X_SVGA3D_TC_SELECTARG2;
        return 1;
    case V9X_R3D_ABI_ALPHAOP_REPLACE:
        *alpha = V9X_SVGA3D_TC_SELECTARG1;
        return 1;
    case V9X_R3D_ABI_ALPHAOP_MODULATE:
        *alpha = V9X_SVGA3D_TC_MODULATE;
        return 1;
    }
    return 0;
}

/*
 * The DirectX 5 texture blends as stage 0's combiners, argument 1 the
 * texel and argument 2 the vertex. DECAL and COPY take the texel whole;
 * MODULATE takes the texel's alpha when the format has one and the
 * vertex's otherwise; MODULATEALPHA multiplies both; DECALALPHA and ADD
 * keep the vertex's alpha. alpha_diffuse (r3d.h) makes DECAL and MODULATE
 * take the vertex's.
 */
static int v9x_d3d_svga_combine(const V9X_R3D_TEXTURE *sampler,
                                int has_alpha, v9x_u32 *colour,
                                v9x_u32 *alpha)
{
    int texel_alpha = sampler->alpha_diffuse == 0ul;

    /* A decal stage (limits color_input): the vertex's colour as it is,
     * and the texel's alpha alone or times the vertex's. */
    if (sampler->color_op == V9X_R3D_COLOROP_INPUT) {
        *colour = V9X_SVGA3D_TC_SELECTARG2;
        *alpha = sampler->alpha_op == V9X_R3D_ABI_ALPHAOP_MODULATE
                     ? V9X_SVGA3D_TC_MODULATE : V9X_SVGA3D_TC_SELECTARG1;
        return 1;
    }

    switch (sampler->op) {
    case V9X_R3D_TEXOP_DECAL:
    case V9X_R3D_TEXOP_COPY:
        *colour = V9X_SVGA3D_TC_SELECTARG1;
        *alpha = texel_alpha ? V9X_SVGA3D_TC_SELECTARG1
                             : V9X_SVGA3D_TC_SELECTARG2;
        return 1;
    case V9X_R3D_TEXOP_MODULATE:
        *colour = V9X_SVGA3D_TC_MODULATE;
        *alpha = texel_alpha && has_alpha ? V9X_SVGA3D_TC_SELECTARG1
                                          : V9X_SVGA3D_TC_SELECTARG2;
        return 1;
    case V9X_R3D_TEXOP_MODULATEALPHA:
        *colour = V9X_SVGA3D_TC_MODULATE;
        *alpha = V9X_SVGA3D_TC_MODULATE;
        return 1;
    case V9X_R3D_TEXOP_DECALALPHA:
        *colour = V9X_SVGA3D_TC_BLENDTEXTUREALPHA;
        *alpha = V9X_SVGA3D_TC_SELECTARG2;
        return 1;
    case V9X_R3D_TEXOP_ADD:
        *colour = V9X_SVGA3D_TC_ADD;
        *alpha = V9X_SVGA3D_TC_SELECTARG2;
        return 1;
    }
    return 0;
}

/*
 * How a stage's texture is sampled: addresses, filters, border and level
 * of detail, for the combiners and for a pixel shader alike. An axis whose
 * own address is stated takes it (r3d.h), MIRRORONCE among them, which is
 * SVGA3D's fifth as it is Direct3D's.
 */
static v9x_u32 v9x_d3d_svga_sampler(const V9X_R3D_TEXTURE *sampler,
                                    v9x_u32 unit,
                                    const V9X_D3D_SVGA_TEXTURE *resolved,
                                    V9X_D3D_SVGA_STATE *state)
{
    v9x_u32 u = sampler->address_u != 0ul ? sampler->address_u
                                          : sampler->address;
    v9x_u32 v = sampler->address_v != 0ul ? sampler->address_v
                                          : sampler->address;
    v9x_u32 min_filter;
    v9x_u32 mag_filter;
    v9x_u32 mip_filter;
    v9x_u32 unused;

    if (u < V9X_R3D_ADDRESS_WRAP || u > V9X_R3D_ADDRESS_MIRRORONCE ||
        v < V9X_R3D_ADDRESS_WRAP || v > V9X_R3D_ADDRESS_MIRRORONCE) {
        return V9X_D3D_SVGA_REFUSE_ADDRESS;
    }
    if (!v9x_d3d_svga_filter(sampler->min_filter, &min_filter,
                             &mip_filter) ||
        !v9x_d3d_svga_filter(sampler->mag_filter, &mag_filter, &unused)) {
        return V9X_D3D_SVGA_REFUSE_FILTER;
    }
    if (resolved->levels <= 1ul) {
        mip_filter = V9X_SVGA3D_TEX_FILTER_NONE;
    }
    if (sampler->anisotropy >= 2ul) {
        min_filter = V9X_SVGA3D_TEX_FILTER_ANISOTROPIC;
        v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_ANISOTROPY,
                           sampler->anisotropy);
    }
    /* A cube's faces do not repeat, whatever the stage says. */
    if (resolved->cube) {
        u = V9X_SVGA3D_TEX_ADDRESS_CLAMP;
        v = V9X_SVGA3D_TEX_ADDRESS_CLAMP;
    }
    if (resolved->cube || resolved->volume) {
        v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_ADDRESSW, u);
    }
    v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_ADDRESSU, u);
    v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_ADDRESSV, v);
    v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_MINFILTER, min_filter);
    v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_MAGFILTER, mag_filter);
    v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_MIPFILTER, mip_filter);
    v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_BORDERCOLOR,
                       sampler->border);
    v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_LOD_BIAS,
                       sampler->lod_bias);
    return V9X_D3D_SVGA_REFUSE_NONE;
}

static v9x_u32 v9x_d3d_svga_map_texture(const V9X_R3D_DRAW *draw,
                                        v9x_u32 unit,
                                        const V9X_D3D_SVGA_TEXTURE *resolved,
                                        V9X_D3D_SVGA_STATE *state)
{
    const V9X_R3D_TEXTURE *sampler =
        unit == 0ul ? &draw->texture : &draw->texture1;
    int two = draw->texcoords1 != 0;
    v9x_u32 colour;
    v9x_u32 alpha;
    v9x_u32 reason;

    if (resolved == 0 || !resolved->known) {
        return V9X_D3D_SVGA_REFUSE_FORMAT;
    }
    if (two ? !v9x_d3d_svga_combine_unit(sampler, &colour, &alpha)
            : !v9x_d3d_svga_combine(sampler, resolved->has_alpha, &colour,
                                    &alpha)) {
        return V9X_D3D_SVGA_REFUSE_OP;
    }
    reason = v9x_d3d_svga_sampler(sampler, unit, resolved, state);
    if (reason != V9X_D3D_SVGA_REFUSE_NONE) {
        return reason;
    }

    /* A key enabled with no key on the surface means nothing. */
    if (draw->color_key_enable != 0ul && resolved->has_key) {
        /* Two units' alphas do not say which texel was the key's. */
        if (two) {
            return V9X_D3D_SVGA_REFUSE_KEY;
        }
        state->keyed = 1ul;
        if (draw->alpha_test_enable != 0ul &&
            !v9x_d3d_svga_fails_zero(draw->alpha_func,
                                     draw->alpha_ref &
                                         V9X_D3D_SVGA_ALPHA_REF_MASK)) {
            return V9X_D3D_SVGA_REFUSE_KEY;
        }
        /* The keyed texel's 0 has to reach the test. Where alpha decides
         * nothing but the key it is the texel's alone, so a vertex alpha
         * of 0 does not discard the triangle (Croc's logo on the RV280,
         * 2026-12-01); otherwise the vertex's is multiplied in. */
        if (draw->blend_enable == 0ul && draw->alpha_test_enable == 0ul) {
            alpha = V9X_SVGA3D_TC_SELECTARG1;
        } else if (alpha == V9X_SVGA3D_TC_SELECTARG2) {
            alpha = V9X_SVGA3D_TC_MODULATE;
        }
    }

    /* An XRGB8888 texture's copy is A8R8G8B8, its unused byte whatever it
     * is (d3d_svga.c), so a format without alpha takes its one from the
     * texture factor and never from the texel. */
    if (!resolved->has_alpha && state->keyed == 0ul &&
        colour == V9X_SVGA3D_TC_BLENDTEXTUREALPHA) {
        colour = V9X_SVGA3D_TC_SELECTARG1;
    }
    v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_ALPHAARG1,
                       resolved->has_alpha || state->keyed != 0ul
                           ? V9X_SVGA3D_TA_TEXTURE
                           : V9X_SVGA3D_TA_TFACTOR);
    v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_COLOROP, colour);
    v9x_d3d_svga_stage(state, unit, V9X_SVGA3D_TS_ALPHAOP, alpha);
    /* D3DWRAPCOORD_0 and _1: the cylindrical wrap of u and v. */
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_WRAP0 + unit,
                        (sampler->wrap_u != 0ul ? 1ul : 0ul) |
                        (sampler->wrap_v != 0ul ? 2ul : 0ul));
    state->textured = unit + 1ul;
    return V9X_D3D_SVGA_REFUSE_NONE;
}

static v9x_u32 v9x_d3d_svga_map_depth(const V9X_R3D_DRAW *draw,
                                      V9X_D3D_SVGA_STATE *state)
{
    const V9X_R3D_STENCIL *stencil = &draw->stencil;
    int bound = draw->depth.object != 0 && draw->depth.pitch != 0ul;

    if (draw->depth_enable != 0ul && bound) {
        if (!v9x_d3d_svga_compare_ok(draw->depth_func)) {
            return V9X_D3D_SVGA_REFUSE_DEPTH;
        }
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_ZENABLE, 1ul);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_ZWRITEENABLE,
                            draw->depth_write != 0ul ? 1ul : 0ul);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_ZFUNC, draw->depth_func);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_DEPTHBIAS,
                            draw->depth_bias);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_SLOPESCALEDEPTHBIAS,
                            draw->slope_bias);
        state->uses_depth = 1ul;
    } else {
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_ZENABLE, 0ul);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_ZWRITEENABLE, 0ul);
    }

    if (stencil->enable == 0ul || !bound) {
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_STENCILENABLE, 0ul);
        return V9X_D3D_SVGA_REFUSE_NONE;
    }
    if ((stencil->two_sided != 0ul &&
         (!v9x_d3d_svga_compare_ok(stencil->ccw_func) ||
          !v9x_d3d_svga_stencil_op_ok(stencil->ccw_fail) ||
          !v9x_d3d_svga_stencil_op_ok(stencil->ccw_zfail) ||
          !v9x_d3d_svga_stencil_op_ok(stencil->ccw_pass))) ||
        !v9x_d3d_svga_compare_ok(stencil->func) ||
        !v9x_d3d_svga_stencil_op_ok(stencil->fail) ||
        !v9x_d3d_svga_stencil_op_ok(stencil->zfail) ||
        !v9x_d3d_svga_stencil_op_ok(stencil->pass)) {
        return V9X_D3D_SVGA_REFUSE_STENCIL;
    }
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_STENCILENABLE, 1ul);
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_STENCILFUNC, stencil->func);
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_STENCILREF, stencil->ref);
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_STENCILMASK, stencil->mask);
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_STENCILWRITEMASK,
                        stencil->write_mask);
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_STENCILFAIL, stencil->fail);
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_STENCILZFAIL, stencil->zfail);
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_STENCILPASS, stencil->pass);
    /* The host's front is clockwise (the engine's FRONTWINDING), so its
     * other side is the counter-clockwise one Direct3D 9 names. */
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_STENCILENABLE2SIDED,
                        stencil->two_sided != 0ul ? 1ul : 0ul);
    if (stencil->two_sided != 0ul) {
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_CCWSTENCILFUNC,
                            stencil->ccw_func);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_CCWSTENCILFAIL,
                            stencil->ccw_fail);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_CCWSTENCILZFAIL,
                            stencil->ccw_zfail);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_CCWSTENCILPASS,
                            stencil->ccw_pass);
    }
    state->uses_depth = 1ul;
    return V9X_D3D_SVGA_REFUSE_NONE;
}

/* The scissor and write mask an explicit draw states. A scissor that is
 * empty or leaves the target is refused, not clamped, as elsewhere. */
static v9x_u32 v9x_d3d_svga_map_explicit(const V9X_R3D_DRAW *draw,
                                         V9X_D3D_SVGA_STATE *state)
{
    v9x_u32 writes = V9X_SVGA3D_COLOR_WRITE_ALL;

    if (draw->explicit_state != 0ul) {
        if (draw->scissor_left >= draw->scissor_right ||
            draw->scissor_top >= draw->scissor_bottom ||
            draw->scissor_right > draw->target.width ||
            draw->scissor_bottom > draw->target.height) {
            return V9X_D3D_SVGA_REFUSE_EXPLICIT;
        }
        state->scissor_enable = 1ul;
        state->scissor.x = draw->scissor_left;
        state->scissor.y = draw->scissor_top;
        state->scissor.width = draw->scissor_right - draw->scissor_left;
        state->scissor.height = draw->scissor_bottom - draw->scissor_top;
        writes = draw->write_mask & V9X_SVGA3D_COLOR_WRITE_ALL;
    }
    /* A target without alpha keeps its unused byte as the application left
     * it, as every other engine here leaves it. */
    if (draw->target_alpha == 0ul) {
        writes &= ~(v9x_u32)V9X_SVGA3D_COLOR_WRITE_ALPHA;
    }
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_SCISSORTESTENABLE,
                        state->scissor_enable);
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_COLORWRITEENABLE,
                        writes & ~draw->color_write_off);
    return V9X_D3D_SVGA_REFUSE_NONE;
}

/* A blend factor. The host's target has an alpha channel even where the
 * application's has none, whose alpha Direct3D reads as one: destination
 * alpha is then ONE, its inverse and the saturated source's share ZERO. */
static v9x_u32 v9x_d3d_svga_factor(const V9X_R3D_DRAW *draw, v9x_u32 factor)
{
    if (draw->target_alpha == 0ul) {
        if (factor == V9X_R3D_BLEND_DESTALPHA) {
            return V9X_R3D_BLEND_ONE;
        }
        if (factor == V9X_R3D_BLEND_INVDESTALPHA ||
            factor == V9X_R3D_BLEND_SRCALPHASAT) {
            return V9X_R3D_BLEND_ZERO;
        }
    }
    if (factor == V9X_R3D_BLEND_BLENDFACTOR) {
        return V9X_SVGA3D_BLEND_FACTOR;
    }
    if (factor == V9X_R3D_BLEND_INVBLENDFACTOR) {
        return V9X_SVGA3D_BLEND_INVFACTOR;
    }
    return factor;
}

/* Blending and the alpha test; the test is the key's where the application
 * has none of its own (v9x_d3d_svga_map_texture checked the rest). */
static v9x_u32 v9x_d3d_svga_map_pixels(const V9X_R3D_DRAW *draw,
                                       V9X_D3D_SVGA_STATE *state)
{
    v9x_u32 func = V9X_R3D_CMP_GREATER;
    v9x_u32 ref = 0ul;
    v9x_u32 src = draw->src_blend;
    v9x_u32 dst = draw->dst_blend;

    if (draw->alpha_test_enable != 0ul) {
        func = draw->alpha_func;
        ref = draw->alpha_ref & V9X_D3D_SVGA_ALPHA_REF_MASK;
        if (!v9x_d3d_svga_compare_ok(func)) {
            return V9X_D3D_SVGA_REFUSE_ALPHA;
        }
    }
    if (draw->alpha_test_enable != 0ul || state->keyed != 0ul) {
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_ALPHATESTENABLE, 1ul);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_ALPHAFUNC, func);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_ALPHAREF,
                            v9x_d3d_svga_float_bits(
                                (float)(long)ref / 255.0f));
    } else {
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_ALPHATESTENABLE, 0ul);
    }

    if (draw->blend_enable == 0ul) {
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_BLENDENABLE, 0ul);
        return V9X_D3D_SVGA_REFUSE_NONE;
    }
    /* BOTHSRCALPHA and BOTHINVSRCALPHA as the source set both factors, and
     * the destination's is not read. SVGA3D has no such factors. */
    if (src == V9X_R3D_BLEND_BOTHSRCALPHA) {
        src = V9X_R3D_BLEND_SRCALPHA;
        dst = V9X_R3D_BLEND_INVSRCALPHA;
    } else if (src == V9X_R3D_BLEND_BOTHINVSRCALPHA) {
        src = V9X_R3D_BLEND_INVSRCALPHA;
        dst = V9X_R3D_BLEND_SRCALPHA;
    }
    if (src < V9X_R3D_BLEND_ZERO || src > V9X_R3D_BLEND_INVBLENDFACTOR ||
        dst < V9X_R3D_BLEND_ZERO || dst > V9X_R3D_BLEND_INVBLENDFACTOR ||
        dst == V9X_R3D_BLEND_BOTHSRCALPHA ||
        dst == V9X_R3D_BLEND_BOTHINVSRCALPHA ||
        draw->blend_op > V9X_R3D_BLENDOP_MAX) {
        return V9X_D3D_SVGA_REFUSE_BLEND;
    }
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_BLENDENABLE, 1ul);
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_SRCBLEND,
                        v9x_d3d_svga_factor(draw, src));
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_DSTBLEND,
                        v9x_d3d_svga_factor(draw, dst));
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_BLENDCOLOR, draw->blend_factor);
    /* The operations are numbered alike; 0 is every caller's plain ADD. */
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_BLENDEQUATION,
                        draw->blend_op != 0ul ? draw->blend_op
                                              : V9X_SVGA3D_BLENDEQ_ADD);
    return V9X_D3D_SVGA_REFUSE_NONE;
}

v9x_u32 v9x_d3d_svga_map_draw(const V9X_R3D_DRAW *draw,
                              const V9X_D3D_SVGA_TEXTURE *resolved,
                              V9X_D3D_SVGA_STATE *state)
{
    v9x_u32 reason;
    v9x_u32 unit;

    state->render_count = 0ul;
    for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
        state->texture_count[unit] = 0ul;
    }
    state->textured = 0ul;
    state->keyed = 0ul;
    state->uses_depth = 0ul;
    state->scissor_enable = 0ul;
    state->overflow = 0ul;

    if (draw->target.format != V9X_R3D_FORMAT_RGB565 &&
        draw->target.format != V9X_R3D_FORMAT_XRGB1555 &&
        draw->target.format != V9X_R3D_FORMAT_XRGB8888) {
        return V9X_D3D_SVGA_REFUSE_TARGET;
    }
    if (draw->texture.levels != 0 || draw->texture.level_count != 0ul ||
        draw->texture1.levels != 0 ||
        (draw->texcoords1 == 0) != (draw->texture1.object == 0) ||
        (draw->texcoords1 != 0 && draw->texture.object == 0)) {
        return V9X_D3D_SVGA_REFUSE_EXPLICIT;
    }
    if (draw->shade_mode != V9X_R3D_SHADE_FLAT &&
        draw->shade_mode != V9X_R3D_SHADE_GOURAUD) {
        return V9X_D3D_SVGA_REFUSE_SHADE;
    }
    reason = v9x_d3d_svga_map_explicit(draw, state);
    if (reason == V9X_D3D_SVGA_REFUSE_NONE) {
        reason = v9x_d3d_svga_map_depth(draw, state);
    }
    if (reason == V9X_D3D_SVGA_REFUSE_NONE && draw->texture.object != 0) {
        reason = v9x_d3d_svga_map_texture(draw, 0ul, resolved, state);
    }
    if (reason == V9X_D3D_SVGA_REFUSE_NONE && draw->texcoords1 != 0) {
        reason = v9x_d3d_svga_map_texture(
            draw, 1ul, resolved != 0 ? resolved + 1 : 0, state);
    }
    if (reason == V9X_D3D_SVGA_REFUSE_NONE) {
        reason = v9x_d3d_svga_map_pixels(draw, state);
    }
    if (reason != V9X_D3D_SVGA_REFUSE_NONE) {
        return reason;
    }
    if (state->textured == 0ul) {
        v9x_d3d_svga_stage(state, 0ul, V9X_SVGA3D_TS_COLOROP,
                           V9X_SVGA3D_TC_SELECTARG2);
        v9x_d3d_svga_stage(state, 0ul, V9X_SVGA3D_TS_ALPHAOP,
                           V9X_SVGA3D_TC_SELECTARG2);
    }
    if (state->textured < 2ul) {
        v9x_d3d_svga_stage(state, 1ul, V9X_SVGA3D_TS_COLOROP,
                           V9X_SVGA3D_TC_DISABLE);
        v9x_d3d_svga_stage(state, 1ul, V9X_SVGA3D_TS_ALPHAOP,
                           V9X_SVGA3D_TC_DISABLE);
    }

    /* SVGA3D_SHADEMODE_FLAT and _SMOOTH are Direct3D's numbers. */
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_SHADEMODE, draw->shade_mode);
    v9x_d3d_svga_render(state, V9X_SVGA3D_RS_SPECULARENABLE,
                        draw->specular_enable != 0ul ? 1ul : 0ul);
    if (draw->fog_enable != 0ul) {
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_FOGENABLE, 1ul);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_FOGMODE,
                            V9X_SVGA3D_FOG_PER_VERTEX);
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_FOGCOLOR,
                            draw->fog_color);
    } else {
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_FOGENABLE, 0ul);
    }
    return V9X_D3D_SVGA_REFUSE_NONE;
}

v9x_u32 v9x_d3d_svga_map_shader(const V9X_R3D_DRAW *draw,
                                const V9X_R3D_TEXTURE *textures,
                                const V9X_D3D_SVGA_TEXTURE *resolved,
                                v9x_u32 bound, V9X_D3D_SVGA_STATE *state)
{
    v9x_u32 reason = v9x_d3d_svga_map_draw(draw, 0, state);
    v9x_u32 unit;

    if (reason != V9X_D3D_SVGA_REFUSE_NONE) {
        return reason;
    }
    for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
        if ((bound & (1ul << unit)) == 0ul) {
            continue;
        }
        if (!resolved[unit].known) {
            return V9X_D3D_SVGA_REFUSE_FORMAT;
        }
        reason = v9x_d3d_svga_sampler(&textures[unit], unit, &resolved[unit],
                                      state);
        if (reason != V9X_D3D_SVGA_REFUSE_NONE) {
            return reason;
        }
        v9x_d3d_svga_render(state, V9X_SVGA3D_RS_WRAP0 + unit, 0ul);
    }
    return V9X_D3D_SVGA_REFUSE_NONE;
}

/* A channel's field widened to eight bits, its top bits repeated below. */
static v9x_u32 v9x_d3d_svga_channel(v9x_u32 texel, v9x_u32 mask)
{
    v9x_u32 value;
    v9x_u32 width = 0ul;

    if (mask == 0ul) {
        return 0xfful;
    }
    value = texel & mask;
    while ((mask & 1ul) == 0ul) {
        mask >>= 1;
        value >>= 1;
    }
    while (mask != 0ul) {
        mask >>= 1;
        ++width;
    }
    /* Widths here are 1, 4, 5, 6 and 8: at most three repeats for the one
     * bit, one for the rest. */
    while (width < 8ul) {
        value = (value << width) | value;
        width *= 2ul;
    }
    return value >> (width - 8ul);
}

v9x_u32 v9x_d3d_svga_key_texel(const V9X_D3D_SVGA_LAYOUT *layout,
                               v9x_u32 key, v9x_u32 texel)
{
    v9x_u32 colour_mask =
        layout->red_mask | layout->green_mask | layout->blue_mask;
    v9x_u32 colour =
        (v9x_d3d_svga_channel(texel, layout->red_mask) << 16) |
        (v9x_d3d_svga_channel(texel, layout->green_mask) << 8) |
        v9x_d3d_svga_channel(texel, layout->blue_mask);

    if (((texel ^ key) & colour_mask) == 0ul) {
        return colour;
    }
    return colour |
           (v9x_d3d_svga_channel(texel, layout->alpha_mask) << 24);
}

v9x_u32 v9x_d3d_svga_fill_colour(v9x_u32 format, v9x_u32 value)
{
    V9X_D3D_SVGA_LAYOUT layout;

    if (format == V9X_R3D_FORMAT_XRGB8888) {
        return value;
    }
    layout.bytes = 2ul;
    layout.alpha_mask = 0ul;
    layout.blue_mask = 0x001ful;
    if (format == V9X_R3D_FORMAT_XRGB1555) {
        layout.red_mask = 0x7c00ul;
        layout.green_mask = 0x03e0ul;
    } else {
        layout.red_mask = 0xf800ul;
        layout.green_mask = 0x07e0ul;
    }
    /* A key no texel can equal: every colour bit of `value` inverted. */
    return v9x_d3d_svga_key_texel(&layout, ~value, value);
}
