#include <stdio.h>
#include <string.h>

#include "ts_sim.h"
#include "velocity9x/eg_shader.h"
#include "velocity9x/ts_ps11.h"
#include "../../src/display32/d3d/d3d_eg_map.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define HEAP_GPU 0x00100000ul

static int surface_object;
static int depth_object;
static int texture_object;

/* A 640x480 RGB565 target at the start of the heap, Gouraud, no depth,
 * no blend, no texture. */
static void base_draw(V9X_R3D_DRAW *draw)
{
    memset(draw, 0, sizeof(*draw));
    draw->target.offset = 0ul;
    draw->target.pitch = 1280ul;
    draw->target.width = 640ul;
    draw->target.height = 480ul;
    draw->target.format = V9X_R3D_FORMAT_RGB565;
    draw->target.object = &surface_object;
    draw->depth_func = V9X_R3D_CMP_LESSEQUAL;
    draw->src_blend = V9X_R3D_BLEND_ONE;
    draw->dst_blend = V9X_R3D_BLEND_ZERO;
    draw->alpha_func = V9X_R3D_CMP_ALWAYS;
    draw->shade_mode = V9X_R3D_SHADE_GOURAUD;
}

/* A 64x32 ARGB8888 texture, pitch 64 texels, 256-aligned. */
static void base_texture(V9X_R3D_DRAW *draw, V9X_D3D_EG_TEXTURE *texture)
{
    draw->texture.object = &texture_object;
    draw->texture.min_filter = V9X_R3D_FILTER_LINEAR;
    draw->texture.mag_filter = V9X_R3D_FILTER_LINEAR;
    draw->texture.op = V9X_R3D_TEXOP_MODULATE;
    draw->texture.address = V9X_R3D_ADDRESS_WRAP;
    draw->texture.wrap_u = 0ul;
    draw->texture.wrap_v = 0ul;
    draw->color_key_enable = 0ul;
    texture->format = V9X_EG_COLOR_8_8_8_8;
    texture->has_alpha = 1ul;
    texture->width = 64ul;
    texture->height = 32ul;
    texture->pitch_texels = 64ul;
    texture->offset = 0x00200000ul;
    texture->levels = 1ul;
    texture->mip_offset = 0ul;
    texture->depth = 0ul;
    texture->has_key = 0ul;
    texture->snorm = 0ul;
    texture->cube = 0ul;
    texture->key = 0ul;
}

static v9x_u32 map(const V9X_R3D_DRAW *draw,
                   const V9X_D3D_EG_TEXTURE *texture, v9x_u32 depth_bytes,
                   struct v9x_eg_3d_state *state, v9x_u32 *vs, v9x_u32 *ps);

static void test_mip_chain(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_EG_TEXTURE texture;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;

    /* A chain of 6 levels: its count, level 1's address, and Direct3D's
     * mip filters as within-level filter and mip filter. */
    base_draw(&draw);
    base_texture(&draw, &texture);
    texture.width = 32ul;
    texture.height = 32ul;
    texture.levels = 6ul;
    texture.mip_offset = 0x00202000ul;
    draw.texture.min_filter = V9X_R3D_FILTER_MIPLINEAR;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.texture_levels == 6ul &&
          state.texture_mip_gpu == HEAP_GPU + 0x00202000ul &&
          state.mip_filter == V9X_EG_MIP_POINT);
    CHECK(state.sampler_word0 ==
          v9x_eg_3d_sampler(1ul, 1ul, V9X_EG_TEX_WRAP, V9X_EG_TEX_WRAP));
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && state.mip_filter == V9X_EG_MIP_LINEAR);
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPNEAREST;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && state.mip_filter == V9X_EG_MIP_LINEAR &&
          state.sampler_word0 ==
          v9x_eg_3d_sampler(1ul, 0ul, V9X_EG_TEX_WRAP, V9X_EG_TEX_WRAP));
    draw.texture.min_filter = V9X_R3D_FILTER_MIPNEAREST;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && state.mip_filter == V9X_EG_MIP_POINT);
    /* A plain filter reads level 0 only, whatever is attached. */
    draw.texture.min_filter = V9X_R3D_FILTER_LINEAR;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && state.mip_filter == V9X_EG_MIP_NONE);
    /* One level: no chain, whatever the filter. */
    texture.levels = 1ul;
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && state.texture_levels == 1ul &&
          state.mip_filter == V9X_EG_MIP_NONE);
}

static V9X_D3D_EG_LIT lit;

static v9x_u32 map(const V9X_R3D_DRAW *draw,
                   const V9X_D3D_EG_TEXTURE *texture, v9x_u32 depth_bytes,
                   struct v9x_eg_3d_state *state, v9x_u32 *vs, v9x_u32 *ps)
{
    return v9x_d3d_eg_map_draw(draw, texture, HEAP_GPU, depth_bytes, state,
                               vs, ps, &lit);
}

static void test_explicit(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;

    /* The render interface's draw: its scissor, and its write mask as the
     * channels not written (red off, green and blue on). */
    base_draw(&draw);
    draw.explicit_state = 1ul;
    draw.scissor_left = 10ul;
    draw.scissor_top = 20ul;
    draw.scissor_right = 300ul;
    draw.scissor_bottom = 400ul;
    draw.write_mask = V9X_D3D_EG_WRITE_GREEN | V9X_D3D_EG_WRITE_BLUE;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.scissor_left == 10ul && state.scissor_top == 20ul &&
          state.scissor_right == 300ul && state.scissor_bottom == 400ul);
    CHECK(state.masked_channels == V9X_EG_CHANNEL_RED);

    /* A scissor past the target, or an empty one, goes to the fallback
     * rather than be clamped. */
    draw.scissor_right = 641ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_EXPLICIT);
    draw.scissor_right = 10ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_EXPLICIT);

    /* Levels in CPU memory are not sampled here. */
    base_draw(&draw);
    draw.explicit_state = 1ul;
    draw.scissor_right = 640ul;
    draw.scissor_bottom = 480ul;
    draw.write_mask = V9X_D3D_EG_WRITE_RED | V9X_D3D_EG_WRITE_GREEN |
                      V9X_D3D_EG_WRITE_BLUE;
    draw.texture.levels = (void *)&draw;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_EXPLICIT);

    /* A Direct3D draw writes every channel over the whole target. */
    base_draw(&draw);
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.masked_channels == 0ul && state.scissor_right == 640ul);
}

static void test_lit(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_EG_TEXTURE texture;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;

    /* Untextured with fog: the lit VS, a lit PS of op NONE carrying the
     * fog colour, two interpolants. */
    base_draw(&draw);
    draw.fog_enable = 1ul;
    draw.fog_color = 0x00ff8000ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(vs == V9X_EG_SLOT_VS_LIT && ps == V9X_D3D_EG_PS_LIT);
    CHECK(lit.op == V9X_EG_D3D_OP_NONE && lit.fog == 1ul &&
          lit.specular == 0ul && lit.fog_color == 0x00ff8000ul);
    CHECK(state.vs_gprs == 4ul && state.ps_gprs == 3ul &&
          state.interpolants == 2ul);

    /* Textured MODULATE with specular: three interpolants. */
    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.specular_enable = 1ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(vs == V9X_EG_SLOT_VS_LIT_TEXTURED && ps == V9X_D3D_EG_PS_LIT);
    CHECK(lit.op == V9X_EG_D3D_OP_MODULATE && lit.specular == 1ul &&
          lit.fog == 0ul);
    CHECK(state.interpolants == 3ul && state.has_texture == 1ul);

    /* Neither: the slots as before. */
    draw.specular_enable = 0ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(vs == V9X_EG_SLOT_VS_TEXTURED &&
          ps == V9X_EG_SLOT_PS_FIRST + V9X_EG_D3D_OP_MODULATE &&
          state.interpolants == 2ul);

    /* DX5 MODULATE on a texture with alpha keeps the texel's alpha
     * (docs\issues\2026-11-17-oland-nature-tree-leaves-missing-most-
     * frames.md): the lit PS with MODULATE_RGB when the alpha test or a
     * blend reads the alpha. */
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATEREQUAL;
    draw.alpha_ref = 0x7ful;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(vs == V9X_EG_SLOT_VS_LIT_TEXTURED && ps == V9X_D3D_EG_PS_LIT &&
          lit.op == V9X_EG_D3D_OP_MODULATE_RGB &&
          state.interpolants == 3ul);
    draw.alpha_test_enable = 0ul;
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
              V9X_D3D_EG_REFUSE_NONE &&
          ps == V9X_D3D_EG_PS_LIT && lit.op == V9X_EG_D3D_OP_MODULATE_RGB);
    /* MODULATEALPHA, the core's diffuse-alpha stage and a texture
     * without alpha keep the modulate slot. */
    draw.texture.op = V9X_R3D_TEXOP_MODULATEALPHA;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
              V9X_D3D_EG_REFUSE_NONE &&
          ps == V9X_EG_SLOT_PS_FIRST + V9X_EG_D3D_OP_MODULATE);
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    draw.texture.alpha_diffuse = 1ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
              V9X_D3D_EG_REFUSE_NONE &&
          ps == V9X_EG_SLOT_PS_FIRST + V9X_EG_D3D_OP_MODULATE);
    draw.texture.alpha_diffuse = 0ul;
    texture.has_alpha = 0ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
              V9X_D3D_EG_REFUSE_NONE &&
          ps == V9X_EG_SLOT_PS_FIRST + V9X_EG_D3D_OP_MODULATE);

    /* A texture without alpha is sampled opaque; one with alpha is not. */
    CHECK(state.texture_opaque == 1ul);
    texture.has_alpha = 1ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
              V9X_D3D_EG_REFUSE_NONE &&
          state.texture_opaque == 0ul);

    /* A decal stage the core states as COLOROP_INPUT (limits->
     * color_input; V9XD9 TexAlpha9Decal): the vertex's colour, the
     * texel's alpha or their product, always the lit PS. The blend that
     * is on here must not make it MODULATE_RGB. */
    draw.texture.color_op = V9X_R3D_COLOROP_INPUT;
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(vs == V9X_EG_SLOT_VS_LIT_TEXTURED && ps == V9X_D3D_EG_PS_LIT &&
          lit.op == V9X_EG_D3D_OP_INPUT && state.has_texture == 1ul &&
          state.interpolants == 3ul);
    draw.blend_enable = 0ul;
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(ps == V9X_D3D_EG_PS_LIT &&
          lit.op == V9X_EG_D3D_OP_INPUT_MODULATE);
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_OP);
}

static void test_untextured(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_eg_3d_state state;
    struct v9x_eg_pm4 stream;
    static v9x_u32 buffer[512];
    v9x_u32 vs = 99ul;
    v9x_u32 ps = 99ul;

    base_draw(&draw);
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(vs == V9X_EG_SLOT_VS && ps == V9X_EG_SLOT_PS_FIRST);
    CHECK(state.vs_gprs == 2ul && state.ps_gprs == 1ul &&
          state.interpolants == 1ul);
    CHECK(state.target_gpu == HEAP_GPU && state.target_pitch == 640ul &&
          state.target_height == 480ul &&
          state.target_format == V9X_EG_COLOR_5_6_5);
    CHECK(state.scissor_left == 0ul && state.scissor_right == 640ul &&
          state.scissor_bottom == 480ul);
    CHECK(state.has_depth == 0ul && state.has_texture == 0ul);
    CHECK(state.blend_control == 0x00010001ul);
    CHECK(state.alpha_test_control == 7ul);
    CHECK(state.perspective == 1ul && state.pixel_centre_half == 0ul);

    /* With the engine's addresses filled, the builder takes it. */
    state.vs_gpu = 0x0f015000ul;
    state.ps_gpu = 0x0f015200ul;
    state.vertex_gpu = 0x0f200000ul;
    state.vertex_stride = V9X_EG_D3D_STRIDE;
    state.vertex_bytes = 96ul;
    v9x_eg_pm4_begin(&stream, buffer, 512ul);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);

    /* XRGB8888 at a 2560-byte pitch. */
    base_draw(&draw);
    draw.target.format = V9X_R3D_FORMAT_XRGB8888;
    draw.target.pitch = 2560ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.target_format == V9X_EG_COLOR_8_8_8_8 &&
          state.target_pitch == 640ul && state.write_alpha == 0ul);

    /* V9XD32 at 32 bpp: the back buffer at 2560 bytes a row with a Z16 of
     * 1280, both 640x480; the builder takes what the map makes. */
    draw.depth.object = &depth_object;
    draw.depth.offset = 0x00258000ul;
    draw.depth.pitch = 1280ul;
    draw.depth.width = 640ul;
    draw.depth.height = 480ul;
    draw.depth_enable = 1ul;
    draw.depth_write = 1ul;
    CHECK(map(&draw, 0, 2ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    state.vs_gpu = 0x0f015000ul;
    state.ps_gpu = 0x0f015200ul;
    state.vertex_gpu = 0x0f200000ul;
    state.vertex_stride = V9X_EG_D3D_STRIDE;
    state.vertex_bytes = 96ul;
    v9x_eg_pm4_begin(&stream, buffer, 512ul);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
}

static void test_target(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;

    base_draw(&draw);
    draw.target.format = V9X_R3D_FORMAT_XRGB1555;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_TARGET);
    base_draw(&draw);
    draw.target.pitch = 1288ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_TARGET);
    base_draw(&draw);
    draw.target.offset = 0x80ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_TARGET);
    base_draw(&draw);
    draw.explicit_state = 1ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_EXPLICIT);
}

static void test_depth(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;

    /* Bound and enabled: LESSEQUAL with writes, rows padded to 8. */
    base_draw(&draw);
    draw.depth.object = &depth_object;
    draw.depth.offset = 0x00100000ul;
    draw.depth.pitch = 1280ul;
    draw.depth.width = 640ul;
    draw.depth.height = 477ul;
    draw.target.height = 477ul;
    draw.depth_enable = 1ul;
    draw.depth_write = 1ul;
    CHECK(map(&draw, 0, 2ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.depth_gpu == HEAP_GPU + 0x00100000ul &&
          state.depth_pitch == 640ul && state.depth_height == 480ul);
    CHECK(state.depth_control == 0x36ul && state.depth_32 == 0ul);
    /* Writes off; NEVER is code 0. */
    draw.depth_write = 0ul;
    draw.depth_func = V9X_R3D_CMP_NEVER;
    CHECK(map(&draw, 0, 2ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.depth_control == 0x02ul);
    /* Bound and disabled: no depth buffer at all. */
    draw.depth_enable = 0ul;
    CHECK(map(&draw, 0, 2ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.has_depth == 0ul);
    /* Refusals: a Z16's pitch with 32-bit cells, which is half a row, a
     * cell of neither size, a pitch off the tile, an offset off 256, a
     * function past ALWAYS. */
    draw.depth_enable = 1ul;
    draw.depth_func = V9X_R3D_CMP_LESS;
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_DEPTH_SURFACE);
    CHECK(map(&draw, 0, 3ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_DEPTH_SURFACE);
    /* 32-bit cells at their own pitch: 24-bit depth, the pitch still in
     * pixels. */
    draw.depth.pitch = 2560ul;
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.depth_32 == 1ul && state.depth_pitch == 640ul &&
          state.depth_height == 480ul);
    draw.depth.pitch = 2576ul;
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_DEPTH_SURFACE);
    draw.depth.pitch = 1288ul;
    CHECK(map(&draw, 0, 2ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_DEPTH_SURFACE);
    draw.depth.pitch = 1280ul;
    draw.depth.offset = 0x00100040ul;
    CHECK(map(&draw, 0, 2ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_DEPTH_SURFACE);
    draw.depth.offset = 0x00100000ul;
    draw.depth_func = 9ul;
    CHECK(map(&draw, 0, 2ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_DEPTH_FUNC);
}

static void test_blend_and_alpha(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;
    union {
        float value;
        v9x_u32 bits;
    } ref;

    base_draw(&draw);
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.blend_control == 0x45040504ul);
    draw.dst_blend = V9X_R3D_BLEND_SRCALPHASAT;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_BLEND);
    draw.src_blend = V9X_R3D_BLEND_SRCALPHASAT;
    draw.dst_blend = V9X_R3D_BLEND_ONE;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK((state.blend_control & 0x1ful) == 10ul);

    base_draw(&draw);
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATER;
    draw.alpha_ref = 128ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.alpha_test_control == 0x0cul);
    ref.value = 128.0f / 255.0f;
    CHECK(state.alpha_ref == ref.bits);
    draw.alpha_func = 0ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_ALPHA_FUNC);
}

static void test_texture(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_EG_TEXTURE texture;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;

    base_draw(&draw);
    base_texture(&draw, &texture);
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(vs == V9X_EG_SLOT_VS_TEXTURED &&
          ps == V9X_EG_SLOT_PS_FIRST + V9X_EG_D3D_OP_MODULATE);
    CHECK(state.vs_gprs == 3ul && state.ps_gprs == 2ul &&
          state.interpolants == 2ul);
    CHECK(state.texture_gpu == HEAP_GPU + 0x00200000ul &&
          state.texture_width == 64ul && state.texture_height == 32ul &&
          state.texture_pitch == 64ul &&
          state.texture_format == V9X_EG_COLOR_8_8_8_8);
    CHECK(state.sampler_word0 ==
          v9x_eg_3d_sampler(1ul, 1ul, V9X_EG_TEX_WRAP, V9X_EG_TEX_WRAP));

    /* DECAL and COPY replace; MODULATEALPHA modulates; DECALALPHA and ADD
     * are refused. */
    draw.texture.op = V9X_R3D_TEXOP_DECAL;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE &&
          ps == V9X_EG_SLOT_PS_FIRST + V9X_EG_D3D_OP_REPLACE);
    draw.texture.op = V9X_R3D_TEXOP_COPY;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE &&
          ps == V9X_EG_SLOT_PS_FIRST + V9X_EG_D3D_OP_REPLACE);
    draw.texture.op = V9X_R3D_TEXOP_MODULATEALPHA;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE &&
          ps == V9X_EG_SLOT_PS_FIRST + V9X_EG_D3D_OP_MODULATE);
    draw.texture.op = V9X_R3D_TEXOP_DECALALPHA;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_OP);
    draw.texture.op = V9X_R3D_TEXOP_ADD;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_OP);

    /* Mirror and clamp; the cylindrical wraps and what is no address
     * refused. */
    base_texture(&draw, &texture);
    draw.texture.address = V9X_R3D_ADDRESS_MIRROR;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK((state.sampler_word0 & 0x3ful) ==
          (V9X_EG_TEX_MIRROR | (V9X_EG_TEX_MIRROR << 3)));
    draw.texture.address = V9X_R3D_ADDRESS_CLAMP;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK((state.sampler_word0 & 0x3ful) == 0x12ul);
    draw.texture.address = 6ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_ADDRESS);
    draw.texture.address = V9X_R3D_ADDRESS_WRAP;
    draw.texture.wrap_u = 1ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_ADDRESS);

    /* Without a chain, a mip filter is its filter within level 0
     * (LINEARMIPLINEAR bilinear, MIPNEAREST point); a mip filter on
     * magnification refused. */
    base_texture(&draw, &texture);
    draw.texture.mag_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.sampler_word0 ==
          v9x_eg_3d_sampler(0ul, 1ul, V9X_EG_TEX_WRAP, V9X_EG_TEX_WRAP));
    draw.texture.min_filter = V9X_R3D_FILTER_MIPNEAREST;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.sampler_word0 ==
          v9x_eg_3d_sampler(0ul, 0ul, V9X_EG_TEX_WRAP, V9X_EG_TEX_WRAP));
    draw.texture.mag_filter = V9X_R3D_FILTER_MIPLINEAR;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_FILTER);

    /* DXT: rows of whole tiles, 32 texels. */
    base_texture(&draw, &texture);
    texture.format = V9X_EG_FORMAT_BC3;
    texture.pitch_texels = 64ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE &&
          state.texture_format == V9X_EG_FORMAT_BC3 &&
          state.texture_pitch == 64ul);
    texture.width = 16ul;
    texture.pitch_texels = 16ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_SHAPE);

    /* Shape and format. */
    base_texture(&draw, &texture);
    texture.pitch_texels = 60ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_SHAPE);
    base_texture(&draw, &texture);
    texture.offset = 0x00200020ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_SHAPE);
    base_texture(&draw, &texture);
    texture.format = V9X_D3D_EG_TEXTURE_UNKNOWN;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_FORMAT);
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_FORMAT);

    /* A colour key on a texture without one keys nothing. */
    base_texture(&draw, &texture);
    draw.color_key_enable = 1ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.kill == 0ul &&
          ps == V9X_EG_SLOT_PS_FIRST + V9X_EG_D3D_OP_MODULATE);
}

static void test_color_key(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_EG_TEXTURE texture;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;

    /* A 565 texture keyed on magenta, F81Fh: blue and red full, green 0,
     * within half a 6-bit step. The built PS kills, with one more GPR. */
    base_draw(&draw);
    base_texture(&draw, &texture);
    texture.format = V9X_EG_COLOR_5_6_5;
    texture.has_alpha = 0ul;
    texture.has_key = 1ul;
    texture.key = 0x0000f81ful;
    draw.color_key_enable = 1ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(ps == V9X_D3D_EG_PS_LIT && vs == V9X_EG_SLOT_VS_LIT_TEXTURED);
    CHECK(lit.color_key == 1ul && lit.op == V9X_EG_D3D_OP_MODULATE);
    CHECK(lit.key[0] == 0x3f800000ul && lit.key[1] == 0ul &&
          lit.key[2] == 0x3f800000ul);
    CHECK(lit.key_tolerance == v9x_eg_unorm_float_bits(1ul, 126ul));
    CHECK(state.kill == 1ul && state.ps_gprs == 4ul &&
          state.interpolants == 3ul);

    /* 1555: three 5-bit fields, the alpha bit not compared. */
    texture.format = V9X_EG_COLOR_1_5_5_5;
    texture.has_alpha = 1ul;
    texture.key = 0x0000801ful;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(lit.key[0] == 0x3f800000ul && lit.key[1] == 0ul &&
          lit.key[2] == 0ul);
    CHECK(lit.key_tolerance == v9x_eg_unorm_float_bits(1ul, 62ul));

    /* 4444 and 8888. */
    texture.format = V9X_EG_COLOR_4_4_4_4;
    texture.key = 0x00000f00ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(lit.key[0] == 0ul && lit.key[1] == 0ul &&
          lit.key[2] == 0x3f800000ul);
    CHECK(lit.key_tolerance == v9x_eg_unorm_float_bits(1ul, 30ul));
    texture.format = V9X_EG_COLOR_8_8_8_8;
    texture.key = 0x00008000ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(lit.key[0] == 0ul && lit.key[1] == 0x3f008081ul &&
          lit.key[2] == 0ul);
    CHECK(lit.key_tolerance == v9x_eg_unorm_float_bits(1ul, 510ul));

    /* A DXT texture has no texel value to compare. */
    texture.format = V9X_EG_FORMAT_BC1;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_COLOR_KEY);
    texture.format = V9X_EG_COLOR_8_8_8_8;

    /* COLORKEYENABLE off: the key is ignored. */
    draw.color_key_enable = 0ul;
    CHECK(map(&draw, &texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.kill == 0ul && lit.color_key == 0ul);
}

static void test_depth_fill(void)
{
    V9X_R3D_DRAW draw;
    V9X_R3D_VERTEX v[6];
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;
    unsigned int i;

    /* Quake 3's HUD icon clear on M-BXMFA8: a scissored depth-only clear
     * of a 640x480 Z16 (pitch 1280, 256-aligned) to the far plane. The
     * draw writes no colour, tests ALWAYS with writes on, and is scissored
     * to the rectangle. */
    CHECK(v9x_d3d_eg_depth_fill_draw(0x00100000ul, 1280ul, 640ul, 480ul, 2ul,
                                     100ul, 400ul, 164ul, 464ul, 0xfffful,
                                     &depth_object, &draw, v));
    CHECK(map(&draw, 0, 2ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.masked_channels == (V9X_EG_CHANNEL_RED |
                                    V9X_EG_CHANNEL_GREEN |
                                    V9X_EG_CHANNEL_BLUE));
    CHECK(state.has_depth == 1ul && state.depth_control == 0x76ul &&
          state.depth_gpu == HEAP_GPU + 0x00100000ul &&
          state.depth_pitch == 640ul && state.depth_height == 480ul);
    CHECK(state.scissor_left == 100ul && state.scissor_top == 400ul &&
          state.scissor_right == 164ul && state.scissor_bottom == 464ul);
    CHECK(state.blend_control == 0x00010001ul && state.has_texture == 0ul);
    CHECK(v[0].sx == 100.0f && v[0].sy == 400.0f &&
          v[4].sx == 164.0f && v[4].sy == 464.0f);
    for (i = 0u; i < 6u; ++i) {
        CHECK(v[i].sz == 1.0f && v[i].rhw == 1.0f);
    }

    /* Half scale is 32767/65535, not 0.5. */
    CHECK(v9x_d3d_eg_depth_fill_draw(0x00100000ul, 1280ul, 640ul, 480ul, 2ul,
                                     0ul, 0ul, 8ul, 8ul, 0x7ffful,
                                     &depth_object, &draw, v));
    CHECK(v[0].sz == (float)(32767.0 / 65535.0));

    /* 32-bit cells: the value on the 24-bit scale, whatever the high byte
     * holds, and the draw maps with a 32-bit depth buffer. */
    CHECK(v9x_d3d_eg_depth_fill_draw(0x00100000ul, 2560ul, 640ul, 480ul,
                                     4ul, 0ul, 0ul, 8ul, 8ul, 0xfffffffful,
                                     &depth_object, &draw, v));
    CHECK(v[0].sz == 1.0f);
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.has_depth == 1ul && state.depth_32 == 1ul &&
          state.depth_pitch == 640ul && state.target_pitch == 640ul);
    CHECK(v9x_d3d_eg_depth_fill_draw(0x00100000ul, 2560ul, 640ul, 480ul,
                                     4ul, 0ul, 0ul, 8ul, 8ul, 0x00400000ul,
                                     &depth_object, &draw, v));
    CHECK(v[0].sz == (float)(4194304.0 / 16777215.0));
    CHECK(!v9x_d3d_eg_depth_fill_draw(0x00100000ul, 1920ul, 640ul, 480ul,
                                      3ul, 0ul, 0ul, 8ul, 8ul, 0ul,
                                      &depth_object, &draw, v));

    /* Refused: an empty rectangle, one past the surface. */
    CHECK(!v9x_d3d_eg_depth_fill_draw(0x00100000ul, 1280ul, 640ul, 480ul, 2ul,
                                      10ul, 10ul, 10ul, 20ul, 0ul,
                                      &depth_object, &draw, v));
    CHECK(!v9x_d3d_eg_depth_fill_draw(0x00100000ul, 1280ul, 640ul, 480ul, 2ul,
                                      0ul, 0ul, 641ul, 20ul, 0ul,
                                      &depth_object, &draw, v));
}

/* ---- Two units ------------------------------------------------------- */

static const float second_pairs[6];

/* The base texture on both units, MODULATE then MODULATE. */
static void base_two(V9X_R3D_DRAW *draw, V9X_D3D_EG_TEXTURE texture[2])
{
    base_draw(draw);
    base_texture(draw, &texture[0]);
    texture[1] = texture[0];
    texture[1].offset = 0x00240000ul;
    texture[1].format = V9X_EG_COLOR_5_6_5;
    texture[1].has_alpha = 0ul;
    draw->texture.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    draw->texture.alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    draw->texture1 = draw->texture;
    draw->texture1.address = V9X_R3D_ADDRESS_CLAMP;
    draw->texture1.min_filter = V9X_R3D_FILTER_NEAREST;
    draw->texcoords1 = second_pairs;
}

static struct v9x_eg_3d_ps11 ps11;
static v9x_u32 combine;

static v9x_u32 map_two(const V9X_R3D_DRAW *draw,
                       const V9X_D3D_EG_TEXTURE *texture,
                       struct v9x_eg_3d_state *state)
{
    return v9x_d3d_eg_map_two(draw, texture, HEAP_GPU, 2ul, state, &ps11,
                              &combine);
}

static void test_two_units(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_EG_TEXTURE texture[2];
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;
    v9x_u32 n;

    base_two(&draw, texture);
    draw.specular_enable = 1ul;
    draw.blend_enable = 1ul;
    draw.dst_blend = V9X_R3D_BLEND_ONE;
    CHECK(map_two(&draw, texture, &state) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(combine == 0x00012222ul);
    CHECK(state.has_texture == 0ul && state.interpolants == 1ul &&
          state.vs_gprs == V9X_EG_TWO_VS_GPRS &&
          state.vertex_stride == 40ul && state.kill == 0ul &&
          state.target_gpu == HEAP_GPU && state.target_pitch == 640ul &&
          state.blend_control == v9x_eg_3d_blend(1ul, V9X_EG_BLEND_ONE,
                                                 V9X_EG_BLEND_ONE));
    CHECK(ps11.textures == 3ul);
    CHECK(ps11.texture[0].gpu == HEAP_GPU + 0x00200000ul &&
          ps11.texture[0].format == V9X_EG_COLOR_8_8_8_8 &&
          ps11.texture[0].opaque == 0ul && ps11.texture[0].levels == 1ul &&
          ps11.texture[0].sampler_word0 ==
              v9x_eg_3d_sampler(1ul, 1ul, V9X_EG_TEX_WRAP, V9X_EG_TEX_WRAP));
    CHECK(ps11.texture[1].gpu == HEAP_GPU + 0x00240000ul &&
          ps11.texture[1].format == V9X_EG_COLOR_5_6_5 &&
          ps11.texture[1].opaque == 1ul &&
          ps11.texture[1].sampler_word0 ==
              v9x_eg_3d_sampler(1ul, 0ul, V9X_EG_TEX_CLAMP_LAST_TEXEL,
                                V9X_EG_TEX_CLAMP_LAST_TEXEL));

    /* Unit 1's chain. */
    texture[1].width = 32ul;
    texture[1].height = 32ul;
    texture[1].pitch_texels = 128ul;
    texture[1].levels = 6ul;
    texture[1].mip_offset = 0x00244000ul;
    draw.texture1.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    CHECK(map_two(&draw, texture, &state) == V9X_D3D_EG_REFUSE_NONE &&
          ps11.texture[1].levels == 6ul &&
          ps11.texture[1].mip_gpu == HEAP_GPU + 0x00244000ul &&
          ps11.texture[1].mip_filter == V9X_EG_MIP_LINEAR);

    /* What is refused: ops not built, a bad texture on either unit, a key
     * to test, a missing half of the second unit, and by the one-unit map
     * the draw itself. */
    for (n = 0ul; n < 10ul; ++n) {
        v9x_u32 want = V9X_D3D_EG_REFUSE_TEXTURE_OP;

        base_two(&draw, texture);
        switch (n) {
        case 0ul: draw.texture.color_op = V9X_R3D_ABI_COLOROP_BLEND; break;
        case 1ul: draw.texture1.color_op = V9X_R3D_COLOROP_INPUT; break;
        case 2ul: draw.texture1.color_op = 0ul; break;
        case 3ul: draw.texture1.alpha_op = 3ul; break;
        case 4ul:
            texture[1].format = V9X_D3D_EG_TEXTURE_UNKNOWN;
            want = V9X_D3D_EG_REFUSE_TEXTURE_FORMAT;
            break;
        case 5ul:
            texture[0].pitch_texels = 60ul;
            want = V9X_D3D_EG_REFUSE_TEXTURE_SHAPE;
            break;
        case 6ul:
            draw.color_key_enable = 1ul;
            texture[1].has_key = 1ul;
            want = V9X_D3D_EG_REFUSE_COLOR_KEY;
            break;
        case 7ul:
            draw.texture1.object = 0;
            want = V9X_D3D_EG_REFUSE_EXPLICIT;
            break;
        case 8ul:
            draw.texcoords1 = 0;
            want = V9X_D3D_EG_REFUSE_EXPLICIT;
            break;
        default:
            draw.target.pitch = 1284ul;
            want = V9X_D3D_EG_REFUSE_TARGET;
            break;
        }
        CHECK(map_two(&draw, texture, &state) == want);
    }
    base_two(&draw, texture);
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_EXPLICIT);
    /* A key enabled that neither texture has tests nothing. */
    draw.color_key_enable = 1ul;
    CHECK(map_two(&draw, texture, &state) == V9X_D3D_EG_REFUSE_NONE);
}

/* The texels the two units read, red first, and where they were read. */
static const float texels[2][4] = {
    { 0.75f, 0.25f, 0.5f, 0.625f }, { 0.125f, 1.0f, 0.375f, 0.25f }
};
static float read_at[2][2];

static void sample_two(void *user, v9x_u32 unit, v9x_u32 normalised,
                       const float coords[4], float rgba[4])
{
    (void)user;
    CHECK(unit < 2ul && (normalised & 3ul) == 3ul);
    memcpy(read_at[unit & 1ul], coords, sizeof(read_at[0]));
    memcpy(rgba, texels[unit & 1ul], sizeof(texels[0]));
}

static int close_to(double a, double b)
{
    return a - b < 0.0001 && b - a < 0.0001;
}

/*
 * Every combine, with and without specular and fog, from Direct3D's vertex
 * to the exported colour: v9x_eg_shader_two_vs's words, then the program
 * through the translator and the encoder, both run in the model.
 */
static void test_combines(void)
{
    static const v9x_u32 color_ops[4] = {
        V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_COLOROP_MODULATE,
        V9X_R3D_ABI_COLOROP_DECALALPHA, V9X_R3D_COLOROP_ADD
    };
    static struct v9x_ts_program list;
    static V9X_PS11_PROGRAM program;
    static struct v9x_ts_sim vertex_sim;
    static struct v9x_ts_sim sim;
    static v9x_u32 code[1024];
    static float table[64];
    /* x y z rhw, diffuse 80402060h, specular C0102008h, tu tv, tu1 tv1. */
    float vertex[10];
    const v9x_u32 diffuse = 0x80402060ul;
    const v9x_u32 specular = 0xc0102008ul;
    struct v9x_ts_ps11_desc desc;
    double want[4];
    double add;
    double factor;
    v9x_u32 words;
    v9x_u32 run;
    v9x_u32 unit;
    v9x_u32 op;
    v9x_u32 c;
    v9x_u32 most = 0ul;

    vertex[0] = 10.0f;
    vertex[1] = 20.0f;
    vertex[2] = 0.5f;
    vertex[3] = 0.25f;
    memcpy(&vertex[4], &diffuse, 4u);
    memcpy(&vertex[5], &specular, 4u);
    vertex[6] = 0.3f;
    vertex[7] = 0.6f;
    vertex[8] = 0.1f;
    vertex[9] = 0.9f;
    words = v9x_eg_shader_two_vs(code);
    CHECK(words * 4ul <= V9X_EG_WINDOW_SHADER_BYTES);
    v9x_ts_sim_reset(&vertex_sim, V9X_TS_SIM_VERTEX, V9X_EG_TWO_VS_GPRS);
    vertex_sim.vertex = (const v9x_u8 *)vertex;
    vertex_sim.vertex_bytes = V9X_EG_TWO_STRIDE;
    CHECK(v9x_ts_sim_run(&vertex_sim, code, words));
    CHECK(memcmp(vertex_sim.pos, vertex, 16u) == 0 &&
          vertex_sim.params_exported == 0xful);
    /* Red first, whatever the bytes' order. */
    CHECK(close_to(vertex_sim.param[0][0], 0x40 / 255.0) &&
          close_to(vertex_sim.param[0][2], 0x60 / 255.0) &&
          close_to(vertex_sim.param[0][3], 0x80 / 255.0) &&
          close_to(vertex_sim.param[1][0], 0x10 / 255.0) &&
          close_to(vertex_sim.param[1][3], 0xc0 / 255.0));

    table[V9X_TS_PS11_FOG * 4u] = 0.875f;
    table[V9X_TS_PS11_FOG * 4u + 1u] = 0.5f;
    table[V9X_TS_PS11_FOG * 4u + 2u] = 0.0625f;
    memset(&desc, 0, sizeof(desc));
    for (run = 0ul; run < 4ul * 3ul * 4ul * 3ul * 4ul; ++run) {
        v9x_u32 ops[2][2];

        ops[0][0] = color_ops[run & 3ul];
        ops[1][0] = color_ops[(run >> 2) & 3ul];
        ops[0][1] = (run >> 4) % 3ul;
        ops[1][1] = ((run >> 4) / 3ul) % 3ul;
        c = (run >> 4) / 9ul;
        desc.fog = c >> 1;
        combine = ops[0][0] | (ops[0][1] << 4) | (ops[1][0] << 8) |
                  (ops[1][1] << 12) |
                  ((c & 1ul) != 0ul ? V9X_D3D_EG_COMBINE_SPECULAR : 0ul);
        v9x_d3d_eg_combine_program(combine, &program);
        CHECK(v9x_ts_ps11_build(&program, &desc, &list) == V9X_STATUS_OK);
        CHECK(v9x_eg_shader_from_ts(&list, code, 1024ul, &words) ==
              V9X_STATUS_OK);
        most = words > most ? words : most;

        for (c = 0ul; c < 4ul; ++c) {
            want[c] = vertex_sim.param[0][c];
        }
        for (unit = 0ul; unit < 2ul; ++unit) {
            for (c = 0ul; c < 3ul; ++c) {
                op = ops[unit][0];
                want[c] = op == V9X_R3D_ABI_COLOROP_REPLACE ? texels[unit][c] :
                          op == V9X_R3D_ABI_COLOROP_MODULATE ?
                              want[c] * texels[unit][c] :
                          op == V9X_R3D_COLOROP_ADD ?
                              want[c] + texels[unit][c] :
                              want[c] + (texels[unit][c] - want[c]) *
                                            texels[unit][3];
                want[c] = want[c] > 1.0 ? 1.0 : want[c];
            }
            op = ops[unit][1];
            want[3] = op == V9X_R3D_ABI_ALPHAOP_REPLACE ? texels[unit][3] :
                      op == V9X_R3D_ABI_ALPHAOP_MODULATE ?
                          want[3] * texels[unit][3] : want[3];
        }
        factor = vertex_sim.param[1][3];
        for (c = 0ul; c < 3ul; ++c) {
            if ((combine & V9X_D3D_EG_COMBINE_SPECULAR) != 0ul) {
                add = want[c] + vertex_sim.param[1][c];
                want[c] = add > 1.0 ? 1.0 : add;
            }
            if (desc.fog != 0ul) {
                add = table[V9X_TS_PS11_FOG * 4u + c];
                want[c] = add + factor * (want[c] - add);
            }
        }

        v9x_ts_sim_reset(&sim, V9X_TS_SIM_PIXEL, list.gprs);
        sim.params_in = list.input_count;
        for (c = 0ul; c < list.input_count; ++c) {
            CHECK(list.input[c] < V9X_EG_TWO_PARAMS);
            memcpy(sim.param_in[c], vertex_sim.param[list.input[c]],
                   sizeof(sim.param_in[c]));
        }
        sim.constants[0] = table;
        sim.constant_count[0] = V9X_TS_PS11_CONSTANTS;
        sim.sample = sample_two;
        if (!v9x_ts_sim_run(&sim, code, words)) {
            printf("FAIL combine %05lx: %s\n", (unsigned long)combine,
                   sim.error);
            ++failures;
            continue;
        }
        if (!close_to(sim.colour[0], want[0]) ||
            !close_to(sim.colour[1], want[1]) ||
            !close_to(sim.colour[2], want[2]) ||
            !close_to(sim.colour[3], want[3])) {
            printf("FAIL combine %05lx fog %lu: got %f %f %f %f want "
                   "%f %f %f %f\n", (unsigned long)combine,
                   (unsigned long)desc.fog, sim.colour[0], sim.colour[1],
                   sim.colour[2], sim.colour[3], want[0], want[1], want[2],
                   want[3]);
            ++failures;
        }
        CHECK(close_to(read_at[0][0], 0.3) && close_to(read_at[0][1], 0.6) &&
              close_to(read_at[1][0], 0.1) && close_to(read_at[1][1], 0.9));
    }
    CHECK(most * 4ul <= V9X_EG_WINDOW_PROGRAM_BYTES);
}

/* A draw under an application's shader: its four stages, those bound. */
static void test_shader_map(void)
{
    static V9X_R3D_TEXTURE sampler[4];
    static V9X_D3D_EG_TEXTURE texture[4];
    V9X_R3D_DRAW draw;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;
    v9x_u32 n;

    base_draw(&draw);
    base_texture(&draw, &texture[0]);
    for (n = 0ul; n < 4ul; ++n) {
        sampler[n] = draw.texture;
        texture[n] = texture[0];
        texture[n].offset = 0x00200000ul + n * 0x4000ul;
    }
    base_draw(&draw);

    /* Stages 0, 1 and 3; stage 2 is not looked at. Stage 1 is V8U8, stage
     * 3 Q8W8V8U8 with an address for each axis. */
    texture[1].format = V9X_EG_COLOR_8_8;
    texture[1].has_alpha = 0ul;
    texture[1].snorm = 1ul;
    texture[2].format = V9X_D3D_EG_TEXTURE_UNKNOWN;
    texture[3].snorm = 1ul;
    sampler[3].address_u = V9X_R3D_ADDRESS_MIRROR;
    sampler[3].address_v = V9X_R3D_ADDRESS_CLAMP;
    CHECK(v9x_d3d_eg_map_shader(&draw, sampler, texture, 0xbul, HEAP_GPU,
                                0ul, &state, &ps11) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(ps11.textures == 0xbul && state.has_texture == 0ul &&
          state.interpolants == 1ul && state.kill == 0ul &&
          state.vs_gprs == V9X_EG_WIDE_VS_GPRS &&
          state.vertex_stride == V9X_EG_WIDE_STRIDE &&
          state.target_gpu == HEAP_GPU);
    CHECK(ps11.texture[0].snorm == 0ul && ps11.texture[1].snorm == 1ul &&
          ps11.texture[1].format == V9X_EG_COLOR_8_8 &&
          ps11.texture[1].gpu == HEAP_GPU + 0x00204000ul &&
          ps11.texture[3].snorm == 1ul &&
          ps11.texture[3].format == V9X_EG_COLOR_8_8_8_8);
    CHECK(ps11.texture[0].sampler_word0 ==
              v9x_eg_3d_sampler(1ul, 1ul, V9X_EG_TEX_WRAP,
                                V9X_EG_TEX_WRAP) &&
          ps11.texture[3].sampler_word0 ==
              v9x_eg_3d_sampler(1ul, 1ul, V9X_EG_TEX_MIRROR,
                                V9X_EG_TEX_CLAMP_LAST_TEXEL));

    /* No texture at all, and what is refused. */
    CHECK(v9x_d3d_eg_map_shader(&draw, sampler, texture, 0ul, HEAP_GPU, 0ul,
                                &state, &ps11) == V9X_D3D_EG_REFUSE_NONE &&
          ps11.textures == 0ul);
    CHECK(v9x_d3d_eg_map_shader(&draw, sampler, texture, 4ul, HEAP_GPU, 0ul,
                                &state, &ps11) ==
          V9X_D3D_EG_REFUSE_TEXTURE_FORMAT);
    sampler[3].address_v = 6ul;
    CHECK(v9x_d3d_eg_map_shader(&draw, sampler, texture, 8ul, HEAP_GPU, 0ul,
                                &state, &ps11) ==
          V9X_D3D_EG_REFUSE_TEXTURE_ADDRESS);

    /* A cube on stage 1, its levels and mip filter as a chain's and its
     * faces clamped whatever the stage asks. */
    texture[1] = texture[0];
    texture[1].cube = 1ul;
    texture[1].width = 32ul;
    texture[1].height = 32ul;
    texture[1].levels = 6ul;
    texture[1].mip_offset = 0x00210000ul;
    sampler[1].min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    sampler[1].address_u = V9X_R3D_ADDRESS_MIRROR;
    CHECK(v9x_d3d_eg_map_shader(&draw, sampler, texture, 3ul, HEAP_GPU, 0ul,
                                &state, &ps11) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(ps11.texture[0].cube == 0ul && ps11.texture[1].cube == 1ul &&
          ps11.texture[1].levels == 6ul &&
          ps11.texture[1].mip_gpu == HEAP_GPU + 0x00210000ul &&
          ps11.texture[1].mip_filter == V9X_EG_MIP_LINEAR &&
          ps11.texture[1].sampler_word0 ==
              v9x_eg_3d_sampler(1ul, 1ul, V9X_EG_TEX_CLAMP_LAST_TEXEL,
                                V9X_EG_TEX_CLAMP_LAST_TEXEL));

    /* A cube under the fixed function, one unit and two. */
    base_texture(&draw, &texture[0]);
    texture[0].width = 32ul;
    texture[0].cube = 1ul;
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_SHAPE);
    base_two(&draw, texture);
    texture[1].width = 32ul;
    texture[1].height = 32ul;
    texture[1].cube = 1ul;
    CHECK(map_two(&draw, texture, &state) ==
          V9X_D3D_EG_REFUSE_TEXTURE_SHAPE);
    base_draw(&draw);

    /* A signed texture under the fixed function, one unit and two. */
    base_texture(&draw, &texture[0]);
    texture[0].snorm = 1ul;
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_FORMAT);
    base_two(&draw, texture);
    texture[1].snorm = 1ul;
    texture[1].format = V9X_EG_COLOR_8_8;
    CHECK(map_two(&draw, texture, &state) ==
          V9X_D3D_EG_REFUSE_TEXTURE_FORMAT);
}

static v9x_u32 bits_of(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } converted;

    converted.value = value;
    return converted.bits;
}

/* DirectX 9's blending: each operation and factor, and the channels left
 * alone. */
static void test_blend9(void)
{
    static const v9x_u32 comb[6] = { 0ul, 0ul, 1ul, 4ul, 2ul, 3ul };
    V9X_R3D_DRAW draw;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;
    v9x_u32 op;

    for (op = 0ul; op < 6ul; ++op) {
        base_draw(&draw);
        draw.blend_enable = 1ul;
        draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
        draw.dst_blend = V9X_R3D_BLEND_ZERO;
        draw.blend_op = op;
        CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) ==
              V9X_D3D_EG_REFUSE_NONE);
        /* MIN and MAX take the colours unscaled. */
        CHECK(state.blend_control ==
              ((op >= V9X_R3D_BLENDOP_MIN ? 0x41010101ul : 0x40040004ul) |
               (comb[op] << 5) | (comb[op] << 21)));
        CHECK(state.blend_constant == 0ul);
    }
    draw.blend_op = 6ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_BLEND);

    /* The target has no alpha: it reads as 1. */
    draw.blend_op = V9X_R3D_BLENDOP_ADD;
    draw.src_blend = V9X_R3D_BLEND_DESTALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVDESTALPHA;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.blend_control == 0x40010001ul);
    /* An A8R8G8B8 target keeps its alpha: written, read, and left alone
     * when the mask says so. RGB565 has none whatever is said. */
    CHECK(state.write_alpha == 0ul);
    draw.target_alpha = 1ul;
    draw.target.format = V9X_R3D_FORMAT_XRGB8888;
    draw.target.pitch = 2560ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.write_alpha == 1ul &&
          state.blend_control == 0x47060706ul);
    draw.color_write_off = 8ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.write_alpha == 0ul && state.masked_channels == 0ul &&
          state.blend_control == 0x47060706ul);
    base_draw(&draw);
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_DESTALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVDESTALPHA;
    draw.target_alpha = 1ul;
    draw.target.format = V9X_R3D_FORMAT_RGB565;
    draw.target.pitch = 1280ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.write_alpha == 0ul && state.blend_control == 0x40010001ul);
    draw.target_alpha = 0ul;
    /* BOTH* set the destination's too, whatever it says. */
    draw.src_blend = V9X_R3D_BLEND_BOTHSRCALPHA;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.blend_control == 0x45040504ul);
    draw.src_blend = V9X_R3D_BLEND_BOTHINVSRCALPHA;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.blend_control == 0x44050405ul);
    /* The constant colour, blue first. */
    draw.src_blend = V9X_R3D_BLEND_BLENDFACTOR;
    draw.dst_blend = V9X_R3D_BLEND_INVBLENDFACTOR;
    draw.blend_factor = 0xff336600ul;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.blend_control == 0x4e0d0e0dul &&
          state.blend_constant == 1ul && state.blend_color[0] == 0ul &&
          state.blend_color[1] == v9x_eg_unorm_float_bits(0x66ul, 255ul) &&
          state.blend_color[2] == v9x_eg_unorm_float_bits(0x33ul, 255ul) &&
          state.blend_color[3] == 0x3f800000ul);
    /* As the destination's alone. */
    draw.src_blend = V9X_R3D_BLEND_ZERO;
    CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.blend_constant == 1ul);

    base_draw(&draw);
    for (op = 0ul; op < 16ul; ++op) {
        draw.color_write_off = op;
        CHECK(map(&draw, 0, 0ul, &state, &vs, &ps) ==
              V9X_D3D_EG_REFUSE_NONE);
        CHECK(state.masked_channels ==
              (((op & 1ul) != 0ul ? V9X_EG_CHANNEL_RED : 0ul) |
               ((op & 2ul) != 0ul ? V9X_EG_CHANNEL_GREEN : 0ul) |
               ((op & 4ul) != 0ul ? V9X_EG_CHANNEL_BLUE : 0ul)));
    }
}

/* A D24S8 bound as d3d_eg.c places it, 40 pixels a row short of the tile's
 * whole 32-pixel columns. */
static void base_stencil(V9X_R3D_DRAW *draw)
{
    base_draw(draw);
    draw->depth.object = &depth_object;
    draw->depth.offset = 0x00100000ul;
    draw->depth.pitch = 2560ul;
    draw->depth.width = 640ul;
    draw->depth.height = 480ul;
    draw->depth_enable = 1ul;
    draw->depth_write = 1ul;
    draw->depth_func = V9X_R3D_CMP_LESS;
    draw->stencil.enable = 1ul;
    draw->stencil.func = V9X_R3D_CMP_NOTEQUAL;
    draw->stencil.fail = V9X_R3D_STENCILOP_KEEP;
    draw->stencil.zfail = V9X_R3D_STENCILOP_DECR;
    draw->stencil.pass = V9X_R3D_STENCILOP_REPLACE;
    draw->stencil.ref = 0x155ul;
    draw->stencil.mask = 0xffffff0ful;
    draw->stencil.write_mask = 0xf0ul;
}

static void test_stencil(void)
{
    static const v9x_u32 op_code[8] = { 0ul, 1ul, 2ul, 3ul, 4ul, 5ul, 6ul,
                                        7ul };
    V9X_R3D_DRAW draw;
    V9X_R3D_VERTEX vertices[6];
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;
    v9x_u32 op;

    base_stencil(&draw);
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    /* The plane after 2560 x 480 bytes, already on 256. */
    CHECK(state.has_stencil == 1ul && state.has_depth == 1ul &&
          state.stencil_gpu == HEAP_GPU + 0x00100000ul + 2560ul * 480ul);
    CHECK(state.stencil_ref == 0x55ul && state.stencil_mask == 0x0ful &&
          state.stencil_write_mask == 0xf0ul);
    /* Z LESS with writes, 16h; STENCIL_ENABLE; NOTEQUAL 5, fail keep, pass
     * REPLACE 2, depth fail DECR_WRAP 7. */
    CHECK(state.depth_control ==
          (0x16ul | 1ul | (5ul << 8) | (2ul << 14) | (7ul << 17)));
    for (op = 1ul; op <= 8ul; ++op) {
        draw.stencil.fail = op;
        CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) ==
              V9X_D3D_EG_REFUSE_NONE &&
              ((state.depth_control >> 11) & 7ul) == op_code[op - 1ul]);
    }

    /* Two-sided: the counter-clockwise states are the back face's. */
    base_stencil(&draw);
    draw.stencil.two_sided = 1ul;
    draw.stencil.ccw_func = V9X_R3D_CMP_ALWAYS;
    draw.stencil.ccw_fail = V9X_R3D_STENCILOP_ZERO;
    draw.stencil.ccw_zfail = V9X_R3D_STENCILOP_INCR;
    draw.stencil.ccw_pass = V9X_R3D_STENCILOP_INVERT;
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.depth_control ==
          (0x16ul | 1ul | (5ul << 8) | (2ul << 14) | (7ul << 17) | 0x80ul |
           (7ul << 20) | (1ul << 23) | (5ul << 26) | (6ul << 29)));

    /* The stencil with the depth test off: the buffer bound, no Z bits. */
    base_stencil(&draw);
    draw.depth_enable = 0ul;
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.has_depth == 1ul && (state.depth_control & 0x7eul) == 0ul &&
          (state.depth_control & 1ul) == 1ul);
    /* Off: none, whatever the rest says. */
    base_stencil(&draw);
    draw.stencil.enable = 0ul;
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.has_stencil == 0ul && state.depth_control == 0x16ul);

    /* Refused: a Z16, an operation and functions that are none. */
    base_stencil(&draw);
    draw.depth.pitch = 1280ul;
    CHECK(map(&draw, 0, 2ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_STENCIL);
    base_stencil(&draw);
    draw.stencil.pass = 0ul;
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_STENCIL);
    base_stencil(&draw);
    draw.stencil.func = 9ul;
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_STENCIL);
    base_stencil(&draw);
    draw.stencil.two_sided = 1ul;
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_STENCIL);

    /* Fills: of both, of the depth and of the stencil alone. */
    for (op = 1ul; op < 4ul; ++op) {
        CHECK(v9x_d3d_eg_depth_fill_draw(0x00100000ul, 2560ul, 640ul, 480ul,
                                         4ul, 0ul, 0ul, 640ul, 480ul,
                                         0xa5fffffful,
                                         &depth_object, &draw, vertices));
        v9x_d3d_eg_stencil_fill(&draw, 0xa5fffffful, op & 1ul, op & 2ul);
        CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) ==
              V9X_D3D_EG_REFUSE_NONE);
        CHECK((state.depth_control & 0x76ul) ==
              ((op & 1ul) != 0ul ? 0x76ul : 0x72ul));
        CHECK(state.has_stencil == ((op & 2ul) != 0ul ? 1ul : 0ul));
        if ((op & 2ul) != 0ul) {
            CHECK((state.depth_control & 0xfff01ul) ==
                  (1ul | (7ul << 8) | (2ul << 11) | (2ul << 14) |
                   (2ul << 17)));
            CHECK(state.stencil_ref == 0xa5ul &&
                  state.stencil_mask == 0xfful &&
                  state.stencil_write_mask == 0xfful);
        }
        CHECK(state.masked_channels == 7ul && vertices[0].sz == 1.0f);
    }
}

static void test_depth_bias(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_eg_3d_state state;
    v9x_u32 vs;
    v9x_u32 ps;

    base_stencil(&draw);
    draw.stencil.enable = 0ul;
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE &&
          state.poly_offset == 0ul);
    draw.depth_bias = bits_of(-0.25f);
    draw.slope_bias = bits_of(1.5f);
    CHECK(map(&draw, 0, 4ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.poly_offset == 1ul && state.poly_scale == bits_of(24.0f) &&
          state.poly_units == bits_of(-4194304.0f) &&
          state.poly_db_bits == 0xe8ul);
    draw.depth.pitch = 1280ul;
    draw.slope_bias = 0ul;
    CHECK(map(&draw, 0, 2ul, &state, &vs, &ps) == V9X_D3D_EG_REFUSE_NONE);
    CHECK(state.poly_offset == 1ul && state.poly_scale == 0ul &&
          state.poly_units == bits_of(-16384.0f) &&
          state.poly_db_bits == 0xf0ul);
}

/* A sampler's bias, anisotropy and border, and a volume. */
static void test_sampler9(void)
{
    static const v9x_u32 ratio[7] = { 0ul, 1ul, 2ul, 3ul, 8ul, 16ul, 99ul };
    static const v9x_u32 code[7] = { 0ul, 0ul, 1ul, 1ul, 3ul, 4ul, 4ul };
    static V9X_R3D_TEXTURE sampler[16];
    static V9X_D3D_EG_TEXTURE texture[16];
    V9X_R3D_DRAW draw;
    struct v9x_eg_3d_state state;
    v9x_u32 plain = v9x_eg_3d_sampler(1ul, 1ul, V9X_EG_TEX_WRAP,
                                      V9X_EG_TEX_WRAP);
    v9x_u32 vs;
    v9x_u32 ps;
    v9x_u32 n;

    base_draw(&draw);
    base_texture(&draw, &texture[0]);
    draw.texture.lod_bias = bits_of(-1.5f);
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && state.lod_bias == 0x3e80ul);
    draw.texture.lod_bias = bits_of(100.0f);
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && state.lod_bias == 0x1000ul);
    draw.texture.lod_bias = bits_of(-100.0f);
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && state.lod_bias == 0x3000ul);
    draw.texture.lod_bias = 0x7fc00000ul;
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && state.lod_bias == 0ul);
    draw.texture.lod_bias = 0ul;
    for (n = 0ul; n < 7ul; ++n) {
        draw.texture.anisotropy = ratio[n];
        CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
              V9X_D3D_EG_REFUSE_NONE);
        CHECK(state.sampler_word0 ==
              (plain | (code[n] << 17) | (code[n] != 0ul ? 0x1400ul : 0ul)));
    }
    draw.texture.anisotropy = 0ul;

    /* The border's own colour: blue first here, red first to a shader. */
    draw.texture.address_v = V9X_R3D_ADDRESS_BORDER;
    draw.texture.border = 0x80ff0000ul;
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK((state.sampler_word0 & 0x3ful) == (6ul << 3) &&
          (state.sampler_word0 >> 20) == 3ul && state.border[0] == 0ul &&
          state.border[1] == 0ul && state.border[2] == 0x3f800000ul &&
          state.border[3] == v9x_eg_unorm_float_bits(0x80ul, 255ul));
    draw.texture.border = 0ul;
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && (state.sampler_word0 >> 20) == 0ul);
    draw.texture.border = 0xff000000ul;
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && (state.sampler_word0 >> 20) == 1ul);
    draw.texture.border = 0xfffffffful;
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE && (state.sampler_word0 >> 20) == 2ul);

    /* 4096 texels, and no more. */
    base_draw(&draw);
    base_texture(&draw, &texture[0]);
    texture[0].width = 4096ul;
    texture[0].pitch_texels = 4096ul;
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_NONE);
    texture[0].width = 4097ul;
    texture[0].pitch_texels = 4112ul;
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_SHAPE);

    base_texture(&draw, &texture[0]);
    for (n = 0ul; n < 16ul; ++n) {
        sampler[n] = draw.texture;
        texture[n] = texture[0];
    }
    sampler[15].address_u = V9X_R3D_ADDRESS_MIRRORONCE;
    sampler[15].address_v = V9X_R3D_ADDRESS_BORDER;
    sampler[15].border = 0x80ff0000ul;
    sampler[15].lod_bias = bits_of(1.0f);
    texture[15].depth = 8ul;
    base_draw(&draw);
    CHECK(v9x_d3d_eg_map_shader9(&draw, sampler, texture, 0x8001ul, HEAP_GPU,
                                 0ul, &state, &ps11) ==
          V9X_D3D_EG_REFUSE_NONE);
    CHECK(ps11.texture[0].depth == 0ul && ps11.texture[0].lod_bias == 0ul &&
          ps11.texture[0].sampler_word0 == plain);
    CHECK(ps11.texture[15].depth == 8ul &&
          ps11.texture[15].lod_bias == 0x100ul &&
          (ps11.texture[15].sampler_word0 & 0x1fful) ==
              (3ul | (6ul << 3) | (3ul << 6)) &&
          ps11.texture[15].border[0] == 0x3f800000ul &&
          ps11.texture[15].border[2] == 0ul);

    /* Nothing older samples a volume. */
    CHECK(v9x_d3d_eg_map_shader(&draw, sampler, texture, 1ul, HEAP_GPU, 0ul,
                                &state, &ps11) == V9X_D3D_EG_REFUSE_NONE);
    texture[0].depth = 4ul;
    CHECK(v9x_d3d_eg_map_shader(&draw, sampler, texture, 1ul, HEAP_GPU, 0ul,
                                &state, &ps11) ==
          V9X_D3D_EG_REFUSE_TEXTURE_SHAPE);
    base_texture(&draw, &texture[0]);
    texture[0].depth = 4ul;
    CHECK(map(&draw, texture, 0ul, &state, &vs, &ps) ==
          V9X_D3D_EG_REFUSE_TEXTURE_SHAPE);
    base_two(&draw, texture);
    texture[1].depth = 4ul;
    CHECK(map_two(&draw, texture, &state) ==
          V9X_D3D_EG_REFUSE_TEXTURE_SHAPE);
}

unsigned int v9x_run_d3d_eg_map_tests(void)
{
    failures = 0u;
    test_blend9();
    test_stencil();
    test_depth_bias();
    test_sampler9();
    test_shader_map();
    test_two_units();
    test_combines();
    test_untextured();
    test_target();
    test_depth();
    test_blend_and_alpha();
    test_texture();
    test_mip_chain();
    test_lit();
    test_explicit();
    test_color_key();
    test_depth_fill();
    return failures;
}
