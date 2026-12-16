/*
 * The neutral draw to SVGA3D states (src\display32\d3d\d3d_svga_map.c):
 * the values the host is given for each Direct3D state, and what is
 * refused.
 */
#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_svga_map.h"
#include "velocity9x/r3d_abi.h"

static unsigned int failures;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("d3d_svga_map: %s:%d: %s\n", __FILE__, __LINE__, \
                   #condition); \
            ++failures; \
        } \
    } while (0)

#define ABSENT 0xfffffffful

static int surface_object;
static V9X_D3D_SVGA_STATE state;

static void base_draw(V9X_R3D_DRAW *draw)
{
    memset(draw, 0, sizeof(*draw));
    draw->target.pitch = 1280ul;
    draw->target.width = 640ul;
    draw->target.height = 480ul;
    draw->target.format = V9X_R3D_FORMAT_RGB565;
    draw->target.object = &surface_object;
    draw->shade_mode = V9X_R3D_SHADE_GOURAUD;
    draw->texture.min_filter = V9X_R3D_FILTER_NEAREST;
    draw->texture.mag_filter = V9X_R3D_FILTER_LINEAR;
    draw->texture.op = V9X_R3D_TEXOP_MODULATE;
    draw->texture.address = V9X_R3D_ADDRESS_WRAP;
}

static v9x_u32 find(const v9x_u32 *pairs, v9x_u32 count, v9x_u32 name)
{
    v9x_u32 index;
    v9x_u32 value = ABSENT;
    unsigned int times = 0u;

    for (index = 0ul; index < count; ++index) {
        if (pairs[index * 2ul] == name) {
            value = pairs[index * 2ul + 1ul];
            ++times;
        }
    }
    /* A state stated twice would cost a command and hide a mistake. */
    CHECK(times <= 1u);
    return value;
}

static v9x_u32 render(v9x_u32 name)
{
    return find(state.render, state.render_count, name);
}

static v9x_u32 stage(v9x_u32 name)
{
    return find(state.texture[0], state.texture_count[0], name);
}

static v9x_u32 stage1(v9x_u32 name)
{
    return find(state.texture[1], state.texture_count[1], name);
}

static void test_plain(void)
{
    V9X_R3D_DRAW draw;

    base_draw(&draw);
    CHECK(v9x_d3d_svga_map_draw(&draw, 0, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(state.textured == 0ul && state.uses_depth == 0ul &&
          state.keyed == 0ul && state.overflow == 0ul);
    CHECK(render(V9X_SVGA3D_RS_ZENABLE) == 0ul);
    CHECK(render(V9X_SVGA3D_RS_BLENDENABLE) == 0ul);
    CHECK(render(V9X_SVGA3D_RS_ALPHATESTENABLE) == 0ul);
    CHECK(render(V9X_SVGA3D_RS_FOGENABLE) == 0ul);
    CHECK(render(V9X_SVGA3D_RS_STENCILENABLE) == 0ul);
    CHECK(render(V9X_SVGA3D_RS_SCISSORTESTENABLE) == 0ul);
    CHECK(render(V9X_SVGA3D_RS_COLORWRITEENABLE) == 7ul);
    CHECK(render(V9X_SVGA3D_RS_SHADEMODE) == 2ul);
    CHECK(stage(V9X_SVGA3D_TS_COLOROP) == V9X_SVGA3D_TC_SELECTARG2);
    CHECK(stage1(V9X_SVGA3D_TS_COLOROP) == V9X_SVGA3D_TC_DISABLE);

    draw.target.format = 3ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, 0, &state) ==
          V9X_D3D_SVGA_REFUSE_TARGET);
    base_draw(&draw);
    draw.shade_mode = 3ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, 0, &state) ==
          V9X_D3D_SVGA_REFUSE_SHADE);
    base_draw(&draw);
    draw.texture.level_count = 1ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, 0, &state) ==
          V9X_D3D_SVGA_REFUSE_EXPLICIT);
}

static void test_everything_on(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_SVGA_TEXTURE texture = { 0 };

    base_draw(&draw);
    texture.known = 1;
    texture.has_alpha = 1;
    texture.has_key = 0;
    texture.levels = 1ul;
    draw.texture.object = &surface_object;
    draw.depth.object = &surface_object;
    draw.depth.pitch = 1280ul;
    draw.depth_enable = 1ul;
    draw.depth_write = 1ul;
    draw.depth_func = V9X_R3D_CMP_LESSEQUAL;
    draw.stencil.enable = 1ul;
    draw.stencil.func = V9X_R3D_CMP_EQUAL;
    draw.stencil.ref = 3ul;
    draw.stencil.mask = 0xfful;
    draw.stencil.write_mask = 0x0ful;
    draw.stencil.fail = V9X_R3D_STENCILOP_KEEP;
    draw.stencil.zfail = V9X_R3D_STENCILOP_INCR;
    draw.stencil.pass = V9X_R3D_STENCILOP_DECR;
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATEREQUAL;
    draw.alpha_ref = 255ul;
    draw.fog_enable = 1ul;
    draw.fog_color = 0x00112233ul;
    draw.specular_enable = 1ul;
    draw.explicit_state = 1ul;
    draw.scissor_left = 10ul;
    draw.scissor_top = 20ul;
    draw.scissor_right = 110ul;
    draw.scissor_bottom = 70ul;
    draw.write_mask = 2ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    /* The longest list there is fits. */
    CHECK(state.overflow == 0ul);
    CHECK(state.textured == 1ul && state.uses_depth == 1ul);
    CHECK(render(V9X_SVGA3D_RS_ZENABLE) == 1ul &&
          render(V9X_SVGA3D_RS_ZWRITEENABLE) == 1ul &&
          render(V9X_SVGA3D_RS_ZFUNC) == 4ul);
    CHECK(render(V9X_SVGA3D_RS_STENCILFUNC) == 3ul &&
          render(V9X_SVGA3D_RS_STENCILZFAIL) == 7ul &&
          render(V9X_SVGA3D_RS_STENCILPASS) == 8ul &&
          render(V9X_SVGA3D_RS_STENCILWRITEMASK) == 15ul);
    CHECK(render(V9X_SVGA3D_RS_SRCBLEND) == 5ul &&
          render(V9X_SVGA3D_RS_DSTBLEND) == 6ul &&
          render(V9X_SVGA3D_RS_BLENDEQUATION) == 1ul);
    /* 255 is 1.0. */
    CHECK(render(V9X_SVGA3D_RS_ALPHAFUNC) == 7ul &&
          render(V9X_SVGA3D_RS_ALPHAREF) == 0x3f800000ul);
    CHECK(render(V9X_SVGA3D_RS_FOGCOLOR) == 0x00112233ul);
    CHECK(render(V9X_SVGA3D_RS_COLORWRITEENABLE) == 2ul);
    CHECK(state.scissor_enable == 1ul && state.scissor.x == 10ul &&
          state.scissor.width == 100ul && state.scissor.height == 50ul);
    CHECK(stage(V9X_SVGA3D_TS_MINFILTER) == V9X_SVGA3D_TEX_FILTER_NEAREST &&
          stage(V9X_SVGA3D_TS_MAGFILTER) == V9X_SVGA3D_TEX_FILTER_LINEAR &&
          stage(V9X_SVGA3D_TS_MIPFILTER) == V9X_SVGA3D_TEX_FILTER_NONE);

    draw.scissor_right = 641ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_EXPLICIT);
    draw.scissor_right = 110ul;
    draw.depth_func = 0ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_DEPTH);
    draw.depth_func = V9X_R3D_CMP_LESS;
    draw.stencil.two_sided = 1ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_STENCIL);
    /* DirectX 9's: the other side's own operations, the bias, BOTH* as a
     * source, the constant factor under SVGA3D's number, anisotropy. */
    draw.stencil.ccw_func = V9X_R3D_CMP_ALWAYS;
    draw.stencil.ccw_fail = V9X_R3D_STENCILOP_KEEP;
    draw.stencil.ccw_zfail = V9X_R3D_STENCILOP_DECR;
    draw.stencil.ccw_pass = V9X_R3D_STENCILOP_INVERT;
    draw.depth_bias = 0x38d1b717ul;
    draw.slope_bias = 0x3f800000ul;
    draw.src_blend = V9X_R3D_BLEND_BOTHSRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_ONE;
    draw.texture.anisotropy = 8ul;
    draw.texture.lod_bias = 0xbf000000ul;
    draw.texture.address_v = V9X_R3D_ADDRESS_MIRRORONCE;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(state.overflow == 0ul);
    CHECK(render(V9X_SVGA3D_RS_STENCILENABLE2SIDED) == 1ul &&
          render(V9X_SVGA3D_RS_CCWSTENCILFUNC) == 8ul &&
          render(V9X_SVGA3D_RS_CCWSTENCILZFAIL) == 8ul &&
          render(V9X_SVGA3D_RS_CCWSTENCILPASS) == 6ul);
    CHECK(render(V9X_SVGA3D_RS_DEPTHBIAS) == 0x38d1b717ul &&
          render(V9X_SVGA3D_RS_SLOPESCALEDEPTHBIAS) == 0x3f800000ul);
    CHECK(render(V9X_SVGA3D_RS_SRCBLEND) == 5ul &&
          render(V9X_SVGA3D_RS_DSTBLEND) == 6ul);
    CHECK(stage(V9X_SVGA3D_TS_MINFILTER) == 3ul &&
          stage(V9X_SVGA3D_TS_ANISOTROPY) == 8ul &&
          stage(V9X_SVGA3D_TS_LOD_BIAS) == 0xbf000000ul &&
          stage(V9X_SVGA3D_TS_ADDRESSV) == 5ul);
    draw.src_blend = V9X_R3D_BLEND_BLENDFACTOR;
    draw.dst_blend = V9X_R3D_BLEND_INVBLENDFACTOR;
    draw.blend_factor = 0x11223344ul;
    draw.texture.color_op = V9X_R3D_COLOROP_INPUT;
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(render(V9X_SVGA3D_RS_SRCBLEND) == 12ul &&
          render(V9X_SVGA3D_RS_DSTBLEND) == 13ul &&
          render(V9X_SVGA3D_RS_BLENDCOLOR) == 0x11223344ul);
    CHECK(stage(V9X_SVGA3D_TS_COLOROP) == V9X_SVGA3D_TC_SELECTARG2 &&
          stage(V9X_SVGA3D_TS_ALPHAOP) == V9X_SVGA3D_TC_MODULATE);
    draw.texture.color_op = 0ul;
    draw.texture.alpha_op = 0ul;
    draw.stencil.two_sided = 0ul;
    /* As a destination it has no meaning. */
    draw.dst_blend = V9X_R3D_BLEND_BOTHSRCALPHA;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_BLEND);
    draw.src_blend = V9X_R3D_BLEND_ONE;
    draw.dst_blend = V9X_R3D_BLEND_ONE;
    texture.known = 0;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_FORMAT);

    /* Z asked for with no surface bound is off. */
    base_draw(&draw);
    draw.depth_enable = 1ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, 0, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(render(V9X_SVGA3D_RS_ZENABLE) == 0ul && state.uses_depth == 0ul);
}

static void test_blends_and_key(void)
{
    static const struct {
        v9x_u32 op;
        int has_alpha;
        v9x_u32 colour;
        v9x_u32 alpha;
    } rows[] = {
        { V9X_R3D_TEXOP_DECAL, 1, 2ul, 2ul },
        { V9X_R3D_TEXOP_COPY, 0, 2ul, 2ul },
        { V9X_R3D_TEXOP_MODULATE, 1, 4ul, 2ul },
        { V9X_R3D_TEXOP_MODULATE, 0, 4ul, 3ul },
        { V9X_R3D_TEXOP_MODULATEALPHA, 0, 4ul, 4ul },
        { V9X_R3D_TEXOP_DECALALPHA, 1, 8ul, 3ul },
        /* No alpha is an alpha of one: the texel whole. */
        { V9X_R3D_TEXOP_DECALALPHA, 0, 2ul, 3ul },
        { V9X_R3D_TEXOP_ADD, 1, 5ul, 3ul }
    };
    V9X_R3D_DRAW draw;
    V9X_D3D_SVGA_TEXTURE texture = { 0 };
    unsigned int index;

    base_draw(&draw);
    draw.texture.object = &surface_object;
    texture.known = 1;
    texture.has_key = 0;
    texture.levels = 1ul;
    for (index = 0u; index < sizeof(rows) / sizeof(rows[0]); ++index) {
        draw.texture.op = rows[index].op;
        texture.has_alpha = rows[index].has_alpha;
        CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
              V9X_D3D_SVGA_REFUSE_NONE);
        CHECK(stage(V9X_SVGA3D_TS_COLOROP) == rows[index].colour);
        CHECK(stage(V9X_SVGA3D_TS_ALPHAOP) == rows[index].alpha);
        CHECK(stage(V9X_SVGA3D_TS_ALPHAARG1) ==
              (rows[index].has_alpha ? V9X_SVGA3D_TA_TEXTURE
                                     : V9X_SVGA3D_TA_TFACTOR));
    }
    /* Destination alpha is one where the target has none, its own where it
     * has. */
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_DESTALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVDESTALPHA;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(render(V9X_SVGA3D_RS_SRCBLEND) == 2ul &&
          render(V9X_SVGA3D_RS_DSTBLEND) == 1ul);
    draw.target_alpha = 1ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(render(V9X_SVGA3D_RS_SRCBLEND) == 7ul &&
          render(V9X_SVGA3D_RS_DSTBLEND) == 8ul &&
          render(V9X_SVGA3D_RS_COLORWRITEENABLE) == 15ul);
    draw.target_alpha = 0ul;
    draw.blend_enable = 0ul;
    draw.texture.op = V9X_R3D_TEXOP_DECALMASK;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_OP);
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    draw.texture.address = 0ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_ADDRESS);
    draw.texture.address = V9X_R3D_ADDRESS_CLAMP;

    /* A key enabled without one on the surface is nothing. */
    draw.color_key_enable = 1ul;
    texture.has_alpha = 0;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(state.keyed == 0ul && render(V9X_SVGA3D_RS_ALPHATESTENABLE) == 0ul);
    /* With one: alpha above 0, the texel's own. */
    texture.has_key = 1;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(state.keyed == 1ul && render(V9X_SVGA3D_RS_ALPHATESTENABLE) == 1ul &&
          render(V9X_SVGA3D_RS_ALPHAFUNC) == 5ul &&
          render(V9X_SVGA3D_RS_ALPHAREF) == 0ul);
    CHECK(stage(V9X_SVGA3D_TS_ALPHAOP) == V9X_SVGA3D_TC_SELECTARG1);
    /* Blended, the vertex's alpha counts too. */
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(stage(V9X_SVGA3D_TS_ALPHAOP) == V9X_SVGA3D_TC_MODULATE);
    /* The application's test kept where it discards 0, refused where it
     * would draw the key. */
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATER;
    draw.alpha_ref = 128ul;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(render(V9X_SVGA3D_RS_ALPHAREF) != 0ul);
    draw.alpha_func = V9X_R3D_CMP_LESS;
    CHECK(v9x_d3d_svga_map_draw(&draw, &texture, &state) ==
          V9X_D3D_SVGA_REFUSE_KEY);
}

static void test_mips_and_two_units(void)
{
    /* MIPNEAREST, MIPLINEAR, LINEARMIPNEAREST, LINEARMIPLINEAR: the filter
     * within a level, then between levels (1 nearest, 2 linear). */
    static const v9x_u32 filters[4][3] = {
        { V9X_R3D_FILTER_MIPNEAREST, 1ul, 1ul },
        { V9X_R3D_FILTER_MIPLINEAR, 2ul, 1ul },
        { V9X_R3D_FILTER_LINEARMIPNEAREST, 1ul, 2ul },
        { V9X_R3D_FILTER_LINEARMIPLINEAR, 2ul, 2ul }
    };
    static const float pairs[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    V9X_R3D_DRAW draw;
    V9X_D3D_SVGA_TEXTURE texture[V9X_D3D_SVGA_UNITS] = { { 0 } };
    unsigned int index;

    base_draw(&draw);
    draw.texture.object = &surface_object;
    for (index = 0u; index < V9X_D3D_SVGA_UNITS; ++index) {
        texture[index].known = 1;
        texture[index].has_alpha = 0;
        texture[index].has_key = 0;
        texture[index].levels = 4ul;
    }
    for (index = 0u; index < 4u; ++index) {
        draw.texture.min_filter = filters[index][0];
        texture[0].levels = 4ul;
        CHECK(v9x_d3d_svga_map_draw(&draw, texture, &state) ==
              V9X_D3D_SVGA_REFUSE_NONE);
        CHECK(stage(V9X_SVGA3D_TS_MINFILTER) == filters[index][1] &&
              stage(V9X_SVGA3D_TS_MIPFILTER) == filters[index][2]);
        /* No chain, nothing between levels. */
        texture[0].levels = 1ul;
        CHECK(v9x_d3d_svga_map_draw(&draw, texture, &state) ==
              V9X_D3D_SVGA_REFUSE_NONE);
        CHECK(stage(V9X_SVGA3D_TS_MIPFILTER) == 0ul);
    }

    /* A lightmap: the texture times the vertex, then times unit 1. */
    draw.texture1 = draw.texture;
    draw.texture.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    draw.texture1.color_op = V9X_R3D_COLOROP_ADD;
    draw.texture1.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    CHECK(v9x_d3d_svga_map_draw(&draw, texture, &state) ==
          V9X_D3D_SVGA_REFUSE_EXPLICIT);
    draw.texcoords1 = pairs;
    texture[1].has_alpha = 1;
    CHECK(v9x_d3d_svga_map_draw(&draw, texture, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(state.textured == 2ul && state.overflow == 0ul);
    CHECK(stage(V9X_SVGA3D_TS_COLOROP) == V9X_SVGA3D_TC_MODULATE &&
          stage(V9X_SVGA3D_TS_ALPHAARG1) == V9X_SVGA3D_TA_TFACTOR);
    CHECK(stage1(V9X_SVGA3D_TS_COLOROP) == V9X_SVGA3D_TC_ADD &&
          stage1(V9X_SVGA3D_TS_ALPHAOP) == V9X_SVGA3D_TC_SELECTARG2 &&
          stage1(V9X_SVGA3D_TS_ALPHAARG1) == V9X_SVGA3D_TA_TEXTURE &&
          stage1(V9X_SVGA3D_TS_MIPFILTER) == 2ul);

    draw.texture1.color_op = V9X_R3D_ABI_COLOROP_BLEND;
    CHECK(v9x_d3d_svga_map_draw(&draw, texture, &state) ==
          V9X_D3D_SVGA_REFUSE_OP);
    draw.texture1.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    draw.color_key_enable = 1ul;
    texture[1].has_key = 1;
    CHECK(v9x_d3d_svga_map_draw(&draw, texture, &state) ==
          V9X_D3D_SVGA_REFUSE_KEY);
    texture[1].has_key = 0;
    texture[1].known = 0;
    CHECK(v9x_d3d_svga_map_draw(&draw, texture, &state) ==
          V9X_D3D_SVGA_REFUSE_FORMAT);
    texture[1].known = 1;
    draw.texture.object = 0;
    CHECK(v9x_d3d_svga_map_draw(&draw, texture, &state) ==
          V9X_D3D_SVGA_REFUSE_EXPLICIT);
}

static void test_texels(void)
{
    V9X_D3D_SVGA_LAYOUT layout;

    layout.bytes = 2ul;
    layout.red_mask = 0xf800ul;
    layout.green_mask = 0x07e0ul;
    layout.blue_mask = 0x001ful;
    layout.alpha_mask = 0ul;
    CHECK(v9x_d3d_svga_key_texel(&layout, 0xf81ful, 0xf81ful) ==
          0x00ff00fful);
    CHECK(v9x_d3d_svga_key_texel(&layout, 0xf81ful, 0xf83ful) ==
          0xffff04fful);
    /* The alpha bit is kept, and is not part of the key. */
    layout.red_mask = 0x7c00ul;
    layout.green_mask = 0x03e0ul;
    layout.alpha_mask = 0x8000ul;
    CHECK(v9x_d3d_svga_key_texel(&layout, 0x0000ul, 0x8000ul) == 0ul);
    CHECK(v9x_d3d_svga_key_texel(&layout, 0x0000ul, 0x7fffu) ==
          0x00fffffful);
    CHECK(v9x_d3d_svga_key_texel(&layout, 0x0000ul, 0xffffu) ==
          0xfffffffful);
    layout.red_mask = 0x0f00ul;
    layout.green_mask = 0x00f0ul;
    layout.blue_mask = 0x000ful;
    layout.alpha_mask = 0xf000ul;
    CHECK(v9x_d3d_svga_key_texel(&layout, 0x0000ul, 0xa123ul) ==
          0xaa112233ul);

    CHECK(v9x_d3d_svga_fill_colour(V9X_R3D_FORMAT_RGB565, 0xf81ful) ==
          0xffff00fful);
    CHECK(v9x_d3d_svga_fill_colour(V9X_R3D_FORMAT_RGB565, 0ul) ==
          0xff000000ul);
    CHECK(v9x_d3d_svga_fill_colour(V9X_R3D_FORMAT_XRGB1555, 0x7fffu) ==
          0xfffffffful);
    CHECK(v9x_d3d_svga_fill_colour(V9X_R3D_FORMAT_XRGB8888, 0x12345678ul) ==
          0x12345678ul);
}

static void test_shader_stages(void)
{
    V9X_R3D_DRAW draw;
    V9X_R3D_TEXTURE textures[V9X_D3D_SVGA_STAGES];
    V9X_D3D_SVGA_TEXTURE resolved[V9X_D3D_SVGA_STAGES];

    memset(textures, 0, sizeof(textures));
    memset(resolved, 0, sizeof(resolved));
    base_draw(&draw);
    textures[0].address = V9X_R3D_ADDRESS_WRAP;
    textures[0].address_v = V9X_R3D_ADDRESS_MIRRORONCE;
    textures[0].min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    textures[0].mag_filter = V9X_R3D_FILTER_LINEAR;
    textures[3] = textures[0];
    resolved[0].known = 1;
    resolved[0].levels = 5ul;
    resolved[3].known = 1;
    resolved[3].levels = 1ul;
    resolved[3].cube = 1;
    CHECK(v9x_d3d_svga_map_shader(&draw, textures, resolved, 9ul, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
    CHECK(state.overflow == 0ul && state.texture_count[2] == 0ul);
    CHECK(stage(V9X_SVGA3D_TS_ADDRESSU) == 1ul &&
          stage(V9X_SVGA3D_TS_ADDRESSV) == 5ul &&
          stage(V9X_SVGA3D_TS_ADDRESSW) == ABSENT);
    CHECK(stage(V9X_SVGA3D_TS_MIPFILTER) == V9X_SVGA3D_TEX_FILTER_LINEAR);
    /* A cube: clamped on all three axes, and no levels to filter between. */
    CHECK(find(state.texture[3], state.texture_count[3],
               V9X_SVGA3D_TS_ADDRESSU) == 3ul &&
          find(state.texture[3], state.texture_count[3],
               V9X_SVGA3D_TS_ADDRESSW) == 3ul &&
          find(state.texture[3], state.texture_count[3],
               V9X_SVGA3D_TS_MIPFILTER) == V9X_SVGA3D_TEX_FILTER_NONE);
    CHECK(render(V9X_SVGA3D_RS_WRAP0 + 3ul) == 0ul);

    resolved[3].known = 0;
    CHECK(v9x_d3d_svga_map_shader(&draw, textures, resolved, 9ul, &state) ==
          V9X_D3D_SVGA_REFUSE_FORMAT);
    /* A stage with no texture bound is not looked at. */
    CHECK(v9x_d3d_svga_map_shader(&draw, textures, resolved, 1ul, &state) ==
          V9X_D3D_SVGA_REFUSE_NONE);
}

unsigned int v9x_run_d3d_svga_map_tests(void)
{
    failures = 0u;
    test_shader_stages();
    test_plain();
    test_everything_on();
    test_blends_and_key();
    test_mips_and_two_units();
    test_texels();
    return failures;
}
