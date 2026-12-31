/*
 * The TeraScale vertex shader translator (ts_vs.h) and the Evergreen words
 * made from its list: each program run in the shader core model (ts_sim.c)
 * and held to the vertex reference (d3d_shader9_vs_ref.c). Step 1 of
 * docs\plans\ati-terascale-vertex.md.
 *
 * The named programs are test_vi_vs.c's, which hands each one here as it
 * runs it. This file adds random programs, the seventeen element types and
 * the limits.
 *
 * What it cannot show is the hardware disagreeing with the model: that
 * waits for the card.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ts_sim.h"
#include "ga102_vs_check.h"
#include "ts_vs_check.h"
#include "velocity9x/eg_shader.h"
#include "velocity9x/ts_vs.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define PROGRAM_DWORDS 16384ul
#define FLOAT4         3ul      /* D3DDECLTYPE_FLOAT4 */
/* Two streams of four vertices, the odd inputs in the second, each input
 * a dword later than it would be; the vertex drawn is the third. */
#define STREAMS        2ul
#define VERTICES       4ul
#define DRAWN          2ul
#define STRIDE         140ul
#define JUNK           0xccccccccul

static struct v9x_ts_program list;
static struct v9x_ts_sim sim;
static v9x_u32 code[PROGRAM_DWORDS];
static v9x_u32 stream[STREAMS][VERTICES * STRIDE / 4ul];
/* What a0 may reach before c0, then the table. */
static v9x_u32 constants[V9X_TS_VS_A0_BYTES / 4ul + V9X_TS_VS_TABLE_DWORDS];
#define TABLE (constants + V9X_TS_VS_A0_BYTES / 4ul)

static v9x_u32 programs;
static v9x_u32 most_words;
static v9x_u32 most_gprs;
static v9x_u32 most_slots;

static v9x_u32 as_bits(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static int near_to(float got, float want, float tolerance)
{
    double scale = fabs((double)want) > 1.0 ? fabs((double)want) : 1.0;

    if (as_bits(got) == as_bits(want)) {
        return 1;
    }
    /* Asked of the bits: Open Watcom's `x < limit` is true for a NaN. */
    return (as_bits(got) & 0x7f800000ul) != 0x7f800000ul &&
           (as_bits(want) & 0x7f800000ul) != 0x7f800000ul &&
           fabs((double)got - (double)want) <= (double)tolerance * scale;
}

static unsigned int compare(const char *name, const char *what, v9x_u32 n,
                            const float *got, const float *want,
                            float tolerance)
{
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if (!near_to(got[c], want[c], tolerance)) {
            printf("FAIL ts_vs %s: %s%lu.%lu %g, reference %g\n", name, what,
                   (unsigned long)n, (unsigned long)c, (double)got[c],
                   (double)want[c]);
            return 1u;
        }
    }
    return 0u;
}

/* Encode the list and run it for the vertex numbered index. */
static int run_list(const char *name, const struct v9x_ts_vs_info *info,
                    v9x_u32 index)
{
    v9x_u32 words = 0ul;
    v9x_u32 n;
    v9x_status status;

    ++programs;
    status = v9x_eg_shader_from_ts(&list, code, PROGRAM_DWORDS, &words);
    if (status != V9X_STATUS_OK) {
        printf("FAIL ts_vs %s: does not encode (status %lu)\n", name,
               (unsigned long)status);
        return 0;
    }
    most_words = words > most_words ? words : most_words;
    most_gprs = list.gprs > most_gprs ? list.gprs : most_gprs;
    most_slots = list.slot_count > most_slots ? list.slot_count : most_slots;

    v9x_ts_sim_reset(&sim, V9X_TS_SIM_VERTEX, list.gprs);
    memcpy(&sim.r[0][0], &index, sizeof(index));
    for (n = 0ul; n < STREAMS; ++n) {
        if ((info->streams & (1ul << n)) != 0ul) {
            sim.stream[n].data = (const v9x_u8 *)stream[n];
            sim.stream[n].bytes = sizeof(stream[n]);
            sim.stream[n].stride = STRIDE;
        }
    }
    if (info->relative != 0ul) {
        sim.stream[V9X_TS_VS_CONST_BUFFER].data = (const v9x_u8 *)constants;
        sim.stream[V9X_TS_VS_CONST_BUFFER].bytes =
            V9X_TS_VS_A0_BYTES + V9X_TS_VS_CONSTS * 16ul;
        sim.stream[V9X_TS_VS_CONST_BUFFER].stride = 16ul;
        sim.stream[V9X_TS_VS_CONST_BUFFER].forgives = 1ul;
    }
    sim.constants[0] = (const float *)TABLE;
    sim.constant_count[0] = V9X_TS_VS_CONSTANTS;
    if (!v9x_ts_sim_run(&sim, code, words)) {
        printf("FAIL ts_vs %s: the model stopped at dword %lu of %lu (%s)\n",
               name, (unsigned long)sim.error_at, (unsigned long)words,
               sim.error);
        return 0;
    }
    if (sim.pos_exported == 0ul || sim.params_exported != 0x7fful) {
        printf("FAIL ts_vs %s: exports missing\n", name);
        return 0;
    }
    return 1;
}

static unsigned int check_vs(const char *name, const V9X_SM_PROGRAM *program,
                             const float (*c)[4], v9x_u32 c_count,
                             const V9X_SM_VS_INPUT *input,
                             const V9X_SM_VS_OUTPUT *want,
                             const struct v9x_ts_vs_case *with,
                             float tolerance)
{
    struct v9x_ts_vs_desc desc;
    struct v9x_ts_vs_info info;
    v9x_status status;
    float fog[4];
    v9x_u32 n;
    v9x_u32 k;

    memset(&desc, 0, sizeof(desc));
    memset(stream, 0xcc, sizeof(stream));
    for (n = 0ul; n < V9X_TS_VS_INPUTS; ++n) {
        desc.stream[n] = n & 1ul;
        desc.offset[n] = 16ul * (n >> 1) + 4ul;
        desc.type[n] = FLOAT4;
        for (k = 0ul; k < 4ul && (with->defaulted & (1ul << n)) == 0ul;
             ++k) {
            stream[n & 1ul][(DRAWN * STRIDE + desc.offset[n]) / 4ul + k] =
                as_bits(input->v[n][k]);
        }
    }
    desc.defaulted = with->defaulted;
    desc.points = with->points;
    desc.fog = with->fog;
    status = v9x_ts_vs_build(program, &desc, &info, &list);
    if (status != V9X_STATUS_OK) {
        printf("FAIL ts_vs %s: does not translate (status %lu)\n", name,
               (unsigned long)status);
        return 1u;
    }

    /* The rows it says it can read, and junk in the others. */
    memset(constants, 0, sizeof(constants));
    for (n = 0ul; n < V9X_TS_VS_TABLE_DWORDS; ++n) {
        TABLE[n] = JUNK;
    }
    v9x_ts_vs_constants(program, (const v9x_u32 (*)[4])c, c_count,
                        list.constant_rows, TABLE);
    if (list.constant_rows > V9X_TS_VS_CONSTS ||
        list.constant_rows > info.constants) {
        printf("FAIL ts_vs %s: %lu rows of constants, of %lu\n", name,
               (unsigned long)list.constant_rows,
               (unsigned long)info.constants);
        return 1u;
    }
    for (n = 0ul; n < 5ul && with->points != 0ul; ++n) {
        TABLE[4ul * V9X_TS_VS_POINT + n] = as_bits(with->point_fig[n]);
    }
    for (n = 0ul; n < 2ul && with->fog != 0ul; ++n) {
        TABLE[4ul * V9X_TS_VS_SIZE + 1ul + n] = as_bits(with->fog_fig[n]);
    }

    if (!run_list(name, &info, with->points != 0ul
                                   ? DRAWN * 8ul + with->corner : DRAWN)) {
        return 1u;
    }
    fog[0] = want->fog;
    fog[1] = fog[2] = fog[3] = 0.0f;
    if (compare(name, "oPos", 0ul, sim.pos, want->pos, tolerance) != 0u ||
        compare(name, "fog", 0ul, sim.param[V9X_TS_VS_OUT_FOG], fog,
                tolerance) != 0u) {
        return 1u;
    }
    for (n = 0ul; n < 10ul; ++n) {
        if (compare(name, n < 2ul ? "oD" : "oT", n < 2ul ? n : n - 2ul,
                    sim.param[n], n < 2ul ? want->d[n] : want->t[n - 2ul],
                    tolerance) != 0u) {
            return 1u;
        }
    }
    /* The RTX 3080's translation of the same, and the GT 630's. */
    return v9x_ga102_check_vs(name, program, c, c_count, input, want, with,
                              tolerance) +
           v9x_gf108_check_vs(name, program, c, c_count, input, want, with,
                              tolerance);
}

unsigned int v9x_ts_check_vs(const char *name, const V9X_SM_PROGRAM *program,
                             const float (*c)[4], v9x_u32 c_count,
                             const V9X_SM_VS_INPUT *input,
                             const V9X_SM_VS_OUTPUT *want,
                             const struct v9x_ts_vs_case *with)
{
    return check_vs(name, program, c, c_count, input, want, with, 1.0e-4f);
}

/* ---- Random programs ------------------------------------------------- */

static v9x_u32 seed;

static v9x_u32 pick(v9x_u32 count)
{
    seed = seed * 1664525ul + 1013904223ul;
    return ((seed >> 16) & 0x7ffful) % count;
}

#define FILEBITS(f) ((((v9x_u32)(f) & 7ul) << 28) | \
                     ((((v9x_u32)(f) >> 3) & 3ul) << 11))
#define DST(f, n, mask) (0x80000000ul | FILEBITS(f) | (n) | \
                         ((v9x_u32)(mask) << 16))
#define SRC(f, n, swz) (0x80000000ul | FILEBITS(f) | (n) | \
                        ((v9x_u32)(swz) << 16))
#define NEGATE  0x01000000ul
#define REL     0x00002000ul
#define XYZW    0xe4ul
#define VS_1_1  0xfffe0101ul
#define VS_2_0  0xfffe0200ul
#define END     0x0000fffful
#define TEMPS   5ul
#define RANDOM_CONSTANTS 48ul
/* Past this its rounding has been magnified with it, and it is not
 * compared. */
#define WILD    1.0e3

static v9x_u32 token[1024];
static v9x_u32 used;
static V9X_SM_INST parsed[256];
static float random_c[RANDOM_CONSTANTS][4];
/* REL, or 0 for a program with no a0, whose rows are only those it
 * names (ts_ps11.h, constant_rows). */
static v9x_u32 random_rel;

/* -2 to 2. */
static float pick_float(void)
{
    return (float)pick(4001ul) / 1000.0f - 2.0f;
}

/* exact: a value both sides hold bit for bit, for what jumps. */
static v9x_u32 pick_source(int exact)
{
    v9x_u32 swizzle = pick(3ul) == 0ul ? pick(256ul) : XYZW;
    v9x_u32 modifier = pick(4ul) == 0ul ? NEGATE : 0ul;

    switch (pick(exact ? 3ul : 5ul)) {
    case 0ul:
        return SRC(V9X_SM_FILE_CONST, pick(RANDOM_CONSTANTS), swizzle) |
               modifier;
    case 1ul:
        return SRC(V9X_SM_FILE_INPUT, pick(V9X_TS_VS_INPUTS), swizzle) |
               modifier;
    case 2ul:       /* before c0 and past the last are reached too */
        return SRC(V9X_SM_FILE_CONST, pick(RANDOM_CONSTANTS + 8ul),
                   swizzle) | modifier | random_rel;
    default:
        return SRC(V9X_SM_FILE_TEMP, pick(TEMPS), swizzle) | modifier;
    }
}

static void random_program(void)
{
    static const struct {
        v9x_u8 op;
        v9x_u8 sources;
        v9x_u8 mask;
        v9x_u8 kind;        /* 1 exact, 2 exact and one channel */
    } forms[] = {
        { V9X_SM_OP_MOV, 1u, 15u, 0u }, { V9X_SM_OP_ADD, 2u, 15u, 0u },
        { V9X_SM_OP_SUB, 2u, 15u, 0u }, { V9X_SM_OP_MUL, 2u, 15u, 0u },
        { V9X_SM_OP_MAD, 3u, 15u, 0u }, { V9X_SM_OP_MIN, 2u, 15u, 0u },
        { V9X_SM_OP_MAX, 2u, 15u, 0u }, { V9X_SM_OP_DP3, 2u, 15u, 0u },
        { V9X_SM_OP_DP4, 2u, 15u, 0u }, { V9X_SM_OP_SLT, 2u, 15u, 1u },
        { V9X_SM_OP_SGE, 2u, 15u, 1u }, { V9X_SM_OP_FRC, 1u, 15u, 1u },
        { V9X_SM_OP_DST, 2u, 15u, 0u }, { V9X_SM_OP_LIT, 1u, 15u, 1u },
        { V9X_SM_OP_EXPP, 1u, 15u, 2u }, { V9X_SM_OP_EXP, 1u, 15u, 2u },
        { V9X_SM_OP_M4X4, 2u, 15u, 0u }, { V9X_SM_OP_M4X3, 2u, 7u, 0u },
        { V9X_SM_OP_M3X3, 2u, 7u, 0u }, { V9X_SM_OP_MAD, 3u, 15u, 0u }
    };
    v9x_u32 count = 3ul + pick(14ul);
    v9x_u32 form;
    v9x_u32 mask;
    v9x_u32 source;
    v9x_u32 matrix;
    v9x_u32 n;
    v9x_u32 s;

    used = 0ul;
    token[used++] = VS_1_1;
    token[used++] = V9X_SM_OP_MOV;
    token[used++] = random_rel != 0ul ? DST(V9X_SM_FILE_ADDR, 0ul, 1ul)
                                      : DST(V9X_SM_FILE_TEMP, 0ul, 15ul);
    token[used++] = SRC(V9X_SM_FILE_CONST, pick(RANDOM_CONSTANTS), 0ul);
    for (n = 0ul; n < TEMPS; ++n) {
        token[used++] = V9X_SM_OP_MOV;
        token[used++] = DST(V9X_SM_FILE_TEMP, n, 15ul);
        token[used++] = pick_source(1);
    }
    while (count-- != 0ul) {
        form = pick(sizeof(forms) / sizeof(forms[0]));
        matrix = forms[form].op >= V9X_SM_OP_M4X4 &&
                 forms[form].op <= V9X_SM_OP_M3X2 ? 1ul : 0ul;
        mask = forms[form].mask;
        if (matrix == 0ul) {
            mask = pick(15ul) + 1ul;
        }
        token[used++] = forms[form].op;
        token[used++] = DST(V9X_SM_FILE_TEMP, pick(TEMPS), mask);
        for (s = 0ul; s < forms[form].sources; ++s) {
            source = pick_source(forms[form].kind != 0u);
            if (forms[form].kind == 2u) {
                source = (source & ~0x00ff0000ul) |
                         ((pick(4ul) * 0x55ul) << 16);
            }
            if (matrix != 0ul && s == 1ul) {
                source = SRC(V9X_SM_FILE_CONST, pick(RANDOM_CONSTANTS - 3ul),
                             XYZW) | (pick(2ul) != 0ul ? random_rel : 0ul);
            }
            token[used++] = source;
        }
    }
    for (n = 0ul; n < TEMPS; ++n) {
        token[used++] = V9X_SM_OP_MOV;
        token[used++] = n == 0ul ? DST(V9X_SM_FILE_RASTOUT, 0ul, 15ul) :
                        n == 1ul ? DST(V9X_SM_FILE_ATTROUT, pick(2ul),
                                       pick(15ul) + 1ul)
                                 : DST(V9X_SM_FILE_OUTPUT, n, 15ul);
        token[used++] = SRC(V9X_SM_FILE_TEMP, n, XYZW);
    }
    token[used++] = END;
}

static int wild(const V9X_SM_VS_OUTPUT *want)
{
    v9x_u32 n;
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if (!near_to(want->pos[c], 0.0f, (float)WILD)) {
            return 1;
        }
        for (n = 0ul; n < 8ul; ++n) {
            if (!near_to(want->t[n][c], 0.0f, (float)WILD)) {
                return 1;
            }
        }
    }
    return 0;
}

static void test_random(void)
{
    static const struct v9x_ts_vs_case plain = { 0ul, 0ul, 0ul, 0, 0ul, 0 };
    V9X_SM_PROGRAM program;
    V9X_SM_CONSTANTS k;
    V9X_SM_VS_INPUT input;
    V9X_SM_VS_OUTPUT want;
    char name[32];
    v9x_u32 where;
    v9x_u32 compared = 0ul;
    v9x_u32 n;
    v9x_u32 a;
    v9x_u32 c;

    seed = 0x5450ul;
    for (n = 0ul; n < 3000ul && failures < 5u; ++n) {
        for (c = 0ul; c < 4ul; ++c) {
            for (a = 0ul; a < RANDOM_CONSTANTS; ++a) {
                random_c[a][c] = pick_float();
            }
            for (a = 0ul; a < V9X_SM_VS_INPUTS; ++a) {
                input.v[a][c] = pick_float();
            }
        }
        random_rel = (n & 1ul) == 0ul ? REL : 0ul;
        random_program();
        memset(&program, 0, sizeof(program));
        program.inst = parsed;
        program.room = sizeof(parsed) / sizeof(parsed[0]);
        memset(&k, 0, sizeof(k));
        k.c = (const float (*)[4])random_c;
        k.c_count = RANDOM_CONSTANTS;
        if (v9x_sm_parse(token, used, &program, &where) != V9X_SM_OK ||
            v9x_sm_run_vs(&program, &k, &input, &want) != V9X_SM_OK) {
            CHECK(!"a random program does not run");
            return;
        }
        if (wild(&want)) {
            continue;
        }
        ++compared;
        sprintf(name, "random %lu", (unsigned long)n);
        failures += check_vs(name, &program, (const float (*)[4])random_c,
                             RANDOM_CONSTANTS, &input, &want, &plain,
                             2.0e-3f);
    }
    CHECK(failures != 0u || compared > 1500ul);
}

/* ---- Element types --------------------------------------------------- */

static void test_types(void)
{
    static const struct {
        v9x_u32 raw[4];
        float want[4];
    } rows[V9X_TS_VS_TYPES] = {
        { { 0x40200000ul, JUNK, JUNK, JUNK }, { 2.5f, 0.0f, 0.0f, 1.0f } },
        { { 0x40200000ul, 0xbf800000ul, JUNK, JUNK },
          { 2.5f, -1.0f, 0.0f, 1.0f } },
        { { 0x40200000ul, 0xbf800000ul, 0x40e00000ul, JUNK },
          { 2.5f, -1.0f, 7.0f, 1.0f } },
        { { 0x40200000ul, 0xbf800000ul, 0x40e00000ul, 0x3f000000ul },
          { 2.5f, -1.0f, 7.0f, 0.5f } },
        { { 0x0033ccfful, JUNK, JUNK, JUNK }, { 0.2f, 0.8f, 1.0f, 0.0f } },
        { { 0x80030201ul, JUNK, JUNK, JUNK },
          { 1.0f, 2.0f, 3.0f, 128.0f } },
        { { 0xfffe0003ul, JUNK, JUNK, JUNK }, { 3.0f, -2.0f, 0.0f, 1.0f } },
        { { 0xfffe0003ul, 0x7fff8000ul, JUNK, JUNK },
          { 3.0f, -2.0f, -32768.0f, 32767.0f } },
        { { 0x00ffcc33ul, JUNK, JUNK, JUNK }, { 0.2f, 0.8f, 1.0f, 0.0f } },
        { { 0x80017ffful, JUNK, JUNK, JUNK }, { 1.0f, -1.0f, 0.0f, 1.0f } },
        { { 0x80017ffful, 0x40000000ul, JUNK, JUNK },
          { 1.0f, -1.0f, 0.0f, 16384.0f / 32767.0f } },
        { { 0xffff3333ul, JUNK, JUNK, JUNK }, { 0.2f, 1.0f, 0.0f, 1.0f } },
        { { 0xffff3333ul, 0xcccc0000ul, JUNK, JUNK },
          { 0.2f, 1.0f, 0.0f, 0.8f } },
        /* 5, 1023, 512, and the top two bits set. */
        { { 0xe00ffc05ul, JUNK, JUNK, JUNK },
          { 5.0f, 1023.0f, 512.0f, 1.0f } },
        /* 511, -511, 0, likewise. */
        { { 0xc00805fful, JUNK, JUNK, JUNK }, { 1.0f, -1.0f, 0.0f, 1.0f } },
        { { 0xc0003e00ul, JUNK, JUNK, JUNK }, { 1.5f, -2.0f, 0.0f, 1.0f } },
        { { 0xc0003e00ul, 0x3c000001ul, JUNK, JUNK },
          { 1.5f, -2.0f, 5.9604645e-8f, 1.0f } }
    };
    static const v9x_u32 t[] = {
        VS_1_1,
        V9X_SM_OP_MOV, DST(V9X_SM_FILE_RASTOUT, 0, 15),
            SRC(V9X_SM_FILE_INPUT, 3, XYZW),
        END
    };
    struct v9x_ts_vs_desc desc;
    struct v9x_ts_vs_info info;
    V9X_SM_PROGRAM program;
    char name[32];
    v9x_u32 where;
    v9x_u32 n;

    memset(&program, 0, sizeof(program));
    program.inst = parsed;
    program.room = sizeof(parsed) / sizeof(parsed[0]);
    CHECK(v9x_sm_parse(t, sizeof(t) / sizeof(t[0]), &program, &where) ==
          V9X_SM_OK);
    memset(&desc, 0, sizeof(desc));
    desc.stream[3] = 1ul;
    desc.offset[3] = 12ul;
    for (n = 0ul; n < V9X_TS_VS_TYPES; ++n) {
        desc.type[3] = n;
        memset(stream, 0xcc, sizeof(stream));
        memcpy(&stream[1][(DRAWN * STRIDE + 12ul) / 4ul], rows[n].raw,
               sizeof(rows[n].raw));
        sprintf(name, "type %lu", (unsigned long)n);
        CHECK(v9x_ts_vs_build(&program, &desc, &info, &list) ==
              V9X_STATUS_OK);
        CHECK(info.inputs == 8ul && info.streams == 2ul &&
              info.relative == 0ul && info.constants == 0ul);
        if (!run_list(name, &info, DRAWN)) {
            ++failures;
            continue;
        }
        failures += compare(name, "oPos", 0ul, sim.pos, rows[n].want,
                            1.0e-6f);
    }
    /* A type past the last, and a stream there is not. */
    desc.type[3] = V9X_TS_VS_TYPES;
    CHECK(v9x_ts_vs_build(&program, &desc, &info, &list) ==
          V9X_STATUS_UNSUPPORTED);
    desc.type[3] = 0ul;
    desc.stream[3] = V9X_TS_VS_CONST_BUFFER;
    CHECK(v9x_ts_vs_build(&program, &desc, &info, &list) ==
          V9X_STATUS_UNSUPPORTED);
}

static void test_refused(void)
{
    static const v9x_u32 vs3[] = { 0xfffe0300ul, END };
    static const v9x_u32 ps2[] = { 0xffff0200ul, END };
    /* rep i0, endrep: flow control left in. */
    static const v9x_u32 flow[] = {
        VS_2_0, V9X_SM_OP_REP | 0x01000000ul,
        SRC(V9X_SM_FILE_CONSTINT, 0, XYZW), V9X_SM_OP_ENDREP, END
    };
    static const struct {
        const v9x_u32 *tokens;
        v9x_u32 count;
    } rows[] = {
        { vs3, sizeof(vs3) / sizeof(vs3[0]) },
        { ps2, sizeof(ps2) / sizeof(ps2[0]) },
        { flow, sizeof(flow) / sizeof(flow[0]) }
    };
    struct v9x_ts_vs_desc desc;
    struct v9x_ts_vs_info info;
    V9X_SM_PROGRAM program;
    v9x_u32 where;
    v9x_u32 n;

    memset(&desc, 0, sizeof(desc));
    for (n = 0ul; n < sizeof(rows) / sizeof(rows[0]); ++n) {
        memset(&program, 0, sizeof(program));
        program.inst = parsed;
        program.room = sizeof(parsed) / sizeof(parsed[0]);
        CHECK(v9x_sm_parse(rows[n].tokens, rows[n].count, &program,
                           &where) == V9X_SM_OK);
        CHECK(v9x_ts_vs_build(&program, &desc, &info, &list) ==
              V9X_STATUS_UNSUPPORTED);
    }
}

unsigned int v9x_run_ts_vs_tests(void)
{
    failures = 0u;
    CHECK(programs > 40ul);     /* test_vi_vs.c's came first */
    test_types();
    test_refused();
    test_random();
    printf("ts_vs: %lu programs, at most %lu words, %lu registers, %lu "
           "slots, %s\n", (unsigned long)programs, (unsigned long)most_words,
           (unsigned long)most_gprs, (unsigned long)most_slots,
           failures == 0u ? "all passed" : "FAILED");
    return failures;
}
