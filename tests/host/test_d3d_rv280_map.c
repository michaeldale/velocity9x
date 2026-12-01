#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_rv280_map.h"
#include "velocity9x/r3d_abi.h"     /* V9X_R3D_ABI_WRITE_* */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* M-HNBJNV's frame buffer at GPU address 0 is the probe's; a non-zero base
 * and a desktop offset are kept here so the offset arithmetic is exercised. */
#define FB_BASE 0x10000000ul
#define BASE 0x00010000ul
#define VRAM 0x00ff0000ul

static int surface_object;
static int depth_object;
static int texture_object;

/* An 800x600 RGB565 back buffer 1 MiB into the mapping, Gouraud. */
static void base_draw(V9X_R3D_DRAW *draw)
{
    memset(draw, 0, sizeof(*draw));
    draw->target.offset = 0x00100000ul;
    draw->target.pitch = 1600ul;
    draw->target.width = 800ul;
    draw->target.height = 600ul;
    draw->target.format = V9X_R3D_FORMAT_RGB565;
    draw->target.object = &surface_object;
    draw->shade_mode = V9X_R3D_SHADE_GOURAUD;
    draw->texture.min_filter = V9X_R3D_FILTER_NEAREST;
    draw->texture.mag_filter = V9X_R3D_FILTER_NEAREST;
    draw->texture.address = V9X_R3D_ADDRESS_WRAP;
    draw->texture.op = V9X_R3D_TEXOP_MODULATE;
}

/* A bound 64x32 RGB565 texture, rows of 128 bytes. */
static void base_texture(V9X_R3D_DRAW *draw, V9X_D3D_RV280_TEXTURE *resolved)
{
    draw->texture.object = &texture_object;
    memset(resolved, 0, sizeof(*resolved));
    resolved->bytes_per_pixel = 2ul;
    resolved->has_alpha = 0;
    resolved->width = 64ul;
    resolved->height = 32ul;
    resolved->pitch_bytes = 128ul;
    resolved->offset = 0x00200000ul;
}

/* A bound 800x600 Z16 surface. */
static void base_depth(V9X_R3D_DRAW *draw)
{
    draw->depth.offset = 0x00300000ul;
    draw->depth.pitch = 1600ul;
    draw->depth.width = 800ul;
    draw->depth.height = 600ul;
    draw->depth.object = &depth_object;
    draw->depth_enable = 1ul;
    draw->depth_write = 1ul;
    draw->depth_func = V9X_R3D_CMP_LESSEQUAL;
}

static v9x_u32 map(const V9X_R3D_DRAW *draw,
                   const V9X_D3D_RV280_TEXTURE *resolved, v9x_u32 depth_bytes,
                   V9X_D3D_RV280_STATE *state)
{
    return v9x_d3d_rv280_map_draw(draw, resolved, FB_BASE, BASE, VRAM,
                                  depth_bytes, state);
}

/* The builder accepts what the map produced. */
static int builds(const V9X_D3D_RV280_STATE *state)
{
    struct v9x_rv280_3d_list list;

    if (state->textured != 0ul) {
        return v9x_rv280_build_3d_textured_target(
                   &state->target, (int)state->gouraud, &state->texture,
                   state->combine, &list) == V9X_STATUS_OK;
    }
    return v9x_rv280_build_3d_target(&state->target, (int)state->gouraud,
                                     &list) == V9X_STATUS_OK;
}

static void test_target(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_RV280_STATE state;

    base_draw(&draw);
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.target.fb_gpu_base == FB_BASE);
    CHECK(state.target.fb_bytes == BASE + VRAM);
    CHECK(state.target.offset == BASE + 0x00100000ul);
    CHECK(state.target.pitch_bytes == 1600ul);
    CHECK(state.target.bytes_per_pixel == 2ul);
    CHECK(state.target.width == 800ul);
    CHECK(state.target.height == 600ul);
    CHECK(state.target.raster == &state.raster);
    CHECK(state.gouraud == 1ul);
    CHECK(state.textured == 0ul);
    CHECK(state.raster.z_enable == 0ul);
    CHECK(state.raster.blend_enable == 0ul);
    CHECK(state.raster.alpha_test_enable == 0ul);
    CHECK(state.raster.keep_x == 0ul);
    /* The core culls before the engine sees a triangle. */
    CHECK(state.raster.cull_front == 0ul);
    CHECK(state.raster.cull_back == 0ul);
    /* Every D3DTLVERTEX field but S and T is sent untextured. */
    CHECK(state.layout == (V9X_RV280_LAYOUT_Z | V9X_RV280_LAYOUT_W |
                           V9X_RV280_LAYOUT_SPECULAR));
    CHECK(state.target.layout == state.layout);
    CHECK(builds(&state));

    draw.target.format = V9X_R3D_FORMAT_XRGB8888;
    draw.target.pitch = 3200ul;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.target.bytes_per_pixel == 4ul);
    CHECK(state.raster.keep_x == 1ul);
    CHECK(builds(&state));

    draw.target.format = V9X_R3D_FORMAT_XRGB1555;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_TARGET);

    base_draw(&draw);
    draw.shade_mode = V9X_R3D_SHADE_FLAT;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.gouraud == 0ul);
    CHECK(builds(&state));
    draw.shade_mode = 0ul;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_SHADE);

    base_draw(&draw);
    draw.specular_enable = 1ul;
    draw.fog_enable = 1ul;
    draw.fog_color = 0xff123456ul;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.specular_enable == 1ul);
    CHECK(state.raster.fog_enable == 1ul);
    CHECK(state.raster.fog_colour == 0x00123456ul);
    CHECK(builds(&state));
}

static void test_refusals(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_RV280_STATE state;
    int other;

    /* A Direct3D draw states no scissor and masks nothing. */
    base_draw(&draw);
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.scissor_enable == 0ul);
    CHECK(state.raster.masked_channels == 0ul);

    /* The render interface's explicit draws are drawn with their scissor
     * and write mask (V9XR23D Scissor, MaskGreen and MaskRedBlue, exact on
     * M-HNBJNV at 16 and 32 bpp). */
    draw.explicit_state = 1ul;
    draw.scissor_left = 0ul;
    draw.scissor_top = 0ul;
    draw.scissor_right = 800ul;
    draw.scissor_bottom = 600ul;
    draw.write_mask = V9X_R3D_ABI_WRITE_RGB;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.scissor_enable == 1ul);
    CHECK(state.raster.scissor_right == 800ul &&
          state.raster.scissor_bottom == 600ul);
    CHECK(state.raster.masked_channels == 0ul);
    CHECK(builds(&state));
    draw.scissor_left = 16ul;
    draw.scissor_top = 8ul;
    draw.scissor_right = 100ul;
    draw.scissor_bottom = 50ul;
    draw.write_mask = V9X_R3D_ABI_WRITE_GREEN | V9X_R3D_ABI_WRITE_BLUE;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.scissor_left == 16ul &&
          state.raster.scissor_top == 8ul &&
          state.raster.scissor_right == 100ul &&
          state.raster.scissor_bottom == 50ul);
    CHECK(state.raster.masked_channels == V9X_RV280_CHANNEL_RED);
    CHECK(builds(&state));
    draw.write_mask = 0ul;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.masked_channels ==
          (V9X_RV280_CHANNEL_RED | V9X_RV280_CHANNEL_GREEN |
           V9X_RV280_CHANNEL_BLUE));
    /* An empty scissor or one past the target is refused, not clamped. */
    draw.scissor_right = 16ul;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_EXPLICIT);
    draw.scissor_right = 801ul;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_EXPLICIT);
    draw.scissor_right = 100ul;
    draw.scissor_bottom = 601ul;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_EXPLICIT);

    /* CPU levels and a second unit stay refused. */
    base_draw(&draw);
    draw.texture.level_count = 1ul;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_EXPLICIT);
    base_draw(&draw);
    draw.texture1.object = &other;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_EXPLICIT);
}

static void test_depth(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_RV280_STATE state;
    static const v9x_u32 expect[8] = { 0ul, 1ul, 3ul, 2ul, 5ul, 6ul, 4ul,
                                       7ul };
    v9x_u32 func;

    base_draw(&draw);
    base_depth(&draw);
    CHECK(map(&draw, 0, 2ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.z_enable == 1ul);
    CHECK(state.raster.z_write == 1ul);
    CHECK(state.raster.z_func == 2ul);
    CHECK(state.raster.z_offset == BASE + 0x00300000ul);
    CHECK(state.raster.z_pitch_bytes == 1600ul);
    CHECK(builds(&state));

    /* NEVER..ALWAYS to Z_TEST's order: LEQUAL / EQUAL and GEQUAL / GREATER
     * trade places. */
    for (func = V9X_R3D_CMP_NEVER; func <= V9X_R3D_CMP_ALWAYS; ++func) {
        draw.depth_func = func;
        CHECK(map(&draw, 0, 2ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
        CHECK(state.raster.z_func == expect[func - V9X_R3D_CMP_NEVER]);
    }
    draw.depth_func = 0ul;
    CHECK(map(&draw, 0, 2ul, &state) == V9X_D3D_RV280_REFUSE_DEPTH_FUNC);

    draw.depth_func = V9X_R3D_CMP_LESS;
    draw.depth_write = 0ul;
    CHECK(map(&draw, 0, 2ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.z_write == 0ul);

    /* Only Z16. */
    CHECK(map(&draw, 0, 4ul, &state) ==
          V9X_D3D_RV280_REFUSE_DEPTH_SURFACE);

    /* Enabled with no surface bound draws without Z. */
    draw.depth.object = 0;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.z_enable == 0ul);
}

static void test_alpha_and_blend(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_RV280_STATE state;

    base_draw(&draw);
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATER;
    draw.alpha_ref = 0x180ul;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.alpha_test_enable == 1ul);
    CHECK(state.raster.alpha_func == 5ul);
    CHECK(state.raster.alpha_ref == 0x80ul);
    draw.alpha_func = V9X_R3D_CMP_LESSEQUAL;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.alpha_func == 2ul);
    CHECK(builds(&state));
    draw.alpha_func = 9ul;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_ALPHA_FUNC);

    base_draw(&draw);
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.blend_enable == 1ul);
    CHECK(state.raster.blend_src == 38ul);
    CHECK(state.raster.blend_dst == 39ul);
    CHECK(builds(&state));

    draw.src_blend = V9X_R3D_BLEND_ONE;
    draw.dst_blend = V9X_R3D_BLEND_ZERO;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.blend_src == 33ul);
    CHECK(state.raster.blend_dst == 32ul);
    draw.src_blend = V9X_R3D_BLEND_DESTCOLOR;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCCOLOR;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.blend_src == 36ul);
    CHECK(state.raster.blend_dst == 35ul);
    draw.src_blend = V9X_R3D_BLEND_SRCCOLOR;
    draw.dst_blend = V9X_R3D_BLEND_INVDESTCOLOR;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.blend_src == 34ul);
    CHECK(state.raster.blend_dst == 37ul);

    /* No target here keeps destination alpha; SRCALPHASAT is not built. */
    draw.src_blend = V9X_R3D_BLEND_DESTALPHA;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_BLEND);
    draw.src_blend = V9X_R3D_BLEND_ONE;
    draw.dst_blend = V9X_R3D_BLEND_INVDESTALPHA;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_BLEND);
    draw.src_blend = V9X_R3D_BLEND_SRCALPHASAT;
    draw.dst_blend = V9X_R3D_BLEND_ONE;
    CHECK(map(&draw, 0, 0ul, &state) == V9X_D3D_RV280_REFUSE_BLEND);
}

static void test_texture(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_RV280_STATE state;
    V9X_D3D_RV280_TEXTURE resolved;

    base_draw(&draw);
    base_texture(&draw, &resolved);
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.textured == 1ul);
    CHECK(state.layout == (V9X_RV280_LAYOUT_Z | V9X_RV280_LAYOUT_W |
                           V9X_RV280_LAYOUT_SPECULAR | V9X_RV280_LAYOUT_ST));
    /* The textured builder adds S and T to the vertex itself. */
    CHECK(state.target.layout == (V9X_RV280_LAYOUT_Z | V9X_RV280_LAYOUT_W |
                                  V9X_RV280_LAYOUT_SPECULAR));
    CHECK(state.texture.fb_gpu_base == FB_BASE);
    CHECK(state.texture.fb_bytes == BASE + VRAM);
    CHECK(state.texture.offset == BASE + 0x00200000ul);
    CHECK(state.texture.pitch_bytes == 128ul);
    CHECK(state.texture.bytes_per_pixel == 2ul);
    CHECK(state.texture.width == 64ul);
    CHECK(state.texture.height == 32ul);
    CHECK(state.texture.linear == 0ul);
    CHECK(state.texture.clamp == 0ul);
    /* MODULATE on a texture without alpha keeps the vertex's. */
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE_DIFFUSE_ALPHA);
    CHECK(builds(&state));

    /* MODULATE on one with alpha takes the texel's. */
    resolved.bytes_per_pixel = 4ul;
    resolved.has_alpha = 1;
    resolved.pitch_bytes = 256ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE_TEXEL_ALPHA);
    CHECK(state.texture.bytes_per_pixel == 4ul);
    CHECK(builds(&state));
    /* A DX6 stage selecting diffuse alpha. */
    draw.texture.alpha_diffuse = 1ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE_DIFFUSE_ALPHA);
    draw.texture.op = V9X_R3D_TEXOP_DECAL;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_DECAL_DIFFUSE_ALPHA);
    CHECK(builds(&state));
    draw.texture.alpha_diffuse = 0ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_DECAL);
    draw.texture.op = V9X_R3D_TEXOP_COPY;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_DECAL);
    draw.texture.op = V9X_R3D_TEXOP_MODULATEALPHA;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE);
    CHECK(builds(&state));
    /* DECALALPHA and ADD, the vertex's alpha (Croc's title logo on vico's
     * 9200 SE, 2026-12-01: 21,589 draws refused for them once keyed). */
    draw.texture.op = V9X_R3D_TEXOP_DECALALPHA;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_DECAL_ALPHA);
    CHECK(builds(&state));
    draw.texture.op = V9X_R3D_TEXOP_ADD;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_ADD);
    CHECK(builds(&state));

    /* ARGB1555 and ARGB4444 have alpha; XRGB8888 does not, so MODULATE
     * keeps the vertex's. The format reaches the builder. */
    base_texture(&draw, &resolved);
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    resolved.format = V9X_RV280_TEXFMT_ARGB1555;
    resolved.has_alpha = 1;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.texture.format == V9X_RV280_TEXFMT_ARGB1555);
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE_TEXEL_ALPHA);
    CHECK(builds(&state));
    resolved.format = V9X_RV280_TEXFMT_XRGB8888;
    resolved.has_alpha = 0;
    resolved.bytes_per_pixel = 4ul;
    resolved.pitch_bytes = 256ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.texture.format == V9X_RV280_TEXFMT_XRGB8888);
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE_DIFFUSE_ALPHA);
    CHECK(builds(&state));

    /* Filters: one both ways; a mip filter is its level filter. */
    base_draw(&draw);
    base_texture(&draw, &resolved);
    draw.texture.min_filter = V9X_R3D_FILTER_LINEAR;
    draw.texture.mag_filter = V9X_R3D_FILTER_LINEAR;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.texture.linear == 1ul);
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.texture.linear == 1ul);
    draw.texture.min_filter = V9X_R3D_FILTER_MIPNEAREST;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_TEXTURE_FILTER);
    draw.texture.mag_filter = V9X_R3D_FILTER_NEAREST;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.texture.linear == 0ul);
    draw.texture.mag_filter = 0ul;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_TEXTURE_FILTER);

    /* Addressing: wrap or clamp. */
    base_draw(&draw);
    base_texture(&draw, &resolved);
    draw.texture.address = V9X_R3D_ADDRESS_CLAMP;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.texture.clamp == 1ul);
    CHECK(builds(&state));
    draw.texture.address = V9X_R3D_ADDRESS_MIRROR;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_TEXTURE_ADDRESS);
    draw.texture.address = V9X_R3D_ADDRESS_WRAP;
    draw.texture.wrap_u = 1ul;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_TEXTURE_ADDRESS);

    /* Format and shape. */
    base_draw(&draw);
    base_texture(&draw, &resolved);
    CHECK(map(&draw, 0, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_TEXTURE_FORMAT);
    resolved.bytes_per_pixel = V9X_D3D_RV280_TEXTURE_UNKNOWN;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_TEXTURE_FORMAT);
    base_texture(&draw, &resolved);
    resolved.width = 48ul;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_TEXTURE_SHAPE);
    resolved.width = 4096ul;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_TEXTURE_SHAPE);
    resolved.width = 0ul;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_TEXTURE_SHAPE);
    /* An 8x8 RGB565 texture's 16-byte rows are padded to 32 bytes. */
    base_texture(&draw, &resolved);
    resolved.width = 8ul;
    resolved.height = 8ul;
    resolved.pitch_bytes = 32ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(builds(&state));

}

/* The key passes, texel by texel (d3d_rv280_map.h). */
static void test_key_texels(void)
{
    /* ARGB1555: a colour match loses its alpha bit whatever it was; other
     * texels keep theirs. */
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_1555, 0x7c00ul,
                                  0xfc00ul) == 0x7c00ul);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_1555, 0xfc00ul,
                                  0x7c00ul) == 0x7c00ul);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_1555, 0x7c00ul,
                                  0x83e0ul) == 0x83e0ul);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_1555, 0x7c00ul,
                                  0x03e0ul) == 0x03e0ul);
    /* ARGB4444: alpha in the top nibble. */
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_4444, 0x0000ul,
                                  0xf000ul) == 0x0000ul);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_4444, 0x0000ul,
                                  0x8001ul) == 0x8001ul);
    /* ARGB8888: alpha in the top byte, the key's own alpha ignored. */
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_8888, 0xff00ff00ul,
                                  0x8000ff00ul) == 0x0000ff00ul);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_8888, 0xff00ff00ul,
                                  0x8000ff01ul) == 0x8000ff01ul);
    /* XRGB8888: the unused byte becomes alpha, 00h on a match, FFh off. */
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_XRGB, 0x00000000ul,
                                  0x12000000ul) == 0x00000000ul);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_XRGB, 0x00000000ul,
                                  0x00102030ul) == 0xff102030ul);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_XRGB, 0x00000000ul,
                                  0xff102030ul) == 0xff102030ul);
    /* RGB565 to ARGB1555: red 15:11 to 14:10, green's top five bits to
     * 9:5, blue kept; alpha set unless all 16 bits equal the key. */
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_565, 0x0000ul,
                                  0x0000ul) == 0x0000ul);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_565, 0x0000ul,
                                  0xf800ul) == 0xfc00ul);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_565, 0x0000ul,
                                  0x07e0ul) == 0x83e0ul);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_565, 0x0000ul,
                                  0x001ful) == 0x801ful);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_565, 0x0000ul,
                                  0xfffful) == 0xfffful);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_565, 0xf81ful,
                                  0xf81ful) == 0x7c1ful);
    /* Green's dropped low bit: 0020h is not the key 0000h, though both
     * convert to the same colour. */
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_565, 0x0000ul,
                                  0x0020ul) == 0x8000ul);
    /* Re-keying converted texels for a new 565 key: compared in 1555
     * colour, every other texel's alpha set again. */
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_565_AGAIN,
                                  0xf81ful, 0xfc1ful) == 0x7c1ful);
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_565_AGAIN,
                                  0xf81ful, 0x0000ul) == 0x8000ul);
    /* No pass leaves the texel alone. */
    CHECK(v9x_d3d_rv280_key_texel(V9X_D3D_RV280_KEY_PASS_NONE, 0ul,
                                  0x1234ul) == 0x1234ul);
}

/* Keyed draws by the alpha test (d3d_rv280_map.h). */
static void test_color_key(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_RV280_STATE state;
    V9X_D3D_RV280_TEXTURE resolved;

    /* Enabled with no key on the texture, it means nothing. */
    base_draw(&draw);
    base_texture(&draw, &resolved);
    draw.color_key_enable = 1ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.key_draw == 0ul);
    CHECK(state.raster.alpha_test_enable == 0ul);

    /* RGB565, never rewritten: converted to ARGB1555 and keyed, sampled
     * as ARGB1555, an alpha test GREATER 0 added (code 5). With neither
     * blending nor the application's own alpha test, alpha decides nothing
     * but the key, so the output alpha is the texel's alone: a vertex
     * alpha of 0 must not discard the triangle (Croc's title logo lost
     * whole faces to it on vico's 9200 SE, 2026-12-01). */
    resolved.has_key = 1;
    resolved.key = 0x0000ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.key_draw == 1ul);
    CHECK(state.key_pass == V9X_D3D_RV280_KEY_PASS_565);
    CHECK(state.key == 0x0000ul);
    CHECK(state.key_record == V9X_D3D_RV280_KEY_RECORD(0x0000ul));
    CHECK(state.texture.format == V9X_RV280_TEXFMT_ARGB1555);
    CHECK(state.raster.alpha_test_enable == 1ul);
    CHECK(state.raster.alpha_func == 5ul);
    CHECK(state.raster.alpha_ref == 0ul);
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE_TEXEL_ALPHA);
    CHECK(builds(&state));
    /* Blended, the vertex's alpha matters: MODULATE multiplies alpha, so
     * it survives where the texel's is 1 and a keyed texel's 0 is tested. */
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE);
    draw.blend_enable = 0ul;
    /* Already keyed for this key: no pass. For another key: re-keyed. */
    resolved.key_record = V9X_D3D_RV280_KEY_RECORD(0x0000ul);
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.key_pass == V9X_D3D_RV280_KEY_PASS_NONE);
    CHECK(state.texture.format == V9X_RV280_TEXFMT_ARGB1555);
    resolved.key = 0xf81ful;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.key_pass == V9X_D3D_RV280_KEY_PASS_565_AGAIN);
    CHECK(state.key_record == V9X_D3D_RV280_KEY_RECORD(0xf81ful));
    /* Converted texels drawn unkeyed are still ARGB1555, with no test. */
    draw.color_key_enable = 0ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.key_draw == 0ul);
    CHECK(state.texture.format == V9X_RV280_TEXFMT_ARGB1555);
    CHECK(state.raster.alpha_test_enable == 0ul);
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE_DIFFUSE_ALPHA);
    /* As the application wrote them, unkeyed: RGB565. */
    resolved.key_record = 0ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.texture.format == V9X_RV280_TEXFMT_DEFAULT);
    draw.color_key_enable = 1ul;
    /* No record to keep: refused, as every keyed draw was before. */
    resolved.key_record = V9X_D3D_RV280_KEY_RECORD_FULL;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_COLOR_KEY);
    resolved.key_record = 0ul;

    /* DECAL takes the texel's alpha. */
    draw.texture.op = V9X_R3D_TEXOP_DECAL;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_DECAL);
    /* DECALALPHA and ADD take the vertex's, which would hide a keyed
     * texel's 0. Unblended, with no application test, they take the
     * texel's alone; blended, they multiply the two. */
    draw.texture.op = V9X_R3D_TEXOP_DECALALPHA;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.key_draw == 1ul);
    CHECK(state.combine == V9X_RV280_COMBINE_DECAL_ALPHA_TEXEL);
    CHECK(builds(&state));
    draw.texture.op = V9X_R3D_TEXOP_ADD;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_ADD_TEXEL);
    CHECK(builds(&state));
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_ADD_KEYED);
    draw.texture.op = V9X_R3D_TEXOP_DECALALPHA;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.combine == V9X_RV280_COMBINE_DECAL_ALPHA_KEYED);
    draw.blend_enable = 0ul;
    draw.texture.op = V9X_R3D_TEXOP_DECAL;
    /* A stage selecting the vertex's alpha would not see the texel's. */
    draw.texture.alpha_diffuse = 1ul;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_COLOR_KEY);
    draw.texture.alpha_diffuse = 0ul;
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;

    /* The application's own alpha test is kept when it already fails
     * alpha 0; one that would pass it cannot also key, and is refused. */
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATER;
    draw.alpha_ref = 0x80ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.raster.alpha_func == 5ul);
    CHECK(state.raster.alpha_ref == 0x80ul);
    draw.alpha_func = V9X_R3D_CMP_GREATEREQUAL;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    draw.alpha_ref = 0ul;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_COLOR_KEY);
    draw.alpha_func = V9X_R3D_CMP_NOTEQUAL;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    draw.alpha_func = V9X_R3D_CMP_LESSEQUAL;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_COLOR_KEY);
    draw.alpha_func = V9X_R3D_CMP_ALWAYS;
    CHECK(map(&draw, &resolved, 0ul, &state) ==
          V9X_D3D_RV280_REFUSE_COLOR_KEY);
    draw.alpha_test_enable = 0ul;

    /* Formats with alpha keep theirs and their MODULATE. */
    resolved.format = V9X_RV280_TEXFMT_ARGB1555;
    resolved.has_alpha = 1;
    resolved.key = 0x7c00ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.key_pass == V9X_D3D_RV280_KEY_PASS_1555);
    CHECK(state.texture.format == V9X_RV280_TEXFMT_ARGB1555);
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE_TEXEL_ALPHA);
    resolved.format = V9X_RV280_TEXFMT_ARGB4444;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.key_pass == V9X_D3D_RV280_KEY_PASS_4444);
    CHECK(state.texture.format == V9X_RV280_TEXFMT_ARGB4444);
    resolved.format = V9X_RV280_TEXFMT_DEFAULT;
    resolved.bytes_per_pixel = 4ul;
    resolved.pitch_bytes = 256ul;
    resolved.key = 0xff00ff00ul;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.key_pass == V9X_D3D_RV280_KEY_PASS_8888);
    CHECK(state.key_record == V9X_D3D_RV280_KEY_RECORD(0x0000ff00ul));
    CHECK(builds(&state));
    /* XRGB8888 is keyed in its spare byte and sampled as ARGB8888; unblended
     * and untested, its alpha is the texel's alone, as for RGB565. */
    resolved.format = V9X_RV280_TEXFMT_XRGB8888;
    resolved.has_alpha = 0;
    CHECK(map(&draw, &resolved, 0ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(state.key_pass == V9X_D3D_RV280_KEY_PASS_XRGB);
    CHECK(state.texture.format == V9X_RV280_TEXFMT_DEFAULT);
    CHECK(state.combine == V9X_RV280_COMBINE_MODULATE_TEXEL_ALPHA);
    CHECK(builds(&state));
}

/* Everything together, as a typical game draw, at 32 bpp. */
static void test_full(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_RV280_STATE state;
    V9X_D3D_RV280_TEXTURE resolved;

    base_draw(&draw);
    draw.target.format = V9X_R3D_FORMAT_XRGB8888;
    draw.target.pitch = 3200ul;
    base_depth(&draw);
    base_texture(&draw, &resolved);
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATER;
    draw.fog_enable = 1ul;
    draw.specular_enable = 1ul;
    CHECK(map(&draw, &resolved, 2ul, &state) == V9X_D3D_RV280_REFUSE_NONE);
    CHECK(builds(&state));
}

unsigned int v9x_run_d3d_rv280_map_tests(void)
{
    failures = 0u;
    test_target();
    test_refusals();
    test_depth();
    test_alpha_and_blend();
    test_texture();
    test_key_texels();
    test_color_key();
    test_full();
    return failures;
}
