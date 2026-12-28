#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_hsw_map.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

static int surface_object;
static V9X_R3D_LEVEL level;

/* An explicit 640x480 draw with a full-target scissor and an RGB mask, as
 * the render interface sends one (d3d_core.c, v9x_r3d_describe). */
static void base_draw(V9X_R3D_DRAW *draw)
{
    memset(draw, 0, sizeof(*draw));
    draw->target.width = 640ul;
    draw->target.height = 480ul;
    draw->explicit_state = 1ul;
    draw->scissor_right = 640ul;
    draw->scissor_bottom = 480ul;
    draw->write_mask = V9X_D3D_HSW_WRITE_RGB;
}

static void test_accepted(void)
{
    V9X_R3D_DRAW draw;

    base_draw(&draw);
    CHECK(v9x_d3d_hsw_explicit_refusal(&draw) == 0ul);
    /* A surface texture is the engine's to sample. */
    draw.texture.object = &surface_object;
    CHECK(v9x_d3d_hsw_explicit_refusal(&draw) == 0ul);
    /* A scissor past the target still covers it. */
    draw.scissor_right = 2048ul;
    draw.scissor_bottom = 2048ul;
    CHECK(v9x_d3d_hsw_explicit_refusal(&draw) == 0ul);
    /* Direct3D's draws state none of it. */
    memset(&draw, 0, sizeof(draw));
    draw.target.width = 640ul;
    draw.target.height = 480ul;
    CHECK(v9x_d3d_hsw_explicit_refusal(&draw) == 0ul);
}

static void test_refused(void)
{
    V9X_R3D_DRAW draw;

    /* CPU levels: the ICD's and Glide's default, which this engine drew
     * untextured before (plan step 1). */
    base_draw(&draw);
    draw.texture.levels = &level;
    draw.texture.level_count = 1ul;
    CHECK(v9x_d3d_hsw_explicit_refusal(&draw) ==
          V9X_D3D_HSW_REFUSE_CPU_TEXTURE);
    base_draw(&draw);
    draw.texture1.levels = &level;
    CHECK(v9x_d3d_hsw_explicit_refusal(&draw) ==
          V9X_D3D_HSW_REFUSE_CPU_TEXTURE);

    /* Step 2: a partial mask and a partial scissor are drawn, not refused
     * (v9x_d3d_hsw_write_disable, v9x_d3d_hsw_scissor below). */
    base_draw(&draw);
    draw.write_mask = 3ul;
    CHECK(v9x_d3d_hsw_explicit_refusal(&draw) == 0ul);
    base_draw(&draw);
    draw.scissor_left = 1ul;
    draw.scissor_bottom = 479ul;
    CHECK(v9x_d3d_hsw_explicit_refusal(&draw) == 0ul);
}

/* BLEND_STATE's write disables, 27:24 = A R G B (Vol 2d), from the render
 * interface's mask, R 1, G 2, B 4. Alpha is never masked: no ABI bit. */
static void test_write_disable(void)
{
    CHECK(v9x_d3d_hsw_write_disable(7ul) == 0u);
    CHECK(v9x_d3d_hsw_write_disable(0ul) == 7u);
    CHECK(v9x_d3d_hsw_write_disable(1ul) == 3u);  /* R only: G, B off */
    CHECK(v9x_d3d_hsw_write_disable(2ul) == 5u);  /* G only */
    CHECK(v9x_d3d_hsw_write_disable(4ul) == 6u);  /* B only */
    CHECK(v9x_d3d_hsw_write_disable(3ul) == 1u);  /* R G: B off */
}

/* The scissor as an inclusive drawing rectangle within the target: the
 * render interface's right and bottom are exclusive. Non-explicit draws
 * and covering scissors give the whole target; an empty one draws
 * nothing. */
static void test_scissor(void)
{
    V9X_R3D_DRAW draw;
    v9x_u32 rect[4];

    base_draw(&draw);
    CHECK(v9x_d3d_hsw_scissor(&draw, rect) == 1);
    CHECK(rect[0] == 0ul && rect[1] == 0ul && rect[2] == 639ul &&
          rect[3] == 479ul);
    draw.scissor_left = 16ul;
    draw.scissor_top = 8ul;
    draw.scissor_right = 320ul;
    draw.scissor_bottom = 240ul;
    CHECK(v9x_d3d_hsw_scissor(&draw, rect) == 1);
    CHECK(rect[0] == 16ul && rect[1] == 8ul && rect[2] == 319ul &&
          rect[3] == 239ul);
    /* Past the target: clamped. */
    draw.scissor_right = 2048ul;
    draw.scissor_bottom = 2048ul;
    CHECK(v9x_d3d_hsw_scissor(&draw, rect) == 1);
    CHECK(rect[2] == 639ul && rect[3] == 479ul);
    /* Empty or inverted, or wholly outside: nothing to draw. */
    draw.scissor_right = 16ul;
    CHECK(v9x_d3d_hsw_scissor(&draw, rect) == 0);
    base_draw(&draw);
    draw.scissor_top = 480ul;
    draw.scissor_bottom = 600ul;
    CHECK(v9x_d3d_hsw_scissor(&draw, rect) == 0);
    /* Direct3D's draw states no scissor: the whole target. */
    memset(&draw, 0, sizeof(draw));
    draw.target.width = 640ul;
    draw.target.height = 480ul;
    CHECK(v9x_d3d_hsw_scissor(&draw, rect) == 1);
    CHECK(rect[0] == 0ul && rect[2] == 639ul && rect[3] == 479ul);
}

/*
 * Two units, step 4. Table 3.18 per unit, Cf the incoming colour (unit 1's
 * is unit 0's result), against the generator's stages: TEXTURE (Ct, At),
 * DECAL (Ct, Af), MODULATE (Cf Ct, Af At), MODULATE_TEXALPHA (Cf Ct, At);
 * stage 1 MODULATE_TEX1 (C0 Ct1, A0 At1).
 */
static void test_two_unit_stages(void)
{
    v9x_u8 s0 = 0xffu;
    v9x_u8 s1 = 0xffu;

    /* Half-Life's lightmap pass: base REPLACE, lightmap MODULATE. */
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_REPLACE, 1,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              &s0, &s1) == 0ul);
    CHECK(s0 == V9X_HSW_PS_TEXTURE && s1 == V9X_HSW_PS_MODULATE_TEX1);
    /* REPLACE keeping the fragment's alpha is DECAL. */
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_FRAGMENT, 1,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              &s0, &s1) == 0ul);
    CHECK(s0 == V9X_HSW_PS_DECAL);
    /* MODULATE with modulated alpha, and with the texture's alpha. */
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              &s0, &s1) == 0ul);
    CHECK(s0 == V9X_HSW_PS_MODULATE);
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_REPLACE, 1,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              &s0, &s1) == 0ul);
    CHECK(s0 == V9X_HSW_PS_MODULATE_TEXALPHA);
    /* Without texture alpha (565), At is 1: MODULATE keeping the fragment's
     * alpha is MODULATE, REPLACE with modulated alpha is DECAL, and unit 1
     * keeping the fragment's alpha is MODULATE_TEX1. */
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_FRAGMENT, 0,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_FRAGMENT, 0,
              &s0, &s1) == 0ul);
    CHECK(s0 == V9X_HSW_PS_MODULATE && s1 == V9X_HSW_PS_MODULATE_TEX1);
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_MODULATE, 0,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 0,
              &s0, &s1) == 0ul);
    CHECK(s0 == V9X_HSW_PS_DECAL);

    /* With texture alpha those three have no named stage: they become the
     * general combines (since the second Direct3D stage, 2026-10-25),
     * worked by hand from intel_hsw_eu.h: stage 0 codes 6 + 3 c + a,
     * stage 1 codes 2 + 3 c + a. */
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_FRAGMENT, 1,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 0,
              &s0, &s1) == 0ul);
    CHECK(s0 == 9u && s1 == V9X_HSW_PS_MODULATE_TEX1);
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 0,
              &s0, &s1) == 0ul);
    CHECK(s0 == 8u);
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_REPLACE, 0,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_FRAGMENT, 1,
              &s0, &s1) == 0ul);
    CHECK(s0 == V9X_HSW_PS_TEXTURE && s1 == 5u);
    /* DECALALPHA on unit 0, unit 1 replacing, and Direct3D's ADD on either
     * unit: general combines too. */
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_DECALALPHA, V9X_R3D_ABI_ALPHAOP_FRAGMENT, 1,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              &s0, &s1) == 0ul);
    CHECK(s0 == 15u);
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_REPLACE, 1,
              V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_REPLACE, 1,
              &s0, &s1) == 0ul);
    CHECK(s1 == 3u);
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_COLOROP_ADD, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              V9X_R3D_COLOROP_ADD, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              &s0, &s1) == 0ul);
    CHECK(s0 == V9X_HSW_PS_ADD && s1 == 10u);
    /* The render interface's BLEND needs the environment colour: refused
     * on either unit. */
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_REPLACE, 1,
              V9X_R3D_ABI_COLOROP_BLEND, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              &s0, &s1) == V9X_D3D_HSW_REFUSE_COMBINE);
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_BLEND, V9X_R3D_ABI_ALPHAOP_REPLACE, 1,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              &s0, &s1) == V9X_D3D_HSW_REFUSE_COMBINE);
    CHECK(v9x_d3d_hsw_two_unit_stages(
              0ul, V9X_R3D_ABI_ALPHAOP_REPLACE, 1,
              V9X_R3D_ABI_COLOROP_MODULATE, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              &s0, &s1) == V9X_D3D_HSW_REFUSE_COMBINE);

    /* Direct3D's MODULATE2X, colour op 4 of the general combines: UT2004's
     * lightmap (base replaced, lightmap doubled, its alpha kept: stage 1
     * code 2 + 12 + 0, or + 2 where the lightmap has no alpha) and its
     * doubled base under it (stage 0 code 6 + 12 + 2). */
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_REPLACE, 1,
              V9X_R3D_COLOROP_MODULATE2X, V9X_R3D_ABI_ALPHAOP_FRAGMENT, 1,
              &s0, &s1) == 0ul);
    CHECK(s0 == V9X_HSW_PS_TEXTURE && s1 == 14u);
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_REPLACE, 1,
              V9X_R3D_COLOROP_MODULATE2X, V9X_R3D_ABI_ALPHAOP_FRAGMENT, 0,
              &s0, &s1) == 0ul);
    CHECK(s1 == 16u);
    CHECK(v9x_d3d_hsw_two_unit_stages(
              V9X_R3D_COLOROP_MODULATE2X, V9X_R3D_ABI_ALPHAOP_MODULATE, 1,
              V9X_R3D_COLOROP_MODULATE2X, V9X_R3D_ABI_ALPHAOP_FRAGMENT, 1,
              &s0, &s1) == 0ul);
    CHECK(s0 == 20u && s1 == 14u);
}

/*
 * One stage of MODULATE2X as a stage 0 code, by the DX5 blend the core
 * expressed it as (d3d_core.c v9x_d3d_dp2_express_stage): MODULATE takes
 * the texture's alpha when it has one, else the vertex's; MODULATEALPHA
 * multiplies them. 0 for any other blend.
 */
static void test_modulate2x_stage(void)
{
    v9x_u8 s0 = 0xffu;

    CHECK(v9x_d3d_hsw_modulate2x_stage(V9X_R3D_TEXOP_MODULATE, 1, &s0) &&
          s0 == 19u);
    CHECK(v9x_d3d_hsw_modulate2x_stage(V9X_R3D_TEXOP_MODULATE, 0, &s0) &&
          s0 == 18u);
    CHECK(v9x_d3d_hsw_modulate2x_stage(V9X_R3D_TEXOP_MODULATEALPHA, 1,
                                       &s0) &&
          s0 == 20u);
    s0 = 0xffu;
    CHECK(!v9x_d3d_hsw_modulate2x_stage(V9X_R3D_TEXOP_DECAL, 1, &s0) &&
          s0 == 0xffu);
}

/* The target's SURFACE_STATE format, and the write disables it needs: an
 * XRGB8888 target renders as B8G8R8A8 with alpha writes off, so the X byte
 * the clear wrote stays (docs\plans\32bpp-acceleration-and-3d.md). */
static void test_target(void)
{
    v9x_u16 format = 0u;
    v9x_u8 disable = 0xffu;

    CHECK(v9x_d3d_hsw_target(V9X_R3D_FORMAT_RGB565, 0ul, &format,
                             &disable));
    CHECK(format == V9X_HSW_FMT_B5G6R5_UNORM && disable == 0u);
    CHECK(v9x_d3d_hsw_target(V9X_R3D_FORMAT_XRGB1555, 0ul, &format,
                             &disable));
    CHECK(format == V9X_HSW_FMT_B5G5R5A1_UNORM && disable == 0u);
    CHECK(v9x_d3d_hsw_target(V9X_R3D_FORMAT_XRGB8888, 0ul, &format,
                             &disable));
    CHECK(format == V9X_HSW_FMT_B8G8R8A8_UNORM && disable == 8u);
    /* An A8R8G8B8 target (framebuffer alpha) keeps its alpha writes. */
    CHECK(v9x_d3d_hsw_target(V9X_R3D_FORMAT_XRGB8888, 1ul, &format,
                             &disable));
    CHECK(format == V9X_HSW_FMT_B8G8R8A8_UNORM && disable == 0u);
    /* The float targets, 16-21, as the float formats, nothing disabled. */
    CHECK(v9x_d3d_hsw_target(16ul, 0ul, &format, &disable));
    CHECK(format == 0x10eu && disable == 0u);
    CHECK(v9x_d3d_hsw_target(18ul, 0ul, &format, &disable));
    CHECK(format == 0x084u && disable == 0u);
    CHECK(v9x_d3d_hsw_target(19ul, 0ul, &format, &disable));
    CHECK(format == 0x0d8u);
    CHECK(v9x_d3d_hsw_target(21ul, 1ul, &format, &disable));
    CHECK(format == 0x000u && disable == 0u);
    CHECK(!v9x_d3d_hsw_target(22ul, 0ul, &format, &disable));
    CHECK(!v9x_d3d_hsw_target(15ul, 0ul, &format, &disable));
    format = 0x1234u;
    CHECK(!v9x_d3d_hsw_target(0ul, 0ul, &format, &disable));
    CHECK(!v9x_d3d_hsw_target(3ul, 0ul, &format, &disable));
    CHECK(format == 0x1234u);
}

/* The depth buffer's 3DSTATE_DEPTH_BUFFER format for its cell, and a
 * depth fill's value as the z the depth-only draw writes: D16 is
 * round(z x 65535), D24_UNORM_X8 round(z x 16777215) in bits 23:0 (Vol 2b
 * 3DSTATE_CLEAR_PARAMS). */
static void test_depth(void)
{
    v9x_u8 format = 0xffu;

    CHECK(v9x_d3d_hsw_depth_format(2ul, &format));
    CHECK(format == V9X_HSW_DEPTH_D16_UNORM);
    CHECK(v9x_d3d_hsw_depth_format(4ul, &format));
    CHECK(format == V9X_HSW_DEPTH_D24_UNORM_X8);
    format = 0x55u;
    CHECK(!v9x_d3d_hsw_depth_format(3ul, &format));
    CHECK(!v9x_d3d_hsw_depth_format(0ul, &format));
    CHECK(format == 0x55u);

    CHECK(v9x_d3d_hsw_fill_z(0xfffful, 2ul) == 1.0f);
    CHECK(v9x_d3d_hsw_fill_z(0ul, 2ul) == 0.0f);
    CHECK(v9x_d3d_hsw_fill_z(0x00fffffful, 4ul) == 1.0f);
    CHECK(v9x_d3d_hsw_fill_z(0ul, 4ul) == 0.0f);
    /* The cell's own bits only: above them is not depth. */
    CHECK(v9x_d3d_hsw_fill_z(0xfffffffful, 4ul) == 1.0f);
    CHECK(v9x_d3d_hsw_fill_z(0x0001fffful, 2ul) == 1.0f);
    /* A 24-bit midpoint is not rounded to a 16-bit one, which would be 128
     * steps out. Within one step is all a float z can carry here: at 0.5 its
     * own step is 6e-8, one 24-bit step, and the vertex's z is a float. */
    CHECK((double)v9x_d3d_hsw_fill_z(0x00800000ul, 4ul) * 16777215.0 >
          8388606.5);
    CHECK((double)v9x_d3d_hsw_fill_z(0x00800000ul, 4ul) * 16777215.0 <
          8388609.5);
}

/* Signed textures (d3d_hsw_map.h): Q8W8V8U8 and V8U8 named by their
 * D3DFORMAT, V8U8 by DirectX 7's BUMPDUDV; nothing else. */
static void test_signed_format(void)
{
    v9x_u16 format = 0u;
    int alpha = -1;
    v9x_u32 bytes = 0ul;

    CHECK(v9x_d3d_hsw_signed_format(V9X_D3D_HSW_DDPF_D3DFORMAT,
                                    V9X_D3D_HSW_D3DFMT_Q8W8V8U8, 0ul, 0ul,
                                    0ul, 0ul, &format, &alpha, &bytes));
    CHECK(format == V9X_HSW_FMT_R8G8B8A8_SNORM && alpha == 1 &&
          bytes == 4ul);
    CHECK(v9x_d3d_hsw_signed_format(V9X_D3D_HSW_DDPF_FOURCC,
                                    V9X_D3D_HSW_D3DFMT_V8U8, 0ul, 0ul, 0ul,
                                    0ul, &format, &alpha, &bytes));
    CHECK(format == V9X_HSW_FMT_R8G8_SNORM && alpha == 0 && bytes == 2ul);
    format = 0u;
    CHECK(v9x_d3d_hsw_signed_format(V9X_D3D_HSW_DDPF_BUMPDUDV, 0ul, 16ul,
                                    0x00fful, 0xff00ul, 0ul, &format,
                                    &alpha, &bytes));
    CHECK(format == V9X_HSW_FMT_R8G8_SNORM && bytes == 2ul);

    /* The two with a luminance, by D3DFORMAT: L6V5U5 (61) and X8L8V8U8
     * (62), du and dv signed below an unsigned luminance, no alpha. */
    CHECK(v9x_d3d_hsw_signed_format(V9X_D3D_HSW_DDPF_D3DFORMAT,
                                    V9X_D3D_HSW_D3DFMT_L6V5U5, 0ul, 0ul,
                                    0ul, 0ul, &format, &alpha, &bytes));
    CHECK(format == V9X_HSW_FMT_R5G5_SNORM_B6_UNORM && alpha == 0 &&
          bytes == 2ul);
    CHECK(v9x_d3d_hsw_signed_format(V9X_D3D_HSW_DDPF_FOURCC,
                                    V9X_D3D_HSW_D3DFMT_X8L8V8U8, 0ul, 0ul,
                                    0ul, 0ul, &format, &alpha, &bytes));
    CHECK(format == V9X_HSW_FMT_X8B8_UNORM_G8R8_SNORM && alpha == 0 &&
          bytes == 4ul);
    /* And as the DirectX 8 runtime describes them to the driver: BUMPDUDV
     * and BUMPLUMINANCE (000C0000h) with du, dv and luminance masks. */
    format = 0u;
    CHECK(v9x_d3d_hsw_signed_format(0x000c0000ul, 0ul, 32ul, 0x00fful,
                                    0xff00ul, 0x00ff0000ul, &format, &alpha,
                                    &bytes));
    CHECK(format == V9X_HSW_FMT_X8B8_UNORM_G8R8_SNORM && bytes == 4ul);
    CHECK(v9x_d3d_hsw_signed_format(0x000c0000ul, 0ul, 16ul, 0x001ful,
                                    0x03e0ul, 0xfc00ul, &format, &alpha,
                                    &bytes));
    CHECK(format == V9X_HSW_FMT_R5G5_SNORM_B6_UNORM && bytes == 2ul);

    /* Refused, nothing written: an RGB format, another D3DFORMAT,
     * a bump description with masks that are neither format's. */
    format = 0x1234u;
    alpha = -1;
    bytes = 7ul;
    CHECK(!v9x_d3d_hsw_signed_format(0x40ul, 0ul, 32ul, 0x00ff0000ul,
                                     0x0000ff00ul, 0x000000fful, &format,
                                     &alpha, &bytes));
    CHECK(!v9x_d3d_hsw_signed_format(V9X_D3D_HSW_DDPF_D3DFORMAT, 64ul, 0ul,
                                     0ul, 0ul, 0ul, &format, &alpha,
                                     &bytes));
    CHECK(!v9x_d3d_hsw_signed_format(V9X_D3D_HSW_DDPF_BUMPDUDV, 0ul, 16ul,
                                     0x00fful, 0xff00ul, 0x00ff0000ul,
                                     &format, &alpha, &bytes));
    CHECK(!v9x_d3d_hsw_signed_format(V9X_D3D_HSW_DDPF_BUMPDUDV, 0ul, 32ul,
                                     0x001ful, 0x03e0ul, 0xfc00ul, &format,
                                     &alpha, &bytes));
    CHECK(format == 0x1234u && alpha == -1 && bytes == 7ul);
}

/* L16 (81) by D3DFORMAT or FourCC, or by DDPF_LUMINANCE, 16 bits, mask
 * FFFFh and no alpha, as L16_UNORM (112h), two bytes, no alpha; nothing
 * else. 3DMark03's 128-cubed volumes are L16. */
static void test_luminance_format(void)
{
    v9x_u16 format = 0x1234u;
    int alpha = -1;
    v9x_u32 bytes = 7ul;

    CHECK(v9x_d3d_hsw_luminance_format(V9X_D3D_HSW_DDPF_D3DFORMAT, 81ul,
                                       0ul, 0ul, &format, &alpha, &bytes));
    CHECK(format == 0x112u && alpha == 0 && bytes == 2ul);
    format = 0x1234u;
    CHECK(v9x_d3d_hsw_luminance_format(V9X_D3D_HSW_DDPF_FOURCC, 81ul, 0ul,
                                       0ul, &format, &alpha, &bytes));
    CHECK(format == 0x112u);
    format = 0x1234u;
    CHECK(v9x_d3d_hsw_luminance_format(0x00020000ul, 0ul, 16ul, 0xfffful,
                                       &format, &alpha, &bytes));
    CHECK(format == 0x112u);

    format = 0x1234u;
    alpha = -1;
    bytes = 7ul;
    /* L8, A8L8 (alpha pixels), another D3DFORMAT, a plain RGB format. */
    CHECK(!v9x_d3d_hsw_luminance_format(0x00020000ul, 0ul, 8ul, 0xfful,
                                        &format, &alpha, &bytes));
    CHECK(!v9x_d3d_hsw_luminance_format(0x00020001ul, 0ul, 16ul, 0xfful,
                                        &format, &alpha, &bytes));
    CHECK(!v9x_d3d_hsw_luminance_format(V9X_D3D_HSW_DDPF_D3DFORMAT, 50ul,
                                        0ul, 0ul, &format, &alpha, &bytes));
    CHECK(!v9x_d3d_hsw_luminance_format(0x40ul, 0ul, 16ul, 0xfffful,
                                        &format, &alpha, &bytes));
    CHECK(format == 0x1234u && alpha == -1 && bytes == 7ul);
}

/* The six float formats by D3DFORMAT or FourCC (111-116) as R16_FLOAT
 * 10Eh, R16G16_FLOAT D0h, R16G16B16A16_FLOAT 84h, R32_FLOAT D8h,
 * R32G32_FLOAT 85h, R32G32B32A32_FLOAT 0, with their bytes and alpha only
 * on the four-channel two; 110, 117 and an RGB format refused. */
static void test_float_format(void)
{
    static const v9x_u16 want[6] = { 0x10eu, 0x0d0u, 0x084u,
                                     0x0d8u, 0x085u, 0x000u };
    static const v9x_u32 size[6] = { 2ul, 4ul, 8ul, 4ul, 8ul, 16ul };
    static const int alpha_of[6] = { 0, 0, 1, 0, 0, 1 };
    v9x_u16 format;
    int alpha;
    v9x_u32 bytes;
    v9x_u32 i;

    for (i = 0ul; i < 6ul; ++i) {
        format = 0x1234u;
        alpha = -1;
        bytes = 0ul;
        CHECK(v9x_d3d_hsw_float_format(V9X_D3D_HSW_DDPF_D3DFORMAT,
                                       111ul + i, &format, &alpha, &bytes));
        CHECK(format == want[i] && alpha == alpha_of[i] && bytes == size[i]);
    }
    format = 0x1234u;
    CHECK(v9x_d3d_hsw_float_format(V9X_D3D_HSW_DDPF_FOURCC, 113ul, &format,
                                   &alpha, &bytes));
    CHECK(format == 0x084u);

    format = 0x1234u;
    alpha = -1;
    bytes = 7ul;
    CHECK(!v9x_d3d_hsw_float_format(V9X_D3D_HSW_DDPF_D3DFORMAT, 110ul,
                                    &format, &alpha, &bytes));
    CHECK(!v9x_d3d_hsw_float_format(V9X_D3D_HSW_DDPF_D3DFORMAT, 117ul,
                                    &format, &alpha, &bytes));
    CHECK(!v9x_d3d_hsw_float_format(0x40ul, 114ul, &format, &alpha,
                                    &bytes));
    CHECK(format == 0x1234u && alpha == -1 && bytes == 7ul);
}

/* DXT1, DXT3 and DXT5 by FourCC (or D3DFORMAT, the same code) as BC1-3:
 * block bytes 8, 16, 16; DXT1's punch-through alpha counts as alpha. */
static void test_bc_format(void)
{
    v9x_u16 format = 0u;
    int alpha = -1;
    v9x_u32 block = 0ul;

    CHECK(v9x_d3d_hsw_bc_format(V9X_D3D_HSW_DDPF_FOURCC,
                                V9X_D3D_HSW_FOURCC_DXT1, &format, &alpha,
                                &block));
    CHECK(format == V9X_HSW_FMT_BC1_UNORM && alpha == 1 && block == 8ul);
    CHECK(v9x_d3d_hsw_bc_format(V9X_D3D_HSW_DDPF_D3DFORMAT,
                                V9X_D3D_HSW_FOURCC_DXT3, &format, &alpha,
                                &block));
    CHECK(format == V9X_HSW_FMT_BC2_UNORM && alpha == 1 && block == 16ul);
    CHECK(v9x_d3d_hsw_bc_format(V9X_D3D_HSW_DDPF_FOURCC,
                                V9X_D3D_HSW_FOURCC_DXT5, &format, &alpha,
                                &block));
    CHECK(format == V9X_HSW_FMT_BC3_UNORM && alpha == 1 && block == 16ul);

    /* Refused, nothing written: no FourCC flag, a premultiplied DXT2,
     * a signed format. */
    format = 0x1234u;
    alpha = -1;
    block = 7ul;
    CHECK(!v9x_d3d_hsw_bc_format(0x40ul, V9X_D3D_HSW_FOURCC_DXT1, &format,
                                 &alpha, &block));
    CHECK(!v9x_d3d_hsw_bc_format(V9X_D3D_HSW_DDPF_FOURCC, 0x32545844ul,
                                 &format, &alpha, &block));
    CHECK(!v9x_d3d_hsw_bc_format(V9X_D3D_HSW_DDPF_FOURCC,
                                 V9X_D3D_HSW_D3DFMT_Q8W8V8U8, &format,
                                 &alpha, &block));
    CHECK(format == 0x1234u && alpha == -1 && block == 7ul);
}

/*
 * A texture tree the heap had no room for. An RGB one is left to
 * DirectDraw, which can size it. A DXT or signed one has no bit count, so
 * DirectDraw's own surface does not hold it: it is answered out of video
 * memory, and the runtime evicts managed textures and tries again, as
 * Gen3 does. Left to DirectDraw, a DXT1 chain declined for room hung the
 * HD 4600's render engine in 3DMark 2001 SE's Car Chase (the 4570,
 * 2026-11-13). Any other reason is left to DirectDraw as before.
 */
static void test_unplaced(void)
{
    CHECK(v9x_d3d_hsw_unplaced_out_of_memory(V9X_D3D_HSW_PLACE_ALLOC, 0));
    CHECK(!v9x_d3d_hsw_unplaced_out_of_memory(V9X_D3D_HSW_PLACE_ALLOC, 1));
    CHECK(!v9x_d3d_hsw_unplaced_out_of_memory(1ul, 0));
    CHECK(!v9x_d3d_hsw_unplaced_out_of_memory(2ul, 0));
    CHECK(!v9x_d3d_hsw_unplaced_out_of_memory(5ul, 0));
    CHECK(!v9x_d3d_hsw_unplaced_out_of_memory(0ul, 0));
}

/* A texture's layout as the sampler's format, its alpha and its texel
 * size: the three 16-bit layouts as before, and the two 32-bit ones. */
static void test_texel_format(void)
{
    v9x_u16 format = 0u;
    int alpha = -1;
    v9x_u32 bytes = 0ul;

    CHECK(v9x_d3d_hsw_texel_format(16ul, 0, 0xf800ul, 0x07e0ul, 0x001ful,
                                   0ul, &format, &alpha, &bytes));
    CHECK(format == V9X_HSW_FMT_B5G6R5_UNORM && alpha == 0 && bytes == 2ul);
    CHECK(v9x_d3d_hsw_texel_format(16ul, 1, 0x7c00ul, 0x03e0ul, 0x001ful,
                                   0x8000ul, &format, &alpha, &bytes));
    CHECK(format == V9X_HSW_FMT_B5G5R5A1_UNORM && alpha == 1 &&
          bytes == 2ul);
    CHECK(v9x_d3d_hsw_texel_format(16ul, 1, 0x0f00ul, 0x00f0ul, 0x000ful,
                                   0xf000ul, &format, &alpha, &bytes));
    CHECK(format == V9X_HSW_FMT_B4G4R4A4_UNORM && alpha == 1 &&
          bytes == 2ul);
    CHECK(v9x_d3d_hsw_texel_format(32ul, 1, 0x00ff0000ul, 0x0000ff00ul,
                                   0x000000fful, 0xff000000ul, &format,
                                   &alpha, &bytes));
    CHECK(format == V9X_HSW_FMT_B8G8R8A8_UNORM && alpha == 1 &&
          bytes == 4ul);
    CHECK(v9x_d3d_hsw_texel_format(32ul, 0, 0x00ff0000ul, 0x0000ff00ul,
                                   0x000000fful, 0ul, &format, &alpha,
                                   &bytes));
    CHECK(format == V9X_HSW_FMT_B8G8R8X8_UNORM && alpha == 0 &&
          bytes == 4ul);

    /* An alpha mask without the alpha flag is not alpha, as the 565 path
     * always read it: XRGB8888. */
    CHECK(v9x_d3d_hsw_texel_format(32ul, 0, 0x00ff0000ul, 0x0000ff00ul,
                                   0x000000fful, 0xff000000ul, &format,
                                   &alpha, &bytes));
    CHECK(format == V9X_HSW_FMT_B8G8R8X8_UNORM && alpha == 0);

    /* Refused, and nothing written: 1555 with no alpha flag (XRGB1555 is
     * not offered), ABGR order, 24-bit, and a 565 claiming alpha. */
    format = 0x1234u;
    alpha = -1;
    bytes = 7ul;
    CHECK(!v9x_d3d_hsw_texel_format(16ul, 0, 0x7c00ul, 0x03e0ul, 0x001ful,
                                    0ul, &format, &alpha, &bytes));
    CHECK(!v9x_d3d_hsw_texel_format(32ul, 1, 0x000000fful, 0x0000ff00ul,
                                    0x00ff0000ul, 0xff000000ul, &format,
                                    &alpha, &bytes));
    CHECK(!v9x_d3d_hsw_texel_format(24ul, 0, 0x00ff0000ul, 0x0000ff00ul,
                                    0x000000fful, 0ul, &format, &alpha,
                                    &bytes));
    CHECK(!v9x_d3d_hsw_texel_format(16ul, 1, 0xf800ul, 0x07e0ul, 0x001ful,
                                    0ul, &format, &alpha, &bytes));
    CHECK(format == 0x1234u && alpha == -1 && bytes == 7ul);
}

/* Only a keyed texture under COLORKEYENABLE refuses: FS98 turns keying on
 * for unkeyed textures. */
static void test_key_refused(void)
{
    CHECK(!v9x_d3d_hsw_key_refused(0ul, 0, 0));
    CHECK(!v9x_d3d_hsw_key_refused(0ul, 1, 1));
    CHECK(!v9x_d3d_hsw_key_refused(1ul, 0, 0));
    CHECK(v9x_d3d_hsw_key_refused(1ul, 1, 0));
    CHECK(v9x_d3d_hsw_key_refused(1ul, 0, 1));
}

/* A key as the kernel takes it: its fields without alpha, marked with the
 * layout, so black - Incoming's key - is not "no key". */
static void test_color_key(void)
{
    CHECK(v9x_d3d_hsw_color_key(V9X_HSW_FMT_B5G6R5_UNORM, 0ul) ==
          0x01000000ul);
    CHECK(v9x_d3d_hsw_color_key(V9X_HSW_FMT_B5G6R5_UNORM, 0xabcd07e0ul) ==
          0x010007e0ul);
    CHECK(v9x_d3d_hsw_color_key(V9X_HSW_FMT_B5G5R5A1_UNORM, 0xfc1ful) ==
          0x02007c1ful);
    CHECK(v9x_d3d_hsw_color_key(V9X_HSW_FMT_B4G4R4A4_UNORM, 0xff0ful) ==
          0x03000f0ful);
    CHECK(v9x_d3d_hsw_color_key(V9X_HSW_FMT_B8G8R8A8_UNORM, 0xffff00fful) ==
          0x04ff00fful);
    CHECK(v9x_d3d_hsw_color_key(V9X_HSW_FMT_B8G8R8X8_UNORM, 0x00123456ul) ==
          0x04123456ul);
    CHECK(v9x_d3d_hsw_color_key(V9X_HSW_FMT_BC1_UNORM, 0ul) == 0ul);
    CHECK(v9x_d3d_hsw_color_key(V9X_HSW_FMT_L8_UNORM, 0ul) == 0ul);
}

/* H5f1: DirectX 9's blending as BLEND_STATE and the blend constant. */
static void blend_draw(V9X_R3D_DRAW *draw, v9x_u32 src, v9x_u32 dst,
                       v9x_u32 op)
{
    memset(draw, 0, sizeof(*draw));
    draw->blend_enable = 1ul;
    draw->src_blend = src;
    draw->dst_blend = dst;
    draw->blend_op = op;
}

static void blend_zero(struct v9x_hsw_blend *blend)
{
    memset(blend, 0, sizeof(*blend));
}

static void test_blend(void)
{
    V9X_R3D_DRAW draw;
    struct v9x_hsw_blend b;
    v9x_u32 constant[4];

    /* The DirectX 6 pair, op 0 (every other caller) as ADD. */
    blend_draw(&draw, V9X_R3D_BLEND_SRCALPHA, V9X_R3D_BLEND_INVSRCALPHA, 0ul);
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant));
    CHECK(b.enable == 1u && b.color_function == 0u);
    CHECK(b.src_factor == 0x03u && b.dst_factor == 0x13u);
    CHECK(b.write_disable == 0u);

    /* The ops: SUBTRACT 1, REVSUBTRACT 2; MIN and MAX with ONE factors. */
    blend_draw(&draw, V9X_R3D_BLEND_ONE, V9X_R3D_BLEND_ONE,
               V9X_R3D_BLENDOP_SUBTRACT);
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant) && b.color_function == 1u);
    draw.blend_op = V9X_R3D_BLENDOP_REVSUBTRACT;
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant) && b.color_function == 2u);
    blend_draw(&draw, V9X_R3D_BLEND_SRCALPHA, V9X_R3D_BLEND_ZERO,
               V9X_R3D_BLENDOP_MIN);
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant));
    CHECK(b.color_function == 3u && b.src_factor == 0x01u &&
          b.dst_factor == 0x01u);
    draw.blend_op = V9X_R3D_BLENDOP_MAX;
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant));
    CHECK(b.color_function == 4u && b.src_factor == 0x01u &&
          b.dst_factor == 0x01u);
    draw.blend_op = V9X_R3D_BLENDOP_MAX + 1ul;
    CHECK(!v9x_d3d_hsw_blend(&draw, &b, constant));

    /* BOTH* as a source sets both; the stated destination is not read. */
    blend_draw(&draw, V9X_R3D_BLEND_BOTHSRCALPHA, V9X_R3D_BLEND_ZERO, 0ul);
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant));
    CHECK(b.src_factor == 0x03u && b.dst_factor == 0x13u);
    blend_draw(&draw, V9X_R3D_BLEND_BOTHINVSRCALPHA, V9X_R3D_BLEND_ONE, 0ul);
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant));
    CHECK(b.src_factor == 0x13u && b.dst_factor == 0x03u);

    /* Destination alpha reads as 1 on a target without alpha, and as the
     * target's own (DST_ALPHA 04h, INV_DST_ALPHA 14h) on an A8R8G8B8 one. */
    blend_draw(&draw, V9X_R3D_BLEND_DESTALPHA, V9X_R3D_BLEND_INVDESTALPHA,
               0ul);
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant));
    CHECK(b.src_factor == 0x01u && b.dst_factor == 0x11u);
    draw.target_alpha = 1ul;
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant));
    CHECK(b.src_factor == 0x04u && b.dst_factor == 0x14u);

    /* The factor and its inverse, with the D3DCOLOR in the constant as
     * red, green, blue, alpha floats. */
    blend_draw(&draw, V9X_R3D_BLEND_BLENDFACTOR,
               V9X_R3D_BLEND_INVBLENDFACTOR, 0ul);
    draw.blend_factor = 0x80ff0033ul;
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant));
    CHECK(b.src_factor == 0x07u && b.dst_factor == 0x17u);
    CHECK(constant[0] == 0x3f800000ul);   /* FF: 1.0 */
    CHECK(constant[1] == 0x00000000ul);   /* 00: 0.0 */
    CHECK(constant[2] == 0x3e4ccccdul);   /* 33: 0.2 */
    CHECK(constant[3] == 0x3f008081ul);   /* 80: 128/255 */

    /* A factor past the list is refused. */
    blend_draw(&draw, 16ul, V9X_R3D_BLEND_ONE, 0ul);
    blend_zero(&b);
    CHECK(!v9x_d3d_hsw_blend(&draw, &b, constant));

    /* COLORWRITEENABLE: red 1, green 2, blue 4, alpha 8 off, as the
     * nibble's R 4, G 2, B 1, A 8, ORed into what is there; without
     * blending too. */
    blend_draw(&draw, V9X_R3D_BLEND_ONE, V9X_R3D_BLEND_ZERO, 0ul);
    draw.blend_enable = 0ul;
    draw.color_write_off = 1ul;
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant));
    CHECK(b.enable == 0u && b.write_disable == 4u);
    draw.color_write_off = 4ul;
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant) && b.write_disable == 1u);
    draw.color_write_off = 2ul;
    b.write_disable = 8u;
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant) && b.write_disable == 10u);
    draw.color_write_off = 15ul;
    blend_zero(&b);
    CHECK(v9x_d3d_hsw_blend(&draw, &b, constant) && b.write_disable == 15u);
}

/* H5f2: depth bias in steps of the format, the slope scale as it is, and
 * the LOD bias as S4.8 in 13 bits. Float bits: 1/65536 37800000h, 1/2^24
 * 33800000h, 1.0 3F800000h, 2.0 40000000h, -1.0 BF800000h. */
static void test_bias(void)
{
    v9x_u32 constant = 1ul;
    v9x_u32 scale = 1ul;

    CHECK(!v9x_d3d_hsw_depth_offset(0ul, 0ul, 2ul, &constant, &scale));
    CHECK(constant == 0ul && scale == 0ul);
    /* One step of D16 is 1.0; one of D24 as well. */
    CHECK(v9x_d3d_hsw_depth_offset(0x37800000ul, 0ul, 2ul, &constant, &scale));
    CHECK(constant == 0x3f800000ul && scale == 0ul);
    CHECK(v9x_d3d_hsw_depth_offset(0x33800000ul, 0ul, 4ul, &constant, &scale));
    CHECK(constant == 0x3f800000ul);
    /* A negative bias stays negative; the scale passes through. */
    CHECK(v9x_d3d_hsw_depth_offset(0xb7800000ul, 0x40000000ul, 2ul, &constant,
                                   &scale));
    CHECK(constant == 0xbf800000ul && scale == 0x40000000ul);
    CHECK(v9x_d3d_hsw_depth_offset(0ul, 0x3f800000ul, 4ul, &constant, &scale));
    CHECK(constant == 0ul && scale == 0x3f800000ul);

    CHECK(v9x_d3d_hsw_lod_bias(0ul) == 0u);
    CHECK(v9x_d3d_hsw_lod_bias(0x3f800000ul) == 0x0100u);   /* 1.0 */
    CHECK(v9x_d3d_hsw_lod_bias(0xbf800000ul) == 0x1f00u);   /* -1.0 */
    CHECK(v9x_d3d_hsw_lod_bias(0x3fc00000ul) == 0x0180u);   /* 1.5 */
    CHECK(v9x_d3d_hsw_lod_bias(0x42000000ul) == 0x0fffu);   /* 32: max */
    CHECK(v9x_d3d_hsw_lod_bias(0xc2000000ul) == 0x1000u);   /* -32: -16 */
    CHECK(v9x_d3d_hsw_lod_bias(0x7fc00000ul) == 0u);        /* NaN */
}

/* H5f3: each axis's mode in DW3 (X 8:6, Y 5:3, Z 2:0), the anisotropy at
 * 21:19, and the border colour as floats. */
static void test_sampler(void)
{
    V9X_R3D_TEXTURE t;
    v9x_u32 dw3 = 0x12345678ul;
    v9x_u32 floats[4];

    memset(&t, 0, sizeof(t));
    t.address = V9X_R3D_ADDRESS_WRAP;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == 0ul);
    t.address = V9X_R3D_ADDRESS_MIRROR;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == 0x49ul);
    t.address = V9X_R3D_ADDRESS_CLAMP;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == 0x92ul);
    t.address = V9X_R3D_ADDRESS_BORDER;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == 0x124ul);
    t.address = V9X_R3D_ADDRESS_MIRRORONCE;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == 0x16dul);
    /* U WRAP, V BORDER, the third axis the combined CLAMP. */
    t.address = V9X_R3D_ADDRESS_CLAMP;
    t.address_u = V9X_R3D_ADDRESS_WRAP;
    t.address_v = V9X_R3D_ADDRESS_BORDER;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == 0x022ul);
    /* U MIRRORONCE alone stated. */
    t.address_v = 0ul;
    t.address_u = V9X_R3D_ADDRESS_MIRRORONCE;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == 0x152ul);
    /* An unknown mode on any axis is refused, dw3 untouched. */
    dw3 = 7ul;
    t.address_u = 6ul;
    CHECK(!v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == 7ul);
    t.address_u = 0ul;
    t.address = 0ul;
    CHECK(!v9x_d3d_hsw_sampler_dw3(&t, &dw3));

    /* Anisotropy: 1 none, 2 ratio 0, 8 ratio 3, 16 ratio 7, past 16 as
     * 16, an odd 5 as 4. */
    t.address = V9X_R3D_ADDRESS_WRAP;
    t.anisotropy = 1ul;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == 0ul);
    t.anisotropy = 2ul;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == 0ul);
    t.anisotropy = 8ul;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == (3ul << 19));
    t.anisotropy = 16ul;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == (7ul << 19));
    t.anisotropy = 64ul;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == (7ul << 19));
    t.anisotropy = 5ul;
    CHECK(v9x_d3d_hsw_sampler_dw3(&t, &dw3) && dw3 == (1ul << 19));

    /* FF2060A0: alpha FF, red 20, green 60, blue A0, as R G B A. */
    v9x_d3d_hsw_border_floats(0xff2060a0ul, floats);
    CHECK(floats[0] == 0x3e008081ul);   /* 20h: 32/255 */
    CHECK(floats[1] == 0x3ec0c0c1ul);   /* 60h: 96/255 */
    CHECK(floats[2] == 0x3f20a0a1ul);   /* A0h: 160/255 */
    CHECK(floats[3] == 0x3f800000ul);
    v9x_d3d_hsw_border_floats(0ul, floats);
    CHECK(floats[0] == 0ul && floats[3] == 0ul);
}

/* H5f4: Direct3D's stencil as Gen's: functions (ALWAYS 0), the op order
 * (INVERT 7, INCR 5, DECR 6), two-sided's back face, and the faces
 * exchanged when SF's front is counter-clockwise. */
static void test_stencil(void)
{
    V9X_R3D_STENCIL s;
    struct v9x_hsw_stencil out;
    v9x_u8 ref = 9u;

    memset(&s, 0, sizeof(s));
    CHECK(v9x_d3d_hsw_stencil(&s, 0, &out, &ref));
    CHECK(out.enable == 0u && ref == 0u);

    s.enable = 1ul;
    s.func = V9X_R3D_CMP_ALWAYS;
    s.fail = V9X_R3D_STENCILOP_KEEP;
    s.zfail = V9X_R3D_STENCILOP_INVERT;
    s.pass = V9X_R3D_STENCILOP_REPLACE;
    s.ref = 0x1234ul;
    s.mask = 0xfffffff0ul;
    s.write_mask = 0x0ful;
    CHECK(v9x_d3d_hsw_stencil(&s, 0, &out, &ref));
    CHECK(out.enable == 1u && out.two_sided == 0u);
    CHECK(out.function == 0u && out.fail == 0u && out.depth_fail == 7u &&
          out.pass == 2u);
    CHECK(out.test_mask == 0xf0u && out.write_mask == 0x0fu && ref == 0x34u);

    s.func = V9X_R3D_CMP_GREATEREQUAL;
    s.fail = V9X_R3D_STENCILOP_INCRSAT;
    s.zfail = V9X_R3D_STENCILOP_INCR;
    s.pass = V9X_R3D_STENCILOP_DECR;
    s.two_sided = 1ul;
    s.ccw_func = V9X_R3D_CMP_NEVER;
    s.ccw_fail = V9X_R3D_STENCILOP_ZERO;
    s.ccw_zfail = V9X_R3D_STENCILOP_DECRSAT;
    s.ccw_pass = V9X_R3D_STENCILOP_KEEP;
    CHECK(v9x_d3d_hsw_stencil(&s, 0, &out, &ref));
    CHECK(out.function == 7u && out.fail == 3u && out.depth_fail == 5u &&
          out.pass == 6u);
    CHECK(out.two_sided == 1u && out.back_function == 1u &&
          out.back_fail == 1u && out.back_depth_fail == 4u &&
          out.back_pass == 0u);
    /* SF's front counter-clockwise: the CCW ops are the front's. */
    CHECK(v9x_d3d_hsw_stencil(&s, 1, &out, &ref));
    CHECK(out.function == 1u && out.back_function == 7u &&
          out.depth_fail == 4u && out.back_depth_fail == 5u);

    /* An op past the list is refused. */
    s.ccw_pass = 9ul;
    CHECK(!v9x_d3d_hsw_stencil(&s, 0, &out, &ref));
}

static void test_surface_room(void)
{
    /* 3DMark 2001 SE's screen: 3 MiB, and with a stencil plane 4.5. */
    CHECK(v9x_d3d_hsw_surface_room(1024ul, 768ul, 32ul, 0) == 0x300000ul);
    CHECK(v9x_d3d_hsw_surface_room(1024ul, 768ul, 32ul, 1) == 0x480000ul);
    /* Rounded up, never down. */
    CHECK(v9x_d3d_hsw_surface_room(1ul, 1ul, 16ul, 0) == 512ul * 32ul);
    CHECK(v9x_d3d_hsw_surface_room(257ul, 33ul, 16ul, 0) == 1024ul * 64ul);
    /* A float target's FourCC has no bit count. */
    CHECK(v9x_d3d_hsw_surface_room(256ul, 256ul, 0ul, 0) == 0x100000ul);
}

unsigned int v9x_run_d3d_hsw_map_tests(void)
{
    failures = 0u;
    test_stencil();
    test_sampler();
    test_bias();
    test_blend();
    test_key_refused();
    test_color_key();
    test_texel_format();
    test_signed_format();
    test_luminance_format();
    test_float_format();
    test_bc_format();
    test_unplaced();
    test_surface_room();
    test_target();
    test_depth();
    test_accepted();
    test_refused();
    test_write_disable();
    test_scissor();
    test_two_unit_stages();
    test_modulate2x_stage();
    return failures;
}
