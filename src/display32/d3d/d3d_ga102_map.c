/*
 * The neutral draw description to the GA102's Direct3D state; see
 * d3d_ga102_map.h. The codes are ga102_d3d.h's.
 */
#include "d3d_ga102_map.h"
#include "velocity9x/r3d_abi.h"

#define V9X_D3D_GA102_DEPTH24_MASK 0x00fffffful
#define V9X_D3D_GA102_STENCIL_MASK 0xff000000ul

/* r3d.h's color_write_off, D3DRS_COLORWRITEENABLE's bits. */
#define V9X_D3D_GA102_OFF_RED      1ul
#define V9X_D3D_GA102_OFF_GREEN    2ul
#define V9X_D3D_GA102_OFF_BLUE     4ul

/* How far a point-sampled tile's coordinates move back, in texels: past the
 * interpolation's rounding, far below what a texel's choice shows. */
#define V9X_D3D_GA102_TIE_TEXELS   (1.0f / 128.0f)
/* A float's exponents from a half to under 16384 texels: past that its step
 * is no longer well under the move. */
#define V9X_D3D_GA102_TIE_EXP_MIN  126ul
#define V9X_D3D_GA102_TIE_EXP_MAX  140ul

static v9x_u32 v9x_d3d_ga102_bits(double value)
{
    union {
        float value;
        v9x_u32 bits;
    } converted;

    converted.value = (float)value;
    return converted.bits;
}

static float v9x_d3d_ga102_float(v9x_u32 bits)
{
    union {
        float value;
        v9x_u32 bits;
    } converted;

    converted.bits = bits;
    return converted.value;
}

/* n of full, both small, as a float's bits. */
static v9x_u32 v9x_d3d_ga102_part(v9x_u32 n, v9x_u32 full)
{
    return v9x_d3d_ga102_bits((double)(long)n / (double)(long)full);
}

v9x_u32 v9x_d3d_ga102_depth_bits(v9x_u32 value, v9x_u32 cell_bytes)
{
    if (cell_bytes == 4ul) {
        return v9x_d3d_ga102_part(value & V9X_D3D_GA102_DEPTH24_MASK,
                                  V9X_D3D_GA102_DEPTH24_MASK);
    }
    return v9x_d3d_ga102_part(value & 0xfffful, 0xfffful);
}

/* Whether value lies on a texel's centre, a whole number and a half. Told
 * from the float's bits: the HAL links no float to integer conversion. */
static int v9x_d3d_ga102_on_centre(float value, v9x_u32 size)
{
    v9x_u32 bits = v9x_d3d_ga102_bits((double)value * (double)(long)size);
    v9x_u32 exponent = (bits >> 23) & 0xfful;
    v9x_u32 half;

    if (exponent < V9X_D3D_GA102_TIE_EXP_MIN ||
        exponent > V9X_D3D_GA102_TIE_EXP_MAX) {
        return 0;
    }
    /* The mantissa's bit worth a half; none below it may be set. */
    half = 1ul << (23ul - (exponent - V9X_D3D_GA102_TIE_EXP_MIN));
    return (((bits & 0x007ffffful) | 0x00800000ul) &
            (half * 2ul - 1ul)) == half;
}

static int v9x_d3d_ga102_on_centres(float a, float b, float c, v9x_u32 size)
{
    return v9x_d3d_ga102_on_centre(a, size) &&
           v9x_d3d_ga102_on_centre(b, size) &&
           v9x_d3d_ga102_on_centre(c, size);
}

/*
 * Two things the engine gets wrong on a flat picture, both measured with
 * V9XD32's texel ties (docs\decisions\2026-12-28-ga102-texel-ties.md).
 *
 * A pixel whose texture coordinate falls exactly on the border of two texels
 * takes the upper one. With every corner's 1/w the same but not 1 the
 * division leaves the coordinate a hair out, and the pixel takes either.
 * Where 1/w is one constant it changes nothing in the picture, so 1 is sent
 * and the coordinate is exact.
 *
 * A tile cut from a larger texture from half a texel in, stretched, then
 * ends on such a border, and the upper texel is the next tile's: a line at
 * every tile's edge in Tarzan's menu. Moved back by a fraction of a texel it
 * ends on its own. A 1:1 picture, whose every pixel is on a border and needs
 * the upper texel, has its corners on texel edges and is not moved.
 */
void v9x_d3d_ga102_screen_triangle(V9X_R3D_VERTEX *out,
                                   const V9X_R3D_VERTEX *in,
                                   v9x_u32 width, v9x_u32 height)
{
    v9x_u32 index;

    for (index = 0ul; index < 3ul; ++index) {
        out[index] = in[index];
    }
    if (in[0].rhw != in[1].rhw || in[0].rhw != in[2].rhw) {
        return;
    }
    for (index = 0ul; index < 3ul; ++index) {
        out[index].rhw = 1.0f;
    }
    if (width != 0ul &&
        v9x_d3d_ga102_on_centres(in[0].tu, in[1].tu, in[2].tu, width)) {
        for (index = 0ul; index < 3ul; ++index) {
            out[index].tu -= V9X_D3D_GA102_TIE_TEXELS / (float)(long)width;
        }
    }
    if (height != 0ul &&
        v9x_d3d_ga102_on_centres(in[0].tv, in[1].tv, in[2].tv, height)) {
        for (index = 0ul; index < 3ul; ++index) {
            out[index].tv -= V9X_D3D_GA102_TIE_TEXELS / (float)(long)height;
        }
    }
}

static int v9x_d3d_ga102_compare(v9x_u32 func)
{
    return func >= V9X_R3D_CMP_NEVER && func <= V9X_R3D_CMP_ALWAYS;
}

v9x_u32 v9x_d3d_ga102_fill_parts(v9x_u32 mask, v9x_u32 cell_bytes)
{
    if (cell_bytes != 4ul) {
        return mask == 0ul ? V9X_GA102_D3D_CLEAR_DEPTH : 0ul;
    }
    switch (mask) {
    case 0ul:
        return V9X_GA102_D3D_CLEAR_DEPTH | V9X_GA102_D3D_CLEAR_STENCIL;
    case V9X_D3D_GA102_DEPTH24_MASK:
        return V9X_GA102_D3D_CLEAR_DEPTH;
    case V9X_D3D_GA102_STENCIL_MASK:
        return V9X_GA102_D3D_CLEAR_STENCIL;
    default:
        return 0ul;
    }
}

/* One side's stencil states, 0 when one is not Direct3D's. The class takes
 * its operations, KEEP 1 to DECR 8, by the same numbers. */
static int v9x_d3d_ga102_stencil_side(v9x_u32 fail, v9x_u32 zfail,
                                      v9x_u32 pass, v9x_u32 func,
                                      struct v9x_ga102_d3d_stencil_side *side)
{
    if (!v9x_d3d_ga102_compare(func) ||
        fail < V9X_R3D_STENCILOP_KEEP || fail > V9X_R3D_STENCILOP_DECR ||
        zfail < V9X_R3D_STENCILOP_KEEP || zfail > V9X_R3D_STENCILOP_DECR ||
        pass < V9X_R3D_STENCILOP_KEEP || pass > V9X_R3D_STENCILOP_DECR) {
        return 0;
    }
    side->fail = fail;
    side->zfail = zfail;
    side->pass = pass;
    side->func = func;
    return 1;
}

static int v9x_d3d_ga102_stencil(const V9X_R3D_STENCIL *from,
                                 struct v9x_ga102_d3d_stencil *to)
{
    if (!v9x_d3d_ga102_stencil_side(from->fail, from->zfail, from->pass,
                                    from->func, &to->front)) {
        return 0;
    }
    if (from->two_sided != 0ul) {
        if (!v9x_d3d_ga102_stencil_side(from->ccw_fail, from->ccw_zfail,
                                        from->ccw_pass, from->ccw_func,
                                        &to->back)) {
            return 0;
        }
        to->two_sided = 1ul;
    }
    to->ref = from->ref & 0xfful;
    to->mask = from->mask & 0xfful;
    to->write_mask = from->write_mask & 0xfful;
    to->enable = 1ul;
    return 1;
}

/*
 * Direct3D's blend factors to the class's. Destination alpha is the
 * target's where it keeps one (alpha) and one elsewhere, as d3d_hsw_map.c
 * has it: the top byte of an X8R8G8B8 pixel is not the application's.
 * SRCALPHASAT is a source factor only.
 */
static int v9x_d3d_ga102_factor(v9x_u32 factor, int source, v9x_u32 alpha,
                                v9x_u32 *code)
{
    switch (factor) {
    case V9X_R3D_BLEND_DESTALPHA:
        *code = alpha != 0ul ? V9X_GA102_D3D_BLEND_DST_ALPHA :
                               V9X_GA102_D3D_BLEND_ONE;
        return 1;
    case V9X_R3D_BLEND_INVDESTALPHA:
        *code = alpha != 0ul ? V9X_GA102_D3D_BLEND_INV_DST_ALPHA :
                               V9X_GA102_D3D_BLEND_ZERO;
        return 1;
    case V9X_R3D_BLEND_ZERO:
        *code = V9X_GA102_D3D_BLEND_ZERO;
        return 1;
    case V9X_R3D_BLEND_ONE:
        *code = V9X_GA102_D3D_BLEND_ONE;
        return 1;
    case V9X_R3D_BLEND_SRCCOLOR:
        *code = V9X_GA102_D3D_BLEND_SRC_COLOR;
        return 1;
    case V9X_R3D_BLEND_INVSRCCOLOR:
        *code = V9X_GA102_D3D_BLEND_INV_SRC_COLOR;
        return 1;
    case V9X_R3D_BLEND_SRCALPHA:
        *code = V9X_GA102_D3D_BLEND_SRC_ALPHA;
        return 1;
    case V9X_R3D_BLEND_INVSRCALPHA:
        *code = V9X_GA102_D3D_BLEND_INV_SRC_ALPHA;
        return 1;
    case V9X_R3D_BLEND_DESTCOLOR:
        *code = V9X_GA102_D3D_BLEND_DST_COLOR;
        return 1;
    case V9X_R3D_BLEND_INVDESTCOLOR:
        *code = V9X_GA102_D3D_BLEND_INV_DST_COLOR;
        return 1;
    case V9X_R3D_BLEND_SRCALPHASAT:
        *code = V9X_GA102_D3D_BLEND_SRC_ALPHA_SAT;
        return source;
    case V9X_R3D_BLEND_BLENDFACTOR:
        *code = V9X_GA102_D3D_BLEND_CONSTANT;
        return 1;
    case V9X_R3D_BLEND_INVBLENDFACTOR:
        *code = V9X_GA102_D3D_BLEND_INV_CONSTANT;
        return 1;
    }
    return 0;
}

/* A D3DCOLOR as four floats' bits, red first. */
static void v9x_d3d_ga102_color(v9x_u32 color, v9x_u32 *out)
{
    out[0] = v9x_d3d_ga102_part((color >> 16) & 0xfful, 255ul);
    out[1] = v9x_d3d_ga102_part((color >> 8) & 0xfful, 255ul);
    out[2] = v9x_d3d_ga102_part(color & 0xfful, 255ul);
    out[3] = v9x_d3d_ga102_part((color >> 24) & 0xfful, 255ul);
}

void v9x_d3d_ga102_clear_colour(v9x_u32 pixel, v9x_u32 bytes, v9x_u32 *rgba)
{
    if (bytes == 4ul) {
        v9x_d3d_ga102_color(pixel, rgba);
        return;
    }
    rgba[0] = v9x_d3d_ga102_part((pixel >> 11) & 31ul, 31ul);
    rgba[1] = v9x_d3d_ga102_part((pixel >> 5) & 63ul, 63ul);
    rgba[2] = v9x_d3d_ga102_part(pixel & 31ul, 31ul);
    rgba[3] = v9x_d3d_ga102_part(1ul, 1ul);
}

/* The blend's equation, factors and constant. BOTH* as the source states
 * both factors, whatever the destination's says. */
static int v9x_d3d_ga102_blend(const V9X_R3D_DRAW *draw, v9x_u32 alpha,
                               struct v9x_ga102_d3d_state *state)
{
    v9x_u32 source = draw->src_blend;
    v9x_u32 dest = draw->dst_blend;

    switch (draw->blend_op) {
    case 0ul:
    case V9X_R3D_BLENDOP_ADD:
        state->blend_op = V9X_GA102_D3D_BLEND_OP_ADD;
        break;
    case V9X_R3D_BLENDOP_SUBTRACT:
        state->blend_op = V9X_GA102_D3D_BLEND_OP_SUBTRACT;
        break;
    case V9X_R3D_BLENDOP_REVSUBTRACT:
        state->blend_op = V9X_GA102_D3D_BLEND_OP_REVSUBTRACT;
        break;
    case V9X_R3D_BLENDOP_MIN:
        state->blend_op = V9X_GA102_D3D_BLEND_OP_MIN;
        break;
    case V9X_R3D_BLENDOP_MAX:
        state->blend_op = V9X_GA102_D3D_BLEND_OP_MAX;
        break;
    default:
        return 0;
    }
    if (source == V9X_R3D_BLEND_BOTHSRCALPHA) {
        source = V9X_R3D_BLEND_SRCALPHA;
        dest = V9X_R3D_BLEND_INVSRCALPHA;
    } else if (source == V9X_R3D_BLEND_BOTHINVSRCALPHA) {
        source = V9X_R3D_BLEND_INVSRCALPHA;
        dest = V9X_R3D_BLEND_SRCALPHA;
    }
    if (!v9x_d3d_ga102_factor(source, 1, alpha, &state->blend_src) ||
        !v9x_d3d_ga102_factor(dest, 0, alpha, &state->blend_dst)) {
        return 0;
    }
    v9x_d3d_ga102_color(draw->blend_factor, state->blend_color);
    state->blend = 1ul;
    return 1;
}

/* Steps of a depth buffer, a normalised integer's. */
#define V9X_D3D_GA102_STEPS_Z16    65536.0f
#define V9X_D3D_GA102_STEPS_Z24    16777216.0f

/* Direct3D 9's depth bias is in depth, the class's in the buffer's steps;
 * both count the slope alike. */
static void v9x_d3d_ga102_depth_bias(const V9X_R3D_DRAW *draw,
                                     struct v9x_ga102_d3d_state *state)
{
    float bias = v9x_d3d_ga102_float(draw->depth_bias);
    float slope = v9x_d3d_ga102_float(draw->slope_bias);

    if (bias == 0.0f && slope == 0.0f) {
        return;
    }
    state->depth_offset = 1ul;
    state->depth_units = v9x_d3d_ga102_bits(
        (double)(bias * (state->zeta_bytes == 2ul ? V9X_D3D_GA102_STEPS_Z16 :
                                                    V9X_D3D_GA102_STEPS_Z24)));
    state->depth_slope = draw->slope_bias;
}

/*
 * A filter within a level and, for a minifying one, between levels:
 * D3DFILTER's names put the level first, so MIPNEAREST and MIPLINEAR take
 * the nearest level and the LINEARMIP pair blend two.
 */
static int v9x_d3d_ga102_filter(v9x_u32 filter, int magnify, v9x_u32 *linear,
                                v9x_u32 *mip)
{
    *mip = V9X_GA102_D3D_MIP_NONE;
    switch (filter) {
    case V9X_R3D_FILTER_NEAREST:
        *linear = 0ul;
        return 1;
    case V9X_R3D_FILTER_LINEAR:
        *linear = 1ul;
        return 1;
    case V9X_R3D_FILTER_MIPNEAREST:
        *linear = 0ul;
        *mip = V9X_GA102_D3D_MIP_NEAREST;
        return !magnify;
    case V9X_R3D_FILTER_MIPLINEAR:
        *linear = 1ul;
        *mip = V9X_GA102_D3D_MIP_NEAREST;
        return !magnify;
    case V9X_R3D_FILTER_LINEARMIPNEAREST:
        *linear = 0ul;
        *mip = V9X_GA102_D3D_MIP_LINEAR;
        return !magnify;
    case V9X_R3D_FILTER_LINEARMIPLINEAR:
        *linear = 1ul;
        *mip = V9X_GA102_D3D_MIP_LINEAR;
        return !magnify;
    }
    return 0;
}

static int v9x_d3d_ga102_address(v9x_u32 address, v9x_u32 *wrap)
{
    switch (address) {
    case V9X_R3D_ADDRESS_WRAP:
        *wrap = V9X_GA102_D3D_WRAP;
        return 1;
    case V9X_R3D_ADDRESS_MIRROR:
        *wrap = V9X_GA102_D3D_MIRROR;
        return 1;
    case V9X_R3D_ADDRESS_CLAMP:
        *wrap = V9X_GA102_D3D_CLAMP;
        return 1;
    case V9X_R3D_ADDRESS_BORDER:
        *wrap = V9X_GA102_D3D_BORDER;
        return 1;
    case V9X_R3D_ADDRESS_MIRRORONCE:
        *wrap = V9X_GA102_D3D_MIRROR_ONCE;
        return 1;
    }
    return 0;
}

static int v9x_d3d_ga102_format_alpha(v9x_u32 format)
{
    return format == V9X_GA102_D3D_TEX_A8R8G8B8 ||
           format == V9X_GA102_D3D_TEX_A1R5G5B5 ||
           format == V9X_GA102_D3D_TEX_A4R4G4B4 ||
           format == V9X_GA102_D3D_TEX_A16B16G16R16F ||
           format == V9X_GA102_D3D_TEX_A32B32G32R32F;
}

/* A signed bump format, which no fixed-function combine reads. */
static int v9x_d3d_ga102_format_signed(v9x_u32 format)
{
    return format == V9X_GA102_D3D_TEX_Q8W8V8U8 ||
           format == V9X_GA102_D3D_TEX_V8U8;
}

v9x_u32 v9x_d3d_ga102_map_texture(const V9X_R3D_TEXTURE *sampler,
                                  const V9X_D3D_GA102_TEXTURE *texture,
                                  v9x_u32 *header, v9x_u32 *words)
{
    struct v9x_ga102_d3d_texture view;
    struct v9x_ga102_d3d_sampler state;
    v9x_u32 none;
    int dxt;
    int tiled;

    if (texture == 0 || texture->format == V9X_GA102_D3D_TEX_NONE) {
        return V9X_D3D_GA102_REFUSE_TEXTURE_FORMAT;
    }
    if (texture->width == 0ul || texture->height == 0ul ||
        texture->width > V9X_D3D_GA102_TEXTURE_SIDE_MAX ||
        texture->height > V9X_D3D_GA102_TEXTURE_SIDE_MAX) {
        return V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE;
    }
    /* The cylindrical WRAPU/WRAPV states have no sampler function. Each
     * axis its own address where the draw states one: the shared one is
     * only what was set last. */
    if (sampler->wrap_u != 0ul || sampler->wrap_v != 0ul ||
        !v9x_d3d_ga102_address(sampler->address_u != 0ul ?
                                   sampler->address_u : sampler->address,
                               &state.wrap_u) ||
        !v9x_d3d_ga102_address(sampler->address_v != 0ul ?
                                   sampler->address_v : sampler->address,
                               &state.wrap_v)) {
        return V9X_D3D_GA102_REFUSE_TEXTURE_ADDRESS;
    }
    /* A direction is always inside a face; the address modes are for what
     * lies past an edge. */
    if (texture->cube != 0ul) {
        state.wrap_u = V9X_GA102_D3D_CLAMP;
        state.wrap_v = V9X_GA102_D3D_CLAMP;
    }
    if (!v9x_d3d_ga102_filter(sampler->mag_filter, 1, &state.mag_linear,
                              &none) ||
        !v9x_d3d_ga102_filter(sampler->min_filter, 0, &state.min_linear,
                              &state.mip)) {
        return V9X_D3D_GA102_REFUSE_TEXTURE_FILTER;
    }

    /* The table has levels, DXT and cubes for tiled textures only. A chain
     * without a copy is drawn from level 0; the others without, not at
     * all. A copy is read whatever the filter: it is in the card's memory,
     * where the surface may be across the bus. */
    dxt = V9X_GA102_D3D_TEX_IS_DXT(texture->format);
    tiled = texture->tiled_address != 0ul && texture->tiled_levels != 0ul;
    view.cube = texture->cube;
    view.depth = texture->depth;
    view.format = texture->format;
    /* Direct3D converts the 8-bit formats; it asks for no other here
     * (limits.srgb). */
    view.srgb = sampler->srgb != 0ul &&
                (dxt || texture->format == V9X_GA102_D3D_TEX_A8R8G8B8 ||
                 texture->format == V9X_GA102_D3D_TEX_X8R8G8B8) ? 1ul : 0ul;
    view.width = texture->width;
    view.height = texture->height;
    if (tiled) {
        view.address = texture->tiled_address;
        view.pitch = 0ul;
        view.tiled = 1ul;
        view.block = texture->tiled_block;
        view.levels = texture->tiled_levels;
    } else {
        if (dxt || texture->cube != 0ul || texture->depth != 0ul ||
            (texture->pitch % V9X_D3D_GA102_PITCH_ALIGN) != 0ul ||
            texture->pitch < texture->width *
                v9x_ga102_d3d_texel_bytes(texture->format) ||
            (texture->address % V9X_D3D_GA102_SURFACE_ALIGN) != 0ul) {
            return V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE;
        }
        view.address = texture->address;
        view.pitch = texture->pitch;
        view.tiled = 0ul;
        view.block = 0ul;
        view.levels = 1ul;
    }
    if (view.levels == 1ul) {
        state.mip = V9X_GA102_D3D_MIP_NONE;
    }
    state.levels = view.levels;
    if (!v9x_ga102_d3d_header(header, &view)) {
        return V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE;
    }
    state.anisotropy = sampler->anisotropy;
    state.lod_bias = sampler->lod_bias;
    v9x_d3d_ga102_color(sampler->border, state.border);
    v9x_ga102_d3d_sampler_words(words, &state);
    return V9X_D3D_GA102_REFUSE_NONE;
}

/*
 * The source colour key as the texel the sampler returns for it, and half a
 * step of green, the finest channel, either way. The key's own alpha is not
 * compared, as DirectDraw compares colours.
 */
static int v9x_d3d_ga102_key(const V9X_D3D_GA102_TEXTURE *texture,
                             v9x_u32 *key)
{
    v9x_u32 red_shift;
    v9x_u32 green_shift;
    v9x_u32 full = 31ul;
    v9x_u32 green = 31ul;

    switch (texture->format) {
    case V9X_GA102_D3D_TEX_R5G6B5:
        red_shift = 11ul;
        green_shift = 5ul;
        green = 63ul;
        break;
    case V9X_GA102_D3D_TEX_A1R5G5B5:
        red_shift = 10ul;
        green_shift = 5ul;
        break;
    case V9X_GA102_D3D_TEX_A4R4G4B4:
        red_shift = 8ul;
        green_shift = 4ul;
        full = 15ul;
        green = 15ul;
        break;
    case V9X_GA102_D3D_TEX_A8R8G8B8:
    case V9X_GA102_D3D_TEX_X8R8G8B8:
        red_shift = 16ul;
        green_shift = 8ul;
        full = 255ul;
        green = 255ul;
        break;
    default:
        return 0;
    }
    key[0] = v9x_d3d_ga102_part((texture->key >> red_shift) & full, full);
    key[1] = v9x_d3d_ga102_part((texture->key >> green_shift) & green, green);
    key[2] = v9x_d3d_ga102_part(texture->key & full, full);
    key[3] = v9x_d3d_ga102_part(1ul, 2ul * green);
    return 1;
}

/* A two-unit draw's combine (r3d_abi.h's ops, and r3d.h's ADD and
 * MODULATE2X); 0 for one the programs do not draw. */
static int v9x_d3d_ga102_combine_ops(v9x_u32 color_op, v9x_u32 alpha_op,
                                     v9x_u32 *color, v9x_u32 *alpha)
{
    switch (color_op) {
    case V9X_R3D_ABI_COLOROP_REPLACE:
        *color = V9X_GA102_D3D_COLOR_REPLACE;
        break;
    case V9X_R3D_ABI_COLOROP_MODULATE:
        *color = V9X_GA102_D3D_COLOR_MODULATE;
        break;
    case V9X_R3D_ABI_COLOROP_DECALALPHA:
        *color = V9X_GA102_D3D_COLOR_DECAL;
        break;
    case V9X_R3D_COLOROP_ADD:
        *color = V9X_GA102_D3D_COLOR_ADD;
        break;
    case V9X_R3D_COLOROP_MODULATE2X:
        *color = V9X_GA102_D3D_COLOR_MODULATE2X;
        break;
    default:
        return 0;
    }
    switch (alpha_op) {
    case V9X_R3D_ABI_ALPHAOP_FRAGMENT:
        *alpha = V9X_GA102_D3D_ALPHA_FRAGMENT;
        return 1;
    case V9X_R3D_ABI_ALPHAOP_REPLACE:
        *alpha = V9X_GA102_D3D_ALPHA_REPLACE;
        return 1;
    case V9X_R3D_ABI_ALPHAOP_MODULATE:
        *alpha = V9X_GA102_D3D_ALPHA_MODULATE;
        return 1;
    }
    return 0;
}

/*
 * Direct3D 5's one-unit blends: DECAL and COPY take the texel, or its
 * colour with the vertex's alpha where the core says so; MODULATE and
 * MODULATEALPHA multiply all four channels, which for a texture without
 * alpha keeps the vertex's, since the sampler then reads 1. MODULATE on a
 * texture with alpha takes the texel's alone unless the core says the
 * stage's alpha is the vertex's (d3d_nv50_map.c has the case that showed
 * it); only the alpha test or a blend reads it. A doubled stage 0 comes as
 * either of the two with MODULATE2X stated beside it, which changes the
 * colour alone.
 */
static int v9x_d3d_ga102_one_unit(const V9X_R3D_DRAW *draw, v9x_u32 format,
                                  struct v9x_ga102_d3d_combine *combine)
{
    /* A decal stage the core states (limits->color_input): the vertex's
     * colour, the texel's alpha alone or times the vertex's. */
    if (draw->texture.color_op == V9X_R3D_COLOROP_INPUT) {
        combine->color[0] = V9X_GA102_D3D_COLOR_INPUT;
        if (draw->texture.alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE) {
            combine->alpha[0] = V9X_GA102_D3D_ALPHA_REPLACE;
            return 1;
        }
        combine->alpha[0] = V9X_GA102_D3D_ALPHA_MODULATE;
        return draw->texture.alpha_op == V9X_R3D_ABI_ALPHAOP_MODULATE;
    }
    switch (draw->texture.op) {
    case V9X_R3D_TEXOP_DECAL:
    case V9X_R3D_TEXOP_COPY:
        combine->color[0] = V9X_GA102_D3D_COLOR_REPLACE;
        combine->alpha[0] = draw->texture.alpha_diffuse != 0ul ?
                            V9X_GA102_D3D_ALPHA_FRAGMENT :
                            V9X_GA102_D3D_ALPHA_REPLACE;
        return 1;
    case V9X_R3D_TEXOP_MODULATE:
    case V9X_R3D_TEXOP_MODULATEALPHA:
        combine->color[0] =
            draw->texture.color_op == V9X_R3D_COLOROP_MODULATE2X ?
            V9X_GA102_D3D_COLOR_MODULATE2X : V9X_GA102_D3D_COLOR_MODULATE;
        combine->alpha[0] = V9X_GA102_D3D_ALPHA_MODULATE;
        if (draw->texture.op == V9X_R3D_TEXOP_MODULATE &&
            draw->texture.alpha_diffuse == 0ul &&
            v9x_d3d_ga102_format_alpha(format) &&
            (draw->alpha_test_enable != 0ul || draw->blend_enable != 0ul)) {
            combine->alpha[0] = V9X_GA102_D3D_ALPHA_REPLACE;
        }
        return 1;
    case V9X_R3D_TEXOP_DECALALPHA:
        combine->color[0] = V9X_GA102_D3D_COLOR_DECAL;
        combine->alpha[0] = V9X_GA102_D3D_ALPHA_FRAGMENT;
        return 1;
    case V9X_R3D_TEXOP_ADD:
        combine->color[0] = V9X_GA102_D3D_COLOR_ADD;
        combine->alpha[0] = V9X_GA102_D3D_ALPHA_FRAGMENT;
        return 1;
    }
    return 0;
}

/* The units: their tables, and how they combine. */
static v9x_u32 v9x_d3d_ga102_map_units(const V9X_R3D_DRAW *draw,
                                       const V9X_D3D_GA102_TEXTURE *texture,
                                       struct v9x_ga102_d3d_state *state,
                                       v9x_u32 *headers, v9x_u32 *samplers)
{
    const V9X_R3D_TEXTURE *unit;
    v9x_u32 reason;
    v9x_u32 index;

    if (draw->texcoords1 != 0) {
        state->combine.units = 2ul;
    } else {
        state->combine.units = draw->texture.object != 0 ? 1ul : 0ul;
    }
    for (index = 0ul; index < state->combine.units; ++index) {
        unit = index == 0ul ? &draw->texture : &draw->texture1;
        if (texture != 0 &&
            v9x_d3d_ga102_format_signed(texture[index].format)) {
            return V9X_D3D_GA102_REFUSE_TEXTURE_FORMAT;
        }
        /* The core gives a cube's stage a program of its own; a volume is
         * a shader's alone. */
        if (texture != 0 && (texture[index].cube != 0ul ||
                             texture[index].depth != 0ul)) {
            return V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE;
        }
        reason = v9x_d3d_ga102_map_texture(
            unit, texture != 0 ? &texture[index] : 0,
            headers + index * V9X_GA102_TABLE_WORDS,
            samplers + index * V9X_GA102_TABLE_WORDS);
        if (reason != V9X_D3D_GA102_REFUSE_NONE) {
            return reason;
        }
        if (state->combine.units == 2ul) {
            if (!v9x_d3d_ga102_combine_ops(unit->color_op, unit->alpha_op,
                                           &state->combine.color[index],
                                           &state->combine.alpha[index])) {
                return V9X_D3D_GA102_REFUSE_TEXTURE_OP;
            }
        } else if (!v9x_d3d_ga102_one_unit(draw, texture[0].format,
                                           &state->combine)) {
            return V9X_D3D_GA102_REFUSE_TEXTURE_OP;
        }
    }
    if (draw->color_key_enable != 0ul && state->combine.units != 0ul &&
        (texture[0].has_key != 0ul ||
         (state->combine.units == 2ul && texture[1].has_key != 0ul))) {
        if (state->combine.units == 2ul ||
            !v9x_d3d_ga102_key(&texture[0], state->key)) {
            return V9X_D3D_GA102_REFUSE_COLOR_KEY;
        }
        state->combine.key = 1ul;
    }
    return V9X_D3D_GA102_REFUSE_NONE;
}

v9x_u32 v9x_d3d_ga102_target_format(v9x_u32 format)
{
    if (format >= V9X_R3D_FORMAT_R16F &&
        format <= V9X_R3D_FORMAT_A32B32G32R32F) {
        return V9X_GA102_D3D_TEX_R16F + (format - V9X_R3D_FORMAT_R16F);
    }
    if (format == V9X_R3D_FORMAT_RGB565) {
        return V9X_GA102_D3D_TEX_R5G6B5;
    }
    return format == V9X_R3D_FORMAT_XRGB8888 ? V9X_GA102_D3D_TEX_A8R8G8B8 :
                                               V9X_GA102_D3D_TEX_NONE;
}

v9x_u32 v9x_d3d_ga102_map_draw(const V9X_R3D_DRAW *draw,
                               const V9X_D3D_GA102_TEXTURE *texture,
                               const V9X_D3D_GA102_VIEW *view,
                               struct v9x_ga102_d3d_state *state,
                               v9x_u32 *headers, v9x_u32 *samplers)
{
    unsigned char *bytes = (unsigned char *)state;
    v9x_u32 index;
    v9x_u32 reason;
    v9x_u32 alpha;
    int depth_test;

    for (index = 0ul; index < sizeof(*state); ++index) {
        bytes[index] = 0u;
    }
    /* Levels in CPU memory are not sampled, and a second unit comes with
     * its coordinates or not at all: the fallback draws those. */
    if (draw->texture.levels != 0 || draw->texture1.levels != 0 ||
        (draw->texcoords1 == 0 && draw->texture1.object != 0) ||
        (draw->texcoords1 != 0 &&
         (draw->texture.object == 0 || draw->texture1.object == 0))) {
        return V9X_D3D_GA102_REFUSE_EXPLICIT;
    }

    state->target_format = v9x_d3d_ga102_target_format(draw->target.format);
    if (state->target_format == V9X_GA102_D3D_TEX_NONE ||
        draw->target.width == 0ul || draw->target.height == 0ul) {
        return V9X_D3D_GA102_REFUSE_TARGET;
    }
    state->target_srgb = draw->srgb_write != 0ul &&
                         state->target_format == V9X_GA102_D3D_TEX_A8R8G8B8 ?
                             1ul : 0ul;
    state->scissor.x1 = draw->target.width;
    state->scissor.y1 = draw->target.height;
    /* Alpha is written where the application asked for a target that keeps
     * it (A8R8G8B8, or a float one with all four); the top byte of an
     * X8R8G8B8 pixel is not its own to have drawn. */
    alpha = state->target_format != V9X_GA102_D3D_TEX_R5G6B5 &&
            draw->target_alpha != 0ul ?
            V9X_GA102_D3D_MASK_ALPHA : 0ul;
    state->color_mask = V9X_GA102_D3D_MASK_RGB | alpha;

    /* An explicit draw's scissor must be a non-empty rectangle inside the
     * target; its write mask names the channels written. */
    if (draw->explicit_state != 0ul) {
        if (draw->scissor_left >= draw->scissor_right ||
            draw->scissor_top >= draw->scissor_bottom ||
            draw->scissor_right > draw->target.width ||
            draw->scissor_bottom > draw->target.height) {
            return V9X_D3D_GA102_REFUSE_EXPLICIT;
        }
        state->scissor.x0 = draw->scissor_left;
        state->scissor.y0 = draw->scissor_top;
        state->scissor.x1 = draw->scissor_right;
        state->scissor.y1 = draw->scissor_bottom;
        state->color_mask = 0ul;
        if ((draw->write_mask & V9X_R3D_ABI_WRITE_RED) != 0ul) {
            state->color_mask |= V9X_GA102_D3D_MASK_RED;
        }
        if ((draw->write_mask & V9X_R3D_ABI_WRITE_GREEN) != 0ul) {
            state->color_mask |= V9X_GA102_D3D_MASK_GREEN;
        }
        if ((draw->write_mask & V9X_R3D_ABI_WRITE_BLUE) != 0ul) {
            state->color_mask |= V9X_GA102_D3D_MASK_BLUE;
        }
        if ((draw->write_mask & V9X_R3D_ABI_WRITE_ALPHA) != 0ul) {
            state->color_mask |= alpha;
        }
    }
    if ((draw->color_write_off & V9X_D3D_GA102_OFF_RED) != 0ul) {
        state->color_mask &= ~V9X_GA102_D3D_MASK_RED;
    }
    if ((draw->color_write_off & V9X_D3D_GA102_OFF_GREEN) != 0ul) {
        state->color_mask &= ~V9X_GA102_D3D_MASK_GREEN;
    }
    if ((draw->color_write_off & V9X_D3D_GA102_OFF_BLUE) != 0ul) {
        state->color_mask &= ~V9X_GA102_D3D_MASK_BLUE;
    }
    if ((draw->color_write_off & V9X_R3D_COLOR_WRITE_OFF_ALPHA) != 0ul) {
        state->color_mask &= ~V9X_GA102_D3D_MASK_ALPHA;
    }
    if (view != 0) {
        if (view->colour.width < draw->target.width ||
            view->colour.height < draw->target.height) {
            return V9X_D3D_GA102_REFUSE_TARGET;
        }
        state->target = view->colour;
    }

    /* With Z off the draw needs no buffer, Direct3D's ZENABLE FALSE, but
     * for its stencil, which that does not turn off. */
    depth_test = draw->depth_enable != 0ul && draw->depth.object != 0;
    if (draw->stencil.enable != 0ul && draw->depth.object == 0) {
        return V9X_D3D_GA102_REFUSE_STENCIL;
    }
    if (depth_test || draw->stencil.enable != 0ul) {
        if (depth_test && !v9x_d3d_ga102_compare(draw->depth_func)) {
            return V9X_D3D_GA102_REFUSE_DEPTH_FUNC;
        }
        if (view != 0) {
            if (view->with_zeta == 0ul ||
                view->zeta.width < draw->target.width ||
                view->zeta.height < draw->target.height) {
                return V9X_D3D_GA102_REFUSE_DEPTH_SURFACE;
            }
            state->zeta = view->zeta;
            state->zeta_bytes = view->zeta_bytes;
        }
        state->has_zeta = 1ul;
        /* Else V9X_GA102_DEPTH_OFF, which is zero, and no writes. */
        if (depth_test) {
            state->depth_func = draw->depth_func;
            state->depth_write = draw->depth_write != 0ul ? 1ul : 0ul;
            v9x_d3d_ga102_depth_bias(draw, state);
        }
    }
    if (draw->stencil.enable != 0ul &&
        ((view != 0 && view->zeta_bytes != 4ul) ||
         !v9x_d3d_ga102_stencil(&draw->stencil, &state->stencil))) {
        return V9X_D3D_GA102_REFUSE_STENCIL;
    }

    if (draw->blend_enable != 0ul) {
        if (!v9x_d3d_ga102_blend(draw, alpha, state)) {
            return V9X_D3D_GA102_REFUSE_BLEND;
        }
    }
    if (draw->alpha_test_enable != 0ul) {
        if (!v9x_d3d_ga102_compare(draw->alpha_func)) {
            return V9X_D3D_GA102_REFUSE_ALPHA_FUNC;
        }
        state->alpha_test = 1ul;
        state->alpha_func = draw->alpha_func;
        state->alpha_ref = v9x_d3d_ga102_part(draw->alpha_ref & 0xfful,
                                              255ul);
    }

    reason = v9x_d3d_ga102_map_units(draw, texture, state, headers, samplers);
    if (reason != V9X_D3D_GA102_REFUSE_NONE) {
        return reason;
    }

    /* The core leaves the fog factor in the specular alpha for vertex and
     * table fog alike (d3d_fog.h). */
    state->combine.specular = draw->specular_enable != 0ul ? 1ul : 0ul;
    state->combine.fog = draw->fog_enable != 0ul ? 1ul : 0ul;
    state->combine.flat = 0ul;
    state->fog[0] = v9x_d3d_ga102_part((draw->fog_color >> 16) & 0xfful,
                                       255ul);
    state->fog[1] = v9x_d3d_ga102_part((draw->fog_color >> 8) & 0xfful,
                                       255ul);
    state->fog[2] = v9x_d3d_ga102_part(draw->fog_color & 0xfful, 255ul);
    return V9X_D3D_GA102_REFUSE_NONE;
}
