/*
 * PS 1.0/1.1 to ps_2_0 tokens; d3d_svga_ps.h says why. The meaning of each
 * instruction is the reference interpreter's (d3d_ps11_ref.c), its choices
 * included.
 *
 * ps_2_0's rules that shape the code below (Microsoft Learn, "ps_2_0
 * Instructions" and "ps_2_0 Registers"): twelve temporaries; one
 * instruction reads at most one colour register, one coordinate register
 * and two constants; only negation among the source modifiers; no result
 * shift; lrp's destination is neither its first nor its third source.
 */
#include "d3d_svga_ps.h"

/* Opcodes (d3d9types.h D3DSIO_*). */
#define V9X_SPS_MOV       1ul
#define V9X_SPS_ADD       2ul
#define V9X_SPS_SUB       3ul
#define V9X_SPS_MAD       4ul
#define V9X_SPS_MUL       5ul
#define V9X_SPS_RCP       6ul
#define V9X_SPS_DP3       8ul
#define V9X_SPS_MIN       10ul
#define V9X_SPS_MAX       11ul
#define V9X_SPS_LRP       18ul
#define V9X_SPS_DCL       31ul
#define V9X_SPS_TEXKILL   65ul
#define V9X_SPS_TEXLD     66ul
#define V9X_SPS_CMP       88ul
#define V9X_SPS_END       0x0000fffful
#define V9X_SPS_PROJECT   0x00010000ul  /* texld divided by w: texldp */

#define V9X_SPS_VERSION_2_0 0xffff0200ul
/* 2.x, for a program past 2.0's 64 arithmetic instructions. */
#define V9X_SPS_VERSION_2_X 0xffff0201ul
#define V9X_SPS_ARITHMETIC_2_0 64ul

/* Register files. */
#define V9X_SPS_FILE_TEMP    0ul
#define V9X_SPS_FILE_INPUT   1ul
#define V9X_SPS_FILE_CONST   2ul
#define V9X_SPS_FILE_TEXTURE 3ul
#define V9X_SPS_FILE_COLOR   8ul
#define V9X_SPS_FILE_SAMPLER 10ul

#define V9X_SPS_PARAM        0x80000000ul
#define V9X_SPS_SATURATE     0x00100000ul
#define V9X_SPS_NEGATE       0x01000000ul
#define V9X_SPS_DCL_2D       0x10000000ul
#define V9X_SPS_DCL_CUBE     0x18000000ul

#define V9X_SPS_XYZW 0xe4ul
#define V9X_SPS_X    0x00ul
#define V9X_SPS_Y    0x55ul
#define V9X_SPS_Z    0xaaul
#define V9X_SPS_W    0xfful

/* The temporaries: 1.1's r0 and r1, its t0 to t3, then scratch. */
#define V9X_SPS_R_TEXTURE 2ul
#define V9X_SPS_R_SOURCE  6ul   /* three operands with a modifier */
#define V9X_SPS_R_WORK    9ul
#define V9X_SPS_R_FIRST   10ul  /* a co-issued pair's first result */
#define V9X_SPS_R_DOTS    11ul  /* a texm3x3's three dot products */

typedef struct v9x_sps_gen {
    v9x_u32 *words;
    v9x_u32 capacity;
    v9x_u32 count;
    v9x_u32 arithmetic;
    v9x_u32 wide;           /* bit N: tN may be outside [-1, 1] */
    int overflow;
} V9X_SPS_GEN;

static v9x_u32 v9x_sps_register(v9x_u32 file, v9x_u32 reg)
{
    return V9X_SPS_PARAM | ((file & 7ul) << 28) | ((file & 0x18ul) << 8) |
           reg;
}

static v9x_u32 v9x_sps_dst(v9x_u32 file, v9x_u32 reg, v9x_u32 mask)
{
    return v9x_sps_register(file, reg) | (mask << 16);
}

static v9x_u32 v9x_sps_src(v9x_u32 file, v9x_u32 reg, v9x_u32 swizzle)
{
    return v9x_sps_register(file, reg) | (swizzle << 16);
}

static v9x_u32 v9x_sps_temp(v9x_u32 reg, v9x_u32 mask)
{
    return v9x_sps_dst(V9X_SPS_FILE_TEMP, reg, mask);
}

static v9x_u32 v9x_sps_from(v9x_u32 reg, v9x_u32 swizzle)
{
    return v9x_sps_src(V9X_SPS_FILE_TEMP, reg, swizzle);
}

/* One of the four numbers of V9X_D3D_SVGA_PS_C_NUMBERS. */
#define V9X_SPS_HALF v9x_sps_number(V9X_SPS_X)
#define V9X_SPS_ONE  v9x_sps_number(V9X_SPS_Y)
#define V9X_SPS_TWO  v9x_sps_number(V9X_SPS_Z)
#define V9X_SPS_FOUR v9x_sps_number(V9X_SPS_W)

static v9x_u32 v9x_sps_number(v9x_u32 swizzle)
{
    return v9x_sps_src(V9X_SPS_FILE_CONST, V9X_D3D_SVGA_PS_C_NUMBERS,
                       swizzle);
}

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
    if ((op & 0xfffful) != V9X_SPS_TEXLD && op != V9X_SPS_TEXKILL) {
        ++gen->arithmetic;
    }
}

static void v9x_sps_mov(V9X_SPS_GEN *gen, v9x_u32 dst, v9x_u32 src)
{
    v9x_sps_op(gen, V9X_SPS_MOV, 1ul, dst, src, 0ul, 0ul);
}

static void v9x_sps_declare(V9X_SPS_GEN *gen, v9x_u32 what, v9x_u32 dst)
{
    v9x_sps_put(gen, V9X_SPS_DCL | (2ul << 24));
    v9x_sps_put(gen, V9X_SPS_PARAM | what);
    v9x_sps_put(gen, dst);
}

/* A 1.1 register where this translation keeps it. */
static v9x_u32 v9x_sps_home(const V9X_PS11_SRC *src)
{
    v9x_u32 swizzle = (v9x_u32)src->swizzle;

    switch (src->file) {
    case V9X_PS11_FILE_INPUT:
        return v9x_sps_src(V9X_SPS_FILE_INPUT, src->reg, swizzle);
    case V9X_PS11_FILE_CONST:
        return v9x_sps_src(V9X_SPS_FILE_CONST, src->reg, swizzle);
    case V9X_PS11_FILE_TEXTURE:
        return v9x_sps_from(V9X_SPS_R_TEXTURE + src->reg, swizzle);
    default:
        return v9x_sps_from(src->reg, swizzle);
    }
}

/*
 * Source `index` of an instruction as one parameter token: the register
 * itself where 2.0 can read it so, else a scratch register that the
 * modified value was put in. `alone` puts a colour or constant register in
 * scratch too, for an instruction that already reads as many as it may.
 */
static v9x_u32 v9x_sps_operand(V9X_SPS_GEN *gen, const V9X_PS11_SRC *src,
                               v9x_u32 index, int alone)
{
    v9x_u32 from = v9x_sps_home(src);
    v9x_u32 reg = V9X_SPS_R_SOURCE + index;
    v9x_u32 to = v9x_sps_temp(reg, 0xful);

    switch (src->mod) {
    case V9X_PS11_SRC_BIAS:
        v9x_sps_op(gen, V9X_SPS_SUB, 2ul, to, from, V9X_SPS_HALF, 0ul);
        break;
    case V9X_PS11_SRC_BIASNEG:
        v9x_sps_op(gen, V9X_SPS_SUB, 2ul, to, V9X_SPS_HALF, from, 0ul);
        break;
    case V9X_PS11_SRC_SIGN:
        v9x_sps_op(gen, V9X_SPS_MAD, 3ul, to, from, V9X_SPS_TWO,
                   V9X_SPS_ONE | V9X_SPS_NEGATE);
        break;
    case V9X_PS11_SRC_SIGNNEG:
        v9x_sps_op(gen, V9X_SPS_MAD, 3ul, to, from,
                   V9X_SPS_TWO | V9X_SPS_NEGATE, V9X_SPS_ONE);
        break;
    case V9X_PS11_SRC_COMP:
        v9x_sps_op(gen, V9X_SPS_SUB, 2ul, to, V9X_SPS_ONE, from, 0ul);
        break;
    default:
        if (src->mod == V9X_PS11_SRC_NEG) {
            from |= V9X_SPS_NEGATE;
        }
        if (!alone || (src->file != V9X_PS11_FILE_INPUT &&
                       src->file != V9X_PS11_FILE_CONST)) {
            return from;
        }
        v9x_sps_mov(gen, to, from);
        break;
    }
    return v9x_sps_from(reg, V9X_SPS_XYZW);
}

/* Whether source `index` is one colour or constant register too many,
 * after those before it. */
static int v9x_sps_crowded(const V9X_PS11_INST *inst, v9x_u32 index)
{
    const V9X_PS11_SRC *src = &inst->src[index];
    v9x_u32 allowed = src->file == V9X_PS11_FILE_INPUT ? 1ul : 2ul;
    v9x_u32 others = 0ul;
    v9x_u32 at;

    for (at = 0ul; at < index; ++at) {
        if (inst->src[at].file == src->file) {
            /* The same register again is read as the first one was. */
            if (inst->src[at].reg == src->reg) {
                return v9x_sps_crowded(inst, at);
            }
            ++others;
        }
    }
    return others >= allowed;
}

/* Whether the instruction's result is already within [-1, 1], every
 * register being so: no sum, no doubling and no widening modifier. */
static int v9x_sps_bounded(const V9X_SPS_GEN *gen, const V9X_PS11_INST *inst)
{
    v9x_u32 at;

    if (inst->shift > 0l ||
        (inst->op != V9X_PS11_MOV && inst->op != V9X_PS11_MUL &&
         inst->op != V9X_PS11_CND)) {
        return 0;
    }
    for (at = 0ul; at < inst->sources; ++at) {
        const V9X_PS11_SRC *src = &inst->src[at];

        if ((src->mod != V9X_PS11_SRC_NONE &&
             src->mod != V9X_PS11_SRC_NEG) ||
            (src->file == V9X_PS11_FILE_TEXTURE &&
             (gen->wide & (1ul << src->reg)) != 0ul)) {
            return 0;
        }
    }
    return 1;
}

/*
 * One arithmetic instruction, its result in temporary `reg` under its
 * write mask. Every source is read by the first instruction to write reg,
 * so reg may be one of them.
 */
static void v9x_sps_arithmetic(V9X_SPS_GEN *gen, const V9X_PS11_INST *inst,
                               v9x_u32 reg)
{
    v9x_u32 dst = v9x_sps_temp(reg, inst->dst_mask);
    v9x_u32 same = v9x_sps_from(reg, V9X_SPS_XYZW);
    v9x_u32 first = inst->saturate != 0u && inst->shift == 0l
                        ? dst | V9X_SPS_SATURATE : dst;
    v9x_u32 s[3];
    v9x_u32 at;

    s[0] = 0ul;
    s[1] = 0ul;
    s[2] = 0ul;
    for (at = 0ul; at < inst->sources; ++at) {
        s[at] = v9x_sps_operand(gen, &inst->src[at], at,
                                v9x_sps_crowded(inst, at));
    }

    switch (inst->op) {
    case V9X_PS11_ADD:
        v9x_sps_op(gen, V9X_SPS_ADD, 2ul, first, s[0], s[1], 0ul);
        break;
    case V9X_PS11_SUB:
        v9x_sps_op(gen, V9X_SPS_SUB, 2ul, first, s[0], s[1], 0ul);
        break;
    case V9X_PS11_MUL:
        v9x_sps_op(gen, V9X_SPS_MUL, 2ul, first, s[0], s[1], 0ul);
        break;
    case V9X_PS11_MAD:
        v9x_sps_op(gen, V9X_SPS_MAD, 3ul, first, s[0], s[1], s[2]);
        break;
    case V9X_PS11_DP3:
        v9x_sps_op(gen, V9X_SPS_DP3, 2ul, first, s[0], s[1], 0ul);
        break;
    case V9X_PS11_LRP:
        v9x_sps_op(gen, V9X_SPS_LRP, 3ul, v9x_sps_temp(V9X_SPS_R_WORK, 0xful),
                   s[0], s[1], s[2]);
        v9x_sps_mov(gen, first, v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_XYZW));
        break;
    case V9X_PS11_CND:
        /* src0 > 0.5 ? src1 : src2, by cmp's "at least 0" the other way
         * round. */
        v9x_sps_op(gen, V9X_SPS_SUB, 2ul, v9x_sps_temp(V9X_SPS_R_WORK, 0xful),
                   V9X_SPS_HALF, s[0], 0ul);
        v9x_sps_op(gen, V9X_SPS_CMP, 3ul, first,
                   v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_XYZW), s[2], s[1]);
        break;
    default:
        v9x_sps_mov(gen, first, s[0]);
        break;
    }

    if (inst->shift != 0l) {
        v9x_sps_op(gen, V9X_SPS_MUL, 2ul,
                   inst->saturate != 0u ? dst | V9X_SPS_SATURATE : dst, same,
                   inst->shift == 1l ? V9X_SPS_TWO
                                     : inst->shift == 2l ? V9X_SPS_FOUR
                                                         : V9X_SPS_HALF,
                   0ul);
    }
    if (inst->saturate == 0u && !v9x_sps_bounded(gen, inst)) {
        v9x_sps_op(gen, V9X_SPS_MIN, 2ul, dst, same, V9X_SPS_ONE, 0ul);
        v9x_sps_op(gen, V9X_SPS_MAX, 2ul, dst, same,
                   V9X_SPS_ONE | V9X_SPS_NEGATE, 0ul);
    }
}

/* The temporary an arithmetic instruction writes. */
static v9x_u32 v9x_sps_target(const V9X_PS11_INST *inst)
{
    return inst->dst_file == V9X_PS11_FILE_TEXTURE
               ? V9X_SPS_R_TEXTURE + inst->dst_reg : (v9x_u32)inst->dst_reg;
}

/* Stage's lookup at `coords` into its t register. */
static void v9x_sps_lookup(V9X_SPS_GEN *gen, const V9X_D3D_SVGA_PS_DESC *desc,
                           v9x_u32 stage, v9x_u32 control, v9x_u32 coords)
{
    v9x_u32 reg = V9X_SPS_R_TEXTURE + stage;

    if ((desc->unbound & (1ul << stage)) != 0ul) {
        v9x_sps_mov(gen, v9x_sps_temp(reg, 0xful),
                    v9x_sps_src(V9X_SPS_FILE_CONST, V9X_D3D_SVGA_PS_C_EMPTY,
                                V9X_SPS_XYZW));
        return;
    }
    v9x_sps_op(gen, V9X_SPS_TEXLD | control, 2ul, v9x_sps_temp(reg, 0xful),
               coords,
               v9x_sps_src(V9X_SPS_FILE_SAMPLER, stage, V9X_SPS_XYZW), 0ul);
    if ((desc->opaque & (1ul << stage)) != 0ul) {
        v9x_sps_mov(gen, v9x_sps_temp(reg, 0x8ul), V9X_SPS_ONE);
    }
}

/* texbem and texbeml: the stage's coordinates moved by the matrix times
 * the source's du and dv. */
static void v9x_sps_bump(V9X_SPS_GEN *gen, const V9X_D3D_SVGA_PS_DESC *desc,
                         const V9X_PS11_INST *inst)
{
    v9x_u32 stage = inst->dst_reg;
    v9x_u32 coords = v9x_sps_src(V9X_SPS_FILE_TEXTURE, stage, V9X_SPS_XYZW);
    v9x_u32 at = v9x_sps_temp(V9X_SPS_R_SOURCE + 1ul, 0x3ul);
    v9x_u32 moved = v9x_sps_from(V9X_SPS_R_SOURCE + 1ul, V9X_SPS_XYZW);
    v9x_u32 reg = V9X_SPS_R_TEXTURE + stage;
    v9x_u32 bump;
    v9x_u32 u;
    v9x_u32 v;

    /* Into scratch whole, so each of its channels can be spread. */
    bump = v9x_sps_operand(gen, &inst->src[0], 0ul, 0);
    v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_WORK, 0xful), bump);
    u = v9x_sps_src(V9X_SPS_FILE_CONST, V9X_D3D_SVGA_PS_C_BUMP_U + stage,
                    V9X_SPS_XYZW);
    v = v9x_sps_src(V9X_SPS_FILE_CONST, V9X_D3D_SVGA_PS_C_BUMP_V + stage,
                    V9X_SPS_XYZW);

    if ((desc->projected & (1ul << stage)) != 0ul) {
        v9x_u32 over = v9x_sps_temp(V9X_SPS_R_SOURCE + 2ul, 0x8ul);

        v9x_sps_op(gen, V9X_SPS_RCP, 1ul, over,
                   v9x_sps_src(V9X_SPS_FILE_TEXTURE, stage, V9X_SPS_W), 0ul,
                   0ul);
        v9x_sps_op(gen, V9X_SPS_MUL, 2ul, at, coords,
                   v9x_sps_from(V9X_SPS_R_SOURCE + 2ul, V9X_SPS_W), 0ul);
        coords = moved;
    }
    v9x_sps_op(gen, V9X_SPS_MAD, 3ul, at,
               v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_X), u, coords);
    v9x_sps_op(gen, V9X_SPS_MAD, 3ul, at,
               v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_Y), v, moved);
    v9x_sps_lookup(gen, desc, stage, 0ul, moved);

    if (inst->op == V9X_PS11_TEXBEML) {
        v9x_sps_op(gen, V9X_SPS_MAD, 3ul, v9x_sps_temp(V9X_SPS_R_WORK, 0x8ul),
                   v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_Z),
                   v9x_sps_src(V9X_SPS_FILE_CONST,
                               V9X_D3D_SVGA_PS_C_BUMP_V + stage, V9X_SPS_Z),
                   v9x_sps_src(V9X_SPS_FILE_CONST,
                               V9X_D3D_SVGA_PS_C_BUMP_V + stage, V9X_SPS_W));
        v9x_sps_op(gen, V9X_SPS_MUL, 2ul, v9x_sps_temp(reg, 0x7ul),
                   v9x_sps_from(reg, V9X_SPS_XYZW),
                   v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_W), 0ul);
        gen->wide |= 1ul << stage;
    }
}

/* A texm3x3's row: `channel` of the dots from the stage's coordinates and
 * the source's normal. */
static void v9x_sps_row(V9X_SPS_GEN *gen, const V9X_PS11_INST *inst,
                        v9x_u32 channel)
{
    v9x_sps_op(gen, V9X_SPS_DP3, 2ul,
               v9x_sps_temp(V9X_SPS_R_DOTS, 1ul << channel),
               v9x_sps_src(V9X_SPS_FILE_TEXTURE, inst->dst_reg, V9X_SPS_XYZW),
               v9x_sps_operand(gen, &inst->src[0], 0ul, 0), 0ul);
}

/* The eye vector of texm3x3spec or texm3x3vspec, and the dots turned into
 * its reflection, 2 (N.E) / (N.N) N - E; returns where that is. */
static v9x_u32 v9x_sps_reflect(V9X_SPS_GEN *gen, const V9X_PS11_INST *inst)
{
    v9x_u32 eye = V9X_SPS_R_SOURCE + 1ul;
    v9x_u32 scale = V9X_SPS_R_WORK;
    v9x_u32 normal = v9x_sps_from(V9X_SPS_R_DOTS, V9X_SPS_XYZW);
    v9x_u32 at;

    if (inst->op == V9X_PS11_TEXM3X3VSPEC) {
        for (at = 0ul; at < 3ul; ++at) {
            v9x_sps_mov(gen, v9x_sps_temp(eye, 1ul << at),
                        v9x_sps_src(V9X_SPS_FILE_TEXTURE,
                                    (v9x_u32)inst->dst_reg - 2ul + at,
                                    V9X_SPS_W));
        }
    } else {
        v9x_sps_mov(gen, v9x_sps_temp(eye, 0xful),
                    v9x_sps_src(V9X_SPS_FILE_CONST, inst->src[1].reg,
                                V9X_SPS_XYZW));
    }
    v9x_sps_op(gen, V9X_SPS_DP3, 2ul, v9x_sps_temp(scale, 0x1ul), normal,
               v9x_sps_from(eye, V9X_SPS_XYZW), 0ul);
    v9x_sps_op(gen, V9X_SPS_DP3, 2ul, v9x_sps_temp(scale, 0x2ul), normal,
               normal, 0ul);
    v9x_sps_op(gen, V9X_SPS_RCP, 1ul, v9x_sps_temp(scale, 0x2ul),
               v9x_sps_from(scale, V9X_SPS_Y), 0ul, 0ul);
    v9x_sps_op(gen, V9X_SPS_MUL, 2ul, v9x_sps_temp(scale, 0x1ul),
               v9x_sps_from(scale, V9X_SPS_X),
               v9x_sps_from(scale, V9X_SPS_Y), 0ul);
    v9x_sps_op(gen, V9X_SPS_ADD, 2ul, v9x_sps_temp(scale, 0x1ul),
               v9x_sps_from(scale, V9X_SPS_X),
               v9x_sps_from(scale, V9X_SPS_X), 0ul);
    v9x_sps_op(gen, V9X_SPS_MAD, 3ul, v9x_sps_temp(eye, 0x7ul),
               v9x_sps_from(scale, V9X_SPS_X), normal,
               v9x_sps_from(eye, V9X_SPS_XYZW) | V9X_SPS_NEGATE);
    return v9x_sps_from(eye, V9X_SPS_XYZW);
}

/* One texture instruction; pads counts a texm3x3's rows so far. 0 for a
 * lookup that has no texture of the right kind. */
static int v9x_sps_texture(V9X_SPS_GEN *gen, const V9X_D3D_SVGA_PS_DESC *desc,
                           const V9X_PS11_INST *inst, v9x_u32 *pads)
{
    v9x_u32 stage = inst->dst_reg;
    v9x_u32 reg = V9X_SPS_R_TEXTURE + stage;
    v9x_u32 coords = v9x_sps_src(V9X_SPS_FILE_TEXTURE, stage, V9X_SPS_XYZW);
    v9x_u32 at;

    switch (inst->op) {
    case V9X_PS11_TEX:
        v9x_sps_lookup(gen, desc, stage,
                       (desc->projected & ~desc->cube & (1ul << stage)) != 0ul
                           ? V9X_SPS_PROJECT : 0ul, coords);
        return 1;

    case V9X_PS11_TEXCOORD:
        v9x_sps_mov(gen, v9x_sps_temp(reg, 0x7ul) | V9X_SPS_SATURATE, coords);
        v9x_sps_mov(gen, v9x_sps_temp(reg, 0x8ul), V9X_SPS_ONE);
        return 1;

    case V9X_PS11_TEXKILL:
        /* 1.1 asks x, y and z alone; w is given a value that passes. */
        v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_WORK, 0x7ul), coords);
        v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_WORK, 0x8ul), V9X_SPS_ONE);
        v9x_sps_op(gen, V9X_SPS_TEXKILL, 0ul,
                   v9x_sps_temp(V9X_SPS_R_WORK, 0xful), 0ul, 0ul, 0ul);
        return 1;

    case V9X_PS11_TEXBEM:
    case V9X_PS11_TEXBEML:
        v9x_sps_bump(gen, desc, inst);
        return 1;

    case V9X_PS11_TEXM3X3PAD:
        v9x_sps_row(gen, inst, *pads & 1ul);
        ++*pads;
        return 1;

    default:
        v9x_sps_row(gen, inst, 2ul);
        *pads = 0ul;
        if (((desc->cube | desc->unbound) & (1ul << stage)) == 0ul) {
            return 0;
        }
        at = inst->op == V9X_PS11_TEXM3X3TEX
                 ? v9x_sps_from(V9X_SPS_R_DOTS, V9X_SPS_XYZW)
                 : v9x_sps_reflect(gen, inst);
        v9x_sps_lookup(gen, desc, stage, 0ul, at);
        return 1;
    }
}

/* The inputs and samplers the stream reads, and a zero in every register
 * 1.1 lets a program read before writing it. */
static void v9x_sps_prologue(V9X_SPS_GEN *gen, const V9X_PS11_PROGRAM *program,
                             const V9X_D3D_SVGA_PS_DESC *desc)
{
    v9x_u32 inputs = program->inputs | (desc->fog != 0ul ? 2ul : 0ul);
    v9x_u32 zero = v9x_sps_src(V9X_SPS_FILE_CONST, V9X_D3D_SVGA_PS_C_EMPTY,
                               V9X_SPS_X);
    v9x_u32 loaded = 0ul;
    v9x_u32 at;

    for (at = 0ul; at < 2ul; ++at) {
        if ((inputs & (1ul << at)) != 0ul) {
            v9x_sps_declare(gen, 0ul,
                            v9x_sps_dst(V9X_SPS_FILE_INPUT, at, 0xful));
        }
    }
    for (at = 0ul; at < V9X_PS11_MAX_TEXTURE; ++at) {
        if ((program->coords & (1ul << at)) != 0ul) {
            v9x_sps_declare(gen, 0ul,
                            v9x_sps_dst(V9X_SPS_FILE_TEXTURE, at, 0xful));
        }
    }
    for (at = 0ul; at < V9X_PS11_MAX_TEXTURE; ++at) {
        if ((program->samples & ~desc->unbound & (1ul << at)) != 0ul) {
            v9x_sps_declare(gen,
                            (desc->cube & (1ul << at)) != 0ul
                                ? V9X_SPS_DCL_CUBE : V9X_SPS_DCL_2D,
                            v9x_sps_dst(V9X_SPS_FILE_SAMPLER, at, 0xful));
        }
    }

    for (at = 0ul; at < program->count; ++at) {
        const V9X_PS11_INST *inst = &program->inst[at];

        if (V9X_PS11_IS_TEXTURE(inst->op) && inst->op != V9X_PS11_TEXKILL &&
            inst->op != V9X_PS11_TEXM3X3PAD) {
            loaded |= 1ul << inst->dst_reg;
        }
    }
    v9x_sps_mov(gen, v9x_sps_temp(0ul, 0xful), zero);
    v9x_sps_mov(gen, v9x_sps_temp(1ul, 0xful), zero);
    for (at = 0ul; at < V9X_PS11_MAX_TEXTURE; ++at) {
        if ((loaded & (1ul << at)) == 0ul) {
            v9x_sps_mov(gen, v9x_sps_temp(V9X_SPS_R_TEXTURE + at, 0xful),
                        zero);
        }
    }
}

v9x_u32 v9x_d3d_svga_ps_build(v9x_u32 *words, v9x_u32 capacity,
                              const V9X_PS11_PROGRAM *program,
                              const V9X_D3D_SVGA_PS_DESC *desc)
{
    V9X_SPS_GEN gen;
    v9x_u32 pads = 0ul;
    v9x_u32 at;

    gen.words = words;
    gen.capacity = capacity;
    gen.count = 0ul;
    gen.arithmetic = 0ul;
    gen.wide = 0ul;
    gen.overflow = 0;

    v9x_sps_put(&gen, V9X_SPS_VERSION_2_0);
    v9x_sps_prologue(&gen, program, desc);
    for (at = 0ul; at < program->count; ++at) {
        const V9X_PS11_INST *inst = &program->inst[at];
        const V9X_PS11_INST *next = inst + 1;

        if (inst->op == V9X_PS11_NOP) {
            continue;
        }
        if (V9X_PS11_IS_TEXTURE(inst->op)) {
            if (!v9x_sps_texture(&gen, desc, inst, &pads)) {
                return 0ul;
            }
            continue;
        }
        if (at + 1ul < program->count && next->coissue != 0u) {
            /* Both of a pair read before either writes. */
            v9x_sps_arithmetic(&gen, inst, V9X_SPS_R_FIRST);
            v9x_sps_arithmetic(&gen, next, v9x_sps_target(next));
            v9x_sps_mov(&gen,
                        v9x_sps_temp(v9x_sps_target(inst), inst->dst_mask),
                        v9x_sps_from(V9X_SPS_R_FIRST, V9X_SPS_XYZW));
            ++at;
            continue;
        }
        v9x_sps_arithmetic(&gen, inst, v9x_sps_target(inst));
    }

    if (desc->fog != 0ul) {
        v9x_sps_mov(&gen, v9x_sps_temp(0ul, 0xful) | V9X_SPS_SATURATE,
                    v9x_sps_from(0ul, V9X_SPS_XYZW));
        v9x_sps_op(&gen, V9X_SPS_LRP, 3ul,
                   v9x_sps_temp(V9X_SPS_R_WORK, 0x7ul),
                   v9x_sps_src(V9X_SPS_FILE_INPUT, 1ul, V9X_SPS_W),
                   v9x_sps_from(0ul, V9X_SPS_XYZW),
                   v9x_sps_src(V9X_SPS_FILE_CONST, V9X_D3D_SVGA_PS_C_FOG,
                               V9X_SPS_XYZW));
        v9x_sps_mov(&gen, v9x_sps_temp(0ul, 0x7ul),
                    v9x_sps_from(V9X_SPS_R_WORK, V9X_SPS_XYZW));
    }
    v9x_sps_mov(&gen, v9x_sps_dst(V9X_SPS_FILE_COLOR, 0ul, 0xful),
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

static v9x_u32 v9x_sps_bits(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;

    convert.value = value;
    return convert.bits;
}

/* A constant's bits held to [-1, 1], where 1.1 keeps them. On the bits, as
 * a NaN must come out as a number: -1, the interpreter's answer. */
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

void v9x_d3d_svga_ps_constants(const V9X_PS11_PROGRAM *program,
                               const V9X_PS11_ENV *env, v9x_u32 fog_color,
                               v9x_u32 *values)
{
    v9x_u32 *at;
    v9x_u32 reg;
    v9x_u32 c;

    for (reg = 0ul; reg < 8ul; ++reg) {
        for (c = 0ul; c < 4ul; ++c) {
            values[reg * 4ul + c] = v9x_sps_clamp(
                (program->def_mask & (1ul << reg)) != 0ul
                    ? program->def[reg][c] : v9x_sps_bits(env->c[reg][c]));
        }
    }
    at = values + V9X_D3D_SVGA_PS_C_NUMBERS * 4u;
    at[0] = v9x_sps_bits(0.5f);
    at[1] = v9x_sps_bits(1.0f);
    at[2] = v9x_sps_bits(2.0f);
    at[3] = v9x_sps_bits(4.0f);
    at = values + V9X_D3D_SVGA_PS_C_EMPTY * 4u;
    at[0] = 0ul;
    at[1] = 0ul;
    at[2] = 0ul;
    at[3] = v9x_sps_bits(1.0f);
    for (reg = 0ul; reg < V9X_PS11_MAX_TEXTURE; ++reg) {
        at = values + (V9X_D3D_SVGA_PS_C_BUMP_U + reg) * 4ul;
        at[0] = v9x_sps_bits(env->bump[reg][0]);
        at[1] = v9x_sps_bits(env->bump[reg][1]);
        at[2] = 0ul;
        at[3] = 0ul;
        at = values + (V9X_D3D_SVGA_PS_C_BUMP_V + reg) * 4ul;
        at[0] = v9x_sps_bits(env->bump[reg][2]);
        at[1] = v9x_sps_bits(env->bump[reg][3]);
        at[2] = v9x_sps_bits(env->luminance[reg][0]);
        at[3] = v9x_sps_bits(env->luminance[reg][1]);
    }
    at = values + V9X_D3D_SVGA_PS_C_FOG * 4u;
    for (c = 0ul; c < 3ul; ++c) {
        at[c] = v9x_sps_bits(
            (float)(long)((fog_color >> (16u - 8u * (unsigned)c)) & 0xfful) /
            255.0f);
    }
    at[3] = v9x_sps_bits(1.0f);
}
