#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_vi_map.h"
#include "velocity9x/gfx9_standard.h"
#include "velocity9x/r3d_abi.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* The carve-out's high half and the heap's low half, as M-XP7053's. */
#define HEAP_HIGH 0xf4ul
#define HEAP_LOW  0x00100000ul

static int surface_object;
static int depth_object;
static int texture_object;

/* A 640x480 XRGB8888 target at the start of the heap, Gouraud, no depth,
 * no blend, no texture. */
static void base_draw(V9X_R3D_DRAW *draw)
{
    memset(draw, 0, sizeof(*draw));
    draw->target.offset = 0ul;
    draw->target.pitch = 2560ul;
    draw->target.width = 640ul;
    draw->target.height = 480ul;
    draw->target.format = V9X_R3D_FORMAT_XRGB8888;
    draw->target.object = &surface_object;
    draw->depth_func = V9X_R3D_CMP_LESSEQUAL;
    draw->src_blend = V9X_R3D_BLEND_ONE;
    draw->dst_blend = V9X_R3D_BLEND_ZERO;
    draw->alpha_func = V9X_R3D_CMP_ALWAYS;
    draw->shade_mode = V9X_R3D_SHADE_GOURAUD;
}

/* A 64x32 ARGB8888 texture, pitch 64 texels, 256-aligned. */
static void base_texture(V9X_R3D_DRAW *draw, V9X_D3D_VI_TEXTURE *texture)
{
    draw->texture.object = &texture_object;
    draw->texture.min_filter = V9X_R3D_FILTER_LINEAR;
    draw->texture.mag_filter = V9X_R3D_FILTER_LINEAR;
    draw->texture.op = V9X_R3D_TEXOP_MODULATE;
    draw->texture.address = V9X_R3D_ADDRESS_WRAP;
    draw->texture.wrap_u = 0ul;
    draw->texture.wrap_v = 0ul;
    draw->color_key_enable = 0ul;
    texture->format = V9X_VI_IMG_FORMAT_8_8_8_8;
    texture->has_alpha = 1ul;
    texture->width = 64ul;
    texture->height = 32ul;
    texture->pitch_texels = 64ul;
    texture->offset = 0x00200000ul;
    texture->has_key = 0ul;
    texture->key = 0ul;
    texture->levels = 1ul;
    texture->cube = 0ul;
    texture->snorm = 0ul;
    texture->volume = 0ul;
    texture->depth = 0ul;
}

static struct v9x_vi_d3d_ps built;

static v9x_u32 map(const V9X_R3D_DRAW *draw,
                   const V9X_D3D_VI_TEXTURE *texture, v9x_u32 depth_bytes,
                   struct v9x_vi_tl_draw *out, v9x_u32 *ps)
{
    return v9x_d3d_vi_map_draw(draw, texture, 0, HEAP_HIGH, HEAP_LOW,
                               depth_bytes, out, 0, ps, &built);
}

static v9x_u32 float_bits(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } converted;

    converted.value = value;
    return converted.bits;
}

static void test_target(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    /* XRGB8888: 8_8_8_8 linear aligned, the heap's address, alpha not
     * written, Direct3D pixel centres, the Gouraud PS. */
    base_draw(&draw);
    draw.target.offset = 0x00001000ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_low == HEAP_LOW + 0x00001000ul);
    CHECK(out.target_high == HEAP_HIGH);
    CHECK(out.format == V9X_VI_CB_FORMAT_8_8_8_8);
    CHECK(out.tile_mode_index == V9X_VI_TILE_LINEAR_ALIGNED);
    CHECK(out.pitch_pixels == 640ul);
    CHECK(out.height == 480ul);
    CHECK(out.target_mask == 0x7ul);
    CHECK(out.d3d_pixel_centres == 1ul);
    CHECK(out.depth_low == 0ul);
    CHECK(out.texture_low == 0ul);
    CHECK(ps == V9X_D3D_VI_PS_GOURAUD);

    /* RGB565: 5_6_5, every channel written. */
    base_draw(&draw);
    draw.target.format = V9X_R3D_FORMAT_RGB565;
    draw.target.pitch = 1280ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.format == V9X_VI_CB_FORMAT_5_6_5);
    CHECK(out.pitch_pixels == 640ul);
    CHECK(out.target_mask == 0xful);

    /* Refused: a 1555 target; rows not whole 64 bytes; an unaligned base;
     * a base the low half would carry out of; an explicit draw. */
    base_draw(&draw);
    draw.target.format = V9X_R3D_FORMAT_XRGB1555;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_TARGET);
    base_draw(&draw);
    draw.target.pitch = 2592ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_TARGET);
    base_draw(&draw);
    draw.target.offset = 0x80ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_TARGET);
    base_draw(&draw);
    draw.target.offset = 0xfff00000ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_TARGET);
    /* An explicit draw with an empty scissor. */
    base_draw(&draw);
    draw.explicit_state = 1ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_EXPLICIT);
}

/* A target whose rows are longer than it is wide is clipped at its width.
 * An 800x600 flip chain has 832-pixel rows and its Z buffer 800: drawn to
 * the row's end, x 800-831 wrote depth into the next tile row's x 0-31
 * (M-JJN1ZZ, 2026-12-24). An explicit draw keeps its own rectangle. */
static void test_target_padding(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    base_draw(&draw);
    draw.target.width = 800ul;
    draw.target.height = 600ul;
    draw.target.pitch = 3328ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.pitch_pixels == 832ul);
    CHECK(out.scissor_left == 0ul && out.scissor_top == 0ul);
    CHECK(out.scissor_right == 800ul && out.scissor_bottom == 600ul);

    draw.explicit_state = 1ul;
    draw.scissor_left = 8ul;
    draw.scissor_top = 16ul;
    draw.scissor_right = 600ul;
    draw.scissor_bottom = 400ul;
    draw.write_mask = V9X_D3D_VI_WRITE_RED;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.scissor_left == 8ul && out.scissor_right == 600ul);

    /* Rows as long as the target is wide need no scissor of their own. */
    base_draw(&draw);
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.scissor_right == 0ul);
}

/* The render interface's explicit draws: the scissor carried, the write
 * mask to CB_TARGET_MASK's B, G, R bits, none written as no mask at all;
 * a scissor outside the target, a second unit or CPU levels refused. */
static void test_explicit(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    base_draw(&draw);
    draw.explicit_state = 1ul;
    draw.scissor_left = 8ul;
    draw.scissor_top = 16ul;
    draw.scissor_right = 600ul;
    draw.scissor_bottom = 400ul;
    draw.write_mask = V9X_D3D_VI_WRITE_RED | V9X_D3D_VI_WRITE_GREEN |
                      V9X_D3D_VI_WRITE_BLUE;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.scissor_left == 8ul && out.scissor_top == 16ul);
    CHECK(out.scissor_right == 600ul && out.scissor_bottom == 400ul);
    CHECK(out.target_mask == 0x7ul && out.target_mask_none == 0ul);
    draw.write_mask = V9X_D3D_VI_WRITE_RED;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask == V9X_D3D_VI_CB_MASK_R);
    draw.write_mask = 0ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask_none == 1ul);
    /* RGB565 keeps its fourth bit; only B, G, R decide. */
    draw.target.format = V9X_R3D_FORMAT_RGB565;
    draw.target.pitch = 1280ul;
    draw.write_mask = V9X_D3D_VI_WRITE_BLUE;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask == (V9X_D3D_VI_CB_MASK_B | 0x8ul));
    CHECK(out.target_mask_none == 0ul);

    base_draw(&draw);
    draw.explicit_state = 1ul;
    draw.scissor_right = 641ul;
    draw.scissor_bottom = 480ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_EXPLICIT);
    draw.scissor_right = 640ul;
    base_texture(&draw, &texture);
    draw.texture.levels = (void *)&texture;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_EXPLICIT);
    draw.texture.levels = 0;
    draw.texture1.object = &texture_object;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_EXPLICIT);
}

static void test_depth(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    /* Z16, Direct3D's functions less one, its own pitch, rows padded to
     * the 8-row tile. */
    base_draw(&draw);
    draw.depth_enable = 1ul;
    draw.depth_write = 1ul;
    draw.depth_func = V9X_R3D_CMP_LESS;
    draw.depth.object = &depth_object;
    draw.depth.offset = 0x00400000ul;
    draw.depth.pitch = 1280ul;
    draw.target.height = 475ul;
    draw.depth.height = 475ul;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.depth_low == HEAP_LOW + 0x00400000ul);
    CHECK(out.depth_high == HEAP_HIGH);
    CHECK(out.depth_func == V9X_VI_ZFUNC_LESS);
    CHECK(out.depth_write == 1ul);
    CHECK(out.depth_pitch == 640ul);
    CHECK(out.depth_height == 480ul);
    draw.depth_func = V9X_R3D_CMP_ALWAYS;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.depth_func == V9X_VI_ZFUNC_ALWAYS);

    /* Depth off, or no buffer: none bound. */
    draw.depth_enable = 0ul;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.depth_low == 0ul);

    /* A Z24 in a 32-bit cell: its pitch in pixels is a quarter of the
     * bytes, and depth_32 says which. */
    draw.depth_enable = 1ul;
    CHECK(out.depth_32 == 0ul);
    draw.depth.pitch = 2560ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.depth_32 == 1ul);
    CHECK(out.depth_pitch == 640ul);
    CHECK(out.depth_height == 480ul);
    /* Refused at 4 bytes: a pitch not whole 8-pixel tiles of 32 bytes, a
     * pitch narrower than the target. */
    draw.depth.pitch = 2576ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_DEPTH_SURFACE);
    draw.depth.pitch = 1280ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_DEPTH_SURFACE);

    /* Refused: a cell of another size, a pitch not whole tiles, a buffer
     * smaller than the target, a function out of range. */
    CHECK(map(&draw, 0, 3ul, &out, &ps) == V9X_D3D_VI_REFUSE_DEPTH_SURFACE);
    draw.depth.pitch = 1288ul;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_DEPTH_SURFACE);
    draw.depth.pitch = 1280ul;
    draw.depth.height = 400ul;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_DEPTH_SURFACE);
    draw.depth.height = 475ul;
    draw.depth_func = 9ul;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_DEPTH_FUNC);
}

static void test_texture(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    /* MODULATE, wrap, bilinear: the modulate PS and its VGPRs, the
     * texture at the heap's address. */
    base_draw(&draw);
    base_texture(&draw, &texture);
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_MODULATE);
    CHECK(out.ps_vgprs == 12ul);
    CHECK(out.texture_low == HEAP_LOW + 0x00200000ul);
    CHECK(out.texture_high == HEAP_HIGH);
    CHECK(out.texture_width == 64ul && out.texture_height == 32ul);
    CHECK(out.texture_pitch == 64ul);
    CHECK(out.texture_format == V9X_VI_IMG_FORMAT_8_8_8_8);
    CHECK(out.texture_tile_mode_index == V9X_VI_TILE_LINEAR_ALIGNED);
    CHECK(out.texture_bilinear == 1ul);
    CHECK(out.texture_address == V9X_VI_TEX_ADDRESS_WRAP);

    /* DECAL and COPY replace; MODULATEALPHA modulates; point filters;
     * mirror and clamp; RGB565. */
    draw.texture.op = V9X_R3D_TEXOP_DECAL;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_TEXTURE);
    CHECK(out.ps_vgprs == 8ul);
    draw.texture.op = V9X_R3D_TEXOP_COPY;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_TEXTURE);
    draw.texture.op = V9X_R3D_TEXOP_MODULATEALPHA;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_MODULATE);
    draw.texture.mag_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture.min_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture.address = V9X_R3D_ADDRESS_MIRROR;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_bilinear == 0ul);
    CHECK(out.texture_address == V9X_VI_TEX_ADDRESS_MIRROR);
    draw.texture.address = V9X_R3D_ADDRESS_CLAMP;
    texture.format = V9X_VI_IMG_FORMAT_5_6_5;
    texture.has_alpha = 0ul;
    texture.pitch_texels = 64ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_address == V9X_VI_TEX_ADDRESS_CLAMP);
    CHECK(out.texture_format == V9X_VI_IMG_FORMAT_5_6_5);

    /* Refused: an unknown format; rows not whole 64 bytes (16 texels of
     * 565 are 32); an unaligned base; ADD; border addressing; WRAPU. */
    base_draw(&draw);
    base_texture(&draw, &texture);
    texture.format = V9X_D3D_VI_TEXTURE_UNKNOWN;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) ==
          V9X_D3D_VI_REFUSE_TEXTURE_FORMAT);
    base_texture(&draw, &texture);
    texture.format = V9X_VI_IMG_FORMAT_5_6_5;
    texture.width = 16ul;
    texture.pitch_texels = 16ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) ==
          V9X_D3D_VI_REFUSE_TEXTURE_SHAPE);
    base_texture(&draw, &texture);
    texture.offset = 0x00200040ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) ==
          V9X_D3D_VI_REFUSE_TEXTURE_SHAPE);
    base_texture(&draw, &texture);
    draw.texture.op = V9X_R3D_TEXOP_ADD;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) ==
          V9X_D3D_VI_REFUSE_TEXTURE_OP);
    /* BORDER is drawn since slice 5f3 (test_sampler9); an undefined
     * address is still refused. */
    base_texture(&draw, &texture);
    draw.texture.address = 0ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) ==
          V9X_D3D_VI_REFUSE_TEXTURE_ADDRESS);
    base_texture(&draw, &texture);
    draw.texture.wrap_u = 1ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) ==
          V9X_D3D_VI_REFUSE_TEXTURE_ADDRESS);
    base_texture(&draw, &texture);
    draw.texture.mag_filter = 0ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) ==
          V9X_D3D_VI_REFUSE_TEXTURE_FILTER);
}

/* A chain: the minification filter's mip filter over its levels; one
 * level, or a filter without one, samples level 0 alone. */
static void test_mips(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    base_draw(&draw);
    base_texture(&draw, &texture);
    texture.levels = 7ul;
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_last_level == 6ul && out.texture_base_level == 0ul);
    CHECK(out.texture_mip_filter == V9X_VI_MIP_FILTER_LINEAR);
    CHECK(out.texture_bilinear == 1ul);
    draw.texture.min_filter = V9X_R3D_FILTER_MIPNEAREST;
    draw.texture.mag_filter = V9X_R3D_FILTER_NEAREST;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_mip_filter == V9X_VI_MIP_FILTER_POINT);
    CHECK(out.texture_bilinear == 0ul);
    draw.texture.min_filter = V9X_R3D_FILTER_LINEAR;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_last_level == 0ul);
    CHECK(out.texture_mip_filter == V9X_VI_MIP_FILTER_NONE);
    texture.levels = 1ul;
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_last_level == 0ul);
    CHECK(out.texture_mip_filter == V9X_VI_MIP_FILTER_NONE);
}

/* Specular, on by default under DirectX 5 and 6: each PS's specular
 * variant and its VGPRs. */
static void test_specular(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    base_draw(&draw);
    draw.specular_enable = 1ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_GOURAUD_SPECULAR);
    CHECK(out.ps_vgprs == 12ul);
    base_texture(&draw, &texture);
    draw.texture.op = V9X_R3D_TEXOP_COPY;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_TEXTURE_SPECULAR);
    CHECK(out.ps_vgprs == 12ul);
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_MODULATE_SPECULAR);
    CHECK(out.ps_vgprs == 16ul);
}

/* Blending: Direct3D's factors to CB_BLEND0_CONTROL's, the colour's and
 * the alpha's alike; the destination-alpha factors are refused, as on
 * Cedar (an XRGB target has no alpha to read). */
static void test_blend(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    base_draw(&draw);
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control == 0ul);
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control == 0x45040504ul);
    draw.src_blend = V9X_R3D_BLEND_DESTCOLOR;
    draw.dst_blend = V9X_R3D_BLEND_ZERO;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control == v9x_vi_3d_blend(V9X_VI_BLEND_DST_COLOR,
                                               V9X_VI_BLEND_ZERO));
    draw.src_blend = V9X_R3D_BLEND_SRCALPHASAT;
    draw.dst_blend = V9X_R3D_BLEND_ONE;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    draw.dst_blend = V9X_R3D_BLEND_SRCALPHASAT;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_BLEND);
    /* 5f1: no target here keeps alpha (XRGB8888's is written off, RGB565
     * has none), so a destination alpha is Direct3D's 1 for such a
     * target: DESTALPHA is ONE, INVDESTALPHA ZERO. */
    draw.src_blend = V9X_R3D_BLEND_DESTALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVDESTALPHA;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control == v9x_vi_3d_blend(V9X_VI_BLEND_ONE,
                                               V9X_VI_BLEND_ZERO));
    /* An A8R8G8B8 target keeps its alpha (target_alpha): the factors read
     * it, CB_BLEND's DST_ALPHA (6) and ONE_MINUS_DST_ALPHA (7), Mesa's
     * sid.h V_028780_BLEND_*. */
    draw.target_alpha = 1ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control == v9x_vi_3d_blend(0x06ul, 0x07ul));
    CHECK(out.blend_control == v9x_vi_3d_blend(
                                   V9X_VI_BLEND_DST_ALPHA,
                                   V9X_VI_BLEND_ONE_MINUS_DST_ALPHA));
    draw.target_alpha = 0ul;
    /* BOTHSRCALPHA as the source sets both, the destination ignored;
     * BOTHINVSRCALPHA the inverse pair; neither is a destination. */
    draw.src_blend = V9X_R3D_BLEND_BOTHSRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_ONE;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control ==
          v9x_vi_3d_blend(V9X_VI_BLEND_SRC_ALPHA,
                          V9X_VI_BLEND_ONE_MINUS_SRC_ALPHA));
    draw.src_blend = V9X_R3D_BLEND_BOTHINVSRCALPHA;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control ==
          v9x_vi_3d_blend(V9X_VI_BLEND_ONE_MINUS_SRC_ALPHA,
                          V9X_VI_BLEND_SRC_ALPHA));
    draw.src_blend = V9X_R3D_BLEND_ONE;
    draw.dst_blend = V9X_R3D_BLEND_BOTHSRCALPHA;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_BLEND);
    /* BLENDFACTOR: the constant colour, a D3DCOLOR (A R G B) put in the
     * CB's channels in memory order, B G R A, as the PS exports. */
    draw.src_blend = V9X_R3D_BLEND_BLENDFACTOR;
    draw.dst_blend = V9X_R3D_BLEND_INVBLENDFACTOR;
    draw.blend_factor = 0x80ff4000ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control ==
          v9x_vi_3d_blend(V9X_VI_BLEND_CONSTANT_COLOR,
                          V9X_VI_BLEND_ONE_MINUS_CONSTANT_COLOR));
    CHECK(out.blend_constant == 1ul);
    CHECK(out.blend_red == float_bits(0.0f));
    CHECK(out.blend_green == float_bits(64.0f / 255.0f));
    CHECK(out.blend_blue == float_bits(1.0f));
    CHECK(out.blend_alpha == float_bits(128.0f / 255.0f));
    /* Without the factor in either place, no constant is stated. */
    draw.src_blend = V9X_R3D_BLEND_ONE;
    draw.dst_blend = V9X_R3D_BLEND_ONE;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_constant == 0ul);
    /* BLENDOP: 0 and ADD add; SUBTRACT is source less destination,
     * REVSUBTRACT the reverse; MIN and MAX take the factors as ONE, as
     * Direct3D ignores them; a value past MAX is refused. */
    draw.blend_op = V9X_R3D_BLENDOP_ADD;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control == v9x_vi_3d_blend(V9X_VI_BLEND_ONE,
                                               V9X_VI_BLEND_ONE));
    draw.blend_op = V9X_R3D_BLENDOP_SUBTRACT;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control ==
          (v9x_vi_3d_blend(V9X_VI_BLEND_ONE, V9X_VI_BLEND_ONE) |
           V9X_VI_BLEND_COMB(V9X_VI_BLEND_FCN_SRC_MINUS_DST)));
    draw.blend_op = V9X_R3D_BLENDOP_REVSUBTRACT;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control ==
          (v9x_vi_3d_blend(V9X_VI_BLEND_ONE, V9X_VI_BLEND_ONE) |
           V9X_VI_BLEND_COMB(V9X_VI_BLEND_FCN_DST_MINUS_SRC)));
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_DESTCOLOR;
    draw.blend_op = V9X_R3D_BLENDOP_MIN;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control ==
          (v9x_vi_3d_blend(V9X_VI_BLEND_ONE, V9X_VI_BLEND_ONE) |
           V9X_VI_BLEND_COMB(V9X_VI_BLEND_FCN_MIN)));
    draw.blend_op = V9X_R3D_BLENDOP_MAX;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control ==
          (v9x_vi_3d_blend(V9X_VI_BLEND_ONE, V9X_VI_BLEND_ONE) |
           V9X_VI_BLEND_COMB(V9X_VI_BLEND_FCN_MAX)));
    draw.blend_op = V9X_R3D_BLENDOP_MAX + 1ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_BLEND);
    /* Blending off, the op is not read. */
    draw.blend_enable = 0ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.blend_control == 0ul);
}

/*
 * 5f2's depth bias: with a depth buffer bound and either bias nonzero,
 * the PA's polygon offset - the slope scale times 16 (radeonsi's), the
 * constant bias (Direct3D's, in depth units) times 2^bits, as measured
 * on the Oland - and the DB format's negated bit count.
 * Neither bias, or no buffer: no offset.
 */
static void test_depth_bias(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    base_draw(&draw);
    draw.depth_enable = 1ul;
    draw.depth_write = 1ul;
    draw.depth_func = V9X_R3D_CMP_LESS;
    draw.depth.object = &depth_object;
    draw.depth.offset = 0x00400000ul;
    draw.depth.pitch = 1280ul;
    draw.depth.height = 480ul;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.poly_offset == 0ul);
    draw.depth_bias = float_bits(0.0078125f);
    draw.slope_bias = float_bits(2.0f);
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.poly_offset == 1ul);
    CHECK(out.poly_scale == float_bits(32.0f));
    CHECK(out.poly_units == float_bits(0.0078125f * 65536.0f));
    CHECK(out.poly_db_bits == 0xf0ul);
    draw.depth.pitch = 2560ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.poly_units == float_bits(0.0078125f * 16777216.0f));
    CHECK(out.poly_db_bits == 0xe8ul);
    /* The slope alone is enough; a negative bias pulls nearer. */
    draw.depth_bias = float_bits(-0.0078125f);
    draw.slope_bias = 0ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.poly_offset == 1ul && out.poly_scale == float_bits(0.0f));
    CHECK(out.poly_units == float_bits(-0.0078125f * 16777216.0f));
    /* No buffer bound: nothing to offset. */
    draw.depth_enable = 0ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.poly_offset == 0ul);
}

/* 5f2's mip LOD bias: the sampler's float as the S#'s LOD_BIAS, signed
 * 5.8 fixed point in bits 13:0 of its third word, clamped to [-16, 16]
 * as radeonsi clamps it. */
static void test_lod_bias(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw unit;
    v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];

    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.texture.op = 0ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_lod_bias == 0ul);
    draw.texture.lod_bias = float_bits(-1.5f);
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_lod_bias == 0x3e80ul);
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK((sharps[10] & 0x3ffful) == 0x3e80ul);
    draw.texture.lod_bias = float_bits(2.25f);
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_lod_bias == 0x0240ul);
    draw.texture.lod_bias = float_bits(40.0f);
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_lod_bias == 0x1000ul);
    draw.texture.lod_bias = float_bits(-40.0f);
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_lod_bias == 0x3000ul);
}

/*
 * 5f3's sampler state: U and V apart (address_u, address_v, 0 for the
 * combined address), MIRRORONCE and BORDER; the anisotropy as the S#'s
 * ratio code (2x 1 .. 16x 4, a ratio between powers rounded down); a
 * border colour of transparent black, opaque black or opaque white as
 * its preset type, any other as REGISTER with the colour kept for the
 * engine's table, and none at all unless an axis borders.
 */
static void test_sampler9(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw unit;

    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.texture.op = 0ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_address == V9X_VI_TEX_ADDRESS_WRAP &&
          unit.texture_address_v_set == 0ul && unit.texture_aniso == 0ul &&
          unit.texture_border_type == 0ul);

    draw.texture.address_u = V9X_R3D_ADDRESS_MIRRORONCE;
    draw.texture.address_v = V9X_R3D_ADDRESS_BORDER;
    draw.texture.border = 0xffffffff;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_address == V9X_VI_TEX_ADDRESS_MIRROR_ONCE);
    CHECK(unit.texture_address_v_set == 1ul &&
          unit.texture_address_v == V9X_VI_TEX_ADDRESS_BORDER);
    CHECK(unit.texture_border_type == V9X_VI_BORDER_OPAQUE_WHITE);
    draw.texture.border = 0xff000000ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_border_type == V9X_VI_BORDER_OPAQUE_BLACK);
    draw.texture.border = 0ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_border_type == V9X_VI_BORDER_TRANS_BLACK);
    draw.texture.border = 0xff2060a0ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_border_type == V9X_VI_BORDER_REGISTER &&
          unit.texture_border_color == 0xff2060a0ul);
    /* The same address on both axes: no split. */
    draw.texture.address_v = V9X_R3D_ADDRESS_MIRRORONCE;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_address_v_set == 0ul &&
          unit.texture_border_type == 0ul &&
          unit.texture_border_color == 0ul);
    /* An address past MIRRORONCE is refused. */
    draw.texture.address_v = V9X_R3D_ADDRESS_MIRRORONCE + 1ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_TEXTURE_ADDRESS);
    draw.texture.address_v = 0ul;

    draw.texture.anisotropy = 16ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_aniso == 4ul);
    draw.texture.anisotropy = 8ul;
    (void)v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit);
    CHECK(unit.texture_aniso == 3ul);
    draw.texture.anisotropy = 3ul;
    (void)v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit);
    CHECK(unit.texture_aniso == 1ul);
    draw.texture.anisotropy = 1ul;
    (void)v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit);
    CHECK(unit.texture_aniso == 0ul);
    draw.texture.anisotropy = 64ul;
    (void)v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit);
    CHECK(unit.texture_aniso == 4ul);
}

/*
 * 5f4's stencil, on a D24S8 the engine placed: its stencil plane right
 * after the depth's 1D tiles, on 256 bytes (V9X_D3D_VI_STENCIL_OFFSET);
 * Direct3D's functions less one, its ops as the DB's (REPLACE the test
 * value, INCRSAT/DECRSAT clamped adds, INCR/DECR wrapped, an add of 1);
 * the low byte of reference and masks; the back face's from the CCW
 * states when two-sided. Stencil on with depth off keeps the buffer
 * bound, compare ALWAYS, no writes. No stencil without a 32-bit cell.
 */
static void test_stencil(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    base_draw(&draw);
    draw.depth_enable = 1ul;
    draw.depth_write = 1ul;
    draw.depth_func = V9X_R3D_CMP_LESS;
    draw.depth.object = &depth_object;
    draw.depth.offset = 0x00400000ul;
    draw.depth.pitch = 2560ul;
    draw.depth.height = 475ul;
    draw.target.height = 475ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.stencil_low == 0ul && out.stencil_enable == 0ul);

    draw.stencil.enable = 1ul;
    draw.stencil.func = V9X_R3D_CMP_EQUAL;
    draw.stencil.ref = 0x112ul;
    draw.stencil.mask = 0xffffff34ul;
    draw.stencil.write_mask = 0x56ul;
    draw.stencil.fail = V9X_R3D_STENCILOP_KEEP;
    draw.stencil.zfail = V9X_R3D_STENCILOP_INCRSAT;
    draw.stencil.pass = V9X_R3D_STENCILOP_REPLACE;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    /* 640 x 480 rows of 32-bit cells: 1228800 bytes, on 256 already. */
    CHECK(out.stencil_low == HEAP_LOW + 0x00400000ul + 1228800ul);
    CHECK(out.stencil_enable == 1ul && out.stencil_two_sided == 0ul);
    CHECK(out.stencil_func == V9X_VI_ZFUNC_EQUAL);
    CHECK(out.stencil_fail == V9X_VI_STENCIL_KEEP &&
          out.stencil_zfail == V9X_VI_STENCIL_ADD_CLAMP &&
          out.stencil_pass == V9X_VI_STENCIL_REPLACE_TEST);
    CHECK(out.stencil_ref == 0x12ul && out.stencil_mask == 0x34ul &&
          out.stencil_write_mask == 0x56ul);
    CHECK(out.depth_func == V9X_VI_ZFUNC_LESS && out.depth_write == 1ul);
    draw.stencil.fail = V9X_R3D_STENCILOP_ZERO;
    draw.stencil.zfail = V9X_R3D_STENCILOP_DECRSAT;
    draw.stencil.pass = V9X_R3D_STENCILOP_INCR;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.stencil_fail == V9X_VI_STENCIL_ZERO &&
          out.stencil_zfail == V9X_VI_STENCIL_SUB_CLAMP &&
          out.stencil_pass == V9X_VI_STENCIL_ADD_WRAP);
    draw.stencil.fail = V9X_R3D_STENCILOP_INVERT;
    draw.stencil.pass = V9X_R3D_STENCILOP_DECR;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.stencil_fail == V9X_VI_STENCIL_INVERT &&
          out.stencil_pass == V9X_VI_STENCIL_SUB_WRAP);

    /* Two-sided: the counter-clockwise states for the back. */
    draw.stencil.two_sided = 1ul;
    draw.stencil.ccw_func = V9X_R3D_CMP_ALWAYS;
    draw.stencil.ccw_fail = V9X_R3D_STENCILOP_ZERO;
    draw.stencil.ccw_zfail = V9X_R3D_STENCILOP_KEEP;
    draw.stencil.ccw_pass = V9X_R3D_STENCILOP_DECR;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.stencil_two_sided == 1ul &&
          out.stencil_bf_func == V9X_VI_ZFUNC_ALWAYS &&
          out.stencil_bf_fail == V9X_VI_STENCIL_ZERO &&
          out.stencil_bf_zfail == V9X_VI_STENCIL_KEEP &&
          out.stencil_bf_pass == V9X_VI_STENCIL_SUB_WRAP);

    /* Depth off, stencil on: the buffer bound, ALWAYS, no writes. */
    draw.depth_enable = 0ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.depth_low == HEAP_LOW + 0x00400000ul &&
          out.depth_func == V9X_VI_ZFUNC_ALWAYS && out.depth_write == 0ul &&
          out.stencil_enable == 1ul);

    /* Refused: an op or function out of range; stencil on a Z16. */
    draw.depth_enable = 1ul;
    draw.stencil.pass = 9ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_STENCIL);
    draw.stencil.pass = V9X_R3D_STENCILOP_KEEP;
    draw.stencil.func = 0ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_STENCIL);
    draw.stencil.func = V9X_R3D_CMP_EQUAL;
    draw.depth.pitch = 1280ul;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_STENCIL);
}

/* 5f5: a volume a shader samples gets the 3D T# with its depth; a
 * fixed-function unit refuses one, as it refuses a cube. */
static void test_volume_unit(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw unit;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.texture.op = 0ul;
    texture.width = 4ul;
    texture.height = 4ul;
    texture.pitch_texels = 16ul;
    texture.volume = 1ul;
    texture.depth = 4ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_volume == 1ul && unit.texture_depth == 4ul &&
          unit.texture_cube == 0ul);
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) ==
          V9X_D3D_VI_REFUSE_TEXTURE_SHAPE);
    texture.volume = 0ul;
    texture.depth = 0ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_volume == 0ul);
}

/* 5f3b: textures up to 4096 a side, a 4096-wide chain's 13 levels;
 * past that refused. */
static void test_texture_4k(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw unit;

    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.texture.op = 0ul;
    draw.texture.min_filter = V9X_R3D_FILTER_MIPNEAREST;
    texture.width = 4096ul;
    texture.height = 4ul;
    texture.pitch_texels = 4096ul;
    texture.levels = 13ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_width == 4096ul && unit.texture_last_level == 12ul);
    texture.width = 4ul;
    texture.height = 4096ul;
    texture.pitch_texels = 64ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    texture.levels = 14ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_TEXTURE_SHAPE);
    texture.levels = 1ul;
    texture.width = 8192ul;
    texture.height = 4ul;
    texture.pitch_texels = 8192ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_TEXTURE_SHAPE);
}

/* 5f1's COLORWRITEENABLE: color_write_off names the channels Direct3D
 * leaves alone (D3DCOLORWRITEENABLE_RED 1, GREEN 2, BLUE 4, ALPHA 8),
 * taken off CB_TARGET_MASK's B, G, R bits; all three off is no write. */
static void test_color_write(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    base_draw(&draw);
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask == 0x7ul && out.target_mask_none == 0ul);
    draw.color_write_off = 2ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask == (V9X_D3D_VI_CB_MASK_B | V9X_D3D_VI_CB_MASK_R));
    draw.color_write_off = 1ul | 4ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask == V9X_D3D_VI_CB_MASK_G);
    /* Alpha alone off changes nothing an XRGB target writes. */
    draw.color_write_off = 8ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask == 0x7ul && out.target_mask_none == 0ul);
    draw.color_write_off = 7ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask_none == 1ul);
    /* An A8R8G8B8 target writes its alpha too (bit 3), and alpha alone
     * off then takes it away; RGB off leaves alpha written. */
    base_draw(&draw);
    draw.target_alpha = 1ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask == 0xful && out.target_mask_none == 0ul);
    draw.color_write_off = 8ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask == 0x7ul);
    draw.color_write_off = 7ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask == 0x8ul && out.target_mask_none == 0ul);
    /* RGB565 keeps its fourth bit, as an explicit draw's mask does. */
    base_draw(&draw);
    draw.target.format = V9X_R3D_FORMAT_RGB565;
    draw.target.pitch = 1280ul;
    draw.color_write_off = 1ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.target_mask == (V9X_D3D_VI_CB_MASK_B | V9X_D3D_VI_CB_MASK_G |
                              0x8ul));
}

/* The alpha test, fog and the colour key take the built PS, its constants
 * as float bits in memory order. */
static void test_built(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    base_draw(&draw);
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATER;
    draw.alpha_ref = 128ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_BUILT);
    CHECK(built.op == V9X_VI_PS_COLOUR);
    CHECK(built.alpha_test == 1ul);
    CHECK(built.alpha_func == V9X_VI_VOPC_CMPX_GT_F32);
    CHECK(built.alpha_ref == float_bits(128.0f / 255.0f));
    CHECK(built.fog == 0ul && built.key == 0ul && built.specular == 0ul);
    CHECK(out.ps_kill == 1ul);
    CHECK(out.ps_vgprs == V9X_VI_D3D_PS_BUILT_VGPRS);
    draw.alpha_func = V9X_R3D_CMP_ALWAYS;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(built.alpha_func == V9X_VI_VOPC_CMPX_TRU_F32);
    draw.alpha_func = 0ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_ALPHA_TEST);

    /* Fog: red, in memory order B, G, R; no kill. With specular. */
    base_draw(&draw);
    draw.fog_enable = 1ul;
    draw.fog_color = 0x00ff0000ul;
    draw.specular_enable = 1ul;
    CHECK(map(&draw, 0, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_BUILT);
    CHECK(built.fog == 1ul && built.specular == 1ul);
    CHECK(built.fog_colour[0] == 0ul && built.fog_colour[1] == 0ul);
    CHECK(built.fog_colour[2] == 0x3f800000ul);
    CHECK(out.ps_kill == 0ul);

    /* A key in RGB565, pure green: B 0, G 1, R 0, the tolerance half a
     * step of green's 63, squared. */
    base_draw(&draw);
    base_texture(&draw, &texture);
    texture.format = V9X_VI_IMG_FORMAT_5_6_5;
    texture.has_alpha = 0ul;
    texture.has_key = 1ul;
    texture.key = 0x07e0ul;
    draw.color_key_enable = 1ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_BUILT);
    CHECK(built.op == V9X_VI_PS_MODULATE);
    CHECK(built.key == 1ul);
    CHECK(built.key_colour[0] == 0ul);
    CHECK(built.key_colour[1] == 0x3f800000ul);
    CHECK(built.key_colour[2] == 0ul);
    CHECK(built.key_tolerance2 ==
          float_bits((1.0f / 126.0f) * (1.0f / 126.0f)));
    CHECK(out.ps_kill == 1ul);
    /* A key on a texture without one is no key. */
    texture.has_key = 0ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_MODULATE);

    /* ARGB1555 and ARGB4444, 32 texels a row being 64 bytes. */
    base_texture(&draw, &texture);
    draw.color_key_enable = 0ul;
    texture.format = V9X_VI_IMG_FORMAT_1_5_5_5;
    texture.width = 32ul;
    texture.pitch_texels = 32ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_format == V9X_VI_IMG_FORMAT_1_5_5_5);
    texture.format = V9X_VI_IMG_FORMAT_4_4_4_4;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_format == V9X_VI_IMG_FORMAT_4_4_4_4);
}

/* DECALALPHA takes the built PS with nothing else on it, specular kept;
 * an 8_8_8_8 texture without alpha (XRGB8888) has the T# read W as 1,
 * one with it does not. */
static void test_decal_alpha_and_opaque(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    /* A decal stage the core states as COLOROP_INPUT (limits->
     * color_input, GitHub issue 50; V9XD9 TexAlpha9Decal): the vertex's
     * colour, the texel's alpha (REPLACE) or their product (MODULATE), a
     * PS built for the draw. */
    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    draw.texture.color_op = V9X_R3D_COLOROP_INPUT;
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_BUILT);
    CHECK(built.op == V9X_VI_PS_INPUT && built.alpha_texel == 1ul);
    CHECK(out.ps_vgprs == V9X_VI_D3D_PS_BUILT_VGPRS);
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(built.op == V9X_VI_PS_INPUT && built.alpha_texel == 0ul);
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) ==
          V9X_D3D_VI_REFUSE_TEXTURE_OP);
    draw.texture.color_op = 0ul;
    draw.texture.alpha_op = 0ul;

    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.texture.op = V9X_R3D_TEXOP_DECALALPHA;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_BUILT);
    CHECK(built.op == V9X_VI_PS_DECALALPHA);
    CHECK(built.alpha_test == 0ul && built.fog == 0ul && built.key == 0ul);
    CHECK(built.specular == 0ul);
    CHECK(out.ps_kill == 0ul);
    CHECK(out.ps_vgprs == V9X_VI_D3D_PS_BUILT_VGPRS);
    CHECK(out.texture_opaque == 0ul);
    draw.specular_enable = 1ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_BUILT && built.specular == 1ul);

    base_draw(&draw);
    base_texture(&draw, &texture);
    texture.has_alpha = 0ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_MODULATE);
    CHECK(out.texture_format == V9X_VI_IMG_FORMAT_8_8_8_8);
    CHECK(out.texture_opaque == 1ul);
    texture.format = V9X_VI_IMG_FORMAT_5_6_5;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_opaque == 0ul);
}

/* DX5 MODULATE on a texture with alpha keeps the texel's alpha
 * (docs\issues\2026-11-17-oland-nature-tree-leaves-missing-most-
 * frames.md): built with alpha_texel when the alpha test or a blend reads
 * it; MODULATEALPHA, a texture without alpha, or a stage whose alpha the
 * core says is the diffuse's multiply as before. */
static void test_modulate_texel_alpha(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    /* Nature's leaves: alpha test GE 7Fh, SRCALPHA blend. */
    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.alpha_test_enable = 1ul;
    draw.alpha_func = V9X_R3D_CMP_GREATEREQUAL;
    draw.alpha_ref = 0x7ful;
    draw.blend_enable = 1ul;
    draw.src_blend = V9X_R3D_BLEND_SRCALPHA;
    draw.dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_BUILT);
    CHECK(built.op == V9X_VI_PS_MODULATE && built.alpha_texel == 1ul);

    /* A blend alone takes the built PS too. */
    draw.alpha_test_enable = 0ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_BUILT && built.alpha_texel == 1ul);
    CHECK(out.ps_kill == 0ul);

    /* Neither: the alpha reaches nothing, the slot PS serves. */
    draw.blend_enable = 0ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_MODULATE);

    /* MODULATEALPHA multiplies: blended, it keeps the slot PS. */
    draw.blend_enable = 1ul;
    draw.texture.op = V9X_R3D_TEXOP_MODULATEALPHA;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_MODULATE && built.alpha_texel == 0ul);

    /* The core's diffuse-alpha stage, and a texture without alpha. */
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    draw.texture.alpha_diffuse = 1ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_MODULATE && built.alpha_texel == 0ul);
    draw.texture.alpha_diffuse = 0ul;
    texture.has_alpha = 0ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_MODULATE && built.alpha_texel == 0ul);
}

/* Two units (step 4 of docs\plans\ati-gcn-ps11.md): both textures mapped,
 * each combine translated; refused without unit1 (a one-unit engine),
 * with an op the PS lacks, or with a keyed texture. */
static void test_two_units(void)
{
    static const float pairs[6] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f };
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    V9X_D3D_VI_TEXTURE texture1;
    struct v9x_vi_tl_draw out;
    struct v9x_vi_tl_draw unit1;
    v9x_u32 ps;

    base_draw(&draw);
    base_texture(&draw, &texture);
    texture1 = texture;
    texture1.format = V9X_VI_IMG_FORMAT_5_6_5;
    texture1.has_alpha = 0ul;
    texture1.offset = 0x00300000ul;
    draw.texture.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    draw.texture.alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    draw.texture1 = draw.texture;
    draw.texture1.color_op = V9X_R3D_COLOROP_ADD;
    draw.texture1.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    draw.texture1.min_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture1.mag_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture1.address = V9X_R3D_ADDRESS_CLAMP;
    draw.texcoords1 = pairs;
    draw.specular_enable = 1ul;

    /* An engine that draws one unit passes no unit1. */
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_EXPLICIT);

    CHECK(v9x_d3d_vi_map_draw(&draw, &texture, &texture1, HEAP_HIGH, HEAP_LOW,
                              0ul, &out, &unit1, &ps, &built) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(ps == V9X_D3D_VI_PS_BUILT && built.two_units == 1ul);
    CHECK(built.color_op[0] == V9X_VI_COMBINE_COLOR_MODULATE &&
          built.alpha_op[0] == V9X_VI_COMBINE_ALPHA_REPLACE &&
          built.color_op[1] == V9X_VI_COMBINE_COLOR_ADD &&
          built.alpha_op[1] == V9X_VI_COMBINE_ALPHA_FRAGMENT);
    CHECK(built.specular == 1ul && out.ps_vgprs == V9X_VI_TWO_UNIT_PS_VGPRS);
    CHECK(out.texture_low == HEAP_LOW + 0x00200000ul &&
          out.texture_format == V9X_VI_IMG_FORMAT_8_8_8_8 &&
          out.texture_bilinear == 1ul &&
          out.texture_address == V9X_VI_TEX_ADDRESS_WRAP);
    CHECK(unit1.texture_low == HEAP_LOW + 0x00300000ul &&
          unit1.texture_format == V9X_VI_IMG_FORMAT_5_6_5 &&
          unit1.texture_bilinear == 0ul &&
          unit1.texture_address == V9X_VI_TEX_ADDRESS_CLAMP);

    /* BLEND is not one the PS draws. */
    draw.texture1.color_op = V9X_R3D_ABI_COLOROP_BLEND;
    CHECK(v9x_d3d_vi_map_draw(&draw, &texture, &texture1, HEAP_HIGH, HEAP_LOW,
                              0ul, &out, &unit1, &ps, &built) ==
          V9X_D3D_VI_REFUSE_TEXTURE_OP);
    draw.texture1.color_op = V9X_R3D_COLOROP_ADD;

    /* A keyed texture under the colour key. */
    draw.color_key_enable = 1ul;
    texture1.has_key = 1ul;
    CHECK(v9x_d3d_vi_map_draw(&draw, &texture, &texture1, HEAP_HIGH, HEAP_LOW,
                              0ul, &out, &unit1, &ps, &built) ==
          V9X_D3D_VI_REFUSE_COLOR_KEY);
}

/* A pixel shader stage (step 5 of docs\plans\ati-gcn-ps11.md): mapped by
 * the one-unit rules with texture_rgba, so its T# reads red into x: DST_SEL
 * Z Y X W at word 3's low twelve bits, Z Y X 1 for RGB565. */
static void test_shader_unit(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw unit;
    v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];

    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.texture.op = 0ul;      /* a shader stage has no DX5 op */
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_rgba == 1ul &&
          unit.texture_low == HEAP_LOW + 0x00200000ul);
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK((sharps[3] & 0xffful) == (6ul | (5ul << 3) | (4ul << 6) | (7ul << 9)));
    /* The same texture in memory order, as the fixed-function T#. */
    unit.texture_rgba = 0ul;
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK((sharps[3] & 0xffful) == (4ul | (5ul << 3) | (6ul << 6) | (7ul << 9)));

    texture.format = V9X_VI_IMG_FORMAT_5_6_5;
    texture.has_alpha = 0ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK((sharps[3] & 0xffful) == (6ul | (5ul << 3) | (4ul << 6) | (1ul << 9)));

    /* A texture the sampler does not read is refused, as for one unit. */
    texture.format = V9X_D3D_VI_TEXTURE_UNKNOWN;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_TEXTURE_FORMAT);
}

/*
 * Step 6: a cube and the signed formats in a shader stage's T#, and the
 * fixed-function map refusing both. T# word 1 DATA_FORMAT 25:20 and
 * NUM_FORMAT 29:26 (SNORM 1); word 3 DST_SEL 11:0 and TYPE 31:28 (CUBE
 * 11); word 5 LAST_ARRAY 25:13 (Mesa's sid.h, radeonsi's
 * si_make_texture_descriptor: a cube's last array 5, its depth field 0).
 */
static void test_shader_unit_cube_signed(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw unit;
    v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];
    v9x_u32 ps;
    v9x_u32 format;
    v9x_u32 bytes;

    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.texture.op = 0ul;
    texture.width = 8ul;
    texture.height = 8ul;
    texture.pitch_texels = 16ul;
    texture.levels = 2ul;
    texture.cube = 1ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_cube == 1ul && unit.texture_signed == 0ul);
    /* Face coordinates are on [0, 1]: a cube clamps whatever the stage's
     * address mode (wrap here). */
    CHECK(unit.texture_address == V9X_VI_TEX_ADDRESS_CLAMP);
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK((sharps[3] >> 28) == 11ul);
    CHECK(((sharps[4]) & 0x1ffful) == 0ul);
    CHECK(((sharps[5] >> 13) & 0x1ffful) == 5ul &&
          (sharps[5] & 0x1ffful) == 0ul);
    /* The fixed-function map does not sample a cube. */
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    CHECK(v9x_d3d_vi_map_draw(&draw, &texture, 0, HEAP_HIGH, HEAP_LOW, 0ul,
                              &unit, 0, &ps, &built) ==
          V9X_D3D_VI_REFUSE_TEXTURE_SHAPE);

    /* Q8W8V8U8: 8_8_8_8 SNORM, U V W Q as X Y Z W, not swapped to RGBA. */
    base_texture(&draw, &texture);
    draw.texture.op = 0ul;
    texture.snorm = 1ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_signed == 1ul && unit.texture_cube == 0ul);
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK(((sharps[1] >> 20) & 0x3ful) == V9X_VI_IMG_FORMAT_8_8_8_8);
    CHECK(((sharps[1] >> 26) & 0xful) == 1ul);
    CHECK((sharps[3] & 0xffful) == (4ul | (5ul << 3) | (6ul << 6) | (7ul << 9)));
    CHECK((sharps[3] >> 28) == 9ul && sharps[5] == 0ul);
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    CHECK(v9x_d3d_vi_map_draw(&draw, &texture, 0, HEAP_HIGH, HEAP_LOW, 0ul,
                              &unit, 0, &ps, &built) ==
          V9X_D3D_VI_REFUSE_TEXTURE_FORMAT);

    /* V8U8: 8_8 SNORM, two bytes, X Y 0 1. */
    base_texture(&draw, &texture);
    draw.texture.op = 0ul;
    texture.format = V9X_VI_IMG_FORMAT_8_8;
    texture.has_alpha = 0ul;
    texture.snorm = 1ul;
    texture.pitch_texels = 64ul;    /* rows of 128 bytes */
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK(((sharps[1] >> 20) & 0x3ful) == V9X_VI_IMG_FORMAT_8_8);
    CHECK(((sharps[1] >> 26) & 0xful) == 1ul);
    CHECK((sharps[3] & 0xffful) == (4ul | (5ul << 3) | (0ul << 6) | (1ul << 9)));
    /* 8_8 unsigned is no format here. */
    texture.snorm = 0ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_TEXTURE_FORMAT);

    /* The formats by their pixel formats. */
    CHECK(v9x_d3d_vi_signed_format(V9X_D3D_VI_DDPF_FOURCC,
                                   V9X_D3D_VI_D3DFMT_Q8W8V8U8, 0ul, 0ul, 0ul,
                                   0ul, &format, &bytes) &&
          format == V9X_VI_IMG_FORMAT_8_8_8_8 && bytes == 4ul);
    CHECK(v9x_d3d_vi_signed_format(V9X_D3D_VI_DDPF_D3DFORMAT,
                                   V9X_D3D_VI_D3DFMT_V8U8, 0ul, 0ul, 0ul,
                                   0ul, &format, &bytes) &&
          format == V9X_VI_IMG_FORMAT_8_8 && bytes == 2ul);
    CHECK(v9x_d3d_vi_signed_format(V9X_D3D_VI_DDPF_BUMPDUDV, 0ul, 16ul,
                                   0x00fful, 0xff00ul, 0ul, &format,
                                   &bytes) &&
          format == V9X_VI_IMG_FORMAT_8_8 && bytes == 2ul);
    /* Not these: X8L8V8U8 (no luminance read here), DXT1, plain RGB. */
    CHECK(!v9x_d3d_vi_signed_format(V9X_D3D_VI_DDPF_BUMPDUDV, 0ul, 32ul,
                                    0x00fful, 0xff00ul, 0x00ff0000ul,
                                    &format, &bytes));
    CHECK(!v9x_d3d_vi_signed_format(V9X_D3D_VI_DDPF_FOURCC, 0x31545844ul,
                                    0ul, 0ul, 0ul, 0ul, &format, &bytes));
    CHECK(!v9x_d3d_vi_signed_format(0x40ul, 0ul, 32ul, 0x00ff0000ul,
                                    0x0000ff00ul, 0x000000fful, &format,
                                    &bytes));

    /* L16 (D3DFORMAT 81): IMG_DATA_FORMAT_16 (2), two bytes, by its code
     * or by DDPF_LUMINANCE with a 16-bit mask. 3DMark03 makes a 128-cubed
     * L16 volume (3DMark03.exe 0x4d3207). Not L8 (50), nor 16 bits of
     * luminance with alpha. */
    CHECK(v9x_d3d_vi_luminance_format(V9X_D3D_VI_DDPF_D3DFORMAT, 81ul, 0ul,
                                      0ul, &format, &bytes) &&
          format == 0x02ul && bytes == 2ul);
    CHECK(v9x_d3d_vi_luminance_format(V9X_D3D_VI_DDPF_LUMINANCE, 0ul, 16ul,
                                      0xfffful, &format, &bytes) &&
          format == V9X_VI_IMG_FORMAT_16 && bytes == 2ul);
    CHECK(!v9x_d3d_vi_luminance_format(V9X_D3D_VI_DDPF_D3DFORMAT, 50ul, 0ul,
                                       0ul, &format, &bytes));
    CHECK(!v9x_d3d_vi_luminance_format(V9X_D3D_VI_DDPF_LUMINANCE |
                                           0x00000001ul,
                                       0ul, 16ul, 0xfffful, &format,
                                       &bytes));
    CHECK(!v9x_d3d_vi_luminance_format(V9X_D3D_VI_DDPF_LUMINANCE, 0ul, 8ul,
                                       0xfful, &format, &bytes));

    /* Sampled as luminance: L in x, y and z, W one, unsigned, whichever
     * path reads it. */
    texture.format = V9X_VI_IMG_FORMAT_16;
    texture.snorm = 0ul;
    texture.pitch_texels = 64ul;
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK(((sharps[1] >> 20) & 0x3ful) == 0x02ul);
    CHECK(((sharps[1] >> 26) & 0xful) == 0ul);
    CHECK((sharps[3] & 0xffful) ==
          (4ul | (4ul << 3) | (4ul << 6) | (1ul << 9)));
    unit.texture_rgba = 0ul;
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK((sharps[3] & 0xffful) ==
          (4ul | (4ul << 3) | (4ul << 6) | (1ul << 9)));
}

/*
 * Step 7: a DXT (BC) texture. Its T# names BC1-3, tile index 13 (1D thin,
 * V9X_VI_TILE_BC) and a pitch in texels; a shader stage reads it
 * unswizzled (BC decodes red into x, V9XSICP /ps11:6-8), the
 * fixed-function path with x and z swapped, as its memory-order formats.
 */
static void test_bc_unit(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw unit;
    v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];
    v9x_u32 ps;

    base_draw(&draw);
    base_texture(&draw, &texture);
    draw.texture.op = 0ul;
    texture.format = V9X_VI_IMG_FORMAT_BC1;
    texture.width = 8ul;
    texture.height = 8ul;
    texture.pitch_texels = 32ul;    /* 8 blocks, one tile */
    CHECK(v9x_d3d_vi_map_shader_unit(&draw.texture, &texture, HEAP_HIGH,
                                     HEAP_LOW, &unit) ==
          V9X_D3D_VI_REFUSE_NONE);
    CHECK(unit.texture_tile_mode_index == V9X_VI_TILE_BC);
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK(((sharps[1] >> 20) & 0x3ful) == 0x23ul);
    CHECK(((sharps[1] >> 26) & 0xful) == 0ul);
    CHECK((sharps[3] & 0xffful) == (4ul | (5ul << 3) | (6ul << 6) | (7ul << 9)));
    CHECK(((sharps[3] >> 20) & 0x1ful) == 13ul);
    CHECK(((sharps[4] >> 13) & 0x3ffful) == 31ul);

    /* The fixed-function path: blue in x, as its other formats. */
    draw.texture.op = V9X_R3D_TEXOP_MODULATE;
    CHECK(v9x_d3d_vi_map_draw(&draw, &texture, 0, HEAP_HIGH, HEAP_LOW, 0ul,
                              &unit, 0, &ps, &built) ==
          V9X_D3D_VI_REFUSE_NONE);
    v9x_vi_3d_texture_sharps(&unit, sharps);
    CHECK((sharps[3] & 0xffful) == (6ul | (5ul << 3) | (4ul << 6) | (7ul << 9)));
    CHECK(((sharps[3] >> 20) & 0x1ful) == 13ul);

    /* A pitch that is not whole tiles, and a colour key, are refused. */
    texture.pitch_texels = 16ul;
    CHECK(v9x_d3d_vi_map_draw(&draw, &texture, 0, HEAP_HIGH, HEAP_LOW, 0ul,
                              &unit, 0, &ps, &built) ==
          V9X_D3D_VI_REFUSE_TEXTURE_SHAPE);
    texture.pitch_texels = 32ul;
    texture.has_key = 1ul;
    draw.color_key_enable = 1ul;
    CHECK(v9x_d3d_vi_map_draw(&draw, &texture, 0, HEAP_HIGH, HEAP_LOW, 0ul,
                              &unit, 0, &ps, &built) ==
          V9X_D3D_VI_REFUSE_COLOR_KEY);
}

/*
 * GFX9 (the Cezanne), the post-pass after the map: a texture sampled
 * linear (SW_MODE 0 where VI has tile index 8) in GFX9's T# layout,
 * anisotropy off; a chain keeps its levels, its pitch field the chain's
 * rows (Mesa's epitch when addrlib's epitchIsHeight); BC, cube and
 * volume refused, which GFX9 lays out differently; a depth buffer's
 * height on the SW_4KB_Z block, its pitch already on it (d3d_vi.c places
 * it so) or refused.
 */
static void test_gfx9(void)
{
    V9X_R3D_DRAW draw;
    V9X_D3D_VI_TEXTURE texture;
    struct v9x_vi_tl_draw out;
    v9x_u32 ps;

    /* 64x32, seven levels: rows 32 + 16 + 8 + 4 + 2 + 1 + 1 = 64. */
    base_draw(&draw);
    base_texture(&draw, &texture);
    texture.levels = 7ul;
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    draw.texture.anisotropy = 4ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_tile_mode_index == V9X_VI_TILE_LINEAR_ALIGNED);
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_gfx9 == 1ul);
    CHECK(out.texture_tile_mode_index == 0ul);
    CHECK(out.texture_last_level == 6ul);
    CHECK(out.texture_mip_filter == V9X_VI_MIP_FILTER_LINEAR);
    CHECK(out.texture_pitch == 64ul);
    /* 4x anisotropy kept: GFX9's S# has VI's fields (gfx9.json). */
    CHECK(out.texture_aniso == 2ul);
    CHECK(out.texture_bilinear == 1ul);
    /* 64x37, three levels: rows 37 + 19 + 10 = 66, not the pitch. */
    texture.height = 37ul;
    texture.levels = 3ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_last_level == 2ul && out.texture_pitch == 66ul);
    texture.height = 32ul;

    /* V9XD9's Size9 Wide13: 4096 x 4, 13 levels, point filtering,
     * biased 0, 7, 12; rows 4 + 2 + 11 x 1 = 17. M-VEYK4N drew its
     * fixed-function cases not at all (boot 223). */
    texture.width = 4096ul;
    texture.height = 4ul;
    texture.pitch_texels = 4096ul;
    texture.levels = 13ul;
    draw.texture.min_filter = V9X_R3D_FILTER_MIPNEAREST;
    draw.texture.mag_filter = V9X_R3D_FILTER_NEAREST;
    draw.texture.anisotropy = 0ul;
    draw.texture.lod_bias = 0x40e00000ul;   /* 7.0f */
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_last_level == 12ul && out.texture_pitch == 17ul &&
          out.texture_width == 4096ul);
    texture.width = 64ul;
    texture.height = 32ul;
    texture.pitch_texels = 64ul;
    texture.levels = 7ul;
    draw.texture.min_filter = V9X_R3D_FILTER_LINEARMIPLINEAR;
    draw.texture.mag_filter = V9X_R3D_FILTER_LINEAR;
    draw.texture.lod_bias = 0ul;

    /* One level: the pitch the placement gave, in texels. */
    texture.levels = 1ul;
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_gfx9 == 1ul && out.texture_last_level == 0ul &&
          out.texture_pitch == 64ul);

    /* The shapes as the map or a shader unit would give them, each in
     * GFX9's linear layout (v9x_d3d_vi_gfx9_layout): a cube and a volume
     * as a 2D texture's chain, their layers its slices. */
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    out.texture_cube = 1ul;
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_cube == 1ul && out.texture_gfx9 == 1ul &&
          out.texture_pitch == 64ul);
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    out.texture_volume = 1ul;
    out.texture_depth = 8ul;
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_volume == 1ul && out.texture_depth == 8ul);
    /* DXT1 128 x 64, one level sampled: SW_4KB_S, placed as its whole
     * chain of eight levels (v9x_d3d_vi_gfx9_bc_chain), so MAX_MIP 7 and
     * the pitch field that chain's: 32 x 16 blocks, X-major, level 1 the
     * first in the tail, the chain two blocks (32 rows) tall. */
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    out.texture_format = V9X_VI_IMG_FORMAT_BC1;
    out.texture_tile_mode_index = V9X_VI_TILE_BC;
    out.texture_width = 128ul;
    out.texture_height = 64ul;
    out.texture_pitch = 128ul;
    out.texture_last_level = 0ul;
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_tile_mode_index == V9X_GFX9_SW_4KB_S &&
          out.texture_gfx9 == 1ul && out.texture_pitch == 32ul &&
          out.texture_max_mip == 7ul && out.texture_last_level == 0ul);
    /* A DXT cube: a thin 2D array in SW_4KB_S, each face a layer with
     * the whole chain (addrlib's mipChainSlice), so the T# is the 2D
     * texture's with TYPE CUBE. A DXT volume would be thick 3D blocks,
     * not ported (the Oland takes none either): refused. */
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    out.texture_format = V9X_VI_IMG_FORMAT_BC1;
    out.texture_cube = 1ul;
    out.texture_width = 64ul;
    out.texture_height = 64ul;
    out.texture_pitch = 128ul;
    out.texture_last_level = 6ul;
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.texture_cube == 1ul &&
          out.texture_tile_mode_index == V9X_GFX9_SW_4KB_S &&
          out.texture_pitch == 16ul && out.texture_max_mip == 6ul);
    CHECK(map(&draw, &texture, 0ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    out.texture_format = V9X_VI_IMG_FORMAT_BC1;
    out.texture_volume = 1ul;
    out.texture_depth = 4ul;
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_TEXTURE_SHAPE);

    /* Z16 640 wide (ten 64-wide blocks), 475 rows: 480 on VI's 8-row
     * tile, and 480 on the 32-row block too. */
    base_draw(&draw);
    draw.depth_enable = 1ul;
    draw.depth_write = 1ul;
    draw.depth_func = V9X_R3D_CMP_LESS;
    draw.depth.object = &depth_object;
    draw.depth.offset = 0x00400000ul;
    draw.depth.pitch = 1280ul;
    draw.target.height = 475ul;
    draw.depth.height = 475ul;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.depth_pitch == 640ul && out.depth_height == 480ul);
    /* 450 rows: 456 on the tile, 480 on the block. */
    draw.target.height = 450ul;
    draw.depth.height = 450ul;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.depth_height == 456ul);
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.depth_height == 480ul);
    /* Z24 in 32-bit cells, 640 wide: twenty 32-wide blocks. */
    draw.depth.pitch = 2560ul;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.depth_pitch == 640ul && out.depth_height == 480ul);
    /* A D24S8's stencil plane after the SW_4KB_Z depth (gfx9_zorder.h):
     * 640 x 450 is 456 rows on VI's tile (1,167,360 bytes) but 480 on
     * the block, 20 x 15 blocks, 1,228,800 bytes. */
    draw.depth.pitch = 2560ul;
    draw.stencil.enable = 1ul;
    draw.stencil.func = V9X_R3D_CMP_ALWAYS;
    draw.stencil.fail = V9X_R3D_STENCILOP_KEEP;
    draw.stencil.zfail = V9X_R3D_STENCILOP_KEEP;
    draw.stencil.pass = V9X_R3D_STENCILOP_REPLACE;
    CHECK(map(&draw, 0, 4ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.stencil_low == out.depth_low + 1167360ul);
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(out.stencil_low == out.depth_low + 1228800ul);
    draw.stencil.enable = 0ul;

    /* A Z16 pitch off the 64-wide block: 648 elements. */
    draw.depth.pitch = 1296ul;
    CHECK(map(&draw, 0, 2ul, &out, &ps) == V9X_D3D_VI_REFUSE_NONE);
    CHECK(v9x_d3d_vi_map_gfx9(&out) == V9X_D3D_VI_REFUSE_DEPTH_SURFACE);
}

/*
 * GFX9's linear texture layout, addrlib's ComputeSurfaceLinearPadding:
 * rows of the base width aligned to 256 bytes for every level, levels
 * stacked under one another, heights halved rounding up. On M-VEYK4N
 * (boot 209) VI's narrower rows read each texture's second row as its
 * first (V9XD32 T6, T22).
 */
static void test_gfx9_linear_chain(void)
{
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 total = 0ul;

    /* 2x2 A8R8G8B8, one level: 256-byte rows, two of them. */
    CHECK(v9x_d3d_vi_gfx9_linear_chain(4ul, 2ul, 2ul, 1ul, offsets, pitches,
                                       &total) == V9X_TRUE);
    CHECK(offsets[0] == 0ul && pitches[0] == 256ul && total == 512ul);
    /* 100x37 R5G6B5, three levels: 200 bytes to 256 (128 texels) for
     * every level; heights 37, 19, 10. */
    CHECK(v9x_d3d_vi_gfx9_linear_chain(2ul, 100ul, 37ul, 3ul, offsets,
                                       pitches, &total) == V9X_TRUE);
    CHECK(pitches[0] == 256ul && pitches[1] == 256ul && pitches[2] == 256ul);
    CHECK(offsets[0] == 0ul && offsets[1] == 37ul * 256ul &&
          offsets[2] == 56ul * 256ul && total == 66ul * 256ul);
    /* 256x256 A8R8G8B8, nine levels: 1024-byte rows throughout. */
    CHECK(v9x_d3d_vi_gfx9_linear_chain(4ul, 256ul, 256ul, 9ul, offsets,
                                       pitches, &total) == V9X_TRUE);
    CHECK(pitches[8] == 1024ul && offsets[1] == 256ul * 1024ul &&
          total == (256ul + 128ul + 64ul + 32ul + 16ul + 8ul + 4ul + 2ul +
                    1ul) * 1024ul);
    CHECK(v9x_d3d_vi_gfx9_linear_chain(4ul, 0ul, 2ul, 1ul, offsets, pitches,
                                       &total) == V9X_FALSE);
    CHECK(v9x_d3d_vi_gfx9_linear_chain(4ul, 2ul, 2ul, 0ul, offsets, pitches,
                                       &total) == V9X_FALSE);
    CHECK(v9x_d3d_vi_gfx9_linear_chain(3ul, 2ul, 2ul, 1ul, offsets, pitches,
                                       &total) == V9X_FALSE);
}

/*
 * GFX9's linear layers (Phase 5b slices c and d), addrlib's
 * ComputeSurfaceLinearPadding with numSlices: every layer the whole
 * chain, the layers one after another (sliceSize = pitch x chain rows;
 * a 3D level keeps numSlices slices).
 */
static void test_gfx9_layout(void)
{
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 layer = 0ul;
    v9x_u32 total = 0ul;

    /* A 32 x 32 A8R8G8B8 cube, six levels: 256-byte rows, a layer of
     * 32 + 16 + 8 + 4 + 2 + 1 = 63 rows, six layers. */
    CHECK(v9x_d3d_vi_gfx9_layout(4ul, 32ul, 32ul, 6ul, 6ul, offsets,
                                 pitches, &layer, &total) == V9X_TRUE);
    CHECK(pitches[0] == 256ul && pitches[5] == 256ul);
    CHECK(offsets[1] == 32ul * 256ul && offsets[5] == 62ul * 256ul);
    CHECK(layer == 63ul * 256ul && total == 6ul * 63ul * 256ul);
    /* A 16 x 16 x 8 L16 volume, five levels: 31 rows a slice, eight
     * slices at every level. */
    CHECK(v9x_d3d_vi_gfx9_layout(2ul, 16ul, 16ul, 8ul, 5ul, offsets,
                                 pitches, &layer, &total) == V9X_TRUE);
    CHECK(layer == 31ul * 256ul && total == 8ul * 31ul * 256ul);
    /* A cube of one level: one face's rows a layer. */
    CHECK(v9x_d3d_vi_gfx9_layout(4ul, 8ul, 8ul, 6ul, 1ul, offsets,
                                 pitches, &layer, &total) == V9X_TRUE);
    CHECK(layer == 8ul * 256ul && total == 6ul * 8ul * 256ul);
    /* No layers is refused. */
    CHECK(v9x_d3d_vi_gfx9_layout(4ul, 32ul, 32ul, 0ul, 1ul, offsets,
                                 pitches, &layer, &total) == V9X_FALSE);
}

/*
 * A DXT texture's GFX9 placement: its whole chain, every level its texel
 * edges allow, in SW_4KB_S over its 4x4 blocks (gfx9_standard.h).
 */
static void test_gfx9_bc_chain(void)
{
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 levels = 0ul;
    v9x_u32 pitch = 0ul;
    v9x_u32 field = 0ul;
    v9x_u32 slice = 0ul;

    /* 256 x 256 DXT1: nine levels over 64 x 64 blocks, as
     * test_gfx9_standard.c works it. */
    CHECK(v9x_d3d_vi_gfx9_bc_chain(8ul, 256ul, 256ul, &levels, offsets,
                                   &pitch, &field, &slice) == V9X_TRUE);
    CHECK(levels == 9ul && pitch == 96ul && field == 96ul &&
          slice == 96ul * 64ul * 8ul && offsets[1] == 8192ul &&
          offsets[2] == 8ul * 4096ul + 2048ul);
    /* 6 x 6 DXT5: three levels, two blocks a side, all in one block's
     * tail, level 0 2 KiB into it. */
    CHECK(v9x_d3d_vi_gfx9_bc_chain(16ul, 6ul, 6ul, &levels, offsets,
                                   &pitch, &field, &slice) == V9X_TRUE);
    CHECK(levels == 3ul && offsets[0] == 2048ul && offsets[1] == 1536ul &&
          pitch == 16ul && field == 16ul && slice == 4096ul);
    CHECK(v9x_d3d_vi_gfx9_bc_chain(4ul, 8ul, 8ul, &levels, offsets, &pitch,
                                   &field, &slice) == V9X_FALSE);
}

/*
 * A linear cube on GFX9: level-major, each level's six faces one level's
 * face apart. M-VEYK4N read an 8 x 8 two-level cube's level-0 faces 2048
 * bytes apart (V9XD32 T19 Cube, boot 229), not the 3072 of a face holding
 * its chain as addrlib's linear padding says.
 */
static void test_gfx9_cube_layout(void)
{
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 slices[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 total = 0ul;

    CHECK(v9x_d3d_vi_gfx9_cube_layout(4ul, 8ul, 2ul, offsets, slices,
                                      pitches, &total) == V9X_TRUE);
    CHECK(offsets[0] == 0ul && slices[0] == 2048ul && pitches[0] == 256ul);
    CHECK(offsets[1] == 6ul * 2048ul && slices[1] == 1024ul &&
          pitches[1] == 256ul);
    CHECK(total == 6ul * 2048ul + 6ul * 1024ul);
    CHECK(v9x_d3d_vi_gfx9_cube_layout(4ul, 0ul, 1ul, offsets, slices,
                                      pitches, &total) == V9X_FALSE);
}

unsigned int v9x_run_d3d_vi_map_tests(void)
{
    failures = 0u;
    test_gfx9_cube_layout();
    test_gfx9();
    test_gfx9_linear_chain();
    test_gfx9_layout();
    test_gfx9_bc_chain();
    test_target();
    test_target_padding();
    test_depth();
    test_texture();
    test_mips();
    test_specular();
    test_blend();
    test_color_write();
    test_depth_bias();
    test_lod_bias();
    test_sampler9();
    test_texture_4k();
    test_stencil();
    test_volume_unit();
    test_built();
    test_decal_alpha_and_opaque();
    test_modulate_texel_alpha();
    test_explicit();
    test_two_units();
    test_shader_unit();
    test_shader_unit_cube_signed();
    test_bc_unit();
    return failures;
}
