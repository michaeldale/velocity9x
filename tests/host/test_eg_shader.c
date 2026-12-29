#include <stdio.h>
#include <string.h>

#include "velocity9x/eg_shader.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* Linux v3.9 evergreen_blit_shaders.c, the little-endian words: the VS
 * and PS that drew byte-exact on M-BXMFA8's HD 5450
 * (docs\decisions\2026-10-27-cedar-first-3d-draw.md). */
static const v9x_u32 linux_blit_vs[16] = {
    0x00000004ul, 0x80800400ul, 0x0000a03cul, 0x95000688ul,
    0x00004000ul, 0x15200688ul, 0x00000000ul, 0x00000000ul,
    0x3c000000ul, 0x67961001ul, 0x00080000ul, 0x00000000ul,
    0x1c000000ul, 0x67961000ul, 0x00000008ul, 0x00000000ul
};

static const v9x_u32 linux_blit_ps[20] = {
    0x00000003ul, 0xa00c0000ul, 0x00000008ul, 0x80400000ul,
    0x00000000ul, 0x95200688ul, 0x00380400ul, 0x00146b10ul,
    0x00380000ul, 0x20146b10ul, 0x00380400ul, 0x40146b00ul,
    0x80380000ul, 0x60146b00ul, 0x00000000ul, 0x00000000ul,
    0x00000010ul, 0x000d1000ul, 0xb0800000ul, 0x00000000ul
};

static v9x_u32 shader[V9X_EG_SHADER_DWORDS_MAX];

static void reset(void)
{
    memset(shader, 0xcc, sizeof(shader));
}

static void test_blit(void)
{
    v9x_u32 count;
    v9x_u32 index;

    reset();
    count = v9x_eg_shader_blit_vs(shader);
    CHECK(count == 16ul);
    for (index = 0ul; index < 16ul; ++index) {
        CHECK(shader[index] == linux_blit_vs[index]);
    }
    reset();
    count = v9x_eg_shader_blit_ps(shader);
    CHECK(count == 20ul);
    for (index = 0ul; index < 20ul; ++index) {
        CHECK(shader[index] == linux_blit_ps[index]);
    }
}

static void test_gouraud_vs(void)
{
    v9x_u32 count;

    reset();
    count = v9x_eg_shader_gouraud_vs(shader);
    CHECK(count == 16ul);
    /* The control flow is the blit's: VC at dword 8 with two fetches,
     * POS0 from R1, PARAM0 from R0 and the end of the program. */
    CHECK(shader[0] == 0x00000004ul && shader[1] == 0x80800400ul);
    CHECK(shader[2] == 0x0000a03cul && shader[3] == 0x95000688ul);
    CHECK(shader[4] == 0x00004000ul && shader[5] == 0x15200688ul);
    CHECK(shader[6] == 0ul && shader[7] == 0ul);
    /* Fetch 1: R1 from offset 0, the whole 32-byte vertex counted and
     * mega fetch set, four floats, selects XYZW. */
    CHECK((shader[8] >> 26) == 31ul);
    CHECK((shader[9] & 0x7ful) == 1ul);
    CHECK(((shader[9] >> 22) & 0x3ful) == V9X_EG_FMT_32_32_32_32_FLOAT);
    CHECK(((shader[9] >> 9) & 0xffful) == 0x688ul);
    CHECK(shader[10] == 0x00080000ul);
    /* Fetch 2: R0 from offset 16, 16 bytes, no mega fetch. */
    CHECK((shader[12] >> 26) == 15ul);
    CHECK((shader[13] & 0x7ful) == 0ul);
    CHECK(((shader[13] >> 22) & 0x3ful) == V9X_EG_FMT_32_32_32_32_FLOAT);
    CHECK(shader[14] == 16ul);
}

static void test_gouraud_ps(void)
{
    v9x_u32 count;
    v9x_u32 slot;
    v9x_u32 w0;
    v9x_u32 w1;

    reset();
    count = v9x_eg_shader_gouraud_ps(shader);
    CHECK(count == 20ul);
    /* ALU clause at dword 4 (address 2), eight slots; then the colour
     * export of R0, done and the end of the program. */
    CHECK(shader[0] == 2ul);
    CHECK(shader[1] == (0x80000000ul | (8ul << 26) | (7ul << 18)));
    CHECK(shader[2] == 0ul && shader[3] == 0x95200688ul);
    for (slot = 0ul; slot < 8ul; ++slot) {
        w0 = shader[4ul + slot * 2ul];
        w1 = shader[5ul + slot * 2ul];
        /* INTERP_ZW for the first group, INTERP_XY for the second. */
        CHECK(((w1 >> 7) & 0x7fful) ==
              (slot < 4ul ? V9X_EG_ALU_INTERP_ZW : V9X_EG_ALU_INTERP_XY));
        /* Barycentric R0.y then R0.x, against PARAM0. */
        CHECK((w0 & 0x1fful) == 0ul);
        CHECK(((w0 >> 10) & 3ul) == 1ul - (slot & 1ul));
        CHECK(((w0 >> 13) & 0x1fful) == V9X_EG_ALU_SRC_PARAM);
        /* Destination R0, channel slot % 4; ZW writes z and w, XY writes
         * x and y; the last slot of each group ends it. */
        CHECK(((w1 >> 21) & 0x7ful) == 0ul);
        CHECK(((w1 >> 29) & 3ul) == (slot & 3ul));
        CHECK(((w1 >> 4) & 1ul) ==
              (slot < 4ul ? ((slot & 3ul) >= 2ul ? 1ul : 0ul) :
                            ((slot & 3ul) < 2ul ? 1ul : 0ul)));
        CHECK((w0 >> 31) == ((slot & 3ul) == 3ul ? 1ul : 0ul));
    }
}

static void test_modulate_vs(void)
{
    v9x_u32 count;

    reset();
    count = v9x_eg_shader_modulate_vs(shader);
    CHECK(count == 20ul);
    /* VC at dword 8 with three fetches; POS0 from R1 (EXPORT_DONE,
     * barrier), PARAM0 from R0 (EXPORT), PARAM1 from R2 (EXPORT_DONE,
     * end of program). */
    CHECK(shader[0] == 4ul && shader[1] == 0x80800800ul);
    CHECK(shader[2] == 0x0000a03cul && shader[3] == 0x95000688ul);
    CHECK(shader[4] == 0x00004000ul && shader[5] == 0x14c00688ul);
    CHECK(shader[6] == 0x00014001ul && shader[7] == 0x15200688ul);
    /* R1: the whole 40-byte vertex, mega fetch. R0: 16 bytes at 16. R2:
     * two floats at 32, z and w filled 0 and 1. */
    CHECK((shader[8] >> 26) == 39ul && shader[10] == 0x00080000ul);
    CHECK((shader[9] & 0x7ful) == 1ul);
    CHECK((shader[12] >> 26) == 15ul && shader[14] == 16ul);
    CHECK((shader[13] & 0x7ful) == 0ul);
    CHECK((shader[16] >> 26) == 7ul && shader[18] == 32ul);
    CHECK((shader[17] & 0x7ful) == 2ul);
    CHECK(((shader[17] >> 22) & 0x3ful) == V9X_EG_FMT_32_32_FLOAT);
    CHECK(((shader[17] >> 9) & 0xffful) ==
          (V9X_EG_SEL_X | (V9X_EG_SEL_Y << 3) | (V9X_EG_SEL_0 << 6) |
           (V9X_EG_SEL_1 << 9)));
}

static void test_modulate_ps(void)
{
    v9x_u32 count;
    v9x_u32 slot;
    v9x_u32 w0;
    v9x_u32 w1;

    reset();
    count = v9x_eg_shader_modulate_ps(shader);
    CHECK(count == 44ul);
    /* ALU (12 slots at dword 8), TC (one fetch at dword 40), ALU (4 slots
     * at dword 32), the colour export of R0. */
    CHECK(shader[0] == 4ul);
    CHECK(shader[1] == (0x80000000ul | (8ul << 26) | (11ul << 18)));
    CHECK(shader[2] == 20ul && shader[3] == 0x80400000ul);
    CHECK(shader[4] == 16ul);
    CHECK(shader[5] == (0x80000000ul | (8ul << 26) | (3ul << 18)));
    CHECK(shader[6] == 0ul && shader[7] == 0x95200688ul);
    /* The coordinate: INTERP_XY of PARAM1 into R1.xy. */
    for (slot = 0ul; slot < 4ul; ++slot) {
        w0 = shader[8ul + slot * 2ul];
        w1 = shader[9ul + slot * 2ul];
        CHECK(((w1 >> 7) & 0x7fful) == V9X_EG_ALU_INTERP_XY);
        CHECK(((w0 >> 13) & 0x1fful) == V9X_EG_ALU_SRC_PARAM + 1ul);
        CHECK(((w1 >> 21) & 0x7ful) == 1ul);
        CHECK(((w1 >> 4) & 1ul) == (slot < 2ul ? 1ul : 0ul));
    }
    /* The colour: the Gouraud PS's eight slots, word for word. */
    {
        v9x_u32 gouraud[V9X_EG_SHADER_DWORDS_MAX];
        v9x_u32 index;

        v9x_eg_shader_gouraud_ps(gouraud);
        for (index = 0ul; index < 16ul; ++index) {
            CHECK(shader[16ul + index] == gouraud[4ul + index]);
        }
    }
    /* R0.c = R0.c * R1.c. */
    for (slot = 0ul; slot < 4ul; ++slot) {
        w0 = shader[32ul + slot * 2ul];
        w1 = shader[33ul + slot * 2ul];
        CHECK(((w1 >> 7) & 0x7fful) == V9X_EG_ALU_MUL);
        CHECK((w0 & 0x1fful) == 0ul && ((w0 >> 10) & 3ul) == slot);
        CHECK(((w0 >> 13) & 0x1fful) == 1ul && ((w0 >> 23) & 3ul) == slot);
        CHECK(((w1 >> 21) & 0x7ful) == 0ul && ((w1 >> 29) & 3ul) == slot);
        CHECK(((w1 >> 4) & 1ul) == 1ul && ((w1 >> 18) & 7ul) == 0ul);
        CHECK((w0 >> 31) == (slot == 3ul ? 1ul : 0ul));
    }
    /* SAMPLE R1.xy into R1. */
    CHECK(shader[40] == (V9X_EG_TEX_SAMPLE | (1ul << 16)));
    CHECK((shader[41] & 0x7ful) == 1ul);
}

static void test_d3d(void)
{
    v9x_u32 other[V9X_EG_SHADER_DWORDS_MAX];
    v9x_u32 count;
    v9x_u32 index;

    /* Untextured VS: VC of two, POS0 from R1, PARAM0 from R0 done and the
     * end of the program, then the fetches at dword 8. */
    reset();
    count = v9x_eg_shader_d3d_vs(0ul, shader);
    CHECK(count == 16ul);
    CHECK(shader[1] == 0x80800400ul && shader[3] == 0x95000688ul);
    CHECK(shader[5] == 0x15200688ul && shader[6] == 0ul && shader[7] == 0ul);
    /* Position: the whole 32-byte vertex, four floats. */
    CHECK((shader[8] >> 26) == 31ul && shader[10] == 0x00080000ul);
    /* Colour: 4 bytes at 16, FMT_8_8_8_8, normalised (NUM_FORMAT_ALL 0)
     * and unsigned, selects XYZW, into R0. */
    CHECK((shader[12] >> 26) == 3ul && shader[14] == 16ul);
    CHECK(shader[13] == (0ul | (0x688ul << 9) | (0x1aul << 22)));

    /* Textured VS: three fetches, PARAM0 an EXPORT, PARAM1 from R2. */
    reset();
    count = v9x_eg_shader_d3d_vs(1ul, shader);
    CHECK(count == 20ul);
    CHECK(shader[1] == 0x80800800ul);
    CHECK(shader[5] == 0x14c00688ul && shader[6] == 0x00014001ul &&
          shader[7] == 0x15200688ul);
    CHECK((shader[16] >> 26) == 7ul && shader[18] == 24ul &&
          (shader[17] & 0x7ful) == 2ul);

    /* NONE is the Gouraud PS; MODULATE the modulate PS with normalised
     * coordinates and nothing else changed. */
    reset();
    count = v9x_eg_shader_d3d_ps(V9X_EG_D3D_OP_NONE, shader);
    v9x_eg_shader_gouraud_ps(other);
    CHECK(count == 20ul);
    for (index = 0ul; index < count; ++index) {
        CHECK(shader[index] == other[index]);
    }
    reset();
    count = v9x_eg_shader_d3d_ps(V9X_EG_D3D_OP_MODULATE, shader);
    v9x_eg_shader_modulate_ps(other);
    CHECK(count == 44ul);
    for (index = 0ul; index < count; ++index) {
        CHECK(shader[index] ==
              (index == 41ul ? other[index] | 0x30000000ul : other[index]));
    }

    /* REPLACE: ALU (4 slots at dword 8), TC at 16, export R0; the
     * coordinate from PARAM1 into R1.xy, sampled normalised into R0. */
    reset();
    count = v9x_eg_shader_d3d_ps(V9X_EG_D3D_OP_REPLACE, shader);
    CHECK(count == 20ul);
    CHECK(shader[0] == 4ul &&
          shader[1] == (0x80000000ul | (8ul << 26) | (3ul << 18)));
    CHECK(shader[2] == 8ul && shader[3] == 0x80400000ul);
    CHECK(shader[4] == 0ul && shader[5] == 0x95200688ul);
    CHECK(shader[6] == 0ul && shader[7] == 0ul);
    CHECK(((shader[8] >> 13) & 0x1fful) == V9X_EG_ALU_SRC_PARAM + 1ul);
    CHECK(((shader[9] >> 21) & 0x7ful) == 1ul);
    CHECK(shader[16] == (V9X_EG_TEX_SAMPLE | (1ul << 16)));
    CHECK((shader[17] & 0x7ful) == 0ul &&
          (shader[17] & 0x30000000ul) == 0x30000000ul);
}

static void test_d3d_lit(void)
{
    v9x_u32 count;
    v9x_u32 slot;
    v9x_u32 w0;
    v9x_u32 w1;

    /* Textured lit VS: five CF words, VC of four at dword 12; PARAM0 R0,
     * PARAM1 R2, PARAM2 R3 done and the end; specular from 20 into R3. */
    reset();
    count = v9x_eg_shader_d3d_vs_lit(1ul, shader);
    CHECK(count == 28ul);
    CHECK(shader[0] == 6ul && shader[1] == 0x80800c00ul);
    CHECK(shader[4] == 0x00004000ul && shader[5] == 0x14c00688ul);
    CHECK(shader[6] == 0x00014001ul && shader[7] == 0x14c00688ul);
    CHECK(shader[8] == 0x0001c002ul && shader[9] == 0x15200688ul);
    CHECK(shader[10] == 0ul && shader[11] == 0ul);
    CHECK((shader[24] >> 26) == 3ul && shader[26] == 20ul);
    CHECK(shader[25] == (3ul | (0x688ul << 9) | (0x1aul << 22)));

    /* Untextured: PARAM1 is specular, the fetches at dword 8. */
    reset();
    count = v9x_eg_shader_d3d_vs_lit(0ul, shader);
    CHECK(count == 20ul);
    CHECK(shader[0] == 4ul && shader[1] == 0x80800800ul);
    CHECK(shader[6] == 0x0001c001ul && shader[7] == 0x15200688ul);
    CHECK(shader[18] == 20ul && (shader[17] & 0x7ful) == 3ul);

    /* MODULATE, specular and fog to 0x00FF8000: interpolation of 20 slots
     * at 8, combine of 20 (16 ALU, two literal pairs) at 48, texture at
     * 88. */
    reset();
    count = v9x_eg_shader_d3d_ps_lit(V9X_EG_D3D_OP_MODULATE, 1ul, 1ul,
                                     0x00ff8000ul, shader);
    CHECK(count == 92ul);
    CHECK(shader[0] == 4ul &&
          shader[1] == (0x80000000ul | (8ul << 26) | (19ul << 18)));
    CHECK(shader[2] == 44ul && shader[3] == 0x80400000ul);
    CHECK(shader[4] == 24ul &&
          shader[5] == (0x80000000ul | (8ul << 26) | (19ul << 18)));
    CHECK(shader[6] == 0ul && shader[7] == 0x95200688ul);
    /* Specular from PARAM2 into R2, all four channels. */
    CHECK(((shader[16] >> 13) & 0x1fful) == V9X_EG_ALU_SRC_PARAM + 2ul);
    CHECK(((shader[17] >> 21) & 0x7ful) == 2ul);
    /* R0.c += R2.c, clamped, x to z. */
    for (slot = 0ul; slot < 3ul; ++slot) {
        w0 = shader[56ul + slot * 2ul];
        w1 = shader[57ul + slot * 2ul];
        CHECK(w0 == ((slot << 10) | (2ul << 13) | (slot << 23) |
                     (slot == 2ul ? 0x80000000ul : 0ul)));
        CHECK(w1 == (0x80000010ul | (slot << 29)));
    }
    /* R1.c = R0.c - L.c, then the literals B 0, G 128/255, R 1, padded. */
    CHECK(shader[62] == (0xfdul << 13 | 0x02000000ul));
    CHECK(shader[63] == (0x00000010ul | (1ul << 21)));
    CHECK((shader[66] >> 31) == 1ul);
    CHECK(shader[68] == 0ul && shader[69] == 0x3f008081ul &&
          shader[70] == 0x3f800000ul && shader[71] == 0ul);
    /* R1.c *= R2.w. */
    CHECK(shader[72] == (1ul | (2ul << 13) | (3ul << 23)));
    CHECK(shader[73] == (0x00000010ul | (1ul << 7) | (1ul << 21)));
    /* R0.c = R1.c + L.c. */
    CHECK(shader[78] == (1ul | (0xfdul << 13)));
    CHECK(shader[79] == (0x00000010ul));
    CHECK(shader[85] == 0x3f008081ul && shader[86] == 0x3f800000ul);
    CHECK(shader[88] == (V9X_EG_TEX_SAMPLE | (1ul << 16)));
    CHECK((shader[89] & 0x7ful) == 1ul &&
          (shader[89] & 0x30000000ul) == 0x30000000ul);

    /* Untextured, specular only: no texture clause, specular PARAM1. */
    reset();
    count = v9x_eg_shader_d3d_ps_lit(V9X_EG_D3D_OP_NONE, 1ul, 0ul, 0ul,
                                     shader);
    CHECK(count == 48ul);
    CHECK(shader[0] == 4ul &&
          shader[1] == (0x80000000ul | (8ul << 26) | (15ul << 18)));
    CHECK(shader[2] == 20ul &&
          shader[3] == (0x80000000ul | (8ul << 26) | (2ul << 18)));
    CHECK(shader[4] == 0ul && shader[5] == 0x95200688ul);
    CHECK(((shader[8] >> 13) & 0x1fful) == V9X_EG_ALU_SRC_PARAM + 1ul);

    /* REPLACE with fog: no colour interpolation, the texel into R0. */
    reset();
    count = v9x_eg_shader_d3d_ps_lit(V9X_EG_D3D_OP_REPLACE, 0ul, 1ul,
                                     0x00000001ul, shader);
    CHECK(count == 64ul);
    CHECK(shader[2] == 30ul && shader[4] == 16ul);
    CHECK((shader[61] & 0x7ful) == 0ul);
    /* 1/255: 2^-8 * 1.00392..., rounded. */
    CHECK(shader[38] == 0x3b808081ul);
}

static void test_d3d_color_key(void)
{
    struct v9x_eg_d3d_ps ps;
    v9x_u32 count;

    /* Unorm channels as floats: exact ends, rounded between. */
    CHECK(v9x_eg_unorm_float_bits(0ul, 31ul) == 0ul);
    CHECK(v9x_eg_unorm_float_bits(31ul, 31ul) == 0x3f800000ul);
    CHECK(v9x_eg_unorm_float_bits(16ul, 31ul) == 0x3f042108ul);
    CHECK(v9x_eg_unorm_float_bits(128ul, 255ul) == 0x3f008081ul);
    CHECK(v9x_eg_unorm_float_bits(1ul, 510ul) == 0x3b008081ul);

    /* MODULATE with a key: the interpolation as the lit PS's (40 dwords at
     * 8), then at 48 R3 = texel - key, R3.x = max |R3.xyz|, kill where the
     * tolerance exceeds it; then the multiply; the texture clause at 76. */
    ps.op = V9X_EG_D3D_OP_MODULATE;
    ps.specular = 0ul;
    ps.fog = 0ul;
    ps.fog_color = 0ul;
    ps.color_key = 1ul;
    ps.key[0] = 0x11111111ul;
    ps.key[1] = 0x22222222ul;
    ps.key[2] = 0x33333333ul;
    ps.key_tolerance = 0x3c000000ul;
    reset();
    count = v9x_eg_shader_d3d_ps_built(&ps, shader);
    CHECK(count == 80ul);
    CHECK(shader[2] == 38ul && shader[3] == 0x80400000ul);
    CHECK(shader[4] == 24ul &&
          shader[5] == (0x80000000ul | (8ul << 26) | (12ul << 18)));
    CHECK(shader[48] == (1ul | (0xfdul << 13) | 0x02000000ul));
    CHECK(shader[49] == (0x10ul | (3ul << 21)));
    CHECK(shader[54] == 0x11111111ul && shader[55] == 0x22222222ul &&
          shader[56] == 0x33333333ul && shader[57] == 0ul);
    CHECK(shader[58] == (3ul | (3ul << 13) | (1ul << 23) | 0x80000000ul));
    CHECK(shader[59] == (0x13ul | (3ul << 7) | (3ul << 21)));
    CHECK(shader[60] == (3ul | (3ul << 13) | (2ul << 23) | 0x80000000ul));
    CHECK(shader[61] == (0x12ul | (3ul << 7) | (3ul << 21)));
    /* KILLGT tolerance, R3.x: no write. */
    CHECK(shader[62] == (0xfdul | (3ul << 13) | 0x80000000ul));
    CHECK(shader[63] == (0x2dul << 7));
    CHECK(shader[64] == 0x3c000000ul && shader[65] == 0ul);
    /* The multiply follows. */
    CHECK(((shader[67] >> 7) & 0x7fful) == V9X_EG_ALU_MUL);
    CHECK(shader[76] == (V9X_EG_TEX_SAMPLE | (1ul << 16)));

    /* REPLACE samples into R0, so the key test reads R0. */
    ps.op = V9X_EG_D3D_OP_REPLACE;
    reset();
    count = v9x_eg_shader_d3d_ps_built(&ps, shader);
    CHECK(shader[32] == (0ul | (0xfdul << 13) | 0x02000000ul));

    /* No key: the lit PS, word for word. */
    {
        v9x_u32 lit[V9X_EG_SHADER_DWORDS_MAX];
        v9x_u32 index;
        v9x_u32 lit_count;

        ps.op = V9X_EG_D3D_OP_MODULATE;
        ps.specular = 1ul;
        ps.fog = 1ul;
        ps.fog_color = 0x00ff8000ul;
        ps.color_key = 0ul;
        reset();
        count = v9x_eg_shader_d3d_ps_built(&ps, shader);
        lit_count = v9x_eg_shader_d3d_ps_lit(V9X_EG_D3D_OP_MODULATE, 1ul, 1ul,
                                             0x00ff8000ul, lit);
        CHECK(count == lit_count);
        for (index = 0ul; index < count; ++index) {
            CHECK(shader[index] == lit[index]);
        }
    }
}

/* MODULATE_RGB (DX5 MODULATE on a texture with alpha, docs\issues\
 * 2026-11-17-oland-nature-tree-leaves-missing-most-frames.md): the
 * MODULATE lit PS with its group ending at z, and alpha the texel's as
 * MAX(R1.w, R1.w) into R0.w instead of the product. Nothing else moves. */
static void test_d3d_modulate_rgb(void)
{
    v9x_u32 modulate[V9X_EG_SHADER_DWORDS_MAX];
    v9x_u32 rgb[V9X_EG_SHADER_DWORDS_MAX];
    v9x_u32 want[2];
    v9x_u32 count;
    v9x_u32 at;
    v9x_u32 w_at = 0ul;
    v9x_u32 differ = 0ul;

    count = v9x_eg_shader_d3d_ps_lit(V9X_EG_D3D_OP_MODULATE, 0ul, 0ul, 0ul,
                                     modulate);
    CHECK(v9x_eg_shader_d3d_ps_lit(V9X_EG_D3D_OP_MODULATE_RGB, 0ul, 0ul,
                                   0ul, rgb) == count);
    (void)v9x_eg_alu_op2(V9X_EG_ALU_MUL, 0ul, 3ul, 1ul, 3ul, 0ul, 3ul, 1ul,
                         want);
    for (at = 0ul; at + 1ul < count; at += 2ul) {
        if (modulate[at] == want[0] && modulate[at + 1ul] == want[1]) {
            w_at = at;
        }
    }
    CHECK(w_at >= 2ul);
    (void)v9x_eg_alu_op2(V9X_EG_ALU_MUL, 0ul, 2ul, 1ul, 2ul, 0ul, 2ul, 1ul,
                         want);
    CHECK(rgb[w_at - 2ul] == want[0] && rgb[w_at - 1ul] == want[1]);
    (void)v9x_eg_alu_op2(V9X_EG_ALU_MAX, 1ul, 3ul, 1ul, 3ul, 0ul, 3ul, 1ul,
                         want);
    CHECK(rgb[w_at] == want[0] && rgb[w_at + 1ul] == want[1]);
    for (at = 0ul; at < count; ++at) {
        if (rgb[at] != modulate[at]) {
            ++differ;
        }
    }
    CHECK(differ <= 4ul);
}

/* The instructions the pixel shader translator needs, held to words built
 * from Mesa's eg_sq.h macros and r600_isa.c opcode numbers alone, without
 * this encoder (docs\decisions\
 * 2026-12-27-terascale-ps11-step1-model.md). */
static void alu_src(struct v9x_eg_alu *alu, v9x_u32 n, v9x_u32 sel,
                    v9x_u32 chan, v9x_u32 neg, v9x_u32 abs)
{
    alu->src[n].sel = sel;
    alu->src[n].chan = chan;
    alu->src[n].neg = neg;
    alu->src[n].abs = abs;
}

static void alu_begin(struct v9x_eg_alu *alu, v9x_u32 inst, v9x_u32 dst_gpr,
                      v9x_u32 dst_chan, v9x_u32 last)
{
    memset(alu, 0, sizeof(*alu));
    alu->inst = inst;
    alu->dst_gpr = dst_gpr;
    alu->dst_chan = dst_chan;
    alu->write = 1ul;
    alu->last = last;
}

static void check_alu(const struct v9x_eg_alu *alu, v9x_u32 w0, v9x_u32 w1)
{
    v9x_u32 out[2];

    out[0] = 0ul;
    out[1] = 0ul;
    CHECK(v9x_eg_alu_encode(alu, out) == 2ul);
    CHECK(out[0] == w0);
    CHECK(out[1] == w1);
}

static void test_alu_words(void)
{
    struct v9x_eg_alu alu;
    v9x_u32 out[4];
    v9x_u32 old[2];

    alu_begin(&alu, V9X_EG_ALU_MULADD, 4ul, 3ul, 1ul);
    alu_src(&alu, 0ul, 1ul, 0ul, 0ul, 0ul);
    alu_src(&alu, 1ul, 2ul, 1ul, 1ul, 0ul);
    alu_src(&alu, 2ul, 3ul, 2ul, 1ul, 0ul);
    alu.clamp = 1ul;
    check_alu(&alu, 0x82804001ul, 0xe0829803ul);

    /* These words are also what LLVM 17's R600 bit ranges give, and the
     * opcodes AMD's manual's (the decision record above). */
    alu_begin(&alu, V9X_EG_ALU_CNDGT, 8ul, 1ul, 0ul);
    alu_src(&alu, 0ul, 5ul, 3ul, 1ul, 0ul);
    alu_src(&alu, 1ul, 6ul, 0ul, 0ul, 0ul);
    alu_src(&alu, 2ul, 7ul, 1ul, 0ul, 0ul);
    check_alu(&alu, 0x0000dc05ul, 0x21034407ul);
    alu.inst = V9X_EG_ALU_CNDGE;
    alu.src[0].neg = 0ul;
    alu.bank_swizzle = 2ul;
    check_alu(&alu, 0x0000cc05ul, 0x210b6407ul);
    alu.inst = V9X_EG_ALU_CNDE;
    alu.bank_swizzle = 0ul;
    alu_src(&alu, 1ul, V9X_EG_ALU_SRC_0, 0ul, 0ul, 0ul);
    alu_src(&alu, 2ul, V9X_EG_ALU_SRC_1, 0ul, 0ul, 0ul);
    check_alu(&alu, 0x001f0c05ul, 0x210320f9ul);

    /* What a three-source word has no room for is refused. */
    alu.omod = V9X_EG_ALU_OMOD_MUL2;
    CHECK(v9x_eg_alu_encode(&alu, out) == 0ul);
    alu.omod = V9X_EG_ALU_OMOD_NONE;
    alu.src[1].abs = 1ul;
    CHECK(v9x_eg_alu_encode(&alu, out) == 0ul);
    alu.src[1].abs = 0ul;
    alu.write = 0ul;
    CHECK(v9x_eg_alu_encode(&alu, out) == 0ul);

    alu_begin(&alu, V9X_EG_ALU_DOT4, 3ul, 2ul, 0ul);
    alu_src(&alu, 0ul, 1ul, 2ul, 0ul, 0ul);
    alu_src(&alu, 1ul, 2ul, 2ul, 0ul, 0ul);
    alu.omod = V9X_EG_ALU_OMOD_MUL4;
    alu.clamp = 1ul;
    check_alu(&alu, 0x01004801ul, 0xc0605f50ul);

    alu_begin(&alu, V9X_EG_ALU_CUBE, 2ul, 0ul, 0ul);
    alu_src(&alu, 0ul, 1ul, 2ul, 0ul, 0ul);
    alu_src(&alu, 1ul, 1ul, 1ul, 0ul, 0ul);
    check_alu(&alu, 0x00802801ul, 0x00406010ul);

    alu_begin(&alu, V9X_EG_ALU_RECIP_IEEE, 2ul, 2ul, 1ul);
    alu_src(&alu, 0ul, 2ul, 2ul, 0ul, 1ul);
    check_alu(&alu, 0x80000802ul, 0x40404311ul);
    /* The same operands under pixel shader 2.0's: LLVM 17's opcodes, moved
     * by hand to bits 7 to 17. */
    alu.inst = V9X_EG_ALU_FRACT;
    check_alu(&alu, 0x80000802ul, 0x40400811ul);
    alu.inst = V9X_EG_ALU_EXP_IEEE;
    check_alu(&alu, 0x80000802ul, 0x40404091ul);
    alu.inst = V9X_EG_ALU_LOG_CLAMPED;
    check_alu(&alu, 0x80000802ul, 0x40404111ul);
    alu.inst = V9X_EG_ALU_RECIPSQRT_CLAMPED;
    check_alu(&alu, 0x80000802ul, 0x40404391ul);
    alu.inst = V9X_EG_ALU_RECIPSQRT_IEEE;
    check_alu(&alu, 0x80000802ul, 0x40404491ul);
    alu.inst = V9X_EG_ALU_SIN;
    check_alu(&alu, 0x80000802ul, 0x40404691ul);
    alu.inst = V9X_EG_ALU_COS;
    check_alu(&alu, 0x80000802ul, 0x40404711ul);

    alu_begin(&alu, V9X_EG_ALU_MOV, 5ul, 0ul, 1ul);
    alu_src(&alu, 0ul, V9X_EG_ALU_SRC_KCACHE0 + 31ul, 3ul, 1ul, 0ul);
    alu.omod = V9X_EG_ALU_OMOD_DIV2;
    check_alu(&alu, 0x80001c9ful, 0x00a00cf0ul);

    alu_begin(&alu, V9X_EG_ALU_ADD, 5ul, 1ul, 1ul);
    alu_src(&alu, 0ul, V9X_EG_ALU_SRC_KCACHE1, 1ul, 0ul, 1ul);
    alu_src(&alu, 1ul, V9X_EG_ALU_SRC_HALF, 0ul, 1ul, 1ul);
    alu.omod = V9X_EG_ALU_OMOD_MUL2;
    check_alu(&alu, 0x821f84a0ul, 0x20a00033ul);

    /* Where the shipped encoder can say the same thing, it does. */
    alu_begin(&alu, V9X_EG_ALU_KILLGT, 0ul, 0ul, 1ul);
    alu_src(&alu, 0ul, V9X_EG_ALU_SRC_LITERAL, 0ul, 0ul, 0ul);
    alu_src(&alu, 1ul, 3ul, 0ul, 0ul, 1ul);
    alu.write = 0ul;
    (void)v9x_eg_alu_op2_ex(V9X_EG_ALU_KILLGT, V9X_EG_ALU_SRC_LITERAL, 0ul,
                            3ul, 0ul,
                            V9X_EG_ALU_NO_WRITE | V9X_EG_ALU_ABS_SRC1, 0ul,
                            0ul, 1ul, old);
    check_alu(&alu, old[0], old[1]);

    /* An ALU clause with constants: one line, then two from line 5 of
     * buffer 3. */
    CHECK(v9x_eg_cf_alu_constants(9ul, 128ul, 0ul, 0ul, 1ul, out) == 2ul);
    CHECK(out[0] == 0x40000009ul && out[1] == 0xa1fc0000ul);
    CHECK(v9x_eg_cf_alu_constants(9ul, 12ul, 3ul, 5ul, 2ul, out) == 2ul);
    CHECK(out[0] == 0x80c00009ul && out[1] == 0xa02c0014ul);

    /* Unit 3, a cube's coordinates: y, x, w and one, x to z normalised. */
    CHECK(v9x_eg_tex_sample_unit(3ul, 6ul,
              V9X_EG_SEL_Y | (V9X_EG_SEL_X << 3) | (V9X_EG_SEL_W << 6) |
              (V9X_EG_SEL_1 << 9), 7ul, 7ul, out) == 4ul);
    CHECK(out[0] == 0x00060310ul && out[1] == 0x700d1007ul);
    CHECK(out[2] == 0xac118000ul && out[3] == 0ul);
}

unsigned int v9x_run_eg_shader_tests(void)
{
    failures = 0u;
    test_blit();
    test_gouraud_vs();
    test_gouraud_ps();
    test_modulate_vs();
    test_modulate_ps();
    test_d3d();
    test_d3d_lit();
    test_d3d_color_key();
    test_d3d_modulate_rgb();
    test_alu_words();
    return failures;
}
