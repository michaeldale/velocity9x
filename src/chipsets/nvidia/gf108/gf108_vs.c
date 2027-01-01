/*
 * The GF108's vertex programs, and its pixel shaders 2.0 and 1.x for DirectX 9
 * (velocity9x\ga102_vs.h and ga102_ps20.h under GF108 names): the RTX 3080's
 * translator, ga102_ps20.c, compiled for this chip's encoder. See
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
 * Neither kind has branches here (v9x_ga102_vs_takes; 3.0 is refused), so one
 * pass back and one forward are enough. A vertex program that still needs too
 * many is refused, and the processor transforms its vertices.
 *
 * For a pixel program nobody stands in, so it gets more:
 *
 *   - an input or a number that is in a register and not needed soon gives it
 *     up when there is no other, and is fetched again;
 *   - a fetch wants its coordinates in registers side by side and gives its
 *     result so: values in the way are moved;
 *   - the colour is moved to R0 to R3 at the end and the depth to R4, where
 *     they are not there already;
 *   - it is encoded twice, the second time with the two registers kept back
 *     next to the highest it used, so that it asks for no more than it needs.
 *
 * 2.0's twelve temporaries are 48 registers, which leaves 13 for the rest.
 *
 * An operand the instruction has no room for, a number of 32 bits in a
 * minimum or |x| in a product, goes through one of two registers kept back.
 *
 * Not run on the card yet, the pixel programs: docs\plans\
 * nvidia-gf108-directx9.md. What only 3.0 uses of the encoder is refused.
 */
#include "velocity9x/gf108_d3d.h"
#include "velocity9x/ga102_ps20.h"
#include "velocity9x/ga102_vs.h"

/* The most instructions written down for one program. */
#define V9X_GF108_VS_STEPS           4096ul
/* The registers given out, and the two kept back. tests\host\gf108_tight.c
 * gives out fewer, so that programs run short of them. */
#ifndef V9X_GF108_VS_GIVEN
#define V9X_GF108_VS_GIVEN           61ul
#endif
#define V9X_GF108_VS_KEPT_A          V9X_GA102_SH_R(61ul)
#define V9X_GF108_VS_KEPT_B          V9X_GA102_SH_R(62ul)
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
#define V9X_GF108_VS_IPA             17u
#define V9X_GF108_VS_IPW             18u    /* and times w, src[0] */
#define V9X_GF108_VS_TEX             19u
#define V9X_GF108_VS_KILL            20u

/* The colour's names, and the depth's (ga102_ps20.c), and where this chip
 * looks for a depth: the word after one colour (Mesa's nvc0_program.c, where
 * only the later chips leave one out). */
#define V9X_GF108_VS_COLOURS         4ul
#define V9X_GF108_VS_DEPTH           5ul
#define V9X_GF108_VS_DEPTH_AT        4ul
/* A fetch's last reads: bits 0 to 2 its coordinates, 3 its bias or level. */
#define V9X_GF108_VS_LAST_EXTRA      8u
/* A pixel program's list of inputs, two bits each, its generic ones. */
#define V9X_GF108_VS_PIXEL_INPUT     6ul
#define V9X_GF108_VS_PIXEL_INPUTS    4ul
#define V9X_GF108_VS_ATTR_GENERIC    0x080ul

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
/* Not to be given out or moved during the step at hand. */
static v9x_u8 v9x_gf108_vs_held[V9X_GF108_VS_GIVEN];
/* One more than the last step to write a name. */
static v9x_u16 v9x_gf108_vs_writer[V9X_GF108_VS_NAMES];
/* Whether the program is a pixel's, the step at hand, one more than the
 * highest register given out, and the two kept back. */
static v9x_u32 v9x_gf108_vs_pixel;
static v9x_u32 v9x_gf108_vs_step_at;
static v9x_u32 v9x_gf108_vs_peak;
static v9x_u32 v9x_gf108_vs_spare_a;
static v9x_u32 v9x_gf108_vs_spare_b;

static v9x_u32 v9x_gf108_vs_name(v9x_u32 operand);

/* ---- Written down. ---- */

static void v9x_gf108_vs_init(struct v9x_ga102_sh *sh, v9x_u32 *words,
                              v9x_u32 max)
{
    v9x_u32 n;

    v9x_ga102_sh_init(sh, words, max);
    v9x_gf108_vs_count = 0ul;
    v9x_gf108_vs_pixel = 0ul;
    for (n = 0ul; n < V9X_GF108_VS_NAMES; ++n) {
        v9x_gf108_vs_writer[n] = 0u;
    }
}

/* The next step, with the number and the predicate set for it. */
static V9X_GF108_VS_STEP *v9x_gf108_vs_note(struct v9x_ga102_sh *sh,
                                            v9x_u32 op, v9x_u32 dst,
                                            v9x_u32 a, v9x_u32 b, v9x_u32 c)
{
    /* One past the last takes what does not fit. */
    static V9X_GF108_VS_STEP over;
    V9X_GF108_VS_STEP *step = &over;
    v9x_u32 name = v9x_gf108_vs_name(dst);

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
    if (name != V9X_GF108_VS_NAMES) {
        v9x_gf108_vs_writer[name] = (v9x_u16)v9x_gf108_vs_count;
    }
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

/*
 * An input is fetched over w and then multiplied by it. The two are made one
 * step, so that the fetch can wait for its reader. w itself is written once,
 * before any of them, and stays.
 */
static int v9x_gf108_vs_by_w(const struct v9x_ga102_sh *sh, v9x_u32 dst,
                             v9x_u32 a, v9x_u32 b)
{
    V9X_GF108_VS_STEP *step;
    v9x_u32 name = v9x_gf108_vs_name(dst);
    v9x_u32 w = v9x_gf108_vs_name(b);
    v9x_u32 at;
    v9x_u32 n;

    if (name == V9X_GF108_VS_NAMES || w == V9X_GF108_VS_NAMES ||
        dst != a || ((a | b) & V9X_GA102_SH_MODS) != 0ul ||
        sh->guard != V9X_GA102_SH_PT) {
        return 0;
    }
    at = v9x_gf108_vs_writer[name];
    if (at == 0ul || v9x_gf108_vs_writer[w] >= at) {
        return 0;
    }
    step = &v9x_gf108_vs_steps[at - 1ul];
    if (step->op != V9X_GF108_VS_IPA || step->guard != V9X_GA102_SH_PT ||
        step->more != V9X_GA102_SH_IPA_PASS) {
        return 0;
    }
    /* Nobody may have read it as it was. */
    for (; at < v9x_gf108_vs_count; ++at) {
        for (n = 0ul; n < 3ul; ++n) {
            if (v9x_gf108_vs_name(v9x_gf108_vs_steps[at].src[n]) == name) {
                return 0;
            }
        }
    }
    step->op = V9X_GF108_VS_IPW;
    step->src[0] = b;
    return 1;
}

static void v9x_gf108_vs_fmul_rz(struct v9x_ga102_sh *sh, v9x_u32 dst,
                                 v9x_u32 a, v9x_u32 b)
{
    if (v9x_gf108_vs_by_w(sh, dst, a, b)) {
        return;
    }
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

static void v9x_gf108_vs_ipa(struct v9x_ga102_sh *sh, v9x_u32 dst,
                             v9x_u32 address, v9x_u32 mode)
{
    V9X_GF108_VS_STEP *step = v9x_gf108_vs_note(
        sh, V9X_GF108_VS_IPA, dst, V9X_GA102_SH_RZ, V9X_GA102_SH_RZ,
        V9X_GA102_SH_RZ);

    step->at = (v9x_u16)address;
    step->more = (v9x_u8)mode;
    v9x_gf108_vs_pixel = 1ul;
}

/* All four channels; handle is the texture's number. */
static void v9x_gf108_vs_tex(struct v9x_ga102_sh *sh, v9x_u32 to,
                             v9x_u32 coords, v9x_u32 extra, v9x_u32 handle,
                             v9x_u32 shape, v9x_u32 lod)
{
    V9X_GF108_VS_STEP *step;
    v9x_u32 name = v9x_gf108_vs_name(to);
    v9x_u32 n;

    if (sh->guard != V9X_GA102_SH_PT || name + 4ul > V9X_GF108_VS_NAMES ||
        v9x_gf108_vs_name(coords) + 3ul > V9X_GF108_VS_NAMES) {
        sh->invalid = 1ul;
        return;
    }
    step = v9x_gf108_vs_note(sh, V9X_GF108_VS_TEX, to, coords, extra,
                             V9X_GA102_SH_RZ);
    step->at = (v9x_u16)handle;
    step->cc = (v9x_u16)((shape << 4) | lod);
    for (n = 1ul; n < 4ul; ++n) {
        v9x_gf108_vs_writer[name + n] = (v9x_u16)v9x_gf108_vs_count;
    }
}

static void v9x_gf108_vs_kill(struct v9x_ga102_sh *sh)
{
    (void)v9x_gf108_vs_note(sh, V9X_GF108_VS_KILL, V9X_GA102_SH_RZ,
                            V9X_GA102_SH_RZ, V9X_GA102_SH_RZ,
                            V9X_GA102_SH_RZ);
}

/* ---- Put into registers. ---- */

/* How many coordinates a fetch takes. */
static v9x_u32 v9x_gf108_vs_coords(const V9X_GF108_VS_STEP *step)
{
    return ((v9x_u32)step->cc >> 4) == V9X_GA102_SH_TEX_2D ? 2ul : 3ul;
}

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

/* What is read after the step the survey is at. */
static v9x_u8 v9x_gf108_vs_wanted[V9X_GF108_VS_NAMES];

/* A fetch's: the channels anything reads, as a mask, go in more. 0 when there
 * are none and the step can be left out. */
static int v9x_gf108_vs_survey_fetch(V9X_GF108_VS_STEP *step)
{
    v9x_u8 *wanted = v9x_gf108_vs_wanted;
    v9x_u32 name = v9x_gf108_vs_name(step->dst);
    v9x_u32 n;

    step->more = 0u;
    for (n = 0ul; n < 4ul; ++n) {
        if (wanted[name + n] != 0u) {
            step->more |= (v9x_u8)(1u << (unsigned)n);
            wanted[name + n] = 0u;
        }
    }
    if (step->more == 0u) {
        return 0;
    }
    name = v9x_gf108_vs_name(step->src[0]);
    for (n = 0ul; n < v9x_gf108_vs_coords(step); ++n) {
        if (wanted[name + n] == 0u) {
            wanted[name + n] = 1u;
            step->last |= (v9x_u8)(1u << (unsigned)n);
        }
    }
    name = v9x_gf108_vs_name(step->src[1]);
    if (name != V9X_GF108_VS_NAMES && wanted[name] == 0u) {
        wanted[name] = 1u;
        step->last |= V9X_GF108_VS_LAST_EXTRA;
    }
    return 1;
}

/*
 * From the last step to the first: what is read after each, so that a step
 * nothing reads is left out, and each value's last reader is marked. A write
 * under a predicate may leave what was there, so that is still wanted.
 */
static void v9x_gf108_vs_survey(void)
{
    v9x_u8 *wanted = v9x_gf108_vs_wanted;
    V9X_GF108_VS_STEP *step;
    v9x_u32 predicates = 0ul;
    v9x_u32 index;
    v9x_u32 name;
    v9x_u32 n;

    for (n = 0ul; n < V9X_GF108_VS_NAMES; ++n) {
        wanted[n] = 0u;
    }
    if (v9x_gf108_vs_pixel != 0ul) {
        for (n = 0ul; n < V9X_GF108_VS_COLOURS; ++n) {
            wanted[n] = 1u;
        }
        wanted[V9X_GF108_VS_DEPTH] =
            v9x_gf108_vs_writer[V9X_GF108_VS_DEPTH] != 0u ? 1u : 0u;
    }
    for (index = v9x_gf108_vs_count; index-- != 0ul;) {
        step = &v9x_gf108_vs_steps[index];
        if (step->op == V9X_GF108_VS_TEX) {
            if (!v9x_gf108_vs_survey_fetch(step)) {
                step->op = 0u;
            }
            continue;
        }
        if (step->op == V9X_GF108_VS_FSETP) {
            if ((predicates & (1ul << step->more)) == 0ul) {
                step->op = 0u;
                continue;
            }
            if (step->guard == V9X_GA102_SH_PT) {
                predicates &= ~(1ul << step->more);
            }
        } else if (step->op != V9X_GF108_VS_AST &&
                   step->op != V9X_GF108_VS_KILL) {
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

/* name's register is free again. */
static void v9x_gf108_vs_release(v9x_u32 name)
{
    if (v9x_gf108_vs_in[name] != V9X_GF108_VS_NONE) {
        v9x_gf108_vs_used[v9x_gf108_vs_in[name]] = 0u;
        v9x_gf108_vs_in[name] = V9X_GF108_VS_NONE;
    }
}

static int v9x_gf108_vs_reads(const V9X_GF108_VS_STEP *step, v9x_u32 name)
{
    v9x_u32 first;
    v9x_u32 n;

    if (step->op == 0u) {
        return 0;
    }
    if (step->op == V9X_GF108_VS_TEX) {
        first = v9x_gf108_vs_name(step->src[0]);
        return (name >= first && name < first + v9x_gf108_vs_coords(step)) ||
               v9x_gf108_vs_name(step->src[1]) == name;
    }
    for (n = 0ul; n < 3ul; ++n) {
        if (v9x_gf108_vs_name(step->src[n]) == name) {
            return 1;
        }
    }
    /* What a predicate may leave as it was. */
    return step->guard != V9X_GA102_SH_PT &&
           v9x_gf108_vs_name(step->dst) == name;
}

/*
 * The register of a value that can be fetched again, the one not read for the
 * longest time; V9X_GF108_VS_GIVEN when there is none. It is free then.
 */
static v9x_u32 v9x_gf108_vs_evict(void)
{
    v9x_u32 found = V9X_GF108_VS_NAMES;
    v9x_u32 farthest = 0ul;
    v9x_u32 reg;
    v9x_u32 name;
    v9x_u32 at;

    for (name = 0ul; name < V9X_GF108_VS_NAMES; ++name) {
        if (v9x_gf108_vs_in[name] == V9X_GF108_VS_NONE ||
            v9x_gf108_vs_later[name] == 0u ||
            v9x_gf108_vs_held[v9x_gf108_vs_in[name]] != 0u) {
            continue;
        }
        for (at = v9x_gf108_vs_step_at + 1ul; at < v9x_gf108_vs_count; ++at) {
            if (v9x_gf108_vs_reads(&v9x_gf108_vs_steps[at], name)) {
                break;
            }
        }
        if (found == V9X_GF108_VS_NAMES || at > farthest) {
            found = name;
            farthest = at;
        }
    }
    if (found == V9X_GF108_VS_NAMES) {
        return V9X_GF108_VS_GIVEN;
    }
    reg = v9x_gf108_vs_in[found];
    v9x_gf108_vs_release(found);
    return reg;
}

static void v9x_gf108_vs_take(v9x_u32 reg)
{
    v9x_gf108_vs_used[reg] = 1u;
    if (reg >= v9x_gf108_vs_peak) {
        v9x_gf108_vs_peak = reg + 1ul;
    }
}

/*
 * A register not in use, now in use: the lowest. A pixel program's colour has
 * its own place first, and other values keep out of it while they can.
 */
static v9x_u32 v9x_gf108_vs_one(struct v9x_ga102_sh *sh, v9x_u32 name)
{
    v9x_u32 first = 0ul;
    v9x_u32 reg;
    v9x_u32 n;

    if (v9x_gf108_vs_pixel != 0ul) {
        first = name < V9X_GF108_VS_COLOURS ? name : V9X_GF108_VS_COLOURS;
    }
    for (n = 0ul; n < V9X_GF108_VS_GIVEN; ++n) {
        reg = (first + n) % V9X_GF108_VS_GIVEN;
        if (v9x_gf108_vs_used[reg] == 0u && v9x_gf108_vs_held[reg] == 0u) {
            v9x_gf108_vs_take(reg);
            return reg;
        }
    }
    reg = v9x_gf108_vs_evict();
    if (reg == V9X_GF108_VS_GIVEN) {
        sh->invalid = 1ul;
        return 0ul;
    }
    v9x_gf108_vs_take(reg);
    return reg;
}

/* A register for name. */
static v9x_u32 v9x_gf108_vs_give(struct v9x_ga102_sh *sh, v9x_u32 name)
{
    v9x_u32 reg = v9x_gf108_vs_one(sh, name);

    v9x_gf108_vs_in[name] = (v9x_u8)reg;
    return reg;
}

/*
 * size registers side by side, 2 or 4 on a multiple of that, in use and held
 * from now on: first is tried first, then those with the fewest values in
 * them, which are moved out.
 */
static v9x_u32 v9x_gf108_vs_group(struct v9x_ga102_sh *sh, v9x_u32 size,
                                  v9x_u32 first)
{
    v9x_u32 best = V9X_GF108_VS_GIVEN;
    v9x_u32 fewest = size + 1ul;
    v9x_u32 base;
    v9x_u32 full;
    v9x_u32 name;
    v9x_u32 to;
    v9x_u32 n;

    base = first;
    do {
        full = 0ul;
        for (n = 0ul; n < size; ++n) {
            if (v9x_gf108_vs_held[base + n] != 0u) {
                full = size + 1ul;
                break;
            }
            full += v9x_gf108_vs_used[base + n];
        }
        if (full < fewest) {
            fewest = full;
            best = base;
        }
        base += size;
        if (base + size > V9X_GF108_VS_GIVEN) {
            base = 0ul;
        }
    } while (base != first);
    if (best == V9X_GF108_VS_GIVEN) {
        sh->invalid = 1ul;
        return 0ul;
    }
    for (n = 0ul; n < size; ++n) {
        v9x_gf108_vs_held[best + n] = 1u;
    }
    for (name = 0ul; name < V9X_GF108_VS_NAMES && fewest != 0ul; ++name) {
        n = v9x_gf108_vs_in[name];
        if (n < best || n >= best + size) {
            continue;           /* NONE is past them all */
        }
        if (v9x_gf108_vs_later[name] != 0u) {
            v9x_gf108_vs_release(name);
            continue;
        }
        to = v9x_gf108_vs_one(sh, V9X_GF108_VS_NAMES);
        v9x_ga102_sh_mov(sh, V9X_GA102_SH_R(to), V9X_GA102_SH_R(n));
        v9x_gf108_vs_in[name] = (v9x_u8)to;
    }
    for (n = 0ul; n < size; ++n) {
        v9x_gf108_vs_take(best + n);
    }
    return best;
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
            b = v9x_gf108_vs_spare(sh, b, step->imm, v9x_gf108_vs_spare_b);
        }
        break;
    case V9X_GF108_VS_FMUL:
    case V9X_GF108_VS_FMUL_RZ:
    case V9X_GF108_VS_FMUL_DNZ:
    case V9X_GF108_VS_FMAD:
        if ((a & V9X_GA102_SH_MOD_ABS) != 0ul) {
            a = v9x_gf108_vs_spare(sh, a, 0ul, v9x_gf108_vs_spare_a);
        }
        if ((b & V9X_GA102_SH_MOD_ABS) != 0ul ||
            (step->op != V9X_GF108_VS_FMUL &&
             v9x_gf108_vs_is_long(b, step->imm))) {
            b = v9x_gf108_vs_spare(sh, b, step->imm, v9x_gf108_vs_spare_b);
        }
        /* A number, or |x|, to be added: only where b left the register. */
        if (step->op == V9X_GF108_VS_FMAD &&
            ((c & V9X_GA102_SH_MOD_ABS) != 0ul ||
             v9x_gf108_vs_file(c) == V9X_GA102_SH_FILE_IMM)) {
            if (b == v9x_gf108_vs_spare_b) {
                sh->invalid = 1ul;
            }
            c = v9x_gf108_vs_spare(sh, c, step->imm, v9x_gf108_vs_spare_b);
        }
        break;
    case V9X_GF108_VS_FMIN:
    case V9X_GF108_VS_FMAX:
    case V9X_GF108_VS_FSETP:
        if (v9x_gf108_vs_is_long(b, step->imm)) {
            b = v9x_gf108_vs_spare(sh, b, step->imm, v9x_gf108_vs_spare_b);
        }
        break;
    case V9X_GF108_VS_MUFU:
        if (v9x_gf108_vs_file(a) != V9X_GA102_SH_FILE_R ||
            ((a & V9X_GA102_SH_MOD_ABS) != 0ul &&
             step->more <= V9X_GA102_SH_MUFU_SIN)) {
            a = v9x_gf108_vs_spare(sh, a, step->imm, v9x_gf108_vs_spare_a);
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
    case V9X_GF108_VS_IPA:
        v9x_ga102_sh_ipa(sh, dst, step->at, step->more);
        break;
    case V9X_GF108_VS_IPW:
        v9x_ga102_sh_ipa(sh, dst, step->at, V9X_GA102_SH_IPA_PASS);
        v9x_ga102_sh_fmul_rz(sh, dst, dst, a);
        break;
    case V9X_GF108_VS_KILL:
        v9x_ga102_sh_kill(sh);
        break;
    default:
        sh->invalid = 1ul;
        break;
    }
}

/* name's value, which waits, made in reg. */
static void v9x_gf108_vs_make(struct v9x_ga102_sh *sh, v9x_u32 name,
                              v9x_u32 reg)
{
    const V9X_GF108_VS_STEP *step =
        &v9x_gf108_vs_steps[v9x_gf108_vs_later[name] - 1ul];
    v9x_u32 src[3];

    src[0] = step->src[0];
    src[1] = step->src[1];
    src[2] = step->src[2];
    if (step->op == V9X_GF108_VS_IPW) {
        src[0] = V9X_GA102_SH_R(v9x_gf108_vs_in[v9x_gf108_vs_name(src[0])]);
    }
    v9x_gf108_vs_encode(sh, step, V9X_GA102_SH_R(reg), src);
}

/* The register name is in, fetched now if that was put off or undone. One
 * nothing has written reads as zero. */
static v9x_u32 v9x_gf108_vs_find(struct v9x_ga102_sh *sh, v9x_u32 name)
{
    if (v9x_gf108_vs_in[name] == V9X_GF108_VS_NONE) {
        if (v9x_gf108_vs_later[name] == 0u) {
            return V9X_GA102_SH_RZ;
        }
        v9x_gf108_vs_make(sh, name, v9x_gf108_vs_give(sh, name));
        if (v9x_gf108_vs_pixel == 0ul) {
            v9x_gf108_vs_later[name] = 0u;
        }
    }
    if (v9x_gf108_vs_pixel != 0ul) {
        v9x_gf108_vs_held[v9x_gf108_vs_in[name]] = 1u;
    }
    return V9X_GA102_SH_R(v9x_gf108_vs_in[name]);
}

/* Whether a step can wait for its first reader: it reads no register, or w.
 * w's last reader is then one that waits, which never frees it, so it stays
 * to the end. */
static int v9x_gf108_vs_waits(const V9X_GF108_VS_STEP *step)
{
    return step->guard == V9X_GA102_SH_PT &&
           (step->op == V9X_GF108_VS_ALD || step->op == V9X_GF108_VS_IPA ||
            step->op == V9X_GF108_VS_IPW ||
            (step->op == V9X_GF108_VS_MOV &&
             v9x_gf108_vs_name(step->src[0]) == V9X_GF108_VS_NAMES));
}

/*
 * A fetch. Its coordinates where they are when they are side by side, else in
 * registers taken for it; its result in others than those. The chip would take
 * the same ones, as the 1.x programs on it show (gf108_ps11.c); apart, what a
 * name is in is never two things at once.
 */
static void v9x_gf108_vs_fetch(struct v9x_ga102_sh *sh,
                               const V9X_GF108_VS_STEP *step)
{
    v9x_u32 count = v9x_gf108_vs_coords(step);
    v9x_u32 size = count == 2ul ? 2ul : 4ul;
    v9x_u32 from = v9x_gf108_vs_name(step->src[0]);
    v9x_u32 to = v9x_gf108_vs_name(step->dst);
    v9x_u32 extra = v9x_gf108_vs_name(step->src[1]);
    v9x_u32 extra_at = V9X_GA102_SH_RZ;
    v9x_u32 waiting = 0ul;
    v9x_u32 own = 0ul;
    v9x_u32 at;
    v9x_u32 reg;
    v9x_u32 n;
    int apart;

    if (extra != V9X_GF108_VS_NAMES) {
        extra_at = v9x_gf108_vs_find(sh, extra);
        if (extra_at == V9X_GA102_SH_RZ) {
            sh->invalid = 1ul;      /* a bias nothing has written */
            return;
        }
    }
    for (n = 0ul; n < count; ++n) {
        if (v9x_gf108_vs_in[from + n] == V9X_GF108_VS_NONE) {
            ++waiting;
        } else {
            v9x_gf108_vs_held[v9x_gf108_vs_in[from + n]] = 1u;
        }
    }
    at = v9x_gf108_vs_in[from];
    apart = waiting != 0ul || at % size != 0ul;
    for (n = 1ul; n < count && !apart; ++n) {
        apart = v9x_gf108_vs_in[from + n] != at + n;
    }
    if (apart) {
        at = v9x_gf108_vs_group(sh, size, V9X_GF108_VS_COLOURS);
        for (n = 0ul; n < size; ++n) {
            own |= 1ul << n;
        }
        for (n = 0ul; n < count; ++n) {
            if (v9x_gf108_vs_in[from + n] != V9X_GF108_VS_NONE) {
                v9x_ga102_sh_mov(
                    sh, V9X_GA102_SH_R(at + n),
                    V9X_GA102_SH_R(v9x_gf108_vs_in[from + n]));
            } else if (v9x_gf108_vs_later[from + n] == 0u) {
                v9x_ga102_sh_mov(sh, V9X_GA102_SH_R(at + n),
                                 V9X_GA102_SH_RZ);
            } else {
                v9x_gf108_vs_make(sh, from + n, at + n);
                if ((step->last & (1u << (unsigned)n)) == 0u) {
                    v9x_gf108_vs_in[from + n] = (v9x_u8)(at + n);
                    own &= ~(1ul << n);
                }
            }
        }
    }
    /* What ends here is free once the fetch is encoded: all of it is held. */
    for (n = 0ul; n < count; ++n) {
        if ((step->last & (1u << (unsigned)n)) != 0u) {
            v9x_gf108_vs_release(from + n);
        }
    }
    if ((step->last & V9X_GF108_VS_LAST_EXTRA) != 0u) {
        v9x_gf108_vs_release(extra);
    }
    for (n = 0ul; n < 4ul; ++n) {
        v9x_gf108_vs_release(to + n);
        v9x_gf108_vs_later[to + n] = 0u;
    }
    reg = v9x_gf108_vs_group(sh, 4ul, to < V9X_GF108_VS_COLOURS ?
                                          0ul : V9X_GF108_VS_COLOURS);
    v9x_ga102_sh_tex(sh, V9X_GA102_SH_R(reg), V9X_GA102_SH_R(reg + 2ul),
                     V9X_GA102_SH_R(at), extra_at, 0ul, step->at,
                     (v9x_u32)step->cc >> 4, step->cc & 15u, 0xful, 0ul);
    for (n = 0ul; n < 4ul; ++n) {
        if ((step->more & (1u << (unsigned)n)) != 0u) {
            v9x_gf108_vs_in[to + n] = (v9x_u8)(reg + n);
        } else {
            v9x_gf108_vs_used[reg + n] = 0u;
        }
        if ((own & (1ul << n)) != 0ul) {
            v9x_gf108_vs_used[at + n] = 0u;
        }
    }
}

/* The colour and the depth to where the chip looks for them, as if all were
 * moved at once. */
static void v9x_gf108_vs_outputs(struct v9x_ga102_sh *sh)
{
    v9x_u32 from[V9X_GF108_VS_COLOURS + 1ul];
    v9x_u32 count = V9X_GF108_VS_COLOURS;
    v9x_u32 left;
    v9x_u32 n;
    v9x_u32 k;

    for (n = 0ul; n < V9X_GF108_VS_COLOURS; ++n) {
        from[n] = v9x_gf108_vs_find(sh, n);
    }
    if (v9x_gf108_vs_writer[V9X_GF108_VS_DEPTH] != 0u) {
        from[V9X_GF108_VS_DEPTH_AT] =
            v9x_gf108_vs_find(sh, V9X_GF108_VS_DEPTH);
        ++count;
    }
    for (left = 1ul; left != 0ul;) {
        v9x_u32 stuck = count;

        left = 0ul;
        for (n = 0ul; n < count; ++n) {
            if (from[n] == V9X_GA102_SH_R(n)) {
                continue;
            }
            for (k = 0ul; k < count; ++k) {
                if (k != n && from[k] == V9X_GA102_SH_R(n)) {
                    break;
                }
            }
            if (k != count) {
                stuck = n;      /* another still comes from there */
                continue;
            }
            v9x_ga102_sh_mov(sh, V9X_GA102_SH_R(n), from[n]);
            from[n] = V9X_GA102_SH_R(n);
            left = 1ul;
        }
        if (left == 0ul && stuck != count) {
            /* Only rings are left: one is opened. */
            v9x_ga102_sh_mov(sh, v9x_gf108_vs_spare_a,
                             V9X_GA102_SH_R(stuck));
            for (k = 0ul; k < count; ++k) {
                if (from[k] == V9X_GA102_SH_R(stuck)) {
                    from[k] = v9x_gf108_vs_spare_a;
                }
            }
            left = 1ul;
        }
    }
    if (v9x_gf108_vs_peak < count) {
        v9x_gf108_vs_peak = count;
    }
}

/* The program's list of inputs, made again from those still fetched. */
static void v9x_gf108_vs_header(v9x_u32 *header)
{
    const V9X_GF108_VS_STEP *step;
    v9x_u32 index;
    v9x_u32 n;

    if (v9x_gf108_vs_pixel == 0ul) {
        for (n = 0ul; n < V9X_GF108_VS_HEADER_INPUTS; ++n) {
            header[V9X_GF108_VS_HEADER_INPUT + n] = 0ul;
        }
    } else {
        for (n = 0ul; n < V9X_GF108_VS_PIXEL_INPUTS; ++n) {
            header[V9X_GF108_VS_PIXEL_INPUT + n] = 0ul;
        }
    }
    for (index = 0ul; index < v9x_gf108_vs_count; ++index) {
        step = &v9x_gf108_vs_steps[index];
        if (step->op == V9X_GF108_VS_ALD) {
            v9x_ga102_sph_vertex_in(header, step->at, 1ul);
        } else if ((step->op == V9X_GF108_VS_IPA ||
                    step->op == V9X_GF108_VS_IPW) &&
                   step->at >= V9X_GF108_VS_ATTR_GENERIC) {
            v9x_ga102_sph_pixel_in(header, step->at, 1ul,
                                   step->more == V9X_GA102_SH_IPA_FLAT ?
                                       V9X_GA102_INTERP_FLAT :
                                       V9X_GA102_INTERP_PERSPECTIVE);
        }
    }
}

/* Any other step. */
static void v9x_gf108_vs_plain_step(struct v9x_ga102_sh *sh,
                                    const V9X_GF108_VS_STEP *step)
{
    v9x_u32 src[3];
    v9x_u32 name;
    v9x_u32 dst;
    v9x_u32 n;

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
            v9x_gf108_vs_held[v9x_gf108_vs_in[done]] = 0u;
            v9x_gf108_vs_release(done);
        }
    }
    if (name != V9X_GF108_VS_NAMES) {
        n = v9x_gf108_vs_in[name] != V9X_GF108_VS_NONE ?
                v9x_gf108_vs_in[name] : v9x_gf108_vs_give(sh, name);
        v9x_gf108_vs_later[name] = 0u;
        dst = V9X_GA102_SH_R(n) | (dst & V9X_GA102_SH_MODS);
    }
    v9x_gf108_vs_encode(sh, step, dst, src);
}

/* Everything written down, encoded from the start. */
static void v9x_gf108_vs_encode_all(struct v9x_ga102_sh *sh)
{
    const V9X_GF108_VS_STEP *step;
    v9x_u32 index;
    v9x_u32 name;
    v9x_u32 n;

    sh->count = 0ul;
    sh->registers = 0ul;
    v9x_gf108_vs_peak = 0ul;
    for (n = 0ul; n < V9X_GF108_VS_NAMES; ++n) {
        v9x_gf108_vs_in[n] = V9X_GF108_VS_NONE;
        v9x_gf108_vs_later[n] = 0u;
    }
    for (n = 0ul; n < V9X_GF108_VS_GIVEN; ++n) {
        v9x_gf108_vs_used[n] = 0u;
        v9x_gf108_vs_held[n] = 0u;
    }
    for (index = 0ul; index < v9x_gf108_vs_count; ++index) {
        step = &v9x_gf108_vs_steps[index];
        v9x_gf108_vs_step_at = index;
        if (step->op == 0u) {
            continue;
        }
        if (v9x_gf108_vs_waits(step)) {
            name = v9x_gf108_vs_name(step->dst);
            v9x_gf108_vs_release(name);
            v9x_gf108_vs_later[name] = (v9x_u16)(index + 1ul);
            continue;
        }
        for (n = 0ul; n < V9X_GF108_VS_GIVEN; ++n) {
            v9x_gf108_vs_held[n] = 0u;
        }
        if (step->op == V9X_GF108_VS_TEX) {
            v9x_gf108_vs_fetch(sh, step);
        } else {
            v9x_gf108_vs_plain_step(sh, step);
        }
    }
    if (v9x_gf108_vs_pixel != 0ul) {
        v9x_gf108_vs_step_at = v9x_gf108_vs_count;
        for (n = 0ul; n < V9X_GF108_VS_GIVEN; ++n) {
            v9x_gf108_vs_held[n] = 0u;
        }
        v9x_gf108_vs_outputs(sh);
    }
    v9x_ga102_sh_exit(sh);
}

/*
 * The program's end: everything written down is encoded. header is the
 * program's, whose list of inputs is made again from those still fetched.
 */
static void v9x_gf108_vs_finish(struct v9x_ga102_sh *sh)
{
    if (sh->overflow != 0ul) {
        return;
    }
    v9x_gf108_vs_survey();
    v9x_gf108_vs_header(sh->words - V9X_GA102_SPH_WORDS);
    v9x_gf108_vs_spare_a = V9X_GF108_VS_KEPT_A;
    v9x_gf108_vs_spare_b = V9X_GF108_VS_KEPT_B;
    v9x_gf108_vs_encode_all(sh);
    /* A vertex program stays as it was when it ran on the card. */
    if (v9x_gf108_vs_pixel == 0ul || sh->overflow != 0ul ||
        sh->invalid != 0ul) {
        return;
    }
    v9x_gf108_vs_spare_a = V9X_GA102_SH_R(v9x_gf108_vs_peak);
    v9x_gf108_vs_spare_b = V9X_GA102_SH_R(v9x_gf108_vs_peak + 1ul);
    sh->ended = 0ul;
    v9x_gf108_vs_encode_all(sh);
}

/* ---- What only pixel shaders 3.0 ask for. ---- */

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
#define v9x_ga102_sh_ipa v9x_gf108_vs_ipa
#undef v9x_ga102_sh_tex
#define v9x_ga102_sh_tex(sh, rg, ba, coords, extra, buffer, handle, shape, \
                         lod, mask, live) \
    v9x_gf108_vs_tex(sh, rg, coords, extra, \
                     (handle) - V9X_GA102_PS20_C_HANDLE, shape, lod)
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
#define v9x_ga102_sh_kill v9x_gf108_vs_kill
#undef v9x_ga102_sh_label
#define v9x_ga102_sh_label(sh) v9x_gf108_vs_no_place(sh)
#undef v9x_ga102_sh_branch
#define v9x_ga102_sh_branch(sh) v9x_gf108_vs_no_place(sh)
#undef v9x_ga102_sh_target
#define v9x_ga102_sh_target(sh, branch, label) v9x_gf108_vs_no_tex(sh)

/* The chip keeps no registers for itself. */
#define V9X_GA102_PS20_REGS_KEPT     0ul

#include "../ga102/ga102_ps20.c"
