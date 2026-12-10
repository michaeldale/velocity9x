/*
 * Gen7.5 kernels for pixel shaders 2.0; intel_hsw_ps20.h says what they
 * expect, write and refuse. Every rule of the shader is the shared
 * reference interpreter's (src\display32\d3d\d3d_shader9_ref.c), and
 * tests\host\test_intel_hsw_ps20.c holds each kernel to it in the host EU
 * model. The emission follows hsw_ps11.c: SIMD8 Align1 float, one
 * register a channel, each instruction computed into result registers
 * and then written under its mask, so a source that names the
 * destination reads the value from before.
 *
 * Register map:
 *   g40-g87   r0-r11
 *   g88-g91   an instruction's results before they are written
 *   g92-g95   sources: an input interpolated, or a value made a register
 *   g96-g98   work                 g99       an immediate made a register
 *   g100-g102 sampler payload u v r
 *   g103      the smallest texkill coordinate so far
 *   g104      the fog factor
 *   g106-g109 a sampler's answer
 *   g112-g115 oC0, the colour written (an EOT send's payload must be in
 *             g112-g127)
 *
 * Inputs are interpolated where they are read, not up front: ten
 * attributes of four components would take forty registers the
 * temporaries need (each pln is one instruction).
 */
#include "velocity9x/intel_hsw_eu.h"
#include "velocity9x/intel_hsw_ps20.h"

#define V9X_HSW_PS20_G_BARY    ((v9x_u8)2u)
#define V9X_HSW_PS20_G_R       ((v9x_u8)40u)
#define V9X_HSW_PS20_G_RESULT  ((v9x_u8)88u)
#define V9X_HSW_PS20_G_SOURCE  ((v9x_u8)92u)
#define V9X_HSW_PS20_G_WORK    ((v9x_u8)96u)
#define V9X_HSW_PS20_G_WORK2   ((v9x_u8)97u)
#define V9X_HSW_PS20_G_WORK3   ((v9x_u8)98u)
#define V9X_HSW_PS20_G_HOLD    ((v9x_u8)99u)
#define V9X_HSW_PS20_G_PAYLOAD ((v9x_u8)100u)
#define V9X_HSW_PS20_G_KILL    ((v9x_u8)103u)
#define V9X_HSW_PS20_G_FOG     ((v9x_u8)104u)
#define V9X_HSW_PS20_G_ANSWER  ((v9x_u8)106u)
#define V9X_HSW_PS20_G_OUT     ((v9x_u8)112u)

#define V9X_HSW_PS20_TEMPS     12u      /* r0-r11 */
#define V9X_HSW_PS20_SETS      8u       /* t0-t7  */
#define V9X_HSW_PS20_COLOURS   2u       /* v0, v1 */

/* The flags: f0.0 for texkill, f0.1 for the comparisons. */
#define V9X_HSW_PS20_FLAG_KILL ((v9x_u8)0u)
#define V9X_HSW_PS20_FLAG_CMP  ((v9x_u8)1u)

/* dcl's sampler type (shader9.h). */
#define V9X_HSW_PS20_TYPE_2D   2ul

#define V9X_HSW_PS20_SIGN      ((v9x_u32)0x80000000ul)
#define V9X_HSW_PS20_IDENTITY  ((v9x_u8)0xe4u)
#define V9X_HSW_PS20_FLT_MAX   3.402823466e+38f

typedef struct v9x_hsw_eu_operand V9X_HSW_PS20_OP;

typedef struct v9x_hsw_ps20_gen {
    v9x_u32 *out;
    v9x_u32 capacity;
    v9x_u32 used;
    int failed;
    const V9X_SM_PROGRAM *program;
    const struct v9x_hsw_ps20_desc *desc;
    v9x_u32 sampler_type[V9X_HSW_PS20_SAMPLERS];
    struct v9x_hsw_ps20_info info;
} V9X_HSW_PS20_GEN;

typedef union v9x_hsw_ps20_float {
    v9x_u32 bits;
    float value;
} V9X_HSW_PS20_FLOAT;

static v9x_u32 v9x_hsw_ps20_bits(float value)
{
    V9X_HSW_PS20_FLOAT f;

    f.value = value;
    return f.bits;
}

static float v9x_hsw_ps20_value(v9x_u32 bits)
{
    V9X_HSW_PS20_FLOAT f;

    f.bits = bits;
    return f.value;
}

static void v9x_hsw_ps20_clear(void *p, v9x_u32 bytes)
{
    v9x_u8 *b = (v9x_u8 *)p;
    v9x_u32 i;

    for (i = 0ul; i < bytes; ++i) {
        b[i] = 0u;
    }
}

/* <8;8,1>:F, one channel a lane. */
static V9X_HSW_PS20_OP v9x_hsw_ps20_reg(v9x_u8 nr)
{
    V9X_HSW_PS20_OP op;

    v9x_hsw_ps20_clear(&op, sizeof(op));
    op.file = V9X_HSW_EU_FILE_GRF;
    op.type = V9X_HSW_EU_TYPE_F;
    op.nr = nr;
    op.vstride = V9X_HSW_EU_VSTRIDE_8;
    op.width = V9X_HSW_EU_WIDTH_8;
    op.hstride = V9X_HSW_EU_HSTRIDE_1;
    return op;
}

/* <0;1,0>:F, one dword of a register for every lane. */
static V9X_HSW_PS20_OP v9x_hsw_ps20_scalar(v9x_u8 nr, v9x_u32 dword)
{
    V9X_HSW_PS20_OP op = v9x_hsw_ps20_reg(nr);

    op.subnr = (v9x_u8)(dword * 4ul);
    op.vstride = V9X_HSW_EU_VSTRIDE_0;
    op.width = V9X_HSW_EU_WIDTH_1;
    op.hstride = V9X_HSW_EU_HSTRIDE_0;
    return op;
}

static V9X_HSW_PS20_OP v9x_hsw_ps20_imm(float value)
{
    V9X_HSW_PS20_OP op;

    v9x_hsw_ps20_clear(&op, sizeof(op));
    op.file = V9X_HSW_EU_FILE_IMM;
    op.type = V9X_HSW_EU_TYPE_F;
    op.imm = v9x_hsw_ps20_bits(value);
    return op;
}

static V9X_HSW_PS20_OP v9x_hsw_ps20_null(void)
{
    V9X_HSW_PS20_OP op;

    v9x_hsw_ps20_clear(&op, sizeof(op));
    op.file = V9X_HSW_EU_FILE_ARF;
    op.type = V9X_HSW_EU_TYPE_F;
    op.hstride = V9X_HSW_EU_HSTRIDE_1;
    return op;
}

static V9X_HSW_PS20_OP v9x_hsw_ps20_neg(V9X_HSW_PS20_OP op)
{
    if (op.file == V9X_HSW_EU_FILE_IMM) {
        op.imm ^= V9X_HSW_PS20_SIGN;
    } else {
        op.mod ^= V9X_HSW_EU_MOD_NEG;
    }
    return op;
}

/* |x|: whatever negate the operand carried goes, as |-x| is |x|. */
static V9X_HSW_PS20_OP v9x_hsw_ps20_abs(V9X_HSW_PS20_OP op)
{
    if (op.file == V9X_HSW_EU_FILE_IMM) {
        op.imm &= ~V9X_HSW_PS20_SIGN;
    } else {
        op.mod = V9X_HSW_EU_MOD_ABS;
    }
    return op;
}

static void v9x_hsw_ps20_emit(V9X_HSW_PS20_GEN *g,
                              const struct v9x_hsw_eu_inst *inst)
{
    if (g->failed || g->capacity - g->used < 4ul ||
        v9x_intel_hsw_eu_encode(inst, g->out + g->used) != V9X_STATUS_OK) {
        g->failed = 1;
        return;
    }
    g->used += 4ul;
}

static void v9x_hsw_ps20_inst(struct v9x_hsw_eu_inst *inst, v9x_u8 opcode,
                              v9x_u8 dst)
{
    v9x_hsw_ps20_clear(inst, sizeof(*inst));
    inst->opcode = opcode;
    inst->exec_size = V9X_HSW_EU_EXEC_8;
    inst->dst = v9x_hsw_ps20_reg(dst);
}

/* A one-source operation: mov, frc. */
static void v9x_hsw_ps20_op1(V9X_HSW_PS20_GEN *g, v9x_u8 opcode, v9x_u8 dst,
                             V9X_HSW_PS20_OP src, v9x_u8 saturate)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_ps20_inst(&inst, opcode, dst);
    inst.saturate = saturate;
    inst.src0 = src;
    v9x_hsw_ps20_emit(g, &inst);
}

static void v9x_hsw_ps20_mov(V9X_HSW_PS20_GEN *g, v9x_u8 dst,
                             V9X_HSW_PS20_OP src, v9x_u8 saturate)
{
    v9x_hsw_ps20_op1(g, V9X_HSW_EU_OP_MOV, dst, src, saturate);
}

/*
 * A two-source operation. An immediate may only be the second source:
 * for add, mul and a sel by condition (max and min) the sources swap;
 * when both are immediates the first is moved into a register.
 */
static void v9x_hsw_ps20_op2(V9X_HSW_PS20_GEN *g, v9x_u8 opcode,
                             v9x_u8 cond, v9x_u8 dst, V9X_HSW_PS20_OP a,
                             V9X_HSW_PS20_OP b)
{
    struct v9x_hsw_eu_inst inst;

    if (a.file == V9X_HSW_EU_FILE_IMM && b.file != V9X_HSW_EU_FILE_IMM) {
        V9X_HSW_PS20_OP t = a;

        a = b;
        b = t;
    }
    if (a.file == V9X_HSW_EU_FILE_IMM) {
        v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_HOLD, a, 0u);
        a = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_HOLD);
    }
    v9x_hsw_ps20_inst(&inst, opcode, dst);
    inst.cond_mod = cond;
    inst.src0 = a;
    inst.src1 = b;
    v9x_hsw_ps20_emit(g, &inst);
}

static void v9x_hsw_ps20_add(V9X_HSW_PS20_GEN *g, v9x_u8 dst,
                             V9X_HSW_PS20_OP a, V9X_HSW_PS20_OP b)
{
    v9x_hsw_ps20_op2(g, V9X_HSW_EU_OP_ADD, 0u, dst, a, b);
}

static void v9x_hsw_ps20_mul(V9X_HSW_PS20_GEN *g, v9x_u8 dst,
                             V9X_HSW_PS20_OP a, V9X_HSW_PS20_OP b)
{
    v9x_hsw_ps20_op2(g, V9X_HSW_EU_OP_MUL, 0u, dst, a, b);
}

/* sel.ge (max) or sel.l (min): src0 where the condition holds, so max
 * keeps a on a tie and min b, as the interpreter's a >= b and a < b. */
static void v9x_hsw_ps20_sel(V9X_HSW_PS20_GEN *g, v9x_u8 cond, v9x_u8 dst,
                             V9X_HSW_PS20_OP a, V9X_HSW_PS20_OP b)
{
    v9x_hsw_ps20_op2(g, V9X_HSW_EU_OP_SEL, cond, dst, a, b);
}

/* math.<function> dst src. */
static void v9x_hsw_ps20_math(V9X_HSW_PS20_GEN *g, v9x_u8 function,
                              v9x_u8 dst, V9X_HSW_PS20_OP src)
{
    struct v9x_hsw_eu_inst inst;

    if (src.file == V9X_HSW_EU_FILE_IMM) {
        v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_HOLD, src, 0u);
        src = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_HOLD);
    }
    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_MATH, dst);
    inst.cond_mod = function;
    inst.src0 = src;
    inst.src1 = v9x_hsw_ps20_null();
    v9x_hsw_ps20_emit(g, &inst);
}

/* cmp.cond f0.<flag> null a b. */
static void v9x_hsw_ps20_cmp(V9X_HSW_PS20_GEN *g, v9x_u8 cond, v9x_u8 flag,
                             V9X_HSW_PS20_OP a, V9X_HSW_PS20_OP b)
{
    struct v9x_hsw_eu_inst inst;

    if (a.file == V9X_HSW_EU_FILE_IMM) {
        v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_HOLD, a, 0u);
        a = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_HOLD);
    }
    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_CMP, 0u);
    inst.dst = v9x_hsw_ps20_null();
    inst.cond_mod = cond;
    inst.flag_subreg = flag;
    inst.src0 = a;
    inst.src1 = b;
    v9x_hsw_ps20_emit(g, &inst);
}

/* (+f0.<flag>) sel dst a b: a where the flag is set, b elsewhere. */
static void v9x_hsw_ps20_pick(V9X_HSW_PS20_GEN *g, v9x_u8 flag, v9x_u8 dst,
                              V9X_HSW_PS20_OP a, V9X_HSW_PS20_OP b)
{
    struct v9x_hsw_eu_inst inst;

    if (a.file == V9X_HSW_EU_FILE_IMM) {
        v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_HOLD, a, 0u);
        a = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_HOLD);
    }
    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_SEL, dst);
    inst.pred_ctrl = 1u;
    inst.flag_subreg = flag;
    inst.src0 = a;
    inst.src1 = b;
    v9x_hsw_ps20_emit(g, &inst);
}

/* pln(8) dst, attribute a, component c (Vol 7 pln; as hsw_ps11.c's). */
static void v9x_hsw_ps20_pln(V9X_HSW_PS20_GEN *g, v9x_u8 dst, v9x_u32 a,
                             v9x_u32 c)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_PLN, dst);
    inst.src0 = v9x_hsw_ps20_reg(
        (v9x_u8)(g->desc->setup_grf + 2ul * a + c / 2ul));
    inst.src0.subnr = (v9x_u8)((c % 2ul) * 16ul);
    inst.src0.vstride = V9X_HSW_EU_VSTRIDE_0;
    inst.src0.width = V9X_HSW_EU_WIDTH_1;
    inst.src0.hstride = V9X_HSW_EU_HSTRIDE_0;
    inst.src1 = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_BARY);
    v9x_hsw_ps20_emit(g, &inst);
    g->info.attributes |= 1ul << a;
}

/*
 * A shader source's channel c as an operand, its modifier applied. A
 * temporary or a constant is read where it is; an input (v0, v1, t0-t7)
 * is interpolated into source slot `slot` first. ps_2_0's modifiers are
 * negate and abs (the 1.x ones are refused before any code is made).
 */
static V9X_HSW_PS20_OP v9x_hsw_ps20_source(V9X_HSW_PS20_GEN *g,
                                           const V9X_SM_REG *src, v9x_u32 c,
                                           v9x_u32 slot)
{
    v9x_u32 lane = ((v9x_u32)src->swizzle >> (2ul * c)) & 3ul;
    v9x_u8 temp = (v9x_u8)(V9X_HSW_PS20_G_SOURCE + slot);
    V9X_HSW_PS20_OP base;

    switch (src->file) {
    case V9X_SM_FILE_TEMP:
        base = v9x_hsw_ps20_reg(
            (v9x_u8)(V9X_HSW_PS20_G_R + 4ul * src->index + lane));
        break;
    case V9X_SM_FILE_INPUT:
        v9x_hsw_ps20_pln(g, temp, src->index, lane);
        base = v9x_hsw_ps20_reg(temp);
        break;
    case V9X_SM_FILE_TEXTURE:
        v9x_hsw_ps20_pln(g, temp, V9X_HSW_PS20_ATTR_TEXCOORD + src->index,
                         lane);
        base = v9x_hsw_ps20_reg(temp);
        break;
    default:
        base = v9x_hsw_ps20_scalar(
            (v9x_u8)(g->desc->const_grf + src->index / 2ul),
            4ul * (src->index % 2ul) + lane);
        break;
    }
    switch (src->mod) {
    case V9X_SM_SRC_NEG:
        return v9x_hsw_ps20_neg(base);
    case V9X_SM_SRC_ABS:
        return v9x_hsw_ps20_abs(base);
    case V9X_SM_SRC_ABSNEG:
        return v9x_hsw_ps20_neg(v9x_hsw_ps20_abs(base));
    default:
        return base;
    }
}

/* src0 . src1 over terms channels into WORK. */
static void v9x_hsw_ps20_dot(V9X_HSW_PS20_GEN *g, const V9X_SM_INST *inst,
                             v9x_u32 terms)
{
    v9x_u32 c;

    for (c = 0ul; c < terms; ++c) {
        V9X_HSW_PS20_OP a = v9x_hsw_ps20_source(g, &inst->src[0], c, 0ul);
        V9X_HSW_PS20_OP b = v9x_hsw_ps20_source(g, &inst->src[1], c, 1ul);

        if (c == 0ul) {
            v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK, a, b);
        } else {
            v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK2, a, b);
            v9x_hsw_ps20_add(g, V9X_HSW_PS20_G_WORK,
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK2));
        }
    }
}

/* WORK into every written result channel: a scalar result replicates. */
static void v9x_hsw_ps20_replicate(V9X_HSW_PS20_GEN *g,
                                   const V9X_SM_INST *inst)
{
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) != 0u) {
            v9x_hsw_ps20_mov(g, (v9x_u8)(V9X_HSW_PS20_G_RESULT + c),
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK), 0u);
        }
    }
}

/* One arithmetic instruction's written channels into the result
 * registers. Nothing is written to a shader register. */
static void v9x_hsw_ps20_arithmetic(V9X_HSW_PS20_GEN *g,
                                    const V9X_SM_INST *inst)
{
    V9X_HSW_PS20_OP x;
    v9x_u32 c;

    switch (inst->op) {
    case V9X_SM_OP_DP3:
        v9x_hsw_ps20_dot(g, inst, 3ul);
        v9x_hsw_ps20_replicate(g, inst);
        return;
    case V9X_SM_OP_DP4:
        v9x_hsw_ps20_dot(g, inst, 4ul);
        v9x_hsw_ps20_replicate(g, inst);
        return;
    /* dp2add page: src0.x src1.x + src0.y src1.y + src2's replicate. */
    case V9X_SM_OP_DP2ADD:
        v9x_hsw_ps20_dot(g, inst, 2ul);
        v9x_hsw_ps20_add(g, V9X_HSW_PS20_G_WORK,
                         v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                         v9x_hsw_ps20_source(g, &inst->src[2], 0ul, 2ul));
        v9x_hsw_ps20_replicate(g, inst);
        return;
    /* rcp page: 1/x of the replicate. */
    case V9X_SM_OP_RCP:
        x = v9x_hsw_ps20_source(g, &inst->src[0], 0ul, 0ul);
        v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_INV, V9X_HSW_PS20_G_WORK, x);
        v9x_hsw_ps20_replicate(g, inst);
        return;
    /* rsq page: 1/sqrt(|x|). */
    case V9X_SM_OP_RSQ:
        x = v9x_hsw_ps20_source(g, &inst->src[0], 0ul, 0ul);
        v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_RSQ, V9X_HSW_PS20_G_WORK,
                          v9x_hsw_ps20_abs(x));
        v9x_hsw_ps20_replicate(g, inst);
        return;
    /* exp page: 2^x. */
    case V9X_SM_OP_EXP:
    case V9X_SM_OP_EXPP:
        x = v9x_hsw_ps20_source(g, &inst->src[0], 0ul, 0ul);
        v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_EXP, V9X_HSW_PS20_G_WORK, x);
        v9x_hsw_ps20_replicate(g, inst);
        return;
    /* log page: log2|x|, and -FLT_MAX for 0, where the EU's log gives
     * minus infinity (the interpreter's rule). */
    case V9X_SM_OP_LOG:
    case V9X_SM_OP_LOGP:
        x = v9x_hsw_ps20_source(g, &inst->src[0], 0ul, 0ul);
        v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_LOG, V9X_HSW_PS20_G_WORK,
                          v9x_hsw_ps20_abs(x));
        v9x_hsw_ps20_sel(g, V9X_HSW_EU_COND_GE, V9X_HSW_PS20_G_WORK,
                         v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                         v9x_hsw_ps20_imm(-V9X_HSW_PS20_FLT_MAX));
        v9x_hsw_ps20_replicate(g, inst);
        return;
    default:
        break;
    }

    for (c = 0ul; c < 4ul; ++c) {
        v9x_u8 res = (v9x_u8)(V9X_HSW_PS20_G_RESULT + c);
        V9X_HSW_PS20_OP a;
        V9X_HSW_PS20_OP b;
        V9X_HSW_PS20_OP d;

        if ((inst->dst.mask & (1u << c)) == 0u) {
            continue;
        }
        a = v9x_hsw_ps20_source(g, &inst->src[0], c, 0ul);
        b = inst->sources > 1u ? v9x_hsw_ps20_source(g, &inst->src[1], c, 1ul)
                               : a;
        d = inst->sources > 2u ? v9x_hsw_ps20_source(g, &inst->src[2], c, 2ul)
                               : a;
        switch (inst->op) {
        case V9X_SM_OP_ADD:
            v9x_hsw_ps20_add(g, res, a, b);
            break;
        case V9X_SM_OP_SUB:
            v9x_hsw_ps20_add(g, res, a, v9x_hsw_ps20_neg(b));
            break;
        case V9X_SM_OP_MUL:
            v9x_hsw_ps20_mul(g, res, a, b);
            break;
        case V9X_SM_OP_MAD:
            v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK, a, b);
            v9x_hsw_ps20_add(g, res, v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK), d);
            break;
        case V9X_SM_OP_MIN:
            v9x_hsw_ps20_sel(g, V9X_HSW_EU_COND_L, res, a, b);
            break;
        case V9X_SM_OP_MAX:
            v9x_hsw_ps20_sel(g, V9X_HSW_EU_COND_GE, res, a, b);
            break;
        /* slt: 1 where a < b; sge: the opposite, so NaN gives 1 there as
         * the interpreter's !(a < b). */
        case V9X_SM_OP_SLT:
        case V9X_SM_OP_SGE:
            v9x_hsw_ps20_cmp(g, V9X_HSW_EU_COND_L, V9X_HSW_PS20_FLAG_CMP, a,
                             b);
            v9x_hsw_ps20_pick(g, V9X_HSW_PS20_FLAG_CMP, res,
                              v9x_hsw_ps20_imm(inst->op == V9X_SM_OP_SLT
                                                   ? 1.0f : 0.0f),
                              v9x_hsw_ps20_imm(inst->op == V9X_SM_OP_SLT
                                                   ? 0.0f : 1.0f));
            break;
        /* cmp page: src1 where src0 >= 0, else src2. */
        case V9X_SM_OP_CMP:
            v9x_hsw_ps20_cmp(g, V9X_HSW_EU_COND_GE, V9X_HSW_PS20_FLAG_CMP, a,
                             v9x_hsw_ps20_imm(0.0f));
            v9x_hsw_ps20_pick(g, V9X_HSW_PS20_FLAG_CMP, res, b, d);
            break;
        /* frc page: x - floor(x), the EU's frc. */
        case V9X_SM_OP_FRC:
            v9x_hsw_ps20_op1(g, V9X_HSW_EU_OP_FRC, res, a, 0u);
            break;
        case V9X_SM_OP_ABS:
            v9x_hsw_ps20_mov(g, res, v9x_hsw_ps20_abs(a), 0u);
            break;
        default:
            v9x_hsw_ps20_mov(g, res, a, 0u);
            break;
        }
    }
}

/* The destination's first register: r# or oC0. */
static v9x_u8 v9x_hsw_ps20_destination(const V9X_SM_INST *inst)
{
    if (inst->dst.file == V9X_SM_FILE_COLOROUT) {
        return V9X_HSW_PS20_G_OUT;
    }
    return (v9x_u8)(V9X_HSW_PS20_G_R + 4ul * inst->dst.index);
}

/* The result registers into the destination, written channels only,
 * saturated under _sat. */
static void v9x_hsw_ps20_commit(V9X_HSW_PS20_GEN *g, const V9X_SM_INST *inst,
                                v9x_u8 from)
{
    v9x_u8 dst = v9x_hsw_ps20_destination(inst);
    v9x_u8 sat = (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? 1u : 0u;
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) != 0u) {
            v9x_hsw_ps20_mov(g, (v9x_u8)(dst + c),
                             v9x_hsw_ps20_reg((v9x_u8)(from + c)), sat);
        }
    }
}

/*
 * texld and texldp on a 2D sampler: u and v (over w for texldp) into the
 * payload, send(8) the SIMD8 "sample" message (two coordinates, no
 * header) to sampler s and binding table entry 1 + s, then the answer
 * swizzled by the sampler operand, as the interpreter does at 3.0 (an
 * identity at 2.0). A sampler with no texture answers (0, 0, 0, 1),
 * unsent, as hsw_ps11.c's stages do.
 */
static void v9x_hsw_ps20_texld(V9X_HSW_PS20_GEN *g, const V9X_SM_INST *inst)
{
    struct v9x_hsw_eu_inst send;
    v9x_u32 sampler = inst->src[1].index;
    v9x_u32 function;
    v9x_u32 desc;
    v9x_u32 c;

    g->info.samplers |= 1ul << sampler;
    if ((g->desc->unbound & (1ul << sampler)) != 0ul) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_hsw_ps20_mov(g, (v9x_u8)(V9X_HSW_PS20_G_ANSWER + c),
                             v9x_hsw_ps20_imm(c == 3ul ? 1.0f : 0.0f), 0u);
        }
    } else {
        if ((inst->control & V9X_SM_TEX_PROJECT) != 0u) {
            v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_INV, V9X_HSW_PS20_G_WORK,
                              v9x_hsw_ps20_source(g, &inst->src[0], 3ul,
                                                  0ul));
            for (c = 0ul; c < 2ul; ++c) {
                v9x_hsw_ps20_mul(g, (v9x_u8)(V9X_HSW_PS20_G_PAYLOAD + c),
                                 v9x_hsw_ps20_source(g, &inst->src[0], c,
                                                     1ul + c),
                                 v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
            }
        } else {
            for (c = 0ul; c < 2ul; ++c) {
                v9x_hsw_ps20_mov(g, (v9x_u8)(V9X_HSW_PS20_G_PAYLOAD + c),
                                 v9x_hsw_ps20_source(g, &inst->src[0], c,
                                                     c),
                                 0u);
            }
        }
        if (v9x_intel_hsw_eu_sampler_fc(V9X_HSW_SAMPLER_SIMD8, 0u,
                                        (v9x_u8)sampler,
                                        (v9x_u8)(1ul + sampler),
                                        &function) != V9X_STATUS_OK ||
            v9x_intel_hsw_eu_send_desc(2u, 4u, 0u, function, &desc) !=
                V9X_STATUS_OK) {
            g->failed = 1;
            return;
        }
        v9x_hsw_ps20_inst(&send, V9X_HSW_EU_OP_SEND, V9X_HSW_PS20_G_ANSWER);
        send.sfid = V9X_HSW_SFID_SAMPLER;
        send.desc = desc;
        send.dst.type = V9X_HSW_EU_TYPE_UW;
        send.src0 = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_PAYLOAD);
        send.src0.type = V9X_HSW_EU_TYPE_UD;
        v9x_hsw_ps20_emit(g, &send);
    }
    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) != 0u) {
            v9x_u32 from = ((v9x_u32)inst->src[1].swizzle >> (2ul * c)) & 3ul;

            v9x_hsw_ps20_mov(g, (v9x_u8)(V9X_HSW_PS20_G_RESULT + c),
                             v9x_hsw_ps20_reg(
                                 (v9x_u8)(V9X_HSW_PS20_G_ANSWER + from)),
                             0u);
        }
    }
}

/* texkill page: the pixel goes when any of x, y, z of the register is
 * below 0. The smallest of them, kept across every texkill in G_KILL;
 * the write at the end takes the pixels where it is not negative. */
static void v9x_hsw_ps20_texkill(V9X_HSW_PS20_GEN *g, const V9X_SM_INST *inst,
                                 int *kills)
{
    V9X_SM_REG reg = inst->dst;
    v9x_u32 c;

    reg.swizzle = V9X_HSW_PS20_IDENTITY;
    reg.mod = V9X_SM_SRC_NONE;
    for (c = 0ul; c < 3ul; ++c) {
        V9X_HSW_PS20_OP x = v9x_hsw_ps20_source(g, &reg, c, 0ul);

        if (!*kills) {
            v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_KILL, x, 0u);
            *kills = 1;
            continue;
        }
        v9x_hsw_ps20_sel(g, V9X_HSW_EU_COND_L, V9X_HSW_PS20_G_KILL,
                         v9x_hsw_ps20_reg(V9X_HSW_PS20_G_KILL), x);
    }
}

/* send(8) the render target write from g112-g115, EOT; under the kill
 * flag when the shader has texkill (hsw_ps11.c's Haswell write). */
static void v9x_hsw_ps20_write(V9X_HSW_PS20_GEN *g, int kill)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u32 function;
    v9x_u32 desc;

    if (v9x_intel_hsw_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 0u,
                                     &function) != V9X_STATUS_OK ||
        v9x_intel_hsw_eu_send_desc(4u, 0u, 0u, function, &desc) !=
            V9X_STATUS_OK) {
        g->failed = 1;
        return;
    }
    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_SEND, 0u);
    inst.sfid = V9X_HSW_SFID_DP_RC;
    inst.eot = 1u;
    inst.desc = desc;
    inst.dst = v9x_hsw_ps20_null();
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.src0 = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_OUT);
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    if (kill) {
        inst.pred_ctrl = 1u;
        inst.flag_subreg = V9X_HSW_PS20_FLAG_KILL;
    }
    v9x_hsw_ps20_emit(g, &inst);
}

/* Whether a source operand is one H2 reads: r0-r11, v0-v1, t0-t7 or
 * c0-c31, not relative, with no modifier but negate and abs. */
static int v9x_hsw_ps20_source_ok(const V9X_SM_REG *src)
{
    if (src->rel != 0u) {
        return 0;
    }
    switch (src->mod) {
    case V9X_SM_SRC_NONE:
    case V9X_SM_SRC_NEG:
    case V9X_SM_SRC_ABS:
    case V9X_SM_SRC_ABSNEG:
        break;
    default:
        return 0;
    }
    switch (src->file) {
    case V9X_SM_FILE_TEMP:
        return src->index < V9X_HSW_PS20_TEMPS;
    case V9X_SM_FILE_INPUT:
        return src->index < V9X_HSW_PS20_COLOURS;
    case V9X_SM_FILE_TEXTURE:
        return src->index < V9X_HSW_PS20_SETS;
    case V9X_SM_FILE_CONST:
        return src->index < V9X_HSW_PS20_CONSTANTS;
    default:
        return 0;
    }
}

/*
 * Whether H2 lowers the whole program, before any code is made: ps_2_0
 * (2.x's extras are H5's), no predication or 1.x shift, a destination of
 * r0-r11 or oC0, every source as v9x_hsw_ps20_source_ok, texld and
 * texldp only on declared 2D samplers. Fills sampler_type from the dcls.
 */
static int v9x_hsw_ps20_supported(V9X_HSW_PS20_GEN *g)
{
    const V9X_SM_PROGRAM *program = g->program;
    v9x_u32 i;
    v9x_u32 k;

    if (program->pixel == 0ul || program->major != 2ul ||
        program->minor != 0ul) {
        return 0;
    }
    for (i = 0ul; i < V9X_HSW_PS20_SAMPLERS; ++i) {
        g->sampler_type[i] = 0ul;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op == V9X_SM_OP_DCL &&
            inst->dst.file == V9X_SM_FILE_SAMPLER &&
            inst->dst.index < V9X_HSW_PS20_SAMPLERS) {
            g->sampler_type[inst->dst.index] = inst->imm[2];
        }
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        v9x_u32 sources = inst->sources;

        switch (inst->op) {
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_COMMENT:
        case V9X_SM_OP_END:
            continue;
        case V9X_SM_OP_TEXKILL:
            if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u) {
                return 0;
            }
            {
                V9X_SM_REG reg = inst->dst;

                reg.mod = V9X_SM_SRC_NONE;
                if (!v9x_hsw_ps20_source_ok(&reg) ||
                    reg.file == V9X_SM_FILE_CONST) {
                    return 0;
                }
            }
            continue;
        case V9X_SM_OP_TEX:
            if ((inst->control & V9X_SM_TEX_BIAS) != 0u ||
                inst->src[1].file != V9X_SM_FILE_SAMPLER ||
                inst->src[1].index >= V9X_HSW_PS20_SAMPLERS ||
                g->sampler_type[inst->src[1].index] !=
                    V9X_HSW_PS20_TYPE_2D) {
                return 0;
            }
            sources = 1u;
            break;
        case V9X_SM_OP_MOV:
        case V9X_SM_OP_ADD:
        case V9X_SM_OP_SUB:
        case V9X_SM_OP_MAD:
        case V9X_SM_OP_MUL:
        case V9X_SM_OP_RCP:
        case V9X_SM_OP_RSQ:
        case V9X_SM_OP_DP3:
        case V9X_SM_OP_DP4:
        case V9X_SM_OP_DP2ADD:
        case V9X_SM_OP_MIN:
        case V9X_SM_OP_MAX:
        case V9X_SM_OP_SLT:
        case V9X_SM_OP_SGE:
        case V9X_SM_OP_EXP:
        case V9X_SM_OP_EXPP:
        case V9X_SM_OP_LOG:
        case V9X_SM_OP_LOGP:
        case V9X_SM_OP_FRC:
        case V9X_SM_OP_CMP:
        case V9X_SM_OP_ABS:
            break;
        default:
            return 0;
        }
        if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u ||
            inst->dst.shift != 0u ||
            !((inst->dst.file == V9X_SM_FILE_TEMP &&
               inst->dst.index < V9X_HSW_PS20_TEMPS) ||
              (inst->dst.file == V9X_SM_FILE_COLOROUT &&
               inst->dst.index == 0u)) ||
            inst->dst.rel != 0u || sources > 3u) {
            return 0;
        }
        for (k = 0ul; k < sources; ++k) {
            if (!v9x_hsw_ps20_source_ok(&inst->src[k])) {
                return 0;
            }
        }
    }
    return 1;
}

void v9x_intel_hsw_ps20_constants(const V9X_SM_PROGRAM *program,
                                  const float (*app)[4],
                                  v9x_u32 out[V9X_HSW_PS20_CONST_DWORDS])
{
    v9x_u32 k;
    v9x_u32 c;
    v9x_u32 i;

    for (k = 0ul; k < V9X_HSW_PS20_CONSTANTS; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            out[4ul * k + c] = v9x_hsw_ps20_bits(app[k][c]);
        }
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op != V9X_SM_OP_DEF ||
            inst->dst.index >= V9X_HSW_PS20_CONSTANTS) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            out[4ul * inst->dst.index + c] = inst->imm[c];
        }
    }
}

v9x_status v9x_intel_hsw_ps20_build(v9x_u32 *out, v9x_u32 capacity,
                                    const V9X_SM_PROGRAM *program,
                                    const struct v9x_hsw_ps20_desc *desc,
                                    v9x_u32 *used,
                                    struct v9x_hsw_ps20_info *info)
{
    V9X_HSW_PS20_GEN g;
    v9x_u32 touched = 0ul;
    int kills = 0;
    v9x_u32 i;
    v9x_u32 c;

    if (out == 0 || program == 0 || desc == 0 || used == 0 || info == 0 ||
        desc->const_grf <= V9X_HSW_PS20_G_BARY + 1u ||
        (v9x_u32)desc->const_grf + V9X_HSW_PS20_CONST_GRFS >
            (v9x_u32)desc->setup_grf ||
        (v9x_u32)desc->setup_grf + 2ul * V9X_HSW_PS20_ATTRIBUTES >
            (v9x_u32)V9X_HSW_PS20_G_R) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *used = 0ul;
    v9x_hsw_ps20_clear(&g, sizeof(g));
    g.out = out;
    g.capacity = capacity;
    g.program = program;
    g.desc = desc;
    if (!v9x_hsw_ps20_supported(&g)) {
        return V9X_STATUS_UNSUPPORTED;
    }

    /* Every register starts at zero in the interpreter, so a channel read
     * before it is written reads 0: each temporary the program names, and
     * oC0, are cleared. */
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        v9x_u32 k;

        if (inst->dst.file == V9X_SM_FILE_TEMP &&
            (inst->flags & V9X_SM_INST_HAS_DST) != 0u) {
            touched |= 1ul << inst->dst.index;
        }
        for (k = 0ul; k < inst->sources && k < 4ul; ++k) {
            if (inst->src[k].file == V9X_SM_FILE_TEMP &&
                inst->src[k].index < V9X_HSW_PS20_TEMPS) {
                touched |= 1ul << inst->src[k].index;
            }
        }
    }
    for (i = 0ul; i < V9X_HSW_PS20_TEMPS; ++i) {
        if ((touched & (1ul << i)) == 0ul) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            v9x_hsw_ps20_mov(&g, (v9x_u8)(V9X_HSW_PS20_G_R + 4ul * i + c),
                             v9x_hsw_ps20_imm(0.0f), 0u);
        }
    }
    for (c = 0ul; c < 4ul; ++c) {
        v9x_hsw_ps20_mov(&g, (v9x_u8)(V9X_HSW_PS20_G_OUT + c),
                         v9x_hsw_ps20_imm(0.0f), 0u);
    }

    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        switch (inst->op) {
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_COMMENT:
        case V9X_SM_OP_END:
            continue;
        case V9X_SM_OP_TEXKILL:
            v9x_hsw_ps20_texkill(&g, inst, &kills);
            continue;
        case V9X_SM_OP_TEX:
            v9x_hsw_ps20_texld(&g, inst);
            break;
        default:
            v9x_hsw_ps20_arithmetic(&g, inst);
            break;
        }
        v9x_hsw_ps20_commit(&g, inst, V9X_HSW_PS20_G_RESULT);
    }

    /* Fog: oC0 saturated, then (colour - fog) f + fog, f the specular
     * alpha (hsw_ps11.c's rule). Without fog the render target clamps. */
    if (desc->fog) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_u8 o = (v9x_u8)(V9X_HSW_PS20_G_OUT + c);

            v9x_hsw_ps20_mov(&g, o, v9x_hsw_ps20_reg(o), 1u);
        }
        v9x_hsw_ps20_pln(&g, V9X_HSW_PS20_G_FOG, 1ul, 3ul);
        for (c = 0ul; c < 3ul; ++c) {
            float fog = v9x_hsw_ps20_value(desc->fog_rgb[c]);
            v9x_u8 o = (v9x_u8)(V9X_HSW_PS20_G_OUT + c);

            v9x_hsw_ps20_add(&g, V9X_HSW_PS20_G_WORK, v9x_hsw_ps20_reg(o),
                             v9x_hsw_ps20_imm(-fog));
            v9x_hsw_ps20_mul(&g, V9X_HSW_PS20_G_WORK,
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_FOG));
            v9x_hsw_ps20_add(&g, o, v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                             v9x_hsw_ps20_imm(fog));
        }
    }
    if (kills) {
        v9x_hsw_ps20_cmp(&g, V9X_HSW_EU_COND_GE, V9X_HSW_PS20_FLAG_KILL,
                         v9x_hsw_ps20_reg(V9X_HSW_PS20_G_KILL),
                         v9x_hsw_ps20_imm(0.0f));
    }
    v9x_hsw_ps20_write(&g, kills);
    if (g.failed) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *used = g.used;
    *info = g.info;
    return V9X_STATUS_OK;
}
