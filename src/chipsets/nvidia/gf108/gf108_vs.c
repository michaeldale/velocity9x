/*
 * The GF108's vertex programs (velocity9x\ga102_vs.h under GF108 names): the
 * RTX 3080's translator, ga102_ps20.c, compiled for this chip's encoder. See
 * velocity9x\gf108_d3d.h. Pure arithmetic, no I/O.
 *
 * The later chip has 253 registers and the translator gives each of a
 * shader's own four of them; here there are 63. So what it asks of the
 * encoder is written down first, and when the program ends
 *
 *   - what nothing reads is left out: an input's channels, a constant's row's,
 *     zeros that are written over;
 *   - an input, or a plain number, is fetched where it is first read;
 *   - each value has a register only from its writing to its last reading.
 *
 * A vertex program here has no branches (v9x_ga102_vs_takes), so one pass
 * back and one forward are enough. Every access is one word, which needs no
 * neighbouring registers. A program that still needs too many is refused, and
 * the processor transforms its vertices.
 *
 * An operand the instruction has no room for, a number of 32 bits in a
 * minimum or |x| in a product, goes through one of two registers kept back.
 *
 * Pixel shaders 2.0 and 3.0 are in that source too. They are not offered on
 * this chip (docs\plans\nvidia-gf108-gt630.md), and what only they use of the
 * encoder is refused here.
 */
#include "velocity9x/gf108_d3d.h"
#include "velocity9x/ga102_ps20.h"
#include "velocity9x/ga102_vs.h"

/* The most instructions written down for one program. */
#define V9X_GF108_VS_STEPS           4096ul
/* The registers given out, and the two kept back. */
#define V9X_GF108_VS_GIVEN           61ul
#define V9X_GF108_VS_SPARE_A         V9X_GA102_SH_R(61ul)
#define V9X_GF108_VS_SPARE_B         V9X_GA102_SH_R(62ul)
/* The translator's registers, which its operands name by. */
#define V9X_GF108_VS_NAMES           256ul
#define V9X_GF108_VS_NONE            0xfful
/* The header's list of the attributes read, a bit a word from 0 on, as far
 * as the generic ones go (ga102_3d.c's V9X_GA102_SPH_IN_WORD). */
#define V9X_GF108_VS_HEADER_INPUT    5ul
#define V9X_GF108_VS_HEADER_INPUTS   5ul

#define V9X_GF108_VS_MOV             1u
#define V9X_GF108_VS_FADD            2u
#define V9X_GF108_VS_FMUL            3u
#define V9X_GF108_VS_FMUL_RZ         4u
#define V9X_GF108_VS_FMUL_DNZ        5u
#define V9X_GF108_VS_FMAD            6u
#define V9X_GF108_VS_FMIN            7u
#define V9X_GF108_VS_FMAX            8u
#define V9X_GF108_VS_FSETP           9u
#define V9X_GF108_VS_SEL             10u
#define V9X_GF108_VS_MUFU            11u
#define V9X_GF108_VS_FLOOR           12u
#define V9X_GF108_VS_WHOLE           13u
#define V9X_GF108_VS_ROW             14u
#define V9X_GF108_VS_ALD             15u
#define V9X_GF108_VS_AST             16u

typedef struct v9x_gf108_vs_step {
    v9x_u8 op;              /* 0: left out */
    v9x_u8 guard;
    v9x_u8 last;            /* bit n: source n is not read after this */
    v9x_u8 more;            /* the predicate, or the function */
    v9x_u16 at;             /* an attribute, or a constant's offset */
    v9x_u16 cc;             /* the comparison, or the buffer */
    v9x_u32 dst;
    v9x_u32 src[3];
    v9x_u32 imm;
} V9X_GF108_VS_STEP;

/* Static, as HAL stacks are small; one program is made at a time, under the
 * Win16 lock. */
static V9X_GF108_VS_STEP v9x_gf108_vs_steps[V9X_GF108_VS_STEPS];
static v9x_u32 v9x_gf108_vs_count;
/* Which register a name is in, and the step that would fetch it. */
static v9x_u8 v9x_gf108_vs_in[V9X_GF108_VS_NAMES];
static v9x_u16 v9x_gf108_vs_later[V9X_GF108_VS_NAMES];
static v9x_u8 v9x_gf108_vs_used[V9X_GF108_VS_GIVEN];

/* ---- Written down. ---- */

static void v9x_gf108_vs_init(struct v9x_ga102_sh *sh, v9x_u32 *words,
                              v9x_u32 max)
{
    v9x_ga102_sh_init(sh, words, max);
    v9x_gf108_vs_count = 0ul;
}

/* The next step, with the number and the predicate set for it. */
static V9X_GF108_VS_STEP *v9x_gf108_vs_note(struct v9x_ga102_sh *sh,
                                            v9x_u32 op, v9x_u32 dst,
                                            v9x_u32 a, v9x_u32 b, v9x_u32 c)
{
    /* One past the last takes what does not fit. */
    static V9X_GF108_VS_STEP over;
    V9X_GF108_VS_STEP *step = &over;

    if (v9x_gf108_vs_count < V9X_GF108_VS_STEPS) {
        step = &v9x_gf108_vs_steps[v9x_gf108_vs_count++];
    } else {
        sh->overflow = 1ul;
    }
    step->op = (v9x_u8)op;
    step->guard = (v9x_u8)sh->guard;
    step->last = 0u;
    step->more = V9X_GA102_SH_PT;
    step->at = 0u;
    step->cc = 0u;
    step->dst = dst;
    step->src[0] = a;
    step->src[1] = b;
    step->src[2] = c;
    step->imm = sh->imm;
    sh->guard = V9X_GA102_SH_PT;
    sh->imm_set = 0ul;
    return step;
}

static void v9x_gf108_vs_mov(struct v9x_ga102_sh *sh, v9x_u32 dst,
                             v9x_u32 src)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_MOV, dst, src, V9X_GA102_SH_RZ,
                            V9X_GA102_SH_RZ);
}

static void v9x_gf108_vs_fadd(struct v9x_ga102_sh *sh, v9x_u32 dst,
                              v9x_u32 a, v9x_u32 b)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_FADD, dst, a, b,
                            V9X_GA102_SH_RZ);
}

static void v9x_gf108_vs_fmul(struct v9x_ga102_sh *sh, v9x_u32 dst,
                              v9x_u32 a, v9x_u32 b)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_FMUL, dst, a, b,
                            V9X_GA102_SH_RZ);
}

static void v9x_gf108_vs_fmul_rz(struct v9x_ga102_sh *sh, v9x_u32 dst,
                                 v9x_u32 a, v9x_u32 b)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_FMUL_RZ, dst, a, b,
                            V9X_GA102_SH_RZ);
}

static void v9x_gf108_vs_fmul_dnz(struct v9x_ga102_sh *sh, v9x_u32 dst,
                                  v9x_u32 a, v9x_u32 b)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_FMUL_DNZ, dst, a, b,
                            V9X_GA102_SH_RZ);
}

static void v9x_gf108_vs_fmad(struct v9x_ga102_sh *sh, v9x_u32 dst,
                              v9x_u32 a, v9x_u32 b, v9x_u32 c)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_FMAD, dst, a, b, c);
}

static void v9x_gf108_vs_fmin(struct v9x_ga102_sh *sh, v9x_u32 dst,
                              v9x_u32 a, v9x_u32 b)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_FMIN, dst, a, b,
                            V9X_GA102_SH_RZ);
}

static void v9x_gf108_vs_fmax(struct v9x_ga102_sh *sh, v9x_u32 dst,
                              v9x_u32 a, v9x_u32 b)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_FMAX, dst, a, b,
                            V9X_GA102_SH_RZ);
}

static void v9x_gf108_vs_fsetp(struct v9x_ga102_sh *sh, v9x_u32 p,
                               v9x_u32 cc, v9x_u32 a, v9x_u32 b)
{
    V9X_GF108_VS_STEP *step = v9x_gf108_vs_note(
        sh, V9X_GF108_VS_FSETP, V9X_GA102_SH_RZ, a, b, V9X_GA102_SH_RZ);

    step->more = (v9x_u8)p;
    step->cc = (v9x_u16)cc;
}

static void v9x_gf108_vs_sel(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                             v9x_u32 b, v9x_u32 pred)
{
    v9x_gf108_vs_note(sh, V9X_GF108_VS_SEL, dst, a, b,
                      V9X_GA102_SH_RZ)->more = (v9x_u8)pred;
}

static void v9x_gf108_vs_mufu(struct v9x_ga102_sh *sh, v9x_u32 dst,
                              v9x_u32 fn, v9x_u32 src)
{
    v9x_gf108_vs_note(sh, V9X_GF108_VS_MUFU, dst, src, V9X_GA102_SH_RZ,
                      V9X_GA102_SH_RZ)->more = (v9x_u8)fn;
}

static void v9x_gf108_vs_floor(struct v9x_ga102_sh *sh, v9x_u32 dst,
                               v9x_u32 src)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_FLOOR, dst, src,
                            V9X_GA102_SH_RZ, V9X_GA102_SH_RZ);
}

static void v9x_gf108_vs_whole(struct v9x_ga102_sh *sh, v9x_u32 dst,
                               v9x_u32 src)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_WHOLE, dst, src,
                            V9X_GA102_SH_RZ, V9X_GA102_SH_RZ);
}

/* The later chip's eight bytes, as two words. */
static void v9x_gf108_vs_constants_at(struct v9x_ga102_sh *sh, v9x_u32 dst,
                                      v9x_u32 index, v9x_u32 buffer,
                                      v9x_u32 offset)
{
    V9X_GF108_VS_STEP *step;
    v9x_u32 n;

    for (n = 0ul; n < 2ul; ++n) {
        step = v9x_gf108_vs_note(sh, V9X_GF108_VS_ROW, dst + n, index,
                                 V9X_GA102_SH_RZ, V9X_GA102_SH_RZ);
        step->at = (v9x_u16)(offset + n * 4ul);
        step->cc = (v9x_u16)buffer;
    }
}

static void v9x_gf108_vs_ald(struct v9x_ga102_sh *sh, v9x_u32 reg,
                             v9x_u32 address, v9x_u32 count)
{
    v9x_u32 n;

    for (n = 0ul; n < count; ++n) {
        v9x_gf108_vs_note(sh, V9X_GF108_VS_ALD, reg + n, V9X_GA102_SH_RZ,
                          V9X_GA102_SH_RZ, V9X_GA102_SH_RZ)->at =
            (v9x_u16)(address + n * 4ul);
    }
}

static void v9x_gf108_vs_ast(struct v9x_ga102_sh *sh, v9x_u32 address,
                             v9x_u32 reg, v9x_u32 count)
{
    v9x_u32 n;

    for (n = 0ul; n < count; ++n) {
        v9x_gf108_vs_note(sh, V9X_GF108_VS_AST, V9X_GA102_SH_RZ, reg + n,
                          V9X_GA102_SH_RZ, V9X_GA102_SH_RZ)->at =
            (v9x_u16)(address + n * 4ul);
    }
}

/* ---- Put into registers. ---- */

static v9x_u32 v9x_gf108_vs_file(v9x_u32 operand)
{
    return operand >> V9X_GA102_SH_FILE_SHIFT;
}

/* The name an operand is a register by, or V9X_GF108_VS_NAMES. */
static v9x_u32 v9x_gf108_vs_name(v9x_u32 operand)
{
    v9x_u32 plain = operand & ~V9X_GA102_SH_MODS;

    if (v9x_gf108_vs_file(operand) != V9X_GA102_SH_FILE_R ||
        plain == V9X_GA102_SH_RZ) {
        return V9X_GF108_VS_NAMES;
    }
    return plain & 0xfful;
}

/*
 * From the last step to the first: what is read after each, so that a step
 * nothing reads is left out, and each value's last reader is marked. A write
 * under a predicate may leave what was there, so that is still wanted.
 */
static void v9x_gf108_vs_survey(void)
{
    static v9x_u8 wanted[V9X_GF108_VS_NAMES];
    V9X_GF108_VS_STEP *step;
    v9x_u32 predicates = 0ul;
    v9x_u32 index;
    v9x_u32 name;
    v9x_u32 n;

    for (n = 0ul; n < V9X_GF108_VS_NAMES; ++n) {
        wanted[n] = 0u;
    }
    for (index = v9x_gf108_vs_count; index-- != 0ul;) {
        step = &v9x_gf108_vs_steps[index];
        if (step->op == V9X_GF108_VS_FSETP) {
            if ((predicates & (1ul << step->more)) == 0ul) {
                step->op = 0u;
                continue;
            }
            if (step->guard == V9X_GA102_SH_PT) {
                predicates &= ~(1ul << step->more);
            }
        } else if (step->op != V9X_GF108_VS_AST) {
            name = v9x_gf108_vs_name(step->dst);
            if (name == V9X_GF108_VS_NAMES || wanted[name] == 0u) {
                step->op = 0u;
                continue;
            }
            if (step->guard == V9X_GA102_SH_PT) {
                wanted[name] = 0u;
            }
        }
        if (step->op == V9X_GF108_VS_SEL) {
            predicates |= 1ul << (step->more & V9X_GA102_SH_PT);
        }
        predicates |= 1ul << (step->guard & V9X_GA102_SH_PT);
        for (n = 0ul; n < 3ul; ++n) {
            name = v9x_gf108_vs_name(step->src[n]);
            if (name != V9X_GF108_VS_NAMES && wanted[name] == 0u) {
                wanted[name] = 1u;
                step->last |= (v9x_u8)(1u << (unsigned)n);
            }
        }
    }
}

/* A register for name, the lowest not in use. */
static v9x_u32 v9x_gf108_vs_give(struct v9x_ga102_sh *sh, v9x_u32 name)
{
    v9x_u32 reg;

    for (reg = 0ul; reg < V9X_GF108_VS_GIVEN; ++reg) {
        if (v9x_gf108_vs_used[reg] == 0u) {
            v9x_gf108_vs_used[reg] = 1u;
            v9x_gf108_vs_in[name] = (v9x_u8)reg;
            return reg;
        }
    }
    sh->invalid = 1ul;
    v9x_gf108_vs_in[name] = 0u;
    return 0ul;
}

static int v9x_gf108_vs_is_long(v9x_u32 operand, v9x_u32 imm)
{
    return v9x_gf108_vs_file(operand) == V9X_GA102_SH_FILE_IMM &&
           (imm & 0xffful) != 0ul;
}

/* operand's |x|, or its number of 32 bits, in the spare register; its other
 * signs stay with it. */
static v9x_u32 v9x_gf108_vs_spare(struct v9x_ga102_sh *sh, v9x_u32 operand,
                                  v9x_u32 imm, v9x_u32 spare)
{
    v9x_u32 signs = operand & V9X_GA102_SH_MODS;

    if (v9x_gf108_vs_file(operand) == V9X_GA102_SH_FILE_IMM) {
        v9x_ga102_sh_imm(sh, imm);
        v9x_ga102_sh_mov(sh, spare, V9X_GA102_SH_IMM);
        return spare | signs;
    }
    if (v9x_gf108_vs_file(operand) != V9X_GA102_SH_FILE_R) {
        v9x_ga102_sh_mov(sh, spare, operand & ~V9X_GA102_SH_MODS);
        operand = spare | signs;
    }
    if ((signs & V9X_GA102_SH_MOD_ABS) != 0ul) {
        v9x_ga102_sh_fadd(sh, spare, operand & ~V9X_GA102_SH_MOD_NEG,
                          V9X_GA102_SH_RZ);
        operand = spare | (signs & V9X_GA102_SH_MOD_NEG);
    }
    return operand;
}

/* The step's instruction, its operands registers of the chip. */
static void v9x_gf108_vs_encode(struct v9x_ga102_sh *sh,
                                const V9X_GF108_VS_STEP *step, v9x_u32 dst,
                                const v9x_u32 *src)
{
    v9x_u32 a = src[0];
    v9x_u32 b = src[1];
    v9x_u32 c = src[2];

    switch (step->op) {
    case V9X_GF108_VS_FADD:
        if ((dst & V9X_GA102_SH_MOD_SAT) != 0ul &&
            v9x_gf108_vs_is_long(b, step->imm)) {
            b = v9x_gf108_vs_spare(sh, b, step->imm, V9X_GF108_VS_SPARE_B);
        }
        break;
    case V9X_GF108_VS_FMUL:
    case V9X_GF108_VS_FMUL_RZ:
    case V9X_GF108_VS_FMUL_DNZ:
    case V9X_GF108_VS_FMAD:
        if ((a & V9X_GA102_SH_MOD_ABS) != 0ul) {
            a = v9x_gf108_vs_spare(sh, a, 0ul, V9X_GF108_VS_SPARE_A);
        }
        if ((b & V9X_GA102_SH_MOD_ABS) != 0ul ||
            (step->op != V9X_GF108_VS_FMUL &&
             v9x_gf108_vs_is_long(b, step->imm))) {
            b = v9x_gf108_vs_spare(sh, b, step->imm, V9X_GF108_VS_SPARE_B);
        }
        /* A number, or |x|, to be added: only where b left the register. */
        if (step->op == V9X_GF108_VS_FMAD &&
            ((c & V9X_GA102_SH_MOD_ABS) != 0ul ||
             v9x_gf108_vs_file(c) == V9X_GA102_SH_FILE_IMM)) {
            if (b == V9X_GF108_VS_SPARE_B) {
                sh->invalid = 1ul;
            }
            c = v9x_gf108_vs_spare(sh, c, step->imm, V9X_GF108_VS_SPARE_B);
        }
        break;
    case V9X_GF108_VS_FMIN:
    case V9X_GF108_VS_FMAX:
    case V9X_GF108_VS_FSETP:
        if (v9x_gf108_vs_is_long(b, step->imm)) {
            b = v9x_gf108_vs_spare(sh, b, step->imm, V9X_GF108_VS_SPARE_B);
        }
        break;
    case V9X_GF108_VS_MUFU:
        if (v9x_gf108_vs_file(a) != V9X_GA102_SH_FILE_R ||
            ((a & V9X_GA102_SH_MOD_ABS) != 0ul &&
             step->more <= V9X_GA102_SH_MUFU_SIN)) {
            a = v9x_gf108_vs_spare(sh, a, step->imm, V9X_GF108_VS_SPARE_A);
        }
        break;
    default:
        break;
    }
    if (v9x_gf108_vs_file(a) == V9X_GA102_SH_FILE_IMM ||
        v9x_gf108_vs_file(b) == V9X_GA102_SH_FILE_IMM ||
        v9x_gf108_vs_file(c) == V9X_GA102_SH_FILE_IMM) {
        v9x_ga102_sh_imm(sh, step->imm);
    }
    if (step->guard != V9X_GA102_SH_PT) {
        v9x_ga102_sh_predicate(sh, step->guard);
    }
    switch (step->op) {
    case V9X_GF108_VS_MOV:
        v9x_ga102_sh_mov(sh, dst, a);
        break;
    case V9X_GF108_VS_FADD:
        v9x_ga102_sh_fadd(sh, dst, a, b);
        break;
    case V9X_GF108_VS_FMUL:
        v9x_ga102_sh_fmul(sh, dst, a, b);
        break;
    case V9X_GF108_VS_FMUL_RZ:
        v9x_ga102_sh_fmul_rz(sh, dst, a, b);
        break;
    case V9X_GF108_VS_FMUL_DNZ:
        v9x_ga102_sh_fmul_dnz(sh, dst, a, b);
        break;
    case V9X_GF108_VS_FMAD:
        v9x_ga102_sh_fmad(sh, dst, a, b, c);
        break;
    case V9X_GF108_VS_FMIN:
        v9x_ga102_sh_fmin(sh, dst, a, b);
        break;
    case V9X_GF108_VS_FMAX:
        v9x_ga102_sh_fmax(sh, dst, a, b);
        break;
    case V9X_GF108_VS_FSETP:
        v9x_ga102_sh_fsetp(sh, step->more, step->cc, a, b);
        break;
    case V9X_GF108_VS_SEL:
        v9x_ga102_sh_sel(sh, dst, a, b, step->more);
        break;
    case V9X_GF108_VS_MUFU:
        v9x_ga102_sh_mufu(sh, dst, step->more, a);
        break;
    case V9X_GF108_VS_FLOOR:
        v9x_ga102_sh_floor(sh, dst, a);
        break;
    case V9X_GF108_VS_WHOLE:
        v9x_ga102_sh_whole(sh, dst, a);
        break;
    case V9X_GF108_VS_ROW:
        v9x_gf108_sh_indexed(sh, dst, a, step->cc, step->at);
        break;
    case V9X_GF108_VS_ALD:
        v9x_ga102_sh_ald(sh, dst, step->at, 1ul);
        break;
    case V9X_GF108_VS_AST:
        v9x_ga102_sh_ast(sh, step->at, a, 1ul);
        break;
    default:
        sh->invalid = 1ul;
        break;
    }
}

/* The register name is in, fetched now if that was put off. One nothing has
 * written reads as zero. */
static v9x_u32 v9x_gf108_vs_find(struct v9x_ga102_sh *sh, v9x_u32 name)
{
    const V9X_GF108_VS_STEP *step;
    v9x_u32 later = v9x_gf108_vs_later[name];

    if (later != 0ul) {
        step = &v9x_gf108_vs_steps[later - 1ul];
        v9x_gf108_vs_later[name] = 0u;
        v9x_gf108_vs_encode(sh, step,
                            V9X_GA102_SH_R(v9x_gf108_vs_give(sh, name)),
                            step->src);
    }
    return v9x_gf108_vs_in[name] == V9X_GF108_VS_NONE ?
               V9X_GA102_SH_RZ : V9X_GA102_SH_R(v9x_gf108_vs_in[name]);
}

/* Whether a step can wait for its first reader: it reads no register. */
static int v9x_gf108_vs_waits(const V9X_GF108_VS_STEP *step)
{
    return step->guard == V9X_GA102_SH_PT &&
           (step->op == V9X_GF108_VS_ALD ||
            (step->op == V9X_GF108_VS_MOV &&
             v9x_gf108_vs_name(step->src[0]) == V9X_GF108_VS_NAMES));
}

/*
 * The program's end: everything written down is encoded. header is the
 * program's, whose list of inputs is made again from those still fetched.
 */
static void v9x_gf108_vs_finish(struct v9x_ga102_sh *sh)
{
    v9x_u32 *header = sh->words - V9X_GA102_SPH_WORDS;
    const V9X_GF108_VS_STEP *step;
    v9x_u32 src[3];
    v9x_u32 index;
    v9x_u32 name;
    v9x_u32 dst;
    v9x_u32 n;

    if (sh->overflow != 0ul) {
        return;
    }
    v9x_gf108_vs_survey();
    for (n = 0ul; n < V9X_GF108_VS_NAMES; ++n) {
        v9x_gf108_vs_in[n] = V9X_GF108_VS_NONE;
        v9x_gf108_vs_later[n] = 0u;
    }
    for (n = 0ul; n < V9X_GF108_VS_GIVEN; ++n) {
        v9x_gf108_vs_used[n] = 0u;
    }
    for (n = 0ul; n < V9X_GF108_VS_HEADER_INPUTS; ++n) {
        header[V9X_GF108_VS_HEADER_INPUT + n] = 0ul;
    }
    for (index = 0ul; index < v9x_gf108_vs_count; ++index) {
        step = &v9x_gf108_vs_steps[index];
        if (step->op == 0u) {
            continue;
        }
        if (step->op == V9X_GF108_VS_ALD) {
            v9x_ga102_sph_vertex_in(header, step->at, 1ul);
        }
        if (v9x_gf108_vs_waits(step)) {
            name = v9x_gf108_vs_name(step->dst);
            v9x_gf108_vs_later[name] = (v9x_u16)(index + 1ul);
            continue;
        }
        for (n = 0ul; n < 3ul; ++n) {
            src[n] = step->src[n];
            name = v9x_gf108_vs_name(src[n]);
            if (name != V9X_GF108_VS_NAMES) {
                src[n] = v9x_gf108_vs_find(sh, name) |
                         (src[n] & V9X_GA102_SH_MODS);
            }
        }
        dst = step->dst;
        name = v9x_gf108_vs_name(dst);
        if (name != V9X_GF108_VS_NAMES && step->guard != V9X_GA102_SH_PT) {
            (void)v9x_gf108_vs_find(sh, name);
        }
        /* The sources' registers first: the result may have one of them. */
        for (n = 0ul; n < 3ul; ++n) {
            v9x_u32 done = v9x_gf108_vs_name(step->src[n]);

            if ((step->last & (1u << (unsigned)n)) != 0u &&
                v9x_gf108_vs_in[done] != V9X_GF108_VS_NONE) {
                v9x_gf108_vs_used[v9x_gf108_vs_in[done]] = 0u;
                v9x_gf108_vs_in[done] = V9X_GF108_VS_NONE;
            }
        }
        if (name != V9X_GF108_VS_NAMES) {
            n = v9x_gf108_vs_in[name] != V9X_GF108_VS_NONE ?
                    v9x_gf108_vs_in[name] : v9x_gf108_vs_give(sh, name);
            dst = V9X_GA102_SH_R(n) | (dst & V9X_GA102_SH_MODS);
        }
        v9x_gf108_vs_encode(sh, step, dst, src);
    }
    v9x_ga102_sh_exit(sh);
}

/* ---- What only pixel shaders 2.0 and 3.0 ask for. ---- */

static void v9x_gf108_vs_no_tex(struct v9x_ga102_sh *sh)
{
    sh->invalid = 1ul;
}

static v9x_u32 v9x_gf108_vs_no_place(struct v9x_ga102_sh *sh)
{
    sh->invalid = 1ul;
    return 0ul;
}

/* From here on the translator's encoder is the above. */
#undef v9x_ga102_sh_init
#define v9x_ga102_sh_init v9x_gf108_vs_init
#undef v9x_ga102_sh_mov
#define v9x_ga102_sh_mov v9x_gf108_vs_mov
#undef v9x_ga102_sh_fadd
#define v9x_ga102_sh_fadd v9x_gf108_vs_fadd
#undef v9x_ga102_sh_fmul
#define v9x_ga102_sh_fmul v9x_gf108_vs_fmul
#undef v9x_ga102_sh_fmul_rz
#define v9x_ga102_sh_fmul_rz v9x_gf108_vs_fmul_rz
#undef v9x_ga102_sh_fmul_dnz
#define v9x_ga102_sh_fmul_dnz v9x_gf108_vs_fmul_dnz
#undef v9x_ga102_sh_fmad
#define v9x_ga102_sh_fmad v9x_gf108_vs_fmad
#undef v9x_ga102_sh_fmin
#define v9x_ga102_sh_fmin v9x_gf108_vs_fmin
#undef v9x_ga102_sh_fmax
#define v9x_ga102_sh_fmax v9x_gf108_vs_fmax
#undef v9x_ga102_sh_fsetp
#define v9x_ga102_sh_fsetp v9x_gf108_vs_fsetp
#undef v9x_ga102_sh_sel
#define v9x_ga102_sh_sel v9x_gf108_vs_sel
#undef v9x_ga102_sh_mufu
#define v9x_ga102_sh_mufu v9x_gf108_vs_mufu
#undef v9x_ga102_sh_floor
#define v9x_ga102_sh_floor v9x_gf108_vs_floor
#undef v9x_ga102_sh_whole
#define v9x_ga102_sh_whole v9x_gf108_vs_whole
#undef v9x_ga102_sh_constants
#define v9x_ga102_sh_constants v9x_gf108_vs_constants_at
#undef v9x_ga102_sh_ald
#define v9x_ga102_sh_ald v9x_gf108_vs_ald
#undef v9x_ga102_sh_ast
#define v9x_ga102_sh_ast v9x_gf108_vs_ast
#undef v9x_ga102_sh_exit
#define v9x_ga102_sh_exit v9x_gf108_vs_finish

#undef v9x_ga102_sh_ipa
#define v9x_ga102_sh_ipa(sh, dst, address, mode) v9x_gf108_vs_no_tex(sh)
#undef v9x_ga102_sh_tex
#define v9x_ga102_sh_tex(sh, rg, ba, coords, extra, buffer, handle, shape, \
                         lod, mask, live) \
    ((void)(extra), v9x_gf108_vs_no_tex(sh))
#undef v9x_ga102_sh_tex_gradients
#define v9x_ga102_sh_tex_gradients(sh, rg, ba, coords, gradients, buffer, \
                                   handle, mask, live) v9x_gf108_vs_no_tex(sh)
#undef v9x_ga102_sh_neighbour
#define v9x_ga102_sh_neighbour(sh, dst, src, way) v9x_gf108_vs_no_tex(sh)
#undef v9x_ga102_sh_difference
#define v9x_ga102_sh_difference(sh, dst, other, own, way) \
    v9x_gf108_vs_no_tex(sh)
#undef v9x_ga102_sh_any
#define v9x_ga102_sh_any(sh, p, pred) v9x_gf108_vs_no_tex(sh)
#undef v9x_ga102_sh_kill
#define v9x_ga102_sh_kill(sh) v9x_gf108_vs_no_tex(sh)
#undef v9x_ga102_sh_label
#define v9x_ga102_sh_label(sh) v9x_gf108_vs_no_place(sh)
#undef v9x_ga102_sh_branch
#define v9x_ga102_sh_branch(sh) v9x_gf108_vs_no_place(sh)
#undef v9x_ga102_sh_target
#define v9x_ga102_sh_target(sh, branch, label) v9x_gf108_vs_no_tex(sh)

/* The chip keeps no registers for itself. */
#define V9X_GA102_PS20_REGS_KEPT     0ul

#include "../ga102/ga102_ps20.c"
