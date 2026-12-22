#include <stdio.h>
#include <string.h>

#include "velocity9x/ati_mach64_engine.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* D3D / V9X_R3D_* numbers, written out so the test does not share the
 * implementation's constants. */
#define T_CMP_NEVER 1ul
#define T_CMP_ALWAYS 8ul
#define T_BLEND_ZERO 1ul
#define T_BLEND_ONE 2ul
#define T_BLEND_SRCCOLOR 3ul
#define T_BLEND_INVSRCCOLOR 4ul
#define T_BLEND_SRCALPHA 5ul
#define T_BLEND_INVSRCALPHA 6ul
#define T_BLEND_DESTALPHA 7ul
#define T_BLEND_INVDESTALPHA 8ul
#define T_BLEND_DESTCOLOR 9ul
#define T_BLEND_INVDESTCOLOR 10ul
#define T_BLEND_SRCALPHASAT 11ul
#define T_FILTER_NEAREST 1ul
#define T_FILTER_LINEAR 2ul
#define T_FILTER_MIPNEAREST 3ul
#define T_FILTER_MIPLINEAR 4ul
#define T_FILTER_LINEARMIPNEAREST 5ul
#define T_FILTER_LINEARMIPLINEAR 6ul
#define T_ADDRESS_WRAP 1ul
#define T_ADDRESS_MIRROR 2ul
#define T_ADDRESS_CLAMP 3ul
#define T_ADDRESS_BORDER 4ul
#define T_TEXOP_DECAL 1ul
#define T_TEXOP_MODULATE 2ul
#define T_TEXOP_DECALALPHA 3ul
#define T_TEXOP_MODULATEALPHA 4ul
#define T_TEXOP_DECALMASK 5ul
#define T_TEXOP_MODULATEMASK 6ul
#define T_TEXOP_COPY 7ul
#define T_TEXOP_ADD 8ul

/* An untextured flat RGB565 draw with a full-target scissor. */
static void base(struct v9x_m64_draw_request *request)
{
    memset(request, 0, sizeof(*request));
    request->target_format = 1ul;
    request->target_width = 640ul;
    request->target_height = 480ul;
    request->scissor_right = 640ul;
    request->scissor_bottom = 480ul;
    request->write_mask = 7ul;
    request->shade_mode = 1ul;
}

/* The measured item 4 texture: 8x8, one level, nearest, clamp, replace. */
static void textured(struct v9x_m64_draw_request *request, v9x_u32 format)
{
    base(request);
    request->textured = 1ul;
    request->texture_format = format;
    request->texture_width = 8ul;
    request->texture_height = 8ul;
    request->texture_levels = 1ul;
    request->texture_min_filter = T_FILTER_NEAREST;
    request->texture_mag_filter = T_FILTER_NEAREST;
    request->texture_address = T_ADDRESS_CLAMP;
    request->texture_op = T_TEXOP_DECAL;
}

static v9x_u32 check(const struct v9x_m64_draw_request *request)
{
    struct v9x_m64_draw_decision decision;
    return v9x_m64_check_draw(request, &decision);
}

static void test_arguments_and_target(void)
{
    struct v9x_m64_draw_request request;
    struct v9x_m64_draw_decision decision;

    base(&request);
    decision.light_fcn = 0xfffffffful;
    decision.texture_alpha = 0xfffffffful;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.light_fcn == 0ul && decision.texture_alpha == 0ul);
    CHECK(v9x_m64_check_draw(0, &decision) == V9X_M64_REFUSE_ARGUMENT);
    CHECK(v9x_m64_check_draw(&request, 0) == V9X_M64_REFUSE_ARGUMENT);

    /* XRGB1555 as well as RGB565; nothing else. */
    request.target_format = 2ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.target_format = 3ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TARGET_FORMAT);
    request.target_format = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TARGET_FORMAT);
    base(&request);
    request.target_width = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TARGET_FORMAT);

    /* The first failing rule is the one reported. */
    base(&request);
    request.target_format = 3ul;
    request.blend_enable = 1ul;
    request.src_blend = T_BLEND_DESTALPHA;
    CHECK(check(&request) == V9X_M64_REFUSE_TARGET_FORMAT);
}

static void test_scissor_mask_shade(void)
{
    struct v9x_m64_draw_request request;

    base(&request);
    request.scissor_left = 20ul;
    request.scissor_right = 21ul;
    request.scissor_top = 12ul;
    request.scissor_bottom = 13ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.scissor_right = 20ul;
    CHECK(check(&request) == V9X_M64_REFUSE_SCISSOR);
    base(&request);
    request.scissor_bottom = request.scissor_top;
    CHECK(check(&request) == V9X_M64_REFUSE_SCISSOR);
    base(&request);
    request.scissor_right = 641ul;
    CHECK(check(&request) == V9X_M64_REFUSE_SCISSOR);
    base(&request);
    request.scissor_bottom = 481ul;
    CHECK(check(&request) == V9X_M64_REFUSE_SCISSOR);
    base(&request);
    request.scissor_left = 100ul;
    request.scissor_right = 50ul;
    CHECK(check(&request) == V9X_M64_REFUSE_SCISSOR);

    base(&request);
    request.write_mask = 6ul;
    CHECK(check(&request) == V9X_M64_REFUSE_WRITE_MASK);
    request.write_mask = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_WRITE_MASK);

    base(&request);
    request.shade_mode = 2ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.shade_mode = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_SHADE);
    request.shade_mode = 3ul;
    CHECK(check(&request) == V9X_M64_REFUSE_SHADE);
}

static void test_depth(void)
{
    struct v9x_m64_draw_request request;
    v9x_u32 func;

    for (func = T_CMP_NEVER; func <= T_CMP_ALWAYS; ++func) {
        base(&request);
        request.depth_enable = 1ul;
        request.depth_bits = 16ul;
        request.depth_func = func;
        request.depth_write = func & 1ul;
        CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    }
    request.depth_func = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_DEPTH);
    request.depth_func = 9ul;
    CHECK(check(&request) == V9X_M64_REFUSE_DEPTH);
    request.depth_func = 2ul;
    request.depth_bits = 24ul;
    CHECK(check(&request) == V9X_M64_REFUSE_DEPTH);

    /* Depth state is irrelevant while the test is off. */
    request.depth_enable = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
}

static void test_blend_pairs(void)
{
    static const v9x_u32 sources[6] = {
        T_BLEND_ZERO, T_BLEND_ONE, T_BLEND_SRCALPHA, T_BLEND_INVSRCALPHA,
        T_BLEND_DESTCOLOR, T_BLEND_INVDESTCOLOR
    };
    static const v9x_u32 destinations[6] = {
        T_BLEND_ZERO, T_BLEND_ONE, T_BLEND_SRCCOLOR, T_BLEND_INVSRCCOLOR,
        T_BLEND_SRCALPHA, T_BLEND_INVSRCALPHA
    };
    static const v9x_u32 bad_sources[6] = {
        T_BLEND_SRCCOLOR, T_BLEND_INVSRCCOLOR, T_BLEND_DESTALPHA,
        T_BLEND_INVDESTALPHA, T_BLEND_SRCALPHASAT, 0ul
    };
    static const v9x_u32 bad_destinations[6] = {
        T_BLEND_DESTALPHA, T_BLEND_INVDESTALPHA, T_BLEND_DESTCOLOR,
        T_BLEND_INVDESTCOLOR, T_BLEND_SRCALPHASAT, 12ul
    };
    struct v9x_m64_draw_request request;
    unsigned int s;
    unsigned int d;
    unsigned int accepted = 0u;

    for (s = 0u; s < 6u; ++s) {
        for (d = 0u; d < 6u; ++d) {
            base(&request);
            request.blend_enable = 1ul;
            request.src_blend = sources[s];
            request.dst_blend = destinations[d];
            if (check(&request) == V9X_M64_REFUSE_NONE) {
                ++accepted;
            }
        }
    }
    CHECK(accepted == 36u);

    for (s = 0u; s < 6u; ++s) {
        base(&request);
        request.blend_enable = 1ul;
        request.src_blend = bad_sources[s];
        request.dst_blend = T_BLEND_ZERO;
        CHECK(check(&request) == V9X_M64_REFUSE_BLEND_FACTOR);
        request.src_blend = T_BLEND_ONE;
        request.dst_blend = bad_destinations[s];
        CHECK(check(&request) == V9X_M64_REFUSE_BLEND_FACTOR);
    }

    /* Factors are ignored while blending is off. */
    base(&request);
    request.src_blend = T_BLEND_DESTALPHA;
    request.dst_blend = T_BLEND_SRCALPHASAT;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
}

static void test_texture_shape_and_sampling(void)
{
    struct v9x_m64_draw_request request;
    v9x_u32 format;
    v9x_u32 edge;

    /* 565, 1555, 4444, and XRGB1555 (an untagged texture on a 5:5:5
     * desktop). */
    for (format = 0ul; format < 4ul; ++format) {
        textured(&request, format);
        CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    }
    textured(&request, 4ul);
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_FORMAT);

    /* Square powers of two from 2 to 256, the sizes the HAL probe samples
     * (4 and 2 since 2026-10-03). */
    textured(&request, 0ul);
    for (edge = 2ul; edge <= 256ul; edge <<= 1) {
        request.texture_width = edge;
        request.texture_height = edge;
        CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    }
    request.texture_width = 512ul;
    request.texture_height = 512ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_SHAPE);
    request.texture_width = 1ul;
    request.texture_height = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_SHAPE);
    request.texture_width = 24ul;
    request.texture_height = 24ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_SHAPE);
    /* Rectangles: each edge a power of two from 8 to 256, independently
     * (the texture-shape probe, 2026-10-01). */
    request.texture_width = 16ul;
    request.texture_height = 8ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.texture_width = 32ul;
    request.texture_height = 64ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.texture_width = 256ul;
    request.texture_height = 8ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.texture_width = 512ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_SHAPE);
    request.texture_width = 64ul;
    request.texture_height = 4ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.texture_height = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_SHAPE);
    request.texture_height = 24ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_SHAPE);
    /* A rectangle's chain runs to 1x1: one level per halving of the
     * larger edge, 64x16 down to 1x1 in seven. */
    request.texture_height = 16ul;
    request.texture_levels = 7ul;
    request.texture_min_filter = T_FILTER_MIPNEAREST;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.texture_levels = 8ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_MIP);
    request.texture_levels = 1ul;
    request.texture_min_filter = T_FILTER_NEAREST;

    /* A chain: up to one level per halving, with a filter that selects a
     * level. Blending between levels is unmeasured and refuses. */
    textured(&request, 0ul);
    request.texture_levels = 4ul;
    request.texture_min_filter = T_FILTER_MIPNEAREST;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.texture_min_filter = T_FILTER_MIPLINEAR;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.texture_min_filter = T_FILTER_NEAREST;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    /* Trilinear on a chain; LINEARMIPNEAREST, nearest within two levels
     * blended, has no engine function and refuses. */
    request.texture_min_filter = T_FILTER_LINEARMIPNEAREST;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_FILTER);
    request.texture_min_filter = T_FILTER_LINEARMIPLINEAR;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.texture_min_filter = T_FILTER_MIPNEAREST;
    request.texture_levels = 5ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_MIP);
    request.texture_levels = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_MIP);

    textured(&request, 0ul);
    request.texture_min_filter = T_FILTER_LINEAR;
    request.texture_mag_filter = T_FILTER_LINEAR;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.texture_min_filter = T_FILTER_MIPNEAREST;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_FILTER);
    request.texture_min_filter = T_FILTER_LINEAR;
    request.texture_mag_filter = T_FILTER_LINEARMIPLINEAR;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_FILTER);

    textured(&request, 0ul);
    request.texture_address = T_ADDRESS_WRAP;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.texture_address = T_ADDRESS_MIRROR;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_ADDRESS);
    request.texture_address = T_ADDRESS_BORDER;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_ADDRESS);
    request.texture_address = T_ADDRESS_WRAP;
    request.texture_wrap_u = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_ADDRESS);
    request.texture_wrap_u = 0ul;
    request.texture_wrap_v = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_ADDRESS);

    /* Texture fields are not read for an untextured draw. */
    base(&request);
    request.texture_format = 9ul;
    request.texture_op = T_TEXOP_ADD;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
}

struct op_case {
    v9x_u32 op;
    v9x_u32 format;
    v9x_u32 reason;
    v9x_u32 light;
    v9x_u32 alpha;
};

static void test_texture_ops(void)
{
    static const struct op_case cases[] = {
        { T_TEXOP_DECAL, 0ul, V9X_M64_REFUSE_NONE,
          V9X_M64_TEX_LIGHT_FCN_REPLACE, 0ul },
        { T_TEXOP_COPY, 1ul, V9X_M64_REFUSE_NONE,
          V9X_M64_TEX_LIGHT_FCN_REPLACE, V9X_M64_TEX_MAP_AEN },
        { T_TEXOP_MODULATE, 0ul, V9X_M64_REFUSE_NONE,
          V9X_M64_TEX_LIGHT_FCN_MODULATE, 0ul },
        { T_TEXOP_MODULATE, 2ul, V9X_M64_REFUSE_NONE,
          V9X_M64_TEX_LIGHT_FCN_MODULATE, V9X_M64_TEX_MAP_AEN },
        /* RGB565 ALPHA_DECAL weights by vertex alpha: emit REPLACE. */
        { T_TEXOP_DECALALPHA, 0ul, V9X_M64_REFUSE_NONE,
          V9X_M64_TEX_LIGHT_FCN_REPLACE, 0ul },
        { T_TEXOP_DECALALPHA, 1ul, V9X_M64_REFUSE_NONE,
          V9X_M64_TEX_LIGHT_FCN_ALPHA_DECAL, V9X_M64_TEX_MAP_AEN },
        { T_TEXOP_DECALALPHA, 2ul, V9X_M64_REFUSE_NONE,
          V9X_M64_TEX_LIGHT_FCN_ALPHA_DECAL, V9X_M64_TEX_MAP_AEN },
        /* XRGB1555 has no alpha: as RGB565. */
        { T_TEXOP_MODULATE, 3ul, V9X_M64_REFUSE_NONE,
          V9X_M64_TEX_LIGHT_FCN_MODULATE, 0ul },
        { T_TEXOP_DECALALPHA, 3ul, V9X_M64_REFUSE_NONE,
          V9X_M64_TEX_LIGHT_FCN_REPLACE, 0ul },
        /* No mode produces A = At*Af, but nothing here reads the alpha,
         * so MODULATE's A = At draws the same pixels. */
        { T_TEXOP_MODULATEALPHA, 2ul, V9X_M64_REFUSE_NONE,
          V9X_M64_TEX_LIGHT_FCN_MODULATE, V9X_M64_TEX_MAP_AEN },
        { T_TEXOP_DECALMASK, 1ul, V9X_M64_REFUSE_TEXTURE_OP, 0ul, 0ul },
        { T_TEXOP_MODULATEMASK, 1ul, V9X_M64_REFUSE_TEXTURE_OP, 0ul, 0ul },
        { T_TEXOP_ADD, 0ul, V9X_M64_REFUSE_TEXTURE_OP, 0ul, 0ul },
        { 0ul, 0ul, V9X_M64_REFUSE_TEXTURE_OP, 0ul, 0ul }
    };
    struct v9x_m64_draw_request request;
    struct v9x_m64_draw_decision decision;
    unsigned int index;

    for (index = 0u; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        textured(&request, cases[index].format);
        request.texture_op = cases[index].op;
        CHECK(v9x_m64_check_draw(&request, &decision) ==
              cases[index].reason);
        CHECK(decision.light_fcn == cases[index].light);
        CHECK(decision.texture_alpha == cases[index].alpha);
    }

    /* A later refusal clears the texture decision already made. */
    textured(&request, 1ul);
    request.texture_op = T_TEXOP_DECALALPHA;
    request.blend_enable = 1ul;
    request.src_blend = T_BLEND_SRCALPHASAT;
    request.dst_blend = T_BLEND_ZERO;
    CHECK(v9x_m64_check_draw(&request, &decision) ==
          V9X_M64_REFUSE_BLEND_FACTOR);
    CHECK(decision.light_fcn == 0ul && decision.texture_alpha == 0ul);
}

/*
 * MODULATEALPHA is MODULATE in colour and A = At*Af; the engine's MODULATE
 * gives A = At. The two draw the same pixels when nothing reads the
 * fragment's alpha (no alpha test, no source-alpha blend factor) or when
 * every vertex's alpha is 255, so Af = 1. Otherwise it stays refused.
 */
static void test_modulatealpha_equivalence(void)
{
    struct v9x_m64_draw_request request;
    struct v9x_m64_draw_decision decision;

    /* Blending on the destination colour reads no source alpha. */
    textured(&request, 0ul);
    request.texture_op = T_TEXOP_MODULATEALPHA;
    request.blend_enable = 1ul;
    request.src_blend = T_BLEND_DESTCOLOR;
    request.dst_blend = T_BLEND_ZERO;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.light_fcn == V9X_M64_TEX_LIGHT_FCN_MODULATE);

    /* Source-alpha blending with a translucent vertex: refused. */
    textured(&request, 2ul);
    request.texture_op = T_TEXOP_MODULATEALPHA;
    request.blend_enable = 1ul;
    request.src_blend = T_BLEND_SRCALPHA;
    request.dst_blend = T_BLEND_INVSRCALPHA;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_OP);
    /* ...and the destination factor alone reads it too. */
    request.src_blend = T_BLEND_ONE;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_OP);
    /* The same blend with every vertex opaque: Af = 1, so accepted. */
    request.src_blend = T_BLEND_SRCALPHA;
    request.vertex_alpha_opaque = 1ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.light_fcn == V9X_M64_TEX_LIGHT_FCN_MODULATE);
    CHECK(decision.texture_alpha == V9X_M64_TEX_MAP_AEN);

    /* An alpha test reads it: refused unless the vertices are opaque. */
    textured(&request, 2ul);
    request.texture_op = T_TEXOP_MODULATEALPHA;
    request.alpha_test_enable = 1ul;
    request.alpha_func = 5ul;
    request.alpha_ref = 128ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_OP);
    request.vertex_alpha_opaque = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
}

/*
 * A texture without alpha has At = 1, and item 10 measured the engine's
 * MODULATE giving A = Af there, so MODULATEALPHA is exact whatever the
 * vertices' alpha. The alpha test is another matter: its vertex-alpha
 * source has no scene, so one that can discard stays refused, as the test
 * and not as the op.
 */
static void test_modulatealpha_without_texel_alpha(void)
{
    static const v9x_u32 formats[2] = { 0ul, 3ul }; /* RGB565, XRGB1555 */
    struct v9x_m64_draw_request request;
    struct v9x_m64_draw_decision decision;
    unsigned int index;

    for (index = 0u; index < 2u; ++index) {
        textured(&request, formats[index]);
        request.texture_op = T_TEXOP_MODULATEALPHA;
        request.vertex_alpha_opaque = 0ul;
        request.vertex_alpha_min = 77ul;
        request.blend_enable = 1ul;
        request.src_blend = T_BLEND_SRCALPHA;
        request.dst_blend = T_BLEND_INVSRCALPHA;
        CHECK(v9x_m64_check_draw(&request, &decision) ==
              V9X_M64_REFUSE_NONE);
        CHECK(decision.light_fcn == V9X_M64_TEX_LIGHT_FCN_MODULATE);
        CHECK(decision.texture_alpha == 0ul);
        request.dst_blend = T_BLEND_ONE;
        CHECK(check(&request) == V9X_M64_REFUSE_NONE);

        /* GREATER 0 passes from 77 up: dropped, and the draw accepted. */
        request.alpha_test_enable = 1ul;
        request.alpha_func = 5ul;
        request.alpha_ref = 0ul;
        CHECK(v9x_m64_check_draw(&request, &decision) ==
              V9X_M64_REFUSE_NONE);
        CHECK(decision.alpha_test_dropped == 1ul);
        /* GREATER 128 can discard. */
        request.alpha_ref = 128ul;
        CHECK(check(&request) == V9X_M64_REFUSE_ALPHA_TEST);
    }
}

static void test_alpha_test(void)
{
    struct v9x_m64_draw_request request;
    struct v9x_m64_draw_decision decision;
    v9x_u32 func;

    for (func = T_CMP_NEVER; func <= T_CMP_ALWAYS; ++func) {
        textured(&request, 1ul);
        request.alpha_test_enable = 1ul;
        request.alpha_func = func;
        request.alpha_ref = 127ul;
        CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    }
    textured(&request, 2ul);
    request.alpha_test_enable = 1ul;
    request.alpha_func = T_CMP_ALWAYS;
    request.alpha_ref = 255ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.alpha_ref = 256ul;
    CHECK(check(&request) == V9X_M64_REFUSE_ALPHA_TEST);
    request.alpha_ref = 0ul;
    request.alpha_func = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_ALPHA_TEST);
    request.alpha_func = 9ul;
    CHECK(check(&request) == V9X_M64_REFUSE_ALPHA_TEST);

    /* Without texel alpha the tested alpha is the vertex's (255 under
     * DECAL and COPY). The engine's vertex-alpha test was never measured,
     * so a test every alpha from the batch's least up passes is dropped,
     * and any other refused. Half-Life's HUD tests NOTEQUAL 0 this way. */
    base(&request);
    request.alpha_test_enable = 1ul;
    request.alpha_func = T_CMP_ALWAYS;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.alpha_test_dropped == 1ul);
    request.alpha_func = 6ul;                   /* NOTEQUAL 0 */
    request.alpha_ref = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_ALPHA_TEST);
    request.vertex_alpha_min = 1ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.alpha_test_dropped == 1ul);
    textured(&request, 0ul);                    /* RGB565 */
    request.texture_op = T_TEXOP_MODULATE;
    request.alpha_test_enable = 1ul;
    request.alpha_func = 6ul;
    request.alpha_ref = 0ul;
    request.vertex_alpha_min = 1ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.alpha_test_dropped == 1ul);
    request.alpha_func = 7ul;                   /* GREATEREQUAL 1 */
    request.alpha_ref = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.alpha_func = 5ul;                   /* GREATER 1 */
    CHECK(check(&request) == V9X_M64_REFUSE_ALPHA_TEST);
    request.alpha_func = 2ul;                   /* LESS: needs the most */
    CHECK(check(&request) == V9X_M64_REFUSE_ALPHA_TEST);
    request.texture_op = T_TEXOP_DECAL;         /* alpha 255 */
    request.alpha_func = 5ul;
    request.alpha_ref = 254ul;
    request.vertex_alpha_min = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.alpha_ref = 255ul;
    CHECK(check(&request) == V9X_M64_REFUSE_ALPHA_TEST);
    /* With texel alpha the engine tests it, as before. */
    textured(&request, 1ul);
    request.alpha_test_enable = 1ul;
    request.alpha_func = 5ul;
    request.alpha_ref = 127ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.alpha_test_dropped == 0ul);
}

static void test_fog_and_unmeasured_knobs(void)
{
    struct v9x_m64_draw_request request;
    struct v9x_m64_draw_decision decision;

    base(&request);
    request.fog_enable = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.shade_mode = 2ul;
    request.depth_enable = 1ul;
    request.depth_bits = 16ul;
    request.depth_func = 4ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);

    /* Even the ONE/ZERO pair counts: the blend unit is the fog unit. The
     * blend is drawn and the fog dropped: Thief II fogs its lightmap
     * pass, and refusing it lost every lightmap (A8U4I5, 2026-10-14). */
    base(&request);
    request.fog_enable = 1ul;
    request.blend_enable = 1ul;
    request.src_blend = T_BLEND_ONE;
    request.dst_blend = T_BLEND_ZERO;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.fog_dropped == 1ul);
    /* With the fog dropped its words carry only specular. */
    request.specular_enable = 1ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.fog_dropped == 1ul);
    /* A fogged multiply blend over a texture without alpha is fogged in the
     * texture stage instead: ALPHA_DECAL, C = Cf(1-Af) + Ct Af on RGB565
     * (item 10), with the fog colour as Cf and the factor as Af, is
     * Direct3D's fogged source. Thief II's lightmap pass, which drew its
     * walls black in the fog with the fog dropped (A8U4I5 boot 480). */
    textured(&request, V9X_M64_TEXTURE_FORMAT_RGB565);
    request.texture_op = T_TEXOP_MODULATE;
    request.fog_enable = 1ul;
    request.blend_enable = 1ul;
    request.src_blend = T_BLEND_DESTCOLOR;
    request.dst_blend = T_BLEND_ZERO;
    request.vertex_rgb_white = 1ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.fog_as_decal == 1ul && decision.fog_dropped == 0ul);
    CHECK(decision.light_fcn == V9X_M64_TEX_LIGHT_FCN_ALPHA_DECAL);
    /* The other spelling of the multiply. */
    request.src_blend = T_BLEND_ZERO;
    request.dst_blend = T_BLEND_SRCCOLOR;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.fog_as_decal == 1ul);
    /* MODULATE by a coloured vertex: the stage cannot hold both. */
    request.vertex_rgb_white = 0ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.fog_as_decal == 0ul && decision.fog_dropped == 1ul);
    /* DECAL ignores the vertex colour. */
    request.texture_op = T_TEXOP_DECAL;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.fog_as_decal == 1ul);
    /* Texel alpha is ALPHA_DECAL's weight then, not the vertex's. */
    textured(&request, V9X_M64_TEXTURE_FORMAT_ARGB1555);
    request.texture_op = T_TEXOP_DECAL;
    request.fog_enable = 1ul;
    request.blend_enable = 1ul;
    request.src_blend = T_BLEND_DESTCOLOR;
    request.dst_blend = T_BLEND_ZERO;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.fog_as_decal == 0ul && decision.fog_dropped == 1ul);
    /* An additive blend is not a multiply. */
    textured(&request, V9X_M64_TEXTURE_FORMAT_RGB565);
    request.texture_op = T_TEXOP_DECAL;
    request.fog_enable = 1ul;
    request.blend_enable = 1ul;
    request.src_blend = T_BLEND_ONE;
    request.dst_blend = T_BLEND_ONE;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.fog_as_decal == 0ul && decision.fog_dropped == 1ul);

    /* Fog without a blend is drawn as fog. */
    base(&request);
    request.fog_enable = 1ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.fog_dropped == 0ul);

    /* Fog over a texture, as Mesa's driver does it (probe D3DFogTex). */
    textured(&request, 0ul);
    request.fog_enable = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);

    /* Specular is ALPHA_TST_CNTL SPECULAR_LIGHT_EN over the specular
     * words; with fog those words carry both, which is unmeasured. */
    base(&request);
    request.specular_enable = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.fog_enable = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_SPECULAR);
    /* A colour key is the texel compare (CLR_CMP_SRC_TEXEL): drawn when the
     * texture carries a key, and without effect when nothing is textured or
     * the texture has none, as Direct3D defines COLORKEYENABLE. */
    base(&request);
    request.color_key_enable = 1ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.color_keyed == 0ul);
    textured(&request, V9X_M64_TEXTURE_FORMAT_RGB565);
    request.color_key_enable = 1ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.color_keyed == 0ul);
    request.texture_color_key_valid = 1ul;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.color_keyed == 1ul);
    /* Unmeasured over two textures. */
    request.composite = 1ul;
    CHECK(check(&request) != V9X_M64_REFUSE_NONE);
    base(&request);
    request.alpha_force = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_ALPHA_FORCE);
}

/* The measured combinations: every Phase 4 scene's state is accepted. */
static void test_measured_scenes_accept(void)
{
    struct v9x_m64_draw_request request;
    struct v9x_m64_draw_decision decision;

    /* Item 10: ARGB4444 modulate blended over the target. */
    textured(&request, 2ul);
    request.texture_op = T_TEXOP_MODULATE;
    request.shade_mode = 2ul;
    request.blend_enable = 1ul;
    request.src_blend = T_BLEND_SRCALPHA;
    request.dst_blend = T_BLEND_INVSRCALPHA;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.light_fcn == V9X_M64_TEX_LIGHT_FCN_MODULATE);
    CHECK(decision.texture_alpha == V9X_M64_TEX_MAP_AEN);

    /* Items 6 and 8: wrap, bilinear, ARGB1555 alpha test. */
    textured(&request, 1ul);
    request.texture_address = T_ADDRESS_WRAP;
    request.texture_min_filter = T_FILTER_LINEAR;
    request.texture_mag_filter = T_FILTER_LINEAR;
    request.alpha_test_enable = 1ul;
    request.alpha_func = 5ul;
    request.alpha_ref = 127ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);

    /* Items 3 and 11: Z16 write with a scissor. */
    base(&request);
    request.depth_enable = 1ul;
    request.depth_bits = 16ul;
    request.depth_func = 2ul;
    request.depth_write = 1ul;
    request.scissor_left = 14ul;
    request.scissor_right = 30ul;
    request.scissor_top = 9ul;
    request.scissor_bottom = 17ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
}

/* Render-interface combine numbers (r3d_abi.h), written out. */
#define T_COLOROP_REPLACE    1ul
#define T_COLOROP_MODULATE   2ul
#define T_COLOROP_DECALALPHA 3ul
#define T_COLOROP_BLEND      4ul
#define T_ALPHAOP_FRAGMENT   0ul
#define T_ALPHAOP_REPLACE    1ul
#define T_ALPHAOP_MODULATE   2ul

/* GLQuake's lightmap pass in one: unit 0 replace, unit 1 a 16x16 RGB565
 * lightmap modulated over it, both bilinear and clamped. */
static void composite(struct v9x_m64_draw_request *request)
{
    textured(request, 0ul);
    request->composite = 1ul;
    request->composite_format = 0ul;
    request->composite_width = 16ul;
    request->composite_height = 16ul;
    request->composite_min_filter = T_FILTER_LINEAR;
    request->composite_mag_filter = T_FILTER_LINEAR;
    request->composite_address = T_ADDRESS_CLAMP;
    request->composite_color_op = T_COLOROP_MODULATE;
    request->composite_alpha_op = T_ALPHAOP_FRAGMENT;
}

static void test_composite(void)
{
    struct v9x_m64_draw_request request;
    struct v9x_m64_draw_decision decision;

    composite(&request);
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.light_fcn == V9X_M64_TEX_LIGHT_FCN_REPLACE);
    request.texture_op = T_TEXOP_MODULATE;
    CHECK(v9x_m64_check_draw(&request, &decision) == V9X_M64_REFUSE_NONE);
    CHECK(decision.light_fcn == V9X_M64_TEX_LIGHT_FCN_MODULATE);

    /* Wrapped, other formats, mip filters (sampled at level 0). */
    composite(&request);
    request.composite_address = T_ADDRESS_WRAP;
    request.composite_format = 1ul;
    request.composite_min_filter = T_FILTER_MIPLINEAR;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.composite_format = 2ul;
    request.composite_width = 256ul;
    request.composite_height = 2ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);

    /* Untextured, or a texture the sampler cannot read. */
    composite(&request);
    request.textured = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    composite(&request);
    request.composite_format = 0xfffffffful;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    composite(&request);
    request.composite_width = 512ul;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    composite(&request);
    request.composite_height = 12ul;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    composite(&request);
    request.composite_mag_filter = T_FILTER_MIPNEAREST;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    composite(&request);
    request.composite_min_filter = T_FILTER_LINEARMIPNEAREST;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    composite(&request);
    request.composite_address = T_ADDRESS_MIRROR;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);

    /* MODULATE is the one combine Mesa's driver drew; the others refuse. */
    composite(&request);
    request.composite_color_op = T_COLOROP_REPLACE;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    request.composite_color_op = T_COLOROP_DECALALPHA;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    request.composite_color_op = T_COLOROP_BLEND;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);

    /* The second texture's alpha only where nothing reads it. */
    composite(&request);
    request.composite_format = 2ul;
    request.composite_alpha_op = T_ALPHAOP_MODULATE;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);
    request.blend_enable = 1ul;
    request.src_blend = T_BLEND_SRCALPHA;
    request.dst_blend = T_BLEND_INVSRCALPHA;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    request.composite_alpha_op = T_ALPHAOP_REPLACE;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    request.composite_alpha_op = T_ALPHAOP_FRAGMENT;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);

    /* Decal by the first texture's alpha is a lerp before the product,
     * not after it; RGB565's DECALALPHA is REPLACE and stays. */
    composite(&request);
    request.texture_format = 1ul;
    request.texture_op = T_TEXOP_DECALALPHA;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    request.texture_format = 0ul;
    CHECK(check(&request) == V9X_M64_REFUSE_NONE);

    /* Fog and specular over the composite were not measured. */
    composite(&request);
    request.fog_enable = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);
    composite(&request);
    request.specular_enable = 1ul;
    CHECK(check(&request) == V9X_M64_REFUSE_COMPOSITE);

    /* The first texture's own rules still apply first. */
    composite(&request);
    request.texture_width = 512ul;
    CHECK(check(&request) == V9X_M64_REFUSE_TEXTURE_SHAPE);
}

unsigned int v9x_run_mach64_policy_tests(void)
{
    test_arguments_and_target();
    test_scissor_mask_shade();
    test_depth();
    test_blend_pairs();
    test_texture_shape_and_sampling();
    test_texture_ops();
    test_modulatealpha_equivalence();
    test_modulatealpha_without_texel_alpha();
    test_alpha_test();
    test_fog_and_unmeasured_knobs();
    test_measured_scenes_accept();
    test_composite();
    return failures;
}
