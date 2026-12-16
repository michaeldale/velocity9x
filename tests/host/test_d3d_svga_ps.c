/*
 * PS 1.0/1.1 as ps_2_0 tokens for SVGA3D (src\display32\d3d\
 * d3d_svga_ps.c). Each program's tokens are read back by this tree's own
 * ps_2_0 parser, held to the limits ps_2_0 puts on an instruction, and run
 * by its ps_2_0 interpreter (d3d_shader9_ref.c) beside the 1.1 program in
 * the 1.1 interpreter (d3d_ps11_ref.c): the same r0, the same pixels
 * killed.
 *
 * The hand-written cases are test_nv50_ps11.c's, which the other
 * translators answer to as well; the random ones cover the combinations of
 * sources, modifiers and co-issue that those do not.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "velocity9x/ps11.h"
#include "velocity9x/shader9.h"
#include "../../src/display32/d3d/d3d_svga_ps.h"
#include "svga_ps_check.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

/* Token builders, as test_d3d_ps11.c. */
#define VER(major, minor) (0xffff0000ul | ((major) << 8) | (minor))
#define END               0x0000fffful
#define COISSUE           0x40000000ul
#define DST(file, reg, mask, mod, shift) \
    (0x80000000ul | ((v9x_u32)(file) << 28) | ((v9x_u32)(shift) << 24) | \
     ((v9x_u32)(mod) << 20) | ((v9x_u32)(mask) << 16) | (v9x_u32)(reg))
#define SRC(file, reg, swizzle, mod) \
    (0x80000000ul | ((v9x_u32)(file) << 28) | ((v9x_u32)(mod) << 24) | \
     ((v9x_u32)(swizzle) << 16) | (v9x_u32)(reg))
#define R V9X_PS11_FILE_TEMP
#define V V9X_PS11_FILE_INPUT
#define C V9X_PS11_FILE_CONST
#define T V9X_PS11_FILE_TEXTURE
#define XYZW 0xe4u
#define AAAA 0xffu
#define ALL  0xfu
#define RGB  0x7u
#define A    0x8u

#define OP_MOV          1ul
#define OP_ADD          2ul
#define OP_SUB          3ul
#define OP_MAD          4ul
#define OP_MUL          5ul
#define OP_DP3          8ul
#define OP_LRP          18ul
#define OP_CND          80ul
#define OP_DEF          81ul
#define OP_TEXCOORD     64ul
#define OP_TEXKILL      65ul
#define OP_TEX          66ul
#define OP_TEXBEM       67ul
#define OP_TEXBEML      68ul
#define OP_TEXM3X3PAD   73ul
#define OP_TEXM3X3TEX   74ul
#define OP_TEXM3X3SPEC  76ul
#define OP_TEXM3X3VSPEC 77ul

#define INSTRUCTIONS 1200u
#define PIXELS       8ul
#define RANDOM_RUNS  4000ul
/* A reflection divides by N.N, so its error grows with the coordinates. */
#define TOLERANCE    1.0e-3

static v9x_u32 words[128];
static v9x_u32 used;
#define TOKENS 16384u
static v9x_u32 tokens[TOKENS];
static V9X_SM_INST instructions[INSTRUCTIONS];
static v9x_u32 checked;
static v9x_u32 largest;
static v9x_u32 opaque;
static v9x_u32 fog_on;
#define FOG_COLOR 0x004080fful

static void put(v9x_u32 word)
{
    words[used++] = word;
}

static float as_float(v9x_u32 bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

/* The shared texture: test_nv50_ps11.c's, an opaque stage's alpha left as
 * something other than one. */
static void texel(v9x_u32 stage, v9x_u32 count, const float *coords,
                  float rgba[4])
{
    float s = 0.0f;
    v9x_u32 k;

    for (k = 0ul; k < count; ++k) {
        s += coords[k] * (0.31f + 0.17f * (float)k);
    }
    for (k = 0ul; k < 4ul; ++k) {
        rgba[k] = 0.5f + 0.45f * (float)sin((double)(s + 0.7f * (float)k +
                                                     0.3f * (float)stage));
    }
}

static void texel_1(void *user, v9x_u32 stage, v9x_u32 count,
                    const float *coords, float rgba[4])
{
    (void)user;
    texel(stage, count, coords, rgba);
    if ((opaque & (1ul << stage)) != 0ul) {
        rgba[3] = 1.0f;
    }
}

static void texel_2(void *user, const V9X_SM_TEXREQ *req, float rgba[4])
{
    float coords[3];
    float largest_of = 0.0f;
    v9x_u32 k;

    (void)user;
    for (k = 0ul; k < 3ul; ++k) {
        coords[k] = req->coord[k];
        if ((float)fabs((double)coords[k]) > largest_of) {
            largest_of = (float)fabs((double)coords[k]);
        }
    }
    if (req->type == 3ul) {
        for (k = 0ul; k < 3ul; ++k) {
            coords[k] /= largest_of;
        }
    }
    texel(req->sampler, req->type == 3ul ? 3ul : 2ul, coords, rgba);
}

/* What ps_2_0 allows one instruction (d3d_svga_ps.c's comment). */
static int within_limits(const V9X_SM_PROGRAM *program)
{
    v9x_u32 at;
    v9x_u32 s;
    v9x_u32 b;

    for (at = 0ul; at < program->count; ++at) {
        const V9X_SM_INST *inst = &program->inst[at];
        v9x_u32 seen[V9X_SM_FILES];

        memset(seen, 0, sizeof(seen));
        if (inst->op == V9X_SM_OP_DCL) {
            continue;
        }
        if ((inst->flags & V9X_SM_INST_HAS_DST) != 0u &&
            (inst->dst.shift != 0u ||
             (inst->dst.file == V9X_SM_FILE_TEMP && inst->dst.index > 11u))) {
            return 0;
        }
        for (s = 0ul; s < inst->sources; ++s) {
            const V9X_SM_REG *src = &inst->src[s];
            int repeat = 0;

            if (src->mod > V9X_SM_SRC_NEG ||
                (src->swizzle != 0xe4u && src->swizzle != 0x00u &&
                 src->swizzle != 0x55u && src->swizzle != 0xaau &&
                 src->swizzle != 0xffu)) {
                return 0;
            }
            for (b = 0ul; b < s; ++b) {
                if (inst->src[b].file == src->file &&
                    inst->src[b].index == src->index) {
                    repeat = 1;
                }
            }
            if (!repeat) {
                ++seen[src->file];
            }
        }
        if (seen[V9X_SM_FILE_INPUT] > 1ul || seen[V9X_SM_FILE_CONST] > 2ul ||
            seen[V9X_SM_FILE_TEXTURE] > 1ul) {
            return 0;
        }
        if (inst->op == V9X_SM_OP_LRP &&
            ((inst->src[0].file == inst->dst.file &&
              inst->src[0].index == inst->dst.index) ||
             (inst->src[2].file == inst->dst.file &&
              inst->src[2].index == inst->dst.index))) {
            return 0;
        }
    }
    return 1;
}

static float attribute(v9x_u32 p, v9x_u32 a, v9x_u32 c)
{
    float b1 = 0.05f + 0.11f * (float)p;
    float b2 = 0.9f - 0.1f * (float)p;
    float pp = 0.6f - 0.13f * (float)a + 0.07f * (float)c;
    float q = -0.4f + 0.11f * (float)c - 0.05f * (float)a;
    float r = 0.15f + 0.09f * (float)((a * 3ul + c) % 7ul) - 0.2f;

    return pp * b1 + q * b2 + r;
}

static float unit(float value)
{
    return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

/* 1 when the tokens drew every pixel as the program does. */
static int run_program(const char *name, const V9X_PS11_PROGRAM *program,
                       const V9X_PS11_ENV *env, v9x_u32 *killed_out)
{
    static V9X_SM_QUAD quad;
    static V9X_SM_RESULT result;
    static float registers[V9X_D3D_SVGA_PS_CONSTANTS_1X][4];
    static V9X_SM_INST as_sm[V9X_D3D_SVGA_PS11_ROOM];
    V9X_SM_PROGRAM source;
    V9X_D3D_SVGA_PS_INFO info;
    V9X_D3D_SVGA_PS_DESC desc;
    V9X_SM_PROGRAM parsed;
    V9X_SM_CONSTANTS constants;
    v9x_u32 values[V9X_D3D_SVGA_PS_CONSTANTS_1X * 4u];
    v9x_u32 count;
    v9x_u32 where;
    v9x_u32 status;
    v9x_u32 p;
    v9x_u32 a;
    v9x_u32 c;

    *killed_out = 0ul;
    desc.cube = env->cube;
    desc.projected = env->projected;
    desc.unbound = env->unbound;
    desc.opaque = opaque;
    desc.fog = fog_on;
    v9x_d3d_svga_ps11_program(program, as_sm, &source);
    count = v9x_d3d_svga_ps_build(tokens, TOKENS, &source, &desc, &info);
    if (count == 0ul) {
        printf("FAIL %s: does not build\n", name);
        return 0;
    }
    ++checked;
    if (count > largest) {
        largest = count;
    }
    memset(&parsed, 0, sizeof(parsed));
    parsed.inst = instructions;
    parsed.room = INSTRUCTIONS;
    status = v9x_sm_parse(tokens, count, &parsed, &where);
    if (status != V9X_SM_OK) {
        printf("FAIL %s: its tokens stop the parser at %lu of %lu (%lu)\n",
               name, (unsigned long)where, (unsigned long)count,
               (unsigned long)status);
        return 0;
    }
    if (!within_limits(&parsed)) {
        printf("FAIL %s: an instruction past ps_2_0's limits\n", name);
        return 0;
    }

    v9x_d3d_svga_ps11_constants(program, env, FOG_COLOR, values);
    memcpy(registers, values, sizeof(registers));
    memset(&constants, 0, sizeof(constants));
    constants.c = (const float (*)[4])registers;
    constants.c_count = V9X_D3D_SVGA_PS_CONSTANTS_1X;

    for (p = 0ul; p < PIXELS; ++p) {
        V9X_PS11_PIXEL pixel;
        float out[4];
        int kept;

        memset(&quad, 0, sizeof(quad));
        for (c = 0ul; c < 4ul; ++c) {
            for (a = 0ul; a < 2ul; ++a) {
                pixel.v[a][c] = unit(attribute(p, a, c));
                for (where = 0ul; where < V9X_SM_LANES; ++where) {
                    quad.v[where][a][c] = pixel.v[a][c];
                }
            }
            for (a = 0ul; a < 4ul; ++a) {
                pixel.tc[a][c] = attribute(p, a + 2ul, c);
                for (where = 0ul; where < V9X_SM_LANES; ++where) {
                    quad.t[where][a][c] = pixel.tc[a][c];
                }
            }
        }
        kept = v9x_ps11_run(program, env, &pixel, texel_1, 0, out);
        if (!kept) {
            ++*killed_out;
        }
        if (fog_on != 0ul) {
            for (c = 0ul; c < 3ul; ++c) {
                float fog = (float)((FOG_COLOR >> (16u - 8u * (unsigned)c)) &
                                    0xfful) / 255.0f;

                out[c] = (unit(out[c]) - fog) * pixel.v[1][3] + fog;
            }
            out[3] = unit(out[3]);
        }
        status = v9x_sm_run(&parsed, &constants, &quad, texel_2, 0, &result);
        if (status != V9X_SM_OK) {
            printf("FAIL %s: the ps_2_0 interpreter stopped (%lu)\n", name,
                   (unsigned long)status);
            return 0;
        }
        if (kept != ((result.killed & 1ul) == 0ul)) {
            printf("FAIL %s: pixel %lu kill differs\n", name,
                   (unsigned long)p);
            return 0;
        }
        for (c = 0ul; kept && c < 4ul; ++c) {
            if (!(fabs((double)(result.oc[0][0][c] - out[c])) <=
                  TOLERANCE)) {
                printf("FAIL %s: pixel %lu channel %lu: tokens %f, "
                       "interpreter %f\n", name, (unsigned long)p,
                       (unsigned long)c, (double)result.oc[0][0][c],
                       (double)out[c]);
                return 0;
            }
        }
    }
    return 1;
}

static void check_case(const char *name, const V9X_PS11_ENV *env,
                       v9x_u32 expect_killed_some)
{
    V9X_PS11_PROGRAM program;
    v9x_u32 where;
    v9x_u32 killed;

    if (v9x_ps11_parse(words, used, &program, &where) != V9X_PS11_OK) {
        printf("FAIL %s: does not parse at %lu\n", name,
               (unsigned long)where);
        ++failures;
        return;
    }
    if (!run_program(name, &program, env, &killed)) {
        ++failures;
        return;
    }
    if (expect_killed_some && (killed == 0ul || killed == PIXELS)) {
        printf("FAIL %s: the inputs killed %lu of %lu\n", name,
               (unsigned long)killed, (unsigned long)PIXELS);
        ++failures;
    }
}

static void zero_env(V9X_PS11_ENV *env)
{
    memset(env, 0, sizeof(*env));
}

static void cases(void)
{
    V9X_PS11_ENV env;
    v9x_u32 k;

    /* tex t0; mov r0, t0 */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 0ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    check_case("tex", &env, 0ul);
    opaque = 1ul;
    check_case("tex opaque", &env, 0ul);
    opaque = 0ul;
    env.cube = 1ul;
    check_case("tex cube", &env, 0ul);
    env.cube = 0ul;
    env.projected = 1ul;
    check_case("tex projected", &env, 0ul);
    env.projected = 0ul;
    env.unbound = 1ul;
    check_case("tex unbound", &env, 0ul);

    /* tex t0; texkill t1; mov r0, t0, plain and fogged */
    zero_env(&env);
    used = 0ul;
    put(VER(1ul, 0ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXKILL); put(DST(T, 1, ALL, 0, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(END);
    check_case("texkill", &env, 1ul);
    fog_on = 1ul;
    check_case("texkill fog", &env, 1ul);
    fog_on = 0ul;

    /* tex t0; texm3x3pad t1, t0; texm3x3pad t2, t0; texm3x3vspec t3, t0;
     * mov r0.rgb, t3; mov r0.a, v0.a */
    zero_env(&env);
    env.cube = 0x8ul;
    used = 0ul;
    put(VER(1ul, 0ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 2, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXM3X3VSPEC); put(DST(T, 3, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_MOV); put(DST(R, 0, RGB, 0, 0)); put(SRC(T, 3, XYZW, 0));
    put(OP_MOV); put(DST(R, 0, A, 0, 0)); put(SRC(V, 0, AAAA, 0));
    put(END);
    check_case("texm3x3vspec", &env, 0ul);

    /* tex t0; texbem t1, t0; tex t2; tex t3; mul r0.rgb, t1, c0;
     * + mul r0.a, t2, t3 */
    zero_env(&env);
    env.c[0][0] = 0.9f; env.c[0][1] = 0.6f; env.c[0][2] = 0.3f;
    env.c[0][3] = 1.0f;
    env.bump[1][0] = 0.25f; env.bump[1][1] = -0.1f;
    env.bump[1][2] = 0.05f; env.bump[1][3] = 0.3f;
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXBEM); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEX); put(DST(T, 2, ALL, 0, 0));
    put(OP_TEX); put(DST(T, 3, ALL, 0, 0));
    put(OP_MUL); put(DST(R, 0, RGB, 0, 0)); put(SRC(T, 1, XYZW, 0));
    put(SRC(C, 0, XYZW, 0));
    put(OP_MUL | COISSUE); put(DST(R, 0, A, 0, 0)); put(SRC(T, 2, XYZW, 0));
    put(SRC(T, 3, XYZW, 0));
    put(END);
    check_case("texbem co-issued", &env, 0ul);

    /* tex t0; texbeml t1, t0_bx2 on a projected stage; mov r0, t1 */
    env.projected = 0x2ul;
    env.luminance[1][0] = 0.7f;
    env.luminance[1][1] = 0.2f;
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXBEML); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 4));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 1, XYZW, 0));
    put(END);
    check_case("texbeml projected", &env, 0ul);

    /* texcoord t0; texm3x3pad t1, t0_bx2; texm3x3pad t2, t0_bx2;
     * texm3x3spec t3, t0_bx2, c4; mov r0, t3 */
    zero_env(&env);
    env.cube = 0x8ul;
    env.c[4][0] = 0.2f; env.c[4][1] = -0.6f; env.c[4][2] = 0.75f;
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEXCOORD); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 4));
    put(OP_TEXM3X3PAD); put(DST(T, 2, ALL, 0, 0)); put(SRC(T, 0, XYZW, 4));
    put(OP_TEXM3X3SPEC); put(DST(T, 3, ALL, 0, 0)); put(SRC(T, 0, XYZW, 4));
    put(SRC(C, 4, XYZW, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 3, XYZW, 0));
    put(END);
    check_case("texm3x3spec", &env, 0ul);

    /* Every arithmetic instruction and modifier, a def among them. */
    zero_env(&env);
    for (k = 0ul; k < 8ul; ++k) {
        env.c[k][0] = 0.1f * (float)k - 0.3f;
        env.c[k][1] = 1.5f - 0.2f * (float)k;    /* some clamp at 1 */
        env.c[k][2] = -1.25f + 0.25f * (float)k; /* some clamp at -1 */
        env.c[k][3] = 0.45f;
    }
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_DEF); put(DST(C, 1, ALL, 0, 0));
    put(0x3f400000ul); put(0xbf000000ul); put(0x3e800000ul);
    put(0x3fc00000ul);                       /* 0.75 -0.5 0.25 1.5 */
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(V, 0, XYZW, 0));
    put(OP_MAD); put(DST(R, 1, ALL, 1, 1)); put(SRC(C, 1, XYZW, 4));
    put(SRC(V, 1, XYZW, 6)); put(SRC(R, 0, AAAA, 1));
    put(OP_DP3); put(DST(R, 0, RGB, 0, 15)); put(SRC(R, 1, XYZW, 2));
    put(SRC(C, 2, XYZW, 3));
    put(OP_LRP | COISSUE); put(DST(R, 0, A, 0, 0)); put(SRC(V, 0, XYZW, 0));
    put(SRC(R, 1, XYZW, 0)); put(SRC(C, 2, XYZW, 0));
    put(OP_CND); put(DST(R, 1, ALL, 0, 0)); put(SRC(R, 0, AAAA, 0));
    put(SRC(R, 0, XYZW, 0)); put(SRC(V, 1, XYZW, 5));
    put(OP_ADD); put(DST(R, 0, ALL, 0, 0)); put(SRC(R, 1, XYZW, 0));
    put(SRC(C, 3, XYZW, 1));
    put(OP_SUB); put(DST(R, 0, RGB, 0, 0)); put(SRC(R, 0, XYZW, 0));
    put(SRC(C, 1, XYZW, 0));
    put(OP_MUL); put(DST(R, 0, ALL, 0, 2)); put(SRC(R, 0, XYZW, 0));
    put(SRC(V, 0, XYZW, 0));
    put(END);
    check_case("arithmetic", &env, 0ul);

    /* A shader that never writes r0 outputs its zero. */
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_MOV); put(DST(R, 1, ALL, 0, 0)); put(SRC(V, 0, XYZW, 0));
    put(END);
    check_case("r0 never written", &env, 0ul);
}

static v9x_u32 seed;

static v9x_u32 pick(v9x_u32 below)
{
    seed = (seed * 1103515245ul + 12345ul) & 0xfffffffful;
    return (seed >> 16) % below;
}

static v9x_u32 random_source(void)
{
    static const v9x_u32 registers[4] = { 2ul, 2ul, 8ul, 4ul };
    v9x_u32 file = pick(4ul);

    return SRC(file, pick(registers[file]), pick(3ul) == 0ul ? AAAA : XYZW,
               pick(2ul) == 0ul ? 0ul : pick(7ul));
}

static void random_arithmetic(v9x_u32 mask, v9x_u32 coissue)
{
    static const v9x_u32 ops[8] = {
        OP_MOV, OP_ADD, OP_SUB, OP_MUL, OP_MAD, OP_LRP, OP_DP3, OP_CND
    };
    static const v9x_u32 counts[8] = { 1ul, 2ul, 2ul, 2ul, 3ul, 3ul, 2ul,
                                       3ul };
    static const v9x_u32 shifts[4] = { 0ul, 1ul, 2ul, 15ul };
    v9x_u32 which = pick(8ul);
    v9x_u32 at;

    if (mask == A && ops[which] == OP_DP3) {
        which = 0ul;
    }
    put(ops[which] | coissue);
    put(DST(pick(4ul) == 0ul ? T : R, pick(2ul), mask, pick(2ul),
            shifts[pick(4ul)]));
    for (at = 0ul; at < counts[which]; ++at) {
        put(ops[which] == OP_CND && at == 0ul ? SRC(R, 0, AAAA, 0)
                                              : random_source());
    }
}

/* Programs of whatever mixture the 1.1 parser accepts. */
static void random_cases(void)
{
    static const v9x_u32 loads[4] = { OP_TEX, OP_TEXCOORD, OP_TEXBEM,
                                      OP_TEXBEML };
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    char name[32];
    v9x_u32 run;
    v9x_u32 ran = 0ul;
    v9x_u32 where;
    v9x_u32 at;
    v9x_u32 c;
    v9x_u32 killed;

    seed = 20261216ul;
    for (run = 0ul; run < RANDOM_RUNS; ++run) {
        v9x_u32 cube_of;

        zero_env(&env);
        for (at = 0ul; at < 8ul; ++at) {
            for (c = 0ul; c < 4ul; ++c) {
                env.c[at][c] = (float)pick(301ul) / 100.0f - 1.5f;
            }
        }
        for (at = 0ul; at < 4ul; ++at) {
            for (c = 0ul; c < 4ul; ++c) {
                env.bump[at][c] = (float)pick(201ul) / 100.0f - 1.0f;
            }
            env.luminance[at][0] = (float)pick(200ul) / 100.0f;
            env.luminance[at][1] = (float)pick(100ul) / 100.0f;
        }
        cube_of = pick(16ul);
        env.unbound = pick(4ul) == 0ul ? pick(16ul) : 0ul;
        opaque = pick(16ul);
        fog_on = pick(4ul) == 0ul ? 1ul : 0ul;

        used = 0ul;
        put(VER(1ul, 1ul));
        for (at = 0ul; at < 4ul; ++at) {
            v9x_u32 load = loads[pick(at == 0ul ? 2ul : 4ul)];

            put(load);
            put(DST(T, at, ALL, 0, 0));
            if (load == OP_TEXBEM || load == OP_TEXBEML) {
                put(SRC(T, pick(at), XYZW, pick(2ul) * 4ul));
                cube_of &= ~(1ul << at);
            }
        }
        env.cube = cube_of;
        /* Projection is the 2D stages', and needs a w away from zero:
         * attribute() gives stage 0 and 1 one. */
        env.projected = pick(4ul) & ~cube_of;
        for (at = 0ul; at < 8ul; ++at) {
            if (pick(2ul) == 0ul) {
                random_arithmetic(RGB, 0ul);
                random_arithmetic(A, COISSUE);
            } else {
                random_arithmetic(pick(4ul) == 0ul ? RGB : ALL, 0ul);
            }
        }
        put(END);
        if (v9x_ps11_parse(words, used, &program, &where) != V9X_PS11_OK) {
            continue;
        }
        ++ran;
        sprintf(name, "random %lu", (unsigned long)run);
        if (!run_program(name, &program, &env, &killed)) {
            ++failures;
            break;
        }
    }
    CHECK(failures != 0u || ran > RANDOM_RUNS / 4ul);
    opaque = 0ul;
    fog_on = 0ul;
}

static void refusals(void)
{
    V9X_PS11_PROGRAM program;
    static V9X_SM_INST as_sm[V9X_D3D_SVGA_PS11_ROOM];
    V9X_SM_PROGRAM source;
    V9X_D3D_SVGA_PS_INFO info;
    V9X_D3D_SVGA_PS_DESC desc;
    v9x_u32 where;

    memset(&desc, 0, sizeof(desc));
    used = 0ul;
    put(VER(1ul, 1ul));
    put(OP_TEX); put(DST(T, 0, ALL, 0, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 1, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXM3X3PAD); put(DST(T, 2, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_TEXM3X3TEX); put(DST(T, 3, ALL, 0, 0)); put(SRC(T, 0, XYZW, 0));
    put(OP_MOV); put(DST(R, 0, ALL, 0, 0)); put(SRC(T, 3, XYZW, 0));
    put(END);
    CHECK(v9x_ps11_parse(words, used, &program, &where) == V9X_PS11_OK);
    v9x_d3d_svga_ps11_program(&program, as_sm, &source);
    /* Three coordinates into a 2D texture. */
    CHECK(v9x_d3d_svga_ps_build(tokens, TOKENS, &source, &desc, &info) ==
          0ul);
    desc.cube = 8ul;
    CHECK(v9x_d3d_svga_ps_build(tokens, TOKENS, &source, &desc, &info) !=
          0ul);
    CHECK(tokens[0] == 0xffff0200ul && info.words != 0ul);
    CHECK(info.coords == 15ul && info.colors == 0ul && info.fog_input == 0ul);
    CHECK(v9x_d3d_svga_ps_build(tokens, 16ul, &source, &desc, &info) == 0ul);
}

/* ---- Any version --------------------------------------------------- */

static v9x_u32 any_checked;
static v9x_u32 any_refused;
static v9x_u32 any_unbound;
static v9x_u32 any_opaque;

/* The texture of every version's lookups: the coordinates its type reads,
 * and what its level of detail was asked to be. */
static void any_texel(const V9X_SM_TEXREQ *req, float rgba[4])
{
    float coords[3];
    float most = 0.0f;
    v9x_u32 k;

    for (k = 0ul; k < 3ul; ++k) {
        coords[k] = req->coord[k];
        if ((float)fabs((double)coords[k]) > most) {
            most = (float)fabs((double)coords[k]);
        }
    }
    if (req->type == 3ul && most > 0.0f) {
        for (k = 0ul; k < 3ul; ++k) {
            coords[k] /= most;
        }
    }
    if (req->lod == V9X_SM_LOD_GRADIENTS) {
        coords[0] += 0.3f * req->ddx[0] + 0.5f * req->ddx[1] +
                     0.7f * req->ddy[0] + 1.1f * req->ddy[1];
    } else if (req->lod != V9X_SM_LOD_IMPLICIT) {
        coords[0] += 0.23f * req->value + 0.11f * (float)req->lod;
    }
    texel(req->sampler, req->type == 2ul ? 2ul : 3ul, coords, rgba);
}

/* As the program means it. */
static void any_source(void *user, const V9X_SM_TEXREQ *req, float rgba[4])
{
    v9x_u32 bit = 1ul << req->sampler;

    (void)user;
    if ((any_unbound & bit) != 0ul) {
        rgba[0] = 0.0f;
        rgba[1] = 0.0f;
        rgba[2] = 0.0f;
        rgba[3] = 1.0f;
        return;
    }
    any_texel(req, rgba);
    if ((any_opaque & bit) != 0ul) {
        rgba[3] = 1.0f;
    }
}

/* As the host would answer the tokens. */
static void any_host(void *user, const V9X_SM_TEXREQ *req, float rgba[4])
{
    (void)user;
    any_texel(req, rgba);
}

#define ANY_FOG(p) (0.2f + 0.08f * (float)(p))

/* The inputs of one quad as program declares them: 2.x's v and t by
 * number, 3.0's v by semantic. fog_input as V9X_D3D_SVGA_PS_INFO's. */
static void any_inputs(const V9X_SM_PROGRAM *program, v9x_u32 q,
                       v9x_u32 fog_input, V9X_SM_QUAD *quad)
{
    float value[10][4];     /* COLOR 0 and 1, TEXCOORD 0 to 7 */
    v9x_u32 lane;
    v9x_u32 a;
    v9x_u32 c;
    v9x_u32 i;

    memset(quad, 0, sizeof(*quad));
    quad->face = q == 0ul ? 1.0f : -1.0f;
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        v9x_u32 p = q * V9X_SM_LANES + lane;

        for (a = 0ul; a < 10ul; ++a) {
            for (c = 0ul; c < 4ul; ++c) {
                value[a][c] = attribute(p, a, c);
            }
        }
        if (fog_input == 1ul) {
            value[1][3] = ANY_FOG(p);
        } else if (fog_input >= 2ul) {
            value[fog_input][0] = ANY_FOG(p);
        }
        quad->pos[lane][0] = (float)(10ul + (lane & 1ul));
        quad->pos[lane][1] = (float)(20ul + (lane >> 1));
        for (a = 0ul; a < 8ul; ++a) {
            memcpy(quad->t[lane][a], value[2ul + a], sizeof(value[0]));
        }
        memcpy(quad->v[lane][0], value[0], 2u * sizeof(value[0]));
        for (i = 0ul; program->major == 3ul && i < program->count; ++i) {
            const V9X_SM_INST *d = &program->inst[i];

            if (d->op == V9X_SM_OP_DCL && d->dst.file == V9X_SM_FILE_INPUT) {
                memcpy(quad->v[lane][d->dst.index],
                       value[(d->imm[0] == 10ul ? 0ul : 2ul) + d->imm[1]],
                       sizeof(value[0]));
            }
        }
    }
}

static int any_close(float got, float want, float tolerance)
{
    double scale = fabs((double)want) > 1.0 ? fabs((double)want) : 1.0;

    return got == want || (got != got && want != want) ||
           fabs((double)got - (double)want) <= (double)tolerance * scale;
}

unsigned int v9x_check_svga_ps(const char *name, const V9X_SM_PROGRAM *program,
                               const V9X_SM_CONSTANTS *constants_in,
                               v9x_u32 fog, v9x_u32 unbound, float tolerance)
{
    static const V9X_SM_STAGES no_stages;
    static V9X_SM_QUAD quad;
    static V9X_SM_RESULT want;
    static V9X_SM_RESULT got;
    static float registers[V9X_D3D_SVGA_PS_CONSTANTS][4];
    static v9x_u32 values[V9X_D3D_SVGA_PS_CONSTANTS * 4u];
    const V9X_SM_STAGES *stages =
        constants_in->stages != 0 ? constants_in->stages : &no_stages;
    V9X_D3D_SVGA_PS_DESC desc;
    V9X_D3D_SVGA_PS_INFO info;
    V9X_SM_PROGRAM parsed;
    V9X_SM_CONSTANTS constants;
    v9x_u32 count;
    v9x_u32 where;
    v9x_u32 q;
    v9x_u32 lane;
    v9x_u32 c;

    desc.cube = stages->cube;
    desc.projected = stages->projected;
    desc.unbound = unbound;
    desc.opaque = 0x5a5aul;
    desc.fog = fog != 0ul ? V9X_D3D_SVGA_PS_FOG_OWN : V9X_D3D_SVGA_PS_FOG_NONE;
    count = v9x_d3d_svga_ps_build(tokens, TOKENS, program, &desc, &info);
    if (count == 0ul) {
        desc.opaque = 0ul;
        count = v9x_d3d_svga_ps_build(tokens, TOKENS, program, &desc, &info);
    }
    if (count == 0ul && (fog != 0ul || unbound != 0ul)) {
        ++any_refused;      /* no register to spare: as documented */
        return 0u;
    }
    memset(&parsed, 0, sizeof(parsed));
    parsed.inst = instructions;
    parsed.room = INSTRUCTIONS;
    if (count == 0ul ||
        v9x_sm_parse(tokens, count, &parsed, &where) != V9X_SM_OK) {
        printf("FAIL svga %s: %s\n", name,
               count == 0ul ? "does not build" : "its tokens do not parse");
        return 1u;
    }
    if (program->major == 1ul && !within_limits(&parsed)) {
        printf("FAIL svga %s: an instruction past ps_2_0's limits\n", name);
        return 1u;
    }
    ++any_checked;

    memset(&constants, 0, sizeof(constants));
    memset(values, 0xcc, sizeof(values));   /* not uploaded, not read */
    if (program->major == 1ul) {
        v9x_d3d_svga_ps1x_constants(program, constants_in->c, stages->bump,
                                    stages->luminance,
                                    constants_in->ps1x_max, FOG_COLOR,
                                    values);
    } else {
        v9x_d3d_svga_ps9_constants(&info, constants_in->c, constants_in->i,
                                   FOG_COLOR, values);
        memcpy(constants.i, constants_in->i, sizeof(constants.i));
        memcpy(constants.b, constants_in->b, sizeof(constants.b));
    }
    memcpy(registers, values, sizeof(registers));
    constants.c = (const float (*)[4])registers;
    constants.c_count = V9X_D3D_SVGA_PS_CONSTANTS;
    any_unbound = unbound;
    any_opaque = desc.opaque;

    for (q = 0ul; q < 2ul; ++q) {
        any_inputs(program, q, 0ul, &quad);
        if (v9x_sm_run(program, constants_in, &quad, any_source, 0, &want) !=
            V9X_SM_OK) {
            printf("FAIL svga %s: the interpreter does not run it\n", name);
            return 1u;
        }
        any_inputs(&parsed, q, info.fog_input, &quad);
        if (v9x_sm_run(&parsed, &constants, &quad, any_host, 0, &got) !=
            V9X_SM_OK) {
            printf("FAIL svga %s: the interpreter does not run the tokens\n",
                   name);
            return 1u;
        }
        if (got.killed != want.killed ||
            got.depth_written != want.depth_written) {
            printf("FAIL svga %s: kills or depth differ\n", name);
            return 1u;
        }
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            v9x_u32 bit = 1ul << lane;

            if ((want.killed & bit) != 0ul) {
                continue;
            }
            if ((want.depth_written & bit) != 0ul &&
                !any_close(got.depth[lane], want.depth[lane], tolerance)) {
                printf("FAIL svga %s: lane %lu depth\n", name,
                       (unsigned long)lane);
                return 1u;
            }
            for (c = 0ul; c < 4ul; ++c) {
                float colour = want.oc[lane][0][c];

                if (fog != 0ul) {
                    float f = ANY_FOG(q * V9X_SM_LANES + lane);
                    float to = (float)((FOG_COLOR >>
                                        (16u - 8u * (unsigned)(c % 3ul))) &
                                       0xfful) / 255.0f;

                    colour = unit(colour);
                    if (c < 3ul) {
                        colour = (colour - to) * f + to;
                    }
                }
                if (!any_close(got.oc[lane][0][c], colour, tolerance)) {
                    printf("FAIL svga %s: quad %lu lane %lu channel %lu: "
                           "tokens %g, interpreter %g\n", name,
                           (unsigned long)q, (unsigned long)lane,
                           (unsigned long)c, (double)got.oc[lane][0][c],
                           (double)colour);
                    return 1u;
                }
            }
        }
    }
    return 0u;
}

void v9x_report_svga_ps(void)
{
    printf("INFO d3d_svga_ps: %lu shaders of every version held to the "
           "interpreter, %lu with no register to spare\n",
           (unsigned long)any_checked, (unsigned long)any_refused);
}

static void constants_layout(void)
{
    V9X_PS11_PROGRAM program;
    V9X_PS11_ENV env;
    v9x_u32 out[V9X_D3D_SVGA_PS_CONSTANTS_1X * 4u];

    memset(&program, 0, sizeof(program));
    program.def_mask = 8ul;
    program.def[3][0] = 0x3f400000ul;       /* 0.75 */
    program.def[3][1] = 0x7fc00000ul;       /* not a number */
    zero_env(&env);
    env.c[0][0] = 0.25f;
    env.c[3][0] = -0.125f;          /* the def wins */
    env.c[7][1] = 2.0f;
    env.c[7][2] = -3.0f;
    env.bump[2][3] = -0.75f;
    env.luminance[1][1] = 0.5f;
    v9x_d3d_svga_ps11_constants(&program, &env, 0x00ff0000ul, out);
    CHECK(as_float(out[0]) == 0.25f);
    CHECK(as_float(out[12]) == 0.75f && as_float(out[13]) == -1.0f);
    CHECK(as_float(out[29]) == 1.0f && as_float(out[30]) == -1.0f);
    CHECK(as_float(out[(V9X_D3D_SVGA_PS_C_BUMP_V + 2u) * 4u + 1u]) ==
          -0.75f);
    CHECK(as_float(out[(V9X_D3D_SVGA_PS_C_BUMP_V + 1u) * 4u + 3u]) == 0.5f);
    CHECK(as_float(out[V9X_D3D_SVGA_PS_C_FOG * 4u]) == 1.0f &&
          out[V9X_D3D_SVGA_PS_C_FOG * 4u + 1u] == 0ul);
}

unsigned int v9x_run_d3d_svga_ps_tests(void)
{
    failures = 0u;
    checked = 0ul;
    largest = 0ul;
    opaque = 0ul;
    fog_on = 0ul;
    cases();
    random_cases();
    refusals();
    constants_layout();
    printf("INFO d3d_svga_ps: %lu programs held to the interpreter, the "
           "largest %lu words\n", (unsigned long)checked,
           (unsigned long)largest);
    return failures;
}
