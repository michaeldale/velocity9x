#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_ga102_map.h"
#include "velocity9x/r3d_abi.h"

/*
 * The neutral draw to the GA102's state (src\display32\d3d\
 * d3d_ga102_map.c): targets, Z, blends, tests, textures, how they combine,
 * and every refusal.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

static int object;
static v9x_u32 headers[2ul * V9X_GA102_TABLE_WORDS];
static v9x_u32 samplers[2ul * V9X_GA102_TABLE_WORDS];
static struct v9x_ga102_d3d_state state;
static V9X_D3D_GA102_VIEW view;
static V9X_D3D_GA102_TEXTURE texture[2];
static V9X_R3D_DRAW draw;

static v9x_u32 float_bits(float value)
{
    union {
        float f;
        v9x_u32 u;
    } converted;

    converted.f = value;
    return converted.u;
}

/* A 640x480 RGB565 target, Gouraud, its tiled copy and Z, and a 64x32
 * A8R8G8B8 texture not yet bound. */
static void base(void)
{
    memset(&draw, 0, sizeof(draw));
    memset(&view, 0, sizeof(view));
    memset(texture, 0, sizeof(texture));
    draw.target.offset = 0x00100000ul;
    draw.target.pitch = 1280ul;
    draw.target.width = 640ul;
    draw.target.height = 480ul;
    draw.target.format = V9X_R3D_FORMAT_RGB565;
    draw.target.object = &object;
    draw.depth_func = V9X_R3D_CMP_LESSEQUAL;
    draw.src_blend = V9X_R3D_BLEND_ONE;
    draw.dst_blend = V9X_R3D_BLEND_ZERO;
    draw.alpha_func = V9X_R3D_CMP_ALWAYS;
    draw.shade_mode = V9X_R3D_SHADE_GOURAUD;

    view.colour.address = 0x10000000ul;
    view.colour.pitch = 1280ul;
    view.colour.width = 640ul;
    view.colour.height = 480ul;
    view.colour.tiled = 1ul;
    view.colour.block = 4ul;
    view.zeta = view.colour;
    view.zeta.address = 0x18000000ul;
    view.zeta.pitch = 2560ul;
    view.zeta_bytes = 4ul;
    view.with_zeta = 1ul;

    texture[0].format = V9X_GA102_D3D_TEX_A8R8G8B8;
    texture[0].width = 64ul;
    texture[0].height = 32ul;
    texture[0].pitch = 256ul;
    texture[0].address = 0x04200000ul;
    texture[1] = texture[0];
    texture[1].address = 0x04300000ul;
}

static void bind(V9X_R3D_TEXTURE *unit)
{
    unit->object = &object;
    unit->min_filter = V9X_R3D_FILTER_LINEAR;
    unit->mag_filter = V9X_R3D_FILTER_LINEAR;
    unit->op = V9X_R3D_TEXOP_MODULATE;
    unit->address = V9X_R3D_ADDRESS_WRAP;
}

static v9x_u32 map(void)
{
    return v9x_d3d_ga102_map_draw(&draw, texture, &view, &state, headers,
                                  samplers);
}

static void test_target(void)
{
    base();
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.target.address == 0x10000000ul && state.target.tiled == 1ul);
    CHECK(state.target_format == V9X_GA102_D3D_TEX_R5G6B5);
    CHECK(state.scissor.x0 == 0ul && state.scissor.y0 == 0ul &&
          state.scissor.x1 == 640ul && state.scissor.y1 == 480ul);
    CHECK(state.color_mask == V9X_GA102_D3D_MASK_RGB);
    CHECK(state.has_zeta == 0ul && state.blend == 0ul &&
          state.alpha_test == 0ul && state.combine.units == 0ul &&
          state.combine.key == 0ul);

    draw.target.format = V9X_R3D_FORMAT_XRGB8888;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.target_format == V9X_GA102_D3D_TEX_A8R8G8B8);
    CHECK(state.color_mask == V9X_GA102_D3D_MASK_RGB);
    /* sRGB is written into this format and no other. */
    CHECK(state.target_srgb == 0ul);
    draw.srgb_write = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.target_srgb == 1ul);
    draw.target.format = V9X_R3D_FORMAT_RGB565;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.target_srgb == 0ul);
    draw.target.format = V9X_R3D_FORMAT_XRGB8888;
    draw.srgb_write = 0ul;
    /* An A8R8G8B8 one keeps its alpha, unless that is masked off. */
    draw.target_alpha = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.color_mask ==
              (V9X_GA102_D3D_MASK_RGB | V9X_GA102_D3D_MASK_ALPHA));
    draw.color_write_off = V9X_R3D_COLOR_WRITE_OFF_ALPHA;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.color_mask == V9X_GA102_D3D_MASK_RGB);
    /* D3DRS_COLORWRITEENABLE's red and blue off. */
    draw.color_write_off = 5ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.color_mask ==
              (V9X_GA102_D3D_MASK_GREEN | V9X_GA102_D3D_MASK_ALPHA));
    draw.color_write_off = 0ul;
    /* A 16-bit target has none to keep. */
    draw.target.format = V9X_R3D_FORMAT_RGB565;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.color_mask == V9X_GA102_D3D_MASK_RGB);
    draw.target_alpha = 0ul;
    draw.target.format = V9X_R3D_FORMAT_XRGB1555;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TARGET);

    /* A tiled copy smaller than the target. */
    base();
    view.colour.height = 479ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TARGET);
    base();
    draw.target.width = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TARGET);

    /* Asked without surfaces. */
    base();
    draw.depth.object = &object;
    draw.depth_enable = 1ul;
    CHECK(v9x_d3d_ga102_map_draw(&draw, texture, 0, &state, headers,
                                 samplers) == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.target.address == 0ul && state.zeta.address == 0ul);
}

/* Direct3D 9's float targets: all six, the alpha of those that have one
 * the core's to say. */
static void test_float_target(void)
{
    v9x_u32 index;

    for (index = 0ul; index < 6ul; ++index) {
        base();
        draw.target.format = V9X_R3D_FORMAT_R16F + index;
        CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
        CHECK(state.target_format == V9X_GA102_D3D_TEX_R16F + index);
        CHECK(state.color_mask == V9X_GA102_D3D_MASK_RGB);
        draw.target_alpha = 1ul;
        CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
              state.color_mask ==
                  (V9X_GA102_D3D_MASK_RGB | V9X_GA102_D3D_MASK_ALPHA));
    }
    draw.target.format = V9X_R3D_FORMAT_A32B32G32R32F + 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TARGET);
    CHECK(v9x_d3d_ga102_target_format(V9X_R3D_FORMAT_XRGB1555) ==
          V9X_GA102_D3D_TEX_NONE);
}

static void test_explicit(void)
{
    base();
    draw.explicit_state = 1ul;
    draw.scissor_left = 10ul;
    draw.scissor_top = 20ul;
    draw.scissor_right = 30ul;
    draw.scissor_bottom = 40ul;
    draw.write_mask = V9X_R3D_ABI_WRITE_RED | V9X_R3D_ABI_WRITE_BLUE;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.scissor.x0 == 10ul && state.scissor.y0 == 20ul &&
          state.scissor.x1 == 30ul && state.scissor.y1 == 40ul);
    CHECK(state.color_mask ==
          (V9X_GA102_D3D_MASK_RED | V9X_GA102_D3D_MASK_BLUE));
    draw.write_mask = V9X_R3D_ABI_WRITE_GREEN;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.color_mask == V9X_GA102_D3D_MASK_GREEN);
    draw.target.format = V9X_R3D_FORMAT_XRGB8888;
    draw.write_mask = V9X_R3D_ABI_WRITE_GREEN | V9X_R3D_ABI_WRITE_ALPHA;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.color_mask == V9X_GA102_D3D_MASK_GREEN);
    draw.target_alpha = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.color_mask ==
              (V9X_GA102_D3D_MASK_GREEN | V9X_GA102_D3D_MASK_ALPHA));
    draw.scissor_right = 641ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_EXPLICIT);
    draw.scissor_right = 10ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_EXPLICIT);

    /* A second unit without coordinates, or coordinates without one. */
    base();
    bind(&draw.texture1);
    CHECK(map() == V9X_D3D_GA102_REFUSE_EXPLICIT);
    base();
    bind(&draw.texture);
    draw.texcoords1 = (const float *)&object;
    CHECK(map() == V9X_D3D_GA102_REFUSE_EXPLICIT);
}

static void test_depth(void)
{
    base();
    draw.depth.object = &object;
    draw.depth_enable = 1ul;
    draw.depth_write = 5ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.has_zeta == 1ul && state.zeta.address == 0x18000000ul &&
          state.depth_func == V9X_R3D_CMP_LESSEQUAL &&
          state.depth_write == 1ul && state.zeta_bytes == 4ul);
    view.zeta_bytes = 2ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.zeta_bytes == 2ul);
    draw.depth_func = 9ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_DEPTH_FUNC);
    draw.depth_func = V9X_R3D_CMP_ALWAYS;
    view.zeta.width = 639ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_DEPTH_SURFACE);
    view.zeta.width = 640ul;
    view.with_zeta = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_DEPTH_SURFACE);
    /* ZENABLE FALSE, or no Z buffer, needs none. */
    draw.depth_enable = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.has_zeta == 0ul);
    draw.depth_enable = 1ul;
    draw.depth.object = 0;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.has_zeta == 0ul);

    CHECK(v9x_d3d_ga102_depth_bits(0ul, 2ul) == 0ul);
    CHECK(v9x_d3d_ga102_depth_bits(0xfffful, 2ul) == float_bits(1.0f));
    CHECK(v9x_d3d_ga102_depth_bits(0x3333ul, 2ul) == float_bits(0.2f));
    CHECK(v9x_d3d_ga102_depth_bits(0xffdeadul, 2ul) ==
          v9x_d3d_ga102_depth_bits(0xdeadul, 2ul));
    CHECK(v9x_d3d_ga102_depth_bits(0xabfffffful, 4ul) == float_bits(1.0f));
    CHECK(v9x_d3d_ga102_depth_bits(0x00800000ul, 4ul) ==
          float_bits((float)(8388608.0 / 16777215.0)));
}

static void base_stencil(void)
{
    base();
    draw.depth.object = &object;
    draw.depth_enable = 1ul;
    draw.stencil.enable = 1ul;
    draw.stencil.func = V9X_R3D_CMP_EQUAL;
    draw.stencil.ref = 0x1a5ul;
    draw.stencil.fail = V9X_R3D_STENCILOP_KEEP;
    draw.stencil.zfail = V9X_R3D_STENCILOP_INCR;
    draw.stencil.pass = V9X_R3D_STENCILOP_REPLACE;
    draw.stencil.mask = 0xfffffffful;
    draw.stencil.write_mask = 0xffffff0ful;
}

static void test_stencil(void)
{
    base_stencil();
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.stencil.enable == 1ul && state.stencil.two_sided == 0ul &&
          state.stencil.front.func == V9X_R3D_CMP_EQUAL &&
          state.stencil.front.fail == 1ul &&
          state.stencil.front.zfail == 7ul &&
          state.stencil.front.pass == 3ul && state.stencil.ref == 0xa5ul &&
          state.stencil.mask == 0xfful && state.stencil.write_mask == 0x0ful);

    /* ZENABLE FALSE: the stencil still tests, and nothing tests depth. */
    draw.depth_enable = 0ul;
    draw.depth_write = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.has_zeta == 1ul &&
          state.zeta.address == 0x18000000ul && state.depth_func == 0ul &&
          state.depth_write == 0ul && state.stencil.enable == 1ul);

    /* Counter-clockwise triangles by their own states. */
    base_stencil();
    draw.stencil.two_sided = 1ul;
    draw.stencil.ccw_func = V9X_R3D_CMP_ALWAYS;
    draw.stencil.ccw_fail = V9X_R3D_STENCILOP_KEEP;
    draw.stencil.ccw_zfail = V9X_R3D_STENCILOP_DECR;
    draw.stencil.ccw_pass = V9X_R3D_STENCILOP_KEEP;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.stencil.two_sided == 1ul &&
          state.stencil.back.func == V9X_R3D_CMP_ALWAYS &&
          state.stencil.back.fail == 1ul && state.stencil.back.zfail == 8ul &&
          state.stencil.back.pass == 1ul);
    draw.stencil.ccw_pass = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_STENCIL);
    draw.stencil.two_sided = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);

    /* Values Direct3D has not, and buffers without one. */
    draw.stencil.pass = 9ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_STENCIL);
    base_stencil();
    draw.stencil.func = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_STENCIL);
    base_stencil();
    view.zeta_bytes = 2ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_STENCIL);
    base_stencil();
    view.with_zeta = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_DEPTH_SURFACE);
    base_stencil();
    draw.depth.object = 0;
    CHECK(map() == V9X_D3D_GA102_REFUSE_STENCIL);
}

/* Which parts of a cell a fill's mask names. */
static void test_fill_parts(void)
{
    CHECK(v9x_d3d_ga102_fill_parts(0ul, 4ul) ==
          (V9X_GA102_D3D_CLEAR_DEPTH | V9X_GA102_D3D_CLEAR_STENCIL));
    CHECK(v9x_d3d_ga102_fill_parts(0ul, 2ul) == V9X_GA102_D3D_CLEAR_DEPTH);
    CHECK(v9x_d3d_ga102_fill_parts(0x00fffffful, 4ul) ==
          V9X_GA102_D3D_CLEAR_DEPTH);
    CHECK(v9x_d3d_ga102_fill_parts(0xff000000ul, 4ul) ==
          V9X_GA102_D3D_CLEAR_STENCIL);
    CHECK(v9x_d3d_ga102_fill_parts(0x0f000000ul, 4ul) == 0ul);
    CHECK(v9x_d3d_ga102_fill_parts(0xff000000ul, 2ul) == 0ul);
}

/* A clear's pixel, in either layout, as the floats that give it back. */
static void test_clear_pixel(void)
{
    v9x_u32 rgba[4];

    v9x_d3d_ga102_clear_colour(0x80ff3300ul, 4ul, rgba);
    CHECK(rgba[0] == float_bits(1.0f) && rgba[1] == float_bits(0.2f) &&
          rgba[2] == 0ul &&
          rgba[3] == float_bits((float)(128.0 / 255.0)));
    v9x_d3d_ga102_clear_colour(0xf81ful, 2ul, rgba);
    CHECK(rgba[0] == float_bits(1.0f) && rgba[1] == 0ul &&
          rgba[2] == float_bits(1.0f));
    v9x_d3d_ga102_clear_colour(21ul << 5, 2ul, rgba);
    CHECK(rgba[0] == 0ul &&
          rgba[1] == float_bits((float)(21.0 / 63.0)) && rgba[2] == 0ul);
}

static void test_blend(void)
{
    static const v9x_u32 codes[12] = {
        0ul, V9X_GA102_D3D_BLEND_ZERO, V9X_GA102_D3D_BLEND_ONE,
        V9X_GA102_D3D_BLEND_SRC_COLOR, V9X_GA102_D3D_BLEND_INV_SRC_COLOR,
        V9X_GA102_D3D_BLEND_SRC_ALPHA, V9X_GA102_D3D_BLEND_INV_SRC_ALPHA,
        V9X_GA102_D3D_BLEND_ONE, V9X_GA102_D3D_BLEND_ZERO,
        V9X_GA102_D3D_BLEND_DST_COLOR,
        V9X_GA102_D3D_BLEND_INV_DST_COLOR, V9X_GA102_D3D_BLEND_SRC_ALPHA_SAT
    };
    v9x_u32 factor;

    base();
    draw.blend_enable = 1ul;
    for (factor = 0ul; factor < 12ul; ++factor) {
        draw.src_blend = factor;
        draw.dst_blend = V9X_R3D_BLEND_ONE;
        if (codes[factor] == 0ul) {
            CHECK(map() == V9X_D3D_GA102_REFUSE_BLEND);
        } else {
            CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.blend == 1ul &&
                  state.blend_src == codes[factor] &&
                  state.blend_dst == V9X_GA102_D3D_BLEND_ONE);
        }
        draw.src_blend = V9X_R3D_BLEND_ONE;
        draw.dst_blend = factor;
        if (codes[factor] == 0ul || factor == V9X_R3D_BLEND_SRCALPHASAT) {
            CHECK(map() == V9X_D3D_GA102_REFUSE_BLEND);
        } else {
            CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
                  state.blend_dst == codes[factor]);
        }
    }

    /* Destination alpha is one where the target keeps none (above), and
     * the target's where it does. */
    draw.target.format = V9X_R3D_FORMAT_XRGB8888;
    draw.target_alpha = 1ul;
    draw.src_blend = V9X_R3D_BLEND_DESTALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVDESTALPHA;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.blend_src == V9X_GA102_D3D_BLEND_DST_ALPHA &&
          state.blend_dst == V9X_GA102_D3D_BLEND_INV_DST_ALPHA);
}

/* DirectX 9's: the equations, the constant, and the source that sets
 * both factors. */
static void test_blend9(void)
{
    static const v9x_u32 ops[6] = {
        V9X_GA102_D3D_BLEND_OP_ADD, V9X_GA102_D3D_BLEND_OP_ADD,
        V9X_GA102_D3D_BLEND_OP_SUBTRACT, V9X_GA102_D3D_BLEND_OP_REVSUBTRACT,
        V9X_GA102_D3D_BLEND_OP_MIN, V9X_GA102_D3D_BLEND_OP_MAX
    };
    v9x_u32 op;

    base();
    draw.blend_enable = 1ul;
    for (op = 0ul; op < 6ul; ++op) {
        draw.blend_op = op;
        CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.blend_op == ops[op]);
    }
    draw.blend_op = 6ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_BLEND);
    draw.blend_op = 0ul;
    draw.src_blend = V9X_R3D_BLEND_BLENDFACTOR;
    draw.dst_blend = V9X_R3D_BLEND_INVBLENDFACTOR;
    draw.blend_factor = 0xff003300ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.blend_src == V9X_GA102_D3D_BLEND_CONSTANT &&
          state.blend_dst == V9X_GA102_D3D_BLEND_INV_CONSTANT &&
          state.blend_color[0] == 0ul &&
          state.blend_color[1] == float_bits(0.2f) &&
          state.blend_color[3] == float_bits(1.0f));
    draw.src_blend = V9X_R3D_BLEND_BOTHSRCALPHA;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.blend_src == V9X_GA102_D3D_BLEND_SRC_ALPHA &&
          state.blend_dst == V9X_GA102_D3D_BLEND_INV_SRC_ALPHA);
    draw.src_blend = V9X_R3D_BLEND_BOTHINVSRCALPHA;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.blend_src == V9X_GA102_D3D_BLEND_INV_SRC_ALPHA &&
          state.blend_dst == V9X_GA102_D3D_BLEND_SRC_ALPHA);
}

/* Direct3D 9's bias in depth, as steps of the buffer the draw has. */
static void test_depth_bias(void)
{
    base();
    draw.depth.object = &object;
    draw.depth_enable = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.depth_offset == 0ul);
    draw.depth_bias = 0x80000000ul;         /* minus zero is none */
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.depth_offset == 0ul);
    draw.depth_bias = float_bits(-1.0f / 16384.0f);
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.depth_offset == 1ul &&
          state.depth_units == float_bits(-1024.0f) &&
          state.depth_slope == 0ul);
    view.zeta_bytes = 2ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.depth_units == float_bits(-4.0f));
    draw.depth_bias = 0ul;
    draw.slope_bias = float_bits(2.0f);
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.depth_offset == 1ul &&
          state.depth_units == 0ul &&
          state.depth_slope == float_bits(2.0f));
}

static void test_alpha(void)
{
    base();
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATER;
    draw.alpha_ref = 0x1fful;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.alpha_test == 1ul &&
          state.alpha_func == V9X_R3D_CMP_GREATER &&
          state.alpha_ref == float_bits(1.0f));
    draw.alpha_func = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_ALPHA_FUNC);
}

static void test_texture(void)
{
    struct v9x_ga102_d3d_texture want;
    struct v9x_ga102_d3d_sampler sampler;
    v9x_u32 words[V9X_GA102_TABLE_WORDS];

    base();
    bind(&draw.texture);
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    memset(&want, 0, sizeof(want));
    want.format = V9X_GA102_D3D_TEX_A8R8G8B8;
    want.address = 0x04200000ul;
    want.pitch = 256ul;
    want.width = 64ul;
    want.height = 32ul;
    want.levels = 1ul;
    CHECK(v9x_ga102_d3d_header(words, &want));
    CHECK(memcmp(words, headers, sizeof(words)) == 0);
    memset(&sampler, 0, sizeof(sampler));
    sampler.mag_linear = 1ul;
    sampler.min_linear = 1ul;
    sampler.levels = 1ul;
    v9x_ga102_d3d_sampler_words(words, &sampler);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0);

    /* Each axis its own address where the draw states one. */
    draw.texture.address_u = V9X_R3D_ADDRESS_CLAMP;
    draw.texture.address_v = V9X_R3D_ADDRESS_WRAP;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    sampler.wrap_u = V9X_GA102_D3D_CLAMP;
    v9x_ga102_d3d_sampler_words(words, &sampler);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0);
    draw.texture.address_u = 0ul;
    draw.texture.address_v = V9X_R3D_ADDRESS_MIRROR;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    sampler.wrap_u = V9X_GA102_D3D_WRAP;
    sampler.wrap_v = V9X_GA102_D3D_MIRROR;
    v9x_ga102_d3d_sampler_words(words, &sampler);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0);
    draw.texture.address_v = V9X_R3D_ADDRESS_MIRRORONCE;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    sampler.wrap_v = V9X_GA102_D3D_MIRROR_ONCE;
    v9x_ga102_d3d_sampler_words(words, &sampler);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0);
    /* The border's colour, a D3DCOLOR, as red, green, blue, alpha. */
    draw.texture.address_v = V9X_R3D_ADDRESS_BORDER;
    draw.texture.border = 0x00ff3300ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    sampler.wrap_v = V9X_GA102_D3D_BORDER;
    sampler.border[0] = float_bits(1.0f);
    sampler.border[1] = float_bits(0.2f);
    v9x_ga102_d3d_sampler_words(words, &sampler);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0);
    sampler.border[0] = 0ul;
    sampler.border[1] = 0ul;
    draw.texture.border = 0ul;
    /* The bias and the ratio go as they come. */
    draw.texture.address_v = 0ul;
    draw.texture.lod_bias = float_bits(-0.5f);
    draw.texture.anisotropy = 4ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    sampler.wrap_v = V9X_GA102_D3D_WRAP;
    sampler.lod_bias = float_bits(-0.5f);
    sampler.anisotropy = 4ul;
    v9x_ga102_d3d_sampler_words(words, &sampler);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0);
    sampler.lod_bias = 0ul;
    sampler.anisotropy = 0ul;
    draw.texture.lod_bias = 0ul;
    draw.texture.anisotropy = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    v9x_ga102_d3d_sampler_words(words, &sampler);

    /* A mip filter without a copy reads level 0; with one, the copy. */
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0);
    texture[0].tiled_address = 0x09000000ul;
    texture[0].tiled_levels = 7ul;
    texture[0].tiled_block = 2ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    want.address = 0x09000000ul;
    want.pitch = 0ul;
    want.tiled = 1ul;
    want.block = 2ul;
    want.levels = 7ul;
    CHECK(v9x_ga102_d3d_header(words, &want));
    CHECK(memcmp(words, headers, sizeof(words)) == 0);
    sampler.mip = V9X_GA102_D3D_MIP_LINEAR;
    sampler.levels = 7ul;
    v9x_ga102_d3d_sampler_words(words, &sampler);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0);
    draw.texture.min_filter = V9X_R3D_FILTER_MIPNEAREST;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    sampler.min_linear = 0ul;
    sampler.mip = V9X_GA102_D3D_MIP_NEAREST;
    v9x_ga102_d3d_sampler_words(words, &sampler);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0);
    /* A plain filter reads the copy too, its top level alone: the linear
     * one may be system memory, over the bus a texel at a time. */
    draw.texture.min_filter = V9X_R3D_FILTER_NEAREST;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && headers[1] == 0x09000000ul);
    sampler.mip = V9X_GA102_D3D_MIP_NONE;
    v9x_ga102_d3d_sampler_words(words, &sampler);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0 && samplers[2] == 0ul);
    /* A copy of one level is sampled as the linear texture was, whatever
     * the mip filter. */
    texture[0].tiled_levels = 1ul;
    want.levels = 1ul;
    draw.texture.min_filter = V9X_R3D_FILTER_MIPNEAREST;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(memcmp(words, samplers, sizeof(words)) == 0);
    CHECK(v9x_ga102_d3d_header(words, &want));
    CHECK(memcmp(words, headers, sizeof(words)) == 0);

    /* DXT comes from its copy or not at all. */
    texture[0].format = V9X_GA102_D3D_TEX_DXT1;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && headers[1] == 0x09000000ul);
    texture[0].tiled_address = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
}

static void test_texture_refusals(void)
{
    base();
    bind(&draw.texture);
    texture[0].format = V9X_GA102_D3D_TEX_NONE;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_FORMAT);
    base();
    bind(&draw.texture);
    texture[0].pitch = 192ul + 64ul + 32ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
    texture[0].pitch = 128ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
    texture[0].pitch = 256ul;
    texture[0].address += 128ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
    texture[0].address -= 128ul;
    texture[0].height = 4097ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
    texture[0].height = 32ul;
    draw.texture.op = V9X_R3D_TEXOP_DECALMASK;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_OP);
    draw.texture.op = V9X_R3D_TEXOP_DECAL;
    draw.texture.address = V9X_R3D_ADDRESS_MIRRORONCE + 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_ADDRESS);
    draw.texture.address = V9X_R3D_ADDRESS_CLAMP;
    draw.texture.wrap_v = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_ADDRESS);
    draw.texture.wrap_v = 0ul;
    draw.texture.mag_filter = V9X_R3D_FILTER_MIPLINEAR;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_FILTER);
    draw.texture.mag_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture.min_filter = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_FILTER);
}

/* A decal whose alpha is the vertex's: Max Payne's shade over its comic
 * strips, whose texture has none, was opaque and hid them. */
static void test_decal_alpha(void)
{
    base();
    bind(&draw.texture);
    draw.texture.op = V9X_R3D_TEXOP_DECAL;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.combine.color[0] == V9X_GA102_D3D_COLOR_REPLACE &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_REPLACE);
    draw.texture.alpha_diffuse = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.combine.color[0] == V9X_GA102_D3D_COLOR_REPLACE &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_FRAGMENT);
}

/* A decal stage: the vertex's colour with the texel's alpha. */
static void test_decal_input(void)
{
    base();
    bind(&draw.texture);
    draw.texture.color_op = V9X_R3D_COLOROP_INPUT;
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.color[0] == V9X_GA102_D3D_COLOR_INPUT &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_REPLACE);
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_MODULATE);
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_OP);
}

/* A shader's stage: the same entries a fixed-function unit gets, and the
 * signed formats, which only a shader reads. */
static void test_stage(void)
{
    v9x_u32 header[V9X_GA102_TABLE_WORDS];
    v9x_u32 words[V9X_GA102_TABLE_WORDS];

    base();
    bind(&draw.texture);
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    /* sRGB: the 8-bit formats alone, whatever the sampler says. */
    {
        static const struct {
            v9x_u32 format;
            v9x_u32 bit;
        } formats[] = {
            { V9X_GA102_D3D_TEX_A8R8G8B8, 0x00400000ul },
            { V9X_GA102_D3D_TEX_X8R8G8B8, 0x00400000ul },
            { V9X_GA102_D3D_TEX_R5G6B5, 0ul },
            { V9X_GA102_D3D_TEX_Q8W8V8U8, 0ul }
        };
        V9X_D3D_GA102_TEXTURE one = texture[0];
        V9X_R3D_TEXTURE unit = draw.texture;
        v9x_u32 table[8];
        v9x_u32 words[8];
        v9x_u32 n;

        one.tiled_address = 0ul;
        one.width = 64ul;
        one.height = 32ul;
        one.pitch = 256ul;
        one.address = 0x04200000ul;
        one.cube = 0ul;
        one.depth = 0ul;
        for (n = 0ul; n < 8ul; ++n) {
            one.format = formats[n / 2ul].format;
            unit.srgb = n & 1ul;
            CHECK(v9x_d3d_ga102_map_texture(&unit, &one, table, words) ==
                  V9X_D3D_GA102_REFUSE_NONE);
            CHECK((table[4] & 0x00400000ul) ==
                  (unit.srgb != 0ul ? formats[n / 2ul].bit : 0ul));
        }
    }
    CHECK(v9x_d3d_ga102_map_texture(&draw.texture, &texture[0], header,
                                    words) == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(memcmp(header, headers, sizeof(header)) == 0 &&
          memcmp(words, samplers, sizeof(words)) == 0);

    texture[0].format = V9X_GA102_D3D_TEX_Q8W8V8U8;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_FORMAT);
    CHECK(v9x_d3d_ga102_map_texture(&draw.texture, &texture[0], header,
                                    words) == V9X_D3D_GA102_REFUSE_NONE);
    /* Four bytes a texel: 64 of them do not fit half the pitch. */
    texture[0].pitch = 128ul;
    CHECK(v9x_d3d_ga102_map_texture(&draw.texture, &texture[0], header,
                                    words) ==
          V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
    texture[0].format = V9X_GA102_D3D_TEX_V8U8;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_FORMAT);
    CHECK(v9x_d3d_ga102_map_texture(&draw.texture, &texture[0], header,
                                    words) == V9X_D3D_GA102_REFUSE_NONE);
}

/* The float textures: rows long enough for 2 to 16 bytes a texel, and the
 * alpha of the two that have one under MODULATE. */
static void test_float_texture(void)
{
    static const v9x_u32 bytes[6] = { 2ul, 4ul, 8ul, 4ul, 8ul, 16ul };
    v9x_u32 index;

    for (index = 0ul; index < 6ul; ++index) {
        base();
        bind(&draw.texture);
        draw.alpha_test_enable = 1ul;
        texture[0].format = V9X_GA102_D3D_TEX_R16F + index;
        texture[0].pitch = 64ul * bytes[index];
        CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
        CHECK(state.combine.alpha[0] ==
              (bytes[index] == 16ul || index == 2ul ?
                   V9X_GA102_D3D_ALPHA_REPLACE :
                   V9X_GA102_D3D_ALPHA_MODULATE));
        texture[0].width = 65ul;
        CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
    }
}

/* A cube: from its tiled copy whatever the filter, edges held, and only
 * under a shader. */
static void test_cube(void)
{
    v9x_u32 header[V9X_GA102_TABLE_WORDS];
    v9x_u32 words[V9X_GA102_TABLE_WORDS];

    base();
    bind(&draw.texture);
    texture[0].height = 64ul;
    texture[0].cube = 1ul;
    /* No room in the pool, so no copy: nothing to sample. */
    CHECK(v9x_d3d_ga102_map_texture(&draw.texture, &texture[0], header,
                                    words) ==
          V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
    texture[0].tiled_address = 0x09000000ul;
    texture[0].tiled_levels = 7ul;
    texture[0].tiled_block = 3ul;
    CHECK(v9x_d3d_ga102_map_texture(&draw.texture, &texture[0], header,
                                    words) == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(header[1] == 0x09000000ul && header[4] == 0xe180003ful);
    /* Bound as WRAP; clamped on all three axes. */
    CHECK((words[0] & 0x1fful) == 0x092ul);
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
}

/* A volume: as a cube, from its tiled copy, for a shader; its axes keep
 * their addresses. */
static void test_volume(void)
{
    v9x_u32 header[V9X_GA102_TABLE_WORDS];
    v9x_u32 words[V9X_GA102_TABLE_WORDS];

    base();
    bind(&draw.texture);
    texture[0].depth = 8ul;
    CHECK(v9x_d3d_ga102_map_texture(&draw.texture, &texture[0], header,
                                    words) ==
          V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
    texture[0].tiled_address = 0x09000000ul;
    texture[0].tiled_levels = 1ul;
    CHECK(v9x_d3d_ga102_map_texture(&draw.texture, &texture[0], header,
                                    words) == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(header[4] == 0xe100003ful && header[5] == 0x8007001ful);
    CHECK((words[0] & 0x1fful) == 0ul);
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE);
}

static void test_combine(void)
{
    base();
    bind(&draw.texture);
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.combine.units == 1ul &&
          state.combine.color[0] == V9X_GA102_D3D_COLOR_MODULATE &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_MODULATE);
    /* The texel's alpha alone, where something reads it. */
    draw.blend_enable = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_REPLACE);
    draw.texture.alpha_diffuse = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_MODULATE);
    draw.texture.alpha_diffuse = 0ul;
    draw.texture.op = V9X_R3D_TEXOP_MODULATEALPHA;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_MODULATE);
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    texture[0].format = V9X_GA102_D3D_TEX_X8R8G8B8;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_MODULATE);
    draw.texture.op = V9X_R3D_TEXOP_COPY;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.color[0] == V9X_GA102_D3D_COLOR_REPLACE &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_REPLACE);
    /* Direct3D 5's two that keep the vertex's alpha. */
    draw.texture.op = V9X_R3D_TEXOP_DECALALPHA;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.color[0] == V9X_GA102_D3D_COLOR_DECAL &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_FRAGMENT);
    draw.texture.op = V9X_R3D_TEXOP_ADD;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.color[0] == V9X_GA102_D3D_COLOR_ADD &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_FRAGMENT);
    /* A doubled stage 0 is stated beside its DX5 blend, whose alpha it
     * keeps: Hitman 2 lights most of what it draws so. */
    draw.texture.color_op = V9X_R3D_COLOROP_MODULATE2X;
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    texture[0].format = V9X_GA102_D3D_TEX_A8R8G8B8;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.color[0] == V9X_GA102_D3D_COLOR_MODULATE2X &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_REPLACE);
    draw.texture.op = V9X_R3D_TEXOP_MODULATEALPHA;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.color[0] == V9X_GA102_D3D_COLOR_MODULATE2X &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_MODULATE);

    /* Two units, each its own combine and tables. */
    base();
    bind(&draw.texture);
    bind(&draw.texture1);
    draw.texcoords1 = (const float *)&object;
    draw.texture.color_op = V9X_R3D_ABI_COLOROP_DECALALPHA;
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    draw.texture1.color_op = V9X_R3D_COLOROP_ADD;
    draw.texture1.alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.combine.units == 2ul &&
          state.combine.color[0] == V9X_GA102_D3D_COLOR_DECAL &&
          state.combine.alpha[0] == V9X_GA102_D3D_ALPHA_FRAGMENT &&
          state.combine.color[1] == V9X_GA102_D3D_COLOR_ADD &&
          state.combine.alpha[1] == V9X_GA102_D3D_ALPHA_MODULATE);
    CHECK(headers[1] == 0x04200000ul &&
          headers[V9X_GA102_TABLE_WORDS + 1ul] == 0x04300000ul);
    draw.texture1.color_op = V9X_R3D_COLOROP_MODULATE2X;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.color[1] == V9X_GA102_D3D_COLOR_MODULATE2X);
    draw.texture1.color_op = V9X_R3D_COLOROP_INPUT;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_OP);
    draw.texture1.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    draw.texture1.alpha_op = 3ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_TEXTURE_OP);

    /* Fog and specular, with the fog colour as floats. */
    base();
    draw.fog_enable = 1ul;
    draw.fog_color = 0x00ff3300ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.combine.fog == 1ul && state.combine.specular == 0ul &&
          state.fog[0] == float_bits(1.0f) &&
          state.fog[1] == float_bits(0.2f) && state.fog[2] == 0ul);
    draw.specular_enable = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE &&
          state.combine.specular == 1ul);
}

static void test_key(void)
{
    base();
    bind(&draw.texture);
    texture[0].has_key = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.combine.key == 0ul);
    draw.color_key_enable = 1ul;
    texture[0].key = 0xaaff0033ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.combine.key == 1ul);
    CHECK(state.key[0] == float_bits(1.0f) && state.key[1] == 0ul &&
          state.key[2] == float_bits(0.2f) &&
          state.key[3] == float_bits((float)(1.0 / 510.0)));
    texture[0].format = V9X_GA102_D3D_TEX_R5G6B5;
    texture[0].key = 0xf81ful;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.key[0] == float_bits(1.0f) && state.key[1] == 0ul &&
          state.key[2] == float_bits(1.0f) &&
          state.key[3] == float_bits((float)(1.0 / 126.0)));
    texture[0].format = V9X_GA102_D3D_TEX_A1R5G5B5;
    texture[0].key = 0x83e0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.key[0] == 0ul && state.key[1] == float_bits(1.0f) &&
          state.key[2] == 0ul);
    texture[0].format = V9X_GA102_D3D_TEX_A4R4G4B4;
    texture[0].key = 0xf30ful;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    CHECK(state.key[0] == float_bits(0.2f) && state.key[1] == 0ul &&
          state.key[2] == float_bits(1.0f) &&
          state.key[3] == float_bits((float)(1.0 / 30.0)));
    texture[0].has_key = 0ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE && state.combine.key == 0ul);

    texture[0].has_key = 1ul;
    texture[0].format = V9X_GA102_D3D_TEX_DXT1;
    texture[0].tiled_address = 0x09000000ul;
    texture[0].tiled_levels = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_COLOR_KEY);

    base();
    bind(&draw.texture);
    bind(&draw.texture1);
    draw.texcoords1 = (const float *)&object;
    draw.texture.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    draw.texture1.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    draw.color_key_enable = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_NONE);
    texture[1].has_key = 1ul;
    CHECK(map() == V9X_D3D_GA102_REFUSE_COLOR_KEY);
}

/* Tarzan's menu tile: 64x64 texels from half a texel in, 64x128 pixels, one
 * 1/w for every corner. Its last row lands on a texel border, and the texel
 * past it is another tile's. */
static void test_screen_triangle(void)
{
    static const float corner[3][2] = {
        { 1.0f, 1.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f } };
    V9X_R3D_VERTEX in[3];
    V9X_R3D_VERTEX out[3];
    v9x_u32 k;
    double last;

    memset(in, 0, sizeof(in));
    for (k = 0ul; k < 3ul; ++k) {
        in[k].sx = 384.0f + corner[k][0] * 64.0f;
        in[k].sy = corner[k][1] * 128.0f;
        in[k].sz = 0.5f;
        in[k].rhw = 0.99176025f;
        in[k].tu = (64.5f + corner[k][0] * 64.0f) / 256.0f;
        in[k].tv = (0.5f + corner[k][1] * 64.0f) / 256.0f;
    }
    v9x_d3d_ga102_screen_triangle(out, in, 256ul, 256ul);
    for (k = 0ul; k < 3ul; ++k) {
        CHECK(out[k].rhw == 1.0f);
        CHECK(out[k].sx == in[k].sx && out[k].sy == in[k].sy &&
              out[k].sz == in[k].sz);
        CHECK(out[k].tu == in[k].tu - 1.0f / 32768.0f);
    }
    /* Row 127, exactly 64.0 before. */
    last = 256.0 * (out[1].tv + (out[0].tv - out[1].tv) * 127.0 / 128.0);
    CHECK(last < 64.0 && last > 63.9);

    /* Filtered, or untextured: 1/w only. */
    v9x_d3d_ga102_screen_triangle(out, in, 0ul, 0ul);
    CHECK(out[0].rhw == 1.0f && out[0].tu == in[0].tu &&
          out[0].tv == in[0].tv);

    /* One corner off a centre leaves that axis alone, not the other. */
    in[2].tv = 64.0f / 256.0f;
    v9x_d3d_ga102_screen_triangle(out, in, 256ul, 256ul);
    CHECK(out[0].tv == in[0].tv && out[2].tv == in[2].tv);
    CHECK(out[0].tu != in[0].tu);

    /* A 1:1 picture's corners are on texel edges: its ties stay up. */
    for (k = 0ul; k < 3ul; ++k) {
        in[k].tu = corner[k][0];
        in[k].tv = corner[k][1];
    }
    v9x_d3d_ga102_screen_triangle(out, in, 256ul, 256ul);
    for (k = 0ul; k < 3ul; ++k) {
        CHECK(out[k].rhw == 1.0f && out[k].tu == in[k].tu &&
              out[k].tv == in[k].tv);
    }

    /* A triangle in perspective is left as it came. */
    for (k = 0ul; k < 3ul; ++k) {
        in[k].tu = 0.5f / 256.0f;
        in[k].tv = 0.5f / 256.0f;
    }
    in[1].rhw = 0.5f;
    v9x_d3d_ga102_screen_triangle(out, in, 256ul, 256ul);
    CHECK(memcmp(out, in, sizeof(in)) == 0);

    /* Coordinates too large to have a half are not touched. */
    in[1].rhw = in[0].rhw;
    in[0].tu = 1.0e30f;
    in[1].tu = -1.0e30f;
    v9x_d3d_ga102_screen_triangle(out, in, 256ul, 256ul);
    CHECK(out[0].tu == in[0].tu && out[1].tu == in[1].tu);
}

unsigned int v9x_run_d3d_ga102_map_tests(void)
{
    failures = 0u;
    test_target();
    test_float_target();
    test_explicit();
    test_depth();
    test_stencil();
    test_fill_parts();
    test_clear_pixel();
    test_blend();
    test_blend9();
    test_depth_bias();
    test_alpha();
    test_texture();
    test_texture_refusals();
    test_decal_alpha();
    test_decal_input();
    test_stage();
    test_float_texture();
    test_cube();
    test_volume();
    test_combine();
    test_key();
    test_screen_triangle();
    return failures;
}
