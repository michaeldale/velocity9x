/*
 * The neutral draw description to RS690 3D builder state; see
 * d3d_rs690_map.h. The register meaning behind each code is in
 * rs690_3d.h; the texture combine choices are d3d_r128_map.c's reading of
 * Direct3D's DX5 texture blends.
 */
#include "d3d_rs690_map.h"
#include "velocity9x/r3d_abi.h"      /* V9X_R3D_ABI_COLOROP_*, _ALPHAOP_* */

#define V9X_D3D_RS690_ALPHA_REF_MASK 0xfful
#define V9X_D3D_RS690_FOG_COLOR_MASK 0x00fffffful
/* An 8-bit stencil uses the low byte of Direct3D's reference and masks. */
#define V9X_D3D_RS690_STENCIL_BYTE   0xfful
#define V9X_D3D_RS690_KEY16_MASK     0x0000fffful
/* The colour bits of each keyed format, as Direct3D compares them. */
#define V9X_D3D_RS690_KEY1555_COLOUR 0x00007ffful
#define V9X_D3D_RS690_KEY4444_COLOUR 0x00000ffful
#define V9X_D3D_RS690_KEY8888_COLOUR 0x00fffffful

/* The render interface's write-mask bits (r3d_abi.h V9X_R3D_ABI_WRITE_*). */
#define V9X_D3D_RS690_WRITE_RED      1ul
#define V9X_D3D_RS690_WRITE_GREEN    2ul
#define V9X_D3D_RS690_WRITE_BLUE     4ul

/* The builder's texture limit (TX_FORMAT0's 11-bit size fields). */
#define V9X_D3D_RS690_TEXTURE_SIDE_MAX V9X_RS690_TEX_SIZE_MAX

/* Direct3D's compare functions, NEVER to ALWAYS, as ZB_ZSTENCILCNTL
 * numbers them: LEQUAL and EQUAL, GEQUAL and GREATER trade places. */
static int v9x_d3d_rs690_depth_func(v9x_u32 func, v9x_u32 *code)
{
    static const v9x_u32 codes[8] = {
        V9X_RS690_ZFUNC_NEVER, V9X_RS690_ZFUNC_LESS, V9X_RS690_ZFUNC_EQUAL,
        V9X_RS690_ZFUNC_LEQUAL, V9X_RS690_ZFUNC_GREATER,
        V9X_RS690_ZFUNC_NOTEQUAL, V9X_RS690_ZFUNC_GEQUAL,
        V9X_RS690_ZFUNC_ALWAYS
    };

    if (func < V9X_R3D_CMP_NEVER || func > V9X_R3D_CMP_ALWAYS) {
        return 0;
    }
    *code = codes[func - V9X_R3D_CMP_NEVER];
    return 1;
}

/* Direct3D's stencil ops (V9X_R3D_STENCILOP_*, KEEP 1 to DECR 8) less one
 * are ZB_ZSTENCILCNTL's R300_ZS_*: INCRSAT and DECRSAT its saturating
 * INCR and DECR, INCR and DECR its wrapping pair (Mesa r300_reg.h and
 * r300_translate_stencil_op). V9XRS3D measured KEEP and REPLACE on
 * M-NZHWBR (docs\decisions\2026-12-09-rv380-x600-z24-stencil.md); the
 * others are the header's until V9XD32 draws them. */
static int v9x_d3d_rs690_stencil_op(v9x_u32 op, v9x_u32 *code)
{
    if (op < V9X_R3D_STENCILOP_KEEP || op > V9X_R3D_STENCILOP_DECR) {
        return 0;
    }
    *code = op - V9X_R3D_STENCILOP_KEEP;
    return 1;
}

/* The alpha test's are Direct3D's less one (FG_ALPHA_FUNC 10:8). */
static int v9x_d3d_rs690_alpha_func(v9x_u32 func, v9x_u32 *code)
{
    if (func < V9X_R3D_CMP_NEVER || func > V9X_R3D_CMP_ALWAYS) {
        return 0;
    }
    *code = func - V9X_R3D_CMP_NEVER;
    return 1;
}

/*
 * Direct3D's blend factors to RB3D_CBLEND's GL codes. Destination alpha
 * is refused: neither target this engine draws keeps any (RGB565,
 * XRGB8888). SRCALPHASAT is a source factor only.
 */
static int v9x_d3d_rs690_factor(v9x_u32 factor, int source, v9x_u32 *code)
{
    switch (factor) {
    case V9X_R3D_BLEND_ZERO:
        *code = V9X_RS690_BLEND_ZERO;
        return 1;
    case V9X_R3D_BLEND_ONE:
        *code = V9X_RS690_BLEND_ONE;
        return 1;
    case V9X_R3D_BLEND_SRCCOLOR:
        *code = V9X_RS690_BLEND_SRC_COLOR;
        return 1;
    case V9X_R3D_BLEND_INVSRCCOLOR:
        *code = V9X_RS690_BLEND_INV_SRC_COLOR;
        return 1;
    case V9X_R3D_BLEND_SRCALPHA:
        *code = V9X_RS690_BLEND_SRC_ALPHA;
        return 1;
    case V9X_R3D_BLEND_INVSRCALPHA:
        *code = V9X_RS690_BLEND_INV_SRC_ALPHA;
        return 1;
    case V9X_R3D_BLEND_DESTCOLOR:
        *code = V9X_RS690_BLEND_DST_COLOR;
        return 1;
    case V9X_R3D_BLEND_INVDESTCOLOR:
        *code = V9X_RS690_BLEND_INV_DST_COLOR;
        return 1;
    case V9X_R3D_BLEND_SRCALPHASAT:
        if (source) {
            *code = V9X_RS690_BLEND_SRC_ALPHA_SAT;
            return 1;
        }
        return 0;
    }
    return 0;
}

/*
 * The filter level 0 is sampled with. Mip chains are placed but not
 * sampled, so a mip filter means the filter it uses within a level:
 * MIPNEAREST and LINEARMIPNEAREST point-sample a level, MIPLINEAR and
 * LINEARMIPLINEAR filter it bilinearly (the reading d3d_r128_map.c takes
 * from Mesa's r128 mapping).
 */
static int v9x_d3d_rs690_filter(v9x_u32 filter, v9x_u32 *code)
{
    switch (filter) {
    case V9X_R3D_FILTER_NEAREST:
    case V9X_R3D_FILTER_MIPNEAREST:
    case V9X_R3D_FILTER_LINEARMIPNEAREST:
        *code = V9X_RS690_TEXFILTER_NEAREST;
        return 1;
    case V9X_R3D_FILTER_LINEAR:
    case V9X_R3D_FILTER_MIPLINEAR:
    case V9X_R3D_FILTER_LINEARMIPLINEAR:
        *code = V9X_RS690_TEXFILTER_LINEAR;
        return 1;
    }
    return 0;
}

/*
 * Direct3D's DX5 texture blends. DECAL and COPY take the texel's colour
 * and alpha (an RGB565 texel's alpha reads as one). MODULATE multiplies
 * the colours and takes the texel's alpha when it has one, the vertex's
 * otherwise. MODULATEALPHA multiplies both. DECALALPHA blends the diffuse
 * toward the texel by the texel's alpha, and ADD adds them; both keep the
 * diffuse alpha (Direct3D 6's SELECTARG2 for them). The mask forms are not
 * built.
 */
static int v9x_d3d_rs690_combine(v9x_u32 op, int has_alpha,
                                 struct v9x_rs690_3d_state *state)
{
    switch (op) {
    case V9X_R3D_TEXOP_DECAL:
    case V9X_R3D_TEXOP_COPY:
        state->texture.combine = V9X_RS690_TEXCOMBINE_REPLACE;
        state->texture_alpha = V9X_RS690_TEXALPHA_TEXEL;
        return 1;
    case V9X_R3D_TEXOP_MODULATE:
        state->texture.combine = V9X_RS690_TEXCOMBINE_MODULATE;
        state->texture_alpha = has_alpha ? V9X_RS690_TEXALPHA_TEXEL
                                         : V9X_RS690_TEXALPHA_DIFFUSE;
        return 1;
    case V9X_R3D_TEXOP_MODULATEALPHA:
        state->texture.combine = V9X_RS690_TEXCOMBINE_MODULATE;
        state->texture_alpha = V9X_RS690_TEXALPHA_MODULATE;
        return 1;
    case V9X_R3D_TEXOP_DECALALPHA:
        state->texture.combine = V9X_RS690_TEXCOMBINE_DECALALPHA;
        state->texture_alpha = V9X_RS690_TEXALPHA_DIFFUSE;
        return 1;
    case V9X_R3D_TEXOP_ADD:
        state->texture.combine = V9X_RS690_TEXCOMBINE_ADD;
        state->texture_alpha = V9X_RS690_TEXALPHA_DIFFUSE;
        return 1;
    }
    return 0;
}

/* A unit's texture and sampling: format, shape, addressing, one filter
 * both ways and the mip chain, into out. The combine and the key are the
 * caller's. */
static v9x_u32 v9x_d3d_rs690_map_sampler(const V9X_R3D_TEXTURE *sampler,
                                         const V9X_D3D_RS690_TEXTURE *resolved,
                                         v9x_u32 vram_base,
                                         struct v9x_rs690_3d_texture *out)
{
    v9x_u32 min_filter;
    v9x_u32 mag_filter;

    /* The cylindrical WRAPU/WRAPV states have no chip function. */
    if (sampler->wrap_u != 0ul || sampler->wrap_v != 0ul) {
        return V9X_D3D_RS690_REFUSE_TEXTURE_ADDRESS;
    }
    switch (sampler->address) {
    case V9X_R3D_ADDRESS_WRAP:
        out->address = V9X_RS690_TEXADDR_WRAP;
        break;
    case V9X_R3D_ADDRESS_CLAMP:
        out->address = V9X_RS690_TEXADDR_CLAMP;
        break;
    default:
        return V9X_D3D_RS690_REFUSE_TEXTURE_ADDRESS;
    }
    /* One filter both ways in the builder. */
    if (!v9x_d3d_rs690_filter(sampler->min_filter, &min_filter) ||
        !v9x_d3d_rs690_filter(sampler->mag_filter, &mag_filter) ||
        min_filter != mag_filter) {
        return V9X_D3D_RS690_REFUSE_TEXTURE_FILTER;
    }
    out->offset = vram_base + resolved->offset;
    out->pitch_bytes = resolved->pitch_bytes;
    out->format = resolved->format;
    out->width = resolved->width;
    out->height = resolved->height;
    out->filter = min_filter;

    /* Mipmapping: a mip form of the minification filter on a chain placed
     * in the chip's layout. The filter between levels is the DX5 name's:
     * MIPNEAREST and MIPLINEAR nearest, the LINEARMIP forms linear. */
    if (resolved->levels > 1ul) {
        switch (sampler->min_filter) {
        case V9X_R3D_FILTER_MIPNEAREST:
        case V9X_R3D_FILTER_MIPLINEAR:
            out->mip_filter = V9X_RS690_MIPFILTER_NEAREST;
            out->levels = resolved->levels;
            break;
        case V9X_R3D_FILTER_LINEARMIPNEAREST:
        case V9X_R3D_FILTER_LINEARMIPLINEAR:
            out->mip_filter = V9X_RS690_MIPFILTER_LINEAR;
            out->levels = resolved->levels;
            break;
        }
    }
    return V9X_D3D_RS690_REFUSE_NONE;
}

/* A resolved texture the builder can sample at all. */
static v9x_u32 v9x_d3d_rs690_check_resolved(
    const V9X_D3D_RS690_TEXTURE *resolved)
{
    if (resolved == 0 || resolved->format == V9X_D3D_RS690_TEXTURE_UNKNOWN) {
        return V9X_D3D_RS690_REFUSE_TEXTURE_FORMAT;
    }
    if (resolved->width == 0ul || resolved->height == 0ul ||
        resolved->width > V9X_D3D_RS690_TEXTURE_SIDE_MAX ||
        resolved->height > V9X_D3D_RS690_TEXTURE_SIDE_MAX) {
        return V9X_D3D_RS690_REFUSE_TEXTURE_SHAPE;
    }
    return V9X_D3D_RS690_REFUSE_NONE;
}

static v9x_u32 v9x_d3d_rs690_map_texture(const V9X_R3D_DRAW *draw,
                                         const V9X_D3D_RS690_TEXTURE *resolved,
                                         v9x_u32 vram_base,
                                         struct v9x_rs690_3d_state *state)
{
    const V9X_R3D_TEXTURE *sampler = &draw->texture;
    v9x_u32 reason;

    reason = v9x_d3d_rs690_check_resolved(resolved);
    if (reason != V9X_D3D_RS690_REFUSE_NONE) {
        return reason;
    }
    /* A source colour key: the texture unit's chroma key in FORCE mode
     * kills a fragment whose texel matches (under bilinear, any texel of
     * the footprint). It compares the texel as stored, alpha bits and all
     * (docs\decisions\2026-11-06-rs690-colour-key.md), so for a format
     * with bits outside the colour the draw path rewrites the matching
     * texels into the key first (v9x_d3d_rs690_key_texel), and the key is
     * compared at the texel's width. Enabled with no key on the texture,
     * it means nothing. */
    if (draw->color_key_enable != 0ul && resolved->has_key) {
        state->texture.chroma_mode = V9X_RS690_CHROMA_FORCE;
        state->texture.chroma_key =
            v9x_d3d_rs690_key_texel(resolved->format, resolved->key,
                                    resolved->key);
    }
    reason = v9x_d3d_rs690_map_sampler(sampler, resolved, vram_base,
                                       &state->texture);
    if (reason != V9X_D3D_RS690_REFUSE_NONE) {
        return reason;
    }
    if (!v9x_d3d_rs690_combine(sampler->op, resolved->has_alpha, state)) {
        return V9X_D3D_RS690_REFUSE_TEXTURE_OP;
    }
    /* A DX6+ stage whose alpha selects the vertex's (r3d.h alpha_diffuse):
     * MODULATE and DECAL take the vertex's alpha even from a texture that
     * has its own, which the DX5 blend alone would not. */
    if (sampler->alpha_diffuse != 0ul &&
        (sampler->op == V9X_R3D_TEXOP_MODULATE ||
         sampler->op == V9X_R3D_TEXOP_DECAL ||
         sampler->op == V9X_R3D_TEXOP_COPY)) {
        state->texture_alpha = V9X_RS690_TEXALPHA_DIFFUSE;
    }
    state->textured = 1ul;
    return V9X_D3D_RS690_REFUSE_NONE;
}

/* A two-unit draw's combine for one stage, from the render interface's
 * colour and alpha ops (both units carry them, r3d.h): the colour
 * REPLACE, MODULATE, DECALALPHA or ADD; the alpha the stage's input
 * (FRAGMENT), the texel's, or their product. */
static int v9x_d3d_rs690_unit_ops(const V9X_R3D_TEXTURE *sampler,
                                  v9x_u32 *combine, v9x_u32 *alpha)
{
    switch (sampler->color_op) {
    case V9X_R3D_ABI_COLOROP_REPLACE:
        *combine = V9X_RS690_TEXCOMBINE_REPLACE;
        break;
    case V9X_R3D_ABI_COLOROP_MODULATE:
        *combine = V9X_RS690_TEXCOMBINE_MODULATE;
        break;
    case V9X_R3D_ABI_COLOROP_DECALALPHA:
        *combine = V9X_RS690_TEXCOMBINE_DECALALPHA;
        break;
    case V9X_R3D_COLOROP_ADD:
        *combine = V9X_RS690_TEXCOMBINE_ADD;
        break;
    default:
        return 0;
    }
    switch (sampler->alpha_op) {
    case V9X_R3D_ABI_ALPHAOP_FRAGMENT:
        *alpha = V9X_RS690_TEXALPHA_DIFFUSE;
        break;
    case V9X_R3D_ABI_ALPHAOP_REPLACE:
        *alpha = V9X_RS690_TEXALPHA_TEXEL;
        break;
    case V9X_R3D_ABI_ALPHAOP_MODULATE:
        *alpha = V9X_RS690_TEXALPHA_MODULATE;
        break;
    default:
        return 0;
    }
    return 1;
}

/*
 * Two units, Direct3D's stages 0 and 1 in one pass (V9XRS3D TwoStage on
 * M-NZHWBR, docs\decisions\2026-12-09-rv380-x600-two-stage.md): both
 * samplers, both stages' ops, and no colour key on either keyed texture,
 * which the builder refuses with two stages.
 */
static v9x_u32 v9x_d3d_rs690_map_two(const V9X_R3D_DRAW *draw,
                                     const V9X_D3D_RS690_TEXTURE *resolved,
                                     const V9X_D3D_RS690_TEXTURE *resolved1,
                                     v9x_u32 vram_base,
                                     struct v9x_rs690_3d_state *state)
{
    v9x_u32 reason;

    reason = v9x_d3d_rs690_check_resolved(resolved);
    if (reason == V9X_D3D_RS690_REFUSE_NONE) {
        reason = v9x_d3d_rs690_check_resolved(resolved1);
    }
    if (reason == V9X_D3D_RS690_REFUSE_NONE) {
        reason = v9x_d3d_rs690_map_sampler(&draw->texture, resolved,
                                           vram_base, &state->texture);
    }
    if (reason == V9X_D3D_RS690_REFUSE_NONE) {
        reason = v9x_d3d_rs690_map_sampler(&draw->texture1, resolved1,
                                           vram_base, &state->texture1);
    }
    if (reason != V9X_D3D_RS690_REFUSE_NONE) {
        return reason;
    }
    if (draw->color_key_enable != 0ul &&
        (resolved->has_key || resolved1->has_key)) {
        return V9X_D3D_RS690_REFUSE_COLOR_KEY;
    }
    if (!v9x_d3d_rs690_unit_ops(&draw->texture, &state->texture.combine,
                                &state->texture_alpha) ||
        !v9x_d3d_rs690_unit_ops(&draw->texture1, &state->texture1.combine,
                                &state->texture1_alpha)) {
        return V9X_D3D_RS690_REFUSE_TEXTURE_OP;
    }
    state->textured = 1ul;
    state->textured1 = 1ul;
    return V9X_D3D_RS690_REFUSE_NONE;
}

/* An explicit draw's scissor and write mask, as the builder takes them.
 * The scissor must be a non-empty rectangle inside the target; one that
 * is not is refused rather than clamped, as the Rage 128's and the
 * Evergreen's are. A channel the write mask leaves out is masked. */
static int v9x_d3d_rs690_explicit(const V9X_R3D_DRAW *draw,
                                  struct v9x_rs690_3d_state *state)
{
    if (draw->scissor_left >= draw->scissor_right ||
        draw->scissor_top >= draw->scissor_bottom ||
        draw->scissor_right > draw->target.width ||
        draw->scissor_bottom > draw->target.height) {
        return 0;
    }
    state->scissor_enable = 1ul;
    state->scissor_left = draw->scissor_left;
    state->scissor_top = draw->scissor_top;
    state->scissor_right = draw->scissor_right;
    state->scissor_bottom = draw->scissor_bottom;
    if ((draw->write_mask & V9X_D3D_RS690_WRITE_RED) == 0ul) {
        state->masked_channels |= V9X_RS690_CHANNEL_RED;
    }
    if ((draw->write_mask & V9X_D3D_RS690_WRITE_GREEN) == 0ul) {
        state->masked_channels |= V9X_RS690_CHANNEL_GREEN;
    }
    if ((draw->write_mask & V9X_D3D_RS690_WRITE_BLUE) == 0ul) {
        state->masked_channels |= V9X_RS690_CHANNEL_BLUE;
    }
    return 1;
}

/* The bits of a texel Direct3D's colour key compares, and the texel's
 * own width; 0 for a format with no colour key here. */
static v9x_u32 v9x_d3d_rs690_key_colour_mask(v9x_u32 format,
                                             v9x_u32 *texel_mask)
{
    switch (format) {
    case V9X_RS690_TEXFMT_RGB565:
        *texel_mask = V9X_D3D_RS690_KEY16_MASK;
        return V9X_D3D_RS690_KEY16_MASK;
    case V9X_RS690_TEXFMT_ARGB1555:
        *texel_mask = V9X_D3D_RS690_KEY16_MASK;
        return V9X_D3D_RS690_KEY1555_COLOUR;
    case V9X_RS690_TEXFMT_ARGB4444:
        *texel_mask = V9X_D3D_RS690_KEY16_MASK;
        return V9X_D3D_RS690_KEY4444_COLOUR;
    case V9X_RS690_TEXFMT_ARGB8888:
    case V9X_RS690_TEXFMT_XRGB8888:
        *texel_mask = 0xfffffffful;
        return V9X_D3D_RS690_KEY8888_COLOUR;
    default:
        *texel_mask = 0ul;
        return 0ul;
    }
}

int v9x_d3d_rs690_key_rewrites(v9x_u32 format)
{
    v9x_u32 texel_mask;
    v9x_u32 colour = v9x_d3d_rs690_key_colour_mask(format, &texel_mask);

    return colour != 0ul && colour != texel_mask;
}

v9x_u32 v9x_d3d_rs690_key_texel(v9x_u32 format, v9x_u32 key, v9x_u32 texel)
{
    v9x_u32 texel_mask;
    v9x_u32 colour = v9x_d3d_rs690_key_colour_mask(format, &texel_mask);

    if (colour == 0ul || ((texel ^ key) & colour) != 0ul) {
        return texel & (colour != 0ul ? texel_mask : 0xfffffffful);
    }
    return key & texel_mask;
}

v9x_u32 v9x_d3d_rs690_map_draw(const V9X_R3D_DRAW *draw,
                               const V9X_D3D_RS690_TEXTURE *resolved,
                               v9x_u32 fb_gpu_base,
                               v9x_u32 vram_base,
                               v9x_u32 vram_bytes,
                               v9x_u32 depth_bytes,
                               struct v9x_rs690_3d_state *state)
{
    return v9x_d3d_rs690_map_draw2(draw, resolved, 0, fb_gpu_base, vram_base,
                                   vram_bytes, depth_bytes, state);
}

v9x_u32 v9x_d3d_rs690_map_draw2(const V9X_R3D_DRAW *draw,
                                const V9X_D3D_RS690_TEXTURE *resolved,
                                const V9X_D3D_RS690_TEXTURE *resolved1,
                                v9x_u32 fb_gpu_base,
                                v9x_u32 vram_base,
                                v9x_u32 vram_bytes,
                                v9x_u32 depth_bytes,
                                struct v9x_rs690_3d_state *state)
{
    unsigned char *bytes = (unsigned char *)state;
    int two_units = draw->texcoords1 != 0;
    v9x_u32 index;
    v9x_u32 code;

    for (index = 0ul; index < sizeof(*state); ++index) {
        bytes[index] = 0u;
    }

    /* The render interface's draws (OpenGL, Glide, 3DCIF) are drawn here
     * with their scissor and write mask (V9XRS3D ScissorTest and
     * ChannelMaskTest, byte-exact on M-GB8KRE, 2026-11-06). Until then
     * every one was refused, and with no fallback for this chip they drew
     * nothing (docs\decisions\2026-11-06-rs690-opengl-draws-nothing.md).
     * Levels in CPU memory are not sampled: those stay refused. A second
     * unit is drawn where the caller resolved one (the X1200's and X600's
     * two stages); without resolved1 it is refused as before. */
    if (draw->texture.levels != 0 || draw->texture.level_count != 0ul ||
        draw->texture1.levels != 0 || draw->texture1.level_count != 0ul ||
        (two_units && (resolved1 == 0 || draw->texture.object == 0 ||
                       draw->texture1.object == 0)) ||
        (!two_units && draw->texture1.object != 0)) {
        return V9X_D3D_RS690_REFUSE_EXPLICIT;
    }
    if (draw->explicit_state != 0ul &&
        !v9x_d3d_rs690_explicit(draw, state)) {
        return V9X_D3D_RS690_REFUSE_EXPLICIT;
    }
    switch (draw->target.format) {
    case V9X_R3D_FORMAT_RGB565:
        state->target.bytes_per_pixel = 2ul;
        break;
    case V9X_R3D_FORMAT_XRGB8888:
        /* The top byte is X: written, it would carry the fragment's alpha
         * (V9XD32 on M-GB8KRE read FF13579Bh for 0013579Bh). */
        state->target.bytes_per_pixel = 4ul;
        state->x_channel = 1ul;
        break;
    default:
        return V9X_D3D_RS690_REFUSE_TARGET;
    }
    /* Flat takes the first vertex's colours, Direct3D's convention. */
    if (draw->shade_mode != V9X_R3D_SHADE_GOURAUD &&
        draw->shade_mode != V9X_R3D_SHADE_FLAT) {
        return V9X_D3D_RS690_REFUSE_SHADE;
    }
    state->flat = draw->shade_mode == V9X_R3D_SHADE_FLAT ? 1ul : 0ul;
    state->specular = draw->specular_enable != 0ul ? 1ul : 0ul;
    /* Vertex fog: the factor in the specular alpha (the core puts table
     * fog's there too), the colour 00RRGGBBh. */
    if (draw->fog_enable != 0ul) {
        state->fog = 1ul;
        state->fog_color = draw->fog_color & V9X_D3D_RS690_FOG_COLOR_MASK;
    }

    state->target.fb_gpu_base = fb_gpu_base;
    state->target.fb_bytes = vram_base + vram_bytes;
    state->target.offset = vram_base + draw->target.offset;
    state->target.pitch_bytes = draw->target.pitch;
    state->target.width = draw->target.width;
    state->target.height = draw->target.height;
    /* The core culls before the engine sees a triangle. */
    state->cull = V9X_RS690_CULL_NONE;

    /* Depth needs the state, a bound Z16 or Z24S8 surface and a pitch.
     * A 4-byte Z surface is placed for the X1200 and X600 only
     * (d3d_rs690.c), so the X1300 never passes 4 here. */
    if (draw->depth_enable != 0ul && draw->depth.object != 0 &&
        draw->depth.pitch != 0ul) {
        if (depth_bytes != 2ul && depth_bytes != 4ul) {
            return V9X_D3D_RS690_REFUSE_DEPTH_SURFACE;
        }
        if (!v9x_d3d_rs690_depth_func(draw->depth_func, &code)) {
            return V9X_D3D_RS690_REFUSE_DEPTH_FUNC;
        }
        state->depth_enable = 1ul;
        state->depth_write = draw->depth_write != 0ul ? 1ul : 0ul;
        state->depth_func = code;
        state->depth_bytes = depth_bytes;
        state->depth_offset = vram_base + draw->depth.offset;
        state->depth_pitch_bytes = draw->depth.pitch;
    }

    /* The stencil, which the core states only where the depth surface has
     * one (d3d_state.c): Z24S8 bound, the test whether or not Z is. DX6-8
     * stencil is one-sided; DirectX 9's two-sided is not offered here. */
    if (draw->stencil.enable != 0ul) {
        if (draw->depth.object == 0 || draw->depth.pitch == 0ul ||
            depth_bytes != 4ul || draw->stencil.two_sided != 0ul ||
            !v9x_d3d_rs690_depth_func(draw->stencil.func,
                                      &state->stencil_func) ||
            !v9x_d3d_rs690_stencil_op(draw->stencil.fail,
                                      &state->stencil_fail) ||
            !v9x_d3d_rs690_stencil_op(draw->stencil.zfail,
                                      &state->stencil_zfail) ||
            !v9x_d3d_rs690_stencil_op(draw->stencil.pass,
                                      &state->stencil_pass)) {
            return V9X_D3D_RS690_REFUSE_STENCIL;
        }
        state->stencil_enable = 1ul;
        state->stencil_ref = draw->stencil.ref & V9X_D3D_RS690_STENCIL_BYTE;
        state->stencil_mask = draw->stencil.mask & V9X_D3D_RS690_STENCIL_BYTE;
        state->stencil_write_mask =
            draw->stencil.write_mask & V9X_D3D_RS690_STENCIL_BYTE;
        state->depth_bytes = depth_bytes;
        state->depth_offset = vram_base + draw->depth.offset;
        state->depth_pitch_bytes = draw->depth.pitch;
    }
    if (draw->alpha_test_enable != 0ul) {
        if (!v9x_d3d_rs690_alpha_func(draw->alpha_func, &code)) {
            return V9X_D3D_RS690_REFUSE_ALPHA_FUNC;
        }
        state->alpha_test_enable = 1ul;
        state->alpha_func = code;
        state->alpha_ref = draw->alpha_ref & V9X_D3D_RS690_ALPHA_REF_MASK;
    }
    if (draw->blend_enable != 0ul) {
        if (!v9x_d3d_rs690_factor(draw->src_blend, 1, &state->blend_src) ||
            !v9x_d3d_rs690_factor(draw->dst_blend, 0, &state->blend_dst)) {
            return V9X_D3D_RS690_REFUSE_BLEND;
        }
        state->blend_enable = 1ul;
    }
    if (draw->texture.object == 0) {
        return V9X_D3D_RS690_REFUSE_NONE;
    }
    if (two_units) {
        return v9x_d3d_rs690_map_two(draw, resolved, resolved1, vram_base,
                                     state);
    }
    return v9x_d3d_rs690_map_texture(draw, resolved, vram_base, state);
}
