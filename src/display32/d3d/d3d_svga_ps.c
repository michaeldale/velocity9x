/*
 * PS 1.0 to 1.4 as ps_2_0 tokens; d3d_svga_ps.h says why. The meaning of
 * each instruction is the reference interpreter's (d3d_shader9_ref.c), its
 * choices included.
 *
 * ps_2_0's rules that shape the code below (Microsoft Learn, "ps_2_0
 * Instructions" and "ps_2_0 Registers"): twelve temporaries; one
 * instruction reads at most one colour register, one coordinate register
 * and two constants; only negation among the source modifiers; no result
 * shift; lrp's destination is neither its first nor its third source.
 */
#include "d3d_svga_ps.h"

#define V9X_SPS_PROJECT   0x00010000ul  /* texld divided by w: texldp */
#define V9X_SPS_ARITHMETIC_2_0 64ul
#define V9X_SPS_DCL_2D       0x10000000ul
#define V9X_SPS_DCL_CUBE     0x18000000ul

#define V9X_SPS_X    0x00ul
#define V9X_SPS_Y    0x55ul
#define V9X_SPS_Z    0xaaul
#define V9X_SPS_W    0xfful

/*
 * The temporaries. r0 to r5 are the program's: 1.4's six, or 1.1's r0 and
 * r1 and then its t0 to t3, which its texture instructions write. The rest
 * are scratch.
 */
#define V9X_SPS_HOMES     6ul
#define V9X_SPS_R_TEXTURE 2ul
#define V9X_SPS_R_SOURCE  6ul   /* three operands with a modifier */
#define V9X_SPS_R_COORDS  7ul   /* coordinates being made, the second */
#define V9X_SPS_R_OVER    8ul
#define V9X_SPS_R_WORK    9ul
#define V9X_SPS_R_FIRST   10ul  /* a co-issued pair's first result */
#define V9X_SPS_R_DOTS    11ul  /* a texm3x2's or texm3x3's dot products */

typedef struct v9x_sps_gen {
    v9x_u32 *words;
    v9x_u32 capacity;
    v9x_u32 count;
    v9x_u32 arithmetic;
    const V9X_D3D_SVGA_PS_DESC *desc;
    int ps14;
    v9x_u32 wide;           /* bit N: rN may be outside the range */
    v9x_u32 pads;
    int overflow;
} V9X_SPS_GEN;

v9x_u32 v9x_d3d_svga_ps_register(v9x_u32 file, v9x_u32 reg)
{
    return V9X_SPS_PARAM | ((file & 7ul) << 28) | ((file & 0x18ul) << 8) |
           reg;
}

static v9x_u32 v9x_sps_dst(v9x_u32 file, v9x_u32 reg, v9x_u32 mask)
{
    return v9x_d3d_svga_ps_register(file, reg) | (mask << 16);
}

static v9x_u32 v9x_sps_src(v9x_u32 file, v9x_u32 reg, v9x_u32 swizzle)
{
    return v9x_d3d_svga_ps_register(file, reg) | (swizzle << 16);
}

static v9x_u32 v9x_sps_temp(v9x_u32 reg, v9x_u32 mask)
{
    return v9x_sps_dst(V9X_SM_FILE_TEMP, reg, mask);
}

static v9x_u32 v9x_sps_from(v9x_u32 reg, v9x_u32 swizzle)
{
    return v9x_sps_src(V9X_SM_FILE_TEMP, reg, swizzle);
}

static v9x_u32 v9x_sps_const(v9x_u32 reg, v9x_u32 swizzle)
{
    return v9x_sps_src(V9X_SM_FILE_CONST, reg, swizzle);
}

#define V9X_SPS_HALF v9x_sps_const(V9X_D3D_SVGA_PS_C_NUMBERS, V9X_SPS_X)
#define V9X_SPS_ONE  v9x_sps_const(V9X_D3D_SVGA_PS_C_NUMBERS, V9X_SPS_Y)
#define V9X_SPS_TWO  v9x_sps_const(V9X_D3D_SVGA_PS_C_NUMBERS, V9X_SPS_Z)
#define V9X_SPS_FOUR v9x_sps_const(V9X_D3D_SVGA_PS_C_NUMBERS, V9X_SPS_W)
#define V9X_SPS_ZERO v9x_sps_const(V9X_D3D_SVGA_PS_C_EMPTY, V9X_SPS_X)
#define V9X_SPS_MOST v9x_sps_const(V9X_D3D_SVGA_PS_C_RANGE, V9X_SPS_X)

static void v9x_sps_put(V9X_SPS_GEN *gen, v9x_u32 word)
{
    if (gen->count >= gen->capacity) {
        gen->overflow = 1;
        return;
    }
    gen->words[gen->count] = word;
    ++gen->count;
}

/* An instruction of `sources` sources; unused ones are passed 0. */
static void v9x_sps_op(V9X_SPS_GEN *gen, v9x_u32 op, v9x_u32 sources,
                       v9x_u32 dst, v9x_u32 a, v9x_u32 b, v9x_u32 c)
{
    v9x_sps_put(gen, op | ((sources + 1ul) << 24));
    v9x_sps_put(gen, dst);
    if (sources > 0ul) {
        v9x_sps_put(gen, a);
    }
    if (sources > 1ul) {
        v9x_sps_put(gen, b);
    }
    if (sources > 2ul) {
        v9x_sps_put(gen, c);
    }
    if ((op & 0xfffful) != V9X_SM_OP_TEX && op != V9X_SM_OP_TEXKILL) {
        ++gen->arithmetic;
    }
}

static void v9x_sps_mov(V9X_SPS_GEN *gen, v9x_u32 dst, v9x_u32 src)
{
    v9x_sps_op(gen, V9X_SM_OP_MOV, 1ul, dst, src, 0ul, 0ul);
}

static void v9x_sps_mul(V9X_SPS_GEN *gen, v9x_u32 dst, v9x_u32 a, v9x_u32 b)
{
    v9x_sps_op(gen, V9X_SM_OP_MUL, 2ul, dst, a, b, 0ul);
}

static void v9x_sps_declare(V9X_SPS_GEN *gen, v9x_u32 what, v9x_u32 file,
                            v9x_u32 reg)
{
    v9x_sps_put(gen, V9X_SM_OP_DCL | (2ul << 24));
    v9x_sps_put(gen, V9X_SPS_PARAM | what);
    v9x_sps_put(gen, v9x_sps_dst(file, reg, 0xful));
}

/* The temporary that stands for a 1.x r or, before 1.4, t register. */
static v9x_u32 v9x_sps_home(const V9X_SM_REG *reg)
{
    return reg->file == V9X_SM_FILE_TEXTURE ? V9X_SPS_R_TEXTURE + reg->index
                                            : (v9x_u32)reg->index;
}

/* A 1.x register read where this translation keeps it. */
static v9x_u32 v9x_sps_read(const V9X_SPS_GEN *gen, const V9X_SM_REG *reg,
                            v9x_u32 swizzle)
{
    if (reg->file == V9X_SM_FILE_TEMP ||
        (reg->file == V9X_SM_FILE_TEXTURE && !gen->ps14)) {
        return v9x_sps_from(v9x_sps_home(reg), swizzle);
    }
    return v9x_sps_src(reg->file, reg->index, swizzle);
}

/*
 * Source `index` of an instruction as one parameter token: the register
 * itself where 2.0 can read it so, else a scratch register that the
 * modified value was put in. `alone` puts a colour or constant register in
 * scratch too, for an instruction that already reads as many as it may.
 */
static v9x_u32 v9x_sps_operand(V9X_SPS_GEN *gen, const V9X_SM_REG *src,
                               v9x_u32 index, int alone)
{
    v9x_u32 from = v9x_sps_read(gen, src, src->swizzle);
    v9x_u32 reg = V9X_SPS_R_SOURCE + index;
    v9x_u32 to = v9x_sps_temp(reg, 0xful);

    switch (src->mod) {
    case V9X_SM_SRC_BIAS:
        v9x_sps_op(gen, V9X_SM_OP_SUB, 2ul, to, from, V9X_SPS_HALF, 0ul);
        break;
    case V9X_SM_SRC_BIASNEG:
        v9x_sps_op(gen, V9X_SM_OP_SUB, 2ul, to, V9X_SPS_HALF, from, 0ul);
        break;
    case V9X_SM_SRC_SIGN:
        v9x_sps_op(gen, V9X_SM_OP_MAD, 3ul, to, from, V9X_SPS_TWO,
                   V9X_SPS_ONE | V9X_SPS_NEGATE);
        break;
    case V9X_SM_SRC_SIGNNEG:
        v9x_sps_op(gen, V9X_SM_OP_MAD, 3ul, to, from,
                   V9X_SPS_TWO | V9X_SPS_NEGATE, V9X_SPS_ONE);
        break;
    case V9X_SM_SRC_COMP:
        v9x_sps_op(gen, V9X_SM_OP_SUB, 2ul, to, V9X_SPS_ONE, from, 0ul);
        break;
    case V9X_SM_SRC_X2:
        v9x_sps_mul(gen, to, from, V9X_SPS_TWO);
        break;
    case V9X_SM_SRC_X2NEG:
        v9x_sps_mul(gen, to, from, V9X_SPS_TWO | V9X_SPS_NEGATE);
        break;
    default:
        if (src->mod == V9X_SM_SRC_NEG) {
            from |= V9X_SPS_NEGATE;
        }
        if (!alone || (src->file != V9X_SM_FILE_INPUT &&
                       src->file != V9X_SM_FILE_CONST)) {
            return from;
        }
        v9x_sps_mov(gen, to, from);
        break;
    }
    return v9x_sps_from(reg, V9X_SPS_XYZW);
}

/* Whether source `index` is one colour or constant register too many,
 * after those before it. */
static int v9x_sps_crowded(const V9X_SM_INST *inst, v9x_u32 index)
{
    const V9X_SM_REG *src = &inst->src[index];
    v9x_u32 allowed = src->file == V9X_SM_FILE_INPUT ? 1ul : 2ul;
    v9x_u32 others = 0ul;
    v9x_u32 at;

    for (at = 0ul; at < index; ++at) {
        if (inst->src[at].file == src->file) {
            /* The same register again is read as the first one was. */
            if (inst->src[at].index == src->index) {
                return v9x_sps_crowded(inst, at);
            }
            ++others;
        }
    }
    return others >= allowed;
}

/* Whether the result is already within the range results are held to, every
 * register being so: a choice among registers with no widening modifier.
 * (A product is not: 1.4's range is 8.) */
static int v9x_sps_bounded(const V9X_SPS_GEN *gen, const V9X_SM_INST *inst)
{
    v9x_u32 at;

    if ((inst->dst.shift != 0u && inst->dst.shift < 8u) ||
        (inst->op != V9X_SM_OP_MOV && inst->op != V9X_SM_OP_CND &&
         inst->op != V9X_SM_OP_CMP)) {
        return 0;
    }
    for (at = 0ul; at < inst->sources; ++at) {
        const V9X_SM_REG *src = &inst->src[at];

        if ((src->mod != V9X_SM_SRC_NONE && src->mod != V9X_SM_SRC_NEG) ||
            ((src->file == V9X_SM_FILE_TEMP ||
              src->file == V9X_SM_FILE_TEXTURE) &&
             (gen->wide & (1ul << v9x_sps_home(src))) != 0ul)) {
            return 0;
        }
    }
    return 1;
}

/* A result's shift: the constant it is multiplied by (the token's signed
 * four bits: 1 _x2, 2 _x4, 3 _x8, 15 _d2, 14 _d4, 13 _d8). */
static v9x_u32 v9x_sps_scale(v9x_u32 shift)
{
    switch (shift) {
    case 1ul:
        return V9X_SPS_TWO;
    case 2ul:
        return V9X_SPS_FOUR;
    case 3ul:
        return v9x_sps_const(V9X_D3D_SVGA_PS_C_RANGE, V9X_SPS_W);
    case 13ul:
        return v9x_sps_const(V9X_D3D_SVGA_PS_C_RANGE, V9X_SPS_Y);
    case 14ul:
        return v9x_sps_const(V9X_D3D_SVGA_PS_C_RANGE, V9X_SPS_Z);
    default:
        return V9X_SPS_HALF;
    }
}

/*
 * One arithmetic instruction, its result in temporary `reg` under its
 * write mask. Every source is read by the first instruction to write reg,
 * so reg may be one of them.
 */
static void v9x_sps_arithmetic(V9X_SPS_GEN *gen, const V9X_SM_INST *inst,
                               v9x_u32 reg)
{
    int saturate = (inst->dst.mod & V9X_SM_DST_SAT) != 0u;
    v9x_u32 dst = v9x_sps_temp(reg, inst->dst.mask);
    v9x_u32 same = v9x_sps_from(reg, V9X_SPS_XYZW);
    v9x_u32 work = v9x_sps_temp(V9X_SPS_R_WORK, 0xful);
    v9x_u32 worked = v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_XYZW);
    v9x_u32 first = saturate && inst->dst.shift == 0u
                        ? dst | V9X_SPS_SATURATE : dst;
    v9x_u32 s[3];
    v9x_u32 at;

    s[0] = 0ul;
    s[1] = 0ul;
    s[2] = 0ul;
    for (at = 0ul; at < inst->sources && at < 3ul; ++at) {
        s[at] = v9x_sps_operand(gen, &inst->src[at], at,
                                v9x_sps_crowded(inst, at));
    }

    switch (inst->op) {
    case V9X_SM_OP_ADD:
    case V9X_SM_OP_SUB:
    case V9X_SM_OP_MUL:
    case V9X_SM_OP_DP3:
    case V9X_SM_OP_DP4:
        v9x_sps_op(gen, inst->op, 2ul, first, s[0], s[1], 0ul);
        break;
    case V9X_SM_OP_MAD:
    case V9X_SM_OP_CMP:
        v9x_sps_op(gen, inst->op, 3ul, first, s[0], s[1], s[2]);
        break;
    case V9X_SM_OP_LRP:
        v9x_sps_op(gen, V9X_SM_OP_LRP, 3ul, work, s[0], s[1], s[2]);
        v9x_sps_mov(gen, first, worked);
        break;
    case V9X_SM_OP_CND:
        /* src0 > 0.5 ? src1 : src2, by cmp's "at least 0" the other way
         * round. */
        v9x_sps_op(gen, V9X_SM_OP_SUB, 2ul, work, V9X_SPS_HALF, s[0], 0ul);
        v9x_sps_op(gen, V9X_SM_OP_CMP, 3ul, first, worked, s[2], s[1]);
        break;
    case V9X_SM_OP_BEM:
        /* src0 moved by the matrix times src1's first two channels. */
        v9x_sps_mov(gen, work, s[1]);
        v9x_sps_op(gen, V9X_SM_OP_MAD, 3ul,
                   v9x_sps_temp(V9X_SPS_R_DOTS, 0x3ul),
                   v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_X),
                   v9x_sps_const(V9X_D3D_SVGA_PS_C_BUMP_U + inst->dst.index,
                                 V9X_SPS_XYZW), s[0]);
        v9x_sps_op(gen, V9X_SM_OP_MAD, 3ul, first,
                   v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_Y),
                   v9x_sps_const(V9X_D3D_SVGA_PS_C_BUMP_V + inst->dst.index,
                                 V9X_SPS_XYZW),
                   v9x_sps_from(V9X_SPS_R_DOTS, V9X_SPS_XYZW));
        break;
    default:
        v9x_sps_mov(gen, first, s[0]);
        break;
    }

    if (inst->dst.shift != 0u) {
        v9x_sps_mul(gen, saturate ? dst | V9X_SPS_SATURATE : dst, same,
                    v9x_sps_scale(inst->dst.shift));
    }
    if (!saturate && !v9x_sps_bounded(gen, inst)) {
        v9x_sps_op(gen, V9X_SM_OP_MIN, 2ul, dst, same, V9X_SPS_MOST, 0ul);
        v9x_sps_op(gen, V9X_SM_OP_MAX, 2ul, dst, same,
                   V9X_SPS_MOST | V9X_SPS_NEGATE, 0ul);
    }
}

/* Stage's lookup at `coords` into temporary `reg`. */
static void v9x_sps_lookup(V9X_SPS_GEN *gen, v9x_u32 stage, v9x_u32 reg,
                           v9x_u32 mask, v9x_u32 control, v9x_u32 coords)
{
    v9x_u32 bit = 1ul << stage;

    if ((gen->desc->unbound & bit) != 0ul) {
        v9x_sps_mov(gen, v9x_sps_temp(reg, mask),
                    v9x_sps_const(V9X_D3D_SVGA_PS_C_EMPTY, V9X_SPS_XYZW));
        return;
    }
    v9x_sps_op(gen, V9X_SM_OP_TEX | control, 2ul, v9x_sps_temp(reg, mask),
               coords,
               v9x_sps_src(V9X_SM_FILE_SAMPLER, stage, V9X_SPS_XYZW), 0ul);
    if ((gen->desc->opaque & bit) != 0ul && (mask & 8ul) != 0ul) {
        v9x_sps_mov(gen, v9x_sps_temp(reg, 8ul), V9X_SPS_ONE);
    }
}

/* texkill of a register, of whose channels 1.x asks x, y and z alone; w is
 * given a value that passes. */
static void v9x_sps_kill(V9X_SPS_GEN *gen, v9x_u32 from)
{
    v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_WORK, 0x7ul), from);
    v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_WORK, 0x8ul), V9X_SPS_ONE);
    v9x_sps_op(gen, V9X_SM_OP_TEXKILL, 0ul,
               v9x_sps_temp(V9X_SPS_R_WORK, 0xful), 0ul, 0ul, 0ul);
}

/* Channels `mask` of temporary `reg` over `divisor`, a replicated channel,
 * and 1 where that is 0. */
static void v9x_sps_divide(V9X_SPS_GEN *gen, v9x_u32 reg, v9x_u32 mask,
                           v9x_u32 divisor)
{
    v9x_u32 dst = v9x_sps_temp(reg, mask);
    v9x_u32 same = v9x_sps_from(reg, V9X_SPS_XYZW);

    v9x_sps_op(gen, V9X_SM_OP_RCP, 1ul, v9x_sps_temp(V9X_SPS_R_OVER, 0x1ul),
               divisor, 0ul, 0ul);
    v9x_sps_mul(gen, v9x_sps_temp(V9X_SPS_R_OVER, 0x2ul), divisor, divisor);
    v9x_sps_mul(gen, dst, same, v9x_sps_from(V9X_SPS_R_OVER, V9X_SPS_X));
    v9x_sps_op(gen, V9X_SM_OP_CMP, 3ul, dst,
               v9x_sps_from(V9X_SPS_R_OVER, V9X_SPS_Y) | V9X_SPS_NEGATE,
               V9X_SPS_ONE, same);
}

/*
 * The 1.4 texture instructions: texld and texcrd read a coordinate set or
 * a temporary, swizzled, and with _dz or _dw divided; texdepth makes r5's
 * r over g the depth; phase forgets the temporaries' alpha.
 */
static void v9x_sps_texture14(V9X_SPS_GEN *gen, const V9X_SM_INST *inst)
{
    const V9X_SM_REG *src = &inst->src[0];
    v9x_u32 coords;
    v9x_u32 at;
    v9x_u32 dst = v9x_sps_temp(inst->dst.index, inst->dst.mask);

    if (inst->op == V9X_SM_OP_PHASE) {
        for (at = 0ul; at < V9X_SPS_HOMES; ++at) {
            v9x_sps_mov(gen, v9x_sps_temp(at, 0x8ul), V9X_SPS_ZERO);
        }
        return;
    }
    if (inst->op == V9X_SM_OP_TEXKILL) {
        v9x_sps_kill(gen, v9x_sps_read(gen, &inst->dst, V9X_SPS_XYZW));
        return;
    }
    if (inst->op == V9X_SM_OP_TEXDEPTH) {
        v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_COORDS, 0x3ul),
                    v9x_sps_from(5ul, V9X_SPS_XYZW));
        v9x_sps_divide(gen, V9X_SPS_R_COORDS, 0x1ul,
                       v9x_sps_from(V9X_SPS_R_COORDS, V9X_SPS_Y));
        v9x_sps_mov(gen, v9x_sps_dst(V9X_SM_FILE_DEPTHOUT, 0ul, 0xful),
                    v9x_sps_from(V9X_SPS_R_COORDS, V9X_SPS_X));
        return;
    }

    coords = v9x_sps_read(gen, src, V9X_SPS_XYZW);
    if (src->swizzle != V9X_SPS_XYZW || src->mod == V9X_SM_SRC_DZ ||
        src->mod == V9X_SM_SRC_DW) {
        /* 2.0 has no .xyw: a channel at a time. */
        for (at = 0ul; at < 4ul; ++at) {
            v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_COORDS, 1ul << at),
                        v9x_sps_read(gen, src,
                                     ((src->swizzle >> (2ul * at)) & 3ul) *
                                         0x55ul));
        }
        if (src->mod == V9X_SM_SRC_DZ || src->mod == V9X_SM_SRC_DW) {
            v9x_sps_divide(gen, V9X_SPS_R_COORDS, 0x3ul,
                           v9x_sps_from(V9X_SPS_R_COORDS,
                                        src->mod == V9X_SM_SRC_DZ
                                            ? V9X_SPS_Z : V9X_SPS_W));
        }
        coords = v9x_sps_from(V9X_SPS_R_COORDS, V9X_SPS_XYZW);
    }
    if (inst->op == V9X_SM_OP_TEXCOORD) {
        v9x_sps_mov(gen, (inst->dst.mod & V9X_SM_DST_SAT) != 0u
                             ? dst | V9X_SPS_SATURATE : dst, coords);
        gen->wide |= 1ul << inst->dst.index;
        return;
    }
    v9x_sps_lookup(gen, inst->dst.index, inst->dst.index, inst->dst.mask,
                   0ul, coords);
}

/* texbem and texbeml: the stage's coordinates moved by the matrix times
 * the source's du and dv. */
static void v9x_sps_bump(V9X_SPS_GEN *gen, const V9X_SM_INST *inst)
{
    v9x_u32 stage = inst->dst.index;
    v9x_u32 coords = v9x_sps_src(V9X_SM_FILE_TEXTURE, stage, V9X_SPS_XYZW);
    v9x_u32 at = v9x_sps_temp(V9X_SPS_R_COORDS, 0x3ul);
    v9x_u32 moved = v9x_sps_from(V9X_SPS_R_COORDS, V9X_SPS_XYZW);
    v9x_u32 reg = V9X_SPS_R_TEXTURE + stage;
    v9x_u32 v = V9X_D3D_SVGA_PS_C_BUMP_V + stage;

    /* Into scratch whole, so each of its channels can be spread. */
    v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_WORK, 0xful),
                v9x_sps_operand(gen, &inst->src[0], 0ul, 0));
    if ((gen->desc->projected & (1ul << stage)) != 0ul) {
        v9x_sps_op(gen, V9X_SM_OP_RCP, 1ul,
                   v9x_sps_temp(V9X_SPS_R_OVER, 0x8ul),
                   v9x_sps_src(V9X_SM_FILE_TEXTURE, stage, V9X_SPS_W), 0ul,
                   0ul);
        v9x_sps_mul(gen, at, coords,
                    v9x_sps_from(V9X_SPS_R_OVER, V9X_SPS_W));
        coords = moved;
    }
    v9x_sps_op(gen, V9X_SM_OP_MAD, 3ul, at,
               v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_X),
               v9x_sps_const(V9X_D3D_SVGA_PS_C_BUMP_U + stage, V9X_SPS_XYZW),
               coords);
    v9x_sps_op(gen, V9X_SM_OP_MAD, 3ul, at,
               v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_Y),
               v9x_sps_const(v, V9X_SPS_XYZW), moved);
    v9x_sps_lookup(gen, stage, reg, 0xful, 0ul, moved);

    if (inst->op == V9X_SM_OP_TEXBEML) {
        v9x_sps_op(gen, V9X_SM_OP_MAD, 3ul,
                   v9x_sps_temp(V9X_SPS_R_WORK, 0x8ul),
                   v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_Z),
                   v9x_sps_const(v, V9X_SPS_Z), v9x_sps_const(v, V9X_SPS_W));
        v9x_sps_mul(gen, v9x_sps_temp(reg, 0x7ul),
                    v9x_sps_from(reg, V9X_SPS_XYZW),
                    v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_W));
        gen->wide |= 1ul << reg;
    }
}

/* The stage's coordinates dotted with the source's normal, into channels
 * `mask` of temporary `reg`. */
static void v9x_sps_row(V9X_SPS_GEN *gen, const V9X_SM_INST *inst,
                        v9x_u32 reg, v9x_u32 mask)
{
    v9x_u32 normal = v9x_sps_operand(gen, &inst->src[0], 0ul, 0);

    v9x_sps_op(gen, V9X_SM_OP_DP3, 2ul, v9x_sps_temp(reg, mask),
               v9x_sps_src(V9X_SM_FILE_TEXTURE, inst->dst.index,
                           V9X_SPS_XYZW), normal, 0ul);
}

/* The eye vector of texm3x3spec or texm3x3vspec, and the dots turned into
 * its reflection, 2 (N.E) / (N.N) N - E; returns where that is. */
static v9x_u32 v9x_sps_reflect(V9X_SPS_GEN *gen, const V9X_SM_INST *inst)
{
    v9x_u32 eye = V9X_SPS_R_COORDS;
    v9x_u32 scale = V9X_SPS_R_WORK;
    v9x_u32 normal = v9x_sps_from(V9X_SPS_R_DOTS, V9X_SPS_XYZW);
    v9x_u32 at;

    if (inst->op == V9X_SM_OP_TEXM3X3VSPEC) {
        for (at = 0ul; at < 3ul; ++at) {
            v9x_sps_mov(gen, v9x_sps_temp(eye, 1ul << at),
                        v9x_sps_src(V9X_SM_FILE_TEXTURE,
                                    (v9x_u32)inst->dst.index - 2ul + at,
                                    V9X_SPS_W));
        }
    } else {
        v9x_sps_mov(gen, v9x_sps_temp(eye, 0xful),
                    v9x_sps_const(inst->src[1].index, V9X_SPS_XYZW));
    }
    v9x_sps_op(gen, V9X_SM_OP_DP3, 2ul, v9x_sps_temp(scale, 0x1ul), normal,
               v9x_sps_from(eye, V9X_SPS_XYZW), 0ul);
    v9x_sps_op(gen, V9X_SM_OP_DP3, 2ul, v9x_sps_temp(scale, 0x2ul), normal,
               normal, 0ul);
    v9x_sps_op(gen, V9X_SM_OP_RCP, 1ul, v9x_sps_temp(scale, 0x2ul),
               v9x_sps_from(scale, V9X_SPS_Y), 0ul, 0ul);
    v9x_sps_mul(gen, v9x_sps_temp(scale, 0x1ul),
                v9x_sps_from(scale, V9X_SPS_X),
                v9x_sps_from(scale, V9X_SPS_Y));
    v9x_sps_op(gen, V9X_SM_OP_ADD, 2ul, v9x_sps_temp(scale, 0x1ul),
               v9x_sps_from(scale, V9X_SPS_X),
               v9x_sps_from(scale, V9X_SPS_X), 0ul);
    v9x_sps_op(gen, V9X_SM_OP_MAD, 3ul, v9x_sps_temp(eye, 0x7ul),
               v9x_sps_from(scale, V9X_SPS_X), normal,
               v9x_sps_from(eye, V9X_SPS_XYZW) | V9X_SPS_NEGATE);
    return v9x_sps_from(eye, V9X_SPS_XYZW);
}

/* One of 1.0 to 1.3's texture instructions. 0 for a lookup that has no
 * texture of the right kind, or one this does not know. */
static int v9x_sps_texture11(V9X_SPS_GEN *gen, const V9X_SM_INST *inst)
{
    const V9X_D3D_SVGA_PS_DESC *desc = gen->desc;
    v9x_u32 stage = inst->dst.index;
    v9x_u32 bit = 1ul << stage;
    v9x_u32 reg = V9X_SPS_R_TEXTURE + stage;
    v9x_u32 coords = v9x_sps_src(V9X_SM_FILE_TEXTURE, stage, V9X_SPS_XYZW);
    v9x_u32 made = v9x_sps_from(V9X_SPS_R_COORDS, V9X_SPS_XYZW);
    v9x_u32 dots = v9x_sps_from(V9X_SPS_R_DOTS, V9X_SPS_XYZW);
    v9x_u32 from;

    switch (inst->op) {
    case V9X_SM_OP_TEX:
        v9x_sps_lookup(gen, stage, reg, 0xful,
                       (desc->projected & ~desc->cube & bit) != 0ul
                           ? V9X_SPS_PROJECT : 0ul, coords);
        return 1;

    case V9X_SM_OP_TEXCOORD:
        v9x_sps_mov(gen, v9x_sps_temp(reg, 0x7ul) | V9X_SPS_SATURATE, coords);
        v9x_sps_mov(gen, v9x_sps_temp(reg, 0x8ul), V9X_SPS_ONE);
        return 1;

    case V9X_SM_OP_TEXKILL:
        v9x_sps_kill(gen, coords);
        return 1;

    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
        v9x_sps_bump(gen, inst);
        return 1;

    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
        from = v9x_sps_operand(gen, &inst->src[0], 0ul, 0);
        v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_WORK, 0xful), from);
        v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_COORDS, 0x1ul),
                    v9x_sps_from(V9X_SPS_R_WORK,
                                 inst->op == V9X_SM_OP_TEXREG2AR
                                     ? V9X_SPS_W : V9X_SPS_Y));
        v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_COORDS, 0x2ul),
                    v9x_sps_from(V9X_SPS_R_WORK,
                                 inst->op == V9X_SM_OP_TEXREG2AR
                                     ? V9X_SPS_X : V9X_SPS_Z));
        v9x_sps_lookup(gen, stage, reg, 0xful, 0ul, made);
        return 1;

    case V9X_SM_OP_TEXREG2RGB:
        from = v9x_sps_operand(gen, &inst->src[0], 0ul, 0);
        v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_COORDS, 0xful), from);
        v9x_sps_lookup(gen, stage, reg, 0xful, 0ul, made);
        return 1;

    case V9X_SM_OP_TEXDP3:
        v9x_sps_row(gen, inst, reg, 0xful);
        gen->wide |= 1ul << reg;
        return 1;

    case V9X_SM_OP_TEXDP3TEX:
        v9x_sps_row(gen, inst, V9X_SPS_R_COORDS, 0x1ul);
        v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_COORDS, 0x2ul), V9X_SPS_ZERO);
        v9x_sps_lookup(gen, stage, reg, 0xful, 0ul, made);
        return 1;

    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X3PAD:
        v9x_sps_row(gen, inst, V9X_SPS_R_DOTS, 1ul << (gen->pads & 1ul));
        ++gen->pads;
        return 1;

    case V9X_SM_OP_TEXM3X2TEX:
        v9x_sps_row(gen, inst, V9X_SPS_R_DOTS, 0x2ul);
        gen->pads = 0ul;
        v9x_sps_lookup(gen, stage, reg, 0xful, 0ul, dots);
        return 1;

    case V9X_SM_OP_TEXM3X2DEPTH:
        v9x_sps_row(gen, inst, V9X_SPS_R_DOTS, 0x2ul);
        gen->pads = 0ul;
        v9x_sps_divide(gen, V9X_SPS_R_DOTS, 0x1ul,
                       v9x_sps_from(V9X_SPS_R_DOTS, V9X_SPS_Y));
        v9x_sps_mov(gen, v9x_sps_dst(V9X_SM_FILE_DEPTHOUT, 0ul, 0xful),
                    v9x_sps_from(V9X_SPS_R_DOTS, V9X_SPS_X));
        return 1;

    case V9X_SM_OP_TEXM3X3:
        v9x_sps_row(gen, inst, V9X_SPS_R_DOTS, 0x4ul);
        gen->pads = 0ul;
        v9x_sps_mov(gen, v9x_sps_temp(reg, 0x7ul), dots);
        v9x_sps_mov(gen, v9x_sps_temp(reg, 0x8ul), V9X_SPS_ONE);
        gen->wide |= 1ul << reg;
        return 1;

    case V9X_SM_OP_TEXM3X3TEX:
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
        v9x_sps_row(gen, inst, V9X_SPS_R_DOTS, 0x4ul);
        gen->pads = 0ul;
        /* Three coordinates are a cube's; a volume's are not built. */
        if (((desc->cube | desc->unbound) & bit) == 0ul) {
            return 0;
        }
        v9x_sps_lookup(gen, stage, reg, 0xful, 0ul,
                       inst->op == V9X_SM_OP_TEXM3X3TEX
                           ? dots : v9x_sps_reflect(gen, inst));
        return 1;

    default:
        return 0;
    }
}

/* What a 1.x program reads: colours, coordinate sets and samplers, the
 * temporaries it names, and which of those a texture instruction fills
 * whole before any arithmetic. */
typedef struct v9x_sps_scan {
    v9x_u32 colors;
    v9x_u32 coords;
    v9x_u32 samplers;
    v9x_u32 homes;
    v9x_u32 loaded;
} V9X_SPS_SCAN;

static int v9x_sps_is_texture(v9x_u32 op)
{
    return (op >= V9X_SM_OP_TEXCOORD && op <= V9X_SM_OP_TEXM3X3VSPEC) ||
           (op >= V9X_SM_OP_TEXREG2RGB && op <= V9X_SM_OP_TEXDEPTH) ||
           op == V9X_SM_OP_PHASE;
}

static int v9x_sps_scan_reg(const V9X_SPS_GEN *gen, const V9X_SM_REG *reg,
                            V9X_SPS_SCAN *scan)
{
    switch (reg->file) {
    case V9X_SM_FILE_INPUT:
        scan->colors |= 1ul << reg->index;
        return reg->index < 2u;
    case V9X_SM_FILE_CONST:
        return reg->index < 8u;
    case V9X_SM_FILE_TEMP:
        scan->homes |= 1ul << reg->index;
        return reg->index < (gen->ps14 ? V9X_SPS_HOMES : V9X_SPS_R_TEXTURE);
    case V9X_SM_FILE_TEXTURE:
        if (gen->ps14) {
            scan->coords |= 1ul << reg->index;
            return reg->index < V9X_D3D_SVGA_PS_STAGES;
        }
        scan->homes |= 1ul << v9x_sps_home(reg);
        return reg->index < V9X_SPS_HOMES - V9X_SPS_R_TEXTURE;
    default:
        return 0;
    }
}

/* 0 for an instruction or a register this does not know. */
static int v9x_sps_scan(const V9X_SPS_GEN *gen, const V9X_SM_PROGRAM *program,
                        V9X_SPS_SCAN *scan)
{
    v9x_u32 at;
    v9x_u32 s;

    scan->colors = 0ul;
    scan->coords = 0ul;
    scan->samplers = 0ul;
    scan->homes = 1ul;
    scan->loaded = 0ul;
    for (at = 0ul; at < program->count; ++at) {
        const V9X_SM_INST *inst = &program->inst[at];
        v9x_u32 stage = inst->dst.index;

        if (inst->op == V9X_SM_OP_NOP || inst->op == V9X_SM_OP_DEF ||
            inst->op == V9X_SM_OP_PHASE) {
            continue;
        }
        if (!v9x_sps_scan_reg(gen, &inst->dst, scan)) {
            return 0;
        }
        for (s = 0ul; s < inst->sources; ++s) {
            if (!v9x_sps_scan_reg(gen, &inst->src[s], scan)) {
                return 0;
            }
        }
        if (!v9x_sps_is_texture(inst->op)) {
            switch (inst->op) {
            case V9X_SM_OP_MOV:
            case V9X_SM_OP_ADD:
            case V9X_SM_OP_SUB:
            case V9X_SM_OP_MUL:
            case V9X_SM_OP_MAD:
            case V9X_SM_OP_LRP:
            case V9X_SM_OP_DP3:
            case V9X_SM_OP_DP4:
            case V9X_SM_OP_CND:
            case V9X_SM_OP_CMP:
            case V9X_SM_OP_BEM:
                continue;
            default:
                return 0;
            }
        }
        if (gen->ps14) {
            if (inst->op == V9X_SM_OP_TEX) {
                scan->samplers |= 1ul << stage;
            }
            continue;
        }
        scan->coords |= 1ul << stage;
        switch (inst->op) {
        case V9X_SM_OP_TEXM3X3VSPEC:
            if (stage < 2ul) {
                return 0;
            }
            /* fall through */
        case V9X_SM_OP_TEX:
        case V9X_SM_OP_TEXBEM:
        case V9X_SM_OP_TEXBEML:
        case V9X_SM_OP_TEXREG2AR:
        case V9X_SM_OP_TEXREG2GB:
        case V9X_SM_OP_TEXREG2RGB:
        case V9X_SM_OP_TEXDP3TEX:
        case V9X_SM_OP_TEXM3X2TEX:
        case V9X_SM_OP_TEXM3X3TEX:
        case V9X_SM_OP_TEXM3X3SPEC:
            scan->samplers |= 1ul << stage;
            scan->loaded |= 1ul << (V9X_SPS_R_TEXTURE + stage);
            break;
        case V9X_SM_OP_TEXCOORD:
        case V9X_SM_OP_TEXDP3:
        case V9X_SM_OP_TEXM3X3:
            scan->loaded |= 1ul << (V9X_SPS_R_TEXTURE + stage);
            break;
        default:
            break;
        }
    }
    return 1;
}

/* The inputs and samplers the stream reads, and a zero in every register
 * 1.x lets a program read before writing it. Returns the fog factor. */
static v9x_u32 v9x_sps_prologue(V9X_SPS_GEN *gen, const V9X_SPS_SCAN *scan,
                                V9X_D3D_SVGA_PS_INFO *info)
{
    const V9X_D3D_SVGA_PS_DESC *desc = gen->desc;
    v9x_u32 fog = v9x_sps_src(V9X_SM_FILE_INPUT, 1ul, V9X_SPS_W);
    v9x_u32 colors = scan->colors;
    v9x_u32 coords = scan->coords;
    v9x_u32 at;

    info->colors = colors;
    info->coords = coords;
    if (desc->fog == V9X_D3D_SVGA_PS_FOG_OWN) {
        if ((colors & 2ul) == 0ul) {
            info->fog_input = 1ul;
            colors |= 2ul;
        } else {
            /* Six sets at the most are the program's. */
            for (at = 0ul; (coords & (1ul << at)) != 0ul; ++at) {
            }
            info->fog_input = 2ul + at;
            coords |= 1ul << at;
            fog = v9x_sps_src(V9X_SM_FILE_TEXTURE, at, V9X_SPS_X);
        }
    } else if (desc->fog != V9X_D3D_SVGA_PS_FOG_NONE) {
        colors |= 2ul;
        info->colors = colors;
    }

    for (at = 0ul; at < 2ul; ++at) {
        if ((colors & (1ul << at)) != 0ul) {
            v9x_sps_declare(gen, 0ul, V9X_SM_FILE_INPUT, at);
        }
    }
    for (at = 0ul; at < V9X_D3D_SVGA_PS_TEXCOORDS; ++at) {
        if ((coords & (1ul << at)) != 0ul) {
            v9x_sps_declare(gen, 0ul, V9X_SM_FILE_TEXTURE, at);
        }
    }
    for (at = 0ul; at < V9X_D3D_SVGA_PS_STAGES; ++at) {
        if ((scan->samplers & ~desc->unbound & (1ul << at)) != 0ul) {
            v9x_sps_declare(gen,
                            (desc->cube & (1ul << at)) != 0ul
                                ? V9X_SPS_DCL_CUBE : V9X_SPS_DCL_2D,
                            V9X_SM_FILE_SAMPLER, at);
        }
    }
    for (at = 0ul; at < V9X_SPS_HOMES; ++at) {
        if ((scan->homes & ~scan->loaded & (1ul << at)) != 0ul) {
            v9x_sps_mov(gen, v9x_sps_temp(at, 0xful), V9X_SPS_ZERO);
        }
    }
    return fog;
}

static v9x_u32 v9x_sps_build1x(v9x_u32 *words, v9x_u32 capacity,
                               const V9X_SM_PROGRAM *program,
                               const V9X_D3D_SVGA_PS_DESC *desc,
                               V9X_D3D_SVGA_PS_INFO *info)
{
    V9X_SPS_GEN gen;
    V9X_SPS_SCAN scan;
    v9x_u32 fog;
    v9x_u32 at;

    gen.words = words;
    gen.capacity = capacity;
    gen.count = 0ul;
    gen.arithmetic = 0ul;
    gen.desc = desc;
    gen.ps14 = program->minor == 4ul;
    gen.wide = 0ul;
    gen.pads = 0ul;
    gen.overflow = 0;
    if (!v9x_sps_scan(&gen, program, &scan)) {
        return 0ul;
    }
    info->constants = V9X_D3D_SVGA_PS_CONSTANTS_1X;

    v9x_sps_put(&gen, V9X_SPS_VERSION_2_0);
    fog = v9x_sps_prologue(&gen, &scan, info);
    for (at = 0ul; at < program->count; ++at) {
        const V9X_SM_INST *inst = &program->inst[at];
        const V9X_SM_INST *next = inst + 1;

        if (inst->op == V9X_SM_OP_NOP || inst->op == V9X_SM_OP_DEF) {
            continue;
        }
        if (v9x_sps_is_texture(inst->op)) {
            if (gen.ps14) {
                v9x_sps_texture14(&gen, inst);
            } else if (!v9x_sps_texture11(&gen, inst)) {
                return 0ul;
            }
            continue;
        }
        if (at + 1ul < program->count &&
            (next->flags & V9X_SM_INST_COISSUE) != 0u) {
            /* Both of a pair read before either writes. */
            v9x_sps_arithmetic(&gen, inst, V9X_SPS_R_FIRST);
            v9x_sps_arithmetic(&gen, next, v9x_sps_home(&next->dst));
            v9x_sps_mov(&gen,
                        v9x_sps_temp(v9x_sps_home(&inst->dst),
                                     inst->dst.mask),
                        v9x_sps_from(V9X_SPS_R_FIRST, V9X_SPS_XYZW));
            ++at;
            continue;
        }
        v9x_sps_arithmetic(&gen, inst, v9x_sps_home(&inst->dst));
    }

    if (desc->fog != V9X_D3D_SVGA_PS_FOG_NONE) {
        v9x_sps_mov(&gen, v9x_sps_temp(0ul, 0xful) | V9X_SPS_SATURATE,
                    v9x_sps_from(0ul, V9X_SPS_XYZW));
        v9x_sps_op(&gen, V9X_SM_OP_LRP, 3ul,
                   v9x_sps_temp(V9X_SPS_R_WORK, 0x7ul), fog,
                   v9x_sps_from(0ul, V9X_SPS_XYZW),
                   v9x_sps_const(V9X_D3D_SVGA_PS_C_FOG, V9X_SPS_XYZW));
        v9x_sps_mov(&gen, v9x_sps_temp(0ul, 0x7ul),
                    v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_XYZW));
    }
    v9x_sps_mov(&gen, v9x_sps_dst(V9X_SM_FILE_COLOROUT, 0ul, 0xful),
                v9x_sps_from(0ul, V9X_SPS_XYZW));
    v9x_sps_put(&gen, V9X_SPS_END);
    if (gen.overflow) {
        return 0ul;
    }
    if (gen.arithmetic > V9X_SPS_ARITHMETIC_2_0) {
        words[0] = V9X_SPS_VERSION_2_X;
    }
    return gen.count;
}

v9x_u32 v9x_d3d_svga_ps_build(v9x_u32 *words, v9x_u32 capacity,
                              const V9X_SM_PROGRAM *program,
                              const V9X_D3D_SVGA_PS_DESC *desc,
                              V9X_D3D_SVGA_PS_INFO *info)
{
    info->colors = 0ul;
    info->coords = 0ul;
    info->fog_input = 0ul;
    info->constants = 0ul;
    info->ints = 0ul;
    info->bools = 0ul;
    info->fog_constant = V9X_D3D_SVGA_PS_NONE;
    info->empty_constant = V9X_D3D_SVGA_PS_NONE;
    info->loops = 0ul;
    if (program->pixel == 0ul) {
        info->words = 0ul;
    } else if (program->major == 1ul) {
        info->words = v9x_sps_build1x(words, capacity, program, desc, info);
    } else {
        info->words = v9x_d3d_svga_ps9_build(words, capacity, program, desc,
                                             info);
    }
    return info->words;
}

/* dcl's texture types (d3d9types.h D3DSTT_*, shifted down). */
#define V9X_SPS_TYPE_CUBE   3ul
#define V9X_SPS_TYPE_VOLUME 4ul

void v9x_d3d_svga_ps_samplers(const V9X_SM_PROGRAM *program,
                              v9x_u32 *samplers, v9x_u32 *cubes,
                              v9x_u32 *volumes)
{
    V9X_SPS_GEN gen;
    V9X_SPS_SCAN scan;
    v9x_u32 at;

    *samplers = 0ul;
    *cubes = 0ul;
    *volumes = 0ul;
    if (program->major == 1ul) {
        gen.ps14 = program->minor == 4ul;
        if (v9x_sps_scan(&gen, program, &scan)) {
            *samplers = scan.samplers;
        }
        return;
    }
    for (at = 0ul; at < program->count; ++at) {
        const V9X_SM_INST *inst = &program->inst[at];
        v9x_u32 bit = 1ul << (inst->dst.index & 15u);

        if (inst->op != V9X_SM_OP_DCL ||
            inst->dst.file != V9X_SM_FILE_SAMPLER) {
            continue;
        }
        *samplers |= bit;
        if (inst->imm[2] == V9X_SPS_TYPE_CUBE) {
            *cubes |= bit;
        } else if (inst->imm[2] == V9X_SPS_TYPE_VOLUME) {
            *volumes |= bit;
        }
    }
}

void v9x_d3d_svga_ps11_program(const V9X_PS11_PROGRAM *from,
                               V9X_SM_INST *room, V9X_SM_PROGRAM *program)
{
    /* ps11.h's operations in their order: the arithmetic ones from 0, the
     * texture ones from V9X_PS11_TEX. */
    static const v9x_u16 arithmetic[] = {
        V9X_SM_OP_NOP, V9X_SM_OP_MOV, V9X_SM_OP_ADD, V9X_SM_OP_SUB,
        V9X_SM_OP_MUL, V9X_SM_OP_MAD, V9X_SM_OP_LRP, V9X_SM_OP_DP3,
        V9X_SM_OP_CND
    };
    static const v9x_u16 texture[] = {
        V9X_SM_OP_TEX, V9X_SM_OP_TEXCOORD, V9X_SM_OP_TEXKILL,
        V9X_SM_OP_TEXBEM, V9X_SM_OP_TEXBEML, V9X_SM_OP_TEXM3X3PAD,
        V9X_SM_OP_TEXM3X3TEX, V9X_SM_OP_TEXM3X3SPEC, V9X_SM_OP_TEXM3X3VSPEC
    };
    v9x_u8 *bytes = (v9x_u8 *)room;
    v9x_u32 at;
    v9x_u32 s;

    for (at = 0ul; at < from->count * sizeof(V9X_SM_INST); ++at) {
        bytes[at] = 0u;
    }
    program->version = 0xffff0000ul | from->version;
    program->pixel = 1ul;
    program->major = 1ul;
    program->minor = from->version & 0xfful;
    program->count = from->count;
    program->room = V9X_D3D_SVGA_PS11_ROOM;
    program->inst = room;
    for (at = 0ul; at < from->count; ++at) {
        const V9X_PS11_INST *in = &from->inst[at];
        V9X_SM_INST *out = &room[at];

        out->op = V9X_PS11_IS_TEXTURE(in->op) ? texture[in->op - V9X_PS11_TEX]
                                              : arithmetic[in->op];
        out->flags = (v9x_u8)((in->coissue != 0u ? V9X_SM_INST_COISSUE
                                                 : 0u) |
                              V9X_SM_INST_HAS_DST);
        out->sources = in->sources;
        out->dst.file = in->dst_file;
        out->dst.index = in->dst_reg;
        out->dst.mask = in->dst_mask;
        out->dst.mod = (v9x_u8)(in->saturate != 0u ? V9X_SM_DST_SAT : 0u);
        out->dst.shift = (v9x_u8)(in->shift & 0xfl);
        for (s = 0ul; s < in->sources; ++s) {
            out->src[s].file = in->src[s].file;
            out->src[s].index = in->src[s].reg;
            out->src[s].swizzle = in->src[s].swizzle;
            out->src[s].mod = in->src[s].mod;
        }
    }
}

/* ------------------------------------------------------------------ */
/* The constants.                                                       */

static v9x_u32 v9x_sps_bits(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;

    convert.value = value;
    return convert.bits;
}

/* A constant's bits held to [-1, 1], where 1.x keeps them. On the bits, as
 * a NaN must come out as a number: -1, the PS 1.1 interpreter's answer. */
static v9x_u32 v9x_sps_clamp(v9x_u32 bits)
{
    v9x_u32 magnitude = bits & 0x7ffffffful;

    if (magnitude > 0x7f800000ul) {
        return 0xbf800000ul;
    }
    if (magnitude > 0x3f800000ul) {
        return (bits & 0x80000000ul) | 0x3f800000ul;
    }
    return bits;
}

static void v9x_sps_four(v9x_u32 *values, v9x_u32 reg, float x, float y,
                         float z, float w)
{
    values += reg * 4ul;
    values[0] = v9x_sps_bits(x);
    values[1] = v9x_sps_bits(y);
    values[2] = v9x_sps_bits(z);
    values[3] = v9x_sps_bits(w);
}

static void v9x_sps_fog(v9x_u32 *values, v9x_u32 reg, v9x_u32 fog_color)
{
    v9x_sps_four(values, reg,
                 (float)(long)((fog_color >> 16) & 0xfful) / 255.0f,
                 (float)(long)((fog_color >> 8) & 0xfful) / 255.0f,
                 (float)(long)(fog_color & 0xfful) / 255.0f, 1.0f);
}

/* The registers past the application's eight. */
static void v9x_sps_own(const float (*bump)[4], const float (*luminance)[2],
                        v9x_u32 stages, float max1x, v9x_u32 fog_color,
                        v9x_u32 *values)
{
    v9x_u32 stage;

    v9x_sps_four(values, V9X_D3D_SVGA_PS_C_NUMBERS, 0.5f, 1.0f, 2.0f, 4.0f);
    v9x_sps_four(values, V9X_D3D_SVGA_PS_C_EMPTY, 0.0f, 0.0f, 0.0f, 1.0f);
    v9x_sps_four(values, V9X_D3D_SVGA_PS_C_RANGE, max1x, 0.125f, 0.25f, 8.0f);
    v9x_sps_fog(values, V9X_D3D_SVGA_PS_C_FOG, fog_color);
    for (stage = 0ul; stage < V9X_D3D_SVGA_PS_STAGES; ++stage) {
        if (stage >= stages) {
            v9x_sps_four(values, V9X_D3D_SVGA_PS_C_BUMP_U + stage, 0.0f,
                         0.0f, 0.0f, 0.0f);
            v9x_sps_four(values, V9X_D3D_SVGA_PS_C_BUMP_V + stage, 0.0f,
                         0.0f, 0.0f, 0.0f);
            continue;
        }
        v9x_sps_four(values, V9X_D3D_SVGA_PS_C_BUMP_U + stage,
                     bump[stage][0], bump[stage][1], 0.0f, 0.0f);
        v9x_sps_four(values, V9X_D3D_SVGA_PS_C_BUMP_V + stage,
                     bump[stage][2], bump[stage][3], luminance[stage][0],
                     luminance[stage][1]);
    }
}

void v9x_d3d_svga_ps11_constants(const V9X_PS11_PROGRAM *program,
                                 const V9X_PS11_ENV *env, v9x_u32 fog_color,
                                 v9x_u32 *values)
{
    v9x_u32 reg;
    v9x_u32 c;

    for (reg = 0ul; reg < 8ul; ++reg) {
        for (c = 0ul; c < 4ul; ++c) {
            values[reg * 4ul + c] = v9x_sps_clamp(
                (program->def_mask & (1ul << reg)) != 0ul
                    ? program->def[reg][c] : v9x_sps_bits(env->c[reg][c]));
        }
    }
    v9x_sps_own(env->bump, env->luminance, V9X_PS11_MAX_TEXTURE, 1.0f,
                fog_color, values);
}

void v9x_d3d_svga_ps1x_constants(const V9X_SM_PROGRAM *program,
                                 const float (*constants)[4],
                                 const float (*bump)[4],
                                 const float (*luminance)[2], float max1x,
                                 v9x_u32 fog_color, v9x_u32 *values)
{
    v9x_u32 at;
    v9x_u32 c;

    for (at = 0ul; at < 32ul; ++at) {
        values[at] = v9x_sps_clamp(
            v9x_sps_bits(constants[at / 4ul][at % 4ul]));
    }
    for (at = 0ul; at < program->count; ++at) {
        const V9X_SM_INST *inst = &program->inst[at];

        if (inst->op == V9X_SM_OP_DEF && inst->dst.index < 8u) {
            for (c = 0ul; c < 4ul; ++c) {
                values[inst->dst.index * 4ul + c] =
                    v9x_sps_clamp(inst->imm[c]);
            }
        }
    }
    v9x_sps_own(bump, luminance, V9X_D3D_SVGA_PS_STAGES, max1x, fog_color,
                values);
}

void v9x_d3d_svga_ps9_constants(const V9X_D3D_SVGA_PS_INFO *info,
                                const float (*constants)[4],
                                const v9x_s32 (*ints)[4],
                                v9x_u32 fog_color, v9x_u32 *values)
{
    v9x_u32 at;

    for (at = 0ul; at < info->constants * 4ul; ++at) {
        values[at] = v9x_sps_bits(constants[at / 4ul][at % 4ul]);
    }
    for (at = 0ul; at < info->loops; ++at) {
        const v9x_s32 *loop = ints[info->loop_int[at]];

        v9x_sps_four(values, info->loop_constant[at], 0.0f, (float)loop[1],
                     (float)loop[2], 0.0f);
    }
    if (info->fog_constant != V9X_D3D_SVGA_PS_NONE) {
        v9x_sps_fog(values, info->fog_constant, fog_color);
    }
    if (info->empty_constant != V9X_D3D_SVGA_PS_NONE) {
        v9x_sps_four(values, info->empty_constant, 0.0f, 0.0f, 0.0f, 1.0f);
    }
}
