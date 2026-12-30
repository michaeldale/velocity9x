/*
 * Tests for the Direct3D-to-neutral state translation.
 *
 * Two things are held: that the neutral vocabulary's numbers are
 * d3dtypes.h's (through a table, so the comparison is made at run time),
 * and that every raw field lands in the draw field an engine will read it
 * from - the engines were moved one at a time onto V9X_R3D_DRAW, and a raw
 * value routed to the wrong field would draw a plausible wrong picture
 * rather than fail.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/r3d_abi.h"
#include "../../src/display32/d3d/d3d_state.h"

static unsigned int state_failures = 0u;

#define SCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++state_failures; \
    } \
} while (0)

/* d3dtypes.h, DirectX 6: value, then the neutral constant. */
static const unsigned long state_pairs[][2] = {
    { 1ul, V9X_R3D_CMP_NEVER }, { 2ul, V9X_R3D_CMP_LESS },
    { 3ul, V9X_R3D_CMP_EQUAL }, { 4ul, V9X_R3D_CMP_LESSEQUAL },
    { 5ul, V9X_R3D_CMP_GREATER }, { 6ul, V9X_R3D_CMP_NOTEQUAL },
    { 7ul, V9X_R3D_CMP_GREATEREQUAL }, { 8ul, V9X_R3D_CMP_ALWAYS },
    { 1ul, V9X_R3D_BLEND_ZERO }, { 2ul, V9X_R3D_BLEND_ONE },
    { 3ul, V9X_R3D_BLEND_SRCCOLOR }, { 4ul, V9X_R3D_BLEND_INVSRCCOLOR },
    { 5ul, V9X_R3D_BLEND_SRCALPHA }, { 6ul, V9X_R3D_BLEND_INVSRCALPHA },
    { 7ul, V9X_R3D_BLEND_DESTALPHA }, { 8ul, V9X_R3D_BLEND_INVDESTALPHA },
    { 9ul, V9X_R3D_BLEND_DESTCOLOR }, { 10ul, V9X_R3D_BLEND_INVDESTCOLOR },
    { 11ul, V9X_R3D_BLEND_SRCALPHASAT },
    /* d3d9types.h's additions: D3DBLEND 12-15, D3DBLENDOP 1-5. */
    { 12ul, V9X_R3D_BLEND_BOTHSRCALPHA },
    { 13ul, V9X_R3D_BLEND_BOTHINVSRCALPHA },
    { 14ul, V9X_R3D_BLEND_BLENDFACTOR },
    { 15ul, V9X_R3D_BLEND_INVBLENDFACTOR },
    { 1ul, V9X_R3D_BLENDOP_ADD }, { 2ul, V9X_R3D_BLENDOP_SUBTRACT },
    { 3ul, V9X_R3D_BLENDOP_REVSUBTRACT }, { 4ul, V9X_R3D_BLENDOP_MIN },
    { 5ul, V9X_R3D_BLENDOP_MAX },
    { 1ul, V9X_R3D_FILTER_NEAREST }, { 2ul, V9X_R3D_FILTER_LINEAR },
    { 3ul, V9X_R3D_FILTER_MIPNEAREST }, { 4ul, V9X_R3D_FILTER_MIPLINEAR },
    { 5ul, V9X_R3D_FILTER_LINEARMIPNEAREST },
    { 6ul, V9X_R3D_FILTER_LINEARMIPLINEAR },
    { 1ul, V9X_R3D_ADDRESS_WRAP }, { 2ul, V9X_R3D_ADDRESS_MIRROR },
    { 3ul, V9X_R3D_ADDRESS_CLAMP }, { 4ul, V9X_R3D_ADDRESS_BORDER },
    { 1ul, V9X_R3D_TEXOP_DECAL }, { 2ul, V9X_R3D_TEXOP_MODULATE },
    { 3ul, V9X_R3D_TEXOP_DECALALPHA }, { 4ul, V9X_R3D_TEXOP_MODULATEALPHA },
    { 5ul, V9X_R3D_TEXOP_DECALMASK }, { 6ul, V9X_R3D_TEXOP_MODULATEMASK },
    { 7ul, V9X_R3D_TEXOP_COPY }, { 8ul, V9X_R3D_TEXOP_ADD },
    { 1ul, V9X_R3D_SHADE_FLAT }, { 2ul, V9X_R3D_SHADE_GOURAUD },
    { 1ul, V9X_R3D_FORMAT_RGB565 }, { 2ul, V9X_R3D_FORMAT_XRGB1555 }
};

static void test_values_match_d3dtypes(void)
{
    unsigned int index;

    for (index = 0u; index < sizeof(state_pairs) / sizeof(state_pairs[0]); ++index) {
        if (state_pairs[index][0] != state_pairs[index][1]) {
            printf("FAIL neutral constant %u is %lu, d3dtypes says %lu\n",
                   index, state_pairs[index][1], state_pairs[index][0]);
            ++state_failures;
        }
    }
}

/* Every raw field gets its own distinct value, and each must arrive in its
 * own draw field and nowhere else. */
static void test_every_field_routes(void)
{
    V9X_D3D_STATE_RAW raw;
    V9X_R3D_DRAW draw;

    memset(&draw, 0xAA, sizeof(draw));
    raw.z_enable = 101ul; raw.z_write = 102ul; raw.z_func = 103ul;
    raw.alpha_blend_enable = 104ul; raw.src_blend = 105ul; raw.dest_blend = 106ul;
    raw.texture_min = 107ul; raw.texture_mag = 108ul; raw.texture_blend = 109ul;
    raw.texture_address = V9X_R3D_ADDRESS_MIRROR; raw.texture_border = 111ul; raw.texture_wrap = 112ul;
    raw.wrap_u = 113ul; raw.wrap_v = 114ul; raw.shade_mode = 115ul;
    raw.specular_enable = 116ul; raw.fog_enable = 117ul; raw.fog_color = 118ul;
    raw.alpha_test_enable = 119ul; raw.alpha_func = 120ul; raw.alpha_ref = 121ul;
    raw.alpha_force = 122ul; raw.color_key_enable = 123ul;
    raw.texture_alpha_diffuse = 124ul;
    raw.stencil_bits = 8ul; raw.stencil_enable = 125ul;
    raw.stencil_func = 126ul; raw.stencil_ref = 127ul;
    raw.stencil_fail = 128ul; raw.stencil_zfail = 129ul;
    raw.stencil_pass = 130ul; raw.stencil_mask = 131ul;
    raw.stencil_write_mask = 132ul;
    raw.blend_op = 133ul; raw.blend_factor = 134ul;
    raw.color_write = 0x5ul;
    raw.depth_bias = 135ul; raw.slope_bias = 136ul;
    raw.texture_lod_bias = 137ul;
    raw.texture_address_u = V9X_R3D_ADDRESS_MIRRORONCE;
    raw.texture_address_v = V9X_R3D_ADDRESS_BORDER;
    raw.texture_anisotropy = 138ul;
    raw.stencil_two_sided = 139ul; raw.stencil_ccw_func = 140ul;
    raw.stencil_ccw_fail = 141ul; raw.stencil_ccw_zfail = 142ul;
    raw.stencil_ccw_pass = 143ul;
    v9x_d3d_state_fill(&raw, &draw);
    /* 5f4: two-sided as a boolean, the CCW states as stated. */
    SCHECK(draw.stencil.two_sided == 1ul);
    SCHECK(draw.stencil.ccw_func == 140ul);
    SCHECK(draw.stencil.ccw_fail == 141ul);
    SCHECK(draw.stencil.ccw_zfail == 142ul);
    SCHECK(draw.stencil.ccw_pass == 143ul);
    /* 5f3: U and V apart, MIRRORONCE kept; the anisotropy as stated. */
    SCHECK(draw.texture.address_u == V9X_R3D_ADDRESS_MIRRORONCE);
    SCHECK(draw.texture.address_v == V9X_R3D_ADDRESS_BORDER);
    SCHECK(draw.texture.anisotropy == 138ul);
    /* 5f2: the biases as the float bits stated. */
    SCHECK(draw.depth_bias == 135ul);
    SCHECK(draw.slope_bias == 136ul);
    SCHECK(draw.texture.lod_bias == 137ul);
    /* 5f1: the op and the factor as stated; COLORWRITEENABLE as the
     * channels it leaves off, so a zero means every channel. */
    SCHECK(draw.blend_op == 133ul);
    SCHECK(draw.blend_factor == 134ul);
    SCHECK(draw.color_write_off == 0xaul);
    /* The enable as a boolean (test_stencil_needs_a_buffer). */
    SCHECK(draw.stencil.enable == 1ul);
    SCHECK(draw.stencil.func == 126ul);
    SCHECK(draw.stencil.ref == 127ul);
    SCHECK(draw.stencil.fail == 128ul);
    SCHECK(draw.stencil.zfail == 129ul);
    SCHECK(draw.stencil.pass == 130ul);
    SCHECK(draw.stencil.mask == 131ul);
    SCHECK(draw.stencil.write_mask == 132ul);
    SCHECK(draw.depth_enable == 101ul);
    SCHECK(draw.depth_write == 102ul);
    SCHECK(draw.depth_func == 103ul);
    SCHECK(draw.blend_enable == 104ul);
    SCHECK(draw.src_blend == 105ul);
    SCHECK(draw.dst_blend == 106ul);
    SCHECK(draw.texture.min_filter == 107ul);
    SCHECK(draw.texture.mag_filter == 108ul);
    SCHECK(draw.texture.op == 109ul);
    SCHECK(draw.texture.address == V9X_R3D_ADDRESS_MIRROR);
    SCHECK(draw.texture.border == 111ul);
    SCHECK(draw.texture.wrap_either == 112ul);
    SCHECK(draw.texture.wrap_u == 113ul);
    SCHECK(draw.texture.wrap_v == 114ul);
    SCHECK(draw.shade_mode == 115ul);
    SCHECK(draw.specular_enable == 116ul);
    SCHECK(draw.fog_enable == 117ul);
    SCHECK(draw.fog_color == 118ul);
    SCHECK(draw.alpha_test_enable == 119ul);
    SCHECK(draw.alpha_func == 120ul);
    SCHECK(draw.alpha_ref == 121ul);
    SCHECK(draw.alpha_force == 122ul);
    SCHECK(draw.color_key_enable == 123ul);
    SCHECK(draw.texture.alpha_diffuse == 124ul);
    /* The surfaces are the core's and must be untouched. */
    SCHECK(draw.target.offset == 0xAAAAAAAAul);
    SCHECK(draw.depth.pitch == 0xAAAAAAAAul);
    SCHECK(draw.texture.object == (void *)0xAAAAAAAAul);
}

/*
 * Stencil states with no stencil in the bound depth surface (a D16 or
 * D24X8 one, or none): the draw's stencil is off and every field of it
 * zero, whatever the application set, so no engine tests or writes a
 * stencil byte that is not there (docs\plans\stencil-buffers.md, step 5).
 */
static void test_stencil_needs_a_buffer(void)
{
    V9X_D3D_STATE_RAW raw;
    V9X_R3D_DRAW draw;

    memset(&raw, 0, sizeof(raw));
    memset(&draw, 0xAA, sizeof(draw));
    raw.stencil_bits = 0ul;
    raw.stencil_enable = 1ul;
    raw.stencil_func = 3ul;
    raw.stencil_ref = 1ul;
    raw.stencil_fail = 2ul;
    raw.stencil_zfail = 2ul;
    raw.stencil_pass = 3ul;
    raw.stencil_mask = 0xfffffffful;
    raw.stencil_write_mask = 0xfffffffful;
    raw.stencil_two_sided = 1ul;
    raw.stencil_ccw_func = 3ul;
    v9x_d3d_state_fill(&raw, &draw);
    SCHECK(draw.stencil.enable == 0ul);
    SCHECK(draw.stencil.two_sided == 0ul && draw.stencil.ccw_func == 0ul);
    SCHECK(draw.stencil.func == 0ul && draw.stencil.ref == 0ul);
    SCHECK(draw.stencil.fail == 0ul && draw.stencil.zfail == 0ul &&
           draw.stencil.pass == 0ul);
    SCHECK(draw.stencil.mask == 0ul && draw.stencil.write_mask == 0ul);

    /* With the buffer, the same states arrive; enable as a boolean. */
    raw.stencil_bits = 8ul;
    raw.stencil_enable = 7ul;
    v9x_d3d_state_fill(&raw, &draw);
    SCHECK(draw.stencil.enable == 1ul);
    SCHECK(draw.stencil.func == 3ul && draw.stencil.pass == 3ul);
    SCHECK(draw.stencil.write_mask == 0xfffffffful);

    /* Off with the buffer: still described, so the engine sees it off. */
    raw.stencil_enable = 0ul;
    v9x_d3d_state_fill(&raw, &draw);
    SCHECK(draw.stencil.enable == 0ul);
}

/*
 * Half-Life's Direct3D renderer sets TEXTUREADDRESSU/V to 0 on the Gateway's
 * Mach64 for its 256x256 sky (2026-10-01), a value d3dtypes.h does not
 * define. Every engine refused it and the core drops a refused batch, so the
 * sky was never drawn. An undefined value is taken as CLAMP, what the same
 * game's OpenGL renderer asks for its sky; the four defined ones pass.
 */
static void test_undefined_address_is_clamp(void)
{
    static const unsigned long undefined[] = { 0ul, 5ul, 110ul, 0xfffffffful };
    V9X_D3D_STATE_RAW raw;
    V9X_R3D_DRAW draw;
    unsigned int index;
    unsigned long value;

    memset(&raw, 0, sizeof(raw));
    for (index = 0u; index < sizeof(undefined) / sizeof(undefined[0]); ++index) {
        raw.texture_address = undefined[index];
        v9x_d3d_state_fill(&raw, &draw);
        SCHECK(draw.texture.address == V9X_R3D_ADDRESS_CLAMP);
    }
    for (value = V9X_R3D_ADDRESS_WRAP; value <= V9X_R3D_ADDRESS_BORDER; ++value) {
        raw.texture_address = value;
        v9x_d3d_state_fill(&raw, &draw);
        SCHECK(draw.texture.address == value);
    }
    /* 5f3: the per-axis fields take WRAP to MIRRORONCE; anything else is
     * 0, which an engine reads as the combined address. */
    raw.texture_address_u = 6ul;
    raw.texture_address_v = 0ul;
    v9x_d3d_state_fill(&raw, &draw);
    SCHECK(draw.texture.address_u == 0ul && draw.texture.address_v == 0ul);
    raw.texture_address_u = V9X_R3D_ADDRESS_WRAP;
    v9x_d3d_state_fill(&raw, &draw);
    SCHECK(draw.texture.address_u == V9X_R3D_ADDRESS_WRAP);
}

static void test_depth_active_needs_all_three(void)
{
    SCHECK(v9x_d3d_state_depth_active(1ul, 1ul, 1280ul) == 1ul);
    SCHECK(v9x_d3d_state_depth_active(0ul, 1ul, 1280ul) == 0ul);
    SCHECK(v9x_d3d_state_depth_active(1ul, 0ul, 1280ul) == 0ul);
    SCHECK(v9x_d3d_state_depth_active(1ul, 1ul, 0ul) == 0ul);
    /* D3DZB_USEW is 2: any non-zero enable counts, as the engines did. */
    SCHECK(v9x_d3d_state_depth_active(2ul, 1ul, 1280ul) == 1ul);
}

/*
 * DDBLT_DEPTHFILL's value is on the 16-bit scale (FFFFh the far plane). The
 * SiS 6326's Z16 holds z x 2^15 and compares the low 15 bits (A8U4I5,
 * 2026-10-05): a shift of 1 keeps the meaning, FFFFh far, ABCDh 0.67.
 */
/* The two D24S8 layouts: Gen3's (depth low, stencil the top byte) and
 * the FX 5200's Z24S8 (depth high, stencil the low byte). */
static void test_zs_layout(void)
{
    v9x_u32 depth;
    v9x_u32 stencil;
    v9x_u32 shift;

    v9x_d3d_state_zs_layout(24ul, 8ul, 0ul, &depth, &stencil, &shift);
    SCHECK(depth == 0x00ffffffu && stencil == 0xff000000u && shift == 24ul);
    v9x_d3d_state_zs_layout(24ul, 8ul, 8ul, &depth, &stencil, &shift);
    SCHECK(depth == 0xffffff00u && stencil == 0x000000ffu && shift == 0ul);
    /* No stencil: no stencil bits, whichever end. */
    v9x_d3d_state_zs_layout(24ul, 0ul, 8ul, &depth, &stencil, &shift);
    SCHECK(depth == 0xffffff00u && stencil == 0ul);
    v9x_d3d_state_zs_layout(32ul, 0ul, 0ul, &depth, &stencil, &shift);
    SCHECK(depth == 0xffffffffu && stencil == 0ul);
}

static void test_depth_fill_value(void)
{
    test_zs_layout();
    SCHECK(v9x_d3d_state_depth_fill(0x0000ffffu, 16ul, 0ul) == 0xffffu);
    SCHECK(v9x_d3d_state_depth_fill(0x0000abcdu, 16ul, 0ul) == 0xabcdu);
    SCHECK(v9x_d3d_state_depth_fill(0x0000ffffu, 16ul, 1ul) == 0x7fffu);
    SCHECK(v9x_d3d_state_depth_fill(0x0000abcdu, 16ul, 1ul) == 0x55e6u);
    SCHECK(v9x_d3d_state_depth_fill(0x00001234u, 16ul, 1ul) == 0x091au);
    /* Bits above the depth format are not depth. */
    SCHECK(v9x_d3d_state_depth_fill(0xffff1234u, 16ul, 0ul) == 0x1234u);
    SCHECK(v9x_d3d_state_depth_fill(0xffffffffu, 16ul, 1ul) == 0x7fffu);
    /* A 32-bit depth word passes whole. */
    SCHECK(v9x_d3d_state_depth_fill(0x89abcdefu, 32ul, 0ul) == 0x89abcdefu);
}

/* A depth on one full scale onto a wider one by replicating its top bits,
 * so the far plane stays the far plane and 0 stays 0. */
static void test_depth_widen(void)
{
    SCHECK(v9x_d3d_state_depth_widen(0xffffu, 16ul, 24ul) == 0x00ffffffu);
    SCHECK(v9x_d3d_state_depth_widen(0xabcdu, 16ul, 24ul) == 0x00abcdabu);
    SCHECK(v9x_d3d_state_depth_widen(0xffffu, 16ul, 32ul) == 0xffffffffu);
    SCHECK(v9x_d3d_state_depth_widen(0xabcdu, 16ul, 32ul) == 0xabcdabcdu);
    SCHECK(v9x_d3d_state_depth_widen(0x00ffffffu, 24ul, 32ul) ==
           0xffffffffu);
    SCHECK(v9x_d3d_state_depth_widen(0x00abcdefu, 24ul, 32ul) ==
           0xabcdefabu);
    SCHECK(v9x_d3d_state_depth_widen(0u, 16ul, 32ul) == 0u);
    /* The same width, unchanged. */
    SCHECK(v9x_d3d_state_depth_widen(0x00abcdefu, 24ul, 24ul) ==
           0x00abcdefu);
}

/* The render interface's 24-bit clear depth onto a buffer's own scale:
 * narrowed by its low bits for a 16-bit cell, kept for 24, widened for 32,
 * with 0 and the far plane exact at every width. */
static void test_depth_rescale(void)
{
    SCHECK(v9x_d3d_state_depth_rescale(0x00fffffful, 24ul, 16ul) == 0xffffu);
    SCHECK(v9x_d3d_state_depth_rescale(0x00400000ul, 24ul, 16ul) == 0x4000u);
    SCHECK(v9x_d3d_state_depth_rescale(0x00abcdeful, 24ul, 16ul) == 0xabcdu);
    SCHECK(v9x_d3d_state_depth_rescale(0x00abcdeful, 24ul, 24ul) ==
           0x00abcdefu);
    SCHECK(v9x_d3d_state_depth_rescale(0x00fffffful, 24ul, 32ul) ==
           0xffffffffu);
    SCHECK(v9x_d3d_state_depth_rescale(0x00abcdeful, 24ul, 32ul) ==
           0xabcdefabu);
    SCHECK(v9x_d3d_state_depth_rescale(0ul, 24ul, 16ul) == 0u);
    SCHECK(v9x_d3d_state_depth_rescale(0ul, 24ul, 32ul) == 0u);
}

/* d3dtypes.h's D3DTEXTUREOP and D3DTA_* values, written out. */
#define T_DISABLE    1ul
#define T_SELECT1    2ul
#define T_SELECT2    3ul
#define T_MODULATE   4ul
#define T_MODULATE2X 5ul
#define T_ADD        7ul
#define T_BLENDTEX   13ul
#define A_DIFFUSE    0x00ul
#define A_CURRENT    0x01ul
#define A_TEXTURE    0x02ul
#define A_TFACTOR    0x03ul
#define A_COMPLEMENT 0x10ul

static void stage_set(V9X_D3D_STATE_STAGE *stage, unsigned long color_op,
                      unsigned long color1, unsigned long color2,
                      unsigned long alpha_op, unsigned long alpha1,
                      unsigned long alpha2)
{
    stage->color_op = color_op;
    stage->color_arg1 = color1;
    stage->color_arg2 = color2;
    stage->alpha_op = alpha_op;
    stage->alpha_arg1 = alpha1;
    stage->alpha_arg2 = alpha2;
}

static unsigned long stages(const V9X_D3D_STATE_STAGE *stage0,
                            const V9X_D3D_STATE_STAGE *stage1,
                            V9X_R3D_TEXTURE *unit0, V9X_R3D_TEXTURE *unit1)
{
    memset(unit0, 0xa5, sizeof(*unit0));
    memset(unit1, 0xa5, sizeof(*unit1));
    return v9x_d3d_state_stages(stage0, stage1, unit0, unit1, 0);
}

/* The same for an engine that draws MODULATE2X (limits->modulate2x). */
static unsigned long stages_x2(const V9X_D3D_STATE_STAGE *stage0,
                               const V9X_D3D_STATE_STAGE *stage1,
                               V9X_R3D_TEXTURE *unit0, V9X_R3D_TEXTURE *unit1)
{
    memset(unit0, 0xa5, sizeof(*unit0));
    memset(unit1, 0xa5, sizeof(*unit1));
    return v9x_d3d_state_stages(stage0, stage1, unit0, unit1, 1);
}

/*
 * MODULATE2X where the engine draws it: UT2004's combines on the 4570
 * (boot 236, the d3d8 proxy): 73 % of its draws are one stage of texture
 * times diffuse, doubled; its lightmapped surfaces are a base texture under
 * a doubled lightmap. Only texture times input, as for MODULATE.
 */
static void test_modulate2x(void)
{
    V9X_D3D_STATE_STAGE stage0;
    V9X_D3D_STATE_STAGE stage1;
    V9X_R3D_TEXTURE unit0;
    V9X_R3D_TEXTURE unit1;

    /* The lightmap: base selected, lightmap doubled, either way round. */
    stage_set(&stage0, T_SELECT1, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    stage_set(&stage1, T_MODULATE2X, A_TEXTURE, A_CURRENT,
              T_SELECT1, A_CURRENT, A_TEXTURE);
    SCHECK(stages_x2(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_TWO);
    SCHECK(unit0.color_op == V9X_R3D_ABI_COLOROP_REPLACE);
    SCHECK(unit1.color_op == V9X_R3D_COLOROP_MODULATE2X);
    SCHECK(unit1.alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    stage1.color_arg1 = A_CURRENT;
    stage1.color_arg2 = A_TEXTURE;
    SCHECK(stages_x2(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_TWO);
    SCHECK(unit1.color_op == V9X_R3D_COLOROP_MODULATE2X);

    /* Both doubled: stage 0 on the vertex colour. */
    stage_set(&stage0, T_MODULATE2X, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_TEXTURE, A_DIFFUSE);
    SCHECK(stages_x2(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_TWO);
    SCHECK(unit0.color_op == V9X_R3D_COLOROP_MODULATE2X);
    SCHECK(unit0.alpha_op == V9X_R3D_ABI_ALPHAOP_MODULATE);

    /* Not texture times input: refused as before. */
    stage1.color_arg1 = A_TFACTOR;
    SCHECK(stages_x2(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_REFUSE);
    /* An engine without it: refused, so stage 0 alone is drawn. */
    stage1.color_arg1 = A_CURRENT;
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_REFUSE);

    /* One stage: the doubled texture times the vertex colour, either way
     * round; nothing else. */
    stage_set(&stage0, T_MODULATE2X, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_modulate2x(&stage0) == 1);
    stage0.color_arg1 = A_DIFFUSE;
    stage0.color_arg2 = A_TEXTURE;
    SCHECK(v9x_d3d_state_stage0_modulate2x(&stage0) == 1);
    stage0.color_arg2 = A_TFACTOR;
    SCHECK(v9x_d3d_state_stage0_modulate2x(&stage0) == 0);
    stage0.color_arg2 = A_TEXTURE | A_COMPLEMENT;
    SCHECK(v9x_d3d_state_stage0_modulate2x(&stage0) == 0);
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_modulate2x(&stage0) == 0);
}

/*
 * Two blend stages as one two-unit draw: only the combinations whose
 * arithmetic is exactly the units' - unit 0 on the vertex colour (stage
 * 0's DIFFUSE and CURRENT), unit 1 on unit 0's result (stage 1's CURRENT),
 * the texel the factor - and ONE whenever stage 1 changes nothing, so a
 * single-stage draw is drawn as it always was.
 */
static void test_two_stages(void)
{
    V9X_D3D_STATE_STAGE stage0;
    V9X_D3D_STATE_STAGE stage1;
    V9X_R3D_TEXTURE unit0;
    V9X_R3D_TEXTURE unit1;

    /* dispbench DB3D's FillMultiTex: both stages modulate both channels. */
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_TEXTURE, A_DIFFUSE);
    stage_set(&stage1, T_MODULATE, A_TEXTURE, A_CURRENT,
              T_MODULATE, A_TEXTURE, A_CURRENT);
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) == V9X_D3D_STAGES_TWO);
    SCHECK(unit0.color_op == V9X_R3D_ABI_COLOROP_MODULATE);
    SCHECK(unit0.alpha_op == V9X_R3D_ABI_ALPHAOP_MODULATE);
    SCHECK(unit1.color_op == V9X_R3D_ABI_COLOROP_MODULATE);
    SCHECK(unit1.alpha_op == V9X_R3D_ABI_ALPHAOP_MODULATE);

    /* A lightmap: the base texture's colour and alpha, the lightmap
     * multiplying the colour only, its arguments either way round. */
    stage_set(&stage0, T_SELECT1, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    stage_set(&stage1, T_MODULATE, A_CURRENT, A_TEXTURE,
              T_SELECT2, A_TEXTURE, A_CURRENT);
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) == V9X_D3D_STAGES_TWO);
    SCHECK(unit0.color_op == V9X_R3D_ABI_COLOROP_REPLACE);
    SCHECK(unit0.alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);
    SCHECK(unit1.color_op == V9X_R3D_ABI_COLOROP_MODULATE);
    SCHECK(unit1.alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    /* Stage 1's alpha disabled under an enabled colour: passed through. */
    stage1.alpha_op = T_DISABLE;
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) == V9X_D3D_STAGES_TWO);
    SCHECK(unit1.alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT);

    /* ADD and BLENDTEXTUREALPHA, which is Arg1 At + Arg2 (1 - At): the
     * texture must be Arg1. */
    stage_set(&stage1, T_ADD, A_CURRENT, A_TEXTURE,
              T_SELECT1, A_CURRENT, A_TEXTURE);
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) == V9X_D3D_STAGES_TWO);
    SCHECK(unit1.color_op == V9X_R3D_COLOROP_ADD);
    SCHECK(unit1.alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    stage_set(&stage1, T_BLENDTEX, A_TEXTURE, A_CURRENT,
              T_SELECT1, A_TEXTURE, A_CURRENT);
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) == V9X_D3D_STAGES_TWO);
    SCHECK(unit1.color_op == V9X_R3D_ABI_COLOROP_DECALALPHA);
    SCHECK(unit1.alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);
    stage1.color_arg1 = A_CURRENT;
    stage1.color_arg2 = A_TEXTURE;
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_REFUSE);

    /* Stage 1 doing nothing, or stage 0 disabling everything: one unit. */
    stage_set(&stage1, T_DISABLE, A_TEXTURE, A_CURRENT,
              T_DISABLE, A_TEXTURE, A_CURRENT);
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) == V9X_D3D_STAGES_ONE);
    stage_set(&stage1, T_SELECT2, A_TEXTURE, A_CURRENT,
              T_SELECT1, A_CURRENT, A_TEXTURE);
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) == V9X_D3D_STAGES_ONE);
    stage_set(&stage1, T_MODULATE, A_TEXTURE, A_CURRENT,
              T_MODULATE, A_TEXTURE, A_CURRENT);
    stage0.color_op = T_DISABLE;
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) == V9X_D3D_STAGES_ONE);
    stage0.color_op = T_SELECT1;

    /* What one pass cannot draw exactly: a doubled modulate, a constant
     * factor, a complemented argument, a colour passed through under an
     * alpha that is not, and an untextured stage 0 under a textured
     * stage 1 (the second unit only runs behind the first). */
    stage1.color_op = T_MODULATE2X;
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_REFUSE);
    stage1.color_op = T_MODULATE;
    stage1.color_arg2 = A_TFACTOR;
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_REFUSE);
    stage1.color_arg2 = A_CURRENT;
    stage1.color_arg1 = A_TEXTURE | A_COMPLEMENT;
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_REFUSE);
    stage1.color_arg1 = A_TEXTURE;
    stage_set(&stage1, T_SELECT2, A_TEXTURE, A_CURRENT,
              T_MODULATE, A_TEXTURE, A_CURRENT);
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_REFUSE);
    stage_set(&stage1, T_MODULATE, A_TEXTURE, A_CURRENT,
              T_SELECT2, A_TEXTURE, A_CURRENT);
    stage_set(&stage0, T_SELECT1, A_DIFFUSE, A_CURRENT,
              T_SELECT1, A_DIFFUSE, A_CURRENT);
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) ==
           V9X_D3D_STAGES_REFUSE);
    /* Stage 0's CURRENT is the vertex colour, as DIFFUSE. */
    stage_set(&stage0, T_MODULATE, A_CURRENT, A_TEXTURE,
              T_SELECT2, A_TEXTURE, A_CURRENT);
    SCHECK(stages(&stage0, &stage1, &unit0, &unit1) == V9X_D3D_STAGES_TWO);
    SCHECK(unit0.color_op == V9X_R3D_ABI_COLOROP_MODULATE);
    SCHECK(unit0.alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT);
}

/*
 * A third stage folded into stage 0: stage 2 multiplying by the vertex
 * colour over stage 0 selecting its texel and stage 1 multiplying by its
 * own is t0 * t1 * d, which stage 0 modulating by DIFFUSE under the same
 * stage 1 draws exactly. 3DMark 2001 SE's Dragothic lights the dragon that
 * way (d3d8 proxy, netbook 2026-11-12); dropping stage 2 drew it unlit,
 * the horns white. Anything that is not all products is left alone.
 */
static void test_stage2_fold(void)
{
    V9X_D3D_STATE_STAGE stage0;
    V9X_D3D_STATE_STAGE stage1;
    V9X_D3D_STATE_STAGE stage2;
    V9X_D3D_STATE_STAGE kept;

    stage_set(&stage0, T_SELECT1, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    stage_set(&stage1, T_MODULATE, A_TEXTURE, A_CURRENT,
              T_DISABLE, A_TEXTURE, A_CURRENT);
    stage_set(&stage2, T_MODULATE, A_CURRENT, A_DIFFUSE,
              T_DISABLE, A_TEXTURE, A_CURRENT);
    SCHECK(v9x_d3d_state_stage2_fold(&stage0, &stage1, &stage2) == 1ul);
    SCHECK(stage0.color_op == T_MODULATE);
    SCHECK(stage0.color_arg1 == A_TEXTURE);
    SCHECK(stage0.color_arg2 == A_DIFFUSE);
    SCHECK(stage0.alpha_op == T_SELECT1);
    SCHECK(stage0.alpha_arg1 == A_TEXTURE);

    /* Arguments either way round, stage 0's texel as Arg2, stage 2's
     * alpha selecting CURRENT. */
    stage_set(&stage0, T_SELECT2, A_DIFFUSE, A_TEXTURE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    stage_set(&stage1, T_MODULATE, A_CURRENT, A_TEXTURE,
              T_DISABLE, A_TEXTURE, A_CURRENT);
    stage_set(&stage2, T_MODULATE, A_DIFFUSE, A_CURRENT,
              T_SELECT1, A_CURRENT, A_TEXTURE);
    SCHECK(v9x_d3d_state_stage2_fold(&stage0, &stage1, &stage2) == 1ul);
    SCHECK(stage0.color_op == T_MODULATE);
    SCHECK(stage0.color_arg1 == A_TEXTURE);
    SCHECK(stage0.color_arg2 == A_DIFFUSE);

    /* Left alone: stage 2 disabled; stage 2's alpha changing; stage 0
     * already multiplying by the vertex colour (d squared); stage 1 adding
     * ((t0 + t1) d is not t0 d + t1); a complemented argument. */
    stage_set(&stage0, T_SELECT1, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    stage_set(&stage1, T_MODULATE, A_TEXTURE, A_CURRENT,
              T_DISABLE, A_TEXTURE, A_CURRENT);
    kept = stage0;
    stage_set(&stage2, T_DISABLE, A_CURRENT, A_DIFFUSE,
              T_DISABLE, A_TEXTURE, A_CURRENT);
    SCHECK(v9x_d3d_state_stage2_fold(&stage0, &stage1, &stage2) == 0ul);
    stage_set(&stage2, T_MODULATE, A_CURRENT, A_DIFFUSE,
              T_MODULATE, A_CURRENT, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage2_fold(&stage0, &stage1, &stage2) == 0ul);
    stage2.alpha_op = T_DISABLE;
    stage2.color_arg2 = A_DIFFUSE | A_COMPLEMENT;
    SCHECK(v9x_d3d_state_stage2_fold(&stage0, &stage1, &stage2) == 0ul);
    stage2.color_arg2 = A_DIFFUSE;
    stage1.color_op = T_ADD;
    SCHECK(v9x_d3d_state_stage2_fold(&stage0, &stage1, &stage2) == 0ul);
    stage1.color_op = T_MODULATE;
    SCHECK(memcmp(&stage0, &kept, sizeof(kept)) == 0);
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    kept = stage0;
    SCHECK(v9x_d3d_state_stage2_fold(&stage0, &stage1, &stage2) == 0ul);
    SCHECK(memcmp(&stage0, &kept, sizeof(kept)) == 0);
}

/*
 * One stage's alpha as the vertex's: DX5's MODULATE and DECAL take the
 * texel's alpha whenever the texture has one, so a DX6+ stage whose
 * colour is MODULATE or SELECTARG of the texture and whose alpha selects
 * DIFFUSE (or CURRENT, the vertex's at stage 0) needs saying so. A
 * terrain layer faded by vertex alpha over an alpha-format texture drew
 * opaque on the RS690 (3DMark 2000 Game 1, 2026-11-06).
 */
static void test_stage0_alpha_diffuse(void)
{
    V9X_D3D_STATE_STAGE stage0;

    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_SELECT2, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_diffuse(&stage0) == 1ul);
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_CURRENT,
              T_SELECT1, A_CURRENT, A_TEXTURE);
    SCHECK(v9x_d3d_state_stage0_alpha_diffuse(&stage0) == 1ul);
    stage_set(&stage0, T_SELECT1, A_TEXTURE, A_DIFFUSE,
              T_SELECT2, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_diffuse(&stage0) == 1ul);
    /* The texel's alpha, or both multiplied: the DX5 blends say it. */
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_diffuse(&stage0) == 0ul);
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_diffuse(&stage0) == 0ul);
    /* A complemented diffuse is not the diffuse. */
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_SELECT2, A_TEXTURE, A_DIFFUSE | A_COMPLEMENT);
    SCHECK(v9x_d3d_state_stage0_alpha_diffuse(&stage0) == 0ul);
    /* Colour ops the DX5 blend does not take from the texture this way:
     * BLENDTEXTUREALPHA is DECALALPHA, already the vertex's alpha, and an
     * untextured stage has no texel alpha to replace. */
    stage_set(&stage0, T_BLENDTEX, A_TEXTURE, A_DIFFUSE,
              T_SELECT2, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_diffuse(&stage0) == 0ul);
    stage_set(&stage0, T_SELECT1, A_DIFFUSE, A_TEXTURE,
              T_SELECT1, A_DIFFUSE, A_TEXTURE);
    SCHECK(v9x_d3d_state_stage0_alpha_diffuse(&stage0) == 0ul);
}

/* Trees and cockpit panels of 3DMark 2000 were solid black on the CPU
 * renderer, which never took a texel's alpha (2026-12-29). */
static void test_texel_alpha(void)
{
    static const v9x_u32 replaces[] = {
        V9X_R3D_TEXOP_DECAL, V9X_R3D_TEXOP_COPY, V9X_R3D_TEXOP_MODULATE
    };
    unsigned int index;

    for (index = 0u; index < sizeof(replaces) / sizeof(replaces[0]); ++index) {
        SCHECK(v9x_d3d_state_texel_alpha(replaces[index], 0ul, 1ul) ==
               V9X_R3D_ABI_ALPHAOP_REPLACE);
        SCHECK(v9x_d3d_state_texel_alpha(replaces[index], 0ul, 0ul) ==
               V9X_R3D_ABI_ALPHAOP_FRAGMENT);
        /* The stage selects the vertex's. */
        SCHECK(v9x_d3d_state_texel_alpha(replaces[index], 1ul, 1ul) ==
               V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    }
    SCHECK(v9x_d3d_state_texel_alpha(V9X_R3D_TEXOP_MODULATEALPHA, 0ul, 1ul) ==
           V9X_R3D_ABI_ALPHAOP_MODULATE);
    /* A texture without alpha is opaque: the product is the vertex's. */
    SCHECK(v9x_d3d_state_texel_alpha(V9X_R3D_TEXOP_MODULATEALPHA, 0ul, 0ul) ==
           V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    SCHECK(v9x_d3d_state_texel_alpha(V9X_R3D_TEXOP_DECALALPHA, 0ul, 1ul) ==
           V9X_R3D_ABI_ALPHAOP_FRAGMENT);
}

static void test_blend_pair(void)
{
    v9x_u32 src;
    v9x_u32 dst;
    v9x_u32 a;
    v9x_u32 b;

    /* All eleven on either side, as they are: glows are ONE with ONE and
     * SRCALPHA with ONE. */
    for (a = V9X_R3D_BLEND_ZERO; a <= V9X_R3D_BLEND_SRCALPHASAT; ++a) {
        for (b = V9X_R3D_BLEND_ZERO; b <= V9X_R3D_BLEND_SRCALPHASAT; ++b) {
            src = 77ul;
            dst = 77ul;
            SCHECK(v9x_d3d_state_blend_pair(a, b, &src, &dst) == 1ul);
            SCHECK(src == a && dst == b);
        }
    }
    /* The shorthands, whatever the destination says. */
    SCHECK(v9x_d3d_state_blend_pair(V9X_R3D_BLEND_BOTHSRCALPHA,
                                    V9X_R3D_BLEND_ZERO, &src, &dst) == 1ul);
    SCHECK(src == V9X_R3D_BLEND_SRCALPHA && dst == V9X_R3D_BLEND_INVSRCALPHA);
    SCHECK(v9x_d3d_state_blend_pair(V9X_R3D_BLEND_BOTHINVSRCALPHA, 0ul, &src,
                                    &dst) == 1ul);
    SCHECK(src == V9X_R3D_BLEND_INVSRCALPHA && dst == V9X_R3D_BLEND_SRCALPHA);

    src = 77ul;
    dst = 77ul;
    SCHECK(v9x_d3d_state_blend_pair(0ul, V9X_R3D_BLEND_ONE, &src, &dst) ==
           0ul);
    SCHECK(v9x_d3d_state_blend_pair(V9X_R3D_BLEND_ONE, 0ul, &src, &dst) ==
           0ul);
    SCHECK(v9x_d3d_state_blend_pair(V9X_R3D_BLEND_ONE,
                                    V9X_R3D_BLEND_BOTHSRCALPHA, &src, &dst) ==
           0ul);
    SCHECK(v9x_d3d_state_blend_pair(14ul, V9X_R3D_BLEND_ONE, &src, &dst) ==
           0ul);
    SCHECK(src == 77ul && dst == 77ul);
}

static void test_alpha_tests(void)
{
    SCHECK(v9x_d3d_state_alpha_tests(1ul, V9X_R3D_CMP_GREATER) == 1ul);
    SCHECK(v9x_d3d_state_alpha_tests(1ul, V9X_R3D_CMP_NEVER) == 1ul);
    SCHECK(v9x_d3d_state_alpha_tests(1ul, V9X_R3D_CMP_ALWAYS) == 0ul);
    SCHECK(v9x_d3d_state_alpha_tests(0ul, V9X_R3D_CMP_GREATER) == 0ul);
    /* A context's function is 0 until the application sets one. */
    SCHECK(v9x_d3d_state_alpha_tests(1ul, 0ul) == 0ul);
    SCHECK(v9x_d3d_state_alpha_tests(1ul, 9ul) == 0ul);
}

static void test_fog_folds(void)
{
    /* An engine without fog has it in the vertex colour, or nowhere. */
    SCHECK(v9x_d3d_state_fog_folds(1ul, 0ul, 0ul) == 1ul);
    /* One that fogs each pixel would fog it a second time. */
    SCHECK(v9x_d3d_state_fog_folds(1ul, 0ul, 1ul) == 0ul);
    /* Table fog: the specular alpha is no factor yet. */
    SCHECK(v9x_d3d_state_fog_folds(1ul, 1ul, 0ul) == 0ul);
    SCHECK(v9x_d3d_state_fog_folds(1ul, 1ul, 1ul) == 0ul);
    SCHECK(v9x_d3d_state_fog_folds(0ul, 0ul, 0ul) == 0ul);
    SCHECK(v9x_d3d_state_fog_folds(0ul, 0ul, 1ul) == 0ul);
}

static float state_float(v9x_u32 bits)
{
    union {
        v9x_u32 bits;
        float value;
    } stored;

    stored.bits = bits;
    return stored.value;
}

static void test_repeat_base(void)
{
    /* The least corner's floor, whichever corner it is. */
    SCHECK(v9x_d3d_state_repeat_base(40.25f, 41.0f, 47.5f) == 40.0f);
    SCHECK(v9x_d3d_state_repeat_base(47.5f, 40.25f, 41.0f) == 40.0f);
    SCHECK(v9x_d3d_state_repeat_base(41.0f, 47.5f, 40.25f) == 40.0f);
    SCHECK(v9x_d3d_state_repeat_base(-300.5f, -299.0f, 2.0f) == -301.0f);
    /* Whole numbers are their own floor. */
    SCHECK(v9x_d3d_state_repeat_base(-64.0f, -63.5f, -60.0f) == -64.0f);
    SCHECK(v9x_d3d_state_repeat_base(1.0f, 1.5f, 2.0f) == 1.0f);
    /* Inside the first repeat nothing moves; just below zero, one does. */
    SCHECK(v9x_d3d_state_repeat_base(0.0f, 0.5f, 1.0f) == 0.0f);
    SCHECK(v9x_d3d_state_repeat_base(0.999f, 0.5f, 3.0f) == 0.0f);
    SCHECK(v9x_d3d_state_repeat_base(-0.001f, 0.5f, 1.0f) == -1.0f);
    SCHECK(v9x_d3d_state_repeat_base(-0.0f, 0.5f, 1.0f) == 0.0f);
    /* Past 2^23 every float is whole. */
    SCHECK(v9x_d3d_state_repeat_base(1.0e9f, 1.0e9f, 1.0e9f) == 1.0e9f);
    SCHECK(v9x_d3d_state_repeat_base(-1.0e9f, 0.0f, 0.0f) == -1.0e9f);
    /* Infinity and NaN of either sign, in any corner. */
    SCHECK(v9x_d3d_state_repeat_base(state_float(0x7f800000ul), 5.5f, 6.0f) ==
           0.0f);
    SCHECK(v9x_d3d_state_repeat_base(5.5f, state_float(0xffc00000ul), 6.0f) ==
           0.0f);
    SCHECK(v9x_d3d_state_repeat_base(5.5f, 6.0f, state_float(0x7fc00000ul)) ==
           0.0f);
}

static void test_mip_select(void)
{
    SCHECK(v9x_d3d_state_mip_select(V9X_R3D_FILTER_NEAREST) ==
           V9X_R3D_ABI_MIP_NONE);
    SCHECK(v9x_d3d_state_mip_select(V9X_R3D_FILTER_LINEAR) ==
           V9X_R3D_ABI_MIP_NONE);
    SCHECK(v9x_d3d_state_mip_select(V9X_R3D_FILTER_MIPNEAREST) ==
           V9X_R3D_ABI_MIP_POINT);
    SCHECK(v9x_d3d_state_mip_select(V9X_R3D_FILTER_MIPLINEAR) ==
           V9X_R3D_ABI_MIP_POINT);
    SCHECK(v9x_d3d_state_mip_select(V9X_R3D_FILTER_LINEARMIPNEAREST) ==
           V9X_R3D_ABI_MIP_LINEAR);
    SCHECK(v9x_d3d_state_mip_select(V9X_R3D_FILTER_LINEARMIPLINEAR) ==
           V9X_R3D_ABI_MIP_LINEAR);
    /* Never set, and past the last. */
    SCHECK(v9x_d3d_state_mip_select(0ul) == V9X_R3D_ABI_MIP_NONE);
    SCHECK(v9x_d3d_state_mip_select(7ul) == V9X_R3D_ABI_MIP_NONE);
}

/*
 * The census key: each state in its own bits, so two draws share a key
 * only when they share every state packed. 3DMark 2000's salmon terrain on
 * the RS690 needed the states its draws carry (2026-11-07).
 */
static void test_census_key(void)
{
    V9X_R3D_DRAW draw;
    v9x_u32 base;
    int dummy = 0;

    memset(&draw, 0, sizeof(draw));
    SCHECK(v9x_d3d_state_census_key(&draw) == 0ul);

    draw.texture.object = &dummy;
    draw.texture.op = 2ul;                 /* MODULATE */
    draw.texture.alpha_diffuse = 1ul;
    draw.blend_enable = 1ul;
    draw.src_blend = 5ul;                  /* SRCALPHA */
    draw.dst_blend = 6ul;                  /* INVSRCALPHA */
    draw.fog_enable = 1ul;
    draw.specular_enable = 1ul;
    draw.shade_mode = 1ul;                 /* FLAT */
    draw.alpha_test_enable = 1ul;
    draw.color_key_enable = 1ul;
    draw.depth_enable = 1ul;
    draw.depth_write = 1ul;
    draw.texture.address = 3ul;            /* CLAMP */
    draw.texture.min_filter = 6ul;         /* LINEARMIPLINEAR */
    draw.texture.mag_filter = 2ul;         /* LINEAR */
    base = v9x_d3d_state_census_key(&draw);
    SCHECK(base == (2ul | 0x10ul | 0x20ul | 0x40ul | (5ul << 7) |
                    (6ul << 11) | 0x8000ul | 0x10000ul | 0x20000ul |
                    0x40000ul | 0x80000ul | 0x100000ul | 0x200000ul |
                    (3ul << 22) | (6ul << 25) | (2ul << 28)));

    /* A second unit sets the top bit; an untextured draw keeps no op. */
    draw.texture1.object = &dummy;
    SCHECK(v9x_d3d_state_census_key(&draw) == (base | 0x80000000ul));
    draw.texture1.object = 0;
    draw.texture.object = 0;
    SCHECK((v9x_d3d_state_census_key(&draw) & 0x1ful) == 0ul);
}

/*
 * Stage 0 as a decal (GitHub issue 50, Madagascar's footprints): the
 * vertex's colour as it is, the texture's alpha alone or times the
 * vertex's. Drawn as V9X_R3D_COLOROP_INPUT with the alpha op named.
 */
static void test_stage0_color_input(void)
{
    V9X_D3D_STATE_STAGE stage0;
    v9x_u32 alpha_op = 0xfffffffful;

    /* SELECTARG2 of DIFFUSE, alpha SELECTARG1 of TEXTURE: At. */
    stage_set(&stage0, T_SELECT2, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_color_input(&stage0, &alpha_op) == 1);
    SCHECK(alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);

    /* SELECTARG1 of CURRENT, alpha SELECTARG2 of TEXTURE: At. */
    stage_set(&stage0, T_SELECT1, A_CURRENT, A_TEXTURE,
              T_SELECT2, A_DIFFUSE, A_TEXTURE);
    SCHECK(v9x_d3d_state_stage0_color_input(&stage0, &alpha_op) == 1);
    SCHECK(alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);

    /* Alpha MODULATE of TEXTURE and DIFFUSE, either way round: A At. */
    stage_set(&stage0, T_SELECT1, A_DIFFUSE, A_TEXTURE,
              T_MODULATE, A_DIFFUSE, A_TEXTURE);
    SCHECK(v9x_d3d_state_stage0_color_input(&stage0, &alpha_op) == 1);
    SCHECK(alpha_op == V9X_R3D_ABI_ALPHAOP_MODULATE);

    /* The colour reads the texture: not this case. */
    stage_set(&stage0, T_SELECT2, A_DIFFUSE, A_TEXTURE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_color_input(&stage0, &alpha_op) == 0);
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_color_input(&stage0, &alpha_op) == 0);

    /* The alpha does not read the texture: nothing to bind it for. */
    stage_set(&stage0, T_SELECT2, A_TEXTURE, A_DIFFUSE,
              T_SELECT2, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_color_input(&stage0, &alpha_op) == 0);

    /* A complemented texture, a factor, or a disabled stage: no. */
    stage_set(&stage0, T_SELECT2, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE | A_COMPLEMENT, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_color_input(&stage0, &alpha_op) == 0);
    stage_set(&stage0, T_SELECT1, A_TFACTOR, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_color_input(&stage0, &alpha_op) == 0);
    stage_set(&stage0, T_SELECT2, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_TEXTURE, A_TFACTOR);
    SCHECK(v9x_d3d_state_stage0_color_input(&stage0, &alpha_op) == 0);
    stage_set(&stage0, T_DISABLE, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_color_input(&stage0, &alpha_op) == 0);
}

/*
 * Stage 0's alpha where the DX5 blend takes another (Max Payne on the RTX
 * 3080, 2026-12-29): its health figure is SELECTARG of the texture with the
 * two alphas multiplied and a vertex alpha of 0, and stayed on screen; the
 * shade over its comic strips has the vertex's alpha alone, and hid them.
 */
static void test_stage0_alpha_lost(void)
{
    V9X_D3D_STATE_STAGE stage0;

    /* A decal keeps the texel's alpha and nothing else. */
    stage_set(&stage0, T_SELECT1, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 1);
    stage_set(&stage0, T_SELECT1, A_TEXTURE, A_DIFFUSE,
              T_SELECT2, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 1);
    stage_set(&stage0, T_SELECT2, A_DIFFUSE, A_TEXTURE,
              T_DISABLE, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 1);
    stage_set(&stage0, T_SELECT1, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 0);
    stage_set(&stage0, T_SELECT1, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE | A_COMPLEMENT, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 1);

    /* MODULATE says the texel's, both multiplied, and, beside the blend,
     * the vertex's (alpha_diffuse); no other. */
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 0);
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_DIFFUSE, A_TEXTURE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 0);
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_SELECT2, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 0);
    stage_set(&stage0, T_MODULATE, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_TEXTURE, A_TEXTURE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 1);
    stage_set(&stage0, T_MODULATE2X, A_TEXTURE, A_DIFFUSE,
              T_ADD, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 1);

    /* BLENDTEXTUREALPHA keeps the vertex's. */
    stage_set(&stage0, T_BLENDTEX, A_TEXTURE, A_DIFFUSE,
              T_SELECT2, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 0);
    stage_set(&stage0, T_BLENDTEX, A_TEXTURE, A_DIFFUSE,
              T_SELECT1, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 1);

    /* No texture in the colour, or no stage: not this rule's
     * (v9x_d3d_state_stage0_color_input has the decal's cut-out). */
    stage_set(&stage0, T_SELECT2, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 0);
    stage_set(&stage0, T_DISABLE, A_TEXTURE, A_DIFFUSE,
              T_MODULATE, A_TEXTURE, A_DIFFUSE);
    SCHECK(v9x_d3d_state_stage0_alpha_lost(&stage0) == 0);
}

unsigned int v9x_run_d3d_state_tests(void)
{
    state_failures = 0u;
    test_stage0_alpha_lost();
    test_stage0_color_input();
    test_census_key();
    test_two_stages();
    test_modulate2x();
    test_stage2_fold();
    test_stage0_alpha_diffuse();
    test_texel_alpha();
    test_blend_pair();
    test_alpha_tests();
    test_fog_folds();
    test_repeat_base();
    test_mip_select();
    test_values_match_d3dtypes();
    test_every_field_routes();
    test_stencil_needs_a_buffer();
    test_undefined_address_is_clamp();
    test_depth_active_needs_all_three();
    test_depth_fill_value();
    test_depth_widen();
    test_depth_rescale();
    if (state_failures == 0u) {
        puts("PASS: Direct3D state to neutral draw");
    }
    return state_failures;
}
