/*
 * Pixel shaders 1.0 to 1.3 as GA102 pixel programs. See
 * velocity9x\ga102_ps11.h for what a program expects.
 *
 * The rules are the reference interpreter's (d3d_ps11_ref.c), as the other
 * translators keep them: every arithmetic result shifted, then saturated or
 * held to [-1, 1]; a co-issued pair reads its sources before either writes;
 * registers read before they are written read zero.
 *
 * The chip is scalar: each channel is its own instruction. Every channel an
 * instruction writes is computed into a result register first and moved to
 * its destination after, so a destination that is also a source
 * (mul r0, r0.wzyx, ...) and a co-issued pair both read what was there
 * before.
 *
 * Kills come last, from the interpolated coordinates the interpreter tests:
 * a kill changes no value, and keeping it after every fetch leaves the
 * fetches' derivatives with whole quads.
 *
 * Registers. A fetch wants its x and y, and each pair of its results, in an
 * even register and the next, which every stage's four are:
 *
 *   R0-R3    r0 (the colour result)
 *   R4-R7    r1; R5 at the end the depth result
 *   R8-R23   t0-t3
 *   R24-R31  v0, v1
 *   R32-R47  coordinate sets 0-3, x y z w
 *   R48      w;  R49 an intermediate
 *   R50, R51 the texm3x3 and texm3x2 rows' first dot products
 *   R52-R55  an instruction's result channels
 *   R56-R59  a co-issued second instruction's
 *   R60-R62  a modified source, one a source slot
 *   R63      texm3x2depth's result until the end
 */
#include "velocity9x/ga102_ps11.h"
#include "velocity9x/ga102_shader.h"

#define V9X_GA102_PS11_R_R           0ul
#ifndef V9X_GA102_PS11_R_DEPTH_OUT        /* gf108_d3d.h has its own */
#define V9X_GA102_PS11_R_DEPTH_OUT   5ul
#endif
#define V9X_GA102_PS11_R_T           8ul
#define V9X_GA102_PS11_R_V           24ul
#define V9X_GA102_PS11_R_TC          32ul
#define V9X_GA102_PS11_R_W           48ul
#define V9X_GA102_PS11_R_WORK        49ul
#define V9X_GA102_PS11_R_PAD         50ul
#define V9X_GA102_PS11_R_RESULT      52ul
#define V9X_GA102_PS11_R_RESULT2     56ul
#define V9X_GA102_PS11_R_SOURCE      60ul
#ifndef V9X_GA102_PS11_R_DEPTH            /* gf108_d3d.h has its own */
#define V9X_GA102_PS11_R_DEPTH       63ul
#endif

#define V9X_GA102_PS11_STAGES        4ul
/* The varying whose reciprocal is w. */
#define V9X_GA102_PS11_ATTR_W        0x07cul
/* The predicate the selects and kills use. */
#define V9X_GA102_PS11_PRED          0ul
/* As ga102_d3d.c's programs: two registers over those named. */
#ifndef V9X_GA102_PS11_REGS_KEPT
#define V9X_GA102_PS11_REGS_KEPT     2ul
#endif

/* Floats' bits. */
#define V9X_GA102_PS11_HALF          0x3f000000ul
#define V9X_GA102_PS11_MINUS_HALF    0xbf000000ul
#define V9X_GA102_PS11_ONE           0x3f800000ul
#define V9X_GA102_PS11_MINUS_ONE     0xbf800000ul
#define V9X_GA102_PS11_TWO           0x40000000ul
#define V9X_GA102_PS11_FOUR          0x40800000ul

#define R(n)    V9X_GA102_SH_R(n)
#define RZ      V9X_GA102_SH_RZ
#define IMM     V9X_GA102_SH_IMM
#define NEG(x)  V9X_GA102_SH_NEG(x)
#define ABS(x)  V9X_GA102_SH_ABS(x)
#define SAT(x)  V9X_GA102_SH_SAT(x)
#define C(word) V9X_GA102_SH_C(0ul, (word) * 4ul)

typedef struct v9x_ga102_ps11_gen {
    struct v9x_ga102_sh sh;
    const struct v9x_ga102_ps11_desc *desc;
    v9x_u32 pads;           /* texm3x3pad and texm3x2pad rows so far */
    v9x_u32 kill_stages;    /* bit N: texkill on stage N */
    v9x_u32 depth;          /* texm3x2depth ran */
    v9x_u32 unsupported;
} V9X_GA102_PS11_GEN;

typedef union v9x_ga102_ps11_float {
    float f;
    v9x_u32 bits;
} V9X_GA102_PS11_FLOAT;

static v9x_u32 v9x_ga102_ps11_bits(float value)
{
    V9X_GA102_PS11_FLOAT u;

    u.f = value;
    return u.bits;
}

/* A constant's bits, held to [-1, 1]; not a number becomes -1, as in the
 * interpreter. */
static v9x_u32 v9x_ga102_ps11_clamped(float value)
{
    if (!(value > -1.0f)) {
        return V9X_GA102_PS11_MINUS_ONE;
    }
    return value > 1.0f ? V9X_GA102_PS11_ONE : v9x_ga102_ps11_bits(value);
}

void v9x_ga102_ps11_constants(const V9X_PS11_PROGRAM *shader,
                              const V9X_PS11_ENV *env,
                              v9x_u32 out[V9X_GA102_PS11_C_WORDS])
{
    V9X_GA102_PS11_FLOAT def;
    v9x_u32 reg;
    v9x_u32 c;

    for (c = 0ul; c < V9X_GA102_PS11_C_WORDS; ++c) {
        out[c] = 0ul;
    }
    for (reg = 0ul; reg < 8ul; ++reg) {
        for (c = 0ul; c < 4ul; ++c) {
            def.bits = shader->def[reg][c];
            out[V9X_GA102_PS11_C_CONST + reg * 4ul + c] =
                v9x_ga102_ps11_clamped(
                    (shader->def_mask & (1ul << reg)) != 0ul ?
                        def.f : env->c[reg][c]);
        }
    }
    for (reg = 0ul; reg < V9X_GA102_PS11_STAGES; ++reg) {
        for (c = 0ul; c < 4ul; ++c) {
            out[V9X_GA102_PS11_C_BUMP + reg * 4ul + c] =
                v9x_ga102_ps11_bits(env->bump[reg][c]);
        }
        for (c = 0ul; c < 2ul; ++c) {
            out[V9X_GA102_PS11_C_LUMINANCE + reg * 2ul + c] =
                v9x_ga102_ps11_bits(env->luminance[reg][c]);
        }
    }
}

/* ---- Instructions with an immediate second source. ---- */

static void v9x_ga102_ps11_load(V9X_GA102_PS11_GEN *gen, v9x_u32 dst,
                                v9x_u32 bits)
{
    v9x_ga102_sh_imm(&gen->sh, bits);
    v9x_ga102_sh_mov(&gen->sh, dst, IMM);
}

static void v9x_ga102_ps11_add(V9X_GA102_PS11_GEN *gen, v9x_u32 dst,
                               v9x_u32 a, v9x_u32 bits)
{
    v9x_ga102_sh_imm(&gen->sh, bits);
    v9x_ga102_sh_fadd(&gen->sh, dst, a, IMM);
}

/*
 * Source channel c of src, swizzled and modified, as a register: the
 * shader register itself when there is nothing to do, else scratch register
 * R_SOURCE + slot. The expansions round as the interpreter's expressions
 * do: x + x is exact, so x + x then - 1 is 2x - 1.
 */
static v9x_u32 v9x_ga102_ps11_source(V9X_GA102_PS11_GEN *gen,
                                     const V9X_PS11_SRC *src, v9x_u32 c,
                                     v9x_u32 slot)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 lane = 4ul * src->reg + (((v9x_u32)src->swizzle >> (2u * c)) &
                                     3ul);
    v9x_u32 scratch = R(V9X_GA102_PS11_R_SOURCE + slot);
    v9x_u32 x;

    switch (src->file) {
    case V9X_PS11_FILE_TEMP:
        x = R(V9X_GA102_PS11_R_R + lane);
        break;
    case V9X_PS11_FILE_INPUT:
        x = R(V9X_GA102_PS11_R_V + lane);
        break;
    case V9X_PS11_FILE_CONST:
        v9x_ga102_sh_mov(sh, scratch, C(V9X_GA102_PS11_C_CONST + lane));
        x = scratch;
        break;
    default:
        x = R(V9X_GA102_PS11_R_T + lane);
        break;
    }
    switch (src->mod) {
    case V9X_PS11_SRC_NEG:
        v9x_ga102_sh_fadd(sh, scratch, NEG(x), RZ);
        return scratch;
    case V9X_PS11_SRC_BIAS:
        v9x_ga102_ps11_add(gen, scratch, x, V9X_GA102_PS11_MINUS_HALF);
        return scratch;
    case V9X_PS11_SRC_BIASNEG:
        v9x_ga102_ps11_add(gen, scratch, NEG(x), V9X_GA102_PS11_HALF);
        return scratch;
    case V9X_PS11_SRC_SIGN:
        v9x_ga102_sh_fadd(sh, scratch, x, x);
        v9x_ga102_ps11_add(gen, scratch, scratch, V9X_GA102_PS11_MINUS_ONE);
        return scratch;
    case V9X_PS11_SRC_SIGNNEG:
        v9x_ga102_sh_fadd(sh, scratch, x, x);
        v9x_ga102_ps11_add(gen, scratch, NEG(scratch), V9X_GA102_PS11_ONE);
        return scratch;
    case V9X_PS11_SRC_COMP:
        v9x_ga102_ps11_add(gen, scratch, NEG(x), V9X_GA102_PS11_ONE);
        return scratch;
    default:
        return x;
    }
}

/* The interpreter's finish: shifted, then saturated or held to [-1, 1]. */
static void v9x_ga102_ps11_finish(V9X_GA102_PS11_GEN *gen,
                                  const V9X_PS11_INST *inst, v9x_u32 reg)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 to = inst->saturate != 0u ? SAT(reg) : reg;

    if (inst->shift != 0l) {
        v9x_ga102_sh_imm(sh, inst->shift == 1l ? V9X_GA102_PS11_TWO :
                             inst->shift == 2l ? V9X_GA102_PS11_FOUR :
                                                 V9X_GA102_PS11_HALF);
        v9x_ga102_sh_fmul(sh, to, reg, IMM);
    } else if (inst->saturate != 0u) {
        v9x_ga102_sh_fadd(sh, to, reg, RZ);
    }
    if (inst->saturate != 0u) {
        return;
    }
    v9x_ga102_sh_imm(sh, V9X_GA102_PS11_MINUS_ONE);
    v9x_ga102_sh_fmax(sh, reg, reg, IMM);
    v9x_ga102_sh_imm(sh, V9X_GA102_PS11_ONE);
    v9x_ga102_sh_fmin(sh, reg, reg, IMM);
}

/* out = a compared with the bits ? b : d. */
static void v9x_ga102_ps11_choose(V9X_GA102_PS11_GEN *gen, v9x_u32 out,
                                  v9x_u32 a, v9x_u32 cc, v9x_u32 bits,
                                  v9x_u32 b, v9x_u32 d)
{
    v9x_ga102_sh_imm(&gen->sh, bits);
    v9x_ga102_sh_fsetp(&gen->sh, V9X_GA102_PS11_PRED, cc, a, IMM);
    v9x_ga102_sh_sel(&gen->sh, out, b, d, V9X_GA102_PS11_PRED);
}

/* An arithmetic instruction's written channels into result + c. */
static void v9x_ga102_ps11_arithmetic(V9X_GA102_PS11_GEN *gen,
                                      const V9X_PS11_INST *inst,
                                      v9x_u32 result)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS11_R_WORK);
    v9x_u32 count;
    v9x_u32 out;
    v9x_u32 c;
    v9x_u32 a;
    v9x_u32 b;
    v9x_u32 d;

    if (inst->op == V9X_PS11_DP3 || inst->op == V9X_PS11_DP4) {
        count = inst->op == V9X_PS11_DP4 ? 4ul : 3ul;
        for (c = 0ul; c < count; ++c) {
            a = v9x_ga102_ps11_source(gen, &inst->src[0], c, 0ul);
            b = v9x_ga102_ps11_source(gen, &inst->src[1], c, 1ul);
            if (c == 0ul) {
                v9x_ga102_sh_fmul(sh, work, a, b);
            } else {
                v9x_ga102_sh_fmad(sh, work, a, b, work);
            }
        }
        v9x_ga102_ps11_finish(gen, inst, work);
        for (c = 0ul; c < 4ul; ++c) {
            if ((inst->dst_mask & (1u << c)) != 0u) {
                v9x_ga102_sh_mov(sh, R(result + c), work);
            }
        }
        return;
    }

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst_mask & (1u << c)) == 0u) {
            continue;
        }
        out = R(result + c);
        a = v9x_ga102_ps11_source(gen, &inst->src[0], c, 0ul);
        b = inst->sources > 1u
                ? v9x_ga102_ps11_source(gen, &inst->src[1], c, 1ul) : a;
        d = inst->sources > 2u
                ? v9x_ga102_ps11_source(gen, &inst->src[2], c, 2ul) : a;
        switch (inst->op) {
        case V9X_PS11_ADD:
            v9x_ga102_sh_fadd(sh, out, a, b);
            break;
        case V9X_PS11_SUB:
            v9x_ga102_sh_fadd(sh, out, a, NEG(b));
            break;
        case V9X_PS11_MUL:
            v9x_ga102_sh_fmul(sh, out, a, b);
            break;
        case V9X_PS11_MAD:
            v9x_ga102_sh_fmad(sh, out, a, b, d);
            break;
        case V9X_PS11_LRP:
            /* a b + (1 - a) d as a (b - d) + d. */
            v9x_ga102_sh_fadd(sh, work, b, NEG(d));
            v9x_ga102_sh_fmad(sh, out, a, work, d);
            break;
        case V9X_PS11_CND:
            v9x_ga102_ps11_choose(gen, out, a, V9X_GA102_SH_CC_GT,
                                  V9X_GA102_PS11_HALF, b, d);
            break;
        case V9X_PS11_CMP:
            v9x_ga102_ps11_choose(gen, out, a, V9X_GA102_SH_CC_GE, 0ul, b, d);
            break;
        default:                /* MOV */
            v9x_ga102_sh_mov(sh, out, a);
            break;
        }
        v9x_ga102_ps11_finish(gen, inst, out);
    }
}

static void v9x_ga102_ps11_write(V9X_GA102_PS11_GEN *gen,
                                 const V9X_PS11_INST *inst, v9x_u32 result)
{
    v9x_u32 base = (inst->dst_file == V9X_PS11_FILE_TEMP ?
                    V9X_GA102_PS11_R_R : V9X_GA102_PS11_R_T) +
                   4ul * inst->dst_reg;
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst_mask & (1u << c)) != 0u) {
            v9x_ga102_sh_mov(&gen->sh, R(base + c), R(result + c));
        }
    }
}

/* t, t + 1 = stage's u and v, over w when the stage is projected. */
static void v9x_ga102_ps11_uv(V9X_GA102_PS11_GEN *gen, v9x_u32 stage,
                              v9x_u32 t)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 tc = V9X_GA102_PS11_R_TC + 4ul * stage;
    v9x_u32 work = R(V9X_GA102_PS11_R_WORK);

    if ((gen->desc->projected & (1ul << stage)) != 0ul) {
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP, R(tc + 3ul));
        v9x_ga102_sh_fmul(sh, R(t), R(tc), work);
        v9x_ga102_sh_fmul(sh, R(t + 1ul), R(tc + 1ul), work);
        return;
    }
    v9x_ga102_sh_mov(sh, R(t), R(tc));
    v9x_ga102_sh_mov(sh, R(t + 1ul), R(tc + 1ul));
}

/*
 * A lookup on stage with count coordinates already in t onwards. A cube's
 * direction is divided by its largest magnitude first, as the interpreter
 * says a sampler wants it: the GeForce 210's does not divide by itself
 * (docs\decisions\2026-11-25-gt218-cube-maps.md) and this one is not
 * measured. Where it does, dividing once more changes nothing.
 */
static void v9x_ga102_ps11_lookup(V9X_GA102_PS11_GEN *gen, v9x_u32 stage,
                                  v9x_u32 count, v9x_u32 t)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 cube = gen->desc->cube & (1ul << stage);
    v9x_u32 work = R(V9X_GA102_PS11_R_WORK);
    v9x_u32 shape = V9X_GA102_SH_TEX_2D;
    v9x_u32 c;

    if ((gen->desc->unbound & (1ul << stage)) != 0ul) {
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_sh_mov(sh, R(t + c), RZ);
        }
        v9x_ga102_ps11_load(gen, R(t + 3ul), V9X_GA102_PS11_ONE);
        return;
    }
    if (cube != 0ul) {
        v9x_ga102_sh_fmax(sh, work, ABS(R(t)), ABS(R(t + 1ul)));
        v9x_ga102_sh_fmax(sh, work, work, ABS(R(t + 2ul)));
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP, work);
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_sh_fmul(sh, R(t + c), R(t + c), work);
        }
        shape = V9X_GA102_SH_TEX_CUBE;
    } else if (count == 3ul) {
        shape = V9X_GA102_SH_TEX_3D;
    }
    /* live clear: a later fetch may take its coordinates, and so its level
     * of detail, from this one. */
    v9x_ga102_sh_tex(sh, R(t), R(t + 2ul), R(t), RZ, 0ul,
                     V9X_GA102_PS11_C_HANDLE + stage, shape,
                     V9X_GA102_SH_LOD_AUTO, 0xful, 0ul);
}

/* dst = the stage's coordinates . src's first three channels. */
static void v9x_ga102_ps11_dot(V9X_GA102_PS11_GEN *gen, v9x_u32 stage,
                               const V9X_PS11_SRC *src, v9x_u32 dst)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 tc = V9X_GA102_PS11_R_TC + 4ul * stage;
    v9x_u32 n[3];
    v9x_u32 c;

    for (c = 0ul; c < 3ul; ++c) {
        n[c] = v9x_ga102_ps11_source(gen, src, c, c);
    }
    v9x_ga102_sh_fmul(sh, dst, R(tc), n[0]);
    v9x_ga102_sh_fmad(sh, dst, R(tc + 1ul), n[1], dst);
    v9x_ga102_sh_fmad(sh, dst, R(tc + 2ul), n[2], dst);
}

/* texbem and texbeml: the coordinates moved by the source's du and dv
 * through the stage's matrix, then the colour times the luminance. */
static void v9x_ga102_ps11_bump(V9X_GA102_PS11_GEN *gen,
                                const V9X_PS11_INST *inst, v9x_u32 stage,
                                v9x_u32 t)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 bump = V9X_GA102_PS11_C_BUMP + 4ul * stage;
    v9x_u32 lum = V9X_GA102_PS11_C_LUMINANCE + 2ul * stage;
    v9x_u32 work = R(V9X_GA102_PS11_R_WORK);
    v9x_u32 du;
    v9x_u32 dv;
    v9x_u32 c;

    if ((gen->desc->cube & (1ul << stage)) != 0ul) {
        gen->unsupported = 1ul;
        return;
    }
    du = v9x_ga102_ps11_source(gen, &inst->src[0], 0ul, 0ul);
    dv = v9x_ga102_ps11_source(gen, &inst->src[0], 1ul, 1ul);
    v9x_ga102_ps11_uv(gen, stage, t);
    /* u + m00 du + m10 dv, v + m01 du + m11 dv, in that order. */
    for (c = 0ul; c < 2ul; ++c) {
        v9x_ga102_sh_fmad(sh, R(t + c), du, C(bump + c), R(t + c));
        v9x_ga102_sh_fmad(sh, R(t + c), dv, C(bump + 2ul + c), R(t + c));
    }
    v9x_ga102_ps11_lookup(gen, stage, 2ul, t);
    if (inst->op != V9X_PS11_TEXBEML) {
        return;
    }
    du = v9x_ga102_ps11_source(gen, &inst->src[0], 2ul, 2ul);
    v9x_ga102_sh_fmul(sh, work, du, C(lum));
    v9x_ga102_sh_fadd(sh, work, work, C(lum + 1ul));
    for (c = 0ul; c < 3ul; ++c) {
        v9x_ga102_sh_fmul(sh, R(t + c), R(t + c), work);
    }
}

/* texm3x2depth: the pad row over this one, 1 where this is 0, held to
 * [0, 1]. */
static void v9x_ga102_ps11_depth(V9X_GA102_PS11_GEN *gen,
                                 const V9X_PS11_INST *inst, v9x_u32 stage)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 depth = R(V9X_GA102_PS11_R_DEPTH);
    v9x_u32 work = R(V9X_GA102_PS11_R_WORK);

    v9x_ga102_ps11_dot(gen, stage, &inst->src[0], work);
    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS11_PRED, V9X_GA102_SH_CC_NEU, work,
                       RZ);
    v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP, work);
    v9x_ga102_sh_fmul(sh, SAT(depth), R(V9X_GA102_PS11_R_PAD), work);
    v9x_ga102_sh_imm(sh, V9X_GA102_PS11_ONE);
    v9x_ga102_sh_sel(sh, depth, depth, IMM, V9X_GA102_PS11_PRED);
    gen->pads = 0ul;
    gen->depth = 1ul;
}

/* The third row of a texm3x3, then its lookup with the three dots N, or
 * with the reflection R = 2 (N.E) / (N.N) N - E. */
static void v9x_ga102_ps11_matrix(V9X_GA102_PS11_GEN *gen,
                                  const V9X_PS11_INST *inst, v9x_u32 stage,
                                  v9x_u32 t)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS11_R_WORK);
    v9x_u32 nn = R(V9X_GA102_PS11_R_PAD);
    v9x_u32 e[3];
    v9x_u32 c;

    v9x_ga102_ps11_dot(gen, stage, &inst->src[0], R(t + 2ul));
    v9x_ga102_sh_mov(sh, R(t), R(V9X_GA102_PS11_R_PAD));
    v9x_ga102_sh_mov(sh, R(t + 1ul), R(V9X_GA102_PS11_R_PAD + 1ul));
    gen->pads = 0ul;
    if (inst->op == V9X_PS11_TEXM3X3) {
        v9x_ga102_ps11_load(gen, R(t + 3ul), V9X_GA102_PS11_ONE);
        return;
    }
    if (inst->op == V9X_PS11_TEXM3X3TEX) {
        v9x_ga102_ps11_lookup(gen, stage, 3ul, t);
        return;
    }
    for (c = 0ul; c < 3ul; ++c) {
        if (inst->op == V9X_PS11_TEXM3X3VSPEC) {
            /* The w of the three rows' coordinate sets. */
            e[c] = R(V9X_GA102_PS11_R_TC + 4ul * (stage - 2ul + c) + 3ul);
        } else {
            e[c] = R(V9X_GA102_PS11_R_SOURCE + c);
            v9x_ga102_sh_mov(sh, e[c], C(V9X_GA102_PS11_C_CONST +
                                         4ul * inst->src[1].reg + c));
        }
    }
    v9x_ga102_sh_fmul(sh, work, R(t), e[0]);
    v9x_ga102_sh_fmad(sh, work, R(t + 1ul), e[1], work);
    v9x_ga102_sh_fmad(sh, work, R(t + 2ul), e[2], work);
    v9x_ga102_sh_fmul(sh, nn, R(t), R(t));
    v9x_ga102_sh_fmad(sh, nn, R(t + 1ul), R(t + 1ul), nn);
    v9x_ga102_sh_fmad(sh, nn, R(t + 2ul), R(t + 2ul), nn);
    v9x_ga102_sh_mufu(sh, nn, V9X_GA102_SH_MUFU_RCP, nn);
    v9x_ga102_sh_fadd(sh, work, work, work);
    v9x_ga102_sh_fmul(sh, work, work, nn);
    for (c = 0ul; c < 3ul; ++c) {
        v9x_ga102_sh_fmad(sh, R(t + c), work, R(t + c), NEG(e[c]));
    }
    v9x_ga102_ps11_lookup(gen, stage, 3ul, t);
}

static void v9x_ga102_ps11_texture(V9X_GA102_PS11_GEN *gen,
                                   const V9X_PS11_INST *inst)
{
    /* Which of the source's channels a texreg2 lookup takes: a and r, g
     * and b, or r and g; the third, b, for a cube. */
    static const v9x_u8 from[3][3] = {
        { 3u, 0u, 2u }, { 1u, 2u, 2u }, { 0u, 1u, 2u }
    };
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 stage = inst->dst_reg;
    v9x_u32 t = V9X_GA102_PS11_R_T + 4ul * stage;
    v9x_u32 tc = V9X_GA102_PS11_R_TC + 4ul * stage;
    v9x_u32 cube = gen->desc->cube & (1ul << stage);
    v9x_u32 which;
    v9x_u32 c;

    switch (inst->op) {
    case V9X_PS11_TEX:
        if (cube != 0ul) {
            for (c = 0ul; c < 3ul; ++c) {
                v9x_ga102_sh_mov(sh, R(t + c), R(tc + c));
            }
        } else {
            v9x_ga102_ps11_uv(gen, stage, t);
        }
        v9x_ga102_ps11_lookup(gen, stage, 2ul, t);
        return;

    case V9X_PS11_TEXCOORD:
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_sh_fadd(sh, SAT(R(t + c)), R(tc + c), RZ);
        }
        v9x_ga102_ps11_load(gen, R(t + 3ul), V9X_GA102_PS11_ONE);
        return;

    case V9X_PS11_TEXKILL:
        gen->kill_stages |= 1ul << stage;
        return;

    case V9X_PS11_TEXBEM:
    case V9X_PS11_TEXBEML:
        v9x_ga102_ps11_bump(gen, inst, stage, t);
        return;

    case V9X_PS11_TEXREG2AR:
    case V9X_PS11_TEXREG2GB:
    case V9X_PS11_TEXREG2RGB:
        which = inst->op == V9X_PS11_TEXREG2AR ? 0ul :
                inst->op == V9X_PS11_TEXREG2GB ? 1ul : 2ul;
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_sh_mov(sh, R(t + c),
                             v9x_ga102_ps11_source(gen, &inst->src[0],
                                                   from[which][c], c));
        }
        v9x_ga102_ps11_lookup(gen, stage, 2ul, t);
        return;

    case V9X_PS11_TEXDP3:
        v9x_ga102_ps11_dot(gen, stage, &inst->src[0], R(t));
        for (c = 1ul; c < 4ul; ++c) {
            v9x_ga102_sh_mov(sh, R(t + c), R(t));
        }
        return;

    case V9X_PS11_TEXDP3TEX:
        v9x_ga102_ps11_dot(gen, stage, &inst->src[0], R(t));
        v9x_ga102_sh_mov(sh, R(t + 1ul), RZ);
        v9x_ga102_sh_mov(sh, R(t + 2ul), RZ);
        v9x_ga102_ps11_lookup(gen, stage, 2ul, t);
        return;

    case V9X_PS11_TEXM3X2PAD:
    case V9X_PS11_TEXM3X3PAD:
        v9x_ga102_ps11_dot(gen, stage, &inst->src[0],
                           R(V9X_GA102_PS11_R_PAD + (gen->pads & 1ul)));
        ++gen->pads;
        return;

    case V9X_PS11_TEXM3X2TEX:
        v9x_ga102_ps11_dot(gen, stage, &inst->src[0], R(t + 1ul));
        v9x_ga102_sh_mov(sh, R(t), R(V9X_GA102_PS11_R_PAD));
        v9x_ga102_sh_mov(sh, R(t + 2ul), RZ);
        gen->pads = 0ul;
        v9x_ga102_ps11_lookup(gen, stage, 2ul, t);
        return;

    case V9X_PS11_TEXM3X2DEPTH:
        v9x_ga102_ps11_depth(gen, inst, stage);
        return;

    default:
        v9x_ga102_ps11_matrix(gen, inst, stage, t);
        return;
    }
}

/* Coordinate sets the program reads, and stages a texture instruction
 * writes. texm3x3vspec's other two sets are its pad rows' own. */
static void v9x_ga102_ps11_scan(const V9X_PS11_PROGRAM *shader,
                                v9x_u32 *coords, v9x_u32 *written)
{
    v9x_u32 i;

    *coords = 0ul;
    *written = 0ul;
    for (i = 0ul; i < shader->count; ++i) {
        const V9X_PS11_INST *inst = &shader->inst[i];

        if (!V9X_PS11_IS_TEXTURE(inst->op)) {
            continue;
        }
        *coords |= 1ul << inst->dst_reg;
        switch (inst->op) {
        case V9X_PS11_TEXKILL:
        case V9X_PS11_TEXM3X2PAD:
        case V9X_PS11_TEXM3X3PAD:
        case V9X_PS11_TEXM3X2DEPTH:
            break;
        default:
            *written |= 1ul << inst->dst_reg;
            break;
        }
    }
}

/* Every varying the program reads, first over w and all together so that
 * none waits for another, then times w. */
static void v9x_ga102_ps11_inputs(V9X_GA102_PS11_GEN *gen, v9x_u32 *header,
                                  v9x_u32 sets)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 w = R(V9X_GA102_PS11_R_W);
    v9x_u32 reg;
    v9x_u32 set;
    v9x_u32 c;
    /* The colours' eight, less the fog factor's. */
    v9x_u32 flat = gen->desc->flat != 0ul ? 7ul : 0ul;

    v9x_ga102_sh_ipa(sh, w, V9X_GA102_PS11_ATTR_W, V9X_GA102_SH_IPA_PASS);
    v9x_ga102_sh_mufu(sh, w, V9X_GA102_SH_MUFU_RCP, w);
    /* v0, v1 and the four coordinate sets lie in this order both as
     * registers and as varyings. */
    for (set = 0ul; set < 2ul + V9X_GA102_PS11_STAGES; ++set) {
        if ((sets & (1ul << set)) == 0ul) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            v9x_ga102_sph_pixel_in(header,
                                   V9X_GA102_ATTR_GENERIC(set) + 4ul * c, 1ul,
                                   4ul * set + c < flat ?
                                       V9X_GA102_INTERP_FLAT :
                                       V9X_GA102_INTERP_PERSPECTIVE);
            v9x_ga102_sh_ipa(sh, R(V9X_GA102_PS11_R_V + 4ul * set + c),
                             V9X_GA102_ATTR_GENERIC(set) + 4ul * c,
                             4ul * set + c < flat ? V9X_GA102_SH_IPA_FLAT :
                                                    V9X_GA102_SH_IPA_PASS);
        }
    }
    for (set = 0ul; set < 2ul + V9X_GA102_PS11_STAGES; ++set) {
        for (c = 0ul; c < 4ul && (sets & (1ul << set)) != 0ul; ++c) {
            reg = R(V9X_GA102_PS11_R_V + 4ul * set + c);
            /* A flat one is a corner's own value, not over w. */
            if (4ul * set + c >= flat) {
                v9x_ga102_sh_fmul_rz(sh, reg, reg, w);
            }
        }
    }
}

/* After the shader: the kills, the fog and the depth. */
static void v9x_ga102_ps11_outputs(V9X_GA102_PS11_GEN *gen)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 factor = R(V9X_GA102_PS11_R_V + 7ul);
    v9x_u32 stage;
    v9x_u32 c;

    /* texkill: any of the stage's x, y, z below zero. */
    for (stage = 0ul; stage < V9X_GA102_PS11_STAGES; ++stage) {
        for (c = 0ul; c < 3ul &&
             (gen->kill_stages & (1ul << stage)) != 0ul; ++c) {
            v9x_ga102_sh_fsetp(sh, V9X_GA102_PS11_PRED, V9X_GA102_SH_CC_LT,
                               R(V9X_GA102_PS11_R_TC + 4ul * stage + c), RZ);
            v9x_ga102_sh_predicate(sh, V9X_GA102_PS11_PRED);
            v9x_ga102_sh_kill(sh);
        }
    }
    /* r0 clamped, then its colour towards the fog's by v1.w. */
    if (gen->desc->fog != 0ul) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_ga102_sh_fadd(sh, SAT(R(c)), R(c), RZ);
        }
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_sh_fadd(sh, R(c), R(c),
                              NEG(C(V9X_GA102_PS11_C_FOG + c)));
            v9x_ga102_sh_fmad(sh, R(c), R(c), factor,
                              C(V9X_GA102_PS11_C_FOG + c));
        }
    }
    if (gen->depth != 0ul) {
        v9x_ga102_sh_mov(sh, R(V9X_GA102_PS11_R_DEPTH_OUT),
                         R(V9X_GA102_PS11_R_DEPTH));
    }
}

v9x_status v9x_ga102_ps11_build(v9x_u32 *words, v9x_u32 max,
                                const V9X_PS11_PROGRAM *shader,
                                const struct v9x_ga102_ps11_desc *desc,
                                struct v9x_ga102_program *program)
{
    /* Static: the encoder's tables are large and HAL stacks small. Builds
     * run one at a time, under the Win16 lock. */
    static V9X_GA102_PS11_GEN gen;
    const V9X_PS11_INST *inst;
    v9x_u32 coords;
    v9x_u32 written;
    v9x_u32 i;

    if (max < V9X_GA102_SPH_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    v9x_ga102_sph_init(words, V9X_GA102_SPH_PIXEL);
    v9x_ga102_sph_pixel_colour(words);
    v9x_ga102_sh_init(&gen.sh, words + V9X_GA102_SPH_WORDS,
                      max - V9X_GA102_SPH_WORDS);
    gen.desc = desc;
    gen.pads = 0ul;
    gen.kill_stages = 0ul;
    gen.depth = 0ul;
    gen.unsupported = 0ul;

    v9x_ga102_ps11_scan(shader, &coords, &written);
    v9x_ga102_ps11_inputs(&gen, words,
                          (shader->inputs & 3ul) | (coords << 2) |
                              (desc->fog != 0ul ? 2ul : 0ul));
    /* r0, r1 and the stages no texture instruction writes read zero. */
    for (i = 0ul; i < 4ul * (2ul + V9X_GA102_PS11_STAGES); ++i) {
        if (i < 8ul || (written & (1ul << (i / 4ul - 2ul))) == 0ul) {
            v9x_ga102_sh_mov(&gen.sh, R(i), RZ);
        }
    }

    for (i = 0ul; i < shader->count; ++i) {
        inst = &shader->inst[i];
        if (inst->op == V9X_PS11_NOP) {
            continue;
        }
        if (V9X_PS11_IS_TEXTURE(inst->op)) {
            v9x_ga102_ps11_texture(&gen, inst);
            continue;
        }
        v9x_ga102_ps11_arithmetic(&gen, inst, V9X_GA102_PS11_R_RESULT);
        if (i + 1ul < shader->count && inst[1].coissue != 0u) {
            v9x_ga102_ps11_arithmetic(&gen, inst + 1,
                                      V9X_GA102_PS11_R_RESULT2);
            v9x_ga102_ps11_write(&gen, inst + 1, V9X_GA102_PS11_R_RESULT2);
            ++i;
        }
        v9x_ga102_ps11_write(&gen, inst, V9X_GA102_PS11_R_RESULT);
    }
    v9x_ga102_ps11_outputs(&gen);
    v9x_ga102_sh_exit(&gen.sh);

    if (gen.kill_stages != 0ul) {
        v9x_ga102_sph_pixel_kill(words);
    }
    if (gen.depth != 0ul) {
        v9x_ga102_sph_pixel_depth(words);
    }
    if (gen.unsupported != 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (gen.sh.overflow != 0ul) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    if (gen.sh.invalid != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    program->words = V9X_GA102_SPH_WORDS + gen.sh.count;
    program->registers = gen.sh.registers + V9X_GA102_PS11_REGS_KEPT;
    return V9X_STATUS_OK;
}
