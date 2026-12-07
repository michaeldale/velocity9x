/*
 * d3d_nv34_map.c: the neutral draw to the GeForce FX 5200's builder
 * state, and its refusals.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/r3d_abi.h"
#include "../../src/display32/d3d/d3d_nv34_map.h"

static unsigned int failures;

#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

static int surface_object;
static int texture_object;

/* A plain 16 bpp draw: 640x480 at 1 MiB, Gouraud, nothing else. */
static void base_draw(V9X_R3D_DRAW *draw)
{
    memset(draw, 0, sizeof(*draw));
    draw->target.offset = 0x00100000ul;
    draw->target.pitch = 1280ul;
    draw->target.width = 640ul;
    draw->target.height = 480ul;
    draw->target.format = V9X_R3D_FORMAT_RGB565;
    draw->target.object = &surface_object;
    draw->shade_mode = V9X_R3D_SHADE_GOURAUD;
}

static void base_texture(V9X_D3D_NV34_TEXTURE *texture)
{
    texture->format = V9X_NV34_3D_TEXFMT_A8R8G8B8;
    texture->has_alpha = 1;
    texture->width = 64ul;
    texture->height = 32ul;
    texture->offset = 0x00400000ul;
    texture->has_key = 0;
    texture->levels = 1ul;
}

static void test_target_and_depth(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_NV34_STATE state;

    base_draw(&draw);
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.target.bytes_per_pixel == 2ul &&
          state.target.colour_offset == 0x00100000ul &&
          state.target.pitch_bytes == 1280ul &&
          state.target.width == 640ul && state.target.height == 480ul);
    CHECK(state.depth_test == 0ul && state.target.depth_offset == 0ul);
    CHECK(state.depth_func == 0x207ul);  /* ALWAYS when off */
    CHECK(state.key.colour_op == V9X_NV34_FFP_DIFFUSE &&
          state.key.alpha_op == V9X_NV34_FFP_DIFFUSE &&
          state.textured == 0ul && state.flat == 0ul);

    draw.target.format = V9X_R3D_FORMAT_XRGB8888;
    draw.target.pitch = 2560ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.target.bytes_per_pixel == 4ul);
    draw.target.format = V9X_R3D_FORMAT_XRGB1555;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TARGET);

    /* Z16 with R5G6B5, its own pitch; LESSEQUAL is 203h. */
    base_draw(&draw);
    draw.depth.object = &surface_object;
    draw.depth.offset = 0x00200000ul;
    draw.depth.pitch = 1344ul;
    draw.depth_enable = 1ul;
    draw.depth_write = 1ul;
    draw.depth_func = V9X_R3D_CMP_LESSEQUAL;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 2ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.depth_test == 1ul && state.depth_write == 1ul &&
          state.depth_func == 0x203ul);
    CHECK(state.target.depth_offset == 0x00200000ul &&
          state.target.depth_pitch_bytes == 1344ul);

    CHECK(state.target.depth_bytes_per_pixel == 2ul);

    /* Z16 and the 32-bit Z24S8 cell under either target; no other. */
    draw.target.format = V9X_R3D_FORMAT_XRGB8888;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 2ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.target.bytes_per_pixel == 4ul &&
          state.target.depth_bytes_per_pixel == 2ul);
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 4ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.target.depth_bytes_per_pixel == 4ul);
    draw.target.format = V9X_R3D_FORMAT_RGB565;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 4ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.target.bytes_per_pixel == 2ul &&
          state.target.depth_bytes_per_pixel == 4ul);
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 3ul, &state) ==
          V9X_D3D_NV34_REFUSE_DEPTH_SURFACE);
    draw.depth_func = 9ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 2ul, &state) ==
          V9X_D3D_NV34_REFUSE_DEPTH_FUNC);

    /* Depth bound but disabled: no test, no offset. */
    draw.depth_func = V9X_R3D_CMP_LESS;
    draw.depth_enable = 0ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 2ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.depth_test == 0ul && state.target.depth_offset == 0ul);
}

static void test_refusals(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_NV34_STATE state;

    base_draw(&draw);
    draw.explicit_state = 1ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_EXPLICIT);
    base_draw(&draw);
    draw.shade_mode = 3ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_SHADE);
    draw.shade_mode = V9X_R3D_SHADE_FLAT;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.flat == 1ul);
    base_draw(&draw);
    draw.stencil.enable = 1ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_STENCIL);
    CHECK(v9x_d3d_nv34_map_draw(0, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_STATE);
}

static void test_blend_alpha_fog(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_NV34_STATE state;
    v9x_u32 code;
    union {
        float f;
        v9x_u32 u;
    } half;

    base_draw(&draw);
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATER;
    draw.alpha_ref = 0x180ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.blend == 1ul && state.src_blend == 0x302ul &&
          state.dst_blend == 0x303ul);
    CHECK(state.alpha_test == 1ul && state.alpha_func == 0x204ul &&
          state.alpha_ref == 0x80ul);

    CHECK(v9x_d3d_nv34_factor(V9X_R3D_BLEND_ZERO, &code) && code == 0ul);
    CHECK(v9x_d3d_nv34_factor(V9X_R3D_BLEND_DESTCOLOR, &code) &&
          code == 0x306ul);
    CHECK(v9x_d3d_nv34_factor(V9X_R3D_BLEND_SRCALPHASAT, &code) &&
          code == 0x308ul);
    draw.src_blend = 12ul;          /* BOTHSRCALPHA */
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_BLEND);
    draw.src_blend = V9X_R3D_BLEND_ONE;
    draw.alpha_func = 0ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_ALPHA_FUNC);

    /* Fog: from set 7, the colour's channels as floats; specular. */
    base_draw(&draw);
    draw.fog_enable = 1ul;
    draw.fog_color = 0x00ff8000ul;
    draw.specular_enable = 1ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key.fog == 1ul &&
          state.key.fog_source == V9X_NV34_FFP_FOG_TEX7 &&
          state.key.specular == 1ul);
    CHECK(state.key.fog_colour[0] == 0x3f800000ul &&
          state.key.fog_colour[2] == 0ul &&
          state.key.fog_colour[3] == 0x3f800000ul);
    half.u = state.key.fog_colour[1];
    CHECK(half.f > 0.50f && half.f < 0.51f);
}

static void test_texture(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_NV34_STATE state;
    V9X_D3D_NV34_TEXTURE texture;

    base_draw(&draw);
    base_texture(&texture);
    draw.texture.object = &texture_object;
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    draw.texture.min_filter = V9X_R3D_FILTER_LINEAR;
    draw.texture.mag_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture.address = V9X_R3D_ADDRESS_WRAP;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.textured == 1ul && state.texture.offset == 0x00400000ul &&
          state.texture.format == V9X_NV34_3D_TEXFMT_A8R8G8B8 &&
          state.texture.width == 64ul && state.texture.height == 32ul &&
          state.texture.levels == 1ul && state.texture.pitch_bytes == 0ul);
    /* MAG nearest in 24, MIN linear in 16, 2000h. */
    CHECK(state.texture.filter == 0x01022000ul);
    CHECK(state.texture.wrap == V9X_NV34_3D_WRAP_REPEAT);
    CHECK(state.key.colour_op == V9X_NV34_FFP_MODULATE &&
          state.key.alpha_op == V9X_NV34_FFP_TEXTURE);

    /* Without alpha MODULATE keeps the vertex's; alpha_diffuse does
     * everywhere. */
    texture.has_alpha = 0;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key.alpha_op == V9X_NV34_FFP_DIFFUSE);
    texture.has_alpha = 1;
    draw.texture.op = V9X_R3D_TEXOP_DECAL;
    draw.texture.alpha_diffuse = 1ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key.colour_op == V9X_NV34_FFP_TEXTURE &&
          state.key.alpha_op == V9X_NV34_FFP_DIFFUSE);
    draw.texture.alpha_diffuse = 0ul;

    draw.texture.op = V9X_R3D_TEXOP_MODULATEALPHA;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key.alpha_op == V9X_NV34_FFP_MODULATE);
    draw.texture.op = V9X_R3D_TEXOP_DECALALPHA;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key.colour_op == V9X_NV34_FFP_BLEND_TEXTURE_ALPHA &&
          state.key.alpha_op == V9X_NV34_FFP_DIFFUSE);
    draw.texture.op = V9X_R3D_TEXOP_ADD;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key.colour_op == V9X_NV34_FFP_ADD);
    draw.texture.op = V9X_R3D_TEXOP_DECALMASK;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TEXTURE_OP);
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;

    /* On one level mip filters draw as their texel filter; mirror and
     * clamp. */
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    draw.texture.mag_filter = V9X_R3D_FILTER_LINEAR;
    draw.texture.address = V9X_R3D_ADDRESS_MIRROR;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.texture.filter == V9X_NV34_3D_FILTER_LINEAR &&
          state.texture.levels == 1ul);
    CHECK(state.texture.wrap == 0x00020202ul);

    /* On a chain they read it with the GL mip codes; a plain min filter
     * reads level 0 alone, and the mag filter has no mip code. */
    texture.levels = 7ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.texture.filter == 0x02062000ul &&
          state.texture.levels == 7ul);
    draw.texture.min_filter = V9X_R3D_FILTER_MIPNEAREST;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.texture.filter == 0x02032000ul);
    /* MIPLINEAR is bilinear within the nearest level (LINEAR_MIPMAP_
     * NEAREST), LINEARMIPNEAREST point between two (boot 37's ChainLin). */
    draw.texture.min_filter = V9X_R3D_FILTER_MIPLINEAR;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.texture.filter == 0x02042000ul);
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPNEAREST;
    draw.texture.mag_filter = V9X_R3D_FILTER_LINEARMIPNEAREST;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.texture.filter == 0x01052000ul);
    draw.texture.min_filter = V9X_R3D_FILTER_LINEAR;
    draw.texture.mag_filter = V9X_R3D_FILTER_LINEAR;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.texture.filter == V9X_NV34_3D_FILTER_LINEAR &&
          state.texture.levels == 1ul);
    texture.levels = 1ul;
    draw.texture.address = V9X_R3D_ADDRESS_CLAMP;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.texture.wrap == V9X_NV34_3D_WRAP_CLAMP_EDGE);

    /* Refusals. */
    draw.texture.address = V9X_R3D_ADDRESS_BORDER;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TEXTURE_ADDRESS);
    draw.texture.address = V9X_R3D_ADDRESS_WRAP;
    draw.texture.wrap_u = 1ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TEXTURE_ADDRESS);
    draw.texture.wrap_u = 0ul;
    draw.texture.wrap_v = 1ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TEXTURE_ADDRESS);
    draw.texture.wrap_v = 0ul;
    /* wrap_either, the ViRGE's tiling flag a DDI 8 context sets, is not
     * cylindrical wrapping (boot 43). */
    draw.texture.wrap_either = 1ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    draw.texture.wrap_either = 0ul;
    draw.texture.min_filter = 9ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TEXTURE_FILTER);
    draw.texture.min_filter = V9X_R3D_FILTER_NEAREST;
    texture.width = 48ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TEXTURE_SHAPE);
    texture.width = 64ul;
    texture.has_key = 1;
    draw.color_key_enable = 0ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key_draw == 0ul && state.alpha_test == 0ul);
    texture.format = V9X_D3D_NV34_TEXTURE_UNKNOWN;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TEXTURE_FORMAT);
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TEXTURE_FORMAT);
}

static void test_key_texels(void)
{
    /* R5G6B5 to A1R5G5B5: green's low bit goes, alpha 0 on the key. */
    CHECK(v9x_d3d_nv34_key_format(V9X_NV34_3D_TEXFMT_R5G6B5) ==
          V9X_NV34_3D_TEXFMT_A1R5G5B5);
    CHECK(v9x_d3d_nv34_key_format(V9X_NV34_3D_TEXFMT_X8R8G8B8) ==
          V9X_NV34_3D_TEXFMT_A8R8G8B8);
    CHECK(v9x_d3d_nv34_key_format(V9X_NV34_3D_TEXFMT_A4R4G4B4) ==
          V9X_NV34_3D_TEXFMT_A4R4G4B4);
    CHECK(v9x_d3d_nv34_key_texel(V9X_NV34_3D_TEXFMT_R5G6B5, 0xf81ful,
                                 0xf81ful) == 0x7c1ful);
    CHECK(v9x_d3d_nv34_key_texel(V9X_NV34_3D_TEXFMT_R5G6B5, 0xf81ful,
                                 0x07e0ul) == 0x83e0ul);
    CHECK(v9x_d3d_nv34_key_texel(V9X_NV34_3D_TEXFMT_R5G6B5, 0xf81ful,
                                 0xfffful) == 0xfffful);
    /* A1R5G5B5 compares the colour bits only (V9XDDP's ColorKeyHalves:
     * alpha set on the texel, not on the key). */
    CHECK(v9x_d3d_nv34_key_texel(V9X_NV34_3D_TEXFMT_A1R5G5B5, 0x7c1ful,
                                 0xfc1ful) == 0x7c1ful);
    CHECK(v9x_d3d_nv34_key_texel(V9X_NV34_3D_TEXFMT_A1R5G5B5, 0x7c1ful,
                                 0x83e0ul) == 0x83e0ul);
    CHECK(v9x_d3d_nv34_key_texel(V9X_NV34_3D_TEXFMT_A4R4G4B4, 0x0f0ful,
                                 0x8f0ful) == 0x0f0ful);
    CHECK(v9x_d3d_nv34_key_texel(V9X_NV34_3D_TEXFMT_X8R8G8B8, 0x00ff00fful,
                                 0x12ff00fful) == 0x00ff00fful);
    CHECK(v9x_d3d_nv34_key_texel(V9X_NV34_3D_TEXFMT_X8R8G8B8, 0x00ff00fful,
                                 0x0000ff00ul) == 0xff00ff00ul);
    CHECK(v9x_d3d_nv34_key_texel(V9X_NV34_3D_TEXFMT_A8R8G8B8, 0x00ff00fful,
                                 0x8000ff00ul) == 0x8000ff00ul);
}

static void test_key_draw(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_NV34_STATE state;
    V9X_D3D_NV34_TEXTURE texture;
    v9x_u32 greater;

    (void)v9x_d3d_nv34_compare(V9X_R3D_CMP_GREATER, &greater);
    base_draw(&draw);
    base_texture(&texture);
    texture.format = V9X_NV34_3D_TEXFMT_R5G6B5;
    texture.has_alpha = 0;
    texture.has_key = 1;
    texture.key = 0xf81ful;
    draw.texture.object = &texture_object;
    draw.texture.op = V9X_R3D_TEXOP_COPY;
    draw.texture.min_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture.mag_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture.address = V9X_R3D_ADDRESS_WRAP;
    draw.color_key_enable = 1ul;

    /* COPY on R5G6B5: the keyed copy as A1R5G5B5, alpha test GREATER 0. */
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key_draw == 1ul && state.colour_key == 0xf81ful &&
          state.texture.format == V9X_NV34_3D_TEXFMT_A1R5G5B5 &&
          state.alpha_test == 1ul && state.alpha_func == greater &&
          state.alpha_ref == 0ul &&
          state.key.alpha_op == V9X_NV34_FFP_TEXTURE);

    /* MODULATE on a texture without alpha takes the vertex's alpha; keyed
     * it multiplies by the texel's, 1 outside the key. */
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key.alpha_op == V9X_NV34_FFP_MODULATE);

    /* An application test that fails 0 is kept; one that passes 0 is
     * refused. */
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATEREQUAL;
    draw.alpha_ref = 0x80ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.alpha_ref == 0x80ul && state.alpha_func != greater);
    draw.alpha_func = V9X_R3D_CMP_LESSEQUAL;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_COLOR_KEY);
    draw.alpha_test_enable = 0ul;

    /* On a texture with alpha a stage taking the vertex's alpha would
     * change unkeyed texels: refused. */
    texture.format = V9X_NV34_3D_TEXFMT_A8R8G8B8;
    texture.has_alpha = 1;
    draw.texture.op = V9X_R3D_TEXOP_DECALALPHA;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_COLOR_KEY);
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.texture.format == V9X_NV34_3D_TEXFMT_A8R8G8B8 &&
          state.key_draw == 1ul);

    /* DXT has no copy to key: refused keyed, drawn unkeyed in its own
     * format. */
    texture.format = V9X_NV34_3D_TEXFMT_DXT5;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_COLOR_KEY);
    draw.color_key_enable = 0ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.texture.format == V9X_NV34_3D_TEXFMT_DXT5 &&
          state.key_draw == 0ul);
    draw.color_key_enable = 1ul;
    texture.format = V9X_NV34_3D_TEXFMT_A8R8G8B8;

    /* Key enabled, no key on the texture: an ordinary draw. */
    texture.has_key = 0;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key_draw == 0ul && state.alpha_test == 0ul);
}

static void test_two_units(void)
{
    static const float pairs[6] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f };
    static int texture1_object;
    V9X_R3D_DRAW draw;
    V9X_D3D_NV34_STATE state;
    V9X_D3D_NV34_TEXTURE texture;
    V9X_D3D_NV34_TEXTURE texture1;

    base_draw(&draw);
    base_texture(&texture);
    base_texture(&texture1);
    texture1.format = V9X_NV34_3D_TEXFMT_R5G6B5;
    texture1.has_alpha = 0;
    texture1.width = 16ul;
    texture1.height = 16ul;
    texture1.offset = 0x00500000ul;
    draw.texture.object = &texture_object;
    draw.texture.min_filter = V9X_R3D_FILTER_LINEAR;
    draw.texture.mag_filter = V9X_R3D_FILTER_LINEAR;
    draw.texture.address = V9X_R3D_ADDRESS_WRAP;
    draw.texture.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    draw.texture1 = draw.texture;
    draw.texture1.object = &texture1_object;
    draw.texture1.address = V9X_R3D_ADDRESS_CLAMP;
    draw.texture1.min_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture1.color_op = V9X_R3D_COLOROP_ADD;
    draw.texture1.alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    draw.texcoords1 = pairs;

    /* Stage 0 MODULATE with the vertex's alpha, stage 1 ADD and alpha
     * MODULATE, each unit its own texture, filter and address. */
    CHECK(v9x_d3d_nv34_map_draw2(&draw, &texture, &texture1, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.textured == 1ul && state.textured1 == 1ul &&
          state.key.stage1 == 1ul);
    CHECK(state.key.colour_op == V9X_NV34_FFP_MODULATE &&
          state.key.alpha_op == V9X_NV34_FFP_DIFFUSE &&
          state.key.stage1_colour_op == V9X_NV34_FFP_ADD &&
          state.key.stage1_alpha_op == V9X_NV34_FFP_MODULATE);
    CHECK(state.texture.offset == 0x00400000ul &&
          state.texture.filter == V9X_NV34_3D_FILTER_LINEAR &&
          state.texture.wrap == V9X_NV34_3D_WRAP_REPEAT);
    CHECK(state.texture1.offset == 0x00500000ul &&
          state.texture1.format == V9X_NV34_3D_TEXFMT_R5G6B5 &&
          state.texture1.width == 16ul &&
          state.texture1.filter == 0x02012000ul &&
          state.texture1.wrap == V9X_NV34_3D_WRAP_CLAMP_EDGE);

    /* REPLACE and DECALALPHA; GL's BLEND has no op. */
    draw.texture.color_op = V9X_R3D_ABI_COLOROP_REPLACE;
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    draw.texture1.color_op = V9X_R3D_ABI_COLOROP_DECALALPHA;
    CHECK(v9x_d3d_nv34_map_draw2(&draw, &texture, &texture1, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.key.colour_op == V9X_NV34_FFP_TEXTURE &&
          state.key.alpha_op == V9X_NV34_FFP_TEXTURE &&
          state.key.stage1_colour_op == V9X_NV34_FFP_BLEND_TEXTURE_ALPHA);
    draw.texture1.color_op = V9X_R3D_ABI_COLOROP_BLEND;
    CHECK(v9x_d3d_nv34_map_draw2(&draw, &texture, &texture1, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TEXTURE_OP);
    draw.texture1.color_op = V9X_R3D_ABI_COLOROP_MODULATE;

    /* Unit 1's own refusals, a key on either unit, and pairs without a
     * resolved second texture or a second texture without pairs. */
    texture1.width = 12ul;
    CHECK(v9x_d3d_nv34_map_draw2(&draw, &texture, &texture1, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_TEXTURE_SHAPE);
    texture1.width = 16ul;
    texture1.has_key = 1;
    draw.color_key_enable = 1ul;
    CHECK(v9x_d3d_nv34_map_draw2(&draw, &texture, &texture1, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_COLOR_KEY);
    draw.color_key_enable = 0ul;
    texture1.has_key = 0;
    CHECK(v9x_d3d_nv34_map_draw(&draw, &texture, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_EXPLICIT);
    draw.texcoords1 = 0;
    CHECK(v9x_d3d_nv34_map_draw2(&draw, &texture, &texture1, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_EXPLICIT);
    draw.texture1.object = 0;
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    CHECK(v9x_d3d_nv34_map_draw2(&draw, &texture, 0, 0ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.textured1 == 0ul && state.key.stage1 == 0ul);
}

static void test_stencil(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_NV34_STATE state;
    v9x_u32 equal;

    (void)v9x_d3d_nv34_compare(V9X_R3D_CMP_EQUAL, &equal);
    base_draw(&draw);
    draw.depth.object = &surface_object;
    draw.depth.offset = 0x00200000ul;
    draw.depth.pitch = 2560ul;
    draw.stencil.enable = 1ul;
    draw.stencil.func = V9X_R3D_CMP_EQUAL;
    draw.stencil.ref = 0x101ul;
    draw.stencil.mask = 0xf0ul;
    draw.stencil.write_mask = 0x10fful;
    draw.stencil.fail = V9X_R3D_STENCILOP_KEEP;
    draw.stencil.zfail = V9X_R3D_STENCILOP_INCRSAT;
    draw.stencil.pass = V9X_R3D_STENCILOP_REPLACE;

    /* With the depth test off, the Z24S8 cell still bound. */
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 4ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.stencil.enable == 1ul && state.stencil.func == equal &&
          state.stencil.ref == 0x01ul && state.stencil.read_mask == 0xf0ul &&
          state.stencil.write_mask == 0xfful);
    CHECK(state.stencil.fail == V9X_NV34_3D_STENCIL_KEEP &&
          state.stencil.zfail == V9X_NV34_3D_STENCIL_INCR &&
          state.stencil.zpass == V9X_NV34_3D_STENCIL_REPLACE);
    CHECK(state.depth_test == 0ul &&
          state.target.depth_bytes_per_pixel == 4ul &&
          state.target.depth_offset == 0x00200000ul &&
          state.target.depth_pitch_bytes == 2560ul);

    /* The wrapping pair and INVERT, DECRSAT, ZERO. */
    draw.stencil.fail = V9X_R3D_STENCILOP_INCR;
    draw.stencil.zfail = V9X_R3D_STENCILOP_DECR;
    draw.stencil.pass = V9X_R3D_STENCILOP_INVERT;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 4ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.stencil.fail == V9X_NV34_3D_STENCIL_INCR_WRAP &&
          state.stencil.zfail == V9X_NV34_3D_STENCIL_DECR_WRAP &&
          state.stencil.zpass == V9X_NV34_3D_STENCIL_INVERT);
    draw.stencil.fail = V9X_R3D_STENCILOP_DECRSAT;
    draw.stencil.pass = V9X_R3D_STENCILOP_ZERO;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 4ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.stencil.fail == V9X_NV34_3D_STENCIL_DECR &&
          state.stencil.zpass == V9X_NV34_3D_STENCIL_ZERO);

    /* Refused on a Z16 cell, with no depth surface, or an unknown op. */
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 2ul, &state) ==
          V9X_D3D_NV34_REFUSE_STENCIL);
    draw.stencil.pass = 9ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 4ul, &state) ==
          V9X_D3D_NV34_REFUSE_STENCIL);
    draw.stencil.pass = V9X_R3D_STENCILOP_KEEP;
    draw.depth.object = 0;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 4ul, &state) ==
          V9X_D3D_NV34_REFUSE_STENCIL);

    /* Off: nothing stated. */
    draw.depth.object = &surface_object;
    draw.stencil.enable = 0ul;
    CHECK(v9x_d3d_nv34_map_draw(&draw, 0, 4ul, &state) ==
          V9X_D3D_NV34_REFUSE_NONE);
    CHECK(state.stencil.enable == 0ul);
}

unsigned int v9x_run_d3d_nv34_map_tests(void)
{
    failures = 0u;
    test_target_and_depth();
    test_refusals();
    test_blend_alpha_fog();
    test_texture();
    test_key_texels();
    test_key_draw();
    test_two_units();
    test_stencil();
    return failures;
}
