#include <stdio.h>
#include <string.h>

#include "velocity9x/gf108_d3d.h"
#include "gf108_sh_sim.h"

/*
 * The GF108's Direct3D builders. The encoder's words are held to numbers
 * worked out from Mesa's nv50_ir_emit_nvc0.cpp by hand and read back by
 * envytools' envydis; the fixed function's programs are run in the model;
 * the tables and the words of a draw are held to NVIDIA's cl9097.h and
 * Mesa's nvc0 driver. What the two chips share is test_ga102_d3d.c's.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define R(n)   V9X_GA102_SH_R(n)
#define RZ     V9X_GA102_SH_RZ
#define IMM    V9X_GA102_SH_IMM
#define NEG(x) V9X_GA102_SH_NEG(x)
#define ABS(x) V9X_GA102_SH_ABS(x)
#define SAT(x) V9X_GA102_SH_SAT(x)
#define C(off) V9X_GA102_SH_C(0ul, (off))

static v9x_u32 words[V9X_GA102_D3D_PROGRAM_WORDS];

static v9x_u32 float_bits(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static float bits_float(v9x_u32 bits)
{
    float value;

    memcpy(&value, &bits, sizeof value);
    return value;
}

static int near_to(float a, float b)
{
    float d = a - b;

    return d < 1.0e-5f && d > -1.0e-5f;
}

/* ---- The encoder. ---- */

static void test_encoder(void)
{
    static const v9x_u32 want[][2] = {
        { 0xfff01c66ul, 0x06000070ul },     /* vfetch r0-r3, a[70h] */
        { 0x00001de4ul, 0x28004000ul },     /* mov r0, c0[0] */
        { 0x0c005de4ul, 0x28000000ul },     /* mov r1, r3 */
        { 0x00009de2ul, 0x18000000ul },     /* mov r2, 0 */
        { 0x0c209c00ul, 0x50000000ul },     /* add r2, r2, r3 */
        { 0x0c209f40ul, 0x50020000ul },     /* add_sat r2, -r2, -|r3| */
        { 0x10209c00ul, 0x50004000ul },     /* add r2, r2, c0[4] */
        { 0x00209c00ul, 0x5000cfe0ul },     /* add r2, r2, 1.0 */
        { 0x34209c02ul, 0x28f73333ul },     /* add r2, r2, 0.1's bits */
        { 0x0c209c00ul, 0x59800000ul },     /* mul rz r2, r2, r3 */
        { 0x0c209c20ul, 0x5a000000ul },     /* mul_sat r2, r2, -r3 */
        { 0x0c209c00ul, 0x30020000ul },     /* fma r2, r2, r3, r1 */
        { 0x50209d00ul, 0x30068000ul },     /* fma r2, r2, r3, -c0[14h] */
        { 0x50209c00ul, 0x30064000ul },     /* fma r2, r2, c0[14h], r3 */
        { 0x0c209cc0ul, 0x081e0000ul },     /* max r2, |r2|, |r3| */
        { 0x0c209c00ul, 0x080e0000ul },     /* min r2, r2, r3 */
        { 0xfc21dc00ul, 0x208e0000ul },     /* set p0, lt, r2, r63 */
        { 0x0c209c04ul, 0x20000000ul },     /* selp r2, r2, r3, p0 */
        { 0x10209c00ul, 0xc8000000ul },     /* rcp r2, r2 */
        { 0x09209c84ul, 0x10020000ul },     /* floor r2, r2 */
        { 0xfff09c00ul, 0xc07e007cul },     /* interp r2, a[7ch] */
        { 0xfff09c80ul, 0xc07e0080ul },     /* interp flat r2, a[80h] */
        { 0xfc811d06ul, 0x8013c101ul },     /* tex r4, t1 s1 2d r8 */
        { 0xfc811d06ul, 0x8033c000ul },     /* tex r4, t0 s0 cube r8 */
        { 0x03f01c66ul, 0x0a7e0070ul },     /* export a[70h], r0-r3 */
        { 0x000001e7ul, 0x98000000ul },     /* (p0) discard */
        { 0x00001de7ul, 0x80000000ul }      /* exit */
    };
    struct v9x_ga102_sh sh;
    v9x_u32 at;

    v9x_ga102_sh_init(&sh, words, 256ul);
    v9x_ga102_sh_ald(&sh, R(0), 0x70ul, 4ul);
    v9x_ga102_sh_mov(&sh, R(0), C(0ul));
    v9x_ga102_sh_mov(&sh, R(1), R(3));
    v9x_ga102_sh_imm(&sh, 0ul);
    v9x_ga102_sh_mov(&sh, R(2), IMM);
    v9x_ga102_sh_fadd(&sh, R(2), R(2), R(3));
    v9x_ga102_sh_fadd(&sh, SAT(R(2)), NEG(R(2)), NEG(ABS(R(3))));
    v9x_ga102_sh_fadd(&sh, R(2), R(2), C(4ul));
    v9x_ga102_sh_imm(&sh, 0x3f800000ul);
    v9x_ga102_sh_fadd(&sh, R(2), R(2), IMM);
    v9x_ga102_sh_imm(&sh, 0x3dcccccdul);
    v9x_ga102_sh_fadd(&sh, R(2), R(2), IMM);
    v9x_ga102_sh_fmul_rz(&sh, R(2), R(2), R(3));
    v9x_ga102_sh_fmul(&sh, SAT(R(2)), R(2), NEG(R(3)));
    v9x_ga102_sh_fmad(&sh, R(2), R(2), R(3), R(1));
    v9x_ga102_sh_fmad(&sh, R(2), R(2), R(3), NEG(C(0x14ul)));
    v9x_ga102_sh_fmad(&sh, R(2), R(2), C(0x14ul), R(3));
    v9x_ga102_sh_fmax(&sh, R(2), ABS(R(2)), ABS(R(3)));
    v9x_ga102_sh_fmin(&sh, R(2), R(2), R(3));
    v9x_ga102_sh_fsetp(&sh, 0ul, V9X_GA102_SH_CC_LT, R(2), RZ);
    v9x_ga102_sh_sel(&sh, R(2), R(2), R(3), 0ul);
    v9x_ga102_sh_mufu(&sh, R(2), V9X_GA102_SH_MUFU_RCP, R(2));
    v9x_ga102_sh_floor(&sh, R(2), R(2));
    v9x_ga102_sh_ipa(&sh, R(2), 0x7cul, V9X_GA102_SH_IPA_PASS);
    v9x_ga102_sh_ipa(&sh, R(2), 0x80ul, V9X_GA102_SH_IPA_FLAT);
    v9x_ga102_sh_tex(&sh, R(4), R(6), R(8), RZ, 0ul, 1ul,
                     V9X_GA102_SH_TEX_2D, V9X_GA102_SH_LOD_AUTO, 0xful, 0ul);
    v9x_ga102_sh_tex(&sh, R(4), R(6), R(8), RZ, 0ul, 0ul,
                     V9X_GA102_SH_TEX_CUBE, V9X_GA102_SH_LOD_AUTO, 0xful,
                     0ul);
    v9x_ga102_sh_ast(&sh, 0x70ul, R(0), 4ul);
    v9x_ga102_sh_predicate(&sh, 0ul);
    v9x_ga102_sh_kill(&sh);
    v9x_ga102_sh_exit(&sh);
    CHECK(sh.invalid == 0ul && sh.overflow == 0ul);
    CHECK(sh.count == sizeof(want) / sizeof(v9x_u32));
    CHECK(sh.registers == 11ul);
    for (at = 0ul; at < sizeof(want) / sizeof(want[0]); ++at) {
        if (words[at * 2ul] != want[at][0] ||
            words[at * 2ul + 1ul] != want[at][1]) {
            printf("FAIL gf108 instruction %lu: %08lx %08lx, not %08lx "
                   "%08lx\n", (unsigned long)at,
                   (unsigned long)words[at * 2ul],
                   (unsigned long)words[at * 2ul + 1ul],
                   (unsigned long)want[at][0], (unsigned long)want[at][1]);
            ++failures;
        }
    }

    /* What the chip has no form for. */
    v9x_ga102_sh_init(&sh, words, 256ul);
    v9x_ga102_sh_fmul(&sh, R(0), ABS(R(1)), R(2));
    CHECK(sh.invalid != 0ul);
    v9x_ga102_sh_init(&sh, words, 256ul);
    v9x_ga102_sh_mov(&sh, R(63), R(0));
    CHECK(sh.invalid != 0ul);
    v9x_ga102_sh_init(&sh, words, 256ul);
    v9x_ga102_sh_fmad(&sh, R(0), R(1), C(0ul), C(4ul));
    CHECK(sh.invalid != 0ul);
    v9x_ga102_sh_init(&sh, words, 256ul);
    v9x_ga102_sh_tex(&sh, R(4), R(8), R(0), RZ, 0ul, 0ul,
                     V9X_GA102_SH_TEX_2D, V9X_GA102_SH_LOD_AUTO, 0xful, 0ul);
    CHECK(sh.invalid != 0ul);
    v9x_ga102_sh_init(&sh, words, 256ul);
    v9x_ga102_sh_mufu(&sh, R(0), V9X_GA102_SH_MUFU_SQRT, R(0));
    CHECK(sh.invalid != 0ul);
    v9x_ga102_sh_init(&sh, words, 3ul);
    v9x_ga102_sh_mov(&sh, R(0), R(1));
    v9x_ga102_sh_exit(&sh);
    CHECK(sh.overflow != 0ul && sh.invalid == 0ul);
}

/* A select of 32 bits goes by two moves. */
static void test_select(void)
{
    static struct ga102_sim sim;
    struct v9x_ga102_sh sh;
    int holds;

    v9x_ga102_sh_init(&sh, words, 64ul);
    v9x_ga102_sh_imm(&sh, 0x3f812345ul);
    v9x_ga102_sh_sel(&sh, R(1), R(2), IMM, 0ul);
    v9x_ga102_sh_exit(&sh);
    CHECK(sh.invalid == 0ul && sh.count == 6ul);
    for (holds = 0; holds < 2; ++holds) {
        memset(&sim, 0, sizeof sim);
        sim.pred[0] = holds;
        sim.reg[2] = 7ul;
        CHECK(gf108_sim_run(&sim, words, sh.count, 0));
        CHECK(sim.reg[1] == (holds ? 7ul : 0x3f812345ul));
    }
}

/* ---- The programs. ---- */

#define HEADER V9X_GA102_SPH_WORDS

static void run(struct ga102_sim *sim, const struct v9x_ga102_program *program,
                ga102_sim_texel_fn texel)
{
    CHECK(ga102_sh_hazard(words + HEADER, program->words - HEADER) == 0ul);
    if (!ga102_sim_run(sim, words + HEADER, program->words - HEADER, texel)) {
        printf("FAIL gf108: the model stopped at instruction %lu (%s)\n",
               (unsigned long)sim->error_at, sim->error);
        ++failures;
    }
}

static void check_vertex(v9x_u32 vectors, v9x_u32 two)
{
    static struct ga102_sim sim;
    struct v9x_ga102_program program;
    v9x_u32 passed = vectors != 0ul ? (vectors - 1ul) * 4ul :
                     two != 0ul ? 12ul : 10ul;
    v9x_u32 index;
    float w;

    if (vectors != 0ul) {
        CHECK(v9x_ga102_d3d_vertex_program_wide(
                  words, V9X_GA102_D3D_PROGRAM_WORDS, vectors, &program) ==
              V9X_STATUS_OK);
    } else {
        CHECK(v9x_ga102_d3d_vertex_program(words, V9X_GA102_D3D_PROGRAM_WORDS,
                                           two, &program) == V9X_STATUS_OK);
    }
    /* Mesa's word for a vertex program, and an empty range. */
    CHECK(words[0] == (0x20061ul | (1ul << 10)) && words[4] == 0x000ff000ul);
    CHECK(program.registers <= 63ul && program.registers >= 4ul);
    memset(&sim, 0, sizeof sim);
    for (index = 0ul; index < 64ul; ++index) {
        sim.in[0x80 / 4 + index] = float_bits(0.03125f * (float)(long)index);
    }
    sim.in[0x80 / 4] = float_bits(160.0f);
    sim.in[0x80 / 4 + 1] = float_bits(359.5f);
    sim.in[0x80 / 4 + 2] = float_bits(0.25f);
    sim.in[0x80 / 4 + 3] = float_bits(0.5f);
    v9x_ga102_d3d_vertex_constants(sim.c, 640ul, 480ul, 0.5f);
    run(&sim, &program, 0);
    w = bits_float(sim.out[0x7c / 4]);
    CHECK(w == 2.0f);
    CHECK(near_to(bits_float(sim.out[0x70 / 4]) / w, 160.5f / 320.0f - 1.0f));
    CHECK(near_to(bits_float(sim.out[0x74 / 4]) / w, 0.5f));
    CHECK(near_to(bits_float(sim.out[0x78 / 4]) / w, 0.25f));
    for (index = 0ul; index < (vectors != 0ul ? passed : 10ul); ++index) {
        CHECK(sim.out[0x80 / 4 + index] == sim.in[0x90 / 4 + index]);
    }
    CHECK(two == 0ul || (sim.out[0xa8 / 4] == sim.in[0xc0 / 4] &&
                         sim.out[0xac / 4] == sim.in[0xc4 / 4]));
    /* The header names what is read from address 0, a bit a word from word
     * 5, and what is written from 40h, from word 13. */
    for (index = 0ul; index < 0x100ul; ++index) {
        CHECK(((words[5ul + index / 32ul] >> (index % 32ul)) & 1ul) ==
                  sim.in_read[index] ||
              5ul + index / 32ul >= 13ul);
        if (index >= 0x10ul && 13ul + (index - 0x10ul) / 32ul < HEADER) {
            CHECK(((words[13ul + (index - 0x10ul) / 32ul] >>
                    ((index - 0x10ul) % 32ul)) & 1ul) ==
                  sim.out_written[index]);
        }
    }
}

static const float diffuse[4] = { 0.75f, 0.5f, 0.25f, 0.625f };
static const float specular[4] = { 0.5f, 0.125f, 0.0625f, 0.25f };
static const float texels[2][4] = {
    { 0.25f, 1.0f, 0.5f, 0.375f }, { 0.625f, 0.375f, 0.875f, 0.75f }
};
static const float fog[3] = { 0.125f, 0.25f, 1.0f };
static const float uv[4] = { 0.25f, 0.75f, 0.375f, 0.875f };
static v9x_u32 fetched;

static void texel(v9x_u32 handle, v9x_u32 shape, v9x_u32 lod,
                  const float *coords, float rgba[4])
{
    CHECK(shape == V9X_GA102_SH_TEX_2D && lod == V9X_GA102_SH_LOD_AUTO);
    CHECK(handle < 2ul);
    handle &= 1ul;
    CHECK(near_to(coords[0], uv[handle * 2ul]) &&
          near_to(coords[1], uv[handle * 2ul + 1ul]));
    fetched |= 1ul << handle;
    memcpy(rgba, texels[handle], sizeof texels[handle]);
}

static float at_most_one(float value)
{
    return value > 1.0f ? 1.0f : value;
}

static void expect(const struct v9x_ga102_d3d_combine *c, float *rgba)
{
    const float *t;
    v9x_u32 unit;
    v9x_u32 k;

    memcpy(rgba, diffuse, sizeof diffuse);
    for (unit = 0ul; unit < c->units; ++unit) {
        t = texels[unit];
        for (k = 0ul; k < 3ul; ++k) {
            switch (c->color[unit]) {
            case V9X_GA102_D3D_COLOR_REPLACE:
                rgba[k] = t[k];
                break;
            case V9X_GA102_D3D_COLOR_MODULATE:
                rgba[k] *= t[k];
                break;
            case V9X_GA102_D3D_COLOR_DECAL:
                rgba[k] = t[k] * t[3] + rgba[k] * (1.0f - t[3]);
                break;
            case V9X_GA102_D3D_COLOR_MODULATE2X:
                rgba[k] = at_most_one(2.0f * rgba[k] * t[k]);
                break;
            case V9X_GA102_D3D_COLOR_INPUT:
                break;
            default:
                rgba[k] = at_most_one(rgba[k] + t[k]);
                break;
            }
        }
        if (c->alpha[unit] == V9X_GA102_D3D_ALPHA_REPLACE) {
            rgba[3] = t[3];
        } else if (c->alpha[unit] == V9X_GA102_D3D_ALPHA_MODULATE) {
            rgba[3] *= t[3];
        }
    }
    for (k = 0ul; k < 3ul; ++k) {
        if (c->specular != 0ul) {
            rgba[k] = at_most_one(rgba[k] + specular[k]);
        }
        if (c->fog != 0ul) {
            rgba[k] = rgba[k] * specular[3] + fog[k] * (1.0f - specular[3]);
        }
    }
}

static void check_pixel(const struct v9x_ga102_d3d_combine *c)
{
    static struct ga102_sim sim;
    struct v9x_ga102_program program;
    const float rhw = 0.25f;
    float rgba[4];
    v9x_u32 k;

    CHECK(v9x_ga102_d3d_pixel_program(words, V9X_GA102_D3D_PROGRAM_WORDS, c,
                                      &program) == V9X_STATUS_OK);
    CHECK(program.registers <= 63ul);
    /* Mesa's word for a pixel program with one colour, and a kill. */
    CHECK(words[0] == (0x24062ul | (5ul << 10) |
                       (c->units != 0ul && c->key != 0ul ? 0x8000ul : 0ul)));
    CHECK(words[5] == 0x80000000ul && words[18] == 0xful && words[19] == 0ul);
    memset(&sim, 0xcc, sizeof sim);
    sim.killed = 0;
    memset(sim.in_read, 0, sizeof sim.in_read);
    memset(sim.pred, 0, sizeof sim.pred);
    sim.in[0x7c / 4] = float_bits(rhw);
    for (k = 0ul; k < 4ul; ++k) {
        sim.in[0x80 / 4 + k] =
            float_bits(diffuse[k] * (c->flat != 0ul ? 1.0f : rhw));
        sim.in[0x90 / 4 + k] = float_bits(
            specular[k] * (c->flat != 0ul && k < 3ul ? 1.0f : rhw));
        sim.in[0xa0 / 4 + k] = float_bits(uv[k] * rhw);
    }
    for (k = 0ul; k < 3ul; ++k) {
        sim.c[V9X_GA102_D3D_PC_FOG + k] = float_bits(fog[k]);
        sim.c[V9X_GA102_D3D_PC_KEY + k] = float_bits(texels[0][k]);
    }
    sim.c[V9X_GA102_D3D_PC_KEY + 3ul] = float_bits(1.0f / 126.0f);
    fetched = 0ul;
    run(&sim, &program, texel);
    CHECK(sim.killed == (int)(c->units != 0ul ? c->key : 0ul));
    CHECK(fetched == (1ul << c->units) - 1ul);
    expect(c, rgba);
    for (k = 0ul; k < 4ul; ++k) {
        CHECK(near_to(ga102_sim_reg(&sim, k), rgba[k]));
    }
    for (k = 0ul; k < 12ul; ++k) {
        CHECK(((words[6] >> (k * 2ul)) & 3ul) ==
              (sim.in_read[0x20ul + k] == 0ul ? 0ul :
                                              3ul - sim.in_read[0x20ul + k]));
    }
}

/* Every combine of one unit, and of two those the first unit's six colours
 * make with the second's. */
static void test_programs(void)
{
    struct v9x_ga102_d3d_combine c;
    v9x_u32 n;

    check_vertex(0ul, 0ul);
    check_vertex(0ul, 1ul);
    check_vertex(V9X_GA102_D3D_WIDE_VECTORS, 0ul);
    check_vertex(V9X_GA102_D3D_WIDE9_VECTORS, 0ul);
    for (n = 0ul; n < 16ul * 6ul * 6ul * 3ul && failures < 20u; ++n) {
        memset(&c, 0, sizeof c);
        c.specular = n & 1ul;
        c.fog = (n >> 1) & 1ul;
        c.key = (n >> 2) & 1ul;
        c.flat = (n >> 3) & 1ul;
        c.color[0] = (n >> 4) % 6ul;
        c.color[1] = (n >> 4) / 6ul % 6ul;
        c.alpha[0] = (n >> 4) / 36ul;
        c.alpha[1] = 2ul - c.alpha[0];
        c.units = 2ul;
        check_pixel(&c);
        if (c.color[1] == 0ul) {
            c.units = 1ul;
            check_pixel(&c);
            c.units = 0ul;
            c.key = 0ul;
            check_pixel(&c);
        }
    }
}

/* ---- The tables. ---- */

static void test_tables(void)
{
    struct v9x_ga102_d3d_texture texture;
    struct v9x_ga102_d3d_sampler sampler;
    v9x_u32 header[V9X_GA102_TABLE_WORDS];

    /* Linear A8R8G8B8, 200 by 100: Mesa's numbers for BGRA8 without a kind,
     * A8B8G8R8 of four UNORM (2), x from blue (4), y green, z red, w alpha. */
    memset(&texture, 0, sizeof texture);
    texture.format = V9X_GA102_D3D_TEX_A8R8G8B8;
    texture.address = 0x00123400ul;
    texture.pitch = 832ul;
    texture.width = 200ul;
    texture.height = 100ul;
    CHECK(v9x_ga102_d3d_header(header, &texture));
    CHECK(header[0] == (0x08ul | (2ul << 6) | (2ul << 9) | (2ul << 12) |
                        (2ul << 15) | (4ul << 18) | (3ul << 21) |
                        (2ul << 24) | (5ul << 27)));
    CHECK(header[1] == 0x00123400ul);
    CHECK(header[2] == (0x00001000ul | 0x40000000ul | 0x80000000ul |
                        0x00040000ul | 0x0001c000ul));
    CHECK(header[3] == 832ul && header[4] == 200ul &&
          header[5] == ((1ul << 16) | 100ul));
    CHECK(header[6] == 0ul && header[7] == 0ul);
    texture.pitch = 840ul;
    CHECK(!v9x_ga102_d3d_header(header, &texture));

    /* A tiled DXT1 chain of 8 levels, blocks of 2^2 tiles. */
    texture.format = V9X_GA102_D3D_TEX_DXT1;
    texture.address = 0x04002000ul;
    texture.pitch = 0ul;
    texture.width = 128ul;
    texture.height = 64ul;
    texture.tiled = 1ul;
    texture.block = 2ul;
    texture.levels = 8ul;
    CHECK(v9x_ga102_d3d_header(header, &texture));
    CHECK((header[0] & 0x3ful) == 0x24ul);
    CHECK(header[2] == (0x00001000ul | 0x40000000ul | 0x80000000ul |
                        0x00004000ul | (2ul << 22)));
    CHECK(header[3] == 0x00300000ul && header[4] == (0x80000000ul | 128ul));
    CHECK(header[5] == (64ul | (1ul << 16) | (7ul << 28)));
    CHECK(header[6] == 0x03000000ul && header[7] == 0x70ul);
    texture.width = 64ul;
    texture.levels = 7ul;
    texture.cube = 1ul;
    CHECK(v9x_ga102_d3d_header(header, &texture));
    CHECK((header[2] & 0x0003c000ul) == 0x0000c000ul &&
          (header[5] >> 16) == ((6ul << 12) | 1ul));
    /* 5:6:5, whose layout is above 15. */
    texture.format = V9X_GA102_D3D_TEX_R5G6B5;
    CHECK(v9x_ga102_d3d_header(header, &texture));
    CHECK((header[0] & 0x0003fffful) == (0x15ul | (2ul << 6) | (2ul << 9) |
                                         (2ul << 12) | (2ul << 15)) &&
          (header[0] >> 27) == 7ul);

    /* A volume: its slices beside the height; no DXT one. */
    texture.cube = 0ul;
    texture.block = 0ul;
    texture.levels = 3ul;
    texture.depth = 16ul;
    texture.format = V9X_GA102_D3D_TEX_L16;
    CHECK(v9x_ga102_d3d_header(header, &texture));
    CHECK((header[2] & 0x0003c000ul) == 0x00008000ul &&
          header[5] == (64ul | (16ul << 16) | (2ul << 28)) &&
          header[7] == 0x20ul);
    texture.format = V9X_GA102_D3D_TEX_DXT1;
    CHECK(!v9x_ga102_d3d_header(header, &texture));
    texture.depth = 0ul;
    /* sRGB is a bit beside the type. */
    texture.format = V9X_GA102_D3D_TEX_A8R8G8B8;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          (header[2] & 0x400ul) == 0ul);
    texture.srgb = 1ul;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          (header[2] & 0x400ul) != 0ul);
    texture.srgb = 0ul;
    /* Floats: the layouts cl9097tex.h numbers, and FLOAT (7) four times. */
    {
        static const v9x_u32 layouts[6] = {
            0x1bul, 0x0cul, 0x03ul, 0x0ful, 0x04ul, 0x01ul
        };
        v9x_u32 n;

        for (n = 0ul; n < 6ul; ++n) {
            texture.format = V9X_GA102_D3D_TEX_R16F + n;
            CHECK(v9x_ga102_d3d_header(header, &texture));
            CHECK((header[0] & 0x3ful) == layouts[n] &&
                  ((header[0] >> 6) & 0xffful) == 07777ul);
        }
    }

    /* The sampler's fields are the same but for the cube's bit. */
    memset(&sampler, 0, sizeof sampler);
    sampler.wrap_u = V9X_GA102_D3D_CLAMP;
    sampler.mag_linear = 1ul;
    sampler.min_linear = 1ul;
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[0] == (0x00026000ul | 2ul | (2ul << 6)));
    CHECK(header[1] == (2ul | (2ul << 4) | (1ul << 6)));
}

/* ---- The words of a draw. ---- */

/*
 * A push read as the host does: each method's value, by its number. Every
 * method has to be one cl9097.h or Mesa's nvc0_3d.xml.h has; those the
 * GA102 sends and this class has not are named.
 */
static v9x_u32 value[0x1000];
static v9x_u32 times[0x1000];

static void read_push(const struct v9x_ga102_push *push)
{
    static const v9x_u32 absent[] = {
        0x0600ul, 0x0da4ul, 0x1138ul, 0x1208ul, 0x2014ul
    };
    v9x_u32 at = 0ul;
    v9x_u32 count;
    v9x_u32 method;
    v9x_u32 kind;
    v9x_u32 n;

    memset(value, 0, sizeof value);
    memset(times, 0, sizeof times);
    while (at < push->count) {
        kind = push->words[at] >> 29;
        count = (push->words[at] >> 16) & 0x1ffful;
        method = push->words[at] & 0x1ffful;
        ++at;
        CHECK(kind == 1ul || kind == 3ul);
        CHECK(count != 0ul && at + count <= push->count);
        if (kind != 1ul && kind != 3ul) {
            return;
        }
        for (n = 0ul; n < count && at < push->count; ++n, ++at) {
            CHECK(method < 0x1000ul);
            value[method & 0xffful] = push->words[at];
            ++times[method & 0xffful];
            method += kind == 1ul ? 1ul : 0ul;
        }
    }
    for (n = 0ul; n < sizeof absent / sizeof absent[0]; ++n) {
        CHECK(times[absent[n] / 4ul] == 0ul);
    }
}

#define SENT(method) (times[(method) / 4ul])
#define GIVEN(method) (value[(method) / 4ul])

/* V9X_GF108_PUSH_DUMP: every word sent, for a check of each value against
 * cl9097.h by a script. */
#ifdef V9X_GF108_PUSH_DUMP
#define DUMP(push) do { v9x_u32 i_; for (i_ = 0ul; i_ < (push)->count; ++i_) { \
    printf("PUSH %08lx\n", (unsigned long)(push)->words[i_]); } } while (0)
#else
#define DUMP(push) ((void)0)
#endif

static void test_setup(void)
{
    static v9x_u32 room[1024];
    struct v9x_ga102_push push;

    v9x_ga102_push_init(&push, room, 1024ul);
    v9x_ga102_push_3d_setup(&push);
    v9x_gf108_push_3d_memory(&push, 0x03e00000ul, 0x0f000000ul);
    CHECK(push.overflow == 0ul);
    read_push(&push);
    DUMP(&push);
    CHECK(GIVEN(0x0000ul) == 0x9197ul);
    /* The later class has a mesh control where this has the vertex
     * attributes' packing. */
    CHECK(SENT(0x114cul) == 0ul);
    CHECK(GIVEN(0x1608ul) == 0ul && GIVEN(0x160cul) == 0x03e00000ul);
    CHECK(GIVEN(0x17c0ul) == 0x0f000000ul && GIVEN(0x17c4ul) == 3ul);
    CHECK(GIVEN(0x16a8ul) == 0x00030003ul && GIVEN(0x1664ul) == 4ul);
    /* Sixteen textures for a pixel shader; the engine starts with four. */
    CHECK(GIVEN(0x2240ul) == 0x54ul);
}

static void base_state(struct v9x_ga102_d3d_state *state)
{
    memset(state, 0, sizeof *state);
    state->target.address = 0x10000000ul;
    state->target.width = 640ul;
    state->target.height = 480ul;
    state->target.pitch = 2560ul;
    state->target.tiled = 1ul;
    state->target.block = 4ul;
    state->target_format = V9X_GA102_D3D_TEX_A8R8G8B8;
    state->zeta = state->target;
    state->zeta.address = 0x18000000ul;
    state->zeta_bytes = 4ul;
    state->has_zeta = 1ul;
    state->depth_func = 4ul;
    state->depth_write = 1ul;
    state->color_mask = 0x1111ul;
    state->scissor.x1 = 640ul;
    state->scissor.y1 = 480ul;
    state->combine.units = 2ul;
}

static void test_draw(void)
{
    static v9x_u32 room[V9X_GA102_D3D_DRAW_WORDS];
    struct v9x_ga102_d3d_state state;
    struct v9x_ga102_d3d_parts parts;
    struct v9x_ga102_program vertex;
    struct v9x_ga102_program pixel;
    struct v9x_ga102_push push;

    base_state(&state);
    memset(&parts, 0, sizeof parts);
    parts.vertex_program = 0x00000080ul;
    parts.pixel_program = 0x00000400ul;
    parts.vertex_constants = 0x03c00500ul;
    parts.pixel_constants = 0x03c00600ul;
    parts.headers = 0x03c00700ul;
    parts.samplers = 0x03c00780ul;
    parts.vertices = 0x03c00800ul;
    parts.coordinates = 0x03c00a00ul;
    parts.count = 6ul;
    vertex.words = 100ul;
    vertex.registers = 19ul;
    pixel.words = 120ul;
    pixel.registers = 27ul;
    v9x_ga102_push_init(&push, room, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(push.overflow == 0ul);
    read_push(&push);
    /* Both programs, by their place in the region; every other stage off. */
    CHECK(GIVEN(0x2040ul) == 0x11ul && GIVEN(0x2044ul) == 0x80ul &&
          GIVEN(0x204cul) == 19ul);
    CHECK(GIVEN(0x2140ul) == 0x51ul && GIVEN(0x2144ul) == 0x400ul &&
          GIVEN(0x214cul) == 27ul);
    CHECK(GIVEN(0x2000ul) == 0ul && SENT(0x2000ul) == 1ul &&
          GIVEN(0x2080ul) == 0x20ul && GIVEN(0x2100ul) == 0x40ul);
    CHECK(SENT(0x021cul) == 1ul && GIVEN(0x021cul) == 0x1111ul);
    /* The pixel stage's two textures and samplers, one method each. */
    CHECK(SENT(0x2484ul) == 2ul &&
          GIVEN(0x2484ul) == ((1ul << 9) | (1ul << 1) | 1ul));
    CHECK(SENT(0x2480ul) == 2ul &&
          GIVEN(0x2480ul) == ((1ul << 12) | (1ul << 4) | 1ul));
    CHECK(GIVEN(0x1578ul) == 0x03c00700ul && GIVEN(0x157cul) == 1ul);
    CHECK(GIVEN(0x1560ul) == 0x03c00780ul && GIVEN(0x1564ul) == 1ul);
    /* Constants: the vertex stage's group 0, the pixel stage's 4. */
    CHECK(GIVEN(0x2380ul) == 256ul);
    CHECK(SENT(0x2380ul) == 2ul && GIVEN(0x2410ul) == 1ul &&
          GIVEN(0x2490ul) == 1ul);
    /* Streams: 32 and 8 bytes a vertex, and each one's last byte. */
    CHECK(GIVEN(0x1c00ul) == 0x1020ul && GIVEN(0x1c08ul) == 0x03c00800ul &&
          GIVEN(0x1f04ul) == 0x03c00800ul + 6ul * 32ul - 1ul);
    CHECK(GIVEN(0x1c10ul) == 0x1008ul && GIVEN(0x1c18ul) == 0x03c00a00ul &&
          GIVEN(0x1f0cul) == 0x03c00a00ul + 6ul * 8ul - 1ul);
    /* The target and the Z buffer, blocks of 16 tiles. */
    CHECK(GIVEN(0x0804ul) == 0x10000000ul && GIVEN(0x0808ul) == 640ul &&
          GIVEN(0x0810ul) == 0xcful && GIVEN(0x0814ul) == 0x40ul);
    CHECK(GIVEN(0x0fe4ul) == 0x18000000ul && GIVEN(0x0fe8ul) == 0x16ul &&
          GIVEN(0x1538ul) == 1ul && GIVEN(0x130cul) == 4ul);
    CHECK(GIVEN(0x0d78ul) == 6ul && GIVEN(0x1618ul) == 4ul &&
          SENT(0x1614ul) == 1ul);

    /* One the chip's register file does not hold. */
    pixel.registers = 64ul;
    v9x_ga102_push_init(&push, room, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* ---- DirectX 9's. ---- */

static void parts9(struct v9x_ga102_d3d_parts *parts,
                   struct v9x_ga102_program *program)
{
    memset(parts, 0, sizeof *parts);
    parts->vertex_program = 0x00000080ul;
    parts->pixel_program = 0x00000400ul;
    parts->vertex_constants = 0x03c00500ul;
    parts->pixel_constants = 0x03c00600ul;
    parts->headers = 0x03c00880ul;
    parts->samplers = 0x03c00a80ul;
    parts->vertices = 0x03c00c80ul;
    parts->count = 6ul;
    parts->wide = V9X_GA102_D3D_WIDE9_VECTORS;
    parts->tables = 16ul;
    parts->constant_bytes = 148ul * 4ul;
    program->words = 100ul;
    program->registers = 63ul;
}

/* Everything a state can turn on, for the most words there are. */
static void full_state(struct v9x_ga102_d3d_state *state)
{
    base_state(state);
    state->blend = 1ul;
    state->blend_op = V9X_GA102_D3D_BLEND_OP_REVSUBTRACT;
    state->blend_src = V9X_GA102_D3D_BLEND_CONSTANT;
    state->blend_dst = V9X_GA102_D3D_BLEND_INV_CONSTANT;
    state->alpha_test = 1ul;
    state->alpha_func = 7ul;
    state->depth_offset = 1ul;
    state->target_srgb = 1ul;
    state->stencil.enable = 1ul;
    state->stencil.two_sided = 1ul;
    state->stencil.front.fail = 1ul;
    state->stencil.front.zfail = 8ul;
    state->stencil.front.pass = 3ul;
    state->stencil.front.func = 8ul;
    state->stencil.back = state->stencil.front;
}

/* A draw under a 2.0 shader: twelve vectors a vertex, sixteen textures by
 * number, and 592 bytes of constants, which the class takes as 768. */
static void test_draw9(void)
{
    static v9x_u32 room[V9X_GA102_D3D_DRAW_WORDS];
    struct v9x_ga102_d3d_state state;
    struct v9x_ga102_d3d_parts parts;
    struct v9x_ga102_program program;
    struct v9x_ga102_push push;
    v9x_u32 index;

    full_state(&state);
    parts9(&parts, &program);
    v9x_ga102_push_init(&push, room, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &program,
                                  &program) == V9X_STATUS_OK);
    CHECK(push.overflow == 0ul);
    printf("INFO gf108_d3d: the most words of a wide draw are %lu of %lu\n",
           (unsigned long)push.count,
           (unsigned long)V9X_GA102_D3D_DRAW_WORDS);
    read_push(&push);
    DUMP(&push);
    CHECK(SENT(0x2484ul) == 16ul &&
          GIVEN(0x2484ul) == ((15ul << 9) | (15ul << 1) | 1ul));
    CHECK(SENT(0x2480ul) == 16ul &&
          GIVEN(0x2480ul) == ((15ul << 12) | (15ul << 4) | 1ul));
    CHECK(GIVEN(0x1578ul) == 0x03c00880ul && GIVEN(0x157cul) == 15ul);
    CHECK(GIVEN(0x1560ul) == 0x03c00a80ul && GIVEN(0x1564ul) == 15ul);
    CHECK(GIVEN(0x2380ul) == 768ul);
    for (index = 0ul; index < 12ul; ++index) {
        CHECK(GIVEN(0x1160ul + index * 4ul) ==
              (0x38200000ul | ((index * 16ul) << 7)));
    }
    CHECK(GIVEN(0x1c00ul) == (0x1000ul | 192ul) &&
          GIVEN(0x1f04ul) == 0x03c00c80ul + 6ul * 192ul - 1ul);
    CHECK(SENT(0x1c10ul) == 1ul && GIVEN(0x1c10ul) == 0ul);
    CHECK(GIVEN(0x0810ul) == 0xd0ul && GIVEN(0x15b8ul) == 1ul);
    parts.tables = 17ul;
    v9x_ga102_push_init(&push, room, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &program,
                                  &program) == V9X_STATUS_INVALID_ARGUMENT);
}

/* One whose vertices the chip fetches, cut by six planes: every stream
 * there can be, indices, and what is put back after it. */
static void test_fetched9(void)
{
    static v9x_u32 room[V9X_GA102_D3D_VERTEX_DRAW_WORDS];
    struct v9x_ga102_d3d_state state;
    struct v9x_ga102_d3d_parts parts;
    struct v9x_ga102_d3d_fetch fetch;
    struct v9x_ga102_program program;
    struct v9x_ga102_push push;
    v9x_u32 n;

    full_state(&state);
    parts9(&parts, &program);
    memset(&fetch, 0, sizeof fetch);
    for (n = 0ul; n < V9X_GA102_D3D_FETCHES; ++n) {
        CHECK(v9x_ga102_d3d_attribute(n, n, 4ul, &fetch.attribute[n]));
        fetch.stream[n].address = 0x03c10000ul + n * 0x1000ul;
        fetch.stream[n].stride = 32ul;
        fetch.stream[n].bytes = 320ul;
    }
    fetch.streams = 0xfffful;
    fetch.constant_bytes = 260ul * 16ul;
    fetch.topology = V9X_GA102_D3D_TOPOLOGY_FAN;
    fetch.index_address = 0x03c30000ul;
    fetch.count = 10ul;
    fetch.rect.x1 = 640ul;
    fetch.rect.y1 = 480ul;
    fetch.z_max = 0x3f800000ul;
    fetch.z_clip = 1ul;
    fetch.cull = V9X_GA102_D3D_CULL_CCW;
    fetch.planes = 6ul;
    v9x_ga102_push_init(&push, room, V9X_GA102_D3D_VERTEX_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw_fetched(&push, &state, &parts, &fetch,
                                          &program, &program) ==
          V9X_STATUS_OK);
    CHECK(push.overflow == 0ul);
    printf("INFO gf108_d3d: the most words of a fetched draw are %lu of "
           "%lu\n", (unsigned long)push.count,
           (unsigned long)V9X_GA102_D3D_VERTEX_DRAW_WORDS);
    read_push(&push);
    DUMP(&push);
    /* The last byte of each stream and of the indices. */
    CHECK(GIVEN(0x1f04ul) == 0x03c10000ul + 319ul &&
          GIVEN(0x1f7cul) == 0x03c1f000ul + 319ul);
    CHECK(GIVEN(0x17ccul) == 0x03c30000ul &&
          GIVEN(0x17d4ul) == 0x03c30000ul + 19ul &&
          GIVEN(0x17d8ul) == 1ul && GIVEN(0x17e0ul) == 10ul);
    /* On for the draw, off after it. */
    CHECK(SENT(0x1510ul) == 2ul && GIVEN(0x1510ul) == 0ul &&
          GIVEN(0x1940ul) == 0ul);
    CHECK(SENT(0x1918ul) == 2ul && GIVEN(0x1918ul) == 0ul &&
          GIVEN(0x193cul) == 0x18ul);
    for (n = 1ul; n < V9X_GA102_D3D_FETCHES; ++n) {
        CHECK(GIVEN(0x1c00ul + n * 16ul) == 0ul);
    }
    for (n = 12ul; n < V9X_GA102_D3D_FETCHES; ++n) {
        CHECK(GIVEN(0x1160ul + n * 4ul) == V9X_GA102_D3D_ATTRIBUTE_NONE);
    }
    /* The rest of the types, for the check of their values. */
    CHECK(v9x_ga102_d3d_attribute(16ul, 0ul, 0ul, &fetch.attribute[0]));
    v9x_ga102_push_init(&push, room, V9X_GA102_D3D_VERTEX_DRAW_WORDS);
    fetch.z_clip = 0ul;
    fetch.index_address = 0ul;
    fetch.cull = V9X_GA102_D3D_CULL_CW;
    CHECK(v9x_ga102_d3d_push_draw_fetched(&push, &state, &parts, &fetch,
                                          &program, &program) ==
          V9X_STATUS_OK);
    DUMP(&push);
}

/* Float targets, by the numbers cl9097.h gives them, and a pixel count. */
static void test_floats_and_counts(void)
{
    static const v9x_u32 formats[6] = {
        0xf2ul, 0xdeul, 0xcaul, 0xe5ul, 0xcbul, 0xc0ul
    };
    static const v9x_u32 rgba[4] = { 0x3f800000ul, 0ul, 0ul, 0ul };
    static v9x_u32 room[128];
    struct v9x_ga102_d3d_state state;
    struct v9x_ga102_push push;
    v9x_u32 index;

    base_state(&state);
    for (index = 0ul; index < 6ul; ++index) {
        state.target.pitch =
            640ul * v9x_ga102_d3d_texel_bytes(V9X_GA102_D3D_TEX_R16F +
                                              index);
        v9x_ga102_push_init(&push, room, 128ul);
        CHECK(v9x_ga102_d3d_push_clear_colour(
                  &push, &state.target, V9X_GA102_D3D_TEX_R16F + index,
                  &state.scissor, rgba) == V9X_STATUS_OK);
        read_push(&push);
        DUMP(&push);
        CHECK(GIVEN(0x0810ul) == formats[index] && GIVEN(0x0808ul) == 640ul);
    }
    v9x_ga102_push_init(&push, room, 128ul);
    v9x_ga102_push_pixel_count(&push, 1ul);
    v9x_ga102_push_pixel_report(&push, 0x03f60010ul, 7ul);
    v9x_ga102_push_pixel_count(&push, 0ul);
    read_push(&push);
    DUMP(&push);
    CHECK(SENT(0x1514ul) == 2ul && GIVEN(0x1514ul) == 0ul);
    /* REPORT_ONLY, the whole pipeline, ZPASS_PIXEL_CNT, four words. */
    CHECK(GIVEN(0x1b04ul) == 0x03f60010ul && GIVEN(0x1b08ul) == 7ul &&
          GIVEN(0x1b0cul) == (2ul | (15ul << 12) | (2ul << 23)));
}

/* The 2D class reads a base on 64 bytes, and stops with an error on 32. */
static void test_copy(void)
{
    static v9x_u32 room[256];
    struct v9x_ga102_d3d_surface linear;
    struct v9x_ga102_d3d_surface tiled;
    struct v9x_ga102_push push;

    memset(&linear, 0, sizeof linear);
    linear.address = 0x00100040ul;
    linear.pitch = 1280ul;
    linear.width = 640ul;
    linear.height = 480ul;
    tiled = linear;
    tiled.address = 0x10000000ul;
    tiled.tiled = 1ul;
    tiled.block = 4ul;
    v9x_ga102_push_init(&push, room, 256ul);
    CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &tiled, 2ul, 2ul, 640ul,
                                  480ul) == V9X_STATUS_OK);
    linear.address += 32ul;
    v9x_ga102_push_init(&push, room, 256ul);
    CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &tiled, 2ul, 2ul, 640ul,
                                  480ul) == V9X_STATUS_INVALID_ARGUMENT);
}

unsigned int v9x_run_gf108_d3d_tests(void)
{
    failures = 0u;
    test_encoder();
    test_select();
    test_programs();
    test_tables();
    test_setup();
    test_draw();
    test_draw9();
    test_fetched9();
    test_floats_and_counts();
    test_copy();
    return failures;
}
