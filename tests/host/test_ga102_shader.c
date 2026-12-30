#include <stdio.h>
#include <string.h>

#include "velocity9x/ga102_shader.h"
#include "ga102_sh_sim.h"
#define GA102_VECTORS_SH
#include "ga102_vectors.h"

/*
 * The GA102 instruction encoder (src\chipsets\nvidia\ga102\ga102_shader.c):
 * its words against Mesa's two encoders, and its delays and barriers
 * against a model that reads the finished words.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* Bits 127:105, the schedule, are in none of the expected words. */
#define NOT_SCHEDULE 0x000001fful
#define DELAY_SHIFT 9u
#define DELAY_MASK (0xful << DELAY_SHIFT)
#define WAIT_MASK (0x3ful << 20)

/* A vector's branch goes 250 instructions either way at most. */
#define BRANCH_AT 251ul
#define PROGRAM_MAX (2ul * BRANCH_AT * V9X_GA102_SH_WORDS)

static struct v9x_ga102_sh sh;
static v9x_u32 words[PROGRAM_MAX];

static void encode(const struct ga102_sh_vector *v)
{
    const v9x_u32 *a = v->a;

    if (v->guard != V9X_GA102_SH_PT) {
        v9x_ga102_sh_predicate(&sh, v->guard);
    }
    if (v->op != GA102_VEC_TEX &&
        ((a[1] | a[2] | a[3]) & V9X_GA102_SH_IMM) != 0ul) {
        v9x_ga102_sh_imm(&sh, v->imm);
    }
    switch (v->op) {
    case GA102_VEC_MOV:
        v9x_ga102_sh_mov(&sh, a[0], a[1]);
        break;
    case GA102_VEC_FADD:
        v9x_ga102_sh_fadd(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_FMUL:
        v9x_ga102_sh_fmul(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_FMULRZ:
        v9x_ga102_sh_fmul_rz(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_FMULDNZ:
        v9x_ga102_sh_fmul_dnz(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_FLOOR:
        v9x_ga102_sh_floor(&sh, a[0], a[1]);
        break;
    case GA102_VEC_FMAD:
        v9x_ga102_sh_fmad(&sh, a[0], a[1], a[2], a[3]);
        break;
    case GA102_VEC_FMIN:
        v9x_ga102_sh_fmin(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_FMAX:
        v9x_ga102_sh_fmax(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_SEL:
        v9x_ga102_sh_sel(&sh, a[0], a[1], a[2], a[3]);
        break;
    case GA102_VEC_MUFU:
        v9x_ga102_sh_mufu(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_FSETP:
        v9x_ga102_sh_fsetp(&sh, a[0], a[1], a[2], a[3]);
        break;
    case GA102_VEC_ALD:
        v9x_ga102_sh_ald(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_AST:
        v9x_ga102_sh_ast(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_IPA:
        v9x_ga102_sh_ipa(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_TEX:
        v9x_ga102_sh_tex(&sh, a[0], a[1], a[2], a[3], a[4], a[5], a[6],
                         a[7], a[8], a[9]);
        break;
    case GA102_VEC_KILL:
        v9x_ga102_sh_kill(&sh);
        break;
    case GA102_VEC_TXD:
        v9x_ga102_sh_tex_gradients(&sh, a[0], a[1], a[2], a[3], a[4], a[5],
                                   a[6], a[7]);
        break;
    case GA102_VEC_SHFL:
        v9x_ga102_sh_neighbour(&sh, a[0], a[1], a[2]);
        break;
    case GA102_VEC_FSWZ:
        v9x_ga102_sh_difference(&sh, a[0], a[1], a[2], a[3]);
        break;
    case GA102_VEC_ANY:
        v9x_ga102_sh_any(&sh, a[0], a[1]);
        break;
    case GA102_VEC_F2I:
        v9x_ga102_sh_whole(&sh, a[0], a[1]);
        break;
    case GA102_VEC_LDC:
        v9x_ga102_sh_constants(&sh, a[0], a[1], a[4], a[5]);
        break;
    case GA102_VEC_NOP:
        (void)v9x_ga102_sh_label(&sh);
        break;
    default:
        v9x_ga102_sh_exit(&sh);
        break;
    }
}

/* A branch among labels, to the one a[0] words from it, or to itself. */
static const v9x_u32 *encode_branch(const struct ga102_sh_vector *v)
{
    v9x_u32 to = BRANCH_AT * V9X_GA102_SH_WORDS + v->a[0];
    v9x_u32 branch = 0ul;
    v9x_u32 index;

    v9x_ga102_sh_init(&sh, words, PROGRAM_MAX);
    for (index = 0ul; index < 2ul * BRANCH_AT; ++index) {
        if (index != BRANCH_AT) {
            (void)v9x_ga102_sh_label(&sh);
            continue;
        }
        if (v->guard != V9X_GA102_SH_PT) {
            v9x_ga102_sh_predicate(&sh, v->guard);
        }
        branch = v9x_ga102_sh_branch(&sh);
    }
    v9x_ga102_sh_target(&sh, branch, to);
    CHECK(!sh.invalid && !sh.overflow);
    return words + branch;
}

static void test_words(void)
{
    v9x_u32 count = sizeof(ga102_sh_vectors) / sizeof(ga102_sh_vectors[0]);
    v9x_u32 index;
    const struct ga102_sh_vector *v;
    const v9x_u32 *w;

    CHECK(count > 100ul);
    for (index = 0ul; index < count; ++index) {
        v = &ga102_sh_vectors[index];
        w = words;
        if (v->op == GA102_VEC_BRA) {
            w = encode_branch(v);
        } else {
            v9x_ga102_sh_init(&sh, words, V9X_GA102_SH_WORDS);
            encode(v);
            CHECK(sh.count == 4ul && !sh.invalid && !sh.overflow);
        }
        if (w[0] != v->words[0] || w[1] != v->words[1] ||
            w[2] != v->words[2] || (w[3] & NOT_SCHEDULE) != v->words[3]) {
            printf("FAIL ga102 vector %lu, op %u: %08lx %08lx %08lx %08lx\n",
                   (unsigned long)index, v->op, (unsigned long)w[0],
                   (unsigned long)w[1], (unsigned long)w[2],
                   (unsigned long)w[3]);
            ++failures;
        }
    }
}

static void begin(void)
{
    memset(words, 0, sizeof words);
    v9x_ga102_sh_init(&sh, words, PROGRAM_MAX);
}

/* Mesa's own end for a program built for this instruction set. */
static void test_exit(void)
{
    begin();
    v9x_ga102_sh_exit(&sh);
    CHECK(sh.count == 4ul && !sh.invalid);
    CHECK(words[0] == 0x0000794dul && words[1] == 0ul);
    CHECK(words[2] == 0x03800000ul && words[3] == 0x03ffde00ul);
    CHECK(ga102_sh_hazard(words, sh.count) == 0ul);
}

/* One dependence of each kind: clean as encoded, and caught once the part
 * of the schedule that serves it is taken out. */
static void test_dependences(void)
{
    /* A fixed result, read by the next: the first one's delay. */
    begin();
    v9x_ga102_sh_fadd(&sh, V9X_GA102_SH_R(0), V9X_GA102_SH_R(1),
                      V9X_GA102_SH_R(2));
    v9x_ga102_sh_fadd(&sh, V9X_GA102_SH_R(3), V9X_GA102_SH_R(0),
                      V9X_GA102_SH_R(2));
    v9x_ga102_sh_exit(&sh);
    CHECK(ga102_sh_hazard(words, sh.count) == 0ul);
    CHECK(sh.registers == 4ul);
    words[3] = (words[3] & ~DELAY_MASK) | (1ul << DELAY_SHIFT);
    CHECK(ga102_sh_hazard(words, sh.count) == 2ul);

    /* A predicate, guarding the next. */
    begin();
    v9x_ga102_sh_fsetp(&sh, 0ul, V9X_GA102_SH_CC_LT, V9X_GA102_SH_R(1),
                       V9X_GA102_SH_R(2));
    v9x_ga102_sh_predicate(&sh, 0ul);
    v9x_ga102_sh_kill(&sh);
    v9x_ga102_sh_exit(&sh);
    CHECK(ga102_sh_hazard(words, sh.count) == 0ul);
    words[3] = (words[3] & ~DELAY_MASK) | (12ul << DELAY_SHIFT);
    CHECK(ga102_sh_hazard(words, sh.count) == 2ul);

    /* A slow result, read by the next: the second one's wait. */
    begin();
    v9x_ga102_sh_mufu(&sh, V9X_GA102_SH_R(0), V9X_GA102_SH_MUFU_RCP,
                      V9X_GA102_SH_R(1));
    v9x_ga102_sh_fmul(&sh, V9X_GA102_SH_R(2), V9X_GA102_SH_R(0),
                      V9X_GA102_SH_R(1));
    v9x_ga102_sh_exit(&sh);
    CHECK(ga102_sh_hazard(words, sh.count) == 0ul);
    words[7] &= ~WAIT_MASK;
    CHECK(ga102_sh_hazard(words, sh.count) == 2ul);

    /* A slow read, overwritten by the next. */
    begin();
    v9x_ga102_sh_ast(&sh, 0x80ul, V9X_GA102_SH_R(0), 4ul);
    v9x_ga102_sh_mov(&sh, V9X_GA102_SH_R(3), V9X_GA102_SH_R(5));
    v9x_ga102_sh_exit(&sh);
    CHECK(ga102_sh_hazard(words, sh.count) == 0ul);
    words[7] &= ~WAIT_MASK;
    CHECK(ga102_sh_hazard(words, sh.count) == 2ul);

    /* Results still on their way at the end. */
    begin();
    v9x_ga102_sh_ipa(&sh, V9X_GA102_SH_R(0), 0x80ul, V9X_GA102_SH_IPA_PASS);
    v9x_ga102_sh_exit(&sh);
    CHECK(ga102_sh_hazard(words, sh.count) == 0ul);
    words[7] &= ~WAIT_MASK;
    CHECK(ga102_sh_hazard(words, sh.count) == 2ul);
}

static v9x_u32 seed;

static v9x_u32 pick(v9x_u32 below)
{
    seed = (seed * 1103515245ul + 12345ul) & 0x7ffffffful;
    return (seed >> 8) % below;
}

/* One instruction over twelve registers and three predicates, so that
 * nearly all depend on one before. */
static void random_instruction(void)
{
    v9x_u32 d = pick(12ul);
    v9x_u32 a = pick(12ul);
    v9x_u32 b = pick(12ul);
    v9x_u32 op = pick(18ul);

    if (pick(5ul) == 0ul) {
        v9x_ga102_sh_predicate(&sh, pick(3ul) | (pick(2ul) << 3));
    }
    switch (op) {
    case 0:
        v9x_ga102_sh_mov(&sh, d, a);
        break;
    case 1:
        v9x_ga102_sh_fadd(&sh, d, a, V9X_GA102_SH_C(1, 16));
        break;
    case 2:
        v9x_ga102_sh_fmul(&sh, d, a, b);
        break;
    case 3:
        v9x_ga102_sh_fmad(&sh, d, a, b, pick(12ul));
        break;
    case 4:
        v9x_ga102_sh_fmad(&sh, d, a, b, V9X_GA102_SH_C(0, 4));
        break;
    case 5:
        v9x_ga102_sh_fsetp(&sh, pick(3ul), V9X_GA102_SH_CC_GE, a, b);
        break;
    case 6:
        v9x_ga102_sh_sel(&sh, d, a, b, pick(3ul));
        break;
    case 7:
        v9x_ga102_sh_mufu(&sh, d, V9X_GA102_SH_MUFU_RSQ, a);
        break;
    case 8:
        v9x_ga102_sh_ald(&sh, d & ~3ul, 0x80ul, 1ul + pick(4ul));
        break;
    case 9:
        v9x_ga102_sh_ast(&sh, 0x80ul, d & ~3ul, 1ul + pick(4ul));
        break;
    case 10:
        v9x_ga102_sh_ipa(&sh, d, 0x80ul, V9X_GA102_SH_IPA_PASS);
        break;
    case 11:
        v9x_ga102_sh_floor(&sh, d, a);
        break;
    case 12:
        /* Three coordinates, and a bias of their own. */
        v9x_ga102_sh_tex(&sh, d & 2ul, 4ul + (d & 2ul), a & ~3ul, b, 0ul,
                         3ul, V9X_GA102_SH_TEX_CUBE, V9X_GA102_SH_LOD_BIAS,
                         0xful, 0ul);
        break;
    case 13:
        v9x_ga102_sh_neighbour(&sh, d, a, V9X_GA102_SH_ACROSS);
        break;
    case 14:
        v9x_ga102_sh_difference(&sh, d, a, b, V9X_GA102_SH_DOWN);
        break;
    case 15:
        v9x_ga102_sh_any(&sh, pick(3ul), pick(3ul));
        break;
    case 16:
        v9x_ga102_sh_tex_gradients(&sh, d & 2ul, 4ul + (d & 2ul), a & ~1ul,
                                   b & ~3ul, 0ul, 3ul, 0xful, 0ul);
        break;
    default:
        /* Colour in one half of the registers, coordinates anywhere. */
        v9x_ga102_sh_tex(&sh, d & 2ul, 4ul + (d & 2ul), a & ~1ul,
                         V9X_GA102_SH_RZ, 0ul, 3ul, V9X_GA102_SH_TEX_2D,
                         V9X_GA102_SH_LOD_AUTO, 0xful, 0ul);
        break;
    }
}

static void test_random_programs(void)
{
    v9x_u32 program;
    v9x_u32 index;
    v9x_u32 at;
    v9x_u32 caught = 0ul;

    seed = 1ul;
    for (program = 0ul; program < 500ul; ++program) {
        begin();
        for (index = 0ul; index < 60ul; ++index) {
            random_instruction();
        }
        v9x_ga102_sh_exit(&sh);
        CHECK(!sh.invalid && !sh.overflow && sh.count == 244ul);
        at = ga102_sh_hazard(words, sh.count);
        if (at != 0ul) {
            printf("FAIL ga102 program %lu: instruction %lu runs early\n",
                   (unsigned long)program, (unsigned long)(at - 1ul));
            ++failures;
        }
        /* The model has to see it when one instruction stops waiting. */
        at = 1ul + pick(60ul);
        if ((words[at * 4ul + 3ul] & WAIT_MASK) != 0ul) {
            words[at * 4ul + 3ul] &= ~WAIT_MASK;
            if (ga102_sh_hazard(words, sh.count) != 0ul) {
                ++caught;
            }
        }
    }
    CHECK(caught > 100ul);
}

/* A loop of three turns that is left early by a value, with a wait for each
 * kind of result in front of the label and the branch: scheduled whichever
 * way it goes, and run by the model. */
static void test_flow(void)
{
    static struct ga102_sim quad[4];
    v9x_u32 top;
    v9x_u32 out;
    v9x_u32 back;
    v9x_u32 lane;
    v9x_u32 index;

    begin();
    v9x_ga102_sh_mov(&sh, V9X_GA102_SH_R(0), V9X_GA102_SH_RZ);
    v9x_ga102_sh_imm(&sh, 0x40400000ul);
    v9x_ga102_sh_mov(&sh, V9X_GA102_SH_R(1), V9X_GA102_SH_IMM);
    top = v9x_ga102_sh_label(&sh);
    /* R0 = 2^R0, R1 = R1 - 1, until R0 passes 3 or R1 is 0. */
    v9x_ga102_sh_mufu(&sh, V9X_GA102_SH_R(0), V9X_GA102_SH_MUFU_EX2,
                      V9X_GA102_SH_R(0));
    v9x_ga102_sh_fsetp(&sh, 1ul, V9X_GA102_SH_CC_GT, V9X_GA102_SH_R(0),
                       V9X_GA102_SH_C(0, 0));
    v9x_ga102_sh_any(&sh, 1ul, 1ul);
    v9x_ga102_sh_predicate(&sh, 1ul);
    out = v9x_ga102_sh_branch(&sh);
    v9x_ga102_sh_imm(&sh, 0xbf800000ul);
    v9x_ga102_sh_fadd(&sh, V9X_GA102_SH_R(1), V9X_GA102_SH_R(1),
                      V9X_GA102_SH_IMM);
    v9x_ga102_sh_fsetp(&sh, 0ul, V9X_GA102_SH_CC_GT, V9X_GA102_SH_R(1),
                       V9X_GA102_SH_RZ);
    v9x_ga102_sh_predicate(&sh, 0ul);
    back = v9x_ga102_sh_branch(&sh);
    v9x_ga102_sh_target(&sh, back, top);
    v9x_ga102_sh_target(&sh, out, v9x_ga102_sh_label(&sh));
    v9x_ga102_sh_neighbour(&sh, V9X_GA102_SH_R(2), V9X_GA102_SH_R(3),
                           V9X_GA102_SH_DOWN);
    v9x_ga102_sh_difference(&sh, V9X_GA102_SH_R(2), V9X_GA102_SH_R(2),
                            V9X_GA102_SH_R(3), V9X_GA102_SH_DOWN);
    v9x_ga102_sh_exit(&sh);
    CHECK(!sh.invalid && !sh.overflow);
    CHECK(ga102_sh_hazard(words, sh.count) == 0ul);
    for (index = 0ul; index < 2ul; ++index) {
        memset(quad, 0, sizeof(quad));
        for (lane = 0ul; lane < 4ul; ++lane) {
            /* 3.0 or 100.0: out in the third turn, at 4, or after it. */
            quad[lane].c[0] = index == 0ul ? 0x40400000ul : 0x42c80000ul;
            /* 0, 1, 2 and 4. */
            quad[lane].reg[3] = lane == 0ul ? 0ul :
                                0x3f800000ul + ((lane - 1ul) << 23);
        }
        CHECK(ga102_sim_run_quad(quad, words, sh.count, 0));
        CHECK(ga102_sim_reg(&quad[0], 0ul) == 4.0f);
        CHECK(ga102_sim_reg(&quad[0], 1ul) == (index == 0ul ? 1.0f : 0.0f));
        CHECK(ga102_sim_reg(&quad[0], 2ul) == 2.0f &&
              ga102_sim_reg(&quad[1], 2ul) == 3.0f &&
              ga102_sim_reg(&quad[2], 2ul) == 2.0f &&
              ga102_sim_reg(&quad[3], 2ul) == 3.0f);
    }
    /* Without its waits the first branch leaves results behind. */
    words[out + 3ul] &= ~WAIT_MASK;
    words[out - 1ul] = (words[out - 1ul] & ~DELAY_MASK) | (1ul << DELAY_SHIFT);
    CHECK(ga102_sh_hazard(words, sh.count) == out / 4ul + 1ul);
}

/* The count of cycles starts over in a long program, and nothing that was
 * pending is forgotten. */
static void test_long_program(void)
{
    static v9x_u32 many[0x10000];
    v9x_u32 index;

    v9x_ga102_sh_init(&sh, many, sizeof(many) / sizeof(many[0]));
    for (index = 0ul; index < 0x3ffful; ++index) {
        if ((index & 3ul) == 0ul) {
            v9x_ga102_sh_mufu(&sh, index % 7ul, V9X_GA102_SH_MUFU_RCP,
                              (index + 3ul) % 7ul);
        } else {
            v9x_ga102_sh_fadd(&sh, index % 7ul, (index + 6ul) % 7ul,
                              (index + 2ul) % 7ul);
        }
    }
    v9x_ga102_sh_exit(&sh);
    CHECK(!sh.invalid && !sh.overflow && sh.count == 0x10000ul);
    CHECK(ga102_sh_hazard(many, sh.count) == 0ul);
}

static int refused(void)
{
    int bad = sh.invalid != 0ul && sh.count == 0ul;

    begin();
    return bad;
}

static void test_refusals(void)
{
    begin();
    /* The last two registers are the hardware's. */
    v9x_ga102_sh_mov(&sh, V9X_GA102_SH_R(252), V9X_GA102_SH_R(0));
    CHECK(!sh.invalid && sh.registers == 253ul);
    begin();
    v9x_ga102_sh_mov(&sh, V9X_GA102_SH_R(253), V9X_GA102_SH_R(0));
    CHECK(refused());
    v9x_ga102_sh_ald(&sh, V9X_GA102_SH_R(2), 0x80ul, 4ul);
    CHECK(refused());
    v9x_ga102_sh_ald(&sh, V9X_GA102_SH_R(0), 0x82ul, 4ul);
    CHECK(refused());
    v9x_ga102_sh_mov(&sh, V9X_GA102_SH_R(0), V9X_GA102_SH_IMM);
    CHECK(refused());
    v9x_ga102_sh_imm(&sh, 1ul);
    v9x_ga102_sh_mov(&sh, V9X_GA102_SH_R(0), V9X_GA102_SH_R(1));
    CHECK(refused());
    v9x_ga102_sh_mov(&sh, V9X_GA102_SH_R(0),
                     V9X_GA102_SH_NEG(V9X_GA102_SH_R(1)));
    CHECK(refused());
    v9x_ga102_sh_fadd(&sh, V9X_GA102_SH_R(0), V9X_GA102_SH_C(0, 0),
                      V9X_GA102_SH_R(1));
    CHECK(refused());
    v9x_ga102_sh_fsetp(&sh, V9X_GA102_SH_PT, V9X_GA102_SH_CC_LT,
                       V9X_GA102_SH_R(0), V9X_GA102_SH_R(1));
    CHECK(refused());
    v9x_ga102_sh_predicate(&sh, 0ul);
    v9x_ga102_sh_exit(&sh);
    CHECK(refused());
    /* Three coordinates start on a multiple of 4; a bias needs a register,
     * and only a bias or a level has one. */
    v9x_ga102_sh_tex(&sh, 0ul, 2ul, 6ul, V9X_GA102_SH_RZ, 0ul, 3ul,
                     V9X_GA102_SH_TEX_CUBE, V9X_GA102_SH_LOD_AUTO, 0xful,
                     0ul);
    CHECK(refused());
    v9x_ga102_sh_tex(&sh, 0ul, 2ul, 4ul, V9X_GA102_SH_RZ, 0ul, 3ul,
                     V9X_GA102_SH_TEX_2D, V9X_GA102_SH_LOD_BIAS, 0xful, 0ul);
    CHECK(refused());
    v9x_ga102_sh_tex(&sh, 0ul, 2ul, 4ul, 8ul, 0ul, 3ul, V9X_GA102_SH_TEX_3D,
                     V9X_GA102_SH_LOD_AUTO, 0xful, 0ul);
    CHECK(refused());

    v9x_ga102_sh_neighbour(&sh, 0ul, 1ul, 3ul);
    CHECK(refused());
    v9x_ga102_sh_tex_gradients(&sh, 0ul, 2ul, 4ul, 6ul, 0ul, 3ul, 0xful, 0ul);
    CHECK(refused());
    v9x_ga102_sh_any(&sh, V9X_GA102_SH_PT, 0ul);
    CHECK(refused());
    /* A label is no branch, and nothing is past the end. */
    v9x_ga102_sh_target(&sh, v9x_ga102_sh_label(&sh), 0ul);
    CHECK(sh.invalid);
    begin();
    v9x_ga102_sh_target(&sh, v9x_ga102_sh_branch(&sh), 4ul);
    CHECK(sh.invalid);
    begin();

    v9x_ga102_sh_exit(&sh);
    v9x_ga102_sh_kill(&sh);
    CHECK(sh.invalid && sh.count == 4ul);

    v9x_ga102_sh_init(&sh, words, 7ul);
    words[4] = 0x5a5a5a5aul;
    v9x_ga102_sh_kill(&sh);
    CHECK(!sh.overflow);
    v9x_ga102_sh_exit(&sh);
    CHECK(sh.overflow && words[4] == 0x5a5a5a5aul);
}

unsigned int v9x_run_ga102_shader_tests(void)
{
    failures = 0u;
    test_words();
    test_exit();
    test_dependences();
    test_random_programs();
    test_flow();
    test_long_program();
    test_refusals();
    return failures;
}
