/*
 * DirectX 9's states in Gen3's terms. See d3d_i9xx_dx9.h.
 */
#include "d3d_i9xx_dx9.h"

/* Direct3D's colour-write mask bits that are off (r3d.h, color_write_off). */
#define V9X_D3D_I9XX_CWE_RED   1ul
#define V9X_D3D_I9XX_CWE_GREEN 2ul
#define V9X_D3D_I9XX_CWE_BLUE  4ul

/* SS2's LOD bias: sixteenths of a level in nine signed bits. */
#define V9X_D3D_I9XX_LOD_ONE   16.0f
#define V9X_D3D_I9XX_LOD_MIN   (-16.0f)
#define V9X_D3D_I9XX_LOD_MAX   (255.0f / 16.0f)

static float v9x_d3d_i9xx_bits_float(v9x_u32 bits)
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
 * d3d_hsw_map.c's). */
#ifdef __WATCOMC__
static long v9x_d3d_i9xx_to_long(float value);
#pragma aux v9x_d3d_i9xx_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long v9x_d3d_i9xx_to_long(float value)
{
    return (long)value;
}
#endif

/* A Direct3D blend factor as S6's code; 0 for one it does not define. The
 * BOTH* pair is the caller's, since it states two factors. */
static v9x_u32 v9x_d3d_i9xx_dx9_factor(v9x_u32 factor)
{
    switch (factor) {
    case V9X_R3D_BLEND_ZERO:
        return V9X_I9XX_BLENDFACT_ZERO;
    case V9X_R3D_BLEND_ONE:
        return V9X_I9XX_BLENDFACT_ONE;
    case V9X_R3D_BLEND_SRCCOLOR:
        return V9X_I9XX_BLENDFACT_SRC_COLR;
    case V9X_R3D_BLEND_INVSRCCOLOR:
        return V9X_I9XX_BLENDFACT_INV_SRC_COLR;
    case V9X_R3D_BLEND_SRCALPHA:
        return V9X_I9XX_BLENDFACT_SRC_ALPHA;
    case V9X_R3D_BLEND_INVSRCALPHA:
        return V9X_I9XX_BLENDFACT_INV_SRC_ALPHA;
    case V9X_R3D_BLEND_DESTALPHA:
        return V9X_I9XX_BLENDFACT_DST_ALPHA;
    case V9X_R3D_BLEND_INVDESTALPHA:
        return V9X_I9XX_BLENDFACT_INV_DST_ALPHA;
    case V9X_R3D_BLEND_DESTCOLOR:
        return V9X_I9XX_BLENDFACT_DST_COLR;
    case V9X_R3D_BLEND_INVDESTCOLOR:
        return V9X_I9XX_BLENDFACT_INV_DST_COLR;
    case V9X_R3D_BLEND_SRCALPHASAT:
        return V9X_I9XX_BLENDFACT_SRC_ALPHA_SAT;
    case V9X_R3D_BLEND_BLENDFACTOR:
        return V9X_I9XX_BLENDFACT_CONST_COLR;
    case V9X_R3D_BLEND_INVBLENDFACTOR:
        return V9X_I9XX_BLENDFACT_INV_CONST_COLR;
    default:
        return 0ul;
    }
}

static int v9x_d3d_i9xx_dx9_constant(v9x_u32 code)
{
    return code == V9X_I9XX_BLENDFACT_CONST_COLR ||
           code == V9X_I9XX_BLENDFACT_INV_CONST_COLR;
}

int v9x_d3d_i9xx_dx9_blend(const V9X_R3D_DRAW *draw, v9x_u16 target_alpha,
                           struct v9x_i9xx_dx9_state *state,
                           v9x_u32 *src_out, v9x_u32 *dst_out)
{
    v9x_u32 off = draw->color_write_off;
    v9x_u32 op = draw->blend_op != 0ul ? draw->blend_op
                                       : V9X_R3D_BLENDOP_ADD;
    v9x_u32 from = draw->src_blend;
    v9x_u32 to = draw->dst_blend;
    v9x_u32 src;
    v9x_u32 dst;

    *src_out = 0ul;
    *dst_out = 0ul;
    state->blend_func = V9X_I9XX_BLENDFUNC_ADD;
    state->blend_colour_set = 0ul;
    state->blend_colour = 0ul;
    state->write_disable =
        ((off & V9X_D3D_I9XX_CWE_RED) != 0ul
             ? V9X_I9XX_S5_WRITEDISABLE_RED : 0ul) |
        ((off & V9X_D3D_I9XX_CWE_GREEN) != 0ul
             ? V9X_I9XX_S5_WRITEDISABLE_GREEN : 0ul) |
        ((off & V9X_D3D_I9XX_CWE_BLUE) != 0ul
             ? V9X_I9XX_S5_WRITEDISABLE_BLUE : 0ul) |
        ((off & V9X_R3D_COLOR_WRITE_OFF_ALPHA) != 0ul
             ? V9X_I9XX_S5_WRITEDISABLE_ALPHA : 0ul);

    /*
     * Every colour channel masked (a render-interface draw's write_mask
     * zero): a stencil or depth-only pass, as shadow volumes draw. Blended
     * ZERO, ONE, which leaves every target pixel as it was while the depth
     * and stencil units run. Found by V9XGLP's stencil scene on the
     * netbook, whose colour-masked INCR passes were refused whole (docs\
     * plans\stencil-buffers.md, step 10).
     */
    if (draw->explicit_state != 0ul && draw->write_mask == 0ul) {
        *src_out = V9X_I9XX_BLENDFACT_ZERO;
        *dst_out = V9X_I9XX_BLENDFACT_ONE;
        return 1;
    }
    if (draw->blend_enable == 0ul) {
        return 1;
    }

    /* BOTH* as a source states both factors; the destination is unread. */
    if (from == V9X_R3D_BLEND_BOTHSRCALPHA) {
        from = V9X_R3D_BLEND_SRCALPHA;
        to = V9X_R3D_BLEND_INVSRCALPHA;
    } else if (from == V9X_R3D_BLEND_BOTHINVSRCALPHA) {
        from = V9X_R3D_BLEND_INVSRCALPHA;
        to = V9X_R3D_BLEND_SRCALPHA;
    }
    src = v9x_d3d_i9xx_dx9_factor(from);
    dst = v9x_d3d_i9xx_dx9_factor(to);
    if (src == 0ul || dst == 0ul || op > V9X_R3D_BLENDOP_MAX) {
        return 0;
    }
    /* Destination alpha is one on a target that keeps none. */
    src = v9x_i9xx_blend_factor_for_target(src, target_alpha);
    dst = v9x_i9xx_blend_factor_for_target(dst, target_alpha);

    /* D3DBLENDOP 1-5 are S6's functions 0-4 in the same order. Direct3D
     * takes MIN and MAX of the colours unscaled; the factors are ONE for
     * them rather than trusting the part to ignore them. */
    state->blend_func = op - V9X_R3D_BLENDOP_ADD;
    if (op == V9X_R3D_BLENDOP_MIN || op == V9X_R3D_BLENDOP_MAX) {
        src = V9X_I9XX_BLENDFACT_ONE;
        dst = V9X_I9XX_BLENDFACT_ONE;
    }
    /* ONE, ZERO added is the source as it is: Direct3D's default with the
     * enable set, passed as off, as is a pair that became it above. */
    if (op == V9X_R3D_BLENDOP_ADD && src == V9X_I9XX_BLENDFACT_ONE &&
        dst == V9X_I9XX_BLENDFACT_ZERO) {
        return 1;
    }
    if (v9x_d3d_i9xx_dx9_constant(src) || v9x_d3d_i9xx_dx9_constant(dst)) {
        state->blend_colour_set = 1ul;
        state->blend_colour = draw->blend_factor;
    }
    *src_out = src;
    *dst_out = dst;
    return 1;
}

void v9x_d3d_i9xx_dx9_offset(const V9X_R3D_DRAW *draw, int depthed,
                             struct v9x_i9xx_dx9_state *state)
{
    state->offset_set = 0ul;
    state->offset_constant = 0ul;
    state->offset_scale = 0ul;
    /* Either sign of zero is no bias; one that is not a number is none
     * either, since the depth it made would be none. */
    if (!depthed ||
        ((draw->depth_bias | draw->slope_bias) & 0x7ffffffful) == 0ul ||
        v9x_i9xx_float_finite(draw->depth_bias) == V9X_FALSE ||
        v9x_i9xx_float_finite(draw->slope_bias) == V9X_FALSE) {
        return;
    }
    /* Both parts are Direct3D's own numbers: S7 is added to the depth as
     * 0 to 1, whatever the buffer's format, and the slope's factor
     * multiplies the depth's change across a pixel. In the format's steps,
     * as the GCN takes it, two millionths crossed a gap of 0.04
     * (V9XD9 /biasunit on a GMA 950, 2026-12-29). */
    state->offset_set = 1ul;
    state->offset_constant = draw->depth_bias;
    state->offset_scale = draw->slope_bias;
}

/* A D3DTADDRESS as a TEXCOORDMODE; 0 for one the sampler has not got,
 * with *mode untouched. */
static int v9x_d3d_i9xx_dx9_mode(v9x_u32 address, v9x_u32 *mode)
{
    switch (address) {
    case V9X_R3D_ADDRESS_WRAP:
        *mode = V9X_I9XX_TEXCOORDMODE_WRAP;
        return 1;
    case V9X_R3D_ADDRESS_MIRROR:
        *mode = V9X_I9XX_TEXCOORDMODE_MIRROR;
        return 1;
    case V9X_R3D_ADDRESS_CLAMP:
        *mode = V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE;
        return 1;
    case V9X_R3D_ADDRESS_BORDER:
        *mode = V9X_I9XX_TEXCOORDMODE_BORDER;
        return 1;
    case V9X_R3D_ADDRESS_MIRRORONCE:
        *mode = V9X_I9XX_TEXCOORDMODE_MIRRORONCE;
        return 1;
    default:
        return 0;
    }
}

int v9x_d3d_i9xx_dx9_addresses(const V9X_R3D_TEXTURE *texture)
{
    v9x_u32 mode;

    /* An axis states its own address, or zero for the combined one. */
    return v9x_d3d_i9xx_dx9_mode(texture->address, &mode) &&
           (texture->address_u == 0ul ||
            v9x_d3d_i9xx_dx9_mode(texture->address_u, &mode)) &&
           (texture->address_v == 0ul ||
            v9x_d3d_i9xx_dx9_mode(texture->address_v, &mode));
}

/* D3DSAMP_MIPMAPLODBIAS's float as SS2's field, held to its ends; 0 for
 * one that is not a number. */
static v9x_u32 v9x_d3d_i9xx_dx9_lod(v9x_u32 bits)
{
    float bias = v9x_d3d_i9xx_bits_float(bits);

    if ((bits & 0x7ffffffful) == 0ul ||
        v9x_i9xx_float_finite(bits) == V9X_FALSE) {
        return 0ul;
    }
    if (bias < V9X_D3D_I9XX_LOD_MIN) {
        bias = V9X_D3D_I9XX_LOD_MIN;
    }
    if (bias > V9X_D3D_I9XX_LOD_MAX) {
        bias = V9X_D3D_I9XX_LOD_MAX;
    }
    return (v9x_u32)v9x_d3d_i9xx_to_long(bias * V9X_D3D_I9XX_LOD_ONE) &
           V9X_I9XX_SS2_LOD_BIAS_FIELD;
}

void v9x_d3d_i9xx_dx9_sampler(const V9X_R3D_TEXTURE *texture,
                              v9x_u32 plain_mode, v9x_u32 clamp_only,
                              v9x_u32 depth,
                              struct v9x_i9xx_dx9_sampler *sampler)
{
    v9x_u32 u = V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE;
    v9x_u32 v = V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE;

    /* An address the sampler has not got clamps, as the plain form does. */
    if (clamp_only == 0ul) {
        (void)v9x_d3d_i9xx_dx9_mode(texture->address_u != 0ul
                                        ? texture->address_u
                                        : texture->address, &u);
        (void)v9x_d3d_i9xx_dx9_mode(texture->address_v != 0ul
                                        ? texture->address_v
                                        : texture->address, &v);
    }
    sampler->mode_u = u;
    sampler->mode_v = v;
    /* W follows U: VolumeTextureAddressCaps claims no INDEPENDENTUV. */
    sampler->mode_w = u;
    sampler->lod_bias = v9x_d3d_i9xx_dx9_lod(texture->lod_bias);
    /* The part's two ratios; one between them, or past 4, takes the lower
     * it reaches. */
    sampler->aniso = texture->anisotropy >= V9X_I9XX_ANISO_RATIO_MAX
                         ? V9X_I9XX_ANISO_RATIO_MAX
                         : (texture->anisotropy >= 2ul ? 2ul : 0ul);
    sampler->border = u == V9X_I9XX_TEXCOORDMODE_BORDER ||
                      v == V9X_I9XX_TEXCOORDMODE_BORDER
                          ? texture->border : 0ul;
    sampler->depth = depth != 0ul ? depth - 1ul : 0ul;
    sampler->set = u != plain_mode || v != plain_mode ||
                   sampler->lod_bias != 0ul || sampler->aniso != 0ul ||
                   sampler->depth != 0ul ? 1ul : 0ul;
}

static v9x_u32 v9x_d3d_i9xx_dx9_half(v9x_u32 edge)
{
    return edge > 1ul ? edge >> 1 : 1ul;
}

v9x_u16 v9x_d3d_i9xx_layout_volume(v9x_u32 width, v9x_u32 height,
                                   v9x_u32 depth, v9x_u32 levels,
                                   v9x_u16 stacked, v9x_u32 texel_bytes,
                                   struct v9x_d3d_i9xx_voltree *tree)
{
    v9x_u32 largest = width > height ? width : height;
    v9x_u32 most = 1ul;
    v9x_u32 level;
    v9x_u32 across;
    v9x_u32 per_row = 1ul;
    v9x_u32 down;
    v9x_u32 slices = depth;

    if (tree == 0) {
        return V9X_FALSE;
    }
    tree->levels = 0ul;
    tree->pitch = 0ul;
    tree->rows = 0ul;
    tree->depth = 0ul;
    for (level = 0ul; level < V9X_D3D_I9XX_VOLUME_LEVELS; ++level) {
        tree->first_row[level] = 0ul;
        tree->across[level] = 0ul;
        tree->per_row[level] = 0ul;
        tree->down[level] = 0ul;
    }
    if (depth > largest) {
        largest = depth;
    }
    if (width == 0ul || height == 0ul || depth == 0ul ||
        largest > V9X_D3D_I9XX_VOLUME_EXTENT ||
        (width & (width - 1ul)) != 0ul || (height & (height - 1ul)) != 0ul ||
        (depth & (depth - 1ul)) != 0ul ||
        (texel_bytes != 2ul && texel_bytes != 4ul)) {
        return V9X_FALSE;
    }
    for (; largest > 1ul; largest >>= 1) {
        ++most;
    }
    if (levels == 0ul || levels > most) {
        return V9X_FALSE;
    }

    tree->pitch = (width * texel_bytes + 3ul) & ~3ul;
    tree->levels = levels;
    tree->depth = depth;

    if (stacked != V9X_FALSE) {
        /* The part expects nine levels' room in every stack, however many
         * the chain has (i915_texture_layout_3d). */
        v9x_u32 rows = 0ul;

        for (level = 0ul; level < V9X_D3D_I9XX_VOLUME_LEVELS; ++level) {
            if (level < levels) {
                tree->first_row[level] = rows;
                tree->per_row[level] = 1ul;
            }
            rows += height > 2ul ? height : 2ul;
            height = v9x_d3d_i9xx_dx9_half(height);
        }
        for (level = 0ul; level < levels; ++level) {
            tree->down[level] = rows;
        }
        tree->rows = rows * depth;
        return V9X_TRUE;
    }

    across = tree->pitch / texel_bytes;
    down = height > 2ul ? height : 2ul;
    for (level = 0ul; level < levels; ++level) {
        tree->first_row[level] = tree->rows;
        tree->across[level] = across * texel_bytes;
        tree->per_row[level] = per_row;
        tree->down[level] = down;
        tree->rows += (slices + per_row - 1ul) / per_row * down;
        if (across > 4ul) {
            across >>= 1;
            per_row <<= 1;
        }
        if (down > 2ul) {
            down >>= 1;
        }
        slices = v9x_d3d_i9xx_dx9_half(slices);
    }
    return V9X_TRUE;
}

v9x_u32 v9x_d3d_i9xx_volume_offset(const struct v9x_d3d_i9xx_voltree *tree,
                                   v9x_u32 level, v9x_u32 z)
{
    v9x_u32 per_row = tree->per_row[level];

    return (tree->first_row[level] + z / per_row * tree->down[level]) *
               tree->pitch +
           z % per_row * tree->across[level];
}

v9x_u16 v9x_d3d_i9xx_layout_volume_locked(
    v9x_u32 width, v9x_u32 height, v9x_u32 depth, v9x_u32 levels,
    v9x_u16 stacked, v9x_u32 texel_bytes, struct v9x_d3d_i9xx_voltree *tree,
    v9x_u32 *sampled)
{
    v9x_u32 slices = depth;
    v9x_u32 level;

    if (tree == 0 || sampled == 0) {
        return V9X_FALSE;
    }
    *sampled = 0ul;
    if (v9x_d3d_i9xx_layout_volume(width, height, depth, levels, stacked,
                                   texel_bytes, tree) == V9X_FALSE) {
        return V9X_FALSE;
    }
    *sampled = levels;
    if (stacked != V9X_FALSE || levels == 1ul) {
        return V9X_TRUE;
    }

    *sampled = 1ul;
    tree->rows = tree->down[0] * depth;
    for (level = 1ul; level < levels; ++level) {
        height = v9x_d3d_i9xx_dx9_half(height);
        slices = v9x_d3d_i9xx_dx9_half(slices);
        tree->first_row[level] = tree->rows;
        tree->across[level] = 0ul;
        tree->per_row[level] = 1ul;
        tree->down[level] = height;
        tree->rows += slices * height;
    }
    return V9X_TRUE;
}

v9x_u32 v9x_d3d_i9xx_volume_slice_pitch(
    const struct v9x_d3d_i9xx_voltree *tree, v9x_u32 level)
{
    if (tree == 0 || level >= tree->levels || tree->per_row[level] != 1ul) {
        return 0ul;
    }
    return tree->down[level] * tree->pitch;
}
