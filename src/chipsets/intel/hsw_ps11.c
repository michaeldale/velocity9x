/*
 * Gen7.5 kernels for pixel shaders 1.0 to 1.3; intel_hsw_ps11.h says what
 * they expect and write. Every rule of the shader is the reference
 * interpreter's (src\display32\d3d\d3d_ps11_ref.c), and
 * tests\host\test_intel_hsw_ps11.c holds each kernel to it in the host EU
 * model.
 *
 * Register map, SIMD8 Align1 float, one register a channel:
 *   g32-g39   r0, r1               g40-g55   t0-t3
 *   g56-g63   v0, v1               g64-g79   coordinate sets 0-3, xyzw
 *   g80-g87   results of an instruction, or of a co-issued pair, before
 *             they are written
 *   g88-g90   sources with a modifier applied
 *   g91-g95   work                 g96-g98   sampler payload u v r
 *   g99       the smallest texkill coordinate so far
 *   g100-g102 the texm3x3 dot products
 *   g103      the fog factor
 *   g112-g115 the colour written
 *   g116      the depth written, after texm3x2depth (Gen7 and 7.5)
 */
#include "velocity9x/intel_hsw_eu.h"
#include "velocity9x/intel_hsw_ps11.h"

#define V9X_HSW_PS11_G_R       ((v9x_u8)32u)
#define V9X_HSW_PS11_G_T       ((v9x_u8)40u)
#define V9X_HSW_PS11_G_V       ((v9x_u8)56u)
#define V9X_HSW_PS11_G_TC      ((v9x_u8)64u)
#define V9X_HSW_PS11_G_RESULT  ((v9x_u8)80u)
#define V9X_HSW_PS11_G_SOURCE  ((v9x_u8)88u)
#define V9X_HSW_PS11_G_WORK    ((v9x_u8)91u)
#define V9X_HSW_PS11_G_WORK2   ((v9x_u8)92u)
#define V9X_HSW_PS11_G_WORK3   ((v9x_u8)93u)
#define V9X_HSW_PS11_G_HOLD    ((v9x_u8)95u)   /* an immediate made a register */
#define V9X_HSW_PS11_G_PAYLOAD ((v9x_u8)96u)
#define V9X_HSW_PS11_G_KILL    ((v9x_u8)99u)
#define V9X_HSW_PS11_G_DOT     ((v9x_u8)100u)
#define V9X_HSW_PS11_G_FOG     ((v9x_u8)103u)
#define V9X_HSW_PS11_G_HEADER  ((v9x_u8)110u)  /* Ivy Bridge: g0, g1 before G_OUT */
#define V9X_HSW_PS11_G_OUT     ((v9x_u8)112u)
#define V9X_HSW_PS11_G_DEPTH   ((v9x_u8)116u)
#define V9X_HSW_PS11_G_BARY    ((v9x_u8)2u)

/* The flags: f0.0 for texkill, f0.1 for cnd. */
#define V9X_HSW_PS11_FLAG_KILL ((v9x_u8)0u)
#define V9X_HSW_PS11_FLAG_CND  ((v9x_u8)1u)

#define V9X_HSW_PS11_SIGN ((v9x_u32)0x80000000ul)

typedef struct v9x_hsw_ps11_gen {
    v9x_u32 *out;
    v9x_u32 capacity;
    v9x_u32 used;
    int failed;
    int gen6;   /* Sandy Bridge: sends from MRFs (intel_hsw_eu.h) */
    int ivb;    /* Ivy Bridge: texkill through the write's header */
    const V9X_PS11_PROGRAM *program;
    const struct v9x_hsw_ps11_desc *desc;
} V9X_HSW_PS11_GEN;

typedef struct v9x_hsw_eu_operand V9X_HSW_PS11_OP;

/* Float bits and back, without a library. */
typedef union v9x_hsw_ps11_float {
    v9x_u32 bits;
    float value;
} V9X_HSW_PS11_FLOAT;

static v9x_u32 v9x_hsw_ps11_bits(float value)
{
    V9X_HSW_PS11_FLOAT f;

    f.value = value;
    return f.bits;
}

static float v9x_hsw_ps11_value(v9x_u32 bits)
{
    V9X_HSW_PS11_FLOAT f;

    f.bits = bits;
    return f.value;
}

static void v9x_hsw_ps11_clear(void *p, v9x_u32 bytes)
{
    v9x_u8 *b = (v9x_u8 *)p;
    v9x_u32 i;

    for (i = 0ul; i < bytes; ++i) {
        b[i] = 0u;
    }
}

/* <8;8,1>:F, one channel a lane. */
static V9X_HSW_PS11_OP v9x_hsw_ps11_reg(v9x_u8 nr)
{
    V9X_HSW_PS11_OP op;

    v9x_hsw_ps11_clear(&op, sizeof(op));
    op.file = V9X_HSW_EU_FILE_GRF;
    op.type = V9X_HSW_EU_TYPE_F;
    op.nr = nr;
    op.vstride = V9X_HSW_EU_VSTRIDE_8;
    op.width = V9X_HSW_EU_WIDTH_8;
    op.hstride = V9X_HSW_EU_HSTRIDE_1;
    return op;
}

/* <0;1,0>:F, one dword of a register for every lane. */
static V9X_HSW_PS11_OP v9x_hsw_ps11_scalar(v9x_u8 nr, v9x_u32 dword)
{
    V9X_HSW_PS11_OP op = v9x_hsw_ps11_reg(nr);

    op.subnr = (v9x_u8)(dword * 4ul);
    op.vstride = V9X_HSW_EU_VSTRIDE_0;
    op.width = V9X_HSW_EU_WIDTH_1;
    op.hstride = V9X_HSW_EU_HSTRIDE_0;
    return op;
}

static V9X_HSW_PS11_OP v9x_hsw_ps11_imm(float value)
{
    V9X_HSW_PS11_OP op;

    v9x_hsw_ps11_clear(&op, sizeof(op));
    op.file = V9X_HSW_EU_FILE_IMM;
    op.type = V9X_HSW_EU_TYPE_F;
    op.imm = v9x_hsw_ps11_bits(value);
    return op;
}

static V9X_HSW_PS11_OP v9x_hsw_ps11_null(void)
{
    V9X_HSW_PS11_OP op;

    v9x_hsw_ps11_clear(&op, sizeof(op));
    op.file = V9X_HSW_EU_FILE_ARF;
    op.type = V9X_HSW_EU_TYPE_F;
    op.hstride = V9X_HSW_EU_HSTRIDE_1;
    return op;
}

/* The operand negated: an immediate's sign flipped, a register's source
 * modifier toggled. */
static V9X_HSW_PS11_OP v9x_hsw_ps11_neg(V9X_HSW_PS11_OP op)
{
    if (op.file == V9X_HSW_EU_FILE_IMM) {
        op.imm ^= V9X_HSW_PS11_SIGN;
    } else {
        op.mod ^= V9X_HSW_EU_MOD_NEG;
    }
    return op;
}

static V9X_HSW_PS11_OP v9x_hsw_ps11_abs(V9X_HSW_PS11_OP op)
{
    op.mod = V9X_HSW_EU_MOD_ABS;
    return op;
}

static void v9x_hsw_ps11_emit(V9X_HSW_PS11_GEN *g,
                              const struct v9x_hsw_eu_inst *inst)
{
    if (g->failed || g->capacity - g->used < 4ul ||
        (g->gen6 ? v9x_intel_snb_eu_encode(inst, g->out + g->used) :
                   v9x_intel_hsw_eu_encode(inst, g->out + g->used)) !=
            V9X_STATUS_OK) {
        g->failed = 1;
        return;
    }
    g->used += 4ul;
}

static void v9x_hsw_ps11_inst(struct v9x_hsw_eu_inst *inst, v9x_u8 opcode,
                              v9x_u8 dst)
{
    v9x_hsw_ps11_clear(inst, sizeof(*inst));
    inst->opcode = opcode;
    inst->exec_size = V9X_HSW_EU_EXEC_8;
    inst->dst = v9x_hsw_ps11_reg(dst);
}

static void v9x_hsw_ps11_mov(V9X_HSW_PS11_GEN *g, v9x_u8 dst,
                             V9X_HSW_PS11_OP src, v9x_u8 saturate)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_ps11_inst(&inst, V9X_HSW_EU_OP_MOV, dst);
    inst.saturate = saturate;
    inst.src0 = src;
    v9x_hsw_ps11_emit(g, &inst);
}

/*
 * A two-source operation. An immediate may only be the second source:
 * for add, mul and a sel by condition (max and min) the sources swap;
 * otherwise, or when both are immediates, the first is moved into a
 * register.
 */
static void v9x_hsw_ps11_op2(V9X_HSW_PS11_GEN *g, v9x_u8 opcode,
                             v9x_u8 cond, v9x_u8 dst, V9X_HSW_PS11_OP a,
                             V9X_HSW_PS11_OP b)
{
    struct v9x_hsw_eu_inst inst;

    if (a.file == V9X_HSW_EU_FILE_IMM && b.file != V9X_HSW_EU_FILE_IMM) {
        V9X_HSW_PS11_OP t = a;

        a = b;
        b = t;
    }
    if (a.file == V9X_HSW_EU_FILE_IMM) {
        v9x_hsw_ps11_mov(g, V9X_HSW_PS11_G_HOLD, a, 0u);
        a = v9x_hsw_ps11_reg(V9X_HSW_PS11_G_HOLD);
    }
    v9x_hsw_ps11_inst(&inst, opcode, dst);
    inst.cond_mod = cond;
    inst.src0 = a;
    inst.src1 = b;
    v9x_hsw_ps11_emit(g, &inst);
}

static void v9x_hsw_ps11_add(V9X_HSW_PS11_GEN *g, v9x_u8 dst,
                             V9X_HSW_PS11_OP a, V9X_HSW_PS11_OP b)
{
    v9x_hsw_ps11_op2(g, V9X_HSW_EU_OP_ADD, 0u, dst, a, b);
}

static void v9x_hsw_ps11_mul(V9X_HSW_PS11_GEN *g, v9x_u8 dst,
                             V9X_HSW_PS11_OP a, V9X_HSW_PS11_OP b)
{
    v9x_hsw_ps11_op2(g, V9X_HSW_EU_OP_MUL, 0u, dst, a, b);
}

/* sel.ge (max) or sel.l (min). */
static void v9x_hsw_ps11_sel(V9X_HSW_PS11_GEN *g, v9x_u8 cond, v9x_u8 dst,
                             V9X_HSW_PS11_OP a, V9X_HSW_PS11_OP b)
{
    v9x_hsw_ps11_op2(g, V9X_HSW_EU_OP_SEL, cond, dst, a, b);
}

/* math.inv dst src. */
static void v9x_hsw_ps11_inv(V9X_HSW_PS11_GEN *g, v9x_u8 dst,
                             V9X_HSW_PS11_OP src)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_ps11_inst(&inst, V9X_HSW_EU_OP_MATH, dst);
    inst.cond_mod = V9X_HSW_EU_MATH_INV;
    inst.src0 = src;
    inst.src1 = v9x_hsw_ps11_null();
    v9x_hsw_ps11_emit(g, &inst);
}

/* cmp.cond f0.<flag> null a b. An immediate a (cmp's source a def
 * constant) is moved into a register first: only the second source may
 * be one. */
static void v9x_hsw_ps11_cmp(V9X_HSW_PS11_GEN *g, v9x_u8 cond, v9x_u8 flag,
                             V9X_HSW_PS11_OP a, V9X_HSW_PS11_OP b)
{
    struct v9x_hsw_eu_inst inst;

    if (a.file == V9X_HSW_EU_FILE_IMM) {
        v9x_hsw_ps11_mov(g, V9X_HSW_PS11_G_HOLD, a, 0u);
        a = v9x_hsw_ps11_reg(V9X_HSW_PS11_G_HOLD);
    }

    v9x_hsw_ps11_inst(&inst, V9X_HSW_EU_OP_CMP, 0u);
    inst.dst = v9x_hsw_ps11_null();
    inst.cond_mod = cond;
    inst.flag_subreg = flag;
    inst.src0 = a;
    inst.src1 = b;
    v9x_hsw_ps11_emit(g, &inst);
}

/* (+f0.<flag>) sel dst a b: a where the flag is set, b elsewhere. */
static void v9x_hsw_ps11_pick(V9X_HSW_PS11_GEN *g, v9x_u8 flag, v9x_u8 dst,
                              V9X_HSW_PS11_OP a, V9X_HSW_PS11_OP b)
{
    struct v9x_hsw_eu_inst inst;

    if (a.file == V9X_HSW_EU_FILE_IMM) {
        v9x_hsw_ps11_mov(g, V9X_HSW_PS11_G_HOLD, a, 0u);
        a = v9x_hsw_ps11_reg(V9X_HSW_PS11_G_HOLD);
    }
    v9x_hsw_ps11_inst(&inst, V9X_HSW_EU_OP_SEL, dst);
    inst.pred_ctrl = 1u;
    inst.flag_subreg = flag;
    inst.src0 = a;
    inst.src1 = b;
    v9x_hsw_ps11_emit(g, &inst);
}

/* pln(8) dst, attribute a, component c (Vol 7 pln; as hsw_eu.c's). */
static void v9x_hsw_ps11_pln(V9X_HSW_PS11_GEN *g, v9x_u8 dst, v9x_u32 a,
                             v9x_u32 c)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_ps11_inst(&inst, V9X_HSW_EU_OP_PLN, dst);
    inst.src0 = v9x_hsw_ps11_reg(
        (v9x_u8)(g->desc->setup_grf + 2ul * a + c / 2ul));
    inst.src0.subnr = (v9x_u8)((c % 2ul) * 16ul);
    inst.src0.vstride = V9X_HSW_EU_VSTRIDE_0;
    inst.src0.width = V9X_HSW_EU_WIDTH_1;
    inst.src0.hstride = V9X_HSW_EU_HSTRIDE_0;
    inst.src1 = v9x_hsw_ps11_reg(V9X_HSW_PS11_G_BARY);
    v9x_hsw_ps11_emit(g, &inst);
}

/* Gen6: count registers of a message payload from grf to mrf on, each a
 * mov(8) m<n>:UD g<n>:UD {NoMask}: Gen6 sends from MRFs (intel_hsw_eu.h;
 * hsw_eu.c's fixed-function kernels do the same). The send then reads
 * from V9X_SNB_PS_MRF (v9x_snb_ps11_from_mrf). */
static void v9x_snb_ps11_to_mrf(V9X_HSW_PS11_GEN *g, v9x_u8 mrf, v9x_u8 grf,
                                v9x_u8 count)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u8 k;

    for (k = 0u; k < count; ++k) {
        v9x_hsw_ps11_inst(&inst, V9X_HSW_EU_OP_MOV, (v9x_u8)(mrf + k));
        inst.mask_disable = 1u;
        inst.dst.file = V9X_SNB_EU_FILE_MRF;
        inst.dst.type = V9X_HSW_EU_TYPE_UD;
        inst.src0 = v9x_hsw_ps11_reg((v9x_u8)(grf + k));
        inst.src0.type = V9X_HSW_EU_TYPE_UD;
        v9x_hsw_ps11_emit(g, &inst);
    }
}

/* Ivy Bridge: g0 and g1, the second with the kill already in its pixel
 * mask, to the two registers before the colours, each a mov(8)
 * g<n>:UD g<n>:UD {NoMask}, so the write sends header and colours from
 * one run of GRFs (Gen7 has no MRFs). */
static void v9x_ivb_ps11_header(V9X_HSW_PS11_GEN *g)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u8 k;

    for (k = 0u; k < 2u; ++k) {
        v9x_hsw_ps11_inst(&inst, V9X_HSW_EU_OP_MOV,
                          (v9x_u8)(V9X_HSW_PS11_G_HEADER + k));
        inst.mask_disable = 1u;
        inst.dst.type = V9X_HSW_EU_TYPE_UD;
        inst.src0 = v9x_hsw_ps11_reg(k);
        inst.src0.type = V9X_HSW_EU_TYPE_UD;
        v9x_hsw_ps11_emit(g, &inst);
    }
}

static void v9x_snb_ps11_from_mrf(struct v9x_hsw_eu_inst *send)
{
    send->src0.file = V9X_SNB_EU_FILE_MRF;
    send->src0.nr = V9X_SNB_PS_MRF;
}

/*
 * Gen6's texkill: and(1) g1.14<0;1,0>:UW f0.0:UW g1.14:UW {NoMask}, the
 * kill flag (set where a pixel is kept) into the pixel mask copy the
 * thread was dispatched with, g1.7's low word (SNB PRM Vol 2 Part 1, the
 * PS payload's R1.7; its high word, the mask itself, stays as
 * dispatched), which the render target write then takes from its
 * header's M1.7 (Vol 4 Part 1, render target write header). Predicating
 * the EOT write, as Gen7 does, kills nothing on Gen6: M-NZHWBR drew every
 * one of V9XD32 T19 Kill's 335 killed pixels so (boot 65). The flag is
 * src0, as Mesa's Gen6 discard (FS_OPCODE_DISCARD_AND) has it: with the
 * flag as src1, boot 66 wrote no pixel of Kill at all.
 */
#define V9X_SNB_PS11_PIXEL_MASK_GRF   ((v9x_u8)1u)
#define V9X_SNB_PS11_PIXEL_MASK_SUBNR ((v9x_u8)28u)
#define V9X_SNB_PS11_ARF_FLAG0        ((v9x_u8)0x30u)

static void v9x_snb_ps11_kill_mask(V9X_HSW_PS11_GEN *g)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_ps11_inst(&inst, V9X_HSW_EU_OP_AND, V9X_SNB_PS11_PIXEL_MASK_GRF);
    inst.exec_size = V9X_HSW_EU_EXEC_1;
    inst.mask_disable = 1u;
    inst.dst.type = V9X_HSW_EU_TYPE_UW;
    inst.dst.subnr = V9X_SNB_PS11_PIXEL_MASK_SUBNR;
    inst.src0 = v9x_hsw_ps11_scalar(V9X_SNB_PS11_ARF_FLAG0, 0ul);
    inst.src0.file = V9X_HSW_EU_FILE_ARF;
    inst.src0.type = V9X_HSW_EU_TYPE_UW;
    inst.src1 = v9x_hsw_ps11_scalar(V9X_SNB_PS11_PIXEL_MASK_GRF, 7ul);
    inst.src1.type = V9X_HSW_EU_TYPE_UW;
    v9x_hsw_ps11_emit(g, &inst);
}

/* send(8) the SIMD8 "sample" message from the payload, mlen coordinates,
 * into stage's four texture registers: sampler stage, binding table entry
 * 1 + stage, no header. A stage with no texture is not sent for: its
 * registers get (0, 0, 0, 1), as the interpreter's lookup. */
static void v9x_hsw_ps11_sample(V9X_HSW_PS11_GEN *g, v9x_u32 stage,
                                v9x_u8 mlen)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u32 function;
    v9x_u32 desc;
    v9x_status status;
    v9x_u8 k;

    if ((g->desc->unbound & (1ul << stage)) != 0ul) {
        for (k = 0u; k < 4u; ++k) {
            v9x_hsw_ps11_mov(g, (v9x_u8)(V9X_HSW_PS11_G_T + 4ul * stage + k),
                             v9x_hsw_ps11_imm(k == 3u ? 1.0f : 0.0f), 0u);
        }
        return;
    }
    status = g->gen6 ?
        v9x_intel_snb_eu_sampler_fc(V9X_HSW_SAMPLER_SIMD8, 0u, (v9x_u8)stage,
                                    (v9x_u8)(1ul + stage), &function) :
        v9x_intel_hsw_eu_sampler_fc(V9X_HSW_SAMPLER_SIMD8, 0u, (v9x_u8)stage,
                                    (v9x_u8)(1ul + stage), &function);
    if (status != V9X_STATUS_OK ||
        v9x_intel_hsw_eu_send_desc(mlen, 4u, 0u, function, &desc) !=
            V9X_STATUS_OK) {
        g->failed = 1;
        return;
    }
    v9x_hsw_ps11_inst(&inst, V9X_HSW_EU_OP_SEND,
                      (v9x_u8)(V9X_HSW_PS11_G_T + 4ul * stage));
    inst.sfid = V9X_HSW_SFID_SAMPLER;
    inst.desc = desc;
    inst.dst.type = V9X_HSW_EU_TYPE_UW;
    inst.src0 = v9x_hsw_ps11_reg(V9X_HSW_PS11_G_PAYLOAD);
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    if (g->gen6) {
        v9x_snb_ps11_to_mrf(g, V9X_SNB_PS_MRF, V9X_HSW_PS11_G_PAYLOAD, mlen);
        v9x_snb_ps11_from_mrf(&inst);
    }
    v9x_hsw_ps11_emit(g, &inst);
}

/* The payload's three coordinates over their largest magnitude: what the
 * sampler wants for a cube (Vol 7, sample message). */
static void v9x_hsw_ps11_cube(V9X_HSW_PS11_GEN *g)
{
    v9x_u8 k;

    v9x_hsw_ps11_sel(g, V9X_HSW_EU_COND_GE, V9X_HSW_PS11_G_WORK,
                     v9x_hsw_ps11_abs(v9x_hsw_ps11_reg(V9X_HSW_PS11_G_PAYLOAD)),
                     v9x_hsw_ps11_abs(
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_PAYLOAD + 1u)));
    v9x_hsw_ps11_sel(g, V9X_HSW_EU_COND_GE, V9X_HSW_PS11_G_WORK,
                     v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK),
                     v9x_hsw_ps11_abs(
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_PAYLOAD + 2u)));
    v9x_hsw_ps11_inv(g, V9X_HSW_PS11_G_WORK,
                     v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
    for (k = 0u; k < 3u; ++k) {
        v9x_hsw_ps11_mul(g, (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + k),
                         v9x_hsw_ps11_reg((v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + k)),
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
    }
}

static int v9x_hsw_ps11_is_cube(const V9X_HSW_PS11_GEN *g, v9x_u32 stage)
{
    return (g->desc->cube & (1ul << stage)) != 0ul;
}

/* Coordinate set stage's component c. */
static V9X_HSW_PS11_OP v9x_hsw_ps11_tc(v9x_u32 stage, v9x_u32 c)
{
    return v9x_hsw_ps11_reg((v9x_u8)(V9X_HSW_PS11_G_TC + 4ul * stage + c));
}

/* Stage's u and v into the payload, over w when the stage is projected. */
static void v9x_hsw_ps11_uv(V9X_HSW_PS11_GEN *g, v9x_u32 stage)
{
    if ((g->desc->projected & (1ul << stage)) != 0ul) {
        v9x_hsw_ps11_inv(g, V9X_HSW_PS11_G_WORK, v9x_hsw_ps11_tc(stage, 3ul));
        v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_PAYLOAD,
                         v9x_hsw_ps11_tc(stage, 0ul),
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
        v9x_hsw_ps11_mul(g, (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + 1u),
                         v9x_hsw_ps11_tc(stage, 1ul),
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
        return;
    }
    v9x_hsw_ps11_mov(g, V9X_HSW_PS11_G_PAYLOAD, v9x_hsw_ps11_tc(stage, 0ul),
                     0u);
    v9x_hsw_ps11_mov(g, (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + 1u),
                     v9x_hsw_ps11_tc(stage, 1ul), 0u);
}

static float v9x_hsw_ps11_clamp(float value)
{
    if (!(value > -1.0f)) {
        return -1.0f;
    }
    return value > 1.0f ? 1.0f : value;
}

/* The application's constant c_k component c, as the push block holds it. */
static V9X_HSW_PS11_OP v9x_hsw_ps11_const(const V9X_HSW_PS11_GEN *g,
                                          v9x_u32 k, v9x_u32 c)
{
    return v9x_hsw_ps11_scalar((v9x_u8)(g->desc->const_grf + k / 2ul),
                               4ul * (k % 2ul) + c);
}

/*
 * A shader source's channel c as an operand, its modifier applied. A
 * def constant is folded to an immediate here; anything else needing more
 * than a negate is computed into source temporary slot.
 */
static V9X_HSW_PS11_OP v9x_hsw_ps11_source(V9X_HSW_PS11_GEN *g,
                                           const V9X_PS11_SRC *src,
                                           v9x_u32 c, v9x_u32 slot)
{
    v9x_u32 lane = ((v9x_u32)src->swizzle >> (2ul * c)) & 3ul;
    v9x_u8 temp = (v9x_u8)(V9X_HSW_PS11_G_SOURCE + slot);
    V9X_HSW_PS11_OP base;

    switch (src->file) {
    case V9X_PS11_FILE_TEMP:
        base = v9x_hsw_ps11_reg(
            (v9x_u8)(V9X_HSW_PS11_G_R + 4ul * src->reg + lane));
        break;
    case V9X_PS11_FILE_INPUT:
        base = v9x_hsw_ps11_reg(
            (v9x_u8)(V9X_HSW_PS11_G_V + 4ul * src->reg + lane));
        break;
    case V9X_PS11_FILE_TEXTURE:
        base = v9x_hsw_ps11_reg(
            (v9x_u8)(V9X_HSW_PS11_G_T + 4ul * src->reg + lane));
        break;
    default:
        if ((g->program->def_mask & (1ul << src->reg)) != 0ul) {
            float x = v9x_hsw_ps11_clamp(
                v9x_hsw_ps11_value(g->program->def[src->reg][lane]));

            switch (src->mod) {
            case V9X_PS11_SRC_NEG:     x = -x; break;
            case V9X_PS11_SRC_BIAS:    x = x - 0.5f; break;
            case V9X_PS11_SRC_BIASNEG: x = 0.5f - x; break;
            case V9X_PS11_SRC_SIGN:    x = 2.0f * x - 1.0f; break;
            case V9X_PS11_SRC_SIGNNEG: x = 1.0f - 2.0f * x; break;
            case V9X_PS11_SRC_COMP:    x = 1.0f - x; break;
            default: break;
            }
            return v9x_hsw_ps11_imm(x);
        }
        base = v9x_hsw_ps11_const(g, src->reg, lane);
        break;
    }
    switch (src->mod) {
    case V9X_PS11_SRC_NEG:
        return v9x_hsw_ps11_neg(base);
    case V9X_PS11_SRC_BIAS:
        v9x_hsw_ps11_add(g, temp, base, v9x_hsw_ps11_imm(-0.5f));
        break;
    case V9X_PS11_SRC_BIASNEG:
        v9x_hsw_ps11_add(g, temp, v9x_hsw_ps11_neg(base),
                         v9x_hsw_ps11_imm(0.5f));
        break;
    case V9X_PS11_SRC_SIGN:
        v9x_hsw_ps11_mul(g, temp, base, v9x_hsw_ps11_imm(2.0f));
        v9x_hsw_ps11_add(g, temp, v9x_hsw_ps11_reg(temp),
                         v9x_hsw_ps11_imm(-1.0f));
        break;
    case V9X_PS11_SRC_SIGNNEG:
        v9x_hsw_ps11_mul(g, temp, base, v9x_hsw_ps11_imm(-2.0f));
        v9x_hsw_ps11_add(g, temp, v9x_hsw_ps11_reg(temp),
                         v9x_hsw_ps11_imm(1.0f));
        break;
    case V9X_PS11_SRC_COMP:
        v9x_hsw_ps11_add(g, temp, v9x_hsw_ps11_neg(base),
                         v9x_hsw_ps11_imm(1.0f));
        break;
    default:
        return base;
    }
    return v9x_hsw_ps11_reg(temp);
}

/* An arithmetic result in place: shifted, then saturated or held to
 * [-1, 1]. */
static void v9x_hsw_ps11_finish(V9X_HSW_PS11_GEN *g,
                                const V9X_PS11_INST *inst, v9x_u8 reg)
{
    V9X_HSW_PS11_OP r = v9x_hsw_ps11_reg(reg);

    if (inst->shift == 1l) {
        v9x_hsw_ps11_mul(g, reg, r, v9x_hsw_ps11_imm(2.0f));
    } else if (inst->shift == 2l) {
        v9x_hsw_ps11_mul(g, reg, r, v9x_hsw_ps11_imm(4.0f));
    } else if (inst->shift == -1l) {
        v9x_hsw_ps11_mul(g, reg, r, v9x_hsw_ps11_imm(0.5f));
    }
    if (inst->saturate != 0u) {
        v9x_hsw_ps11_mov(g, reg, r, 1u);
        return;
    }
    v9x_hsw_ps11_sel(g, V9X_HSW_EU_COND_GE, reg, r, v9x_hsw_ps11_imm(-1.0f));
    v9x_hsw_ps11_sel(g, V9X_HSW_EU_COND_L, reg, r, v9x_hsw_ps11_imm(1.0f));
}

/* One arithmetic instruction's written channels into result set `set`
 * (g80 + 4 set + channel). Nothing is written to a shader register. */
static void v9x_hsw_ps11_arithmetic(V9X_HSW_PS11_GEN *g,
                                    const V9X_PS11_INST *inst, v9x_u32 set)
{
    v9x_u8 base = (v9x_u8)(V9X_HSW_PS11_G_RESULT + 4ul * set);
    v9x_u32 c;

    if (inst->op == V9X_PS11_DP3 || inst->op == V9X_PS11_DP4) {
        v9x_u32 n = inst->op == V9X_PS11_DP4 ? 4ul : 3ul;

        for (c = 0ul; c < n; ++c) {
            V9X_HSW_PS11_OP a = v9x_hsw_ps11_source(g, &inst->src[0], c, 0ul);
            V9X_HSW_PS11_OP b = v9x_hsw_ps11_source(g, &inst->src[1], c, 1ul);

            if (c == 0ul) {
                v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK, a, b);
            } else {
                v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK2, a, b);
                v9x_hsw_ps11_add(g, V9X_HSW_PS11_G_WORK,
                                 v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK),
                                 v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK2));
            }
        }
        v9x_hsw_ps11_finish(g, inst, V9X_HSW_PS11_G_WORK);
        for (c = 0ul; c < 4ul; ++c) {
            if ((inst->dst_mask & (1u << c)) != 0u) {
                v9x_hsw_ps11_mov(g, (v9x_u8)(base + c),
                                 v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK), 0u);
            }
        }
        return;
    }
    for (c = 0ul; c < 4ul; ++c) {
        v9x_u8 res = (v9x_u8)(base + c);
        V9X_HSW_PS11_OP a;
        V9X_HSW_PS11_OP b;
        V9X_HSW_PS11_OP d;

        if ((inst->dst_mask & (1u << c)) == 0u) {
            continue;
        }
        a = v9x_hsw_ps11_source(g, &inst->src[0], c, 0ul);
        b = inst->sources > 1u ? v9x_hsw_ps11_source(g, &inst->src[1], c, 1ul)
                               : a;
        d = inst->sources > 2u ? v9x_hsw_ps11_source(g, &inst->src[2], c, 2ul)
                               : a;
        switch (inst->op) {
        case V9X_PS11_ADD:
            v9x_hsw_ps11_add(g, res, a, b);
            break;
        case V9X_PS11_SUB:
            v9x_hsw_ps11_add(g, res, a, v9x_hsw_ps11_neg(b));
            break;
        case V9X_PS11_MUL:
            v9x_hsw_ps11_mul(g, res, a, b);
            break;
        case V9X_PS11_MAD:
            v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK, a, b);
            v9x_hsw_ps11_add(g, res, v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK), d);
            break;
        case V9X_PS11_LRP:
            /* s0 s1 + (1 - s0) s2 = (s1 - s2) s0 + s2 */
            v9x_hsw_ps11_add(g, V9X_HSW_PS11_G_WORK, b, v9x_hsw_ps11_neg(d));
            v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK,
                             v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK), a);
            v9x_hsw_ps11_add(g, res, v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK), d);
            break;
        case V9X_PS11_CND:
            v9x_hsw_ps11_cmp(g, V9X_HSW_EU_COND_G, V9X_HSW_PS11_FLAG_CND, a,
                             v9x_hsw_ps11_imm(0.5f));
            v9x_hsw_ps11_pick(g, V9X_HSW_PS11_FLAG_CND, res, b, d);
            break;
        case V9X_PS11_CMP:
            v9x_hsw_ps11_cmp(g, V9X_HSW_EU_COND_GE, V9X_HSW_PS11_FLAG_CND, a,
                             v9x_hsw_ps11_imm(0.0f));
            v9x_hsw_ps11_pick(g, V9X_HSW_PS11_FLAG_CND, res, b, d);
            break;
        default:
            v9x_hsw_ps11_mov(g, res, a, 0u);
            break;
        }
        v9x_hsw_ps11_finish(g, inst, res);
    }
}

/* Result set `set` into the instruction's destination, written channels
 * only. */
static void v9x_hsw_ps11_commit(V9X_HSW_PS11_GEN *g,
                                const V9X_PS11_INST *inst, v9x_u32 set)
{
    v9x_u8 dst = (v9x_u8)((inst->dst_file == V9X_PS11_FILE_TEMP
                               ? V9X_HSW_PS11_G_R : V9X_HSW_PS11_G_T) +
                          4ul * inst->dst_reg);
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst_mask & (1u << c)) != 0u) {
            v9x_hsw_ps11_mov(g, (v9x_u8)(dst + c),
                             v9x_hsw_ps11_reg((v9x_u8)(V9X_HSW_PS11_G_RESULT +
                                                       4ul * set + c)),
                             0u);
        }
    }
}

/* A texm3x3 row: coordinate set stage's xyz . the source's rgb, into
 * dot register `row`. */
static void v9x_hsw_ps11_row(V9X_HSW_PS11_GEN *g, const V9X_PS11_INST *inst,
                             v9x_u32 row)
{
    v9x_u8 dot = (v9x_u8)(V9X_HSW_PS11_G_DOT + row);
    v9x_u32 c;

    for (c = 0ul; c < 3ul; ++c) {
        V9X_HSW_PS11_OP n = v9x_hsw_ps11_source(g, &inst->src[0], c, c);

        if (c == 0ul) {
            v9x_hsw_ps11_mul(g, dot, v9x_hsw_ps11_tc(inst->dst_reg, 0ul), n);
        } else {
            v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK,
                             v9x_hsw_ps11_tc(inst->dst_reg, c), n);
            v9x_hsw_ps11_add(g, dot, v9x_hsw_ps11_reg(dot),
                             v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
        }
    }
}

/* The three-coordinate lookup on stage from the payload: a cube's
 * normalised first. */
static void v9x_hsw_ps11_lookup3(V9X_HSW_PS11_GEN *g, v9x_u32 stage)
{
    if (v9x_hsw_ps11_is_cube(g, stage)) {
        v9x_hsw_ps11_cube(g);
    }
    v9x_hsw_ps11_sample(g, stage, 3u);
}

/* A two-coordinate lookup from the payload's u and v, as the
 * interpreter's: on a cube, three, the payload's third (which the caller
 * set) with them. */
static void v9x_hsw_ps11_lookup2(V9X_HSW_PS11_GEN *g, v9x_u32 stage)
{
    if (v9x_hsw_ps11_is_cube(g, stage)) {
        v9x_hsw_ps11_lookup3(g, stage);
        return;
    }
    v9x_hsw_ps11_sample(g, stage, 2u);
}

static void v9x_hsw_ps11_texture(V9X_HSW_PS11_GEN *g,
                                 const V9X_PS11_INST *inst, v9x_u32 *pads,
                                 int *kills)
{
    v9x_u32 stage = inst->dst_reg;
    v9x_u8 t = (v9x_u8)(V9X_HSW_PS11_G_T + 4ul * stage);
    v9x_u8 k;

    switch (inst->op) {
    case V9X_PS11_TEX:
        if (v9x_hsw_ps11_is_cube(g, stage)) {
            for (k = 0u; k < 3u; ++k) {
                v9x_hsw_ps11_mov(g, (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + k),
                                 v9x_hsw_ps11_tc(stage, k), 0u);
            }
            v9x_hsw_ps11_lookup3(g, stage);
            return;
        }
        v9x_hsw_ps11_uv(g, stage);
        v9x_hsw_ps11_sample(g, stage, 2u);
        return;

    case V9X_PS11_TEXCOORD:
        for (k = 0u; k < 3u; ++k) {
            v9x_hsw_ps11_mov(g, (v9x_u8)(t + k), v9x_hsw_ps11_tc(stage, k),
                             1u);
        }
        v9x_hsw_ps11_mov(g, (v9x_u8)(t + 3u), v9x_hsw_ps11_imm(1.0f), 0u);
        return;

    case V9X_PS11_TEXKILL:
        /* The smallest of x, y and z, kept across every texkill; the
         * write at the end takes the pixels where it is not negative. */
        v9x_hsw_ps11_sel(g, V9X_HSW_EU_COND_L, V9X_HSW_PS11_G_WORK,
                         v9x_hsw_ps11_tc(stage, 0ul),
                         v9x_hsw_ps11_tc(stage, 1ul));
        v9x_hsw_ps11_sel(g, V9X_HSW_EU_COND_L,
                         *kills ? V9X_HSW_PS11_G_WORK : V9X_HSW_PS11_G_KILL,
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK),
                         v9x_hsw_ps11_tc(stage, 2ul));
        if (*kills) {
            v9x_hsw_ps11_sel(g, V9X_HSW_EU_COND_L, V9X_HSW_PS11_G_KILL,
                             v9x_hsw_ps11_reg(V9X_HSW_PS11_G_KILL),
                             v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
        }
        *kills = 1;
        return;

    case V9X_PS11_TEXBEM:
    case V9X_PS11_TEXBEML:
    {
        /* u + m00 du + m10 dv, v + m01 du + m11 dv, from stage's own
         * matrix (push block registers 4 and 5). */
        v9x_u8 bump = (v9x_u8)(g->desc->const_grf + V9X_HSW_PS11_CONST_BUMP +
                               stage / 2ul);
        v9x_u32 at = 4ul * (stage % 2ul);
        V9X_HSW_PS11_OP du = v9x_hsw_ps11_source(g, &inst->src[0], 0ul, 0ul);
        V9X_HSW_PS11_OP dv = v9x_hsw_ps11_source(g, &inst->src[0], 1ul, 1ul);
        v9x_u8 u = V9X_HSW_PS11_G_PAYLOAD;
        v9x_u8 v = (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + 1u);

        v9x_hsw_ps11_uv(g, stage);
        v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK, du,
                         v9x_hsw_ps11_scalar(bump, at + 0ul));
        v9x_hsw_ps11_add(g, u, v9x_hsw_ps11_reg(u),
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
        v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK, dv,
                         v9x_hsw_ps11_scalar(bump, at + 2ul));
        v9x_hsw_ps11_add(g, u, v9x_hsw_ps11_reg(u),
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
        v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK, du,
                         v9x_hsw_ps11_scalar(bump, at + 1ul));
        v9x_hsw_ps11_add(g, v, v9x_hsw_ps11_reg(v),
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
        v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK, dv,
                         v9x_hsw_ps11_scalar(bump, at + 3ul));
        v9x_hsw_ps11_add(g, v, v9x_hsw_ps11_reg(v),
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
        v9x_hsw_ps11_sample(g, stage, 2u);
        if (inst->op == V9X_PS11_TEXBEML) {
            /* The colour times (blue scale + offset), push block
             * register 6. */
            v9x_u8 lum = (v9x_u8)(g->desc->const_grf +
                                  V9X_HSW_PS11_CONST_LUMINANCE);
            V9X_HSW_PS11_OP blue =
                v9x_hsw_ps11_source(g, &inst->src[0], 2ul, 2ul);

            v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK, blue,
                             v9x_hsw_ps11_scalar(lum, 2ul * stage));
            v9x_hsw_ps11_add(g, V9X_HSW_PS11_G_WORK,
                             v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK),
                             v9x_hsw_ps11_scalar(lum, 2ul * stage + 1ul));
            for (k = 0u; k < 3u; ++k) {
                v9x_hsw_ps11_mul(g, (v9x_u8)(t + k),
                                 v9x_hsw_ps11_reg((v9x_u8)(t + k)),
                                 v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
            }
        }
        return;
    }

    case V9X_PS11_TEXREG2AR:
    case V9X_PS11_TEXREG2GB:
    case V9X_PS11_TEXREG2RGB:
    {
        /* At the source's a and r, g and b, or r and g; b third. */
        static const v9x_u8 from[3][3] = {
            { 3u, 0u, 2u }, { 1u, 2u, 2u }, { 0u, 1u, 2u }
        };
        v9x_u32 which = inst->op == V9X_PS11_TEXREG2AR ? 0ul :
                        inst->op == V9X_PS11_TEXREG2GB ? 1ul : 2ul;

        for (k = 0u; k < 3u; ++k) {
            v9x_hsw_ps11_mov(g, (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + k),
                             v9x_hsw_ps11_source(g, &inst->src[0],
                                                 from[which][k], k),
                             0u);
        }
        v9x_hsw_ps11_lookup2(g, stage);
        return;
    }

    case V9X_PS11_TEXDP3:
    case V9X_PS11_TEXDP3TEX:
        v9x_hsw_ps11_row(g, inst, 0ul);
        if (inst->op == V9X_PS11_TEXDP3) {
            for (k = 0u; k < 4u; ++k) {
                v9x_hsw_ps11_mov(g, (v9x_u8)(t + k),
                                 v9x_hsw_ps11_reg(V9X_HSW_PS11_G_DOT), 0u);
            }
            return;
        }
        v9x_hsw_ps11_mov(g, V9X_HSW_PS11_G_PAYLOAD,
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_DOT), 0u);
        v9x_hsw_ps11_mov(g, (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + 1u),
                         v9x_hsw_ps11_imm(0.0f), 0u);
        v9x_hsw_ps11_mov(g, (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + 2u),
                         v9x_hsw_ps11_imm(0.0f), 0u);
        v9x_hsw_ps11_lookup2(g, stage);
        return;

    case V9X_PS11_TEXM3X2PAD:
    case V9X_PS11_TEXM3X3PAD:
        v9x_hsw_ps11_row(g, inst, *pads);
        ++*pads;
        return;

    case V9X_PS11_TEXM3X2DEPTH:
        /* pad / row, 1 where the row is 0 (the interpreter's rule),
         * saturated: the depth the write carries after the colour. */
        v9x_hsw_ps11_row(g, inst, 1ul);
        *pads = 0ul;
        v9x_hsw_ps11_inv(g, V9X_HSW_PS11_G_WORK,
                         v9x_hsw_ps11_reg((v9x_u8)(V9X_HSW_PS11_G_DOT + 1u)));
        v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_DEPTH,
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_DOT),
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
        v9x_hsw_ps11_cmp(g, V9X_HSW_EU_COND_Z, V9X_HSW_PS11_FLAG_CND,
                         v9x_hsw_ps11_reg((v9x_u8)(V9X_HSW_PS11_G_DOT + 1u)),
                         v9x_hsw_ps11_imm(0.0f));
        v9x_hsw_ps11_pick(g, V9X_HSW_PS11_FLAG_CND, V9X_HSW_PS11_G_DEPTH,
                          v9x_hsw_ps11_imm(1.0f),
                          v9x_hsw_ps11_reg(V9X_HSW_PS11_G_DEPTH));
        v9x_hsw_ps11_mov(g, V9X_HSW_PS11_G_DEPTH,
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_DEPTH), 1u);
        return;

    case V9X_PS11_TEXM3X2TEX:
        v9x_hsw_ps11_row(g, inst, 1ul);
        *pads = 0ul;
        for (k = 0u; k < 2u; ++k) {
            v9x_hsw_ps11_mov(g, (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + k),
                             v9x_hsw_ps11_reg(
                                 (v9x_u8)(V9X_HSW_PS11_G_DOT + k)),
                             0u);
        }
        v9x_hsw_ps11_mov(g, (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + 2u),
                         v9x_hsw_ps11_imm(0.0f), 0u);
        v9x_hsw_ps11_lookup2(g, stage);
        return;

    default:
    {
        V9X_HSW_PS11_OP e[3];

        v9x_hsw_ps11_row(g, inst, 2ul);
        *pads = 0ul;
        if (inst->op == V9X_PS11_TEXM3X3) {
            for (k = 0u; k < 3u; ++k) {
                v9x_hsw_ps11_mov(g, (v9x_u8)(t + k),
                                 v9x_hsw_ps11_reg(
                                     (v9x_u8)(V9X_HSW_PS11_G_DOT + k)),
                                 0u);
            }
            v9x_hsw_ps11_mov(g, (v9x_u8)(t + 3u), v9x_hsw_ps11_imm(1.0f), 0u);
            return;
        }
        if (inst->op == V9X_PS11_TEXM3X3TEX) {
            for (k = 0u; k < 3u; ++k) {
                v9x_hsw_ps11_mov(g, (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + k),
                                 v9x_hsw_ps11_reg(
                                     (v9x_u8)(V9X_HSW_PS11_G_DOT + k)),
                                 0u);
            }
            v9x_hsw_ps11_lookup3(g, stage);
            return;
        }
        /* The eye vector: the three rows' w, or the constant. */
        for (k = 0u; k < 3u; ++k) {
            e[k] = inst->op == V9X_PS11_TEXM3X3VSPEC
                       ? v9x_hsw_ps11_tc(stage - 2ul + k, 3ul)
                       : v9x_hsw_ps11_source(g, &inst->src[1], k, k);
        }
        /* R = 2 (N.E) / (N.N) N - E */
        for (k = 0u; k < 3u; ++k) {
            V9X_HSW_PS11_OP n =
                v9x_hsw_ps11_reg((v9x_u8)(V9X_HSW_PS11_G_DOT + k));

            if (k == 0u) {
                v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK, n, e[k]);
                v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK2, n, n);
            } else {
                v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK3, n, e[k]);
                v9x_hsw_ps11_add(g, V9X_HSW_PS11_G_WORK,
                                 v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK),
                                 v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK3));
                v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK3, n, n);
                v9x_hsw_ps11_add(g, V9X_HSW_PS11_G_WORK2,
                                 v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK2),
                                 v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK3));
            }
        }
        v9x_hsw_ps11_inv(g, V9X_HSW_PS11_G_WORK2,
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK2));
        v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK,
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK),
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK2));
        v9x_hsw_ps11_mul(g, V9X_HSW_PS11_G_WORK,
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK),
                         v9x_hsw_ps11_imm(2.0f));
        for (k = 0u; k < 3u; ++k) {
            v9x_u8 p = (v9x_u8)(V9X_HSW_PS11_G_PAYLOAD + k);

            v9x_hsw_ps11_mul(g, p,
                             v9x_hsw_ps11_reg((v9x_u8)(V9X_HSW_PS11_G_DOT + k)),
                             v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK));
            v9x_hsw_ps11_add(g, p, v9x_hsw_ps11_reg(p),
                             v9x_hsw_ps11_neg(e[k]));
        }
        v9x_hsw_ps11_lookup3(g, stage);
        return;
    }
    }
}

/* send(8) the render target write from g112-g115, EOT; under the kill
 * flag when the shader has texkill. As hsw_eu.c's v9x_hsw_ps_rt_write;
 * Haswell's predicated EOT write was measured
 * (2026-10-30-haswell-ps11-step5a-probe.md). Gen6 kills through the
 * header's pixel mask instead (v9x_snb_ps11_kill_mask): g0 and g1 to m1
 * and m2, the colours to m3-m6, header present, the write unpredicated.
 * Ivy Bridge draws a predicated EOT write whole (the HD 2500 drew all 335
 * of V9XD32 T19 Kill's killed pixels, M-KCC008 boot 65), so it kills as
 * Gen6 does, its header in g110-g111 ahead of the colours
 * (v9x_ivb_ps11_header). A shader with texm3x2depth sends one register
 * more, its depth in g116 after the colour: the SIMD8 write's R, G, B, A,
 * then source depth (hsw_ps20.c's write), the WM told the shader computes
 * depth (V9X_HSW_WM_COMPUTED_DEPTH). Not on Gen6, whose kernel is refused
 * for it. */
static void v9x_hsw_ps11_write(V9X_HSW_PS11_GEN *g, int kill)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u32 function;
    v9x_u32 desc;
    v9x_status status;
    int header = (g->gen6 || g->ivb) && kill;
    v9x_u8 depth = g->program->depth != 0ul ? 1u : 0u;

    status = g->gen6 ?
        v9x_intel_snb_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 0u,
                                     &function) :
        v9x_intel_hsw_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 0u,
                                     &function);
    if (status != V9X_STATUS_OK ||
        v9x_intel_hsw_eu_send_desc((v9x_u8)((header ? 6u : 4u) + depth), 0u,
                                   header ? 1u : 0u, function, &desc) !=
            V9X_STATUS_OK) {
        g->failed = 1;
        return;
    }
    v9x_hsw_ps11_inst(&inst, V9X_HSW_EU_OP_SEND, 0u);
    inst.sfid = V9X_HSW_SFID_DP_RC;
    inst.eot = 1u;
    inst.desc = desc;
    inst.dst = v9x_hsw_ps11_null();
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.src0 = v9x_hsw_ps11_reg(V9X_HSW_PS11_G_OUT);
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    if (kill && !header) {
        inst.pred_ctrl = 1u;
        inst.flag_subreg = V9X_HSW_PS11_FLAG_KILL;
    }
    if (header && g->ivb) {
        v9x_snb_ps11_kill_mask(g);
        v9x_ivb_ps11_header(g);
        inst.src0.nr = V9X_HSW_PS11_G_HEADER;
    } else if (header) {
        v9x_snb_ps11_kill_mask(g);
        v9x_snb_ps11_to_mrf(g, V9X_SNB_PS_MRF, 0u, 2u);
        v9x_snb_ps11_to_mrf(g, (v9x_u8)(V9X_SNB_PS_MRF + 2u),
                            V9X_HSW_PS11_G_OUT, 4u);
    } else if (g->gen6) {
        v9x_snb_ps11_to_mrf(g, V9X_SNB_PS_MRF, V9X_HSW_PS11_G_OUT, 4u);
    }
    if (g->gen6) {
        v9x_snb_ps11_from_mrf(&inst);
    }
    v9x_hsw_ps11_emit(g, &inst);
}

void v9x_intel_hsw_ps11_constants(const V9X_PS11_ENV *env,
                                  v9x_u32 out[V9X_HSW_PS11_CONST_DWORDS])
{
    v9x_u32 k;
    v9x_u32 c;
    float value;

    for (k = 0ul; k < V9X_HSW_PS11_CONST_DWORDS; ++k) {
        out[k] = 0ul;
    }
    /* Clamped where the kernels read them (ddi8-on-win9x.md section 6). */
    for (k = 0ul; k < 8ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            value = env->c[k][c];
            value = value > 1.0f ? 1.0f : value < -1.0f ? -1.0f : value;
            out[(k / 2ul) * 8ul + 4ul * (k % 2ul) + c] =
                v9x_hsw_ps11_bits(value);
        }
    }
    for (k = 0ul; k < 4ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            out[((v9x_u32)V9X_HSW_PS11_CONST_BUMP + k / 2ul) * 8ul +
                4ul * (k % 2ul) + c] = v9x_hsw_ps11_bits(env->bump[k][c]);
        }
        out[(v9x_u32)V9X_HSW_PS11_CONST_LUMINANCE * 8ul + 2ul * k] =
            v9x_hsw_ps11_bits(env->luminance[k][0]);
        out[(v9x_u32)V9X_HSW_PS11_CONST_LUMINANCE * 8ul + 2ul * k + 1ul] =
            v9x_hsw_ps11_bits(env->luminance[k][1]);
    }
}

static v9x_status v9x_hsw_ps11_build_for(v9x_u32 *out, v9x_u32 capacity,
                                         const V9X_PS11_PROGRAM *program,
                                         const struct v9x_hsw_ps11_desc *desc,
                                         v9x_u32 *used, int gen6, int ivb)
{
    V9X_HSW_PS11_GEN g;
    v9x_u32 pads = 0ul;
    int kills = 0;
    v9x_u32 i;
    v9x_u32 c;

    if (out == 0 || program == 0 || desc == 0 || used == 0 ||
        (gen6 && program->depth != 0ul) ||
        desc->const_grf <= V9X_HSW_PS11_G_BARY + 1u ||
        (v9x_u32)desc->const_grf + V9X_HSW_PS11_CONST_GRFS >
            (v9x_u32)desc->setup_grf ||
        (v9x_u32)desc->setup_grf + 2ul * V9X_HSW_PS11_ATTRIBUTES >
            (v9x_u32)V9X_HSW_PS11_G_R) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    g.out = out;
    g.capacity = capacity;
    g.used = 0ul;
    g.failed = 0;
    g.gen6 = gen6;
    g.ivb = ivb;
    g.program = program;
    g.desc = desc;

    /* r0 starts at zero, so a channel the shader leaves is defined. */
    for (c = 0ul; c < 4ul; ++c) {
        v9x_hsw_ps11_mov(&g, (v9x_u8)(V9X_HSW_PS11_G_R + c),
                         v9x_hsw_ps11_imm(0.0f), 0u);
    }
    /* The inputs and coordinate sets the shader reads, interpolated. */
    for (i = 0ul; i < 2ul; ++i) {
        if ((program->inputs & (1ul << i)) == 0ul) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            v9x_hsw_ps11_pln(&g, (v9x_u8)(V9X_HSW_PS11_G_V + 4ul * i + c), i,
                             c);
        }
    }
    for (i = 0ul; i < 4ul; ++i) {
        if ((program->coords & (1ul << i)) == 0ul) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            v9x_hsw_ps11_pln(&g, (v9x_u8)(V9X_HSW_PS11_G_TC + 4ul * i + c),
                             V9X_HSW_PS11_ATTR_TEXCOORD + i, c);
        }
    }

    for (i = 0ul; i < program->count; ++i) {
        const V9X_PS11_INST *inst = &program->inst[i];

        if (inst->op == V9X_PS11_NOP) {
            continue;
        }
        if (V9X_PS11_IS_TEXTURE(inst->op)) {
            v9x_hsw_ps11_texture(&g, inst, &pads, &kills);
            continue;
        }
        /* A co-issued pair reads its sources before either writes. */
        v9x_hsw_ps11_arithmetic(&g, inst, 0ul);
        if (i + 1ul < program->count && program->inst[i + 1ul].coissue) {
            v9x_hsw_ps11_arithmetic(&g, &program->inst[i + 1ul], 1ul);
            v9x_hsw_ps11_commit(&g, inst, 0ul);
            v9x_hsw_ps11_commit(&g, &program->inst[i + 1ul], 1ul);
            ++i;
            continue;
        }
        v9x_hsw_ps11_commit(&g, inst, 0ul);
    }

    /* Fog blends the clamped result, so it is saturated first; without fog
     * the render target's own clamp does the same. */
    for (c = 0ul; c < 4ul; ++c) {
        v9x_hsw_ps11_mov(&g, (v9x_u8)(V9X_HSW_PS11_G_OUT + c),
                         v9x_hsw_ps11_reg((v9x_u8)(V9X_HSW_PS11_G_R + c)),
                         desc->fog ? 1u : 0u);
    }
    /* Fog: colour = (colour - fog) f + fog, f the specular alpha. */
    if (desc->fog) {
        v9x_hsw_ps11_pln(&g, V9X_HSW_PS11_G_FOG, 1ul, 3ul);
        for (c = 0ul; c < 3ul; ++c) {
            float fog = v9x_hsw_ps11_value(desc->fog_rgb[c]);

            v9x_hsw_ps11_add(&g, V9X_HSW_PS11_G_WORK,
                             v9x_hsw_ps11_reg(
                                 (v9x_u8)(V9X_HSW_PS11_G_OUT + c)),
                             v9x_hsw_ps11_imm(-fog));
            v9x_hsw_ps11_mul(&g, V9X_HSW_PS11_G_WORK,
                             v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK),
                             v9x_hsw_ps11_reg(V9X_HSW_PS11_G_FOG));
            v9x_hsw_ps11_add(&g, (v9x_u8)(V9X_HSW_PS11_G_OUT + c),
                             v9x_hsw_ps11_reg(V9X_HSW_PS11_G_WORK),
                             v9x_hsw_ps11_imm(fog));
        }
    }
    if (kills) {
        v9x_hsw_ps11_cmp(&g, V9X_HSW_EU_COND_GE, V9X_HSW_PS11_FLAG_KILL,
                         v9x_hsw_ps11_reg(V9X_HSW_PS11_G_KILL),
                         v9x_hsw_ps11_imm(0.0f));
    }
    v9x_hsw_ps11_write(&g, kills);
    if (g.failed) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *used = g.used;
    return V9X_STATUS_OK;
}

v9x_status v9x_intel_hsw_ps11_build(v9x_u32 *out, v9x_u32 capacity,
                                    const V9X_PS11_PROGRAM *program,
                                    const struct v9x_hsw_ps11_desc *desc,
                                    v9x_u32 *used)
{
    return v9x_hsw_ps11_build_for(out, capacity, program, desc, used, 0, 0);
}

v9x_status v9x_intel_snb_ps11_build(v9x_u32 *out, v9x_u32 capacity,
                                    const V9X_PS11_PROGRAM *program,
                                    const struct v9x_hsw_ps11_desc *desc,
                                    v9x_u32 *used)
{
    return v9x_hsw_ps11_build_for(out, capacity, program, desc, used, 1, 0);
}

v9x_status v9x_intel_ivb_ps11_build(v9x_u32 *out, v9x_u32 capacity,
                                    const V9X_PS11_PROGRAM *program,
                                    const struct v9x_hsw_ps11_desc *desc,
                                    v9x_u32 *used)
{
    return v9x_hsw_ps11_build_for(out, capacity, program, desc, used, 0, 1);
}
