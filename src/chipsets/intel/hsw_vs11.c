/*
 * Haswell vertex kernels from Direct3D 8 vertex shaders
 * (include\velocity9x\intel_hsw_vs11.h).
 *
 * Each 1.x instruction becomes a few Align16 SIMD4x2 instructions, in the
 * order the program gives them. Where Direct3D's instruction is more than
 * one EU instruction and its destination is a register a source reads, the
 * result is built in scratch and moved out, so every source is read before
 * the destination changes, as the interpreter (r3d_vs11.c) reads them.
 */
#include "velocity9x/intel_hsw_vs11.h"
#include "velocity9x/intel_hsw_eu.h"

#define V9X_HSW_V11_XYZW V9X_HSW_EU_SWIZZLE_XYZW
#define V9X_HSW_V11_M_X  ((v9x_u8)0x1u)
#define V9X_HSW_V11_M_Y  ((v9x_u8)0x2u)
#define V9X_HSW_V11_M_Z  ((v9x_u8)0x4u)
#define V9X_HSW_V11_M_W  ((v9x_u8)0x8u)
#define V9X_HSW_V11_M_ALL ((v9x_u8)0xfu)

#define V9X_HSW_V11_ZERO  ((v9x_u32)0x00000000ul)
#define V9X_HSW_V11_ONE   ((v9x_u32)0x3f800000ul)
#define V9X_HSW_V11_HALF  ((v9x_u32)0x3f000000ul)
#define V9X_HSW_V11_MINUS ((v9x_u32)0xbf800000ul)
#define V9X_HSW_V11_BIG   ((v9x_u32)0x7f7ffffful)
#define V9X_HSW_V11_16    ((v9x_u32)0x41800000ul)
#define V9X_HSW_V11_32    ((v9x_u32)0x42000000ul)
#define V9X_HSW_V11_P128  ((v9x_u32)0x43000000ul)
#define V9X_HSW_V11_M128  ((v9x_u32)0xc3000000ul)

#define V9X_HSW_V11_URB_HEADER ((v9x_u8)112u)
#define V9X_HSW_V11_VUE_HEADER ((v9x_u8)113u)
#define V9X_HSW_V11_POSITION   ((v9x_u8)114u)
#define V9X_HSW_V11_ATTRIBUTES ((v9x_u8)115u)
#define V9X_HSW_V11_MASK_BYTE  ((v9x_u8)20u)
#define V9X_HSW_V11_CHANNEL_MASKS ((v9x_u32)0x0000ff00ul)

/* Registers after the inputs, as offsets from the first; then the
 * temporaries the program names, one each in their order (vs_3_0's
 * r0-r31 and the walk's hidden ones, r3d_vs20.c), then with pulled
 * constants the sampler ld's payload (u in x, 0 in y-w), then where an
 * instruction is predicated or saturated its result before the write. */
#define V9X_HSW_V11_OD       0u     /* oD0, oD1 */
#define V9X_HSW_V11_OT       2u     /* oT0-oT7 */
#define V9X_HSW_V11_OFOG     10u
#define V9X_HSW_V11_OPTS     11u
#define V9X_HSW_V11_ABASE    12u
#define V9X_HSW_V11_FETCH    13u    /* 13-16, in turn */
#define V9X_HSW_V11_FETCHES  4u
#define V9X_HSW_V11_S0       17u
#define V9X_HSW_V11_S1       18u
#define V9X_HSW_V11_S2       19u
#define V9X_HSW_V11_FIXED    20u
#define V9X_HSW_V11_NO_TEMP  ((v9x_u8)0xffu)

typedef struct v9x_hsw_eu_operand V9X_HSW_V11_OP;

typedef struct v9x_hsw_v11 {
    v9x_u32 *out;
    v9x_u32 capacity;
    v9x_u32 used;
    int failed;
    const V9X_VS11_PROGRAM *p;
    v9x_u8 input;       /* first input GRF */
    v9x_u8 base;        /* first register after the inputs */
    v9x_s32 bias;       /* the constant offset a0 holds, n of c[a0.x + n] */
    v9x_u8 component;   /* and which of Direct3D's a0.xyzw */
    const v9x_u8 *slot; /* the pushed vec4 of each constant; null: its own */
    v9x_s32 low;        /* a0's clamp */
    v9x_s32 high;
    v9x_u32 fetch;      /* the next fetch register */
    /* Pulled constants (2026-12-22): what each fetch register holds - a
     * component of a0 and n, under a0's generation - and when it was
     * last used, so the same c[a0 + n] read again (a skinning shader's
     * position and normal by one matrix) is not pulled twice. */
    v9x_u32 a0_gen;
    v9x_u32 held_gen[V9X_HSW_V11_FETCHES];
    v9x_s32 held_n[V9X_HSW_V11_FETCHES];
    v9x_u8 held_component[V9X_HSW_V11_FETCHES];
    v9x_u32 held_used[V9X_HSW_V11_FETCHES];
    v9x_u32 uses;
    int pull;           /* c[a0 + n] pulled: abase holds texel indices */
    v9x_u8 pull_slot;   /* the pushed vec4 whose x is the pull base */
    v9x_u8 temp[V9X_VS_TEMPS_MAX];  /* each temporary's GRF */
    v9x_u32 temps;
    v9x_u8 payload;     /* the pull payload's GRF */
    v9x_u8 result;      /* a gated instruction's result GRF */
    int redirect;       /* the destination is `result` */
    const V9X_VS11_INST *gate;  /* a gated a0 write, in set_a0 */
} V9X_HSW_V11;

static void v9x_hsw_v11_zero(void *object, v9x_u32 bytes)
{
    v9x_u8 *p = (v9x_u8 *)object;

    while (bytes-- != 0ul) {
        *p++ = 0u;
    }
}

static void v9x_hsw_v11_emit(V9X_HSW_V11 *g, const struct v9x_hsw_eu_inst *inst)
{
    v9x_u32 words[4];
    v9x_u32 i;

    if (g->failed) {
        return;
    }
    if (v9x_intel_hsw_eu_encode(inst, words) != V9X_STATUS_OK) {
        g->failed = 1;
        return;
    }
    if (g->out != 0) {
        if (g->used > g->capacity || g->capacity - g->used < 4ul) {
            g->failed = 2;
            return;
        }
        for (i = 0ul; i < 4ul; ++i) {
            g->out[g->used + i] = words[i];
        }
    }
    g->used += 4ul;
}

static V9X_HSW_V11_OP v9x_hsw_v11_reg(v9x_u8 nr, v9x_u8 swizzle)
{
    V9X_HSW_V11_OP op;

    v9x_hsw_v11_zero(&op, sizeof(op));
    op.file = V9X_HSW_EU_FILE_GRF;
    op.type = V9X_HSW_EU_TYPE_F;
    op.nr = nr;
    op.vstride = V9X_HSW_EU_VSTRIDE_4;
    op.chan = swizzle;
    return op;
}

static v9x_u8 v9x_hsw_v11_at(const V9X_HSW_V11 *g, v9x_u32 which)
{
    return (v9x_u8)(g->base + which);
}

static V9X_HSW_V11_OP v9x_hsw_v11_imm(v9x_u32 bits)
{
    V9X_HSW_V11_OP op;

    v9x_hsw_v11_zero(&op, sizeof(op));
    op.file = V9X_HSW_EU_FILE_IMM;
    op.type = V9X_HSW_EU_TYPE_F;
    op.imm = bits;
    return op;
}

static V9X_HSW_V11_OP v9x_hsw_v11_null(void)
{
    V9X_HSW_V11_OP op;

    v9x_hsw_v11_zero(&op, sizeof(op));
    op.file = V9X_HSW_EU_FILE_ARF;
    op.type = V9X_HSW_EU_TYPE_F;
    op.vstride = V9X_HSW_EU_VSTRIDE_4;
    op.chan = V9X_HSW_V11_M_ALL;
    return op;
}

/* Every component the swizzle's w: a scalar instruction's source. */
static V9X_HSW_V11_OP v9x_hsw_v11_scalar(V9X_HSW_V11_OP op)
{
    v9x_u8 w = (v9x_u8)((op.chan >> 6) & 3u);

    op.chan = (v9x_u8)(w * 0x55u);
    return op;
}

/* Component k of the swizzle replicated. */
static V9X_HSW_V11_OP v9x_hsw_v11_comp(V9X_HSW_V11_OP op, v9x_u32 k)
{
    v9x_u8 c = (v9x_u8)((op.chan >> (2u * k)) & 3u);

    op.chan = (v9x_u8)(c * 0x55u);
    return op;
}

/* The swizzle's components x, y and z in x to z; w stays. */
static V9X_HSW_V11_OP v9x_hsw_v11_turn(V9X_HSW_V11_OP op, v9x_u32 x,
                                       v9x_u32 y, v9x_u32 z)
{
    v9x_u32 chan = op.chan;

    op.chan = (v9x_u8)(((chan >> (2u * x)) & 3u) |
                       (((chan >> (2u * y)) & 3u) << 2) |
                       (((chan >> (2u * z)) & 3u) << 4) | (chan & 0xc0u));
    return op;
}

static V9X_HSW_V11_OP v9x_hsw_v11_abs(V9X_HSW_V11_OP op)
{
    op.mod = V9X_HSW_EU_MOD_ABS;    /* |x|: a negate under it is moot */
    return op;
}

static V9X_HSW_V11_OP v9x_hsw_v11_neg(V9X_HSW_V11_OP op)
{
    op.mod = (v9x_u8)(op.mod ^ V9X_HSW_EU_MOD_NEG);
    return op;
}

static void v9x_hsw_v11_inst(struct v9x_hsw_eu_inst *inst, v9x_u8 opcode,
                             v9x_u8 dst, v9x_u8 mask)
{
    v9x_hsw_v11_zero(inst, sizeof(*inst));
    inst->opcode = opcode;
    inst->exec_size = V9X_HSW_EU_EXEC_8;
    inst->align16 = 1u;
    inst->dst = v9x_hsw_v11_reg(dst, mask);
}

static void v9x_hsw_v11_op(V9X_HSW_V11 *g, v9x_u8 opcode, v9x_u8 dst,
                           v9x_u8 mask, V9X_HSW_V11_OP a, V9X_HSW_V11_OP b,
                           v9x_u8 saturate)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_v11_inst(&inst, opcode, dst, mask);
    inst.saturate = saturate;
    inst.src0 = a;
    if (opcode != V9X_HSW_EU_OP_MOV && opcode != V9X_HSW_EU_OP_FRC) {
        inst.src1 = b;
    }
    v9x_hsw_v11_emit(g, &inst);
}

static void v9x_hsw_v11_mov(V9X_HSW_V11 *g, v9x_u8 dst, v9x_u8 mask,
                            V9X_HSW_V11_OP a, v9x_u8 saturate)
{
    v9x_hsw_v11_op(g, V9X_HSW_EU_OP_MOV, dst, mask, a, a, saturate);
}

/* (+f0.0) mov, or (-f0.0) with invert. */
static void v9x_hsw_v11_pmov(V9X_HSW_V11 *g, v9x_u8 dst, v9x_u8 mask,
                             V9X_HSW_V11_OP a, v9x_u8 invert)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_MOV, dst, mask);
    inst.pred_ctrl = 1u;
    inst.pred_inv = invert;
    inst.src0 = a;
    v9x_hsw_v11_emit(g, &inst);
}

static void v9x_hsw_v11_cmp(V9X_HSW_V11 *g, v9x_u8 cond, V9X_HSW_V11_OP a,
                            V9X_HSW_V11_OP b)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_CMP, 0u, V9X_HSW_V11_M_ALL);
    inst.dst = v9x_hsw_v11_null();
    inst.cond_mod = cond;
    inst.src0 = a;
    inst.src1 = b;
    v9x_hsw_v11_emit(g, &inst);
}

/* sel.cond: min (L) or max (GE). */
static void v9x_hsw_v11_sel(V9X_HSW_V11 *g, v9x_u8 cond, v9x_u8 dst,
                            v9x_u8 mask, V9X_HSW_V11_OP a, V9X_HSW_V11_OP b)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_SEL, dst, mask);
    inst.cond_mod = cond;
    inst.src0 = a;
    inst.src1 = b;
    v9x_hsw_v11_emit(g, &inst);
}

/* MATH into all four components of dst (a scratch register). */
static void v9x_hsw_v11_math(V9X_HSW_V11 *g, v9x_u8 function, v9x_u8 dst,
                             V9X_HSW_V11_OP a, V9X_HSW_V11_OP b)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_MATH, dst, V9X_HSW_V11_M_ALL);
    inst.cond_mod = function;
    inst.src0 = a;
    inst.src1 = function == V9X_HSW_EU_MATH_POW ? b : v9x_hsw_v11_null();
    v9x_hsw_v11_emit(g, &inst);
}

/* The URB header, the VUE header slot, and the end: as hsw_vs.c's. */
static void v9x_hsw_v11_header(V9X_HSW_V11 *g)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_v11_zero(&inst, sizeof(inst));
    inst.opcode = V9X_HSW_EU_OP_MOV;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.mask_disable = 1u;
    inst.dst.file = V9X_HSW_EU_FILE_GRF;
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.dst.nr = V9X_HSW_V11_URB_HEADER;
    inst.dst.hstride = V9X_HSW_EU_HSTRIDE_1;
    inst.src0.file = V9X_HSW_EU_FILE_GRF;
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    inst.src0.vstride = V9X_HSW_EU_VSTRIDE_8;
    inst.src0.width = V9X_HSW_EU_WIDTH_8;
    inst.src0.hstride = V9X_HSW_EU_HSTRIDE_1;
    v9x_hsw_v11_emit(g, &inst);

    v9x_hsw_v11_zero(&inst, sizeof(inst));
    inst.opcode = V9X_HSW_EU_OP_OR;
    inst.exec_size = V9X_HSW_EU_EXEC_1;
    inst.mask_disable = 1u;
    inst.dst.file = V9X_HSW_EU_FILE_GRF;
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.dst.nr = V9X_HSW_V11_URB_HEADER;
    inst.dst.subnr = V9X_HSW_V11_MASK_BYTE;
    inst.dst.hstride = V9X_HSW_EU_HSTRIDE_1;
    inst.src0.file = V9X_HSW_EU_FILE_GRF;
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    inst.src0.subnr = V9X_HSW_V11_MASK_BYTE;
    inst.src1.file = V9X_HSW_EU_FILE_IMM;
    inst.src1.type = V9X_HSW_EU_TYPE_UD;
    inst.src1.imm = V9X_HSW_V11_CHANNEL_MASKS;
    v9x_hsw_v11_emit(g, &inst);

    v9x_hsw_v11_mov(g, V9X_HSW_V11_VUE_HEADER, V9X_HSW_V11_M_ALL,
                    v9x_hsw_v11_imm(V9X_HSW_V11_ZERO), 0u);
}

/* A URB write of the header and `outputs` registers after it, at `offset`
 * pairs of slots; the thread's end with eot. */
static void v9x_hsw_v11_write(V9X_HSW_V11 *g, v9x_u8 outputs,
                              v9x_u32 offset, v9x_u8 eot)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u32 function;
    v9x_u32 desc;

    if (v9x_intel_hsw_eu_urb_write_fc(offset, 1u, eot, &function) !=
            V9X_STATUS_OK ||
        v9x_intel_hsw_eu_send_desc((v9x_u8)(1u + outputs), 0u,
                                   1u, function, &desc) != V9X_STATUS_OK) {
        g->failed = 1;
        return;
    }
    v9x_hsw_v11_zero(&inst, sizeof(inst));
    inst.opcode = V9X_HSW_EU_OP_SEND;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.sfid = V9X_HSW_SFID_URB;
    inst.eot = eot;
    inst.desc = desc;
    inst.dst.file = V9X_HSW_EU_FILE_ARF;
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.dst.hstride = V9X_HSW_EU_HSTRIDE_1;
    inst.src0.file = V9X_HSW_EU_FILE_GRF;
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    inst.src0.nr = V9X_HSW_V11_URB_HEADER;
    inst.src0.vstride = V9X_HSW_EU_VSTRIDE_8;
    inst.src0.width = V9X_HSW_EU_WIDTH_8;
    inst.src0.hstride = V9X_HSW_EU_HSTRIDE_1;
    v9x_hsw_v11_emit(g, &inst);
}

static void v9x_hsw_v11_end(V9X_HSW_V11 *g, v9x_u8 outputs)
{
    v9x_hsw_v11_write(g, outputs, 0ul, 1u);
}

/*
 * a0.0-a0.7 from the address base: each vertex's byte address (in the low
 * word of its x, abase or the register given) plus 0, 4, 8, 12 for its
 * four components: add(8) a0.0<1>:uw base<8;4,0>:uw 0xc840c840:uv. From
 * another of its components at that dword.
 */
static void v9x_hsw_v11_load_a0(V9X_HSW_V11 *g, v9x_u8 from,
                                v9x_u8 component)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_v11_zero(&inst, sizeof(inst));
    inst.opcode = V9X_HSW_EU_OP_ADD;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.dst.file = V9X_HSW_EU_FILE_ARF;
    inst.dst.type = V9X_HSW_EU_TYPE_UW;
    inst.dst.nr = V9X_HSW_EU_ARF_A0;
    inst.dst.hstride = V9X_HSW_EU_HSTRIDE_1;
    inst.src0.file = V9X_HSW_EU_FILE_GRF;
    inst.src0.type = V9X_HSW_EU_TYPE_UW;
    inst.src0.nr = from;
    inst.src0.subnr = (v9x_u8)(component * 4u);
    inst.src0.vstride = V9X_HSW_EU_VSTRIDE_8;
    inst.src0.width = V9X_HSW_EU_WIDTH_4;
    inst.src0.hstride = V9X_HSW_EU_HSTRIDE_0;
    inst.src1.file = V9X_HSW_EU_FILE_IMM;
    inst.src1.type = V9X_HSW_EU_TYPE_IMM_UV;
    inst.src1.imm = 0xc840c840ul;
    v9x_hsw_v11_emit(g, &inst);
}

/* f0.0 from an instruction's predicate (vs_3_0): set in each channel
 * whose component of the predicate register is not 0. */
static void v9x_hsw_v11_flag(V9X_HSW_V11 *g, const V9X_VS11_INST *in)
{
    v9x_hsw_v11_cmp(g, V9X_HSW_EU_COND_NZ,
                    v9x_hsw_v11_reg(g->temp[(in->pred[0] - 1u) %
                                            V9X_VS_TEMPS_MAX],
                                    in->pred[1]),
                    v9x_hsw_v11_imm(V9X_HSW_V11_ZERO));
}

/* A gated a0 write: what set_a0 built in `built` (s2) into abase where
 * the predicate holds. Nothing when not gated. */
static void v9x_hsw_v11_gate_a0(V9X_HSW_V11 *g, v9x_u8 built, v9x_u8 mask)
{
    struct v9x_hsw_eu_inst inst;
    V9X_HSW_V11_OP from;

    if (g->gate == 0) {
        return;
    }
    v9x_hsw_v11_flag(g, g->gate);
    v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_MOV,
                     v9x_hsw_v11_at(g, V9X_HSW_V11_ABASE), mask);
    inst.pred_ctrl = 1u;
    inst.pred_inv = g->gate->pred[2];
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    from = v9x_hsw_v11_reg(built, V9X_HSW_V11_XYZW);
    from.type = V9X_HSW_EU_TYPE_UD;
    inst.src0 = from;
    v9x_hsw_v11_emit(g, &inst);
}

/* mov a0.x, src: floor, clamp, scale to a byte address from g0, convert,
 * then a0. mova, from 2.0, writes any of the four and rounds. */
static void v9x_hsw_v11_set_a0(V9X_HSW_V11 *g, V9X_HSW_V11_OP src,
                               v9x_u8 mask, int round)
{
    v9x_u8 s0 = v9x_hsw_v11_at(g, V9X_HSW_V11_S0);
    v9x_u8 s1 = v9x_hsw_v11_at(g, V9X_HSW_V11_S1);
    v9x_u8 abase = v9x_hsw_v11_at(g, V9X_HSW_V11_ABASE);
    V9X_HSW_V11_OP x = v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW);
    struct v9x_hsw_eu_inst inst;
    float low = (float)g->low;
    float high = (float)g->high;
    const v9x_u32 *lb = (const v9x_u32 *)&low;
    const v9x_u32 *hb = (const v9x_u32 *)&high;

    ++g->a0_gen;        /* every pulled constant held is stale */

    v9x_hsw_v11_mov(g, s0, mask, src, 0u);
    if (round) {
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_ADD, s0, mask, x,
                       v9x_hsw_v11_imm(V9X_HSW_V11_HALF), 0u);
    }
    v9x_hsw_v11_op(g, V9X_HSW_EU_OP_FRC, s1, mask, x, x, 0u);
    v9x_hsw_v11_op(g, V9X_HSW_EU_OP_ADD, s0, mask, x,
                   v9x_hsw_v11_neg(v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW)),
                   0u);
    v9x_hsw_v11_sel(g, V9X_HSW_EU_COND_GE, s0, mask, x,
                    v9x_hsw_v11_imm(*lb));
    v9x_hsw_v11_sel(g, V9X_HSW_EU_COND_L, s0, mask, x,
                    v9x_hsw_v11_imm(*hb));
    if (g->gate != 0) {
        /* Gated (vs_3_0): built in s2, moved to abase where it holds. */
        abase = v9x_hsw_v11_at(g, V9X_HSW_V11_S2);
    }
    if (g->pull) {
        V9X_HSW_V11_OP pull_base;

        /* abase:ud = the index, plus the draw's base: the texel. */
        v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_MOV, abase, mask);
        inst.dst.type = V9X_HSW_EU_TYPE_UD;
        inst.src0 = x;
        v9x_hsw_v11_emit(g, &inst);
        pull_base = v9x_hsw_v11_reg((v9x_u8)(1u + g->pull_slot / 2u), 0x00u);
        pull_base.subnr = (v9x_u8)((g->pull_slot % 2u) * 16u);
        pull_base.vstride = V9X_HSW_EU_VSTRIDE_0;
        pull_base.type = V9X_HSW_EU_TYPE_UD;
        v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_ADD, abase, mask);
        inst.dst.type = V9X_HSW_EU_TYPE_UD;
        inst.src0 = v9x_hsw_v11_reg(abase, V9X_HSW_V11_XYZW);
        inst.src0.type = V9X_HSW_EU_TYPE_UD;
        inst.src1 = pull_base;
        v9x_hsw_v11_emit(g, &inst);
        v9x_hsw_v11_gate_a0(g, abase, mask);
        g->bias = 0;
        return;
    }
    v9x_hsw_v11_op(g, V9X_HSW_EU_OP_MUL, s0, mask, x,
                   v9x_hsw_v11_imm(V9X_HSW_V11_16), 0u);
    v9x_hsw_v11_op(g, V9X_HSW_EU_OP_ADD, s0, mask, x,
                   v9x_hsw_v11_imm(V9X_HSW_V11_32), 0u);
    /* mov abase.x:ud s0.x:f */
    v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_MOV, abase, mask);
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.src0 = x;
    v9x_hsw_v11_emit(g, &inst);
    v9x_hsw_v11_gate_a0(g, abase, mask);
    abase = v9x_hsw_v11_at(g, V9X_HSW_V11_ABASE);
    g->component = (mask & 1u) != 0u ? 0u : (mask & 2u) != 0u ? 1u
                   : (mask & 4u) != 0u ? 2u : 3u;
    v9x_hsw_v11_load_a0(g, abase, g->component);
    g->bias = 0;
}

/* c[a0.x + n] into the fetch register: mov(8) fetch<1>:f r[a0.0, 16
 * (n - bias)]<VxH;1,0>:f, reloading a0 first when that offset is past the
 * immediate's reach. */
static v9x_u8 v9x_hsw_v11_fetch(V9X_HSW_V11 *g, v9x_s32 n,
                                v9x_u8 component)
{
    v9x_u8 fetch = v9x_hsw_v11_at(g, V9X_HSW_V11_FETCH + g->fetch);
    struct v9x_hsw_eu_inst inst;
    v9x_s32 offset;

    if (g->pull) {
        v9x_u8 payload = g->payload;
        V9X_HSW_V11_OP texel;
        v9x_u32 function;
        v9x_u32 desc;
        v9x_u32 k;
        v9x_u32 victim = 0ul;

        /* Held already, or the register least lately used: at most four
         * a instruction, so none it reads is taken. */
        ++g->uses;
        for (k = 0ul; k < V9X_HSW_V11_FETCHES; ++k) {
            if (g->held_gen[k] == g->a0_gen + 1ul && g->held_n[k] == n &&
                g->held_component[k] == component) {
                g->held_used[k] = g->uses;
                return v9x_hsw_v11_at(g, V9X_HSW_V11_FETCH + k);
            }
            if (g->held_used[k] < g->held_used[victim]) {
                victim = k;
            }
        }
        fetch = v9x_hsw_v11_at(g, V9X_HSW_V11_FETCH + victim);
        g->held_gen[victim] = g->a0_gen + 1ul;
        g->held_n[victim] = n;
        g->held_component[victim] = component;
        g->held_used[victim] = g->uses;

        /* payload.x:ud = abase.c:ud + n, the texel of c[a0.c + n]; then
         * send(8) fetch, ld SIMD4x2 from the pull entry: each vertex's
         * ck in its half (Mesa's Gen7 pull constant load, mlen 1). */
        texel = v9x_hsw_v11_reg(v9x_hsw_v11_at(g, V9X_HSW_V11_ABASE),
                                (v9x_u8)(component * 0x55u));
        texel.type = V9X_HSW_EU_TYPE_UD;
        v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_ADD, payload, V9X_HSW_V11_M_X);
        inst.dst.type = V9X_HSW_EU_TYPE_UD;
        inst.src0 = texel;
        inst.src1.file = V9X_HSW_EU_FILE_IMM;
        inst.src1.type = V9X_HSW_EU_TYPE_D;
        inst.src1.imm = (v9x_u32)n;
        v9x_hsw_v11_emit(g, &inst);
        if (v9x_intel_hsw_eu_sampler_fc(V9X_HSW_SAMPLER_SIMD4X2,
                                        V9X_HSW_SAMPLE_LD, 0u,
                                        (v9x_u8)V9X_HSW_VS11_PULL_ENTRY,
                                        &function) != V9X_STATUS_OK ||
            v9x_intel_hsw_eu_send_desc(1u, 1u, 0u, function, &desc) !=
                V9X_STATUS_OK) {
            g->failed = 1;
            return fetch;
        }
        v9x_hsw_v11_zero(&inst, sizeof(inst));
        inst.opcode = V9X_HSW_EU_OP_SEND;
        inst.exec_size = V9X_HSW_EU_EXEC_8;
        inst.sfid = V9X_HSW_SFID_SAMPLER;
        inst.desc = desc;
        inst.dst.file = V9X_HSW_EU_FILE_GRF;
        inst.dst.type = V9X_HSW_EU_TYPE_UD;
        inst.dst.nr = fetch;
        inst.dst.hstride = V9X_HSW_EU_HSTRIDE_1;
        inst.src0.file = V9X_HSW_EU_FILE_GRF;
        inst.src0.type = V9X_HSW_EU_TYPE_UD;
        inst.src0.nr = payload;
        inst.src0.vstride = V9X_HSW_EU_VSTRIDE_8;
        inst.src0.width = V9X_HSW_EU_WIDTH_8;
        inst.src0.hstride = V9X_HSW_EU_HSTRIDE_1;
        v9x_hsw_v11_emit(g, &inst);
        return fetch;
    }
    g->fetch = (g->fetch + 1ul) % V9X_HSW_V11_FETCHES;
    if (component != g->component) {
        v9x_hsw_v11_load_a0(g, v9x_hsw_v11_at(g, V9X_HSW_V11_ABASE),
                            component);
        g->component = component;
        g->bias = 0;
    }
    offset = (n - g->bias) * 16;

    /* An immediate that is not whole registers does not carry on the
     * HD 4600 (intel_hsw_eu.h): a0 reloaded for it instead. */
    if (offset < -512 || offset > 511 || (offset & 31) != 0) {
        v9x_u8 s2 = v9x_hsw_v11_at(g, V9X_HSW_V11_S2);
        V9X_HSW_V11_OP base;

        /* s2.x:ud = abase.x:ud + 16 n, then a0 from it. */
        v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_ADD, s2, V9X_HSW_V11_M_X);
        inst.dst.type = V9X_HSW_EU_TYPE_UD;
        base = v9x_hsw_v11_reg(v9x_hsw_v11_at(g, V9X_HSW_V11_ABASE),
                               (v9x_u8)(component * 0x55u));
        base.type = V9X_HSW_EU_TYPE_UD;
        inst.src0 = base;
        inst.src1.file = V9X_HSW_EU_FILE_IMM;
        inst.src1.type = V9X_HSW_EU_TYPE_UD;
        inst.src1.imm = (v9x_u32)(n * 16);
        v9x_hsw_v11_emit(g, &inst);
        v9x_hsw_v11_load_a0(g, s2, 0u);
        g->bias = n;
        offset = 0;
    }
    v9x_hsw_v11_zero(&inst, sizeof(inst));
    inst.opcode = V9X_HSW_EU_OP_MOV;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.dst.file = V9X_HSW_EU_FILE_GRF;
    inst.dst.type = V9X_HSW_EU_TYPE_F;
    inst.dst.nr = fetch;
    inst.dst.hstride = V9X_HSW_EU_HSTRIDE_1;
    inst.src0.file = V9X_HSW_EU_FILE_GRF_IND;
    inst.src0.type = V9X_HSW_EU_TYPE_F;
    inst.src0.subnr = 0u;
    inst.src0.imm = (v9x_u32)offset;
    inst.src0.vstride = V9X_HSW_EU_VSTRIDE_VXH;
    inst.src0.width = V9X_HSW_EU_WIDTH_1;
    inst.src0.hstride = V9X_HSW_EU_HSTRIDE_0;
    v9x_hsw_v11_emit(g, &inst);
    return fetch;
}

/* Source op's operand; row is added to its register (a macro's rows). A
 * relative constant is fetched first. */
static V9X_HSW_V11_OP v9x_hsw_v11_src(V9X_HSW_V11 *g,
                                      const V9X_VS11_OPERAND *s, v9x_u32 row)
{
    V9X_HSW_V11_OP op;
    v9x_u32 index = (v9x_u32)s->index + row;

    switch (s->file) {
    case V9X_VS11_FILE_TEMP:
        op = v9x_hsw_v11_reg(g->temp[index % V9X_VS_TEMPS_MAX],
                             s->swizzle);
        break;
    case V9X_VS11_FILE_INPUT:
        op = v9x_hsw_v11_reg((v9x_u8)(g->input + index), s->swizzle);
        break;
    case V9X_VS11_FILE_CONST:
        if (s->relative) {
            op = v9x_hsw_v11_reg(
                v9x_hsw_v11_fetch(g, (v9x_s32)index,
                                  (v9x_u8)(s->relative - 1u)),
                s->swizzle);
            break;
        }
        if (g->slot != 0) {
            index = g->slot[index];
        }
        op = v9x_hsw_v11_reg((v9x_u8)(1u + index / 2u), s->swizzle);
        op.subnr = (v9x_u8)((index % 2u) * 16u);
        op.vstride = V9X_HSW_EU_VSTRIDE_0;
        break;
    default:
        g->failed = 1;
        return v9x_hsw_v11_imm(V9X_HSW_V11_ZERO);
    }
    if (s->negate) {
        op.mod = V9X_HSW_EU_MOD_NEG;
    }
    return op;
}

/* The register a destination names. */
static v9x_u8 v9x_hsw_v11_dst(V9X_HSW_V11 *g, const V9X_VS11_OPERAND *d)
{
    if (g->redirect) {
        return g->result;
    }
    switch (d->file) {
    case V9X_VS11_FILE_TEMP:
        return g->temp[d->index % V9X_VS_TEMPS_MAX];
    case V9X_VS11_FILE_ATTROUT:
        return v9x_hsw_v11_at(g, V9X_HSW_V11_OD + d->index);
    case V9X_VS11_FILE_TEXOUT:
        return v9x_hsw_v11_at(g, V9X_HSW_V11_OT + d->index);
    case V9X_VS11_FILE_RASTOUT:
        if (d->index == V9X_VS11_OUT_POS) {
            return V9X_HSW_V11_POSITION;
        }
        return v9x_hsw_v11_at(g, d->index == V9X_VS11_OUT_FOG
                                     ? V9X_HSW_V11_OFOG : V9X_HSW_V11_OPTS);
    default:
        g->failed = 1;
        return 0u;
    }
}

/* Whether the destination is a temporary one of the sources reads (a
 * macro's matrix rows included). */
static int v9x_hsw_v11_aliases(const V9X_VS11_INST *inst, v9x_u32 rows)
{
    v9x_u32 k;

    if (inst->dst.file != V9X_VS11_FILE_TEMP) {
        return 0;
    }
    for (k = 0ul; k < inst->sources; ++k) {
        const V9X_VS11_OPERAND *s = &inst->src[k];
        v9x_u32 span = k == 1ul ? rows : 1ul;

        if (s->file == V9X_VS11_FILE_TEMP && inst->dst.index >= s->index &&
            inst->dst.index < s->index + span) {
            return 1;
        }
    }
    return 0;
}

static v9x_u32 v9x_hsw_v11_rows(v9x_u32 opcode);

/* The constants a program without c[a0 + n] names, packed: slot[c] where
 * constant c is pushed and kernel->map back. Their number. */
static v9x_u32 v9x_hsw_v11_pack(const V9X_VS11_PROGRAM *p,
                                struct v9x_hsw_vs11_kernel *kernel,
                                v9x_u8 slot[V9X_VS_CONSTANTS_MAX],
                                int direct_only)
{
    v9x_u32 used[V9X_VS_CONSTANTS_MAX / 32u];
    v9x_u32 count = 0ul;
    v9x_u32 i;
    v9x_u32 k;

    v9x_hsw_v11_zero(used, sizeof(used));
    for (i = 0ul; i < p->count; ++i) {
        const V9X_VS11_INST *in = &p->inst[i];

        for (k = 0ul; k < in->sources; ++k) {
            v9x_u32 c = in->src[k].index;
            v9x_u32 last = c + (k == 1ul ? v9x_hsw_v11_rows(in->opcode)
                                         : 1ul);

            if (direct_only && in->src[k].relative) {
                continue;   /* pulled */
            }
            for (; in->src[k].file == V9X_VS11_FILE_CONST && c < last &&
                   c < V9X_VS_CONSTANTS_MAX; ++c) {
                used[c >> 5] |= 1ul << (c & 31ul);
            }
        }
    }
    for (i = 0ul; i < V9X_VS_CONSTANTS_MAX; ++i) {
        slot[i] = 0u;
        if (((used[i >> 5] >> (i & 31ul)) & 1ul) == 0ul) {
            continue;
        }
        if (count < V9X_HSW_VS11_PUSH_MAX) {
            slot[i] = (v9x_u8)count;
            kernel->map[count] = (v9x_u8)i;
        }
        ++count;
    }
    return count;
}

static v9x_u32 v9x_hsw_v11_rows(v9x_u32 opcode)
{
    switch (opcode) {
    case V9X_VS11_M4X4:
    case V9X_VS11_M3X4:
        return 4ul;
    case V9X_VS11_M4X3:
    case V9X_VS11_M3X3:
        return 3ul;
    case V9X_VS11_M3X2:
        return 2ul;
    default:
        return 1ul;
    }
}

static void v9x_hsw_v11_inst_body(V9X_HSW_V11 *g, const V9X_VS11_INST *in)
{
    v9x_u8 mask = in->dst.mask;
    v9x_u8 s0 = v9x_hsw_v11_at(g, V9X_HSW_V11_S0);
    v9x_u8 s1 = v9x_hsw_v11_at(g, V9X_HSW_V11_S1);
    v9x_u8 s2 = v9x_hsw_v11_at(g, V9X_HSW_V11_S2);
    V9X_HSW_V11_OP a;
    V9X_HSW_V11_OP b;
    V9X_HSW_V11_OP c;
    V9X_HSW_V11_OP one = v9x_hsw_v11_imm(V9X_HSW_V11_ONE);
    V9X_HSW_V11_OP zero = v9x_hsw_v11_imm(V9X_HSW_V11_ZERO);
    v9x_u32 rows = v9x_hsw_v11_rows(in->opcode);
    v9x_u8 d;
    v9x_u32 k;

    if (in->dst.file == V9X_VS11_FILE_ADDR) {
        v9x_hsw_v11_set_a0(g, v9x_hsw_v11_src(g, &in->src[0], 0ul), mask,
                           in->opcode == V9X_VS11_MOVA);
        return;
    }
    d = v9x_hsw_v11_dst(g, &in->dst);
    switch (in->opcode) {
    case V9X_VS11_MOV:
        v9x_hsw_v11_mov(g, d, mask, v9x_hsw_v11_src(g, &in->src[0], 0ul),
                        0u);
        return;
    case V9X_VS11_ADD:
    case V9X_VS11_SUB:
    case V9X_VS11_MUL:
    case V9X_VS11_DP3:
    case V9X_VS11_DP4: {
        v9x_u8 opcode = in->opcode == V9X_VS11_MUL ? V9X_HSW_EU_OP_MUL
                      : in->opcode == V9X_VS11_DP3 ? V9X_HSW_EU_OP_DP3
                      : in->opcode == V9X_VS11_DP4 ? V9X_HSW_EU_OP_DP4
                      : V9X_HSW_EU_OP_ADD;

        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        b = v9x_hsw_v11_src(g, &in->src[1], 0ul);
        if (in->opcode == V9X_VS11_SUB) {
            b = v9x_hsw_v11_neg(b);
        }
        v9x_hsw_v11_op(g, opcode, d, mask, a, b, 0u);
        return;
    }
    case V9X_VS11_MAD:
        /* mul then add: src2 is read by the add, after the mul has
         * written only scratch. */
        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        b = v9x_hsw_v11_src(g, &in->src[1], 0ul);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_MUL, s0, V9X_HSW_V11_M_ALL, a, b, 0u);
        c = v9x_hsw_v11_src(g, &in->src[2], 0ul);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_ADD, d, mask,
                       v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW), c, 0u);
        return;
    case V9X_VS11_MIN:
    case V9X_VS11_MAX:
        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        b = v9x_hsw_v11_src(g, &in->src[1], 0ul);
        v9x_hsw_v11_sel(g, in->opcode == V9X_VS11_MIN ? V9X_HSW_EU_COND_L
                                                      : V9X_HSW_EU_COND_GE,
                        d, mask, a, b);
        return;
    case V9X_VS11_SLT:
    case V9X_VS11_SGE:
        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        b = v9x_hsw_v11_src(g, &in->src[1], 0ul);
        v9x_hsw_v11_cmp(g, in->opcode == V9X_VS11_SLT ? V9X_HSW_EU_COND_L
                                                      : V9X_HSW_EU_COND_GE,
                        a, b);
        v9x_hsw_v11_mov(g, d, mask, zero, 0u);
        v9x_hsw_v11_pmov(g, d, mask, one, 0u);
        return;
    case V9X_VS11_FRC:
        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_FRC, d, mask, a, a, 0u);
        return;
    case V9X_VS11_RCP:
    case V9X_VS11_RSQ:
    case V9X_VS11_EXP:
    case V9X_VS11_LOG: {
        v9x_u8 function = in->opcode == V9X_VS11_RCP ? V9X_HSW_EU_MATH_INV
                        : in->opcode == V9X_VS11_RSQ ? V9X_HSW_EU_MATH_RSQ
                        : in->opcode == V9X_VS11_EXP ? V9X_HSW_EU_MATH_EXP
                        : V9X_HSW_EU_MATH_LOG;

        a = v9x_hsw_v11_scalar(v9x_hsw_v11_src(g, &in->src[0], 0ul));
        if (in->opcode == V9X_VS11_RSQ || in->opcode == V9X_VS11_LOG) {
            a = v9x_hsw_v11_abs(a);
        }
        v9x_hsw_v11_math(g, function, s0, a, a);
        v9x_hsw_v11_mov(g, d, mask, v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                        0u);
        return;
    }
    case V9X_VS11_EXPP:
        a = v9x_hsw_v11_scalar(v9x_hsw_v11_src(g, &in->src[0], 0ul));
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_FRC, s1, V9X_HSW_V11_M_ALL, a, a, 0u);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_ADD, s2, V9X_HSW_V11_M_ALL, a,
                       v9x_hsw_v11_neg(v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW)),
                       0u);
        v9x_hsw_v11_math(g, V9X_HSW_EU_MATH_EXP, s0,
                         v9x_hsw_v11_reg(s2, V9X_HSW_V11_XYZW),
                         v9x_hsw_v11_null());
        v9x_hsw_v11_math(g, V9X_HSW_EU_MATH_EXP, s2, a, a);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_Y,
                        v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW), 0u);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_Z,
                        v9x_hsw_v11_reg(s2, V9X_HSW_V11_XYZW), 0u);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_W, one, 0u);
        v9x_hsw_v11_mov(g, d, mask, v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                        0u);
        return;
    case V9X_VS11_LOGP:
        a = v9x_hsw_v11_abs(
            v9x_hsw_v11_scalar(v9x_hsw_v11_src(g, &in->src[0], 0ul)));
        v9x_hsw_v11_math(g, V9X_HSW_EU_MATH_LOG, s0, a, a);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_FRC, s1, V9X_HSW_V11_M_ALL,
                       v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                       v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW), 0u);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_ADD, s2, V9X_HSW_V11_M_ALL,
                       v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                       v9x_hsw_v11_neg(v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW)),
                       0u);
        v9x_hsw_v11_math(g, V9X_HSW_EU_MATH_EXP, s1,
                         v9x_hsw_v11_neg(v9x_hsw_v11_reg(s2,
                                                         V9X_HSW_V11_XYZW)),
                         v9x_hsw_v11_null());
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_MUL, s1, V9X_HSW_V11_M_ALL,
                       v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW), a, 0u);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_X,
                        v9x_hsw_v11_reg(s2, V9X_HSW_V11_XYZW), 0u);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_Y,
                        v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW), 0u);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_W, one, 0u);
        v9x_hsw_v11_mov(g, d, mask, v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                        0u);
        return;
    case V9X_VS11_LIT:
        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        /* s1 = clamp(a.w, -128, 128); s2 = a.y ^ s1. */
        v9x_hsw_v11_sel(g, V9X_HSW_EU_COND_GE, s1, V9X_HSW_V11_M_ALL,
                        v9x_hsw_v11_comp(a, 3ul),
                        v9x_hsw_v11_imm(V9X_HSW_V11_M128));
        v9x_hsw_v11_sel(g, V9X_HSW_EU_COND_L, s1, V9X_HSW_V11_M_ALL,
                        v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW),
                        v9x_hsw_v11_imm(V9X_HSW_V11_P128));
        v9x_hsw_v11_math(g, V9X_HSW_EU_MATH_POW, s2, v9x_hsw_v11_comp(a, 1ul),
                         v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW));
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_ALL, one, 0u);
        v9x_hsw_v11_sel(g, V9X_HSW_EU_COND_GE, s0, V9X_HSW_V11_M_Y,
                        v9x_hsw_v11_comp(a, 0ul), zero);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_Z, zero, 0u);
        v9x_hsw_v11_cmp(g, V9X_HSW_EU_COND_G, v9x_hsw_v11_comp(a, 1ul), zero);
        v9x_hsw_v11_pmov(g, s0, V9X_HSW_V11_M_Z,
                         v9x_hsw_v11_reg(s2, V9X_HSW_V11_XYZW), 0u);
        v9x_hsw_v11_cmp(g, V9X_HSW_EU_COND_LE, v9x_hsw_v11_comp(a, 0ul),
                        zero);
        v9x_hsw_v11_pmov(g, s0, V9X_HSW_V11_M_Z, zero, 0u);
        v9x_hsw_v11_mov(g, d, mask, v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                        0u);
        return;
    case V9X_VS11_ABS:
        v9x_hsw_v11_mov(g, d, mask,
                        v9x_hsw_v11_abs(v9x_hsw_v11_src(g, &in->src[0], 0ul)),
                        0u);
        return;
    case V9X_VS11_SGN:
        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_ALL, zero, 0u);
        v9x_hsw_v11_cmp(g, V9X_HSW_EU_COND_G, a, zero);
        v9x_hsw_v11_pmov(g, s0, V9X_HSW_V11_M_ALL, one, 0u);
        v9x_hsw_v11_cmp(g, V9X_HSW_EU_COND_L, a, zero);
        v9x_hsw_v11_pmov(g, s0, V9X_HSW_V11_M_ALL,
                         v9x_hsw_v11_imm(V9X_HSW_V11_MINUS), 0u);
        v9x_hsw_v11_mov(g, d, mask, v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                        0u);
        return;
    case V9X_VS11_LRP:
        /* a (b - c) + c. */
        b = v9x_hsw_v11_src(g, &in->src[1], 0ul);
        c = v9x_hsw_v11_src(g, &in->src[2], 0ul);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_ADD, s0, V9X_HSW_V11_M_ALL, b,
                       v9x_hsw_v11_neg(c), 0u);
        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_MUL, s0, V9X_HSW_V11_M_ALL,
                       v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW), a, 0u);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_ADD, d, mask,
                       v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW), c, 0u);
        return;
    case V9X_VS11_CRS:
        /* a.yzx b.zxy - a.zxy b.yzx. */
        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        b = v9x_hsw_v11_src(g, &in->src[1], 0ul);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_MUL, s0, V9X_HSW_V11_M_ALL,
                       v9x_hsw_v11_turn(a, 1ul, 2ul, 0ul),
                       v9x_hsw_v11_turn(b, 2ul, 0ul, 1ul), 0u);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_MUL, s1, V9X_HSW_V11_M_ALL,
                       v9x_hsw_v11_turn(a, 2ul, 0ul, 1ul),
                       v9x_hsw_v11_turn(b, 1ul, 2ul, 0ul), 0u);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_ADD, d, mask,
                       v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                       v9x_hsw_v11_neg(v9x_hsw_v11_reg(s1,
                                                       V9X_HSW_V11_XYZW)),
                       0u);
        return;
    case V9X_VS11_POW:
        a = v9x_hsw_v11_abs(
            v9x_hsw_v11_scalar(v9x_hsw_v11_src(g, &in->src[0], 0ul)));
        b = v9x_hsw_v11_scalar(v9x_hsw_v11_src(g, &in->src[1], 0ul));
        v9x_hsw_v11_math(g, V9X_HSW_EU_MATH_POW, s0, a, b);
        v9x_hsw_v11_mov(g, d, mask, v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                        0u);
        return;
    case V9X_VS11_NRM:
        /* A zero vector stays zero: 1/sqrt held to the largest float. */
        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_DP3, s0, V9X_HSW_V11_M_ALL, a, a, 0u);
        v9x_hsw_v11_math(g, V9X_HSW_EU_MATH_RSQ, s1,
                         v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                         v9x_hsw_v11_null());
        v9x_hsw_v11_sel(g, V9X_HSW_EU_COND_L, s1, V9X_HSW_V11_M_ALL,
                        v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW),
                        v9x_hsw_v11_imm(V9X_HSW_V11_BIG));
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_MUL, d, mask, a,
                       v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW), 0u);
        return;
    case V9X_VS11_SINCOS:
        a = v9x_hsw_v11_scalar(v9x_hsw_v11_src(g, &in->src[0], 0ul));
        v9x_hsw_v11_math(g, V9X_HSW_EU_MATH_COS, s0, a, a);
        v9x_hsw_v11_math(g, V9X_HSW_EU_MATH_SIN, s1, a, a);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_Y,
                        v9x_hsw_v11_reg(s1, V9X_HSW_V11_XYZW), 0u);
        v9x_hsw_v11_mov(g, d, mask, v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                        0u);
        return;
    case V9X_VS11_DST:
        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        b = v9x_hsw_v11_src(g, &in->src[1], 0ul);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_X, one, 0u);
        v9x_hsw_v11_op(g, V9X_HSW_EU_OP_MUL, s0, V9X_HSW_V11_M_Y, a, b, 0u);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_Z, a, 0u);
        v9x_hsw_v11_mov(g, s0, V9X_HSW_V11_M_W, b, 0u);
        v9x_hsw_v11_mov(g, d, mask, v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                        0u);
        return;
    case V9X_VS11_M4X4:
    case V9X_VS11_M4X3:
    case V9X_VS11_M3X4:
    case V9X_VS11_M3X3:
    case V9X_VS11_M3X2: {
        v9x_u8 opcode = in->opcode == V9X_VS11_M4X4 ||
                        in->opcode == V9X_VS11_M4X3 ? V9X_HSW_EU_OP_DP4
                                                    : V9X_HSW_EU_OP_DP3;
        int aliased = v9x_hsw_v11_aliases(in, rows);
        v9x_u8 to = aliased ? s0 : d;

        a = v9x_hsw_v11_src(g, &in->src[0], 0ul);
        for (k = 0ul; k < rows; ++k) {
            v9x_u8 m = (v9x_u8)(1u << k);

            if (!aliased && (mask & m) == 0u) {
                continue;
            }
            b = v9x_hsw_v11_src(g, &in->src[1], k);
            v9x_hsw_v11_op(g, opcode, to, m, a, b, 0u);
        }
        if (aliased) {
            v9x_hsw_v11_mov(g, d, mask, v9x_hsw_v11_reg(s0, V9X_HSW_V11_XYZW),
                            0u);
        }
        return;
    }
    default:
        g->failed = 1;
        return;
    }
}

/*
 * One instruction; a gated one (vs_3_0's predicate or _sat, pred in
 * r3d_vs11.h) built in `result` and moved to its destination under f0
 * from the predicate, saturated there: every source is read before the
 * destination changes, and the instruction's own use of f0 is over.
 */
static void v9x_hsw_v11_inst_emit(V9X_HSW_V11 *g, const V9X_VS11_INST *in)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u8 d;

    if (in->pred[0] == 0u && in->pred[3] == 0u) {
        v9x_hsw_v11_inst_body(g, in);
        return;
    }
    if (in->dst.file == V9X_VS11_FILE_ADDR) {
        g->gate = in->pred[0] != 0u ? in : 0;
        v9x_hsw_v11_inst_body(g, in);
        g->gate = 0;
        return;
    }
    d = v9x_hsw_v11_dst(g, &in->dst);
    g->redirect = 1;
    v9x_hsw_v11_inst_body(g, in);
    g->redirect = 0;
    if (in->pred[0] != 0u) {
        v9x_hsw_v11_flag(g, in);
    }
    v9x_hsw_v11_inst(&inst, V9X_HSW_EU_OP_MOV, d, in->dst.mask);
    inst.pred_ctrl = in->pred[0] != 0u ? 1u : 0u;
    inst.pred_inv = in->pred[0] != 0u ? in->pred[2] : 0u;
    inst.saturate = in->pred[3];
    inst.src0 = v9x_hsw_v11_reg(g->result, V9X_HSW_V11_XYZW);
    v9x_hsw_v11_emit(g, &inst);
}

/* Each temporary the program names its GRF from `first`, in order; the
 * number. */
static v9x_u32 v9x_hsw_v11_temps(V9X_HSW_V11 *g, const V9X_VS11_PROGRAM *p,
                                 v9x_u8 first)
{
    v9x_u8 named[V9X_VS_TEMPS_MAX];
    v9x_u32 count = 0ul;
    v9x_u32 i;
    v9x_u32 k;
    v9x_u32 r;

    for (i = 0ul; i < V9X_VS_TEMPS_MAX; ++i) {
        named[i] = 0u;
        g->temp[i] = V9X_HSW_V11_NO_TEMP;
    }
    for (i = 0ul; i < p->count; ++i) {
        const V9X_VS11_INST *in = &p->inst[i];

        if (in->dst.file == V9X_VS11_FILE_TEMP) {
            named[in->dst.index % V9X_VS_TEMPS_MAX] = 1u;
        }
        if (in->pred[0] != 0u) {
            named[(in->pred[0] - 1u) % V9X_VS_TEMPS_MAX] = 1u;
        }
        for (k = 0ul; k < in->sources && k < 3ul; ++k) {
            v9x_u32 rows = k == 1ul ? v9x_hsw_v11_rows(in->opcode) : 1ul;

            if (in->src[k].file != V9X_VS11_FILE_TEMP) {
                continue;
            }
            for (r = 0ul; r < rows; ++r) {
                named[(in->src[k].index + r) % V9X_VS_TEMPS_MAX] = 1u;
            }
        }
    }
    for (i = 0ul; i < V9X_VS_TEMPS_MAX; ++i) {
        if (named[i]) {
            g->temp[i] = (v9x_u8)(first + count++);
        }
    }
    return count;
}

/* Every relative read pulled (v9x_intel_hsw_vs11_set_pull_relative). */
static int v9x_hsw_vs11_pull_relative;

void v9x_intel_hsw_vs11_set_pull_relative(int pull)
{
    v9x_hsw_vs11_pull_relative = pull != 0;
}

v9x_status v9x_intel_hsw_vs11_build(const V9X_VS11_PROGRAM *program,
                                    const struct v9x_hsw_vs11_options *options,
                                    v9x_u32 *out, v9x_u32 capacity,
                                    struct v9x_hsw_vs11_kernel *kernel)
{
    V9X_HSW_V11 g;
    v9x_u32 constants;
    v9x_u32 range;
    v9x_u32 inputs;
    v9x_u32 k;
    v9x_u8 dst;
    v9x_u8 attr;
    v9x_u8 slot[V9X_VS_CONSTANTS_MAX];

    if (program == 0 || options == 0 || kernel == 0 ||
        program->version == 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (options->wide == V9X_HSW_VS11_WIDE9 && options->points != 0u) {
        return V9X_STATUS_UNSUPPORTED;
    }
    v9x_hsw_v11_zero(&g, sizeof(g));
    g.out = out;
    g.capacity = capacity;
    g.p = program;
    constants = program->relative ? program->constants : program->const_limit;
    if (program->relative && options->reach != 0u &&
        options->reach < constants) {
        constants = options->reach > program->const_limit
                        ? options->reach : program->const_limit;
    }
    kernel->packed = 0u;
    if (!program->relative && constants > V9X_VS11_CONSTANTS) {
        constants = v9x_hsw_v11_pack(program, kernel, slot, 0);
        kernel->packed = 1u;
        g.slot = slot;
    }
    kernel->pull = 0u;
    kernel->pull_slot = 0u;
    kernel->pull_constants = 0u;
    range = constants;
    if (program->relative &&
        (constants > V9X_HSW_VS11_PUSH_MAX || v9x_hsw_vs11_pull_relative)) {
        /* Pulled (2026-12-22): the constants named directly pushed,
         * packed, the base after them. */
        constants = v9x_hsw_v11_pack(program, kernel, slot, 1);
        if (constants >= V9X_HSW_VS11_PUSH_MAX) {
            return V9X_STATUS_UNSUPPORTED;
        }
        kernel->map[constants] = 0u;
        kernel->pull = 1u;
        kernel->pull_slot = (v9x_u8)constants;
        kernel->pull_constants = (v9x_u16)range;
        kernel->packed = 1u;
        g.slot = slot;
        g.pull = 1;
        g.pull_slot = (v9x_u8)constants;
        ++constants;
    }
    if (constants > V9X_HSW_VS11_PUSH_MAX) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (constants == 0ul) {
        constants = 1ul;
    }
    inputs = 1ul;
    for (k = 0ul; k < V9X_VS11_INPUTS; ++k) {
        if ((program->inputs_read >> k) & 1ul) {
            inputs = k + 1ul;
        }
    }
    kernel->constants = (v9x_u8)constants;
    kernel->constant_grfs = (v9x_u8)((constants + 1ul) / 2ul);
    kernel->inputs = (v9x_u8)inputs;
    kernel->outputs = options->wide == V9X_HSW_VS11_WIDE9
                          ? V9X_HSW_VS11_OUTPUTS_WIDE9
                      : options->wide ? V9X_HSW_VS11_OUTPUTS_WIDE
                                      : V9X_HSW_VS11_OUTPUTS;
    g.input = (v9x_u8)(1u + kernel->constant_grfs);
    g.base = (v9x_u8)(g.input + inputs);
    {
        v9x_u32 gated = 0ul;
        v9x_u32 next;

        for (k = 0ul; k < program->count; ++k) {
            if (program->inst[k].pred[0] != 0u ||
                program->inst[k].pred[3] != 0u) {
                gated = 1ul;
            }
        }
        next = (v9x_u32)g.base + V9X_HSW_V11_FIXED;
        if (next >= V9X_HSW_V11_URB_HEADER) {
            return V9X_STATUS_UNSUPPORTED;
        }
        g.temps = v9x_hsw_v11_temps(&g, program, (v9x_u8)next);
        next += g.temps;
        g.payload = (v9x_u8)next;
        next += g.pull ? 1ul : 0ul;
        g.result = (v9x_u8)next;
        next += gated;
        if (next > V9X_HSW_V11_URB_HEADER) {
            return V9X_STATUS_UNSUPPORTED;
        }
    }
    /* a0's clamp: every c[a0.x + n] the program reads inside c0-c95. */
    g.low = 0;
    g.high = (v9x_s32)range - 1;
    if (program->relative) {
        if (program->relative_low < 0) {
            g.low = -program->relative_low;
        }
        g.high -= program->relative_high > 0 ? program->relative_high : 0;
        if (g.high < g.low) {
            g.high = g.low;
        }
    }

    v9x_hsw_v11_header(&g);
    if (g.pull) {
        v9x_hsw_v11_mov(&g, g.payload,
                        V9X_HSW_V11_M_ALL, v9x_hsw_v11_imm(V9X_HSW_V11_ZERO),
                        0u);
    }
    /* The outputs' starting values, and the temporaries read (0). */
    v9x_hsw_v11_mov(&g, V9X_HSW_V11_POSITION, V9X_HSW_V11_M_ALL,
                    v9x_hsw_v11_imm(V9X_HSW_V11_ZERO), 0u);
    v9x_hsw_v11_mov(&g, v9x_hsw_v11_at(&g, V9X_HSW_V11_OD),
                    V9X_HSW_V11_M_ALL, v9x_hsw_v11_imm(V9X_HSW_V11_ONE), 0u);
    v9x_hsw_v11_mov(&g, v9x_hsw_v11_at(&g, V9X_HSW_V11_OD + 1u),
                    V9X_HSW_V11_M_ALL, v9x_hsw_v11_imm(V9X_HSW_V11_ZERO), 0u);
    v9x_hsw_v11_mov(&g, v9x_hsw_v11_at(&g, V9X_HSW_V11_OFOG),
                    V9X_HSW_V11_M_ALL, v9x_hsw_v11_imm(V9X_HSW_V11_ONE), 0u);
    for (k = 0ul; k < V9X_VS11_TEXCOORDS; ++k) {
        v9x_hsw_v11_mov(&g, v9x_hsw_v11_at(&g, V9X_HSW_V11_OT + k),
                        V9X_HSW_V11_M_ALL, v9x_hsw_v11_imm(V9X_HSW_V11_ZERO),
                        0u);
    }
    for (k = 0ul; k < V9X_VS_TEMPS_MAX; ++k) {
        if (g.temp[k] != V9X_HSW_V11_NO_TEMP) {
            v9x_hsw_v11_mov(&g, g.temp[k], V9X_HSW_V11_M_ALL,
                            v9x_hsw_v11_imm(V9X_HSW_V11_ZERO), 0u);
        }
    }
    for (k = 0ul; k < program->count; ++k) {
        v9x_hsw_v11_inst_emit(&g, &program->inst[k]);
    }
    /* User clip planes (options->clip): the distances oPos . plane into
     * the two slots after the position, the attributes after them. */
    attr = V9X_HSW_V11_ATTRIBUTES;
    if (options->clip != 0u) {
        v9x_u8 plane = v9x_hsw_v11_at(&g, V9X_HSW_V11_S1);

        attr = (v9x_u8)(V9X_HSW_V11_ATTRIBUTES + V9X_HSW_VS11_CLIP_SLOTS);
        kernel->outputs = (v9x_u8)(kernel->outputs + V9X_HSW_VS11_CLIP_SLOTS);
        for (k = 0ul; k < 2ul; ++k) {
            v9x_hsw_v11_mov(&g, (v9x_u8)(V9X_HSW_V11_ATTRIBUTES + k),
                            V9X_HSW_V11_M_ALL,
                            v9x_hsw_v11_imm(V9X_HSW_V11_ZERO), 0u);
        }
        for (k = 0ul; k < 6ul; ++k) {
            v9x_u32 c;

            if (((options->clip >> k) & 1u) == 0u) {
                continue;
            }
            for (c = 0ul; c < 4ul; ++c) {
                v9x_hsw_v11_mov(&g, plane, (v9x_u8)(1u << c),
                                v9x_hsw_v11_imm(options->plane[k][c]), 0u);
            }
            v9x_hsw_v11_op(&g, V9X_HSW_EU_OP_DP4,
                           (v9x_u8)(V9X_HSW_V11_ATTRIBUTES + k / 4ul),
                           (v9x_u8)(1u << (k % 4ul)),
                           v9x_hsw_v11_reg(V9X_HSW_V11_POSITION,
                                           V9X_HSW_V11_XYZW),
                           v9x_hsw_v11_reg(plane, V9X_HSW_V11_XYZW), 0u);
        }
    }
    /* Out to the VUE. */
    v9x_hsw_v11_mov(&g, attr, V9X_HSW_V11_M_ALL,
                    v9x_hsw_v11_reg(v9x_hsw_v11_at(&g, V9X_HSW_V11_OD),
                                    V9X_HSW_V11_XYZW), 1u);
    v9x_hsw_v11_mov(&g, (v9x_u8)(attr + 1u),
                    options->fog && options->wide != V9X_HSW_VS11_WIDE9
                                 ? (v9x_u8)(V9X_HSW_V11_M_ALL &
                                            ~V9X_HSW_V11_M_W)
                                 : V9X_HSW_V11_M_ALL,
                    v9x_hsw_v11_reg(v9x_hsw_v11_at(&g, V9X_HSW_V11_OD + 1u),
                                    V9X_HSW_V11_XYZW), 1u);
    if (options->wide == V9X_HSW_VS11_WIDE9 && options->clip != 0u) {
        /*
         * Sixteen slots - header, position, two of clip distances, the
         * eleven attributes and the pad - are more than one write's
         * fourteen: the first eight, then the rest at offset 4, in the
         * registers the first has read (Mesa's vec4 backend writes a large
         * VUE so too).
         */
        v9x_hsw_v11_mov(&g, (v9x_u8)(attr + 1u), V9X_HSW_V11_M_ALL,
                        v9x_hsw_v11_reg(v9x_hsw_v11_at(&g, V9X_HSW_V11_OD + 1u),
                                        V9X_HSW_V11_XYZW), 1u);
        for (k = 0ul; k < 8ul; ++k) {
            dst = (v9x_u8)(k < 2ul ? attr + 2u + k
                                   : V9X_HSW_V11_VUE_HEADER + (k - 2ul));
            if (k == 2ul) {
                v9x_hsw_v11_write(&g, 8u, 0ul, 0u);
            }
            if (options->texture_from[k] < V9X_VS11_TEXCOORDS) {
                v9x_hsw_v11_mov(&g, dst, V9X_HSW_V11_M_ALL,
                                v9x_hsw_v11_reg(
                                    v9x_hsw_v11_at(&g, V9X_HSW_V11_OT +
                                                           options->texture_from[k]),
                                    V9X_HSW_V11_XYZW), 0u);
            } else {
                v9x_hsw_v11_mov(&g, dst, V9X_HSW_V11_M_ALL,
                                v9x_hsw_v11_imm(V9X_HSW_V11_ZERO), 0u);
            }
        }
        v9x_hsw_v11_mov(&g, (v9x_u8)(V9X_HSW_V11_VUE_HEADER + 6u),
                        V9X_HSW_V11_M_ALL,
                        options->fog
                            ? v9x_hsw_v11_reg(
                                  v9x_hsw_v11_at(&g, V9X_HSW_V11_OFOG),
                                  (v9x_u8)0x00u)
                            : v9x_hsw_v11_imm(V9X_HSW_V11_ONE), 1u);
        v9x_hsw_v11_mov(&g, (v9x_u8)(V9X_HSW_V11_VUE_HEADER + 7u),
                        V9X_HSW_V11_M_ALL, v9x_hsw_v11_imm(V9X_HSW_V11_ZERO),
                        0u);
        v9x_hsw_v11_write(&g, 8u, 4ul, 1u);
        kernel->dwords = g.used;
        if (g.failed == 2) {
            return V9X_STATUS_INSUFFICIENT_MEMORY;
        }
        return g.failed ? V9X_STATUS_UNSUPPORTED : V9X_STATUS_OK;
    }
    if (options->wide == V9X_HSW_VS11_WIDE9) {
        v9x_hsw_v11_mov(&g, (v9x_u8)(attr + 10u), V9X_HSW_V11_M_ALL,
                        options->fog
                            ? v9x_hsw_v11_reg(
                                  v9x_hsw_v11_at(&g, V9X_HSW_V11_OFOG),
                                  (v9x_u8)0x00u)
                            : v9x_hsw_v11_imm(V9X_HSW_V11_ONE), 1u);
        v9x_hsw_v11_mov(&g, (v9x_u8)(attr + 11u), V9X_HSW_V11_M_ALL,
                        v9x_hsw_v11_imm(V9X_HSW_V11_ZERO), 0u);
    } else if (options->fog) {
        v9x_hsw_v11_mov(&g, (v9x_u8)(attr + 1u),
                        V9X_HSW_V11_M_W,
                        v9x_hsw_v11_reg(v9x_hsw_v11_at(&g, V9X_HSW_V11_OFOG),
                                        (v9x_u8)0x00u), 1u);
    }
    for (k = 0ul; k < (options->wide == V9X_HSW_VS11_WIDE9 ? 8ul
                       : options->wide ? 4ul : 2ul); ++k) {
        dst = (v9x_u8)(attr + 2u + k);
        if (options->texture_from[k] < V9X_VS11_TEXCOORDS) {
            v9x_hsw_v11_mov(&g, dst, V9X_HSW_V11_M_ALL,
                            v9x_hsw_v11_reg(
                                v9x_hsw_v11_at(&g, V9X_HSW_V11_OT +
                                                       options->texture_from[k]),
                                V9X_HSW_V11_XYZW), 0u);
        } else {
            v9x_hsw_v11_mov(&g, dst, V9X_HSW_V11_M_ALL,
                            v9x_hsw_v11_imm(V9X_HSW_V11_ZERO), 0u);
        }
    }
    if (options->points) {
        /* The point's width (options->points): oPts.x or the state's
         * size, clamped, plus a 64th - the width is taken in eighths of
         * a pixel, the fraction cut off (hsw_vs.c's v9x_hsw_vsg_point). */
        v9x_u8 s = v9x_hsw_v11_at(&g, V9X_HSW_V11_S0);

        if ((program->outputs & V9X_VS11_WRITES_PTS) != 0ul) {
            v9x_hsw_v11_mov(&g, s, V9X_HSW_V11_M_ALL,
                            v9x_hsw_v11_reg(v9x_hsw_v11_at(&g,
                                                           V9X_HSW_V11_OPTS),
                                            (v9x_u8)0x00u), 0u);
        } else {
            v9x_hsw_v11_mov(&g, s, V9X_HSW_V11_M_ALL,
                            v9x_hsw_v11_imm(options->point[0]), 0u);
        }
        v9x_hsw_v11_sel(&g, V9X_HSW_EU_COND_GE, s, V9X_HSW_V11_M_ALL,
                        v9x_hsw_v11_reg(s, V9X_HSW_V11_XYZW),
                        v9x_hsw_v11_imm(options->point[1]));
        v9x_hsw_v11_sel(&g, V9X_HSW_EU_COND_L, s, V9X_HSW_V11_M_ALL,
                        v9x_hsw_v11_reg(s, V9X_HSW_V11_XYZW),
                        v9x_hsw_v11_imm(options->point[2]));
        v9x_hsw_v11_op(&g, V9X_HSW_EU_OP_ADD, s, V9X_HSW_V11_M_ALL,
                       v9x_hsw_v11_reg(s, V9X_HSW_V11_XYZW),
                       v9x_hsw_v11_imm(0x3d800000ul), 0u);
        v9x_hsw_v11_mov(&g, V9X_HSW_V11_VUE_HEADER, V9X_HSW_V11_M_W,
                        v9x_hsw_v11_reg(s, (v9x_u8)0x00u), 0u);
    }
    v9x_hsw_v11_end(&g, kernel->outputs);
    kernel->dwords = g.used;
    if (g.failed == 2) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    if (g.failed) {
        return V9X_STATUS_UNSUPPORTED;
    }
    return V9X_STATUS_OK;
}
