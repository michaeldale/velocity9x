/*
 * Gen7.5 kernels for pixel shaders 2.0; intel_hsw_ps20.h says what they
 * expect, write and refuse. Every rule of the shader is the shared
 * reference interpreter's (src\display32\d3d\d3d_shader9_ref.c), and
 * tests\host\test_intel_hsw_ps20.c holds each kernel to it in the host EU
 * model. The emission follows hsw_ps11.c: SIMD8 Align1 float, one
 * register a channel, each instruction computed into result registers
 * and then written under its mask, so a source that names the
 * destination reads the value from before. At 2.0 and 3.0 an instruction
 * that reads no register of its destination computes there instead, and
 * a mad whose operands are all registers is the EU's three-source mad
 * (H5e3, v9x_hsw_ps20_in_place, v9x_hsw_ps20_mad).
 *
 * Register map (the push block g4-g19 and eleven attributes' setup
 * g20-g41 below it):
 *   g42-g89   r0-r11
 *   g90-g93   an instruction's results before they are written
 *   g94-g97   sources: an input interpolated, or a value made a register
 *   g98-g100  work                 g101      a value made a register
 *   g102-g105 sampler payload: u v r, or texldb's bias / texldl's level
 *             then u v r (texldd's six, u du/dx du/dy v dv/dx dv/dy, go in
 *             g94-g99, free at its send)
 *   g106      the fog factor       g107      the smallest texkill
 *                                            coordinate so far
 *   g108-g111 a sampler's answer
 *   g112-g115 oC0, the colour written (an EOT send's payload must be in
 *             g112-g127)
 *   g116      oDepth, after the colour in the same write
 *   g117-g124 ps_3_0: p0, loop counts, vPos, vFace (below)
 *   g125      ps_3_0: each open loop's aL, a dword a nesting level
 *
 * Inputs are interpolated where they are read, not up front: ten
 * attributes of four components would take forty registers the
 * temporaries need (each pln is one instruction). At 2.0 and 3.0 an input
 * left in g94-g97 is read there again until a send or flow instruction
 * (H5e3, v9x_hsw_ps20_input).
 */
#include "velocity9x/intel_hsw_eu.h"
#include "velocity9x/intel_hsw_ps20.h"

#define V9X_HSW_PS20_G_BARY    ((v9x_u8)2u)
#define V9X_HSW_PS20_G_R       ((v9x_u8)42u)
#define V9X_HSW_PS20_G_RESULT  ((v9x_u8)90u)
#define V9X_HSW_PS20_G_SOURCE  ((v9x_u8)94u)
#define V9X_HSW_PS20_G_WORK    ((v9x_u8)98u)
#define V9X_HSW_PS20_G_WORK2   ((v9x_u8)99u)
#define V9X_HSW_PS20_G_WORK3   ((v9x_u8)100u)
#define V9X_HSW_PS20_G_HOLD    ((v9x_u8)101u)
#define V9X_HSW_PS20_G_PAYLOAD ((v9x_u8)102u)
#define V9X_HSW_PS20_G_FOG     ((v9x_u8)106u)
#define V9X_HSW_PS20_G_KILL    ((v9x_u8)107u)
#define V9X_HSW_PS20_G_ANSWER  ((v9x_u8)108u)
#define V9X_HSW_PS20_G_OUT     ((v9x_u8)112u)
#define V9X_HSW_PS20_G_DEPTH   ((v9x_u8)116u)

#define V9X_HSW_PS20_TEMPS     12u      /* r0-r11 */
#define V9X_HSW_PS20_SETS      8u       /* t0-t7  */
#define V9X_HSW_PS20_COLOURS   2u       /* v0, v1 */

/* ps_1_2-1_4 (H3b) use r0-r5 only, so r6-r11's registers are the 1.x
 * lowering's own: at 1.2 and 1.3 the texture registers t0-t3 (what stage
 * N's texture instruction wrote), the texm3x2/3x3 pad rows (x, y), and a
 * co-issued pair's first result until the second has read its sources. */
#define V9X_HSW_PS20_1X_TEMPS  6u
#define V9X_HSW_PS20_1X_STAGES 4u       /* t0-t3 at 1.2, 1.3 */
#define V9X_HSW_PS20_14_STAGES 6u       /* t0-t5 at 1.4      */
#define V9X_HSW_PS20_G_TR      ((v9x_u8)(42u + 4u * 6u))
#define V9X_HSW_PS20_G_PAD     ((v9x_u8)(42u + 4u * 10u))
#define V9X_HSW_PS20_G_PAIR    ((v9x_u8)(42u + 4u * 11u))

/* ps_3_0's register files (H5e): r0-r31 and c0-c223. r# share the twelve
 * four-register blocks of g42-g89 by live range; c# share the push
 * block's 32 slots, those the program reads packed in ascending order. */
#define V9X_HSW_PS30_TEMPS          32u
#define V9X_HSW_PS30_CONSTANTS      224u
#define V9X_HSW_PS30_TEMP_BLOCKS     12u
#define V9X_HSW_PS30_NO_SLOT        ((v9x_u8)0xffu)

/* ps_3_0 (H5a): v0-v9, by D3DDECLUSAGE (d3d9types.h): TEXCOORD 5, COLOR
 * 10. */
#define V9X_HSW_PS30_INPUTS         10u
#define V9X_HSW_PS30_NO_ATTR        ((v9x_u8)0xffu)
#define V9X_HSW_PS30_USAGE_TEXCOORD 5ul
#define V9X_HSW_PS30_USAGE_COLOR    10ul

/* ps_3_0 flow control (H5b): p0 in g117-g120 (one register a component,
 * 1.0 or 0.0 a channel), and each open loop's count left in one dword of
 * g121, a nesting level a dword: the counts are uniform, so a scalar
 * NoMask add keeps them whatever the channel enables. */
#define V9X_HSW_PS20_G_P     ((v9x_u8)117u)
#define V9X_HSW_PS20_G_LOOP  ((v9x_u8)121u)
/* vPos x and y (g122, g123) and vFace (g124), made at the kernel's start
 * when the program reads them (H5c, v9x_hsw_ps20_position_face). */
#define V9X_HSW_PS20_G_VPOS  ((v9x_u8)122u)
#define V9X_HSW_PS20_G_VFACE ((v9x_u8)124u)
/* Each open loop's aL (H5d), a float in g125's dword of the loop's nesting
 * level, beside its count: uniform like the count, i#.y at the loop and
 * i#.z added at its end. */
#define V9X_HSW_PS20_G_AL    ((v9x_u8)125u)
/* texldd's sample_d payload (H5d): six registers from g94, the source
 * slots and the first two work registers, which nothing holds across a
 * send; param j is built through source slot j, so a slot's pln lands
 * where its parameter goes. */
#define V9X_HSW_PS20_G_GRADS ((v9x_u8)94u)
#define V9X_HSW_PS20_GRADS   6ul
#define V9X_HSW_PS30_BLOCKS  32u
#define V9X_HSW_PS30_LOOPS   4u
#define V9X_HSW_PS30_BREAKS  64u
#define V9X_HSW_PS30_CALLS   4u
#define V9X_HSW_PS30_COUNT_MAX 255l
#define V9X_HSW_PS30_NONE    0xfffffffful

/* A block open while the body is walked: an if b# decided now (SIF), a
 * dynamic if (DIF), a loop (LOOP), or a loop of no turns (EMPTY). */
#define V9X_HSW_PS30_SIF   1u
#define V9X_HSW_PS30_DIF   2u
#define V9X_HSW_PS30_LOOP  3u
#define V9X_HSW_PS30_EMPTY 4u

typedef struct v9x_hsw_ps30_block {
    v9x_u32 kind;
    v9x_u32 at_if;          /* DIF: its IF; LOOP: its first instruction */
    v9x_u32 at_else;        /* DIF: its ELSE, or NONE                    */
    v9x_u32 level;          /* LOOP: its dword of G_LOOP (and G_AL)      */
    v9x_u32 al;             /* LOOP: a loop (sets aL), not a rep         */
    v9x_s32 step;           /* LOOP: aL's step, i#.z                    */
} V9X_HSW_PS30_BLOCK;

typedef struct v9x_hsw_ps30_break {
    v9x_u32 at;
    v9x_u32 jip_block;      /* the innermost IF or loop holding it       */
    v9x_u32 loop_block;     /* its loop                                  */
    v9x_u32 jip_done;
    v9x_s32 jip;
} V9X_HSW_PS30_BREAK;

/* The flags: f0.0 for texkill, f0.1 for the comparisons. */
#define V9X_HSW_PS20_FLAG_KILL ((v9x_u8)0u)
#define V9X_HSW_PS20_FLAG_CMP  ((v9x_u8)1u)

/* dcl's sampler types (shader9.h). */
#define V9X_HSW_PS20_TYPE_2D     2ul
#define V9X_HSW_PS20_TYPE_CUBE   3ul
#define V9X_HSW_PS20_TYPE_VOLUME 4ul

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
    int ps1x;               /* a ps_1_2-1_4 program (H3b)               */
    int ps14;               /* ps_1_4: t# are coordinates, not results  */
    v9x_u32 pads;           /* texm3x2/3x3 pad rows so far              */
    int ps30;               /* ps_3_0 (H5): v0-v9 by semantic, no t#     */
    /* H5e: each temporary's first register (r0-r11 fixed below 3.0, by
     * live range at 3.0), each constant's push slot (c_k in slot k below
     * 3.0, those read packed at 3.0; NO_SLOT when unread or pulled), and
     * the 3.0 temporaries cleared at the start. */
    v9x_u8 temp_reg[V9X_HSW_PS30_TEMPS];
    v9x_u8 const_slot[V9X_HSW_PS30_CONSTANTS];
    v9x_u32 temp_zero;
    /* H5e2: the pulled constant the answer registers hold, or NONE: an
     * ld (NoMask) fills them for every channel, and a send, a flow
     * instruction or a loop's top forgets it. */
    v9x_u32 pulled_k;
    /*
     * H5e3, denser kernels (2.0 and 3.0; 1.x keeps the plain form):
     * - result: where the instruction being lowered computes its channels,
     *   G_RESULT, or its destination when nothing it reads is that
     *   register (v9x_hsw_ps20_in_place);
     * - src_key: what each source register g94-g97 holds, an input's
     *   attribute and lane plus one, or 0; forgotten where pulled_k is;
     * - claims: how many of the current channel's operands hold each
     *   source register, when rotate lets an operand take any register
     *   no other holds (the arithmetic loop, every operand one channel's);
     * - direct: a pulled constant read in the answer registers, not
     *   copied out, when the instruction reads no other;
     * - pull_zero: the ld payload's lod and v hold 0.
     */
    v9x_u8 result;
    v9x_u32 src_key[4];
    v9x_u32 claims[4];
    int rotate;
    int direct;
    int pull_zero;
    v9x_u8 v_attr[V9X_HSW_PS30_INPUTS]; /* v# to setup attribute, or */
                            /* V9X_HSW_PS30_NO_ATTR                      */
    /* H5b: the i# and b# the kernel is built for (the application's, the
     * shader's defi and defb over them), the blocks open, the breaks
     * waiting for their jumps, the calls being inlined. */
    v9x_s32 ints[16][4];
    v9x_u32 bools;
    V9X_HSW_PS30_BLOCK block[V9X_HSW_PS30_BLOCKS];
    v9x_u32 blocks;
    v9x_u32 loops;
    V9X_HSW_PS30_BREAK brk[V9X_HSW_PS30_BREAKS];
    v9x_u32 breaks;
    v9x_u32 calls;
    int refused;            /* a shape this does not lower, found late   */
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

/*
 * An operand as the three-source form takes it (Vol 7 "3-src", Align16,
 * GRF only): a whole register, its eight dwords one a channel (Align16
 * SIMD8 reads a register as two vec4s, so swizzle xyzw gives channel n
 * dword n), or one dword replicated (RepCtrl). 0 for anything else, an
 * immediate above all.
 */
static int v9x_hsw_ps20_three(V9X_HSW_PS20_OP op, V9X_HSW_PS20_OP *out)
{
    if (op.file != V9X_HSW_EU_FILE_GRF || op.type != V9X_HSW_EU_TYPE_F) {
        return 0;
    }
    *out = op;
    out->type = V9X_HSW_EU_TYPE3_F;
    out->chan = V9X_HSW_EU_SWIZZLE_XYZW;
    if (op.vstride == V9X_HSW_EU_VSTRIDE_0 && op.width == V9X_HSW_EU_WIDTH_1 &&
        op.hstride == V9X_HSW_EU_HSTRIDE_0 && (op.subnr & 3u) == 0u) {
        out->rep = 1u;
        return 1;
    }
    out->rep = 0u;
    return op.vstride == V9X_HSW_EU_VSTRIDE_8 && op.subnr == 0u;
}

/*
 * dst = add + x y in one instruction, the EU's mad (H5e3), when all three
 * operands take the three-source form; 0, nothing emitted, when one does
 * not. The addend is src0: mad computes src0 + src1 src2 (recalled from
 * Mesa, whose ffma passes its addend first; the 4570 checks it through
 * every 2.0 and 3.0 row with a mad).
 */
static int v9x_hsw_ps20_mad(V9X_HSW_PS20_GEN *g, v9x_u8 dst,
                            V9X_HSW_PS20_OP add, V9X_HSW_PS20_OP x,
                            V9X_HSW_PS20_OP y)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_MAD, dst);
    if (!v9x_hsw_ps20_three(add, &inst.src0) ||
        !v9x_hsw_ps20_three(x, &inst.src1) ||
        !v9x_hsw_ps20_three(y, &inst.src2)) {
        return 0;
    }
    inst.align16 = 1u;
    inst.dst.type = V9X_HSW_EU_TYPE3_F;
    inst.dst.chan = 0xfu;
    v9x_hsw_ps20_emit(g, &inst);
    return 1;
}

/* sel.ge (max) or sel.l (min): src0 where the condition holds, so max
 * keeps a on a tie and min b, as the interpreter's a >= b and a < b. */
static void v9x_hsw_ps20_sel(V9X_HSW_PS20_GEN *g, v9x_u8 cond, v9x_u8 dst,
                             V9X_HSW_PS20_OP a, V9X_HSW_PS20_OP b)
{
    v9x_hsw_ps20_op2(g, V9X_HSW_EU_OP_SEL, cond, dst, a, b);
}

/* Whether an operand is a whole register read as it is: <8;8,1>, no
 * modifier. */
static int v9x_hsw_ps20_plain(V9X_HSW_PS20_OP op)
{
    return op.file == V9X_HSW_EU_FILE_GRF && op.mod == V9X_HSW_EU_MOD_NONE &&
           op.vstride == V9X_HSW_EU_VSTRIDE_8 && op.subnr == 0u;
}

/*
 * math.<function> dst a (b for pow). Each source is a plain register:
 * anything else - an immediate, a constant's scalar region, a source
 * modifier - is moved to one first (a to HOLD, b to WORK3). The extended
 * math unit's region and modifier rules were not read for Gen7.5 here,
 * and the mov costs one instruction.
 */
static void v9x_hsw_ps20_math2(V9X_HSW_PS20_GEN *g, v9x_u8 function,
                               v9x_u8 dst, V9X_HSW_PS20_OP a,
                               V9X_HSW_PS20_OP b)
{
    struct v9x_hsw_eu_inst inst;

    if (!v9x_hsw_ps20_plain(a)) {
        v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_HOLD, a, 0u);
        a = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_HOLD);
    }
    if (b.file != V9X_HSW_EU_FILE_ARF && !v9x_hsw_ps20_plain(b)) {
        v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_WORK3, b, 0u);
        b = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK3);
    }
    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_MATH, dst);
    inst.cond_mod = function;
    inst.src0 = a;
    inst.src1 = b;
    v9x_hsw_ps20_emit(g, &inst);
}

static void v9x_hsw_ps20_math(V9X_HSW_PS20_GEN *g, v9x_u8 function,
                              v9x_u8 dst, V9X_HSW_PS20_OP src)
{
    v9x_hsw_ps20_math2(g, function, dst, src, v9x_hsw_ps20_null());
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
 * A pulled constant c_k (H5e2) into the answer registers, x y z w each
 * the same in every channel: ld(8) from the pull entry with u = k, lod 0
 * and v 0 as integers in the payload's first three registers, NoMask so
 * a load in a branch serves every channel afterwards. Kept while
 * pulled_k says so.
 */
static void v9x_hsw_ps20_pull(V9X_HSW_PS20_GEN *g, v9x_u32 k)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u32 function;
    v9x_u32 desc;
    v9x_u32 n;

    if (g->pulled_k == k) {
        return;
    }
    /* lod and v stay 0 from the last pull until something forgets them
     * (H5e3). */
    for (n = 0ul; n < (g->pull_zero ? 1ul : 3ul); ++n) {
        v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_MOV,
                          (v9x_u8)(V9X_HSW_PS20_G_PAYLOAD + n));
        inst.mask_disable = 1u;
        inst.dst.type = V9X_HSW_EU_TYPE_D;
        inst.src0.file = V9X_HSW_EU_FILE_IMM;
        inst.src0.type = V9X_HSW_EU_TYPE_D;
        inst.src0.imm = n == 0ul ? k : 0ul;
        v9x_hsw_ps20_emit(g, &inst);
    }
    if (v9x_intel_hsw_eu_sampler_fc(V9X_HSW_SAMPLER_SIMD8, V9X_HSW_SAMPLE_LD,
                                    0u, (v9x_u8)V9X_HSW_PS20_PULL_ENTRY,
                                    &function) != V9X_STATUS_OK ||
        v9x_intel_hsw_eu_send_desc(3u, 4u, 0u, function, &desc) !=
            V9X_STATUS_OK) {
        g->failed = 1;
        return;
    }
    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_SEND, V9X_HSW_PS20_G_ANSWER);
    inst.mask_disable = 1u;
    inst.sfid = V9X_HSW_SFID_SAMPLER;
    inst.desc = desc;
    inst.dst.type = V9X_HSW_EU_TYPE_UW;
    inst.src0 = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_PAYLOAD);
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    v9x_hsw_ps20_emit(g, &inst);
    g->pulled_k = k;
    g->pull_zero = 1;
    g->info.pulled = 1ul;
}

/* What the answer and source registers hold, and the pull payload's
 * zeros, forgotten: at a send, a flow instruction, a loop's top, a
 * lookup's start (texldd builds its payload in g94-g99), and the build's
 * start. */
static void v9x_hsw_ps20_forget(V9X_HSW_PS20_GEN *g)
{
    v9x_u32 r;

    g->pulled_k = V9X_HSW_PS30_NONE;
    g->pull_zero = 0;
    for (r = 0ul; r < 4ul; ++r) {
        g->src_key[r] = 0ul;
    }
}

/*
 * The source register operand `slot` computes into (H5e3). Outside the
 * arithmetic loop, g94 + slot, as before. In it (rotate), g94 + slot if
 * no other operand of the channel holds it, else the first none does:
 * at most three operands hold one each, so one of four is free. Its key
 * is cleared and it is claimed; the caller records a key after a pln.
 */
static v9x_u8 v9x_hsw_ps20_fresh(V9X_HSW_PS20_GEN *g, v9x_u32 slot)
{
    v9x_u32 r = slot;

    if (g->rotate) {
        if (slot >= 4ul || g->claims[slot] != 0ul) {
            for (r = 0ul; r < 4ul && g->claims[r] != 0ul; ++r) {
            }
            if (r == 4ul) {
                g->failed = 1;
                r = 0ul;
            }
        }
        ++g->claims[r];
    }
    if (r < 4ul) {
        g->src_key[r] = 0ul;
    }
    return (v9x_u8)(V9X_HSW_PS20_G_SOURCE + r);
}

/*
 * v#[aL] (H5d): input src->index + aL's component `lane`, into dst. aL is
 * the innermost loop's (a rep leaves it alone), uniform, so each declared
 * input k is a candidate when aL is k - index: cmp.z on aL into f0.1,
 * then a pln under it. An index outside the declared inputs reads 0, as
 * the interpreter's outside its file. Outside a loop it is refused.
 */
static void v9x_hsw_ps20_indexed(V9X_HSW_PS20_GEN *g, v9x_u8 dst,
                                 const V9X_SM_REG *src, v9x_u32 lane)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u32 b = V9X_HSW_PS30_NONE;
    v9x_u32 n;
    v9x_u32 k;

    for (n = g->blocks; n > 0ul; --n) {
        if (g->block[n - 1ul].kind == V9X_HSW_PS30_LOOP &&
            g->block[n - 1ul].al != 0ul) {
            b = n - 1ul;
            break;
        }
    }
    if (b == V9X_HSW_PS30_NONE) {
        g->refused = 1;
        return;
    }
    v9x_hsw_ps20_mov(g, dst, v9x_hsw_ps20_imm(0.0f), 0u);
    for (k = 0ul; k < V9X_HSW_PS30_INPUTS; ++k) {
        v9x_u32 a = g->v_attr[k];

        if (a == V9X_HSW_PS30_NO_ATTR) {
            continue;
        }
        v9x_hsw_ps20_cmp(g, V9X_HSW_EU_COND_Z, V9X_HSW_PS20_FLAG_CMP,
                         v9x_hsw_ps20_scalar(V9X_HSW_PS20_G_AL,
                                             g->block[b].level),
                         v9x_hsw_ps20_imm((float)((v9x_s32)k -
                                                  (v9x_s32)src->index)));
        v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_PLN, dst);
        inst.pred_ctrl = 1u;
        inst.flag_subreg = V9X_HSW_PS20_FLAG_CMP;
        inst.src0 = v9x_hsw_ps20_reg(
            (v9x_u8)(g->desc->setup_grf + 2ul * a + lane / 2ul));
        inst.src0.subnr = (v9x_u8)((lane % 2ul) * 16ul);
        inst.src0.vstride = V9X_HSW_EU_VSTRIDE_0;
        inst.src0.width = V9X_HSW_EU_WIDTH_1;
        inst.src0.hstride = V9X_HSW_EU_HSTRIDE_0;
        inst.src1 = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_BARY);
        v9x_hsw_ps20_emit(g, &inst);
        g->info.attributes |= 1ul << a;
    }
}

/*
 * A shader source's channel c as an operand, its modifier applied. A
 * temporary or a constant is read where it is; an input (v0, v1, t0-t7)
 * is interpolated into source slot `slot` first. At 1.2 and 1.3 a t# is
 * the texture register, not the set. Negate and abs are the operand's
 * own modifiers; the 1.x ones are computed into the slot from it
 * (modifiers page: _bias x - 0.5, _bx2 2x - 1, 1-x, _x2 2x, and their
 * negations). _dz and _dw belong to 1.4's texld and texcrd alone and are
 * applied there.
 */
/*
 * Attribute a's lane interpolated for operand `slot` (H5e3): the source
 * register already holding it if there is one this operand may read (in
 * the arithmetic loop any; elsewhere only g94 + slot, which the operand
 * owns), else a pln into a fresh one, which then holds it. In the loop
 * an input prefers the register of its lane, so v0.x-w stay in g94-g97
 * from one instruction to the next. Not at 1.x, whose texture steps
 * write the source registers themselves.
 */
static V9X_HSW_PS20_OP v9x_hsw_ps20_input(V9X_HSW_PS20_GEN *g, v9x_u32 a,
                                          v9x_u32 lane, v9x_u32 slot,
                                          v9x_u8 *temp)
{
    v9x_u32 key = ((a << 2) | lane) + 1ul;
    v9x_u32 r;

    if (!g->ps1x) {
        for (r = 0ul; r < 4ul; ++r) {
            if (g->src_key[r] == key && (g->rotate || r == slot)) {
                if (g->rotate) {
                    ++g->claims[r];
                }
                *temp = (v9x_u8)(V9X_HSW_PS20_G_SOURCE + r);
                return v9x_hsw_ps20_reg(*temp);
            }
        }
    }
    *temp = v9x_hsw_ps20_fresh(g, g->rotate ? lane : slot);
    v9x_hsw_ps20_pln(g, *temp, a, lane);
    r = (v9x_u32)(*temp - V9X_HSW_PS20_G_SOURCE);
    if (!g->ps1x && r < 4ul) {
        g->src_key[r] = key;
    }
    return v9x_hsw_ps20_reg(*temp);
}

static V9X_HSW_PS20_OP v9x_hsw_ps20_source(V9X_HSW_PS20_GEN *g,
                                           const V9X_SM_REG *src, v9x_u32 c,
                                           v9x_u32 slot)
{
    v9x_u32 lane = ((v9x_u32)src->swizzle >> (2ul * c)) & 3ul;
    v9x_u8 temp = 0u;   /* the source register base is in, if it is */
    v9x_u8 into;
    V9X_HSW_PS20_OP base;

    switch (src->file) {
    case V9X_SM_FILE_TEMP:
        base = v9x_hsw_ps20_reg(
            (v9x_u8)(g->temp_reg[src->index & 31u] + lane));
        break;
    case V9X_SM_FILE_INPUT:
        if (src->rel != 0u) {
            temp = v9x_hsw_ps20_fresh(g, slot);
            v9x_hsw_ps20_indexed(g, temp, src, lane);
            base = v9x_hsw_ps20_reg(temp);
            break;
        }
        /* ps_3_0 (H5a): v# is the attribute its dcl's semantic names. */
        base = v9x_hsw_ps20_input(g,
                                  g->ps30 ? (v9x_u32)g->v_attr[src->index]
                                          : (v9x_u32)src->index,
                                  lane, slot, &temp);
        break;
    case V9X_SM_FILE_TEXTURE:
        if (g->ps1x && !g->ps14) {
            base = v9x_hsw_ps20_reg(
                (v9x_u8)(V9X_HSW_PS20_G_TR + 4ul * src->index + lane));
            break;
        }
        base = v9x_hsw_ps20_input(g, V9X_HSW_PS20_ATTR_TEXCOORD + src->index,
                                  lane, slot, &temp);
        break;
    /* ps_3_0's vPos (x, y; z and w read 0, the interpreter's) and vFace
     * (every component), made at the start (H5c). */
    case V9X_SM_FILE_MISCTYPE:
        if (src->index != 0u) {
            base = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_VFACE);
        } else if (lane < 2ul) {
            base = v9x_hsw_ps20_reg((v9x_u8)(V9X_HSW_PS20_G_VPOS + lane));
        } else {
            base = v9x_hsw_ps20_imm(0.0f);
        }
        break;
    /* A constant from its push slot (c_k in k below 3.0; packed at 3.0,
     * H5e), or one past the slots pulled into the answer registers and
     * made a register in the source slot, as an input is (H5e2). */
    default:
    {
        v9x_u32 k = src->index < V9X_HSW_PS30_CONSTANTS ? src->index : 0u;
        v9x_u32 at = g->const_slot[k];

        if (at == V9X_HSW_PS30_NO_SLOT) {
            v9x_hsw_ps20_pull(g, k);
            base = v9x_hsw_ps20_reg((v9x_u8)(V9X_HSW_PS20_G_ANSWER + lane));
            /* Read where the ld put it when the instruction pulls no other
             * constant (H5e3); else copied out before the next pull. */
            if (g->direct) {
                break;
            }
            temp = v9x_hsw_ps20_fresh(g, slot);
            v9x_hsw_ps20_mov(g, temp, base, 0u);
            base = v9x_hsw_ps20_reg(temp);
            break;
        }
        base = v9x_hsw_ps20_scalar((v9x_u8)(g->desc->const_grf + at / 2ul),
                                   4ul * (at % 2ul) + lane);
        break;
    }
    }
    switch (src->mod) {
    case V9X_SM_SRC_NEG:
        return v9x_hsw_ps20_neg(base);
    case V9X_SM_SRC_ABS:
        return v9x_hsw_ps20_abs(base);
    case V9X_SM_SRC_ABSNEG:
        return v9x_hsw_ps20_neg(v9x_hsw_ps20_abs(base));
    case V9X_SM_SRC_BIAS:
    case V9X_SM_SRC_BIASNEG:
    case V9X_SM_SRC_SIGN:
    case V9X_SM_SRC_SIGNNEG:
    case V9X_SM_SRC_COMP:
    case V9X_SM_SRC_X2:
    case V9X_SM_SRC_X2NEG:
        break;
    default:
        return base;
    }

    /* A 1.x modifier is computed into a source register: the one base is
     * in when this operand alone holds it (its key goes, as it no longer
     * holds the input), else a fresh one, this operand's hold on base let
     * go. */
    if (temp != 0u &&
        (!g->rotate || g->claims[temp - V9X_HSW_PS20_G_SOURCE] == 1ul)) {
        into = temp;
        if ((v9x_u32)(temp - V9X_HSW_PS20_G_SOURCE) < 4ul) {
            g->src_key[temp - V9X_HSW_PS20_G_SOURCE] = 0ul;
        }
    } else {
        into = v9x_hsw_ps20_fresh(g, slot);
        if (temp != 0u && g->rotate) {
            --g->claims[temp - V9X_HSW_PS20_G_SOURCE];
        }
    }
    switch (src->mod) {
    case V9X_SM_SRC_BIAS:
        v9x_hsw_ps20_add(g, into, base, v9x_hsw_ps20_imm(-0.5f));
        break;
    case V9X_SM_SRC_BIASNEG:
        v9x_hsw_ps20_add(g, into, v9x_hsw_ps20_neg(base),
                         v9x_hsw_ps20_imm(0.5f));
        break;
    case V9X_SM_SRC_SIGN:
        v9x_hsw_ps20_mul(g, into, base, v9x_hsw_ps20_imm(2.0f));
        v9x_hsw_ps20_add(g, into, v9x_hsw_ps20_reg(into),
                         v9x_hsw_ps20_imm(-1.0f));
        break;
    case V9X_SM_SRC_SIGNNEG:
        v9x_hsw_ps20_mul(g, into, base, v9x_hsw_ps20_imm(-2.0f));
        v9x_hsw_ps20_add(g, into, v9x_hsw_ps20_reg(into),
                         v9x_hsw_ps20_imm(1.0f));
        break;
    case V9X_SM_SRC_COMP:
        v9x_hsw_ps20_add(g, into, v9x_hsw_ps20_neg(base),
                         v9x_hsw_ps20_imm(1.0f));
        break;
    case V9X_SM_SRC_X2:
        v9x_hsw_ps20_mul(g, into, base, v9x_hsw_ps20_imm(2.0f));
        break;
    default:    /* X2NEG */
        v9x_hsw_ps20_mul(g, into, base, v9x_hsw_ps20_imm(-2.0f));
        break;
    }
    return v9x_hsw_ps20_reg(into);
}

/* a . b over terms channels into WORK. */
static void v9x_hsw_ps20_dot_of(V9X_HSW_PS20_GEN *g, const V9X_SM_REG *ra,
                                const V9X_SM_REG *rb, v9x_u32 terms)
{
    v9x_u32 c;

    for (c = 0ul; c < terms; ++c) {
        V9X_HSW_PS20_OP a = v9x_hsw_ps20_source(g, ra, c, 0ul);
        V9X_HSW_PS20_OP b = v9x_hsw_ps20_source(g, rb, c, 1ul);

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

/* src0 . src1 over terms channels into WORK. */
static void v9x_hsw_ps20_dot(V9X_HSW_PS20_GEN *g, const V9X_SM_INST *inst,
                             v9x_u32 terms)
{
    v9x_hsw_ps20_dot_of(g, &inst->src[0], &inst->src[1], terms);
}

/* The rows of m4x4, m4x3, m3x4, m3x3 and m3x2 (the interpreter's: one
 * dot product a row, a row a register from src1 on). */
static v9x_u32 v9x_hsw_ps20_matrix_rows(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M3X4:
        return 4ul;
    case V9X_SM_OP_M4X3:
    case V9X_SM_OP_M3X3:
        return 3ul;
    case V9X_SM_OP_M3X2:
        return 2ul;
    default:
        return 0ul;
    }
}

/* WORK into every written result channel: a scalar result replicates. */
static void v9x_hsw_ps20_replicate(V9X_HSW_PS20_GEN *g,
                                   const V9X_SM_INST *inst)
{
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) != 0u) {
            v9x_hsw_ps20_mov(g, (v9x_u8)(g->result + c),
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
    /* pow page: |src0|^src1, by the EU's pow. Anything to the power 0 is
     * 1, where pow(0, 0) is exp(0 * -inf) = NaN by the model's formula
     * and unknown on the EU; the interpreter's 0 to a positive power (0)
     * and to a negative one (infinity) are the formula's own. */
    case V9X_SM_OP_POW:
    {
        V9X_HSW_PS20_OP y = v9x_hsw_ps20_source(g, &inst->src[1], 0ul, 1ul);

        x = v9x_hsw_ps20_source(g, &inst->src[0], 0ul, 0ul);
        v9x_hsw_ps20_math2(g, V9X_HSW_EU_MATH_POW, V9X_HSW_PS20_G_WORK,
                           v9x_hsw_ps20_abs(x), y);
        v9x_hsw_ps20_cmp(g, V9X_HSW_EU_COND_Z, V9X_HSW_PS20_FLAG_CMP,
                         v9x_hsw_ps20_source(g, &inst->src[1], 0ul, 1ul),
                         v9x_hsw_ps20_imm(0.0f));
        v9x_hsw_ps20_pick(g, V9X_HSW_PS20_FLAG_CMP, V9X_HSW_PS20_G_WORK,
                          v9x_hsw_ps20_imm(1.0f),
                          v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
        v9x_hsw_ps20_replicate(g, inst);
        return;
    }
    /* nrm page: every channel times 1/sqrt(x^2 + y^2 + z^2), FLT_MAX for
     * 0, where the EU's rsq gives infinity. */
    case V9X_SM_OP_NRM:
        v9x_hsw_ps20_dot_of(g, &inst->src[0], &inst->src[0], 3ul);
        v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_RSQ, V9X_HSW_PS20_G_WORK,
                          v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
        v9x_hsw_ps20_sel(g, V9X_HSW_EU_COND_L, V9X_HSW_PS20_G_WORK,
                         v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                         v9x_hsw_ps20_imm(V9X_HSW_PS20_FLT_MAX));
        for (c = 0ul; c < 4ul; ++c) {
            if ((inst->dst.mask & (1u << c)) != 0u) {
                v9x_hsw_ps20_mul(g, (v9x_u8)(g->result + c),
                                 v9x_hsw_ps20_source(g, &inst->src[0], c,
                                                     0ul),
                                 v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
            }
        }
        return;
    /* crs page: the right-handed cross of xyz; a w channel reads 0. */
    case V9X_SM_OP_CRS:
        for (c = 0ul; c < 4ul; ++c) {
            v9x_u32 i = (c + 1ul) % 3ul;
            v9x_u32 j = (c + 2ul) % 3ul;
            v9x_u8 res = (v9x_u8)(g->result + c);

            if ((inst->dst.mask & (1u << c)) == 0u) {
                continue;
            }
            if (c == 3ul) {
                v9x_hsw_ps20_mov(g, res, v9x_hsw_ps20_imm(0.0f), 0u);
                continue;
            }
            /* a_i b_j - a_j b_i */
            v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK,
                             v9x_hsw_ps20_source(g, &inst->src[0], i, 0ul),
                             v9x_hsw_ps20_source(g, &inst->src[1], j, 1ul));
            v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK2,
                             v9x_hsw_ps20_source(g, &inst->src[0], j, 0ul),
                             v9x_hsw_ps20_source(g, &inst->src[1], i, 1ul));
            v9x_hsw_ps20_add(g, res, v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                             v9x_hsw_ps20_neg(v9x_hsw_ps20_reg(
                                 V9X_HSW_PS20_G_WORK2)));
        }
        return;
    /* sincos page: x the cosine, y the sine of src0's replicate, by the
     * EU's own (src1 and src2, the series constants, are not read); z and
     * w read 0. */
    case V9X_SM_OP_SINCOS:
        x = v9x_hsw_ps20_source(g, &inst->src[0], 0ul, 0ul);
        if (!v9x_hsw_ps20_plain(x)) {
            v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_WORK2, x, 0u);
            x = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK2);
        }
        for (c = 0ul; c < 4ul; ++c) {
            v9x_u8 res = (v9x_u8)(g->result + c);

            if ((inst->dst.mask & (1u << c)) == 0u) {
                continue;
            }
            if (c < 2ul) {
                v9x_hsw_ps20_math(g, c == 0ul ? V9X_HSW_EU_MATH_COS
                                              : V9X_HSW_EU_MATH_SIN,
                                  res, x);
            } else {
                v9x_hsw_ps20_mov(g, res, v9x_hsw_ps20_imm(0.0f), 0u);
            }
        }
        return;
    case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M4X3:
    case V9X_SM_OP_M3X4:
    case V9X_SM_OP_M3X3:
    case V9X_SM_OP_M3X2:
    {
        v9x_u32 rows = v9x_hsw_ps20_matrix_rows(inst->op);
        v9x_u32 terms = inst->op == V9X_SM_OP_M4X4 ||
                        inst->op == V9X_SM_OP_M4X3 ? 4ul : 3ul;

        for (c = 0ul; c < 4ul; ++c) {
            v9x_u8 res = (v9x_u8)(g->result + c);

            if ((inst->dst.mask & (1u << c)) == 0u) {
                continue;
            }
            if (c >= rows) {
                v9x_hsw_ps20_mov(g, res, v9x_hsw_ps20_imm(0.0f), 0u);
                continue;
            }
            {
                V9X_SM_REG row = inst->src[1];

                row.index = (v9x_u16)(row.index + c);
                v9x_hsw_ps20_dot_of(g, &inst->src[0], &row, terms);
            }
            v9x_hsw_ps20_mov(g, res, v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                             0u);
        }
        return;
    }
    default:
        break;
    }

    for (c = 0ul; c < 4ul; ++c) {
        v9x_u8 res = (v9x_u8)(g->result + c);
        V9X_HSW_PS20_OP a;
        V9X_HSW_PS20_OP b;
        V9X_HSW_PS20_OP d;

        if ((inst->dst.mask & (1u << c)) == 0u) {
            continue;
        }
        /* Every operand here is channel c's, so they may share the source
         * registers by claim (v9x_hsw_ps20_fresh). Not at 1.x. */
        g->claims[0] = 0ul;
        g->claims[1] = 0ul;
        g->claims[2] = 0ul;
        g->claims[3] = 0ul;
        g->rotate = !g->ps1x;
        a = v9x_hsw_ps20_source(g, &inst->src[0], c, 0ul);
        b = inst->sources > 1u ? v9x_hsw_ps20_source(g, &inst->src[1], c, 1ul)
                               : a;
        d = inst->sources > 2u ? v9x_hsw_ps20_source(g, &inst->src[2], c, 2ul)
                               : a;
        g->rotate = 0;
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
            if (g->ps1x || !v9x_hsw_ps20_mad(g, res, d, a, b)) {
                v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK, a, b);
                v9x_hsw_ps20_add(g, res, v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                                 d);
            }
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
        /* 1.x cnd: src1 where src0 > 0.5, strictly. */
        case V9X_SM_OP_CND:
            v9x_hsw_ps20_cmp(g, V9X_HSW_EU_COND_G, V9X_HSW_PS20_FLAG_CMP, a,
                             v9x_hsw_ps20_imm(0.5f));
            v9x_hsw_ps20_pick(g, V9X_HSW_PS20_FLAG_CMP, res, b, d);
            break;
        /* bem page (1.4): r = src0.r + M00 src1.r + M10 src1.g, g =
         * src0.g + M01 src1.r + M11 src1.g, M the bump matrix of the
         * stage the destination's number names (push block C8 + N);
         * b and a read 0. */
        case V9X_SM_OP_BEM:
            if (c >= 2ul) {
                v9x_hsw_ps20_mov(g, res, v9x_hsw_ps20_imm(0.0f), 0u);
                break;
            }
            {
                v9x_u32 k = V9X_HSW_PS20_C1X_BUMP + inst->dst.index;
                v9x_u8 reg = (v9x_u8)(g->desc->const_grf + k / 2ul);
                v9x_u32 at = 4ul * (k % 2ul);

                v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK,
                                 v9x_hsw_ps20_source(g, &inst->src[1], 0ul,
                                                     1ul),
                                 v9x_hsw_ps20_scalar(reg, at + c));
                v9x_hsw_ps20_add(g, V9X_HSW_PS20_G_WORK,
                                 v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK), a);
                v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK2,
                                 v9x_hsw_ps20_source(g, &inst->src[1], 1ul,
                                                     1ul),
                                 v9x_hsw_ps20_scalar(reg, at + 2ul + c));
                v9x_hsw_ps20_add(g, res,
                                 v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                                 v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK2));
            }
            break;
        /* lrp page: s0 s1 + (1 - s0) s2, as (s1 - s2) s0 + s2. */
        case V9X_SM_OP_LRP:
            v9x_hsw_ps20_add(g, V9X_HSW_PS20_G_WORK, b, v9x_hsw_ps20_neg(d));
            v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK,
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK), a);
            v9x_hsw_ps20_add(g, res, v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK), d);
            break;
        default:
            v9x_hsw_ps20_mov(g, res, a, 0u);
            break;
        }
    }
}

/* The destination's first register: r#, oC0, or at 1.2 and 1.3 a
 * texture register. */
static v9x_u8 v9x_hsw_ps20_destination(const V9X_HSW_PS20_GEN *g,
                                       const V9X_SM_INST *inst)
{
    if (inst->dst.file == V9X_SM_FILE_COLOROUT) {
        return V9X_HSW_PS20_G_OUT;
    }
    if (inst->dst.file == V9X_SM_FILE_TEXTURE) {
        return (v9x_u8)(V9X_HSW_PS20_G_TR + 4ul * inst->dst.index);
    }
    return g->temp_reg[inst->dst.index & 31u];
}

/*
 * A 1.x arithmetic result in the four registers at `at`, written channels
 * only: shifted (_x2, _x4, _x8, _d2, _d4, _d8: the token's signed four
 * bits), then saturated or held to [-max1x, max1x]
 * (PixelShader1xMaxValue). A NaN goes to the low end, as the
 * interpreter's clamp sends it: sel.ge against the low end picks the low
 * end when the compare fails.
 */
static void v9x_hsw_ps20_finish1x(V9X_HSW_PS20_GEN *g, const V9X_SM_INST *inst,
                                  v9x_u8 at)
{
    static const float shifts[16] = {
        1.0f, 2.0f, 4.0f, 8.0f, 1.0f, 1.0f, 1.0f, 1.0f,
        1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.125f, 0.25f, 0.5f
    };
    float scale = shifts[inst->dst.shift & 15u];
    int sat = (inst->dst.mod & V9X_SM_DST_SAT) != 0u;
    float high = sat ? 1.0f : g->desc->max1x;
    float low = sat ? 0.0f : -g->desc->max1x;
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        v9x_u8 r = (v9x_u8)(at + c);

        if ((inst->dst.mask & (1u << c)) == 0u) {
            continue;
        }
        if (scale != 1.0f) {
            v9x_hsw_ps20_mul(g, r, v9x_hsw_ps20_reg(r),
                             v9x_hsw_ps20_imm(scale));
        }
        v9x_hsw_ps20_sel(g, V9X_HSW_EU_COND_GE, r, v9x_hsw_ps20_reg(r),
                         v9x_hsw_ps20_imm(low));
        v9x_hsw_ps20_sel(g, V9X_HSW_EU_COND_L, r, v9x_hsw_ps20_reg(r),
                         v9x_hsw_ps20_imm(high));
    }
}

/* The result registers into the destination, written channels only,
 * saturated under _sat. oDepth takes the x channel (the interpreter's
 * value[0]) into its one register. */
/* f0.1 set where p0's component `k` of reg (swizzled) is not 0; the
 * return says whether the predicate is inverted (its NOT modifier). */
static int v9x_hsw_ps20_p0(V9X_HSW_PS20_GEN *g, const V9X_SM_REG *reg,
                           v9x_u32 k)
{
    v9x_u32 lane = ((v9x_u32)reg->swizzle >> (2ul * k)) & 3ul;

    v9x_hsw_ps20_cmp(g, V9X_HSW_EU_COND_NZ, V9X_HSW_PS20_FLAG_CMP,
                     v9x_hsw_ps20_reg((v9x_u8)(V9X_HSW_PS20_G_P + lane)),
                     v9x_hsw_ps20_imm(0.0f));
    return reg->mod == V9X_SM_SRC_NOT;
}

/* mov dst src under f0.1 (inverted with inv). */
static void v9x_hsw_ps20_pmov(V9X_HSW_PS20_GEN *g, v9x_u8 dst,
                              V9X_HSW_PS20_OP src, v9x_u8 saturate, int inv)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_MOV, dst);
    inst.saturate = saturate;
    inst.pred_ctrl = 1u;
    inst.pred_inv = inv ? 1u : 0u;
    inst.flag_subreg = V9X_HSW_PS20_FLAG_CMP;
    inst.src0 = src;
    v9x_hsw_ps20_emit(g, &inst);
}

/* The result registers into the destination, written channels only,
 * saturated under _sat. oDepth takes the x channel (the interpreter's
 * value[0]) into its one register. A predicated instruction (ps_3_0,
 * H5b) writes each channel where p0's swizzled component allows, as the
 * interpreter's v9x_sm_ref_predicate. */
static void v9x_hsw_ps20_commit(V9X_HSW_PS20_GEN *g, const V9X_SM_INST *inst,
                                v9x_u8 from)
{
    v9x_u8 dst = v9x_hsw_ps20_destination(g, inst);
    v9x_u8 sat = (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? 1u : 0u;
    int predicated = (inst->flags & V9X_SM_INST_PREDICATED) != 0u;
    v9x_u32 c;

    if (inst->dst.file == V9X_SM_FILE_DEPTHOUT) {
        if (predicated) {
            v9x_hsw_ps20_pmov(g, V9X_HSW_PS20_G_DEPTH,
                              v9x_hsw_ps20_reg(from), sat,
                              v9x_hsw_ps20_p0(g, &inst->pred, 0ul));
            return;
        }
        v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_DEPTH, v9x_hsw_ps20_reg(from),
                         sat);
        return;
    }
    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) == 0u) {
            continue;
        }
        if (predicated) {
            v9x_hsw_ps20_pmov(g, (v9x_u8)(dst + c),
                              v9x_hsw_ps20_reg((v9x_u8)(from + c)), sat,
                              v9x_hsw_ps20_p0(g, &inst->pred, c));
            continue;
        }
        v9x_hsw_ps20_mov(g, (v9x_u8)(dst + c),
                         v9x_hsw_ps20_reg((v9x_u8)(from + c)), sat);
    }
}

/*
 * texld, texldp and texldb, on a 2D, cube or volume sampler, send(8) as
 * SIMD8 with no header to sampler s and binding table entry 1 + s; the
 * answer is then swizzled by the sampler operand, as the interpreter
 * does at 3.0 (an identity at 2.0). A sampler with no texture answers
 * (0, 0, 0, 1), unsent, as hsw_ps11.c's stages do.
 *
 * The coordinates: u and v for 2D, u v r for a cube or a volume, each
 * over w for texldp. A cube's are then divided by their largest
 * magnitude, as hsw_ps11.c's cubes are (V9XHSWMM /ps11:1 and :3 sampled
 * cubes so on the 4570); the face and the point on it are the same
 * either way. texldb sends "sample_b" with the bias, w, first
 * (V9X_HSW_SAMPLE_B: recalled, measured at H4).
 */
/*
 * The lookup whose parameters are already in the payload: count
 * coordinates from g102, or from g103 under sample_b's bias or sample_l's
 * level in g102, or sample_d's six from g94 (H5d); a cube's divided by
 * their largest magnitude first; send(8) of message type `type` to
 * sampler s, binding table entry 1 + s, into the answer registers. A
 * sampler with no texture answers (0, 0, 0, 1), unsent.
 */
static void v9x_hsw_ps20_send(V9X_HSW_PS20_GEN *g, v9x_u32 sampler,
                              v9x_u32 count, int cube, v9x_u8 type)
{
    struct v9x_hsw_eu_inst send;
    v9x_u32 lead = type == V9X_HSW_SAMPLE_B || type == V9X_HSW_SAMPLE_L
                       ? 1ul : 0ul;
    v9x_u8 payload = type == V9X_HSW_SAMPLE_D ? V9X_HSW_PS20_G_GRADS
                                              : V9X_HSW_PS20_G_PAYLOAD;
    v9x_u32 length = type == V9X_HSW_SAMPLE_D ? 3ul * count : count + lead;
    v9x_u8 at = (v9x_u8)(payload + lead);
    v9x_u32 function;
    v9x_u32 desc;
    v9x_u32 c;

    v9x_hsw_ps20_forget(g);   /* the answer becomes the lookup's */
    g->info.samplers |= 1ul << sampler;
    if ((g->desc->unbound & (1ul << sampler)) != 0ul) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_hsw_ps20_mov(g, (v9x_u8)(V9X_HSW_PS20_G_ANSWER + c),
                             v9x_hsw_ps20_imm(c == 3ul ? 1.0f : 0.0f), 0u);
        }
        return;
    }
    if (cube) {
        v9x_hsw_ps20_sel(g, V9X_HSW_EU_COND_GE, V9X_HSW_PS20_G_WORK,
                         v9x_hsw_ps20_abs(v9x_hsw_ps20_reg(at)),
                         v9x_hsw_ps20_abs(v9x_hsw_ps20_reg((v9x_u8)(at + 1u))));
        v9x_hsw_ps20_sel(g, V9X_HSW_EU_COND_GE, V9X_HSW_PS20_G_WORK,
                         v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                         v9x_hsw_ps20_abs(v9x_hsw_ps20_reg((v9x_u8)(at + 2u))));
        v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_INV, V9X_HSW_PS20_G_WORK,
                          v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
        for (c = 0ul; c < 3ul; ++c) {
            v9x_hsw_ps20_mul(g, (v9x_u8)(at + c),
                             v9x_hsw_ps20_reg((v9x_u8)(at + c)),
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
        }
    }
    if (v9x_intel_hsw_eu_sampler_fc(V9X_HSW_SAMPLER_SIMD8,
                                    type, (v9x_u8)sampler,
                                    (v9x_u8)(1ul + sampler),
                                    &function) != V9X_STATUS_OK ||
        v9x_intel_hsw_eu_send_desc((v9x_u8)length, 4u, 0u, function,
                                   &desc) !=
            V9X_STATUS_OK) {
        g->failed = 1;
        return;
    }
    v9x_hsw_ps20_inst(&send, V9X_HSW_EU_OP_SEND, V9X_HSW_PS20_G_ANSWER);
    send.sfid = V9X_HSW_SFID_SAMPLER;
    send.desc = desc;
    send.dst.type = V9X_HSW_EU_TYPE_UW;
    send.src0 = v9x_hsw_ps20_reg(payload);
    send.src0.type = V9X_HSW_EU_TYPE_UD;
    v9x_hsw_ps20_emit(g, &send);
}

static void v9x_hsw_ps20_texld(V9X_HSW_PS20_GEN *g, const V9X_SM_INST *inst)
{
    v9x_u32 sampler = inst->src[1].index;
    v9x_u32 type = g->sampler_type[sampler];
    v9x_u32 count = type == V9X_HSW_PS20_TYPE_2D ? 2ul : 3ul;
    /* texldl (H5d) leads with its level, src0.w, as texldb with its
     * bias: sample_l. */
    int levelled = inst->op == V9X_SM_OP_TEXLDL;
    int biased = (inst->control & V9X_SM_TEX_BIAS) != 0u || levelled;
    v9x_u8 at = (v9x_u8)(V9X_HSW_PS20_G_PAYLOAD + (biased ? 1u : 0u));
    v9x_u32 c;

    /* The payload is built through the source registers (texldd's in
     * them): what they held is forgotten first (H5e3). */
    v9x_hsw_ps20_forget(g);

    /* texldd (H5d), 2D only: sample_d's u du/dx du/dy v dv/dx dv/dy,
     * from src0 and the gradients src2 and src3. Parameter j goes through
     * source slot j, whose register is where it goes (G_GRADS). */
    if (inst->op == V9X_SM_OP_TEXLDD) {
        for (c = 0ul; c < V9X_HSW_PS20_GRADS; ++c) {
            const V9X_SM_REG *from = c % 3ul == 0ul ? &inst->src[0]
                                     : c % 3ul == 1ul ? &inst->src[2]
                                                      : &inst->src[3];

            v9x_hsw_ps20_mov(g, (v9x_u8)(V9X_HSW_PS20_G_GRADS + c),
                             v9x_hsw_ps20_source(g, from, c / 3ul, c), 0u);
        }
        v9x_hsw_ps20_send(g, sampler, 2ul, 0, V9X_HSW_SAMPLE_D);
    } else {
        if ((inst->control & V9X_SM_TEX_PROJECT) != 0u) {
            v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_INV, V9X_HSW_PS20_G_WORK,
                              v9x_hsw_ps20_source(g, &inst->src[0], 3ul,
                                                  0ul));
            for (c = 0ul; c < count; ++c) {
                v9x_hsw_ps20_mul(g, (v9x_u8)(at + c),
                                 v9x_hsw_ps20_source(g, &inst->src[0], c,
                                                     1ul + c),
                                 v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
            }
        } else {
            for (c = 0ul; c < count; ++c) {
                v9x_hsw_ps20_mov(g, (v9x_u8)(at + c),
                                 v9x_hsw_ps20_source(g, &inst->src[0], c,
                                                     c),
                                 0u);
            }
        }
        if (biased) {
            v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_PAYLOAD,
                             v9x_hsw_ps20_source(g, &inst->src[0], 3ul, 3ul),
                             0u);
        }
        v9x_hsw_ps20_send(g, sampler, count,
                          type == V9X_HSW_PS20_TYPE_CUBE,
                          levelled ? V9X_HSW_SAMPLE_L
                          : biased ? V9X_HSW_SAMPLE_B : V9X_HSW_SAMPLE);
    }
    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) != 0u) {
            v9x_u32 from = ((v9x_u32)inst->src[1].swizzle >> (2ul * c)) & 3ul;

            v9x_hsw_ps20_mov(g, (v9x_u8)(g->result + c),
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

/* Coordinate set `stage`'s component k, interpolated into dst. */
static void v9x_hsw_ps20_tc(V9X_HSW_PS20_GEN *g, v9x_u8 dst, v9x_u32 stage,
                            v9x_u32 k)
{
    v9x_hsw_ps20_pln(g, dst, V9X_HSW_PS20_ATTR_TEXCOORD + stage, k);
}

/* The 1.x bump matrix's or luminance terms' dword k for stage, from the
 * push block (C8 + N, C16 + N). */
static V9X_HSW_PS20_OP v9x_hsw_ps20_c1x(const V9X_HSW_PS20_GEN *g,
                                        v9x_u32 base, v9x_u32 stage,
                                        v9x_u32 k)
{
    v9x_u32 reg = base + stage;

    return v9x_hsw_ps20_scalar((v9x_u8)(g->desc->const_grf + reg / 2ul),
                               4ul * (reg % 2ul) + k);
}

/* A texm row: coordinate set stage's xyz . src0's rgb (its modifier
 * applied), into dst (not WORK). */
static void v9x_hsw_ps20_row(V9X_HSW_PS20_GEN *g, const V9X_SM_INST *inst,
                             v9x_u32 stage, v9x_u8 dst)
{
    v9x_u8 set = (v9x_u8)(V9X_HSW_PS20_G_SOURCE + 3u);
    v9x_u32 k;

    for (k = 0ul; k < 3ul; ++k) {
        V9X_HSW_PS20_OP n = v9x_hsw_ps20_source(g, &inst->src[0], k, k);

        v9x_hsw_ps20_tc(g, set, stage, k);
        if (k == 0ul) {
            v9x_hsw_ps20_mul(g, dst, v9x_hsw_ps20_reg(set), n);
        } else {
            v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK, v9x_hsw_ps20_reg(set),
                             n);
            v9x_hsw_ps20_add(g, dst, v9x_hsw_ps20_reg(dst),
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
        }
    }
}

/* The answer into the texture register of stage (1.2, 1.3), whole. */
static void v9x_hsw_ps20_to_tr(V9X_HSW_PS20_GEN *g, v9x_u32 stage)
{
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        v9x_hsw_ps20_mov(g, (v9x_u8)(V9X_HSW_PS20_G_TR + 4ul * stage + c),
                         v9x_hsw_ps20_reg(
                             (v9x_u8)(V9X_HSW_PS20_G_ANSWER + c)),
                         0u);
    }
}

/* dst = num / den, or 1 where den is 0 (texm3x2depth, texdepth, _dz and
 * _dw: the interpreter's rule). num must not be WORK2. */
static void v9x_hsw_ps20_ratio(V9X_HSW_PS20_GEN *g, v9x_u8 dst,
                               V9X_HSW_PS20_OP num, V9X_HSW_PS20_OP den)
{
    v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_INV, V9X_HSW_PS20_G_WORK2, den);
    v9x_hsw_ps20_mul(g, dst, num, v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK2));
    v9x_hsw_ps20_cmp(g, V9X_HSW_EU_COND_Z, V9X_HSW_PS20_FLAG_CMP, den,
                     v9x_hsw_ps20_imm(0.0f));
    v9x_hsw_ps20_pick(g, V9X_HSW_PS20_FLAG_CMP, dst, v9x_hsw_ps20_imm(1.0f),
                      v9x_hsw_ps20_reg(dst));
}

/*
 * The 1.2 and 1.3 texture instructions, by the interpreter's rules
 * (d3d_shader9_ref.c, v9x_sm_ref_texture1x): stage N, the destination's
 * number, reads coordinate set N and writes texture register N; tex and
 * texbem divide u and v by w on a projected stage; texcoord clamps to
 * [0, 1] with w 1; texkill tests the set; texbem adds stage N's bump
 * matrix times the source's r and g, texbeml then scales rgb by b times
 * the luminance scale plus its offset; texreg2ar, gb and rgb sample at
 * the source's channels; texdp3 and the texm rows dot the set with the
 * source's rgb; texm3x2tex samples (pad, row), texm3x2depth makes
 * pad / row the depth; texm3x3 writes (pad, pad, row, 1), texm3x3tex
 * samples them, spec and vspec the reflection 2 (N.E) / (N.N) N - E of
 * the eye vector (a constant, or the three sets' w). A three-coordinate
 * lookup on a stage that is not a cube is a volume's.
 */
static void v9x_hsw_ps20_texture1x(V9X_HSW_PS20_GEN *g,
                                   const V9X_SM_INST *inst, int *kills,
                                   int *depth)
{
    v9x_u32 stage = inst->dst.index;
    int cube = (g->desc->cube & (1ul << stage)) != 0ul;
    int projected = (g->desc->projected & (1ul << stage)) != 0ul;
    v9x_u8 tr = (v9x_u8)(V9X_HSW_PS20_G_TR + 4ul * stage);
    v9x_u8 p = V9X_HSW_PS20_G_PAYLOAD;
    v9x_u32 k;

    switch (inst->op) {
    case V9X_SM_OP_TEX:
        if (cube) {
            for (k = 0ul; k < 3ul; ++k) {
                v9x_hsw_ps20_tc(g, (v9x_u8)(p + k), stage, k);
            }
            v9x_hsw_ps20_send(g, stage, 3ul, 1, 0);
            v9x_hsw_ps20_to_tr(g, stage);
            return;
        }
        /* fall through: u and v, projected where the stage says */
    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
        v9x_hsw_ps20_tc(g, p, stage, 0ul);
        v9x_hsw_ps20_tc(g, (v9x_u8)(p + 1u), stage, 1ul);
        if (projected) {
            v9x_hsw_ps20_tc(g, V9X_HSW_PS20_G_WORK2, stage, 3ul);
            v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_INV, V9X_HSW_PS20_G_WORK2,
                              v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK2));
            for (k = 0ul; k < 2ul; ++k) {
                v9x_hsw_ps20_mul(g, (v9x_u8)(p + k),
                                 v9x_hsw_ps20_reg((v9x_u8)(p + k)),
                                 v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK2));
            }
        }
        if (inst->op != V9X_SM_OP_TEX) {
            /* u + m00 r + m10 g, v + m01 r + m11 g. */
            V9X_HSW_PS20_OP r = v9x_hsw_ps20_source(g, &inst->src[0], 0ul,
                                                    0ul);
            V9X_HSW_PS20_OP gg = v9x_hsw_ps20_source(g, &inst->src[0], 1ul,
                                                     1ul);

            for (k = 0ul; k < 2ul; ++k) {
                v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK, r,
                                 v9x_hsw_ps20_c1x(g, V9X_HSW_PS20_C1X_BUMP,
                                                  stage, k));
                v9x_hsw_ps20_add(g, (v9x_u8)(p + k),
                                 v9x_hsw_ps20_reg((v9x_u8)(p + k)),
                                 v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
                v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK, gg,
                                 v9x_hsw_ps20_c1x(g, V9X_HSW_PS20_C1X_BUMP,
                                                  stage, 2ul + k));
                v9x_hsw_ps20_add(g, (v9x_u8)(p + k),
                                 v9x_hsw_ps20_reg((v9x_u8)(p + k)),
                                 v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
            }
        }
        if (inst->op == V9X_SM_OP_TEXBEML) {
            /* The scale, b times the luminance scale plus its offset, in
             * WORK3, which the send does not touch. */
            v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK3,
                             v9x_hsw_ps20_source(g, &inst->src[0], 2ul, 2ul),
                             v9x_hsw_ps20_c1x(g, V9X_HSW_PS20_C1X_LUMINANCE,
                                              stage, 0ul));
            v9x_hsw_ps20_add(g, V9X_HSW_PS20_G_WORK3,
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK3),
                             v9x_hsw_ps20_c1x(g, V9X_HSW_PS20_C1X_LUMINANCE,
                                              stage, 1ul));
        }
        v9x_hsw_ps20_send(g, stage, 2ul, 0, 0);
        v9x_hsw_ps20_to_tr(g, stage);
        if (inst->op == V9X_SM_OP_TEXBEML) {
            for (k = 0ul; k < 3ul; ++k) {
                v9x_hsw_ps20_mul(g, (v9x_u8)(tr + k),
                                 v9x_hsw_ps20_reg((v9x_u8)(tr + k)),
                                 v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK3));
            }
        }
        return;

    case V9X_SM_OP_TEXCOORD:
        for (k = 0ul; k < 3ul; ++k) {
            v9x_hsw_ps20_tc(g, (v9x_u8)(tr + k), stage, k);
            v9x_hsw_ps20_mov(g, (v9x_u8)(tr + k),
                             v9x_hsw_ps20_reg((v9x_u8)(tr + k)), 1u);
        }
        v9x_hsw_ps20_mov(g, (v9x_u8)(tr + 3u), v9x_hsw_ps20_imm(1.0f), 0u);
        return;

    case V9X_SM_OP_TEXKILL:
        for (k = 0ul; k < 3ul; ++k) {
            v9x_u8 x = V9X_HSW_PS20_G_SOURCE;

            v9x_hsw_ps20_tc(g, x, stage, k);
            if (!*kills) {
                v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_KILL,
                                 v9x_hsw_ps20_reg(x), 0u);
                *kills = 1;
                continue;
            }
            v9x_hsw_ps20_sel(g, V9X_HSW_EU_COND_L, V9X_HSW_PS20_G_KILL,
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_KILL),
                             v9x_hsw_ps20_reg(x));
        }
        return;

    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXREG2RGB:
    {
        static const v9x_u8 from[3][3] = {
            { 3u, 0u, 2u }, { 1u, 2u, 2u }, { 0u, 1u, 2u }
        };
        v9x_u32 which = inst->op == V9X_SM_OP_TEXREG2AR ? 0ul :
                        inst->op == V9X_SM_OP_TEXREG2GB ? 1ul : 2ul;
        v9x_u32 count = which == 2ul && cube ? 3ul : 2ul;

        for (k = 0ul; k < count; ++k) {
            v9x_hsw_ps20_mov(g, (v9x_u8)(p + k),
                             v9x_hsw_ps20_source(g, &inst->src[0],
                                                 from[which][k], k),
                             0u);
        }
        v9x_hsw_ps20_send(g, stage, count, count == 3ul, 0);
        v9x_hsw_ps20_to_tr(g, stage);
        return;
    }

    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X3PAD:
        v9x_hsw_ps20_row(g, inst, stage,
                         (v9x_u8)(V9X_HSW_PS20_G_PAD + (g->pads & 1ul)));
        ++g->pads;
        return;

    case V9X_SM_OP_TEXDP3TEX:
    case V9X_SM_OP_TEXDP3:
        v9x_hsw_ps20_row(g, inst, stage, p);
        if (inst->op == V9X_SM_OP_TEXDP3) {
            for (k = 0ul; k < 4ul; ++k) {
                v9x_hsw_ps20_mov(g, (v9x_u8)(tr + k), v9x_hsw_ps20_reg(p),
                                 0u);
            }
            return;
        }
        v9x_hsw_ps20_mov(g, (v9x_u8)(p + 1u), v9x_hsw_ps20_imm(0.0f), 0u);
        v9x_hsw_ps20_send(g, stage, 2ul, 0, 0);
        v9x_hsw_ps20_to_tr(g, stage);
        return;

    case V9X_SM_OP_TEXM3X2TEX:
    case V9X_SM_OP_TEXM3X2DEPTH:
        g->pads = 0ul;
        v9x_hsw_ps20_row(g, inst, stage, (v9x_u8)(p + 1u));
        if (inst->op == V9X_SM_OP_TEXM3X2DEPTH) {
            v9x_hsw_ps20_ratio(g, V9X_HSW_PS20_G_DEPTH,
                               v9x_hsw_ps20_reg(V9X_HSW_PS20_G_PAD),
                               v9x_hsw_ps20_reg((v9x_u8)(p + 1u)));
            *depth = 1;
            return;
        }
        v9x_hsw_ps20_mov(g, p, v9x_hsw_ps20_reg(V9X_HSW_PS20_G_PAD), 0u);
        v9x_hsw_ps20_send(g, stage, 2ul, 0, 0);
        v9x_hsw_ps20_to_tr(g, stage);
        return;

    default:
        break;
    }

    /* texm3x3, tex, spec, vspec: N = (pad, pad, row) in the payload. */
    g->pads = 0ul;
    v9x_hsw_ps20_row(g, inst, stage, (v9x_u8)(p + 2u));
    v9x_hsw_ps20_mov(g, p, v9x_hsw_ps20_reg(V9X_HSW_PS20_G_PAD), 0u);
    v9x_hsw_ps20_mov(g, (v9x_u8)(p + 1u),
                     v9x_hsw_ps20_reg((v9x_u8)(V9X_HSW_PS20_G_PAD + 1u)), 0u);
    if (inst->op == V9X_SM_OP_TEXM3X3) {
        for (k = 0ul; k < 3ul; ++k) {
            v9x_hsw_ps20_mov(g, (v9x_u8)(tr + k),
                             v9x_hsw_ps20_reg((v9x_u8)(p + k)), 0u);
        }
        v9x_hsw_ps20_mov(g, (v9x_u8)(tr + 3u), v9x_hsw_ps20_imm(1.0f), 0u);
        return;
    }
    if (inst->op != V9X_SM_OP_TEXM3X3TEX) {
        V9X_HSW_PS20_OP e[3];

        /* The eye vector: the three sets' w (vspec), or src1. */
        for (k = 0ul; k < 3ul; ++k) {
            if (inst->op == V9X_SM_OP_TEXM3X3VSPEC) {
                v9x_u8 slot = (v9x_u8)(V9X_HSW_PS20_G_SOURCE + k);

                v9x_hsw_ps20_tc(g, slot, stage - 2ul + k, 3ul);
                e[k] = v9x_hsw_ps20_reg(slot);
            } else {
                e[k] = v9x_hsw_ps20_source(g, &inst->src[1], k, k);
            }
        }
        /* N.E into WORK, N.N into WORK2, WORK3 the products. */
        for (k = 0ul; k < 3ul; ++k) {
            V9X_HSW_PS20_OP n = v9x_hsw_ps20_reg((v9x_u8)(p + k));

            if (k == 0ul) {
                v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK, n, e[k]);
                v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK2, n, n);
                continue;
            }
            v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK3, n, e[k]);
            v9x_hsw_ps20_add(g, V9X_HSW_PS20_G_WORK,
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK3));
            v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK3, n, n);
            v9x_hsw_ps20_add(g, V9X_HSW_PS20_G_WORK2,
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK2),
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK3));
        }
        v9x_hsw_ps20_math(g, V9X_HSW_EU_MATH_INV, V9X_HSW_PS20_G_WORK2,
                          v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK2));
        v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK,
                         v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                         v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK2));
        v9x_hsw_ps20_mul(g, V9X_HSW_PS20_G_WORK,
                         v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK),
                         v9x_hsw_ps20_imm(2.0f));
        for (k = 0ul; k < 3ul; ++k) {
            v9x_u8 at = (v9x_u8)(p + k);

            v9x_hsw_ps20_mul(g, at, v9x_hsw_ps20_reg(at),
                             v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
            v9x_hsw_ps20_add(g, at, v9x_hsw_ps20_reg(at),
                             v9x_hsw_ps20_neg(e[k]));
        }
    }
    v9x_hsw_ps20_send(g, stage, 3ul, cube, 0);
    v9x_hsw_ps20_to_tr(g, stage);
}

/*
 * The 1.4 texture instructions (v9x_sm_ref_texture14): texld samples
 * stage N, the destination's number, at the source's coordinates (a cube
 * stage's three, else two; projection ignored), texcrd copies them, each
 * x and y first over z (_dz) or w (_dw), 1 where that is 0; both write
 * the destination under its mask (result registers, then the commit).
 * texdepth makes r5.r / r5.g the depth, 1 where r5.g is 0.
 */
static void v9x_hsw_ps20_texture14(V9X_HSW_PS20_GEN *g,
                                   const V9X_SM_INST *inst, int *depth)
{
    v9x_u32 stage = inst->dst.index;
    int cube = (g->desc->cube & (1ul << stage)) != 0ul;
    v9x_u32 count = inst->op == V9X_SM_OP_TEXCOORD ? 4ul : (cube ? 3ul : 2ul);
    v9x_u8 at = inst->op == V9X_SM_OP_TEXCOORD ? V9X_HSW_PS20_G_RESULT
                                               : V9X_HSW_PS20_G_PAYLOAD;
    V9X_SM_REG reg = inst->src[0];
    v9x_u32 k;

    if (inst->op == V9X_SM_OP_TEXDEPTH) {
        v9x_u8 r5 = (v9x_u8)(V9X_HSW_PS20_G_R + 4u * 5u);

        v9x_hsw_ps20_ratio(g, V9X_HSW_PS20_G_DEPTH, v9x_hsw_ps20_reg(r5),
                           v9x_hsw_ps20_reg((v9x_u8)(r5 + 1u)));
        *depth = 1;
        return;
    }
    reg.mod = V9X_SM_SRC_NONE;
    for (k = 0ul; k < count; ++k) {
        v9x_hsw_ps20_mov(g, (v9x_u8)(at + k),
                         v9x_hsw_ps20_source(g, &reg, k, k), 0u);
    }
    if (inst->src[0].mod == V9X_SM_SRC_DZ ||
        inst->src[0].mod == V9X_SM_SRC_DW) {
        v9x_u8 d = (v9x_u8)(V9X_HSW_PS20_G_SOURCE + 3u);

        v9x_hsw_ps20_mov(g, d,
                         v9x_hsw_ps20_source(g, &reg,
                                             inst->src[0].mod ==
                                                     V9X_SM_SRC_DZ ? 2ul
                                                                   : 3ul,
                                             3ul),
                         0u);
        for (k = 0ul; k < 2ul; ++k) {
            v9x_hsw_ps20_ratio(g, (v9x_u8)(at + k),
                               v9x_hsw_ps20_reg((v9x_u8)(at + k)),
                               v9x_hsw_ps20_reg(d));
        }
    }
    if (inst->op == V9X_SM_OP_TEXCOORD) {
        return;
    }
    v9x_hsw_ps20_send(g, stage, count, cube, 0);
    for (k = 0ul; k < 4ul; ++k) {
        v9x_hsw_ps20_mov(g, (v9x_u8)(V9X_HSW_PS20_G_RESULT + k),
                         v9x_hsw_ps20_reg(
                             (v9x_u8)(V9X_HSW_PS20_G_ANSWER + k)),
                         0u);
    }
}

/* send(8) the render target write from g112-g115, EOT; under the kill
 * flag when the shader has texkill (hsw_ps11.c's Haswell write). With
 * oDepth the message is a register longer, the source depth after the
 * colour (g116): the SIMD8 render target write's payload order R, G, B,
 * A, then source depth, with no oMask, recalled from the PRM's message
 * layout and Mesa's; the draw must also set the pixel shader's computed
 * depth mode (H4). Not measured. */
/* Ivy Bridge (v9x_intel_hsw_ps20_set_ivb): a predicated EOT write is
 * drawn whole there (hsw_ps11.c's v9x_hsw_ps11_write), so a texkill goes
 * through the write's header as hsw_ps11.c's Ivy Bridge kernels send it:
 * and(1) g1.14:UW f0.0:UW g1.14:UW {NoMask}, the kept pixels into the
 * dispatch mask's copy, then g0 and g1 to g110-g111 (the answer
 * registers, free by now) ahead of the colours, header present. */
static int v9x_hsw_ps20_ivb;

void v9x_intel_hsw_ps20_set_ivb(int ivb)
{
    v9x_hsw_ps20_ivb = ivb != 0;
}

#define V9X_HSW_PS20_G_HEADER ((v9x_u8)110u)

static void v9x_hsw_ps20_kill_header(V9X_HSW_PS20_GEN *g)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u8 k;

    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_AND, 1u);
    inst.exec_size = V9X_HSW_EU_EXEC_1;
    inst.mask_disable = 1u;
    inst.dst.type = V9X_HSW_EU_TYPE_UW;
    inst.dst.subnr = 28u;
    inst.src0 = v9x_hsw_ps20_scalar(0x30u, 0ul);
    inst.src0.file = V9X_HSW_EU_FILE_ARF;
    inst.src0.type = V9X_HSW_EU_TYPE_UW;
    inst.src1 = v9x_hsw_ps20_scalar(1u, 7ul);
    inst.src1.type = V9X_HSW_EU_TYPE_UW;
    v9x_hsw_ps20_emit(g, &inst);
    for (k = 0u; k < 2u; ++k) {
        v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_MOV,
                          (v9x_u8)(V9X_HSW_PS20_G_HEADER + k));
        inst.mask_disable = 1u;
        inst.dst.type = V9X_HSW_EU_TYPE_UD;
        inst.src0 = v9x_hsw_ps20_reg(k);
        inst.src0.type = V9X_HSW_EU_TYPE_UD;
        v9x_hsw_ps20_emit(g, &inst);
    }
}

static void v9x_hsw_ps20_write(V9X_HSW_PS20_GEN *g, int kill, int depth)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u32 function;
    v9x_u32 desc;
    int header = kill && v9x_hsw_ps20_ivb;

    if (v9x_intel_hsw_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 0u,
                                     &function) != V9X_STATUS_OK ||
        v9x_intel_hsw_eu_send_desc((v9x_u8)((depth ? 5u : 4u) +
                                            (header ? 2u : 0u)),
                                   0u, header ? 1u : 0u, function,
                                   &desc) !=
            V9X_STATUS_OK) {
        g->failed = 1;
        return;
    }
    if (header) {
        v9x_hsw_ps20_kill_header(g);
    }
    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_SEND, 0u);
    inst.sfid = V9X_HSW_SFID_DP_RC;
    inst.eot = 1u;
    inst.desc = desc;
    inst.dst = v9x_hsw_ps20_null();
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.src0 = v9x_hsw_ps20_reg(header ? V9X_HSW_PS20_G_HEADER
                                        : V9X_HSW_PS20_G_OUT);
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    if (kill && !header) {
        inst.pred_ctrl = 1u;
        inst.flag_subreg = V9X_HSW_PS20_FLAG_KILL;
    }
    v9x_hsw_ps20_emit(g, &inst);
}

/* Whether a source operand is one this reads: r0-r11, v0-v1, t0-t7 or
 * c0-c31, not relative, with no modifier but negate and abs. At 3.0,
 * v0-v9 that a dcl gave a semantic the vertex carries, and no t#. */
static int v9x_hsw_ps20_source_ok(const V9X_HSW_PS20_GEN *g,
                                  const V9X_SM_REG *src)
{
    /* v#[aL] (H5d): any of v0-v9 as the base; where the index lands is
     * found at run time, and outside a loop the walk refuses it. */
    if (g->ps30 && src->file == V9X_SM_FILE_INPUT && src->rel != 0u) {
        return src->rel_file == V9X_SM_FILE_LOOP &&
               src->index < V9X_HSW_PS30_INPUTS &&
               (src->mod == V9X_SM_SRC_NONE || src->mod == V9X_SM_SRC_NEG ||
                src->mod == V9X_SM_SRC_ABS ||
                src->mod == V9X_SM_SRC_ABSNEG);
    }
    if (g->ps30 && src->file == V9X_SM_FILE_INPUT) {
        return src->rel == 0u &&
               (src->mod == V9X_SM_SRC_NONE || src->mod == V9X_SM_SRC_NEG ||
                src->mod == V9X_SM_SRC_ABS ||
                src->mod == V9X_SM_SRC_ABSNEG) &&
               src->index < V9X_HSW_PS30_INPUTS &&
               g->v_attr[src->index] != V9X_HSW_PS30_NO_ATTR;
    }
    if (g->ps30 && src->file == V9X_SM_FILE_TEXTURE) {
        return 0;
    }
    /* vPos (0) and vFace (1), H5c. */
    if (g->ps30 && src->file == V9X_SM_FILE_MISCTYPE) {
        return src->rel == 0u && src->index < 2u &&
               (src->mod == V9X_SM_SRC_NONE || src->mod == V9X_SM_SRC_NEG ||
                src->mod == V9X_SM_SRC_ABS ||
                src->mod == V9X_SM_SRC_ABSNEG);
    }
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
        return src->index < V9X_HSW_PS30_TEMPS;
    case V9X_SM_FILE_INPUT:
        return src->index < V9X_HSW_PS20_COLOURS;
    case V9X_SM_FILE_TEXTURE:
        return src->index < V9X_HSW_PS20_SETS;
    case V9X_SM_FILE_CONST:
        return src->index < (g->ps30 ? V9X_HSW_PS30_CONSTANTS
                                     : V9X_HSW_PS20_CONSTANTS);
    default:
        return 0;
    }
}

/* The 1.2 and 1.3 texture instructions (v9x_sm_ref_is_texture1x). */
static int v9x_hsw_ps20_is_texture1x(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXCOORD:
    case V9X_SM_OP_TEXKILL:
    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXREG2RGB:
    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X2TEX:
    case V9X_SM_OP_TEXM3X2DEPTH:
    case V9X_SM_OP_TEXM3X3PAD:
    case V9X_SM_OP_TEXM3X3TEX:
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
    case V9X_SM_OP_TEXM3X3:
    case V9X_SM_OP_TEXDP3:
    case V9X_SM_OP_TEXDP3TEX:
        return 1;
    default:
        return 0;
    }
}

/* A 1.x source: r0-r5, v0-v1, c0-c7, t0-t3 (t0-t5 at 1.4), not
 * relative, with a 1.x modifier (not _dz or _dw, which only 1.4's texld
 * and texcrd take, checked there). */
static int v9x_hsw_ps20_source_ok1x(const V9X_HSW_PS20_GEN *g,
                                    const V9X_SM_REG *src)
{
    if (src->rel != 0u || src->mod == V9X_SM_SRC_DZ ||
        src->mod == V9X_SM_SRC_DW || src->mod == V9X_SM_SRC_NOT) {
        return 0;
    }
    switch (src->file) {
    case V9X_SM_FILE_TEMP:
        return src->index < V9X_HSW_PS20_1X_TEMPS;
    case V9X_SM_FILE_INPUT:
        return src->index < V9X_HSW_PS20_COLOURS;
    case V9X_SM_FILE_CONST:
        return src->index < 8u;
    case V9X_SM_FILE_TEXTURE:
        return src->index < (g->ps14 ? V9X_HSW_PS20_14_STAGES
                                     : V9X_HSW_PS20_1X_STAGES);
    default:
        return 0;
    }
}

/*
 * Whether this lowers a ps_1_2-1_4 program (H3b): every instruction one
 * the interpreter runs at that version, its registers in range, no
 * lookup of two coordinates on a cube stage (texbem, texbeml, texreg2ar,
 * texreg2gb, texdp3tex, texm3x2tex: Gen3 refuses the same), vspec on
 * stage 2 or above, and a co-issued instruction arithmetic.
 */
static int v9x_hsw_ps20_supported1x(V9X_HSW_PS20_GEN *g)
{
    const V9X_SM_PROGRAM *program = g->program;
    v9x_u32 i;
    v9x_u32 k;

    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        v9x_u32 stage = inst->dst.index;
        int cube = stage < 8u && (g->desc->cube & (1ul << stage)) != 0ul;

        if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u ||
            inst->dst.rel != 0u) {
            return 0;
        }
        switch (inst->op) {
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_COMMENT:
        case V9X_SM_OP_END:
            continue;
        case V9X_SM_OP_PHASE:
            if (!g->ps14) {
                return 0;
            }
            continue;
        default:
            break;
        }
        if ((inst->flags & V9X_SM_INST_COISSUE) != 0u &&
            (inst->op == V9X_SM_OP_TEX || inst->op == V9X_SM_OP_TEXCOORD ||
             inst->op == V9X_SM_OP_TEXKILL || inst->op == V9X_SM_OP_TEXDEPTH ||
             v9x_hsw_ps20_is_texture1x(inst->op))) {
            return 0;
        }
        if (g->ps14) {
            switch (inst->op) {
            case V9X_SM_OP_TEX:
            case V9X_SM_OP_TEXCOORD:
                if (inst->dst.file != V9X_SM_FILE_TEMP ||
                    stage >= V9X_HSW_PS20_1X_TEMPS ||
                    (inst->src[0].file != V9X_SM_FILE_TEXTURE &&
                     inst->src[0].file != V9X_SM_FILE_TEMP)) {
                    return 0;
                }
                {
                    V9X_SM_REG reg = inst->src[0];

                    reg.mod = V9X_SM_SRC_NONE;
                    if ((inst->src[0].mod != V9X_SM_SRC_NONE &&
                         inst->src[0].mod != V9X_SM_SRC_DZ &&
                         inst->src[0].mod != V9X_SM_SRC_DW) ||
                        !v9x_hsw_ps20_source_ok1x(g, &reg)) {
                        return 0;
                    }
                }
                continue;
            case V9X_SM_OP_TEXDEPTH:
                if (inst->dst.file != V9X_SM_FILE_TEMP || stage != 5u) {
                    return 0;
                }
                continue;
            case V9X_SM_OP_TEXKILL:
            {
                V9X_SM_REG reg = inst->dst;

                reg.mod = V9X_SM_SRC_NONE;
                if ((reg.file != V9X_SM_FILE_TEMP &&
                     reg.file != V9X_SM_FILE_TEXTURE) ||
                    !v9x_hsw_ps20_source_ok1x(g, &reg)) {
                    return 0;
                }
                continue;
            }
            default:
                break;
            }
        } else if (v9x_hsw_ps20_is_texture1x(inst->op)) {
            if (inst->dst.file != V9X_SM_FILE_TEXTURE ||
                stage >= V9X_HSW_PS20_1X_STAGES) {
                return 0;
            }
            switch (inst->op) {
            case V9X_SM_OP_TEXBEM:
            case V9X_SM_OP_TEXBEML:
            case V9X_SM_OP_TEXREG2AR:
            case V9X_SM_OP_TEXREG2GB:
            case V9X_SM_OP_TEXDP3TEX:
            case V9X_SM_OP_TEXM3X2TEX:
                if (cube) {
                    return 0;
                }
                break;
            case V9X_SM_OP_TEXM3X3VSPEC:
                if (stage < 2ul) {
                    return 0;
                }
                break;
            default:
                break;
            }
            for (k = 0ul; k < inst->sources && k < 2ul; ++k) {
                if (!v9x_hsw_ps20_source_ok1x(g, &inst->src[k])) {
                    return 0;
                }
            }
            continue;
        }
        switch (inst->op) {
        case V9X_SM_OP_MOV:
        case V9X_SM_OP_ADD:
        case V9X_SM_OP_SUB:
        case V9X_SM_OP_MAD:
        case V9X_SM_OP_MUL:
        case V9X_SM_OP_LRP:
        case V9X_SM_OP_DP3:
        case V9X_SM_OP_DP4:
        case V9X_SM_OP_CND:
        case V9X_SM_OP_CMP:
            break;
        case V9X_SM_OP_BEM:
            if (!g->ps14 || stage >= 8u) {
                return 0;
            }
            break;
        default:
            return 0;
        }
        if (!((inst->dst.file == V9X_SM_FILE_TEMP &&
               stage < V9X_HSW_PS20_1X_TEMPS) ||
              (!g->ps14 && inst->dst.file == V9X_SM_FILE_TEXTURE &&
               stage < V9X_HSW_PS20_1X_STAGES)) ||
            inst->sources > 3u) {
            return 0;
        }
        for (k = 0ul; k < inst->sources; ++k) {
            if (!v9x_hsw_ps20_source_ok1x(g, &inst->src[k])) {
                return 0;
            }
        }
    }
    return 1;
}

/* p0 named by a predicate operand: itself, swizzled, or with NOT. */
static int v9x_hsw_ps20_p0_ok(const V9X_SM_REG *reg)
{
    return reg->file == V9X_SM_FILE_PREDICATE && reg->index == 0u &&
           reg->rel == 0u &&
           (reg->mod == V9X_SM_SRC_NONE || reg->mod == V9X_SM_SRC_NOT);
}

/*
 * ps_3_0's flow instructions (H5b): 1 when inst is one this lowers, 0
 * when it is one this does not, -1 when it is not flow control. if takes
 * b# or p0; ifc, breakc and setp two of 2.0's sources; rep an i#, loop
 * aL and an i#; breakp and callnz p0 or (callnz) b#; call a label.
 */
static int v9x_hsw_ps20_flow_ok(const V9X_HSW_PS20_GEN *g,
                                const V9X_SM_INST *inst)
{
    int pred = (inst->flags & V9X_SM_INST_PREDICATED) != 0u;

    switch (inst->op) {
    case V9X_SM_OP_DEFI:
    case V9X_SM_OP_DEFB:
    case V9X_SM_OP_ELSE:
    case V9X_SM_OP_ENDIF:
    case V9X_SM_OP_ENDREP:
    case V9X_SM_OP_ENDLOOP:
    case V9X_SM_OP_BREAK:
    case V9X_SM_OP_LABEL:
    case V9X_SM_OP_RET:
        return pred ? 0 : 1;
    case V9X_SM_OP_IF:
        return !pred &&
               ((inst->src[0].file == V9X_SM_FILE_CONSTBOOL &&
                 inst->src[0].index < 16u) ||
                v9x_hsw_ps20_p0_ok(&inst->src[0])) ? 1 : 0;
    case V9X_SM_OP_IFC:
    case V9X_SM_OP_BREAKC:
        return !pred && v9x_hsw_ps20_source_ok(g, &inst->src[0]) &&
               v9x_hsw_ps20_source_ok(g, &inst->src[1]) ? 1 : 0;
    case V9X_SM_OP_SETP:
        return !pred && inst->dst.file == V9X_SM_FILE_PREDICATE &&
               inst->dst.index == 0u &&
               v9x_hsw_ps20_source_ok(g, &inst->src[0]) &&
               v9x_hsw_ps20_source_ok(g, &inst->src[1]) ? 1 : 0;
    case V9X_SM_OP_REP:
        return !pred && inst->src[0].file == V9X_SM_FILE_CONSTINT &&
               inst->src[0].index < 16u ? 1 : 0;
    case V9X_SM_OP_LOOP:
        return !pred && inst->src[0].file == V9X_SM_FILE_LOOP &&
               inst->src[1].file == V9X_SM_FILE_CONSTINT &&
               inst->src[1].index < 16u ? 1 : 0;
    case V9X_SM_OP_BREAKP:
        return !pred && v9x_hsw_ps20_p0_ok(&inst->src[0]) ? 1 : 0;
    case V9X_SM_OP_CALL:
        return !pred && inst->src[0].file == V9X_SM_FILE_LABEL ? 1 : 0;
    case V9X_SM_OP_CALLNZ:
        return !pred && inst->src[0].file == V9X_SM_FILE_LABEL &&
               ((inst->src[1].file == V9X_SM_FILE_CONSTBOOL &&
                 inst->src[1].index < 16u) ||
                v9x_hsw_ps20_p0_ok(&inst->src[1])) ? 1 : 0;
    default:
        return -1;
    }
}

/*
 * Whether this lowers the whole program, before any code is made:
 * ps_2_0 (2.x's extras are H5's), no predication or 1.x shift, a
 * destination of r0-r11, oC0 or oDepth's x, every source as
 * v9x_hsw_ps20_source_ok (a matrix's every row), texld, texldp and
 * texldb only on declared 2D, cube or volume samplers. Fills
 * sampler_type from the dcls.
 */
static int v9x_hsw_ps20_supported(V9X_HSW_PS20_GEN *g)
{
    const V9X_SM_PROGRAM *program = g->program;
    v9x_u32 i;
    v9x_u32 k;

    if (program->pixel == 0ul) {
        return 0;
    }
    /* ps_1_1-1_4 (H3b). A DirectX 9 context's ps_1_1 comes here, where its
     * draws' vertices are read in place; at DDI 8 it is hsw_ps11.c's, as
     * 1.0 always is. */
    if (program->major == 1ul) {
        if (program->minor < 1ul || program->minor > 4ul) {
            return 0;
        }
        g->ps1x = 1;
        g->ps14 = program->minor == 4ul;
        return v9x_hsw_ps20_supported1x(g);
    }
    if (!((program->major == 2ul && program->minor == 0ul) ||
          (program->major == 3ul && program->minor == 0ul))) {
        return 0;
    }
    /* ps_3_0 (H5a): each input's attribute from its dcl's semantic,
     * COLORk attribute k, TEXCOORDk 2 + k, the slots the core fills by
     * semantic for a 3.0 program (the Oland's slice 5a); any other
     * semantic is not carried, and the input is refused where read. */
    g->ps30 = program->major == 3ul;
    for (i = 0ul; i < V9X_HSW_PS30_INPUTS; ++i) {
        g->v_attr[i] = V9X_HSW_PS30_NO_ATTR;
    }
    for (i = 0ul; g->ps30 && i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op != V9X_SM_OP_DCL ||
            inst->dst.file != V9X_SM_FILE_INPUT ||
            inst->dst.index >= V9X_HSW_PS30_INPUTS) {
            continue;
        }
        if (inst->imm[0] == V9X_HSW_PS30_USAGE_COLOR &&
            inst->imm[1] < V9X_HSW_PS20_COLOURS) {
            g->v_attr[inst->dst.index] = (v9x_u8)inst->imm[1];
        } else if (inst->imm[0] == V9X_HSW_PS30_USAGE_TEXCOORD &&
                   inst->imm[1] < V9X_HSW_PS20_SETS) {
            g->v_attr[inst->dst.index] =
                (v9x_u8)(V9X_HSW_PS20_ATTR_TEXCOORD + inst->imm[1]);
        }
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

        if (g->ps30) {
            int flow = v9x_hsw_ps20_flow_ok(g, inst);

            if (flow == 0) {
                return 0;
            }
            if (flow > 0) {
                continue;
            }
        }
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
                if (!v9x_hsw_ps20_source_ok(g, &reg) ||
                    reg.file == V9X_SM_FILE_CONST) {
                    return 0;
                }
            }
            continue;
        case V9X_SM_OP_TEX:
            if (inst->src[1].file != V9X_SM_FILE_SAMPLER ||
                inst->src[1].index >= V9X_HSW_PS20_SAMPLERS ||
                (g->sampler_type[inst->src[1].index] !=
                     V9X_HSW_PS20_TYPE_2D &&
                 g->sampler_type[inst->src[1].index] !=
                     V9X_HSW_PS20_TYPE_CUBE &&
                 g->sampler_type[inst->src[1].index] !=
                     V9X_HSW_PS20_TYPE_VOLUME) ||
                inst->dst.file == V9X_SM_FILE_DEPTHOUT) {
                return 0;
            }
            sources = 1u;
            break;
        /* H5d, ps_3_0 only: texldl as texld (sample_l); texldd on 2D
         * alone (sample_d; a cube's gradients would need its own
         * transform, a volume's three a direction: the Oland's refusals
         * too); dsx and dsy. */
        case V9X_SM_OP_TEXLDL:
        case V9X_SM_OP_TEXLDD:
            if (!g->ps30 || inst->src[1].file != V9X_SM_FILE_SAMPLER ||
                inst->src[1].index >= V9X_HSW_PS20_SAMPLERS ||
                inst->dst.file == V9X_SM_FILE_DEPTHOUT) {
                return 0;
            }
            if (inst->op == V9X_SM_OP_TEXLDL &&
                g->sampler_type[inst->src[1].index] !=
                    V9X_HSW_PS20_TYPE_2D &&
                g->sampler_type[inst->src[1].index] !=
                    V9X_HSW_PS20_TYPE_CUBE &&
                g->sampler_type[inst->src[1].index] !=
                    V9X_HSW_PS20_TYPE_VOLUME) {
                return 0;
            }
            if (inst->op == V9X_SM_OP_TEXLDD &&
                (g->sampler_type[inst->src[1].index] !=
                     V9X_HSW_PS20_TYPE_2D ||
                 !v9x_hsw_ps20_source_ok(g, &inst->src[2]) ||
                 !v9x_hsw_ps20_source_ok(g, &inst->src[3]))) {
                return 0;
            }
            sources = 1u;
            break;
        case V9X_SM_OP_DSX:
        case V9X_SM_OP_DSY:
            if (!g->ps30) {
                return 0;
            }
            break;
        case V9X_SM_OP_M4X4:
        case V9X_SM_OP_M4X3:
        case V9X_SM_OP_M3X4:
        case V9X_SM_OP_M3X3:
        case V9X_SM_OP_M3X2:
        {
            V9X_SM_REG last = inst->src[1];

            last.index = (v9x_u16)(last.index +
                                   v9x_hsw_ps20_matrix_rows(inst->op) - 1ul);
            if (!v9x_hsw_ps20_source_ok(g, &last)) {
                return 0;
            }
            break;
        }
        case V9X_SM_OP_LRP:
        case V9X_SM_OP_POW:
        case V9X_SM_OP_NRM:
        case V9X_SM_OP_CRS:
        case V9X_SM_OP_SINCOS:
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
        if (((inst->flags & V9X_SM_INST_PREDICATED) != 0u &&
             !(g->ps30 && v9x_hsw_ps20_p0_ok(&inst->pred))) ||
            inst->dst.shift != 0u ||
            !((inst->dst.file == V9X_SM_FILE_TEMP &&
               inst->dst.index < V9X_HSW_PS30_TEMPS) ||
              (inst->dst.file == V9X_SM_FILE_COLOROUT &&
               inst->dst.index == 0u) ||
              (inst->dst.file == V9X_SM_FILE_DEPTHOUT &&
               inst->dst.index == 0u && (inst->dst.mask & 1u) != 0u)) ||
            inst->dst.rel != 0u || sources > 3u) {
            return 0;
        }
        for (k = 0ul; k < sources; ++k) {
            if (!v9x_hsw_ps20_source_ok(g, &inst->src[k])) {
                return 0;
            }
        }
    }
    return 1;
}

/* ---- ps_3_0 vPos and vFace (H5c) ---------------------------------- */

/* Whether any source of the program reads misc register `index` (vPos 0,
 * vFace 1). */
static int v9x_hsw_ps20_reads_misc(const V9X_SM_PROGRAM *program,
                                   v9x_u32 index)
{
    v9x_u32 i;
    v9x_u32 k;

    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        for (k = 0ul; k < inst->sources && k < 4ul; ++k) {
            if (inst->src[k].file == V9X_SM_FILE_MISCTYPE &&
                inst->src[k].index == index) {
                return 1;
            }
        }
    }
    return 0;
}

/*
 * vPos and vFace from the thread payload, at the kernel's start, as
 * Mesa's Gen7 backend makes them (recalled, not read in the PRM here; the
 * card checks them with V9XD9's Sm3VposVface):
 *
 *   - vPos: each SIMD8 thread is two 2x2 subspans; g1.4 and g1.5 (words)
 *     are the first's upper-left X and Y, g1.6 and g1.7 the second's.
 *     add(8) WORK:UW g1.4<2;4,0>:UW 0x10101010:V gives each channel its
 *     X (the subspan's, plus 0 1 0 1 across it), and g1.5 with
 *     0x11001100 its Y; a mov makes them float. The destination must be
 *     a word, as Mesa's: a D one gave x and y each other's offsets on the
 *     4570 (Sm3DerivVpos, boot 457), which Sm3VposVface, reading only
 *     each subspan's upper-left pixel, could not see. Whole pixel numbers,
 *     which is D3D9's vPos (its pixel centres are whole, the Oland's
 *     slice 5c measured): no half-pixel offset.
 *   - vFace: g0.0's bit 15 is set for a back-facing primitive. and(8)
 *     with 0x8000, then -1.0 where it is set and 1.0 where not.
 */
#define V9X_HSW_PS20_SUBSPAN_X_BYTE 8u      /* g1.4, a word */
#define V9X_HSW_PS20_SUBSPAN_Y_BYTE 10u     /* g1.5         */
#define V9X_HSW_PS20_PIXEL_DX ((v9x_u32)0x10101010ul)
#define V9X_HSW_PS20_PIXEL_DY ((v9x_u32)0x11001100ul)
#define V9X_HSW_PS20_BACK_FACING ((v9x_u32)0x00008000ul)

static void v9x_hsw_ps20_position_face(V9X_HSW_PS20_GEN *g)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u32 axis;

    for (axis = 0ul; g->ps30 && axis < 2ul &&
                     v9x_hsw_ps20_reads_misc(g->program, 0ul);
         ++axis) {
        v9x_u8 dst = (v9x_u8)(V9X_HSW_PS20_G_VPOS + axis);

        /* Into a word destination, as Mesa: into D the 4570 swapped the
         * x and y offsets within each subspan (boot 457, 2026-12-11). */
        v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_ADD, V9X_HSW_PS20_G_WORK);
        inst.dst.type = V9X_HSW_EU_TYPE_UW;
        inst.src0 = v9x_hsw_ps20_reg(1u);
        inst.src0.type = V9X_HSW_EU_TYPE_UW;
        inst.src0.subnr = (v9x_u8)(axis == 0ul ? V9X_HSW_PS20_SUBSPAN_X_BYTE
                                               : V9X_HSW_PS20_SUBSPAN_Y_BYTE);
        inst.src0.vstride = V9X_HSW_EU_VSTRIDE_2;
        inst.src0.width = V9X_HSW_EU_WIDTH_4;
        inst.src0.hstride = V9X_HSW_EU_HSTRIDE_0;
        inst.src1.file = V9X_HSW_EU_FILE_IMM;
        inst.src1.type = V9X_HSW_EU_TYPE_IMM_V;
        inst.src1.imm = axis == 0ul ? V9X_HSW_PS20_PIXEL_DX
                                    : V9X_HSW_PS20_PIXEL_DY;
        v9x_hsw_ps20_emit(g, &inst);
        v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_MOV, dst);
        inst.src0 = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK);
        inst.src0.type = V9X_HSW_EU_TYPE_UW;
        v9x_hsw_ps20_emit(g, &inst);
    }
    if (!g->ps30 || !v9x_hsw_ps20_reads_misc(g->program, 1ul)) {
        return;
    }
    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_AND, V9X_HSW_PS20_G_VFACE);
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.src0 = v9x_hsw_ps20_scalar(0u, 0ul);
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    inst.src1.file = V9X_HSW_EU_FILE_IMM;
    inst.src1.type = V9X_HSW_EU_TYPE_UD;
    inst.src1.imm = V9X_HSW_PS20_BACK_FACING;
    v9x_hsw_ps20_emit(g, &inst);
    v9x_hsw_ps20_inst(&inst, V9X_HSW_EU_OP_CMP, 0u);
    inst.dst = v9x_hsw_ps20_null();
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.cond_mod = V9X_HSW_EU_COND_NZ;
    inst.flag_subreg = V9X_HSW_PS20_FLAG_CMP;
    inst.src0 = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_VFACE);
    inst.src0.type = V9X_HSW_EU_TYPE_UD;
    inst.src1.file = V9X_HSW_EU_FILE_IMM;
    inst.src1.type = V9X_HSW_EU_TYPE_UD;
    inst.src1.imm = 0ul;
    v9x_hsw_ps20_emit(g, &inst);
    v9x_hsw_ps20_pick(g, V9X_HSW_PS20_FLAG_CMP, V9X_HSW_PS20_G_VFACE,
                      v9x_hsw_ps20_imm(-1.0f), v9x_hsw_ps20_imm(1.0f));
}

/* ---- ps_3_0 derivatives (H5d) ------------------------------------- */

/* Align16 swizzles, two bits a component from x: x y x y and z w z w. */
#define V9X_HSW_PS20_SWIZZLE_XYXY ((v9x_u8)0x44u)
#define V9X_HSW_PS20_SWIZZLE_ZWZW ((v9x_u8)0xeeu)

/*
 * dsx and dsy, the interpreter's: within each 2x2 subspan (channels
 * 0-3 and 4-7: (x, y) (x+1, y) (x, y+1) (x+1, y+1)), the right pixel less
 * the left of each row for dsx, the lower less the upper of each column
 * for dsy. Each component is made a register in WORK, then, as Mesa's
 * Gen7 "fine" derivatives (recalled):
 *
 *   dsx: add(8) dst WORK.1<2;2,0> -WORK.0<2;2,0>, Align1: channels 0
 *        and 1 read elements 1 and 0, channels 2 and 3 elements 3 and 2.
 *   dsy: add(8) dst WORK<4>.zwzw -WORK<4>.xyxy, Align16: each subspan's
 *        lower pair less its upper pair.
 *
 * Under divergent flow D3D leaves them undefined, as here.
 */
static void v9x_hsw_ps20_derivative(V9X_HSW_PS20_GEN *g,
                                    const V9X_SM_INST *inst)
{
    struct v9x_hsw_eu_inst op;
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) == 0u) {
            continue;
        }
        v9x_hsw_ps20_mov(g, V9X_HSW_PS20_G_WORK,
                         v9x_hsw_ps20_source(g, &inst->src[0], c, 0ul), 0u);
        v9x_hsw_ps20_inst(&op, V9X_HSW_EU_OP_ADD,
                          (v9x_u8)(g->result + c));
        op.src0 = v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK);
        op.src1 = v9x_hsw_ps20_neg(v9x_hsw_ps20_reg(V9X_HSW_PS20_G_WORK));
        if (inst->op == V9X_SM_OP_DSX) {
            op.src0.subnr = 4u;
            op.src0.vstride = V9X_HSW_EU_VSTRIDE_2;
            op.src0.width = V9X_HSW_EU_WIDTH_2;
            op.src0.hstride = V9X_HSW_EU_HSTRIDE_0;
            op.src1.vstride = V9X_HSW_EU_VSTRIDE_2;
            op.src1.width = V9X_HSW_EU_WIDTH_2;
            op.src1.hstride = V9X_HSW_EU_HSTRIDE_0;
        } else {
            op.align16 = 1u;
            op.dst.chan = 0xfu;
            op.src0.vstride = V9X_HSW_EU_VSTRIDE_4;
            op.src0.chan = V9X_HSW_PS20_SWIZZLE_ZWZW;
            op.src1.vstride = V9X_HSW_EU_VSTRIDE_4;
            op.src1.chan = V9X_HSW_PS20_SWIZZLE_XYXY;
        }
        v9x_hsw_ps20_emit(g, &op);
    }
}

/* ---- ps_3_0 flow control (H5b) ------------------------------------ */

/* One 2.0-style instruction: texkill, a lookup, or arithmetic, written
 * under its mask and predicate. */
/*
 * Whether the registers source k of inst reads (a matrix's src1 and the
 * rows after it) include `reg`'s, and how many distinct pulled constants
 * it reads into *pulled's set (H5e3).
 */
static int v9x_hsw_ps20_reads_reg(const V9X_HSW_PS20_GEN *g,
                                  const V9X_SM_INST *inst, v9x_u8 reg)
{
    v9x_u32 k;
    v9x_u32 n;

    for (k = 0ul; k < inst->sources && k < 4ul; ++k) {
        v9x_u32 rows = k == 1ul ? v9x_hsw_ps20_matrix_rows(inst->op) : 0ul;

        for (n = 0ul; n < (rows != 0ul ? rows : 1ul); ++n) {
            if (inst->src[k].file == V9X_SM_FILE_TEMP &&
                g->temp_reg[(inst->src[k].index + n) & 31u] == reg) {
                return 1;
            }
        }
    }
    return 0;
}

static v9x_u32 v9x_hsw_ps20_pulls(const V9X_HSW_PS20_GEN *g,
                                  const V9X_SM_INST *inst)
{
    v9x_u32 first = V9X_HSW_PS30_NONE;
    v9x_u32 count = 0ul;
    v9x_u32 k;
    v9x_u32 n;

    for (k = 0ul; k < inst->sources && k < 4ul; ++k) {
        v9x_u32 rows = k == 1ul ? v9x_hsw_ps20_matrix_rows(inst->op) : 0ul;

        for (n = 0ul; n < (rows != 0ul ? rows : 1ul); ++n) {
            v9x_u32 c = inst->src[k].index + n;

            if (inst->src[k].file != V9X_SM_FILE_CONST ||
                c >= V9X_HSW_PS30_CONSTANTS ||
                g->const_slot[c] != V9X_HSW_PS30_NO_SLOT || c == first) {
                continue;
            }
            if (first == V9X_HSW_PS30_NONE) {
                first = c;
            }
            ++count;
        }
    }
    return count;
}

/*
 * Whether inst may compute straight into its destination (H5e3) rather
 * than into G_RESULT and then commit: unpredicated, unsaturated, into a
 * temporary or oC0, and reading no register of the destination (a
 * temporary of another number may share it by live range). Each channel
 * reads its sources before it writes its own, so what it writes must not
 * be what a later channel reads.
 */
static int v9x_hsw_ps20_in_place(const V9X_HSW_PS20_GEN *g,
                                 const V9X_SM_INST *inst)
{
    if (g->ps1x || (inst->flags & V9X_SM_INST_PREDICATED) != 0u ||
        (inst->dst.mod & V9X_SM_DST_SAT) != 0u) {
        return 0;
    }
    if (inst->dst.file == V9X_SM_FILE_COLOROUT) {
        return 1;
    }
    return inst->dst.file == V9X_SM_FILE_TEMP &&
           !v9x_hsw_ps20_reads_reg(g, inst, g->temp_reg[inst->dst.index & 31u]);
}

static void v9x_hsw_ps20_one(V9X_HSW_PS20_GEN *g, const V9X_SM_INST *inst,
                             int *kills)
{
    int in_place;

    if (inst->op == V9X_SM_OP_TEXKILL) {
        v9x_hsw_ps20_texkill(g, inst, kills);
        return;
    }
    in_place = v9x_hsw_ps20_in_place(g, inst);
    if (in_place) {
        g->result = v9x_hsw_ps20_destination(g, inst);
    }
    switch (inst->op) {
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXLDL:
    case V9X_SM_OP_TEXLDD:
        v9x_hsw_ps20_texld(g, inst);
        break;
    case V9X_SM_OP_DSX:
    case V9X_SM_OP_DSY:
        v9x_hsw_ps20_derivative(g, inst);
        break;
    default:
        /* No send inside arithmetic, so one pulled constant stays in the
         * answer registers for the whole instruction. */
        g->direct = v9x_hsw_ps20_pulls(g, inst) <= 1ul;
        v9x_hsw_ps20_arithmetic(g, inst);
        g->direct = 0;
        break;
    }
    g->result = V9X_HSW_PS20_G_RESULT;
    if (!in_place) {
        v9x_hsw_ps20_commit(g, inst, V9X_HSW_PS20_G_RESULT);
    }
}

/* The EU's conditional modifier for a D3DSPC comparison (shader9.h). */
static v9x_u8 v9x_hsw_ps20_cond(v9x_u32 compare)
{
    switch (compare) {
    case V9X_SM_CMP_GT: return V9X_HSW_EU_COND_G;
    case V9X_SM_CMP_EQ: return V9X_HSW_EU_COND_Z;
    case V9X_SM_CMP_GE: return V9X_HSW_EU_COND_GE;
    case V9X_SM_CMP_LT: return V9X_HSW_EU_COND_L;
    case V9X_SM_CMP_NE: return V9X_HSW_EU_COND_NZ;
    default:            return V9X_HSW_EU_COND_LE;
    }
}

/* The instruction about to be emitted's place, in instructions. */
static v9x_u32 v9x_hsw_ps20_here(const V9X_HSW_PS20_GEN *g)
{
    return g->used / 4ul;
}

/* A flow instruction (intel_hsw_eu.h), its jumps patched later; under
 * f0.1 (inverted with inv) when pred. Its place. */
static v9x_u32 v9x_hsw_ps20_flow(V9X_HSW_PS20_GEN *g, v9x_u8 opcode,
                                 int pred, int inv)
{
    struct v9x_hsw_eu_inst inst;
    v9x_u32 at = v9x_hsw_ps20_here(g);

    v9x_hsw_ps20_clear(&inst, sizeof(inst));
    inst.opcode = opcode;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.pred_ctrl = pred ? 1u : 0u;
    inst.pred_inv = inv ? 1u : 0u;
    inst.flag_subreg = V9X_HSW_PS20_FLAG_CMP;
    inst.dst = v9x_hsw_ps20_null();
    inst.dst.type = V9X_HSW_EU_TYPE_D;
    inst.src0 = v9x_hsw_ps20_null();
    inst.src0.type = V9X_HSW_EU_TYPE_D;
    inst.src1.file = V9X_HSW_EU_FILE_IMM;
    inst.src1.type = V9X_HSW_EU_TYPE_W;
    inst.src1.imm = v9x_intel_hsw_eu_jumps(1, 1);
    v9x_hsw_ps20_forget(g);    /* a join or a jump */
    v9x_hsw_ps20_emit(g, &inst);
    return at;
}

/* The flow instruction at `at` jumps jip and uip instructions. */
static void v9x_hsw_ps20_patch(V9X_HSW_PS20_GEN *g, v9x_u32 at,
                               v9x_s32 jip, v9x_s32 uip)
{
    if (g->failed || 4ul * at + 3ul >= g->used) {
        g->failed = 1;
        return;
    }
    g->out[4ul * at + 3ul] = v9x_intel_hsw_eu_jumps(jip, uip);
}

/* A scalar op on dword `level` of reg, a loop count (G_LOOP) or an aL
 * (G_AL) (exec size 1, NoMask): both are uniform and must move whatever
 * the channel enables. */
static void v9x_hsw_ps20_count(V9X_HSW_PS20_GEN *g, v9x_u8 opcode,
                               v9x_u8 reg, v9x_u32 level, V9X_HSW_PS20_OP a,
                               V9X_HSW_PS20_OP b)
{
    struct v9x_hsw_eu_inst inst;

    v9x_hsw_ps20_inst(&inst, opcode, reg);
    inst.exec_size = V9X_HSW_EU_EXEC_1;
    inst.mask_disable = 1u;
    inst.dst.subnr = (v9x_u8)(4ul * level);
    inst.src0 = a;
    inst.src1 = b;
    v9x_hsw_ps20_emit(g, &inst);
}

/* Block `b` ends at `at` (an ELSE, ENDIF or WHILE): each break whose
 * innermost block it is has its JIP; at a loop's WHILE, each break of
 * that loop is written, JIP and UIP (the WHILE). */
static void v9x_hsw_ps20_breaks_to(V9X_HSW_PS20_GEN *g, v9x_u32 b,
                                   v9x_u32 at, int loop_end)
{
    v9x_u32 n;

    for (n = 0ul; n < g->breaks; ++n) {
        V9X_HSW_PS30_BREAK *k = &g->brk[n];

        if (!k->jip_done && k->jip_block == b) {
            k->jip = (v9x_s32)at - (v9x_s32)k->at;
            k->jip_done = 1ul;
        }
        if (loop_end && k->loop_block == b) {
            v9x_hsw_ps20_patch(g, k->at, k->jip,
                               (v9x_s32)at - (v9x_s32)k->at);
            k->loop_block = V9X_HSW_PS30_NONE;
        }
    }
}

/* The innermost open block of the given kind (DIF or LOOP for
 * `dynamic`), from the top; NONE when there is none. */
static v9x_u32 v9x_hsw_ps20_innermost(const V9X_HSW_PS20_GEN *g,
                                      int loops_only)
{
    v9x_u32 b = g->blocks;

    while (b > 0ul) {
        --b;
        if (g->block[b].kind == V9X_HSW_PS30_LOOP ||
            (!loops_only && g->block[b].kind == V9X_HSW_PS30_DIF)) {
            return b;
        }
    }
    return V9X_HSW_PS30_NONE;
}

static int v9x_hsw_ps20_push(V9X_HSW_PS20_GEN *g, v9x_u32 kind)
{
    if (g->blocks >= V9X_HSW_PS30_BLOCKS) {
        g->refused = 1;
        return 0;
    }
    g->block[g->blocks].kind = kind;
    g->block[g->blocks].at_if = V9X_HSW_PS30_NONE;
    g->block[g->blocks].at_else = V9X_HSW_PS30_NONE;
    g->block[g->blocks].level = 0ul;
    g->block[g->blocks].al = 0ul;
    g->block[g->blocks].step = 0l;
    ++g->blocks;
    return 1;
}

/* A label's index in the program, or count. */
static v9x_u32 v9x_hsw_ps20_label(const V9X_SM_PROGRAM *program, v9x_u32 n)
{
    v9x_u32 i;

    for (i = 0ul; i < program->count; ++i) {
        if (program->inst[i].op == V9X_SM_OP_LABEL &&
            program->inst[i].src[0].index == n) {
            return i;
        }
    }
    return program->count;
}

/* A dynamic IF on f0.1 (inverted with inv), its block opened. */
static void v9x_hsw_ps20_dif(V9X_HSW_PS20_GEN *g, int inv)
{
    if (!v9x_hsw_ps20_push(g, V9X_HSW_PS30_DIF)) {
        return;
    }
    g->block[g->blocks - 1ul].at_if =
        v9x_hsw_ps20_flow(g, V9X_HSW_EU_OP_IF, 1, inv);
}

/* The dynamic IF's ELSE: the IF's JIP to just past it. */
static void v9x_hsw_ps20_dif_else(V9X_HSW_PS20_GEN *g)
{
    V9X_HSW_PS30_BLOCK *b = &g->block[g->blocks - 1ul];
    v9x_u32 at = v9x_hsw_ps20_flow(g, V9X_HSW_EU_OP_ELSE, 0, 0);

    b->at_else = at;
    v9x_hsw_ps20_patch(g, b->at_if,
                       (v9x_s32)at - (v9x_s32)b->at_if + 1, 0);
    v9x_hsw_ps20_breaks_to(g, g->blocks - 1ul, at, 0);
}

/* The dynamic IF's ENDIF: every jump to it set, the block closed. */
static void v9x_hsw_ps20_dif_end(V9X_HSW_PS20_GEN *g)
{
    V9X_HSW_PS30_BLOCK *b = &g->block[g->blocks - 1ul];
    v9x_u32 at = v9x_hsw_ps20_flow(g, V9X_HSW_EU_OP_ENDIF, 0, 0);
    v9x_s32 to_end = (v9x_s32)at - (v9x_s32)b->at_if;

    v9x_hsw_ps20_patch(g, at, 1, 1);
    if (b->at_else == V9X_HSW_PS30_NONE) {
        v9x_hsw_ps20_patch(g, b->at_if, to_end, to_end);
    } else {
        v9x_hsw_ps20_patch(g, b->at_if,
                           (v9x_s32)b->at_else - (v9x_s32)b->at_if + 1,
                           to_end);
        v9x_hsw_ps20_patch(g, b->at_else,
                           (v9x_s32)at - (v9x_s32)b->at_else,
                           (v9x_s32)at - (v9x_s32)b->at_else);
    }
    v9x_hsw_ps20_breaks_to(g, g->blocks - 1ul, at, 0);
    --g->blocks;
}

static void v9x_hsw_ps20_body(V9X_HSW_PS20_GEN *g, v9x_u32 first, int sub,
                              int *kills);

/* Inline label n's body (call, or a callnz whose condition holds). */
static void v9x_hsw_ps20_call(V9X_HSW_PS20_GEN *g, v9x_u32 n, int *kills)
{
    v9x_u32 at = v9x_hsw_ps20_label(g->program, n);

    if (at >= g->program->count || g->calls >= V9X_HSW_PS30_CALLS) {
        g->refused = 1;
        return;
    }
    ++g->calls;
    v9x_hsw_ps20_body(g, at + 1ul, 1, kills);
    --g->calls;
}

/*
 * The body from instruction `first` to its end: the main program's first
 * ret or label, or a subroutine's ret (sub), each at the nesting it
 * started at. The interpreter's flow rules (v9x_sm_ref_flow):
 *
 *   - if b# and callnz b# are decided here, from the i# and b# the kernel
 *     is built for; the branch not taken is not emitted. A rep or loop
 *     of no turns (count clamped to 0-255) is not either.
 *   - ifc, if p0, callnz p0: f0.1 from the compare (src0.x against
 *     src1.x) or p0's component, then IF on it; ELSE and ENDIF patch the
 *     jumps (intel_hsw_eu.h).
 *   - rep and loop: the count into this nesting level's dword of G_LOOP,
 *     then the body; at the end the count less 1 and a WHILE on it being
 *     above 0. aL is not read (H5d).
 *   - break, breakc, breakp: BREAK, on f0.1 for the conditional ones; its
 *     JIP the end of the innermost IF or loop holding it, its UIP the
 *     loop's WHILE, both set when those are emitted.
 *   - setp: each written component of p0 1.0 where the compare holds.
 *   - call: the label's body inlined (at most four deep).
 */
static void v9x_hsw_ps20_body(V9X_HSW_PS20_GEN *g, v9x_u32 first, int sub,
                              int *kills)
{
    const V9X_SM_PROGRAM *program = g->program;
    v9x_u32 base = g->blocks;
    v9x_u32 skip = 0ul;
    v9x_u32 i;

    for (i = first; i < program->count && !g->failed && !g->refused; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        switch (inst->op) {
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_DEFI:
        case V9X_SM_OP_DEFB:
        case V9X_SM_OP_COMMENT:
        case V9X_SM_OP_END:
            continue;
        default:
            break;
        }

        /* Inside a branch not taken: only the nesting is followed. */
        if (skip > 0ul) {
            switch (inst->op) {
            case V9X_SM_OP_IF:
            case V9X_SM_OP_IFC:
            case V9X_SM_OP_REP:
            case V9X_SM_OP_LOOP:
                ++skip;
                break;
            case V9X_SM_OP_ELSE:
                if (skip == 1ul) {
                    skip = 0ul;     /* the static if's else, taken */
                }
                break;
            case V9X_SM_OP_ENDIF:
            case V9X_SM_OP_ENDREP:
            case V9X_SM_OP_ENDLOOP:
                if (--skip == 0ul) {
                    --g->blocks;    /* the static if or empty loop */
                }
                break;
            default:
                break;
            }
            continue;
        }

        switch (inst->op) {
        case V9X_SM_OP_LABEL:
            if (!sub && g->blocks == base) {
                return;     /* the main program ends at the first label */
            }
            g->refused = 1;
            return;

        case V9X_SM_OP_RET:
            if (g->blocks != base) {
                g->refused = 1;     /* a ret inside a block */
            }
            return;

        case V9X_SM_OP_IF:
            if (inst->src[0].file == V9X_SM_FILE_CONSTBOOL) {
                if (!v9x_hsw_ps20_push(g, V9X_HSW_PS30_SIF)) {
                    return;
                }
                if ((g->bools & (1ul << inst->src[0].index)) == 0ul) {
                    skip = 1ul;
                }
                continue;
            }
            v9x_hsw_ps20_dif(g, v9x_hsw_ps20_p0(g, &inst->src[0], 0ul));
            continue;

        case V9X_SM_OP_IFC:
            v9x_hsw_ps20_cmp(g, v9x_hsw_ps20_cond(inst->control),
                             V9X_HSW_PS20_FLAG_CMP,
                             v9x_hsw_ps20_source(g, &inst->src[0], 0ul, 0ul),
                             v9x_hsw_ps20_source(g, &inst->src[1], 0ul, 1ul));
            v9x_hsw_ps20_dif(g, 0);
            continue;

        case V9X_SM_OP_ELSE:
            if (g->blocks == base) {
                g->refused = 1;
                return;
            }
            if (g->block[g->blocks - 1ul].kind == V9X_HSW_PS30_SIF) {
                skip = 1ul;     /* the static if's then was taken */
                continue;
            }
            v9x_hsw_ps20_dif_else(g);
            continue;

        case V9X_SM_OP_ENDIF:
            if (g->blocks == base) {
                g->refused = 1;
                return;
            }
            if (g->block[g->blocks - 1ul].kind == V9X_HSW_PS30_SIF) {
                --g->blocks;
                continue;
            }
            v9x_hsw_ps20_dif_end(g);
            continue;

        case V9X_SM_OP_REP:
        case V9X_SM_OP_LOOP:
        {
            const V9X_SM_REG *counter = inst->op == V9X_SM_OP_REP
                                            ? &inst->src[0] : &inst->src[1];
            v9x_s32 count = g->ints[counter->index & 15u][0];

            count = count < 0l ? 0l : (count > V9X_HSW_PS30_COUNT_MAX
                                           ? V9X_HSW_PS30_COUNT_MAX : count);
            if (count == 0l) {
                if (v9x_hsw_ps20_push(g, V9X_HSW_PS30_EMPTY)) {
                    skip = 1ul;
                }
                continue;
            }
            if (g->loops >= V9X_HSW_PS30_LOOPS ||
                !v9x_hsw_ps20_push(g, V9X_HSW_PS30_LOOP)) {
                g->refused = 1;
                return;
            }
            g->block[g->blocks - 1ul].level = g->loops++;
            v9x_hsw_ps20_count(g, V9X_HSW_EU_OP_MOV, V9X_HSW_PS20_G_LOOP,
                               g->block[g->blocks - 1ul].level,
                               v9x_hsw_ps20_imm((float)count),
                               v9x_hsw_ps20_null());
            /* loop's aL (H5d): i#.y now, i#.z added at each end. */
            if (inst->op == V9X_SM_OP_LOOP) {
                const v9x_s32 *i = g->ints[counter->index & 15u];

                g->block[g->blocks - 1ul].al = 1ul;
                g->block[g->blocks - 1ul].step = i[2];
                v9x_hsw_ps20_count(g, V9X_HSW_EU_OP_MOV, V9X_HSW_PS20_G_AL,
                                   g->block[g->blocks - 1ul].level,
                                   v9x_hsw_ps20_imm((float)i[1]),
                                   v9x_hsw_ps20_null());
            }
            g->block[g->blocks - 1ul].at_if = v9x_hsw_ps20_here(g);
            v9x_hsw_ps20_forget(g);    /* the top is a join */
            continue;
        }

        case V9X_SM_OP_ENDREP:
        case V9X_SM_OP_ENDLOOP:
        {
            V9X_HSW_PS30_BLOCK *b;
            v9x_u32 at;

            if (g->blocks == base ||
                g->block[g->blocks - 1ul].kind != V9X_HSW_PS30_LOOP) {
                g->refused = 1;
                return;
            }
            b = &g->block[g->blocks - 1ul];
            if (b->al != 0ul) {
                v9x_hsw_ps20_count(g, V9X_HSW_EU_OP_ADD, V9X_HSW_PS20_G_AL,
                                   b->level,
                                   v9x_hsw_ps20_scalar(V9X_HSW_PS20_G_AL,
                                                       b->level),
                                   v9x_hsw_ps20_imm((float)b->step));
            }
            v9x_hsw_ps20_count(g, V9X_HSW_EU_OP_ADD, V9X_HSW_PS20_G_LOOP,
                               b->level,
                               v9x_hsw_ps20_scalar(V9X_HSW_PS20_G_LOOP,
                                                   b->level),
                               v9x_hsw_ps20_imm(-1.0f));
            v9x_hsw_ps20_cmp(g, V9X_HSW_EU_COND_G, V9X_HSW_PS20_FLAG_CMP,
                             v9x_hsw_ps20_scalar(V9X_HSW_PS20_G_LOOP,
                                                 b->level),
                             v9x_hsw_ps20_imm(0.0f));
            at = v9x_hsw_ps20_flow(g, V9X_HSW_EU_OP_WHILE, 1, 0);
            v9x_hsw_ps20_patch(g, at, (v9x_s32)b->at_if - (v9x_s32)at,
                               (v9x_s32)b->at_if - (v9x_s32)at);
            v9x_hsw_ps20_breaks_to(g, g->blocks - 1ul, at, 1);
            --g->loops;
            --g->blocks;
            continue;
        }

        case V9X_SM_OP_BREAK:
        case V9X_SM_OP_BREAKC:
        case V9X_SM_OP_BREAKP:
        {
            v9x_u32 loop = v9x_hsw_ps20_innermost(g, 1);
            int inv = 0;
            V9X_HSW_PS30_BREAK *k;

            if (loop == V9X_HSW_PS30_NONE || loop < base ||
                g->breaks >= V9X_HSW_PS30_BREAKS) {
                g->refused = 1;
                return;
            }
            if (inst->op == V9X_SM_OP_BREAKC) {
                v9x_hsw_ps20_cmp(g, v9x_hsw_ps20_cond(inst->control),
                                 V9X_HSW_PS20_FLAG_CMP,
                                 v9x_hsw_ps20_source(g, &inst->src[0], 0ul,
                                                     0ul),
                                 v9x_hsw_ps20_source(g, &inst->src[1], 0ul,
                                                     1ul));
            } else if (inst->op == V9X_SM_OP_BREAKP) {
                inv = v9x_hsw_ps20_p0(g, &inst->src[0], 0ul);
            }
            k = &g->brk[g->breaks++];
            k->at = v9x_hsw_ps20_flow(g, V9X_HSW_EU_OP_BREAK,
                                      inst->op != V9X_SM_OP_BREAK, inv);
            k->jip_block = v9x_hsw_ps20_innermost(g, 0);
            k->loop_block = loop;
            k->jip_done = 0ul;
            continue;
        }

        case V9X_SM_OP_SETP:
        {
            v9x_u32 c;

            for (c = 0ul; c < 4ul; ++c) {
                if ((inst->dst.mask & (1u << c)) == 0u) {
                    continue;
                }
                v9x_hsw_ps20_cmp(g, v9x_hsw_ps20_cond(inst->control),
                                 V9X_HSW_PS20_FLAG_CMP,
                                 v9x_hsw_ps20_source(g, &inst->src[0], c,
                                                     0ul),
                                 v9x_hsw_ps20_source(g, &inst->src[1], c,
                                                     1ul));
                v9x_hsw_ps20_pick(g, V9X_HSW_PS20_FLAG_CMP,
                                  (v9x_u8)(V9X_HSW_PS20_G_P + c),
                                  v9x_hsw_ps20_imm(1.0f),
                                  v9x_hsw_ps20_imm(0.0f));
            }
            continue;
        }

        case V9X_SM_OP_CALL:
            v9x_hsw_ps20_call(g, inst->src[0].index, kills);
            continue;

        case V9X_SM_OP_CALLNZ:
            if (inst->src[1].file == V9X_SM_FILE_CONSTBOOL) {
                if ((g->bools & (1ul << inst->src[1].index)) != 0ul) {
                    v9x_hsw_ps20_call(g, inst->src[0].index, kills);
                }
                continue;
            }
            v9x_hsw_ps20_dif(g, v9x_hsw_ps20_p0(g, &inst->src[1], 0ul));
            v9x_hsw_ps20_call(g, inst->src[0].index, kills);
            if (!g->refused && !g->failed) {
                v9x_hsw_ps20_dif_end(g);
            }
            continue;

        default:
            v9x_hsw_ps20_one(g, inst, kills);
            continue;
        }
    }
    if (sub || g->blocks != base || skip != 0ul) {
        g->refused = 1;     /* a subroutine with no ret, or a block open */
    }
}

v9x_u32 v9x_intel_hsw_ps20_samplers(const V9X_SM_PROGRAM *program)
{
    v9x_u32 mask = 0ul;
    v9x_u32 i;

    for (i = 0ul; program != 0 && i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (program->major != 1ul) {
            if ((inst->op == V9X_SM_OP_TEX ||
                 inst->op == V9X_SM_OP_TEXLDL ||
                 inst->op == V9X_SM_OP_TEXLDD) &&
                inst->src[1].index < V9X_HSW_PS20_SAMPLERS) {
                mask |= 1ul << inst->src[1].index;
            }
            continue;
        }
        switch (inst->op) {
        case V9X_SM_OP_TEX:
            break;
        case V9X_SM_OP_TEXBEM:
        case V9X_SM_OP_TEXBEML:
        case V9X_SM_OP_TEXREG2AR:
        case V9X_SM_OP_TEXREG2GB:
        case V9X_SM_OP_TEXREG2RGB:
        case V9X_SM_OP_TEXDP3TEX:
        case V9X_SM_OP_TEXM3X2TEX:
        case V9X_SM_OP_TEXM3X3TEX:
        case V9X_SM_OP_TEXM3X3SPEC:
        case V9X_SM_OP_TEXM3X3VSPEC:
            if (program->minor == 4ul) {
                continue;
            }
            break;
        default:
            continue;
        }
        if (inst->dst.index < 8u) {
            mask |= 1ul << inst->dst.index;
        }
    }
    return mask;
}

/* ---- ps_3_0's register files (H5e) -------------------------------- */

/*
 * Each constant's push slot. Below 3.0, c_k is in slot k. At 3.0 the
 * constants the program reads (a matrix its src1's rows too) take slots
 * 0 on in ascending order, so c32-c223 are read where c0-c31 were; the
 * build and the block agree by both calling this. The count read, which
 * may pass the 32 slots: those past them are pulled (H5e2).
 */
static v9x_u32 v9x_hsw_ps20_const_map(const V9X_SM_PROGRAM *program,
                                      v9x_u8 slot[V9X_HSW_PS30_CONSTANTS])
{
    static v9x_u8 read[V9X_HSW_PS30_CONSTANTS];
    v9x_u32 count = 0ul;
    v9x_u32 i;
    v9x_u32 k;

    for (k = 0ul; k < V9X_HSW_PS30_CONSTANTS; ++k) {
        slot[k] = program->major == 3ul || k >= V9X_HSW_PS20_CONSTANTS
                      ? V9X_HSW_PS30_NO_SLOT : (v9x_u8)k;
        read[k] = 0u;
    }
    if (program->major != 3ul) {
        return V9X_HSW_PS20_CONSTANTS;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        for (k = 0ul; k < inst->sources && k < 4ul; ++k) {
            v9x_u32 rows = k == 1ul ? v9x_hsw_ps20_matrix_rows(inst->op)
                                    : 0ul;
            v9x_u32 n;

            for (n = 0ul; n < (rows != 0ul ? rows : 1ul); ++n) {
                if (inst->src[k].file == V9X_SM_FILE_CONST &&
                    inst->src[k].index + n < V9X_HSW_PS30_CONSTANTS) {
                    read[inst->src[k].index + n] = 1u;
                }
            }
        }
    }
    for (k = 0ul; k < V9X_HSW_PS30_CONSTANTS; ++k) {
        if (read[k] == 0u) {
            continue;
        }
        if (count < V9X_HSW_PS20_CONSTANTS) {
            slot[k] = (v9x_u8)count;
        }
        ++count;
    }
    return count;
}

/* Whether instruction inst reads temporary t (sources, a matrix's rows,
 * texkill's register, and a write that keeps some of t: a partial mask
 * or a predicate). */
static int v9x_hsw_ps20_reads_temp(const V9X_SM_INST *inst, v9x_u32 t)
{
    v9x_u32 k;

    for (k = 0ul; k < inst->sources && k < 4ul; ++k) {
        v9x_u32 rows = k == 1ul ? v9x_hsw_ps20_matrix_rows(inst->op) : 0ul;

        if (inst->src[k].file == V9X_SM_FILE_TEMP &&
            t >= inst->src[k].index &&
            t < inst->src[k].index + (rows != 0ul ? rows : 1ul)) {
            return 1;
        }
    }
    if (inst->op == V9X_SM_OP_TEXKILL) {
        return inst->dst.file == V9X_SM_FILE_TEMP && inst->dst.index == t;
    }
    return (inst->flags & V9X_SM_INST_HAS_DST) != 0u &&
           inst->dst.file == V9X_SM_FILE_TEMP && inst->dst.index == t &&
           (inst->dst.mask != 0xfu ||
            (inst->flags & V9X_SM_INST_PREDICATED) != 0u);
}

/* Whether a program names a temporary that has no block of its own number:
 * a 2.0 one may, under caps that offer 32 (d3d_shader9.c, v9x_sm_limit). One
 * that is only read is 0, and has a block by live range too. */
static int v9x_hsw_ps20_past_blocks(const V9X_SM_PROGRAM *program)
{
    v9x_u32 i;
    v9x_u32 k;

    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if ((inst->flags & V9X_SM_INST_HAS_DST) != 0u &&
            inst->dst.file == V9X_SM_FILE_TEMP &&
            inst->dst.index >= V9X_HSW_PS20_TEMPS) {
            return 1;
        }
        for (k = 0ul; k < inst->sources && k < 4ul; ++k) {
            if (inst->src[k].file == V9X_SM_FILE_TEMP &&
                inst->src[k].index >= V9X_HSW_PS20_TEMPS) {
                return 1;
            }
        }
    }
    return 0;
}

/* Whether inst writes temporary t. */
static int v9x_hsw_ps20_writes_temp(const V9X_SM_INST *inst, v9x_u32 t)
{
    return inst->op != V9X_SM_OP_TEXKILL &&
           (inst->flags & V9X_SM_INST_HAS_DST) != 0u &&
           inst->dst.file == V9X_SM_FILE_TEMP && inst->dst.index == t;
}

/*
 * ps_3_0's r0-r31 into the twelve blocks of g42-g89 (temp_reg), by live
 * range over the program's instructions, linear scan, a block free again
 * after its last reference. A range:
 *
 *   - starts at its first reference when that is a write of all four
 *     components, unpredicated, outside every if and loop, in the main
 *     program; otherwise at 0, and the register is cleared there
 *     (temp_zero): the interpreter's registers start at 0, and a write
 *     that may not run (a branch, a loop of no turns, a predicate)
 *     leaves what was there.
 *   - in a subroutine (past the first label), inlined at each call, is
 *     the whole program.
 *
 * No range starts inside a loop (the first rule), so one live into a
 * loop has started before it: every other range live in the loop's body
 * overlaps it, and the next turn finds its block untouched. A range need
 * not be stretched to the loop's end.
 *
 * 0 when more are live at once than there are blocks (refused, H5e).
 */
static int v9x_hsw_ps20_allocate(V9X_HSW_PS20_GEN *g)
{
    static v9x_u32 start[V9X_HSW_PS30_TEMPS];
    static v9x_u32 end[V9X_HSW_PS30_TEMPS];
    v9x_u32 block_end[V9X_HSW_PS30_TEMP_BLOCKS];
    const V9X_SM_PROGRAM *program = g->program;
    v9x_u32 count = program->count;
    v9x_u32 depth = 0ul;
    v9x_u32 sub = count;
    v9x_u32 done = 0ul;
    v9x_u32 i;
    v9x_u32 t;

    for (t = 0ul; t < V9X_HSW_PS30_TEMPS; ++t) {
        start[t] = V9X_HSW_PS30_NONE;
        end[t] = 0ul;
        g->temp_reg[t] = 0u;
    }
    g->temp_zero = 0ul;
    for (i = 0ul; i < count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        switch (inst->op) {
        case V9X_SM_OP_LABEL:
            if (sub == count) {
                sub = i;
            }
            break;
        case V9X_SM_OP_REP:
        case V9X_SM_OP_LOOP:
        case V9X_SM_OP_IF:
        case V9X_SM_OP_IFC:
            ++depth;
            break;
        case V9X_SM_OP_ENDREP:
        case V9X_SM_OP_ENDLOOP:
        case V9X_SM_OP_ENDIF:
            depth = depth > 0ul ? depth - 1ul : 0ul;
            break;
        default:
            break;
        }
        for (t = 0ul; t < V9X_HSW_PS30_TEMPS; ++t) {
            int reads = v9x_hsw_ps20_reads_temp(inst, t);
            int writes = v9x_hsw_ps20_writes_temp(inst, t);

            if (!reads && !writes) {
                continue;
            }
            if (start[t] == V9X_HSW_PS30_NONE) {
                if (!reads && writes && depth == 0ul && i < sub) {
                    start[t] = i;
                } else {
                    start[t] = 0ul;
                    g->temp_zero |= 1ul << t;
                }
            }
            end[t] = i;
            if (i >= sub) {
                start[t] = 0ul;
                end[t] = count;
                g->temp_zero |= 1ul << t;
            }
        }
    }
    /* Linear scan: the unplaced range starting first takes a block whose
     * range has ended before it starts. */
    for (i = 0ul; i < V9X_HSW_PS30_TEMP_BLOCKS; ++i) {
        block_end[i] = V9X_HSW_PS30_NONE;
    }
    for (;;) {
        v9x_u32 next = V9X_HSW_PS30_TEMPS;
        v9x_u32 b;

        for (t = 0ul; t < V9X_HSW_PS30_TEMPS; ++t) {
            if (start[t] != V9X_HSW_PS30_NONE &&
                (done & (1ul << t)) == 0ul &&
                (next == V9X_HSW_PS30_TEMPS || start[t] < start[next])) {
                next = t;
            }
        }
        if (next == V9X_HSW_PS30_TEMPS) {
            return 1;
        }
        for (b = 0ul; b < V9X_HSW_PS30_TEMP_BLOCKS; ++b) {
            if (block_end[b] == V9X_HSW_PS30_NONE ||
                block_end[b] < start[next]) {
                break;
            }
        }
        if (b == V9X_HSW_PS30_TEMP_BLOCKS) {
            return 0;
        }
        block_end[b] = end[next];
        g->temp_reg[next] = (v9x_u8)(V9X_HSW_PS20_G_R + 4ul * b);
        done |= 1ul << next;
    }
}

void v9x_intel_hsw_ps20_pulled(const V9X_SM_PROGRAM *program,
                               const float (*app)[4],
                               v9x_u32 out[V9X_HSW_PS20_PULL_DWORDS])
{
    v9x_u32 k;
    v9x_u32 c;
    v9x_u32 i;

    for (k = 0ul; k < V9X_HSW_PS30_CONSTANTS; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            out[4ul * k + c] = v9x_hsw_ps20_bits(app[k][c]);
        }
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op != V9X_SM_OP_DEF ||
            inst->dst.index >= V9X_HSW_PS30_CONSTANTS) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            out[4ul * inst->dst.index + c] = inst->imm[c];
        }
    }
}

void v9x_intel_hsw_ps20_constants(const V9X_SM_PROGRAM *program,
                                  const float (*app)[4],
                                  const V9X_SM_STAGES *stages,
                                  v9x_u32 out[V9X_HSW_PS20_CONST_DWORDS])
{
    static v9x_u8 slot[V9X_HSW_PS30_CONSTANTS];
    v9x_u32 k;
    v9x_u32 c;
    v9x_u32 i;

    /* Each constant in its slot (v9x_hsw_ps20_const_map: c_k in k below
     * 3.0, those read packed at 3.0); a slot nothing takes is 0. */
    (void)v9x_hsw_ps20_const_map(program, slot);
    for (k = 0ul; k < 4ul * V9X_HSW_PS20_CONSTANTS; ++k) {
        out[k] = 0ul;
    }
    for (k = 0ul; k < V9X_HSW_PS30_CONSTANTS; ++k) {
        if (slot[k] == V9X_HSW_PS30_NO_SLOT) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            out[4ul * slot[k] + c] = v9x_hsw_ps20_bits(app[k][c]);
        }
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op != V9X_SM_OP_DEF ||
            inst->dst.index >= V9X_HSW_PS30_CONSTANTS ||
            slot[inst->dst.index] == V9X_HSW_PS30_NO_SLOT) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            out[4ul * slot[inst->dst.index] + c] = inst->imm[c];
        }
    }
    if (program->major != 1ul) {
        return;
    }

    /* 1.x: c0-c7 held to [-1, 1] where they are read, which for registers
     * nothing writes is here (the interpreter's fetch); then the
     * lowering's own: stage N's bump matrix at C8 + N, its luminance
     * scale and offset at C16 + N. */
    for (k = 0ul; k < 8ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            float x = v9x_hsw_ps20_value(out[4ul * k + c]);

            x = !(x > -1.0f) ? -1.0f : (x > 1.0f ? 1.0f : x);
            out[4ul * k + c] = v9x_hsw_ps20_bits(x);
        }
    }
    for (k = 0ul; k < 8ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            out[4ul * (V9X_HSW_PS20_C1X_BUMP + k) + c] =
                v9x_hsw_ps20_bits(stages != 0 ? stages->bump[k][c] : 0.0f);
            out[4ul * (V9X_HSW_PS20_C1X_LUMINANCE + k) + c] =
                v9x_hsw_ps20_bits(stages != 0 && c < 2ul
                                      ? stages->luminance[k][c] : 0.0f);
        }
    }
}

v9x_status v9x_intel_hsw_ps20_build(v9x_u32 *out, v9x_u32 capacity,
                                    const V9X_SM_PROGRAM *program,
                                    const struct v9x_hsw_ps20_desc *desc,
                                    v9x_u32 *used,
                                    struct v9x_hsw_ps20_info *info)
{
    /* Static, not on the stack: with H5b's block, break and i# tables it
     * is over 2 KB, past the HAL's stack-frame limit; HAL callbacks run
     * one at a time under the Win16 lock. Cleared below. */
    static V9X_HSW_PS20_GEN g;
    v9x_u32 touched = 0ul;
    int ranges;
    int kills = 0;
    int depth = 0;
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
    v9x_hsw_ps20_forget(&g);
    g.result = V9X_HSW_PS20_G_RESULT;
    if (!v9x_hsw_ps20_supported(&g)) {
        return V9X_STATUS_UNSUPPORTED;
    }

    /* H5e: the constants' push slots, and the temporaries' registers (by
     * live range at 3.0, and at 2.0 under more than there are blocks).
     * Constants read past the slots are pulled
     * (H5e2); more temporaries live at once than blocks is refused. */
    (void)v9x_hsw_ps20_const_map(program, g.const_slot);
    ranges = g.ps30 || v9x_hsw_ps20_past_blocks(program);
    if (ranges) {
        if (!v9x_hsw_ps20_allocate(&g)) {
            return V9X_STATUS_UNSUPPORTED;
        }
    } else {
        for (i = 0ul; i < V9X_HSW_PS20_TEMPS; ++i) {
            g.temp_reg[i] = (v9x_u8)(V9X_HSW_PS20_G_R + 4ul * i);
        }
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
            /* A matrix reads src1 and the registers after it. */
            v9x_u32 rows = k == 1ul ? v9x_hsw_ps20_matrix_rows(inst->op)
                                    : 0ul;
            v9x_u32 n;

            for (n = 0ul; n < (rows != 0ul ? rows : 1ul); ++n) {
                if (inst->src[k].file == V9X_SM_FILE_TEMP &&
                    inst->src[k].index + n < V9X_HSW_PS20_TEMPS) {
                    touched |= 1ul << (inst->src[k].index + n);
                }
            }
        }
        if ((inst->dst.file == V9X_SM_FILE_DEPTHOUT &&
             (inst->flags & V9X_SM_INST_HAS_DST) != 0u) ||
            (g.ps1x && (inst->op == V9X_SM_OP_TEXDEPTH ||
                        inst->op == V9X_SM_OP_TEXM3X2DEPTH))) {
            depth = 1;
        }
    }
    /* 1.x: r0-r5 all (r0 is the result), and at 1.2 and 1.3 the texture
     * registers, which an arithmetic instruction may read before any
     * texture instruction writes them. */
    if (g.ps1x) {
        touched = (1ul << V9X_HSW_PS20_1X_TEMPS) - 1ul;
        if (!g.ps14) {
            touched |= ((1ul << V9X_HSW_PS20_1X_STAGES) - 1ul) << 6;
        }
    }
    /* By live range: the temporaries whose range starts at 0
     * (v9x_hsw_ps20_allocate) in place of those named. */
    if (ranges) {
        touched = g.temp_zero;
    }
    for (i = 0ul; i < V9X_HSW_PS30_TEMPS; ++i) {
        if ((touched & (1ul << i)) == 0ul) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            v9x_hsw_ps20_mov(&g, (v9x_u8)(g.temp_reg[i] + c),
                             v9x_hsw_ps20_imm(0.0f), 0u);
        }
    }
    for (c = 0ul; c < 4ul; ++c) {
        v9x_hsw_ps20_mov(&g, (v9x_u8)(V9X_HSW_PS20_G_OUT + c),
                         v9x_hsw_ps20_imm(0.0f), 0u);
    }
    if (depth) {
        v9x_hsw_ps20_mov(&g, V9X_HSW_PS20_G_DEPTH, v9x_hsw_ps20_imm(0.0f),
                         0u);
    }

    /* A program that kills starts its smallest coordinate at 0, which
     * keeps the pixel: a texkill inside a branch some channels skip must
     * not leave theirs unset (H5b). Every texkill then takes the minimum. */
    for (i = 0ul; i < program->count; ++i) {
        if (program->inst[i].op == V9X_SM_OP_TEXKILL) {
            v9x_hsw_ps20_mov(&g, V9X_HSW_PS20_G_KILL, v9x_hsw_ps20_imm(0.0f),
                             0u);
            kills = 1;
            break;
        }
    }

    /* 2.0 and 3.0: the body walked with its flow control (H5b). p0 starts
     * at 0, and the i# and b# are the application's under defi and defb. */
    if (!g.ps1x) {
        v9x_u32 k;

        for (i = 0ul; i < 16ul; ++i) {
            for (k = 0ul; k < 4ul; ++k) {
                g.ints[i][k] = desc->ints[i][k];
            }
        }
        g.bools = desc->bools & 0xfffful;
        for (i = 0ul; i < program->count; ++i) {
            const V9X_SM_INST *inst = &program->inst[i];

            if (inst->op == V9X_SM_OP_DEFI && inst->dst.index < 16u) {
                for (k = 0ul; k < 4ul; ++k) {
                    g.ints[inst->dst.index][k] = (v9x_s32)inst->imm[k];
                }
            } else if (inst->op == V9X_SM_OP_DEFB && inst->dst.index < 16u) {
                if (inst->imm[0] != 0ul) {
                    g.bools |= 1ul << inst->dst.index;
                } else {
                    g.bools &= ~(1ul << inst->dst.index);
                }
            }
        }
        for (k = 0ul; g.ps30 && k < 4ul; ++k) {
            v9x_hsw_ps20_mov(&g, (v9x_u8)(V9X_HSW_PS20_G_P + k),
                             v9x_hsw_ps20_imm(0.0f), 0u);
        }
        v9x_hsw_ps20_position_face(&g);
        v9x_hsw_ps20_body(&g, 0ul, 0, &kills);
        if (g.refused) {
            *used = 0ul;
            return V9X_STATUS_UNSUPPORTED;
        }
    }

    for (i = 0ul; g.ps1x && i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        switch (inst->op) {
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_COMMENT:
        case V9X_SM_OP_END:
            continue;
        default:
            break;
        }
        if (g.ps1x) {
            const V9X_SM_INST *next = i + 1ul < program->count
                                          ? &program->inst[i + 1ul] : 0;

            /* phase page: the temporaries' alpha does not persist across
             * the marker; 0, as the interpreter leaves it. */
            if (inst->op == V9X_SM_OP_PHASE) {
                for (c = 0ul; c < V9X_HSW_PS20_1X_TEMPS; ++c) {
                    v9x_hsw_ps20_mov(&g,
                                     (v9x_u8)(V9X_HSW_PS20_G_R + 4ul * c + 3ul),
                                     v9x_hsw_ps20_imm(0.0f), 0u);
                }
                continue;
            }
            if (!g.ps14 && v9x_hsw_ps20_is_texture1x(inst->op)) {
                v9x_hsw_ps20_texture1x(&g, inst, &kills, &depth);
                continue;
            }
            if (g.ps14 && (inst->op == V9X_SM_OP_TEX ||
                           inst->op == V9X_SM_OP_TEXCOORD ||
                           inst->op == V9X_SM_OP_TEXDEPTH)) {
                v9x_hsw_ps20_texture14(&g, inst, &depth);
                if (inst->op != V9X_SM_OP_TEXDEPTH) {
                    v9x_hsw_ps20_commit(&g, inst, V9X_HSW_PS20_G_RESULT);
                }
                continue;
            }
            if (inst->op == V9X_SM_OP_TEXKILL) {
                v9x_hsw_ps20_texkill(&g, inst, &kills);
                continue;
            }
            /* A co-issued pair reads its sources before either writes:
             * the first's result waits in r11's registers. */
            v9x_hsw_ps20_arithmetic(&g, inst);
            v9x_hsw_ps20_finish1x(&g, inst, V9X_HSW_PS20_G_RESULT);
            if (next != 0 && (next->flags & V9X_SM_INST_COISSUE) != 0u) {
                for (c = 0ul; c < 4ul; ++c) {
                    if ((inst->dst.mask & (1u << c)) != 0u) {
                        v9x_hsw_ps20_mov(
                            &g, (v9x_u8)(V9X_HSW_PS20_G_PAIR + c),
                            v9x_hsw_ps20_reg(
                                (v9x_u8)(V9X_HSW_PS20_G_RESULT + c)),
                            0u);
                    }
                }
                v9x_hsw_ps20_arithmetic(&g, next);
                v9x_hsw_ps20_finish1x(&g, next, V9X_HSW_PS20_G_RESULT);
                v9x_hsw_ps20_commit(&g, inst, V9X_HSW_PS20_G_PAIR);
                v9x_hsw_ps20_commit(&g, next, V9X_HSW_PS20_G_RESULT);
                ++i;
                continue;
            }
            v9x_hsw_ps20_commit(&g, inst, V9X_HSW_PS20_G_RESULT);
            continue;
        }
    }
    /* A 1.x shader's result is r0. */
    if (g.ps1x) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_hsw_ps20_mov(&g, (v9x_u8)(V9X_HSW_PS20_G_OUT + c),
                             v9x_hsw_ps20_reg(
                                 (v9x_u8)(V9X_HSW_PS20_G_R + c)),
                             0u);
        }
    }

    /* Fog: oC0 saturated, then (colour - fog) f + fog, f the specular
     * alpha (hsw_ps11.c's rule). Without fog the render target clamps. */
    if (desc->fog) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_u8 o = (v9x_u8)(V9X_HSW_PS20_G_OUT + c);

            v9x_hsw_ps20_mov(&g, o, v9x_hsw_ps20_reg(o), 1u);
        }
        v9x_hsw_ps20_pln(&g, V9X_HSW_PS20_G_FOG, V9X_HSW_PS20_ATTR_FOG, 0ul);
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
    v9x_hsw_ps20_write(&g, kills, depth);
    if (g.failed) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    g.info.depth = depth ? 1ul : 0ul;
    g.info.kill = kills ? 1ul : 0ul;
    *used = g.used;
    *info = g.info;
    return V9X_STATUS_OK;
}
