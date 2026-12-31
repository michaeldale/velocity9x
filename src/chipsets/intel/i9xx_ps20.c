/*
 * Pixel shaders 2.0 as Gen3 fragment programs. See velocity9x\i9xx_ps20.h
 * for what the program expects, and docs\plans\gen3-ps20-pixel-shaders.md
 * for the mapping this follows.
 *
 * The rules are the shared reference interpreter's (d3d_shader9_ref.c),
 * as the GCN lowering (vi_ps20.c) keeps them. ps_2_0 maps nearly one to
 * one: an instruction becomes one fragment-program instruction except
 * where the fragment program is narrower:
 *
 *   - it reads one constant register an instruction, so a second is
 *     moved to R12 or R13 first;
 *   - its texture address is a register unswizzled and un-negated, so a
 *     swizzled or negated one is moved to R14 first;
 *   - its texture result has no write mask, so a masked result goes to
 *     R15 and is moved under the mask;
 *   - rsq and log take |x| (their reference pages), which the fragment
 *     program does not say it does, so the operand is max(x, -x) in R15
 *     first;
 *   - TEXKILL tests all four channels and texkill x, y and z, so w is
 *     moved to one first (into R14);
 *   - a register written in part before any whole write reads zero in
 *     its other channels (the interpreter starts every register at
 *     zero), and the encoder refuses to read an R register nothing wrote,
 *     so it is cleared first.
 */
#include "velocity9x/i9xx_fs.h"
#include "velocity9x/i9xx_ps20.h"

#define V9X_I9XX_PS20_R_SHADER   12ul   /* r0-r11 */
#define V9X_I9XX_PS20_R_CONST    12ul   /* R12, R13 */
#define V9X_I9XX_PS20_R_ADDRESS  14ul
#define V9X_I9XX_PS20_R_WORK     15ul
#define V9X_I9XX_PS20_T_COLOUR   8ul    /* v0 is T8, v1 T9 */
#define V9X_I9XX_PS20_T_SETS     8ul
#define V9X_I9XX_PS20_SAMPLERS   16ul
#define V9X_I9XX_PS20_IDENTITY   0xe4u  /* .xyzw */
#define V9X_I9XX_PS20_NO_CONST   0xfffffffful

/* dcl's texture types (shader9.h). */
#define V9X_I9XX_PS20_TYPE_2D     2ul
#define V9X_I9XX_PS20_TYPE_CUBE   3ul
#define V9X_I9XX_PS20_TYPE_VOLUME 4ul

/* The expansions' own temporaries (G3): U0-U2 for the working values,
 * U0 an oDepth result before it is replicated. A U register "does not
 * retain its value between phases"; no expansion has a texture
 * instruction inside it. */
#define V9X_I9XX_PS20_U0        0ul
#define V9X_I9XX_PS20_U1        1ul
#define V9X_I9XX_PS20_U2        2ul
#define V9X_I9XX_PS20_U_DEPTH   0ul
#define V9X_I9XX_PS20_NO_UNIT   0xfffffffful

/* 1.1-1.4 (G3b): 1.1 to 1.3's texture registers t0-t3, the pad rows
 * of texm3x2 and texm3x3 (x, y; z the third row), and a co-issued
 * pair's first result until the second has read its sources. */
#define V9X_I9XX_PS20_R_TR      6ul
#define V9X_I9XX_PS20_R_PAD     10ul
#define V9X_I9XX_PS20_R_HOLD    11ul
/* A 1.x arithmetic result until it is stored: R14, which only the texture
 * instructions use besides, each for itself. Not a U register: the three
 * hold the sources' modifiers, and there is no fourth (i9xx_fs.h). */
#define V9X_I9XX_PS20_R_RESULT  14ul
#define V9X_I9XX_PS20_STAGES    8ul

typedef struct v9x_i9xx_ps20_gen {
    struct v9x_i9xx_fs fs;
    const V9X_SM_PROGRAM *program;
    const struct v9x_i9xx_ps20_desc *desc;
    v9x_u32 defined;        /* bit n: Rn holds a value in every channel */
    v9x_u32 units;          /* texture units given out so far          */
    v9x_u32 unit_of[V9X_I9XX_PS20_SAMPLERS];
    v9x_u32 unit_sampler[V9X_I9XX_PS20_UNITS];
    v9x_u32 ps14;           /* a 1.4 program: t# are coordinates       */
    v9x_u32 pads;           /* texm3x2/3x3 pad rows so far             */
    v9x_u32 hold;           /* the result goes to R11 (a pair's first) */
    v9x_u32 samplers;       /* bit s: sampler s is read                */
    /* With desc's fog: its set, its constant, and the temporary a 2.0
     * shader's oC0 waits in for it. */
    v9x_u32 fog_set;
    v9x_u32 fog_constant;
    v9x_u32 fog_colour;
    v9x_status failed;
} V9X_I9XX_PS20_GEN;

typedef union v9x_i9xx_ps20_float {
    float f;
    v9x_u32 bits;
} V9X_I9XX_PS20_FLOAT;

void v9x_i9xx_ps20_constants(const V9X_SM_PROGRAM *program,
                             const float (*app)[4],
                             const V9X_SM_STAGES *stages, float max1x,
                             v9x_u32 out[V9X_I9XX_PS20_CONSTANTS * 4u])
{
    V9X_I9XX_PS20_FLOAT u;
    v9x_u32 k;
    v9x_u32 c;
    v9x_u32 i;

    for (k = 0ul; k < V9X_I9XX_PS20_CONSTANTS; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            u.f = app[k][c];
            out[4ul * k + c] = u.bits;
        }
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op != V9X_SM_OP_DEF ||
            inst->dst.index >= V9X_I9XX_PS20_CONSTANTS) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            out[4ul * inst->dst.index + c] = inst->imm[c];
        }
    }
    if (program->major != 1ul) {
        return;
    }

    /* 1.x (G3b): c0-c7 held to [-1, 1] where they are read, which for a
     * register nothing writes is here; then the lowering's own. */
    for (k = 0ul; k < V9X_I9XX_PS20_C1X_BUMP; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            u.bits = out[4ul * k + c];
            if (!(u.f > -1.0f)) {
                u.f = -1.0f;
            } else if (u.f > 1.0f) {
                u.f = 1.0f;
            }
            out[4ul * k + c] = u.bits;
        }
    }
    for (k = 0ul; k < 8ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            u.f = stages != 0 ? stages->bump[k][c] : 0.0f;
            out[4ul * (V9X_I9XX_PS20_C1X_BUMP + k) + c] = u.bits;
        }
        for (c = 0ul; c < 4ul; ++c) {
            u.f = stages != 0 && c < 2ul ? stages->luminance[k][c] : 0.0f;
            if (V9X_I9XX_PS20_C1X_LUMINANCE + k < V9X_I9XX_PS20_CONSTANTS) {
                out[4ul * (V9X_I9XX_PS20_C1X_LUMINANCE + k) + c] = u.bits;
            }
        }
    }
    k = 4ul * V9X_I9XX_PS20_C1X_FIXED;
    u.f = 0.5f;   out[k + 0ul] = u.bits;
    u.f = 2.0f;   out[k + 1ul] = u.bits;
    u.f = 4.0f;   out[k + 2ul] = u.bits;
    u.f = 8.0f;   out[k + 3ul] = u.bits;
    k = 4ul * V9X_I9XX_PS20_C1X_FIXED2;
    u.f = 0.25f;  out[k + 0ul] = u.bits;
    u.f = 0.125f; out[k + 1ul] = u.bits;
    u.f = max1x;  out[k + 2ul] = u.bits;
    u.f = -max1x; out[k + 3ul] = u.bits;
}

/* ------------------------------------------------------------------ */
/* Operands                                                            */
/* ------------------------------------------------------------------ */

static v9x_u32 v9x_i9xx_ps20_r(v9x_u32 nr)
{
    return V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_R, nr);
}

static v9x_u32 v9x_i9xx_ps20_u(v9x_u32 nr)
{
    return V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_U, nr);
}

/* src's channels reselected: each argument one of src's own (X to W). */
static v9x_u32 v9x_i9xx_ps20_sw(v9x_u32 src, v9x_u32 x, v9x_u32 y,
                                v9x_u32 z, v9x_u32 w)
{
    return v9x_i9xx_fs_swizzle(src, x, y, z, w);
}

/* Zero in every channel, read through C0 (always readable, unlike an R
 * register nothing has written) so the encoder takes it. A move of it
 * reads one constant, so it never needs a spill. */
static v9x_u32 v9x_i9xx_ps20_zero(void)
{
    return v9x_i9xx_fs_swizzle(
        V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_CONST, 0ul),
        V9X_I9XX_FS_SEL_ZERO, V9X_I9XX_FS_SEL_ZERO, V9X_I9XX_FS_SEL_ZERO,
        V9X_I9XX_FS_SEL_ZERO);
}

/* (0, 0, 0, 1), the same way: what a sampler with no texture reads. */
static v9x_u32 v9x_i9xx_ps20_unbound_texel(void)
{
    return v9x_i9xx_fs_swizzle(
        V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_CONST, 0ul),
        V9X_I9XX_FS_SEL_ZERO, V9X_I9XX_FS_SEL_ZERO, V9X_I9XX_FS_SEL_ZERO,
        V9X_I9XX_FS_SEL_ONE);
}

/* Whether D3D sampler s, below 16, has no texture. */
static int v9x_i9xx_ps20_unbound(const V9X_I9XX_PS20_GEN *g, v9x_u32 s)
{
    return (g->desc->unbound & (1ul << s)) != 0ul;
}

static void v9x_i9xx_ps20_fail(V9X_I9XX_PS20_GEN *g, v9x_status status)
{
    if (g->failed == V9X_STATUS_OK) {
        g->failed = status;
    }
}

/* The fragment-program register a shader source names, unswizzled, or
 * 0xffffffff for one this does not lower. */
static v9x_u32 v9x_i9xx_ps20_base(const V9X_SM_REG *reg)
{
    switch (reg->file) {
    case V9X_SM_FILE_TEMP:
        if (reg->index < V9X_I9XX_PS20_R_SHADER) {
            return V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_R, reg->index);
        }
        break;
    case V9X_SM_FILE_INPUT:
        if (reg->index < 2u) {
            return V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_T,
                                   V9X_I9XX_PS20_T_COLOUR + reg->index);
        }
        break;
    case V9X_SM_FILE_TEXTURE:
        if (reg->index < V9X_I9XX_PS20_T_SETS) {
            return V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_T, reg->index);
        }
        break;
    case V9X_SM_FILE_CONST:
        if (reg->index < V9X_I9XX_PS20_CONSTANTS) {
            return V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_CONST, reg->index);
        }
        break;
    default:
        break;
    }
    return 0xfffffffful;
}

/* A shader source as an encoder source: its register, its swizzle (two
 * bits a channel, x in 1:0) and a negate. Any other modifier, and a
 * relative index, are not ps_2_0's and are refused. */
static v9x_u32 v9x_i9xx_ps20_source(V9X_I9XX_PS20_GEN *g,
                                    const V9X_SM_REG *reg)
{
    v9x_u32 base = v9x_i9xx_ps20_base(reg);
    v9x_u32 src;

    if (base == 0xfffffffful || reg->rel != 0u ||
        (reg->mod != V9X_SM_SRC_NONE && reg->mod != V9X_SM_SRC_NEG)) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return v9x_i9xx_ps20_r(0ul);
    }
    if (reg->file == V9X_SM_FILE_TEMP &&
        (g->defined & (1ul << reg->index)) == 0ul) {
        /* Read before any write: the validator should refuse it; the
         * interpreter reads zero. */
        v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                        reg->index, V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                        v9x_i9xx_ps20_zero(), 0ul, 0ul);
        g->defined |= 1ul << reg->index;
    }
    src = v9x_i9xx_fs_swizzle(base, reg->swizzle & 3u,
                              (reg->swizzle >> 2) & 3u,
                              (reg->swizzle >> 4) & 3u,
                              (reg->swizzle >> 6) & 3u);
    if (reg->mod == V9X_SM_SRC_NEG) {
        src = v9x_i9xx_fs_negate(src, V9X_I9XX_FS_MASK_XYZW);
    }
    return src;
}

/* src with every channel its x: a scalar operand, as rcp, rsq, exp, log
 * and dp2add's third take one. */
static v9x_u32 v9x_i9xx_ps20_rep_x(v9x_u32 src)
{
    return v9x_i9xx_fs_swizzle(src, V9X_I9XX_FS_SEL_X, V9X_I9XX_FS_SEL_X,
                               V9X_I9XX_FS_SEL_X, V9X_I9XX_FS_SEL_X);
}

static v9x_u32 v9x_i9xx_ps20_operands(v9x_u32 opcode)
{
    if (opcode == V9X_I9XX_FS_A0_MAD || opcode == V9X_I9XX_FS_A0_CMP ||
        opcode == V9X_I9XX_FS_A0_DP2ADD) {
        return 3ul;
    }
    if (opcode == V9X_I9XX_FS_A0_MOV || opcode == V9X_I9XX_FS_A0_RCP ||
        opcode == V9X_I9XX_FS_A0_RSQ || opcode == V9X_I9XX_FS_A0_EXP ||
        opcode == V9X_I9XX_FS_A0_LOG || opcode == V9X_I9XX_FS_A0_FRC) {
        return 1ul;
    }
    return 2ul;
}

/*
 * An arithmetic instruction through the encoder. A source reading a
 * second or third constant register is moved into R12 or R13 first: the
 * instruction may read one.
 */
static void v9x_i9xx_ps20_emit(V9X_I9XX_PS20_GEN *g, v9x_u32 opcode,
                               v9x_u32 dest_type, v9x_u32 dest_nr,
                               v9x_u32 mask, v9x_u32 saturate,
                               v9x_u32 src0, v9x_u32 src1, v9x_u32 src2)
{
    v9x_u32 srcs[3];
    v9x_u32 operands = v9x_i9xx_ps20_operands(opcode);
    v9x_u32 first = V9X_I9XX_PS20_NO_CONST;
    v9x_u32 spilled = 0ul;
    v9x_u32 index;

    srcs[0] = src0;
    srcs[1] = src1;
    srcs[2] = src2;
    for (index = 0ul; index < operands; ++index) {
        v9x_u32 type = (srcs[index] >> V9X_I9XX_FS_SRC_TYPE_SHIFT) & 7ul;
        v9x_u32 nr = srcs[index] & V9X_I9XX_FS_SRC_NR_MASK;
        v9x_u32 temp;

        if (type != V9X_I9XX_FS_REG_TYPE_CONST) {
            continue;
        }
        if (first == V9X_I9XX_PS20_NO_CONST || first == nr) {
            first = nr;
            continue;
        }
        /* The whole register moves, then the source's own swizzle and
         * negate read it there. */
        temp = V9X_I9XX_PS20_R_CONST + spilled;
        ++spilled;
        v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                        temp, V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                        V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_CONST, nr),
                        0ul, 0ul);
        srcs[index] = (srcs[index] &
                       ~(V9X_I9XX_FS_SRC_NR_MASK |
                         (7ul << V9X_I9XX_FS_SRC_TYPE_SHIFT))) |
                      temp |
                      (V9X_I9XX_FS_REG_TYPE_R << V9X_I9XX_FS_SRC_TYPE_SHIFT);
    }
    v9x_i9xx_fs_alu(&g->fs, opcode, dest_type, dest_nr, mask, saturate,
                    srcs[0], srcs[1], srcs[2]);
}

/* The destination of an instruction as a type, number and mask; a
 * partial first write of r# clears it first. 0 for one this does not
 * lower (oDepth, until G3). */
static int v9x_i9xx_ps20_dest(V9X_I9XX_PS20_GEN *g, const V9X_SM_REG *dst,
                              v9x_u32 *type, v9x_u32 *nr)
{
    int fogged = g->desc->fog != 0ul && dst->file == V9X_SM_FILE_COLOROUT &&
                 dst->index == 0u;

    if (fogged || (dst->file == V9X_SM_FILE_TEMP &&
                   dst->index < V9X_I9XX_PS20_R_SHADER)) {
        v9x_u32 to = fogged ? g->fog_colour : dst->index;

        if ((g->defined & (1ul << to)) == 0ul &&
            dst->mask != V9X_I9XX_FS_MASK_XYZW) {
            v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV,
                            V9X_I9XX_FS_REG_TYPE_R, to,
                            V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                            v9x_i9xx_ps20_zero(), 0ul, 0ul);
        }
        g->defined |= 1ul << to;
        *type = V9X_I9XX_FS_REG_TYPE_R;
        *nr = to;
        return 1;
    }
    if (dst->file == V9X_SM_FILE_COLOROUT && dst->index == 0u) {
        *type = V9X_I9XX_FS_REG_TYPE_OC;
        *nr = 0ul;
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Instructions                                                        */
/* ------------------------------------------------------------------ */

/* The fragment-program opcode for a one-instruction arithmetic op, or 0. */
static v9x_u32 v9x_i9xx_ps20_alu_opcode(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_MOV:    return V9X_I9XX_FS_A0_MOV;
    case V9X_SM_OP_ADD:    return V9X_I9XX_FS_A0_ADD;
    case V9X_SM_OP_SUB:    return V9X_I9XX_FS_A0_ADD;
    case V9X_SM_OP_MAD:    return V9X_I9XX_FS_A0_MAD;
    case V9X_SM_OP_MUL:    return V9X_I9XX_FS_A0_MUL;
    case V9X_SM_OP_RCP:    return V9X_I9XX_FS_A0_RCP;
    case V9X_SM_OP_RSQ:    return V9X_I9XX_FS_A0_RSQ;
    case V9X_SM_OP_DP3:    return V9X_I9XX_FS_A0_DP3;
    case V9X_SM_OP_DP4:    return V9X_I9XX_FS_A0_DP4;
    case V9X_SM_OP_MIN:    return V9X_I9XX_FS_A0_MIN;
    case V9X_SM_OP_MAX:    return V9X_I9XX_FS_A0_MAX;
    case V9X_SM_OP_SLT:    return V9X_I9XX_FS_A0_SLT;
    case V9X_SM_OP_SGE:    return V9X_I9XX_FS_A0_SGE;
    case V9X_SM_OP_EXP:    return V9X_I9XX_FS_A0_EXP;
    case V9X_SM_OP_LOG:    return V9X_I9XX_FS_A0_LOG;
    case V9X_SM_OP_FRC:    return V9X_I9XX_FS_A0_FRC;
    case V9X_SM_OP_CMP:    return V9X_I9XX_FS_A0_CMP;
    case V9X_SM_OP_DP2ADD: return V9X_I9XX_FS_A0_DP2ADD;
    case V9X_SM_OP_ABS:    return V9X_I9XX_FS_A0_MAX;
    default:               return 0ul;
    }
}

/* |x| of src's own x, replicated, into R15: rsq and log's operand. */
static v9x_u32 v9x_i9xx_ps20_abs_x(V9X_I9XX_PS20_GEN *g, v9x_u32 src)
{
    v9x_u32 x = v9x_i9xx_ps20_rep_x(src);

    v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MAX, V9X_I9XX_FS_REG_TYPE_R,
                       V9X_I9XX_PS20_R_WORK, V9X_I9XX_FS_MASK_XYZW,
                       V9X_FALSE, x,
                       v9x_i9xx_fs_negate(x, V9X_I9XX_FS_MASK_XYZW), 0ul);
    /* Replicated, as the scalar opcodes' source must be. */
    return v9x_i9xx_ps20_rep_x(v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_WORK));
}

/*
 * The last instruction of a lowering, into the shader's destination under
 * its mask and _sat. oDepth (G3) takes the result's x (the interpreter's
 * rule): the instruction goes to U0, and U0.x to every channel of OD,
 * since which channel the hardware takes the depth from is not settled
 * here.
 */
static void v9x_i9xx_ps20_final(V9X_I9XX_PS20_GEN *g,
                                const V9X_SM_INST *inst, v9x_u32 opcode,
                                v9x_u32 saturate, v9x_u32 src0,
                                v9x_u32 src1, v9x_u32 src2)
{
    v9x_u32 type;
    v9x_u32 nr;

    if (inst->dst.file == V9X_SM_FILE_DEPTHOUT && inst->dst.index == 0u) {
        v9x_i9xx_ps20_emit(g, opcode, V9X_I9XX_FS_REG_TYPE_U,
                           V9X_I9XX_PS20_U_DEPTH, V9X_I9XX_FS_MASK_XYZW,
                           V9X_FALSE, src0, src1, src2);
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_OD,
                           0ul, V9X_I9XX_FS_MASK_XYZW, saturate,
                           v9x_i9xx_ps20_rep_x(
                               v9x_i9xx_ps20_u(V9X_I9XX_PS20_U_DEPTH)),
                           0ul, 0ul);
        return;
    }
    if (!v9x_i9xx_ps20_dest(g, &inst->dst, &type, &nr)) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    v9x_i9xx_ps20_emit(g, opcode, type, nr, inst->dst.mask, saturate, src0,
                       src1, src2);
}

static void v9x_i9xx_ps20_arith(V9X_I9XX_PS20_GEN *g,
                                const V9X_SM_INST *inst)
{
    v9x_u32 opcode = v9x_i9xx_ps20_alu_opcode(inst->op);
    v9x_u32 operands = v9x_i9xx_ps20_operands(opcode);
    v9x_u32 srcs[3];
    v9x_u32 saturate = (inst->dst.mod & V9X_SM_DST_SAT) != 0u
                           ? V9X_TRUE : V9X_FALSE;
    v9x_u32 k;

    srcs[0] = 0ul;
    srcs[1] = 0ul;
    srcs[2] = 0ul;
    if (inst->dst.shift != 0u) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    for (k = 0ul; k < operands && k < inst->sources; ++k) {
        srcs[k] = v9x_i9xx_ps20_source(g, &inst->src[k]);
    }
    switch (inst->op) {
    case V9X_SM_OP_SUB:
        srcs[1] = v9x_i9xx_fs_negate(srcs[1], V9X_I9XX_FS_MASK_XYZW);
        break;
    case V9X_SM_OP_ABS:
        srcs[1] = v9x_i9xx_fs_negate(srcs[0], V9X_I9XX_FS_MASK_XYZW);
        break;
    case V9X_SM_OP_RCP:
    case V9X_SM_OP_EXP:
        srcs[0] = v9x_i9xx_ps20_rep_x(srcs[0]);
        break;
    case V9X_SM_OP_RSQ:
    case V9X_SM_OP_LOG:
        srcs[0] = v9x_i9xx_ps20_abs_x(g, srcs[0]);
        break;
    case V9X_SM_OP_DP2ADD:
        srcs[2] = v9x_i9xx_ps20_rep_x(srcs[2]);
        break;
    default:
        break;
    }
    v9x_i9xx_ps20_final(g, inst, opcode, saturate, srcs[0], srcs[1],
                        srcs[2]);
}

/* ------------------------------------------------------------------ */
/* Expansions (G3)                                                     */
/* ------------------------------------------------------------------ */

static v9x_u32 v9x_i9xx_ps20_sat(const V9X_SM_INST *inst)
{
    return (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? V9X_TRUE : V9X_FALSE;
}

/* An instruction's sources as encoder sources, for an expansion. */
static void v9x_i9xx_ps20_sources(V9X_I9XX_PS20_GEN *g,
                                  const V9X_SM_INST *inst, v9x_u32 *srcs)
{
    v9x_u32 k;

    for (k = 0ul; k < 3ul; ++k) {
        srcs[k] = k < inst->sources ? v9x_i9xx_ps20_source(g, &inst->src[k])
                                    : 0ul;
    }
}

static void v9x_i9xx_ps20_u_op(V9X_I9XX_PS20_GEN *g, v9x_u32 opcode,
                               v9x_u32 u, v9x_u32 mask, v9x_u32 src0,
                               v9x_u32 src1, v9x_u32 src2)
{
    v9x_i9xx_ps20_emit(g, opcode, V9X_I9XX_FS_REG_TYPE_U, u, mask,
                       V9X_FALSE, src0, src1, src2);
}

/* The same into R nr. */
static void v9x_i9xx_ps20_r_op(V9X_I9XX_PS20_GEN *g, v9x_u32 opcode,
                               v9x_u32 nr, v9x_u32 mask, v9x_u32 src0,
                               v9x_u32 src1, v9x_u32 src2)
{
    v9x_i9xx_ps20_emit(g, opcode, V9X_I9XX_FS_REG_TYPE_R, nr, mask,
                       V9X_FALSE, src0, src1, src2);
}

/* lrp page: src0 src1 + (1 - src0) src2 = src0 (src1 - src2) + src2. */
static void v9x_i9xx_ps20_lrp(V9X_I9XX_PS20_GEN *g, const V9X_SM_INST *inst,
                              v9x_u32 saturate)
{
    v9x_u32 s[3];

    v9x_i9xx_ps20_sources(g, inst, s);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_ADD, V9X_I9XX_PS20_U0,
                       V9X_I9XX_FS_MASK_XYZW, s[1],
                       v9x_i9xx_fs_negate(s[2], V9X_I9XX_FS_MASK_XYZW), 0ul);
    v9x_i9xx_ps20_final(g, inst, V9X_I9XX_FS_A0_MAD, saturate, s[0],
                        v9x_i9xx_ps20_u(V9X_I9XX_PS20_U0), s[2]);
}

/* pow page: |src0|^src1, as 2^(src1 log2 |src0|). */
static void v9x_i9xx_ps20_pow(V9X_I9XX_PS20_GEN *g, const V9X_SM_INST *inst,
                              v9x_u32 saturate)
{
    v9x_u32 s[3];
    v9x_u32 x;
    v9x_u32 u0 = v9x_i9xx_ps20_rep_x(v9x_i9xx_ps20_u(V9X_I9XX_PS20_U0));

    v9x_i9xx_ps20_sources(g, inst, s);
    x = v9x_i9xx_ps20_rep_x(s[0]);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MAX, V9X_I9XX_PS20_U0,
                       V9X_I9XX_FS_MASK_XYZW, x,
                       v9x_i9xx_fs_negate(x, V9X_I9XX_FS_MASK_XYZW), 0ul);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_LOG, V9X_I9XX_PS20_U0,
                       V9X_I9XX_FS_MASK_XYZW, u0, 0ul, 0ul);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_PS20_U0,
                       V9X_I9XX_FS_MASK_XYZW, u0,
                       v9x_i9xx_ps20_rep_x(s[1]), 0ul);
    v9x_i9xx_ps20_final(g, inst, V9X_I9XX_FS_A0_EXP, saturate, u0, 0ul,
                        0ul);
}

/* nrm page: all four channels by 1 / sqrt(x^2 + y^2 + z^2). */
static void v9x_i9xx_ps20_nrm(V9X_I9XX_PS20_GEN *g, const V9X_SM_INST *inst,
                              v9x_u32 saturate)
{
    v9x_u32 s[3];
    v9x_u32 u0 = v9x_i9xx_ps20_rep_x(v9x_i9xx_ps20_u(V9X_I9XX_PS20_U0));

    v9x_i9xx_ps20_sources(g, inst, s);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_DP3, V9X_I9XX_PS20_U0,
                       V9X_I9XX_FS_MASK_XYZW, s[0], s[0], 0ul);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_RSQ, V9X_I9XX_PS20_U0,
                       V9X_I9XX_FS_MASK_XYZW, u0, 0ul, 0ul);
    v9x_i9xx_ps20_final(g, inst, V9X_I9XX_FS_A0_MUL, saturate, s[0], u0,
                        0ul);
}

/* crs page: the right-handed cross of x, y and z, a.yzx b.zxy -
 * a.zxy b.yzx; w is not written, so a mask with w is refused. */
static void v9x_i9xx_ps20_crs(V9X_I9XX_PS20_GEN *g, const V9X_SM_INST *inst,
                              v9x_u32 saturate)
{
    v9x_u32 s[3];

    if ((inst->dst.mask & V9X_I9XX_FS_MASK_W) != 0u) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    v9x_i9xx_ps20_sources(g, inst, s);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_PS20_U0,
                       V9X_I9XX_FS_MASK_XYZW,
                       v9x_i9xx_ps20_sw(s[0], V9X_I9XX_FS_SEL_Z,
                                        V9X_I9XX_FS_SEL_X, V9X_I9XX_FS_SEL_Y,
                                        V9X_I9XX_FS_SEL_W),
                       v9x_i9xx_ps20_sw(s[1], V9X_I9XX_FS_SEL_Y,
                                        V9X_I9XX_FS_SEL_Z, V9X_I9XX_FS_SEL_X,
                                        V9X_I9XX_FS_SEL_W), 0ul);
    v9x_i9xx_ps20_final(g, inst, V9X_I9XX_FS_A0_MAD, saturate,
                        v9x_i9xx_ps20_sw(s[0], V9X_I9XX_FS_SEL_Y,
                                         V9X_I9XX_FS_SEL_Z,
                                         V9X_I9XX_FS_SEL_X,
                                         V9X_I9XX_FS_SEL_W),
                        v9x_i9xx_ps20_sw(s[1], V9X_I9XX_FS_SEL_Z,
                                         V9X_I9XX_FS_SEL_X,
                                         V9X_I9XX_FS_SEL_Y,
                                         V9X_I9XX_FS_SEL_W),
                        v9x_i9xx_fs_negate(
                            v9x_i9xx_ps20_u(V9X_I9XX_PS20_U0),
                            V9X_I9XX_FS_MASK_XYZW));
}

/*
 * sincos page (ps_2_0): x the cosine and y the sine of src0's replicate,
 * in [-pi, pi], with Direct3D's D3DSINCOSCONST1 and 2 in src1 and src2.
 * Those are the half angle's Taylor coefficients: with h = x / 2,
 * src1 = (-1/645120, -1/46080, 1/384, 1/3840) and src2 = (-1/48, -1/8,
 * 1, 1/2), so
 *
 *   S = x (1/2 + x^2 (-1/48 + x^2 (1/3840 + x^2 (-1/645120)))) = sin h
 *   C = 1 + x^2 (-1/8 + x^2 (1/384 + x^2 (-1/46080)))         = cos h
 *
 * evaluated together in U1's x and y, then sin x = 2 S C and cos x =
 * C^2 - S^2. The series stops at h^7 and h^6: about 1e-3 at the ends of
 * the range, where the interpreter's is exact. A mask past x and y is
 * refused (the page writes those two only).
 */
static void v9x_i9xx_ps20_sincos(V9X_I9XX_PS20_GEN *g,
                                 const V9X_SM_INST *inst, v9x_u32 saturate)
{
    v9x_u32 s[3];
    v9x_u32 x;
    v9x_u32 u0 = v9x_i9xx_ps20_u(V9X_I9XX_PS20_U0);
    v9x_u32 u1 = v9x_i9xx_ps20_u(V9X_I9XX_PS20_U1);
    v9x_u32 u2 = v9x_i9xx_ps20_u(V9X_I9XX_PS20_U2);
    v9x_u32 xy = V9X_I9XX_FS_MASK_X | V9X_I9XX_FS_MASK_Y;

    if ((inst->dst.mask & ~xy) != 0u || inst->sources < 3u) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    v9x_i9xx_ps20_sources(g, inst, s);
    x = v9x_i9xx_ps20_rep_x(s[0]);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_PS20_U0,
                       V9X_I9XX_FS_MASK_XYZW, x, x, 0ul);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_PS20_U1, xy,
                       v9x_i9xx_ps20_rep_x(u0),
                       v9x_i9xx_ps20_sw(s[1], V9X_I9XX_FS_SEL_X,
                                        V9X_I9XX_FS_SEL_Y, V9X_I9XX_FS_SEL_X,
                                        V9X_I9XX_FS_SEL_Y),
                       v9x_i9xx_ps20_sw(s[1], V9X_I9XX_FS_SEL_W,
                                        V9X_I9XX_FS_SEL_Z, V9X_I9XX_FS_SEL_W,
                                        V9X_I9XX_FS_SEL_Z));
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_PS20_U1, xy,
                       v9x_i9xx_ps20_rep_x(u0), u1,
                       v9x_i9xx_ps20_sw(s[2], V9X_I9XX_FS_SEL_X,
                                        V9X_I9XX_FS_SEL_Y, V9X_I9XX_FS_SEL_X,
                                        V9X_I9XX_FS_SEL_Y));
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_PS20_U1, xy,
                       v9x_i9xx_ps20_rep_x(u0), u1,
                       v9x_i9xx_ps20_sw(s[2], V9X_I9XX_FS_SEL_W,
                                        V9X_I9XX_FS_SEL_Z, V9X_I9XX_FS_SEL_W,
                                        V9X_I9XX_FS_SEL_Z));
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_PS20_U1,
                       V9X_I9XX_FS_MASK_X, u1, x, 0ul);
    /* U2.y = 2 S C; U2.x = C^2 - S^2 (U0 now S^2). */
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_PS20_U2,
                       V9X_I9XX_FS_MASK_XYZW, v9x_i9xx_ps20_rep_x(u1),
                       v9x_i9xx_ps20_sw(u1, V9X_I9XX_FS_SEL_Y,
                                        V9X_I9XX_FS_SEL_Y, V9X_I9XX_FS_SEL_Y,
                                        V9X_I9XX_FS_SEL_Y), 0ul);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_ADD, V9X_I9XX_PS20_U2,
                       V9X_I9XX_FS_MASK_Y, u2, u2, 0ul);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_PS20_U0,
                       V9X_I9XX_FS_MASK_XYZW, v9x_i9xx_ps20_rep_x(u1),
                       v9x_i9xx_ps20_rep_x(u1), 0ul);
    v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_PS20_U2,
                       V9X_I9XX_FS_MASK_X,
                       v9x_i9xx_ps20_sw(u1, V9X_I9XX_FS_SEL_Y,
                                        V9X_I9XX_FS_SEL_Y, V9X_I9XX_FS_SEL_Y,
                                        V9X_I9XX_FS_SEL_Y),
                       v9x_i9xx_ps20_sw(u1, V9X_I9XX_FS_SEL_Y,
                                        V9X_I9XX_FS_SEL_Y, V9X_I9XX_FS_SEL_Y,
                                        V9X_I9XX_FS_SEL_Y),
                       v9x_i9xx_fs_negate(v9x_i9xx_ps20_rep_x(u0),
                                          V9X_I9XX_FS_MASK_XYZW));
    v9x_i9xx_ps20_final(g, inst, V9X_I9XX_FS_A0_MOV, saturate, u2, 0ul,
                        0ul);
}

/*
 * The matrix macros: a row a constant register from src1's on, dp4 for
 * m4x4 and m4x3, dp3 for m3x4, m3x3 and m3x2, row k into channel k. Into
 * U0 first and moved, so a destination that is also src0 is read whole
 * before it is written. A mask past the rows is refused.
 */
static void v9x_i9xx_ps20_matrix(V9X_I9XX_PS20_GEN *g,
                                 const V9X_SM_INST *inst, v9x_u32 saturate)
{
    v9x_u32 rows = inst->op == V9X_SM_OP_M4X4 ||
                   inst->op == V9X_SM_OP_M3X4 ? 4ul :
                   inst->op == V9X_SM_OP_M3X2 ? 2ul : 3ul;
    v9x_u32 opcode = inst->op == V9X_SM_OP_M4X4 ||
                     inst->op == V9X_SM_OP_M4X3 ? V9X_I9XX_FS_A0_DP4
                                                : V9X_I9XX_FS_A0_DP3;
    v9x_u32 a;
    v9x_u32 row;

    if ((inst->dst.mask & ~((1u << rows) - 1u)) != 0u ||
        inst->sources < 2u || inst->src[1].file != V9X_SM_FILE_CONST ||
        inst->src[1].index + rows > V9X_I9XX_PS20_CONSTANTS) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    a = v9x_i9xx_ps20_source(g, &inst->src[0]);
    for (row = 0ul; row < rows; ++row) {
        V9X_SM_REG line = inst->src[1];

        line.index = (v9x_u16)(line.index + row);
        v9x_i9xx_ps20_u_op(g, opcode, V9X_I9XX_PS20_U0, 1ul << row, a,
                           v9x_i9xx_ps20_source(g, &line), 0ul);
    }
    v9x_i9xx_ps20_final(g, inst, V9X_I9XX_FS_A0_MOV, saturate,
                        v9x_i9xx_ps20_u(V9X_I9XX_PS20_U0), 0ul, 0ul);
}

/* A texture address the fragment program can take: a T or R register,
 * unswizzled and un-negated, else moved into R14 first. */
static void v9x_i9xx_ps20_address(V9X_I9XX_PS20_GEN *g,
                                  const V9X_SM_REG *reg, v9x_u32 *type,
                                  v9x_u32 *nr)
{
    v9x_u32 src = v9x_i9xx_ps20_source(g, reg);
    v9x_u32 file = (src >> V9X_I9XX_FS_SRC_TYPE_SHIFT) & 7ul;

    if (reg->swizzle == V9X_I9XX_PS20_IDENTITY &&
        reg->mod == V9X_SM_SRC_NONE &&
        (file == V9X_I9XX_FS_REG_TYPE_T || file == V9X_I9XX_FS_REG_TYPE_R)) {
        *type = file;
        *nr = src & V9X_I9XX_FS_SRC_NR_MASK;
        return;
    }
    v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                       V9X_I9XX_PS20_R_ADDRESS, V9X_I9XX_FS_MASK_XYZW,
                       V9X_FALSE, src, 0ul, 0ul);
    *type = V9X_I9XX_FS_REG_TYPE_R;
    *nr = V9X_I9XX_PS20_R_ADDRESS;
}

/* texld, texldp, texldb: the address, the sampler, the result; a masked
 * or saturated result through R15. */
static void v9x_i9xx_ps20_texld(V9X_I9XX_PS20_GEN *g,
                                const V9X_SM_INST *inst)
{
    v9x_u32 opcode = (inst->control & V9X_SM_TEX_PROJECT) != 0u
                         ? V9X_I9XX_T0_TEXLDP
                         : ((inst->control & V9X_SM_TEX_BIAS) != 0u
                                ? V9X_I9XX_T0_TEXLDB : V9X_I9XX_T0_TEXLD);
    v9x_u32 addr_type;
    v9x_u32 addr_nr;
    v9x_u32 type;
    v9x_u32 nr;

    v9x_u32 unit;

    if (inst->sources < 2u || inst->src[1].file != V9X_SM_FILE_SAMPLER ||
        inst->src[1].index >= V9X_I9XX_PS20_SAMPLERS) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    if (v9x_i9xx_ps20_unbound(g, inst->src[1].index)) {
        if (!v9x_i9xx_ps20_dest(g, &inst->dst, &type, &nr)) {
            v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
            return;
        }
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MOV, type, nr, inst->dst.mask,
                           V9X_FALSE, v9x_i9xx_ps20_unbound_texel(), 0ul,
                           0ul);
        return;
    }
    if (g->unit_of[inst->src[1].index] == V9X_I9XX_PS20_NO_UNIT) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    unit = g->unit_of[inst->src[1].index];
    v9x_i9xx_ps20_address(g, &inst->src[0], &addr_type, &addr_nr);
    if (inst->dst.mask == V9X_I9XX_FS_MASK_XYZW &&
        (inst->dst.mod & V9X_SM_DST_SAT) == 0u &&
        v9x_i9xx_ps20_dest(g, &inst->dst, &type, &nr)) {
        v9x_i9xx_fs_tex(&g->fs, opcode, type, nr, unit, addr_type, addr_nr);
        return;
    }
    v9x_i9xx_fs_tex(&g->fs, opcode, V9X_I9XX_FS_REG_TYPE_R,
                    V9X_I9XX_PS20_R_WORK, unit, addr_type, addr_nr);
    if (!v9x_i9xx_ps20_dest(g, &inst->dst, &type, &nr)) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MOV, type, nr, inst->dst.mask,
                       (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? V9X_TRUE
                                                              : V9X_FALSE,
                       v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_WORK), 0ul, 0ul);
}

/* texkill: kills where x, y or z of the register is negative. TEXKILL
 * tests all four, so w is moved to one (into R14) first. */
static void v9x_i9xx_ps20_texkill(V9X_I9XX_PS20_GEN *g,
                                  const V9X_SM_INST *inst)
{
    V9X_SM_REG reg = inst->dst;
    v9x_u32 src;

    reg.swizzle = V9X_I9XX_PS20_IDENTITY;
    reg.mod = V9X_SM_SRC_NONE;
    src = v9x_i9xx_ps20_source(g, &reg);
    v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                       V9X_I9XX_PS20_R_ADDRESS, V9X_I9XX_FS_MASK_XYZW,
                       V9X_FALSE,
                       v9x_i9xx_fs_swizzle(src, V9X_I9XX_FS_SEL_X,
                                           V9X_I9XX_FS_SEL_Y,
                                           V9X_I9XX_FS_SEL_Z,
                                           V9X_I9XX_FS_SEL_ONE),
                       0ul, 0ul);
    v9x_i9xx_fs_tex(&g->fs, V9X_I9XX_T0_TEXKILL, V9X_I9XX_FS_REG_TYPE_R,
                    V9X_I9XX_PS20_R_WORK, 0ul, V9X_I9XX_FS_REG_TYPE_R,
                    V9X_I9XX_PS20_R_ADDRESS);
}

/* The declarations, all before the first instruction as the encoder
 * wants: each t#, v# and s# the shader declares. */
static void v9x_i9xx_ps20_declare(V9X_I9XX_PS20_GEN *g)
{
    v9x_u32 i;

    for (i = 0ul; i < g->program->count; ++i) {
        const V9X_SM_INST *inst = &g->program->inst[i];

        if (inst->op != V9X_SM_OP_DCL) {
            continue;
        }
        switch (inst->dst.file) {
        case V9X_SM_FILE_TEXTURE:
        case V9X_SM_FILE_INPUT:
        {
            v9x_u32 base = v9x_i9xx_ps20_base(&inst->dst);

            if (base == 0xfffffffful) {
                v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
                break;
            }
            v9x_i9xx_fs_dcl_t(&g->fs, base & V9X_I9XX_FS_SRC_NR_MASK,
                              V9X_I9XX_FS_MASK_XYZW);
            break;
        }
        case V9X_SM_FILE_SAMPLER:
        {
            /* The next of the eight units (V9X_I9XX_PS20_UNITS). */
            v9x_u32 unit = g->units;
            v9x_u32 type;

            if (inst->imm[2] == V9X_I9XX_PS20_TYPE_2D) {
                type = V9X_I9XX_FS_D0_SAMPLE_2D;
            } else if (inst->imm[2] == V9X_I9XX_PS20_TYPE_CUBE) {
                type = V9X_I9XX_FS_D0_SAMPLE_CUBE;
            } else if (inst->imm[2] == V9X_I9XX_PS20_TYPE_VOLUME) {
                type = V9X_I9XX_FS_D0_SAMPLE_VOLUME;
            } else {
                v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
                break;
            }
            if (inst->dst.index < V9X_I9XX_PS20_SAMPLERS) {
                g->samplers |= 1ul << inst->dst.index;
                if (v9x_i9xx_ps20_unbound(g, inst->dst.index)) {
                    break;
                }
            }
            if (inst->dst.index >= V9X_I9XX_PS20_SAMPLERS ||
                unit >= V9X_I9XX_PS20_UNITS ||
                g->unit_of[inst->dst.index] != V9X_I9XX_PS20_NO_UNIT) {
                v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
                break;
            }
            g->unit_of[inst->dst.index] = unit;
            g->unit_sampler[unit] = inst->dst.index;
            ++g->units;
            v9x_i9xx_fs_dcl_s(&g->fs, unit, type);
            break;
        }
        default:
            v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
            break;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Pixel shaders 1.1-1.4 (G3b)                                         */
/* ------------------------------------------------------------------ */

/*
 * The rules are the interpreter's 1.x ones (d3d_shader9_ref.c; ddi8-on-
 * win9x.md and ddi9-on-win9x.md section 6), as vi_ps20.c keeps them:
 *
 *   - c0-c7 are held to [-1, 1] where read: done in the constant block,
 *     since nothing writes them;
 *   - a source is swizzled, then modified (_bias, _bx2, 1-, _x2 and the
 *     negated forms), the modified value in U0-U2;
 *   - every arithmetic result is shifted (_x2 to _d8), then saturated or
 *     held to [-max1x, max1x], through R14;
 *   - a co-issued pair reads its sources before either writes: the first
 *     result waits in R11 until the second is done;
 *   - a register read before any write reads zero;
 *   - at 1.1 to 1.3, t N is the register stage N's texture instruction
 *     writes (R6 + N), at stage N's coordinate set (T N); at 1.4, t N is
 *     coordinate set N and texld writes r N from stage N;
 *   - at 1.4 the phase marker zeroes every temporary's alpha (the page
 *     leaves it undefined; the interpreter's 0);
 *   - the result is r0, into oC.
 *
 * Stage N samples on unit N. Its sampler is CUBE where desc->cube says,
 * else 2D, or VOLUME for a three-coordinate lookup (texm3x3tex, spec,
 * vspec) on a stage that is not a cube.
 */

static v9x_u32 v9x_i9xx_ps20_c(v9x_u32 nr, v9x_u32 sel)
{
    return v9x_i9xx_fs_swizzle(
        V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_CONST, nr), sel, sel, sel, sel);
}

/* A whole-register clear before a partial first write, or a read of a
 * register nothing wrote: the interpreter's zero. */
static void v9x_i9xx_ps20_define(V9X_I9XX_PS20_GEN *g, v9x_u32 nr)
{
    if ((g->defined & (1ul << nr)) != 0ul) {
        return;
    }
    v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R, nr,
                    V9X_I9XX_FS_MASK_XYZW, V9X_FALSE, v9x_i9xx_ps20_zero(),
                    0ul, 0ul);
    g->defined |= 1ul << nr;
}

/* The fragment-program register a 1.x source or destination names:
 * type and number, or 0 for one this does not lower. */
static int v9x_i9xx_ps20_reg1x(V9X_I9XX_PS20_GEN *g, const V9X_SM_REG *reg,
                               v9x_u32 *type, v9x_u32 *nr)
{
    switch (reg->file) {
    case V9X_SM_FILE_TEMP:
        if (reg->index < 6u) {
            *type = V9X_I9XX_FS_REG_TYPE_R;
            *nr = reg->index;
            return 1;
        }
        break;
    case V9X_SM_FILE_TEXTURE:
        if (g->ps14 && reg->index < 6u) {
            *type = V9X_I9XX_FS_REG_TYPE_T;
            *nr = reg->index;
            return 1;
        }
        if (!g->ps14 && reg->index < 4u) {
            *type = V9X_I9XX_FS_REG_TYPE_R;
            *nr = V9X_I9XX_PS20_R_TR + reg->index;
            return 1;
        }
        break;
    case V9X_SM_FILE_INPUT:
        if (reg->index < 2u) {
            *type = V9X_I9XX_FS_REG_TYPE_T;
            *nr = V9X_I9XX_PS20_T_COLOUR + reg->index;
            return 1;
        }
        break;
    case V9X_SM_FILE_CONST:
        if (reg->index < 8u) {
            *type = V9X_I9XX_FS_REG_TYPE_CONST;
            *nr = reg->index;
            return 1;
        }
        break;
    default:
        break;
    }
    v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
    return 0;
}

/* A 1.x source, swizzled, unmodified: read-before-write cleared. */
static v9x_u32 v9x_i9xx_ps20_plain1x(V9X_I9XX_PS20_GEN *g,
                                     const V9X_SM_REG *reg)
{
    v9x_u32 type = V9X_I9XX_FS_REG_TYPE_R;
    v9x_u32 nr = 0ul;

    if (!v9x_i9xx_ps20_reg1x(g, reg, &type, &nr)) {
        return v9x_i9xx_ps20_zero();
    }
    if (type == V9X_I9XX_FS_REG_TYPE_R) {
        v9x_i9xx_ps20_define(g, nr);
    }
    return v9x_i9xx_fs_swizzle(V9X_I9XX_FS_SRC(type, nr),
                               reg->swizzle & 3u, (reg->swizzle >> 2) & 3u,
                               (reg->swizzle >> 4) & 3u,
                               (reg->swizzle >> 6) & 3u);
}

/* A 1.x source with its modifier: negation in the operand, the rest
 * computed into U u (C16 holds 0.5 and 2). */
static v9x_u32 v9x_i9xx_ps20_src1x(V9X_I9XX_PS20_GEN *g,
                                   const V9X_SM_REG *reg, v9x_u32 u)
{
    v9x_u32 x = v9x_i9xx_ps20_plain1x(g, reg);
    v9x_u32 nx = v9x_i9xx_fs_negate(x, V9X_I9XX_FS_MASK_XYZW);
    v9x_u32 half = v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED,
                                   V9X_I9XX_FS_SEL_X);
    v9x_u32 two = v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED,
                                  V9X_I9XX_FS_SEL_Y);
    v9x_u32 one = v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED,
                                  V9X_I9XX_FS_SEL_ONE);
    v9x_u32 neg = V9X_I9XX_FS_MASK_XYZW;

    switch (reg->mod) {
    case V9X_SM_SRC_NONE:
        return x;
    case V9X_SM_SRC_NEG:
        return nx;
    case V9X_SM_SRC_BIAS:
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_ADD, u, V9X_I9XX_FS_MASK_XYZW,
                           x, v9x_i9xx_fs_negate(half, neg), 0ul);
        break;
    case V9X_SM_SRC_BIASNEG:
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_ADD, u, V9X_I9XX_FS_MASK_XYZW,
                           nx, half, 0ul);
        break;
    case V9X_SM_SRC_SIGN:
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MAD, u, V9X_I9XX_FS_MASK_XYZW,
                           x, two, v9x_i9xx_fs_negate(one, neg));
        break;
    case V9X_SM_SRC_SIGNNEG:
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MAD, u, V9X_I9XX_FS_MASK_XYZW,
                           x, v9x_i9xx_fs_negate(two, neg), one);
        break;
    case V9X_SM_SRC_COMP:
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_ADD, u, V9X_I9XX_FS_MASK_XYZW,
                           nx, one, 0ul);
        break;
    case V9X_SM_SRC_X2:
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MUL, u, V9X_I9XX_FS_MASK_XYZW,
                           x, two, 0ul);
        break;
    case V9X_SM_SRC_X2NEG:
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MUL, u, V9X_I9XX_FS_MASK_XYZW,
                           x, v9x_i9xx_fs_negate(two, neg), 0ul);
        break;
    default:
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return x;
    }
    return v9x_i9xx_ps20_u(u);
}

/* The factor a destination shift multiplies by, from C16 and C17; 0 for
 * none. */
static v9x_u32 v9x_i9xx_ps20_shift(V9X_I9XX_PS20_GEN *g, v9x_u32 shift)
{
    switch (shift & 15u) {
    case 0u:  return 0ul;
    case 1u:  return v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED,
                                     V9X_I9XX_FS_SEL_Y);
    case 2u:  return v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED,
                                     V9X_I9XX_FS_SEL_Z);
    case 3u:  return v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED,
                                     V9X_I9XX_FS_SEL_W);
    case 15u: return v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED,
                                     V9X_I9XX_FS_SEL_X);
    case 14u: return v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED2,
                                     V9X_I9XX_FS_SEL_X);
    case 13u: return v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED2,
                                     V9X_I9XX_FS_SEL_Y);
    default:
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return 0ul;
    }
}

/* The register a 1.x destination writes: R n or R 6 + n; or R11 while
 * a co-issued pair's first half waits. */
static int v9x_i9xx_ps20_dest1x(V9X_I9XX_PS20_GEN *g, const V9X_SM_REG *dst,
                                v9x_u32 *nr)
{
    v9x_u32 type;

    if (!v9x_i9xx_ps20_reg1x(g, dst, &type, nr) ||
        type != V9X_I9XX_FS_REG_TYPE_R) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return 0;
    }
    if (g->hold) {
        *nr = V9X_I9XX_PS20_R_HOLD;
        return 1;
    }
    if (dst->mask != V9X_I9XX_FS_MASK_XYZW) {
        v9x_i9xx_ps20_define(g, *nr);
    }
    g->defined |= 1ul << *nr;
    return 1;
}

/* An arithmetic result (R_RESULT) into the destination: shifted, then
 * saturated or held to [-max1x, max1x] (C17's z and w). */
static void v9x_i9xx_ps20_store1x(V9X_I9XX_PS20_GEN *g,
                                  const V9X_SM_INST *inst)
{
    v9x_u32 result = v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_RESULT);
    v9x_u32 factor = v9x_i9xx_ps20_shift(g, inst->dst.shift);
    v9x_u32 nr;

    if (factor != 0ul) {
        v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_PS20_R_RESULT,
                           V9X_I9XX_FS_MASK_XYZW, result, factor, 0ul);
    }
    if (!v9x_i9xx_ps20_dest1x(g, &inst->dst, &nr)) {
        return;
    }
    if ((inst->dst.mod & V9X_SM_DST_SAT) != 0u) {
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R, nr,
                           inst->dst.mask, V9X_TRUE, result, 0ul, 0ul);
        return;
    }
    v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_MAX, V9X_I9XX_PS20_R_RESULT,
                       V9X_I9XX_FS_MASK_XYZW, result,
                       v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED2,
                                       V9X_I9XX_FS_SEL_W), 0ul);
    v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MIN, V9X_I9XX_FS_REG_TYPE_R, nr,
                       inst->dst.mask, V9X_FALSE, result,
                       v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED2,
                                       V9X_I9XX_FS_SEL_Z), 0ul);
}

/* A 1.x arithmetic instruction into R_RESULT, then stored. */
static void v9x_i9xx_ps20_arith1x(V9X_I9XX_PS20_GEN *g,
                                  const V9X_SM_INST *inst)
{
    v9x_u32 s[3];
    v9x_u32 k;
    v9x_u32 result = v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_RESULT);
    v9x_u32 neg = V9X_I9XX_FS_MASK_XYZW;

    for (k = 0ul; k < 3ul; ++k) {
        s[k] = k < inst->sources ? v9x_i9xx_ps20_src1x(g, &inst->src[k], k)
                                 : 0ul;
    }
    switch (inst->op) {
    case V9X_SM_OP_MOV:
    case V9X_SM_OP_ADD:
    case V9X_SM_OP_MUL:
    case V9X_SM_OP_MAD:
    case V9X_SM_OP_DP3:
    case V9X_SM_OP_DP4:
    case V9X_SM_OP_CMP:
        v9x_i9xx_ps20_r_op(g, v9x_i9xx_ps20_alu_opcode(inst->op),
                           V9X_I9XX_PS20_R_RESULT, V9X_I9XX_FS_MASK_XYZW,
                           s[0], s[1], s[2]);
        break;
    case V9X_SM_OP_SUB:
        v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_ADD, V9X_I9XX_PS20_R_RESULT,
                           V9X_I9XX_FS_MASK_XYZW, s[0],
                           v9x_i9xx_fs_negate(s[1], neg), 0ul);
        break;
    case V9X_SM_OP_LRP:
        v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_ADD, V9X_I9XX_PS20_R_RESULT,
                           V9X_I9XX_FS_MASK_XYZW, s[1],
                           v9x_i9xx_fs_negate(s[2], neg), 0ul);
        v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_PS20_R_RESULT,
                           V9X_I9XX_FS_MASK_XYZW, s[0], result, s[2]);
        break;
    /* cnd: src1 where src0 > 0.5, strictly: 0.5 - src0 >= 0 picks
     * src2. */
    case V9X_SM_OP_CND:
        v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_ADD, V9X_I9XX_PS20_R_RESULT,
                           V9X_I9XX_FS_MASK_XYZW,
                           v9x_i9xx_fs_negate(s[0], neg),
                           v9x_i9xx_ps20_c(V9X_I9XX_PS20_C1X_FIXED,
                                           V9X_I9XX_FS_SEL_X), 0ul);
        v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_CMP, V9X_I9XX_PS20_R_RESULT,
                           V9X_I9XX_FS_MASK_XYZW, result, s[2], s[1]);
        break;
    /* bem (1.4): src0 plus stage N's matrix times src1's r and g. */
    case V9X_SM_OP_BEM:
    {
        v9x_u32 m = V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_CONST,
                                    V9X_I9XX_PS20_C1X_BUMP +
                                        (inst->dst.index & 7u));

        v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_PS20_R_RESULT,
                           V9X_I9XX_FS_MASK_XYZW,
                           v9x_i9xx_ps20_rep_x(s[1]),
                           v9x_i9xx_ps20_sw(m, V9X_I9XX_FS_SEL_X,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_X,
                                            V9X_I9XX_FS_SEL_Y), s[0]);
        v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_PS20_R_RESULT,
                           V9X_I9XX_FS_MASK_XYZW,
                           v9x_i9xx_ps20_sw(s[1], V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y),
                           v9x_i9xx_ps20_sw(m, V9X_I9XX_FS_SEL_Z,
                                            V9X_I9XX_FS_SEL_W,
                                            V9X_I9XX_FS_SEL_Z,
                                            V9X_I9XX_FS_SEL_W), result);
        break;
    }
    default:
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    v9x_i9xx_ps20_store1x(g, inst);
}

/* Stage N's sampler: unit N. */
static v9x_u32 v9x_i9xx_ps20_stage_cube(const V9X_I9XX_PS20_GEN *g,
                                        v9x_u32 stage)
{
    return (g->desc->cube & (1ul << stage)) != 0ul;
}

/* Whether stage N's map takes three coordinates: a cube or a volume. */
static v9x_u32 v9x_i9xx_ps20_stage_solid(const V9X_I9XX_PS20_GEN *g,
                                         v9x_u32 stage)
{
    return ((g->desc->cube | g->desc->volume) & (1ul << stage)) != 0ul;
}

/* x, y and z of src with w one, into R14, and the four-channel TEXKILL
 * on it. */
static void v9x_i9xx_ps20_kill1x(V9X_I9XX_PS20_GEN *g, v9x_u32 src)
{
    v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                       V9X_I9XX_PS20_R_ADDRESS, V9X_I9XX_FS_MASK_XYZW,
                       V9X_FALSE,
                       v9x_i9xx_fs_swizzle(src, V9X_I9XX_FS_SEL_X,
                                           V9X_I9XX_FS_SEL_Y,
                                           V9X_I9XX_FS_SEL_Z,
                                           V9X_I9XX_FS_SEL_ONE),
                       0ul, 0ul);
    v9x_i9xx_fs_tex(&g->fs, V9X_I9XX_T0_TEXKILL, V9X_I9XX_FS_REG_TYPE_R,
                    V9X_I9XX_PS20_R_WORK, 0ul, V9X_I9XX_FS_REG_TYPE_R,
                    V9X_I9XX_PS20_R_ADDRESS);
}

/* A pad row or the third row: set N . src's x y z into R10's channel. */
static void v9x_i9xx_ps20_row1x(V9X_I9XX_PS20_GEN *g, v9x_u32 stage,
                                v9x_u32 src, v9x_u32 mask)
{
    v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_DP3, V9X_I9XX_FS_REG_TYPE_R,
                       V9X_I9XX_PS20_R_PAD, mask, V9X_FALSE,
                       V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_T, stage), src,
                       0ul);
}

/* A lookup on stage N from a T or R register into t N. */
static void v9x_i9xx_ps20_look1x(V9X_I9XX_PS20_GEN *g, v9x_u32 opcode,
                                 v9x_u32 stage, v9x_u32 type, v9x_u32 nr)
{
    if (v9x_i9xx_ps20_unbound(g, stage)) {
        v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                        V9X_I9XX_PS20_R_TR + stage, V9X_I9XX_FS_MASK_XYZW,
                        V9X_FALSE, v9x_i9xx_ps20_unbound_texel(), 0ul, 0ul);
    } else {
        v9x_i9xx_fs_tex(&g->fs, opcode, V9X_I9XX_FS_REG_TYPE_R,
                        V9X_I9XX_PS20_R_TR + stage, stage, type, nr);
    }
    g->defined |= 1ul << (V9X_I9XX_PS20_R_TR + stage);
}

/* The 1.1-1.3 texture instructions (the interpreter's
 * v9x_sm_ref_texture1x, case by case). */
static void v9x_i9xx_ps20_texture1x(V9X_I9XX_PS20_GEN *g,
                                    const V9X_SM_INST *inst)
{
    v9x_u32 stage = inst->dst.index;
    v9x_u32 set = V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_T, stage);
    v9x_u32 tr = V9X_I9XX_PS20_R_TR + stage;
    v9x_u32 pad = V9X_I9XX_PS20_R_PAD;
    v9x_u32 addr = V9X_I9XX_PS20_R_ADDRESS;
    v9x_u32 n = 0ul;
    v9x_u32 neg = V9X_I9XX_FS_MASK_XYZW;
    int projected = (g->desc->projected & (1ul << stage)) != 0ul &&
                    !v9x_i9xx_ps20_stage_solid(g, stage);

    if (stage >= 4u || inst->dst.file != V9X_SM_FILE_TEXTURE) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    if (inst->sources > 0u) {
        n = v9x_i9xx_ps20_src1x(g, &inst->src[0], 0ul);
    }
    switch (inst->op) {
    case V9X_SM_OP_TEX:
        v9x_i9xx_ps20_look1x(g, projected ? V9X_I9XX_T0_TEXLDP
                                          : V9X_I9XX_T0_TEXLD,
                             stage, V9X_I9XX_FS_REG_TYPE_T, stage);
        break;

    case V9X_SM_OP_TEXCOORD:
        v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                        tr, V9X_I9XX_FS_MASK_XYZW, V9X_TRUE,
                        v9x_i9xx_fs_swizzle(set, V9X_I9XX_FS_SEL_X,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Z,
                                            V9X_I9XX_FS_SEL_ONE),
                        0ul, 0ul);
        g->defined |= 1ul << tr;
        break;

    case V9X_SM_OP_TEXKILL:
        v9x_i9xx_ps20_kill1x(g, set);
        break;

    /* texbem, texbeml: (u, v) (over w on a projected stage) plus the
     * bump matrix times n's r and g; texbeml then scales rgb by n.b
     * times the luminance scale plus its offset. */
    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
    {
        v9x_u32 m = V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_CONST,
                                    V9X_I9XX_PS20_C1X_BUMP + stage);
        v9x_u32 base = set;

        if (v9x_i9xx_ps20_stage_solid(g, stage)) {
            v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
            return;
        }
        if (projected) {
            v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_RCP, V9X_I9XX_PS20_U1,
                               V9X_I9XX_FS_MASK_XYZW,
                               v9x_i9xx_ps20_sw(set, V9X_I9XX_FS_SEL_W,
                                                V9X_I9XX_FS_SEL_W,
                                                V9X_I9XX_FS_SEL_W,
                                                V9X_I9XX_FS_SEL_W), 0ul,
                               0ul);
            v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_PS20_U1,
                               V9X_I9XX_FS_MASK_XYZW, set,
                               v9x_i9xx_ps20_rep_x(
                                   v9x_i9xx_ps20_u(V9X_I9XX_PS20_U1)), 0ul);
            base = v9x_i9xx_ps20_u(V9X_I9XX_PS20_U1);
        }
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_FS_REG_TYPE_R,
                           addr, V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                           v9x_i9xx_ps20_rep_x(n),
                           v9x_i9xx_ps20_sw(m, V9X_I9XX_FS_SEL_X,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_X,
                                            V9X_I9XX_FS_SEL_Y), base);
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_FS_REG_TYPE_R,
                           addr, V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                           v9x_i9xx_ps20_sw(n, V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y),
                           v9x_i9xx_ps20_sw(m, V9X_I9XX_FS_SEL_Z,
                                            V9X_I9XX_FS_SEL_W,
                                            V9X_I9XX_FS_SEL_Z,
                                            V9X_I9XX_FS_SEL_W),
                           v9x_i9xx_ps20_r(addr));
        if (inst->op == V9X_SM_OP_TEXBEML) {
            v9x_u32 lum = V9X_I9XX_PS20_C1X_LUMINANCE + stage;

            /* In R15, not a U register: the lookup below starts a new
             * phase, and U registers do not keep their values across
             * one. */
            v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MAD,
                               V9X_I9XX_FS_REG_TYPE_R,
                               V9X_I9XX_PS20_R_WORK, V9X_I9XX_FS_MASK_XYZW,
                               V9X_FALSE,
                               v9x_i9xx_ps20_sw(n, V9X_I9XX_FS_SEL_Z,
                                                V9X_I9XX_FS_SEL_Z,
                                                V9X_I9XX_FS_SEL_Z,
                                                V9X_I9XX_FS_SEL_Z),
                               v9x_i9xx_ps20_c(lum, V9X_I9XX_FS_SEL_X),
                               v9x_i9xx_ps20_c(lum, V9X_I9XX_FS_SEL_Y));
        }
        v9x_i9xx_ps20_look1x(g, V9X_I9XX_T0_TEXLD, stage,
                             V9X_I9XX_FS_REG_TYPE_R, addr);
        if (inst->op == V9X_SM_OP_TEXBEML) {
            v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MUL,
                            V9X_I9XX_FS_REG_TYPE_R, tr,
                            V9X_I9XX_FS_MASK_XYZ, V9X_FALSE,
                            v9x_i9xx_ps20_r(tr),
                            v9x_i9xx_ps20_rep_x(
                                v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_WORK)), 0ul);
        }
        break;
    }

    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X3PAD:
        v9x_i9xx_ps20_row1x(g, stage, n,
                            (g->pads & 1ul) != 0ul ? V9X_I9XX_FS_MASK_Y
                                                   : V9X_I9XX_FS_MASK_X);
        ++g->pads;
        break;

    /* texreg2ar, gb, rgb: n's (a, r, b), (g, b, b) or (r, g, b). */
    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXREG2RGB:
        v9x_i9xx_ps20_emit(
            g, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R, addr,
            V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
            inst->op == V9X_SM_OP_TEXREG2AR
                ? v9x_i9xx_ps20_sw(n, V9X_I9XX_FS_SEL_W, V9X_I9XX_FS_SEL_X,
                                   V9X_I9XX_FS_SEL_Z, V9X_I9XX_FS_SEL_W)
                : inst->op == V9X_SM_OP_TEXREG2GB
                      ? v9x_i9xx_ps20_sw(n, V9X_I9XX_FS_SEL_Y,
                                         V9X_I9XX_FS_SEL_Z,
                                         V9X_I9XX_FS_SEL_Z,
                                         V9X_I9XX_FS_SEL_W)
                      : n, 0ul, 0ul);
        v9x_i9xx_ps20_look1x(g, V9X_I9XX_T0_TEXLD, stage,
                             V9X_I9XX_FS_REG_TYPE_R, addr);
        break;

    /* texdp3tex: (set . n, 0, 0); texdp3: set . n in every channel. */
    case V9X_SM_OP_TEXDP3TEX:
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_DP3, V9X_I9XX_FS_REG_TYPE_R,
                           addr, V9X_I9XX_FS_MASK_XYZW, V9X_FALSE, set, n,
                           0ul);
        v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                        addr, V9X_I9XX_FS_MASK_Y | V9X_I9XX_FS_MASK_Z,
                        V9X_FALSE, v9x_i9xx_ps20_zero(), 0ul, 0ul);
        v9x_i9xx_ps20_look1x(g, V9X_I9XX_T0_TEXLD, stage,
                             V9X_I9XX_FS_REG_TYPE_R, addr);
        break;
    case V9X_SM_OP_TEXDP3:
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_DP3, V9X_I9XX_FS_REG_TYPE_R, tr,
                           V9X_I9XX_FS_MASK_XYZW, V9X_FALSE, set, n, 0ul);
        g->defined |= 1ul << tr;
        break;

    /* texm3x2tex: (pad, set . n, 0); texm3x2depth: pad / (set . n), 1
     * where that is 0 (not done: the reciprocal's infinity here);
     * texm3x3: (pad, pad, set . n, 1) into t N. */
    case V9X_SM_OP_TEXM3X2TEX:
        g->pads = 0ul;
        v9x_i9xx_ps20_row1x(g, stage, n, V9X_I9XX_FS_MASK_Y);
        v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                        pad, V9X_I9XX_FS_MASK_Z, V9X_FALSE,
                        v9x_i9xx_ps20_zero(), 0ul, 0ul);
        v9x_i9xx_ps20_look1x(g, V9X_I9XX_T0_TEXLD, stage,
                             V9X_I9XX_FS_REG_TYPE_R, pad);
        break;
    case V9X_SM_OP_TEXM3X2DEPTH:
        g->pads = 0ul;
        v9x_i9xx_ps20_row1x(g, stage, n, V9X_I9XX_FS_MASK_Y);
        v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_RCP, V9X_I9XX_PS20_R_RESULT,
                           V9X_I9XX_FS_MASK_XYZW,
                           v9x_i9xx_ps20_sw(v9x_i9xx_ps20_r(pad),
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y), 0ul, 0ul);
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_FS_REG_TYPE_OD,
                           0ul, V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                           v9x_i9xx_ps20_rep_x(v9x_i9xx_ps20_r(pad)),
                           v9x_i9xx_ps20_rep_x(
                               v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_RESULT)),
                           0ul);
        break;
    case V9X_SM_OP_TEXM3X3:
        g->pads = 0ul;
        v9x_i9xx_ps20_row1x(g, stage, n, V9X_I9XX_FS_MASK_Z);
        v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                        tr, V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                        v9x_i9xx_fs_swizzle(v9x_i9xx_ps20_r(pad),
                                            V9X_I9XX_FS_SEL_X,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Z,
                                            V9X_I9XX_FS_SEL_ONE),
                        0ul, 0ul);
        g->defined |= 1ul << tr;
        break;

    /* texm3x3tex: (pad, pad, set . n); spec and vspec reflect it about
     * the eye E (src1, or the three sets' w): 2 (N.E) / (N.N) N - E. */
    case V9X_SM_OP_TEXM3X3TEX:
        g->pads = 0ul;
        v9x_i9xx_ps20_row1x(g, stage, n, V9X_I9XX_FS_MASK_Z);
        v9x_i9xx_ps20_look1x(g, V9X_I9XX_T0_TEXLD, stage,
                             V9X_I9XX_FS_REG_TYPE_R, pad);
        break;
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
    {
        v9x_u32 eye;
        v9x_u32 u0 = v9x_i9xx_ps20_u(V9X_I9XX_PS20_U0);
        v9x_u32 nrm = v9x_i9xx_fs_swizzle(v9x_i9xx_ps20_r(pad),
                                          V9X_I9XX_FS_SEL_X,
                                          V9X_I9XX_FS_SEL_Y,
                                          V9X_I9XX_FS_SEL_Z,
                                          V9X_I9XX_FS_SEL_ZERO);

        g->pads = 0ul;
        v9x_i9xx_ps20_row1x(g, stage, n, V9X_I9XX_FS_MASK_Z);
        if (inst->op == V9X_SM_OP_TEXM3X3SPEC) {
            eye = inst->sources > 1u
                      ? v9x_i9xx_ps20_plain1x(g, &inst->src[1])
                      : v9x_i9xx_ps20_zero();
        } else {
            v9x_u32 k;

            if (stage < 2u) {
                v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
                return;
            }
            for (k = 0ul; k < 3ul; ++k) {
                v9x_i9xx_ps20_u_op(
                    g, V9X_I9XX_FS_A0_MOV, V9X_I9XX_PS20_U1, 1ul << k,
                    v9x_i9xx_ps20_sw(V9X_I9XX_FS_SRC(
                                         V9X_I9XX_FS_REG_TYPE_T,
                                         stage - 2ul + k),
                                     V9X_I9XX_FS_SEL_W, V9X_I9XX_FS_SEL_W,
                                     V9X_I9XX_FS_SEL_W, V9X_I9XX_FS_SEL_W),
                    0ul, 0ul);
            }
            eye = v9x_i9xx_ps20_u(V9X_I9XX_PS20_U1);
        }
        /* U0 = (N.E, N.N, 1 / N.N, -); then x = 2 (N.E) / (N.N). */
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_DP3, V9X_I9XX_PS20_U0,
                           V9X_I9XX_FS_MASK_X, nrm, eye, 0ul);
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_DP3, V9X_I9XX_PS20_U0,
                           V9X_I9XX_FS_MASK_Y, nrm, nrm, 0ul);
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_RCP, V9X_I9XX_PS20_U0,
                           V9X_I9XX_FS_MASK_Z,
                           v9x_i9xx_ps20_sw(u0, V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y), 0ul, 0ul);
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_PS20_U0,
                           V9X_I9XX_FS_MASK_X, u0,
                           v9x_i9xx_ps20_sw(u0, V9X_I9XX_FS_SEL_Z,
                                            V9X_I9XX_FS_SEL_Z,
                                            V9X_I9XX_FS_SEL_Z,
                                            V9X_I9XX_FS_SEL_Z), 0ul);
        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_ADD, V9X_I9XX_PS20_U0,
                           V9X_I9XX_FS_MASK_X, u0, u0, 0ul);
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_FS_REG_TYPE_R,
                           addr, V9X_I9XX_FS_MASK_XYZW, V9X_FALSE, nrm,
                           v9x_i9xx_ps20_rep_x(u0),
                           v9x_i9xx_fs_negate(eye, neg));
        v9x_i9xx_ps20_look1x(g, V9X_I9XX_T0_TEXLD, stage,
                             V9X_I9XX_FS_REG_TYPE_R, addr);
        break;
    }

    default:
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        break;
    }
}

/* A 1.4 texld or texcrd source: the register swizzled, then _dz or _dw
 * (x and y over z or w); a plain T or R register as it is, anything
 * else in R14. */
static void v9x_i9xx_ps20_coord14(V9X_I9XX_PS20_GEN *g,
                                  const V9X_SM_REG *src, v9x_u32 *type,
                                  v9x_u32 *nr)
{
    V9X_SM_REG plain = *src;
    v9x_u32 x;

    plain.mod = V9X_SM_SRC_NONE;
    if (!v9x_i9xx_ps20_reg1x(g, &plain, type, nr)) {
        return;
    }
    if (*type == V9X_I9XX_FS_REG_TYPE_R) {
        v9x_i9xx_ps20_define(g, *nr);
    }
    if (src->swizzle == V9X_I9XX_PS20_IDENTITY &&
        src->mod == V9X_SM_SRC_NONE &&
        (*type == V9X_I9XX_FS_REG_TYPE_T || *type == V9X_I9XX_FS_REG_TYPE_R)) {
        return;
    }
    x = v9x_i9xx_ps20_plain1x(g, &plain);
    v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                       V9X_I9XX_PS20_R_ADDRESS, V9X_I9XX_FS_MASK_XYZW,
                       V9X_FALSE, x, 0ul, 0ul);
    if (src->mod == V9X_SM_SRC_DZ || src->mod == V9X_SM_SRC_DW) {
        v9x_u32 sel = src->mod == V9X_SM_SRC_DZ ? V9X_I9XX_FS_SEL_Z
                                                : V9X_I9XX_FS_SEL_W;
        v9x_u32 a = v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_ADDRESS);

        v9x_i9xx_ps20_u_op(g, V9X_I9XX_FS_A0_RCP, V9X_I9XX_PS20_U0,
                           V9X_I9XX_FS_MASK_XYZW,
                           v9x_i9xx_ps20_sw(a, sel, sel, sel, sel), 0ul,
                           0ul);
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_FS_REG_TYPE_R,
                           V9X_I9XX_PS20_R_ADDRESS,
                           V9X_I9XX_FS_MASK_X | V9X_I9XX_FS_MASK_Y,
                           V9X_FALSE, a,
                           v9x_i9xx_ps20_rep_x(
                               v9x_i9xx_ps20_u(V9X_I9XX_PS20_U0)), 0ul);
    } else if (src->mod != V9X_SM_SRC_NONE) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
    }
    *type = V9X_I9XX_FS_REG_TYPE_R;
    *nr = V9X_I9XX_PS20_R_ADDRESS;
}

/* The 1.4 texture instructions and the phase marker. */
static void v9x_i9xx_ps20_texture14(V9X_I9XX_PS20_GEN *g,
                                    const V9X_SM_INST *inst)
{
    v9x_u32 type;
    v9x_u32 nr;
    v9x_u32 k;

    switch (inst->op) {
    case V9X_SM_OP_PHASE:
        for (k = 0ul; k < 6ul; ++k) {
            if ((g->defined & (1ul << k)) != 0ul) {
                v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV,
                                V9X_I9XX_FS_REG_TYPE_R, k,
                                V9X_I9XX_FS_MASK_W, V9X_FALSE,
                                v9x_i9xx_ps20_zero(), 0ul, 0ul);
            }
        }
        break;

    /* texld r N: stage N at the source's coordinates. */
    case V9X_SM_OP_TEX:
        if (inst->dst.file != V9X_SM_FILE_TEMP || inst->dst.index >= 6u ||
            inst->sources < 1u) {
            v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
            return;
        }
        if (v9x_i9xx_ps20_unbound(g, inst->dst.index)) {
            v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV,
                            V9X_I9XX_FS_REG_TYPE_R, inst->dst.index,
                            V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                            v9x_i9xx_ps20_unbound_texel(), 0ul, 0ul);
        } else {
            v9x_i9xx_ps20_coord14(g, &inst->src[0], &type, &nr);
            v9x_i9xx_fs_tex(&g->fs, V9X_I9XX_T0_TEXLD,
                            V9X_I9XX_FS_REG_TYPE_R, inst->dst.index,
                            inst->dst.index, type, nr);
        }
        g->defined |= 1ul << inst->dst.index;
        break;

    /* texcrd: the coordinates themselves, under the mask. */
    case V9X_SM_OP_TEXCOORD:
    {
        v9x_u32 dest;

        v9x_i9xx_ps20_coord14(g, &inst->src[0], &type, &nr);
        if (!v9x_i9xx_ps20_dest1x(g, &inst->dst, &dest)) {
            return;
        }
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                           dest, inst->dst.mask,
                           (inst->dst.mod & V9X_SM_DST_SAT) != 0u
                               ? V9X_TRUE : V9X_FALSE,
                           V9X_I9XX_FS_SRC(type, nr), 0ul, 0ul);
        break;
    }

    case V9X_SM_OP_TEXKILL:
    {
        V9X_SM_REG reg = inst->dst;

        reg.swizzle = V9X_I9XX_PS20_IDENTITY;
        reg.mod = V9X_SM_SRC_NONE;
        v9x_i9xx_ps20_kill1x(g, v9x_i9xx_ps20_plain1x(g, &reg));
        break;
    }

    /* texdepth: r5.r / r5.g the pixel's depth (1 where r5.g is 0: not
     * done, the reciprocal's infinity here). */
    case V9X_SM_OP_TEXDEPTH:
        v9x_i9xx_ps20_define(g, 5ul);
        v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_RCP, V9X_I9XX_PS20_R_RESULT,
                           V9X_I9XX_FS_MASK_XYZW,
                           v9x_i9xx_ps20_sw(v9x_i9xx_ps20_r(5ul),
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y,
                                            V9X_I9XX_FS_SEL_Y), 0ul, 0ul);
        v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MUL, V9X_I9XX_FS_REG_TYPE_OD,
                           0ul, V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                           v9x_i9xx_ps20_rep_x(v9x_i9xx_ps20_r(5ul)),
                           v9x_i9xx_ps20_rep_x(
                               v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_RESULT)),
                           0ul);
        break;

    default:
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        break;
    }
}

/* Each stage's sampler type from what samples it: 0 for none. A stage
 * asked for two types, or a two-coordinate lookup on a cube or a volume,
 * is refused. */
static void v9x_i9xx_ps20_declare1x(V9X_I9XX_PS20_GEN *g)
{
    v9x_u32 types[V9X_I9XX_PS20_STAGES];
    v9x_u32 used = 0ul;
    v9x_u32 i;
    v9x_u32 k;

    for (k = 0ul; k < V9X_I9XX_PS20_STAGES; ++k) {
        types[k] = 0xfffffffful;
    }
    for (i = 0ul; i < g->program->count; ++i) {
        const V9X_SM_INST *inst = &g->program->inst[i];
        v9x_u32 stage = inst->dst.index;
        int cube;
        v9x_u32 want;

        switch (inst->op) {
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
        case V9X_SM_OP_TEXM3X3VSPEC:
            break;
        default:
            continue;
        }
        if (stage >= V9X_I9XX_PS20_STAGES) {
            v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
            return;
        }
        g->samplers |= 1ul << stage;
        if (v9x_i9xx_ps20_unbound(g, stage)) {
            continue;
        }
        cube = v9x_i9xx_ps20_stage_cube(g, stage);
        if (inst->op == V9X_SM_OP_TEXM3X3TEX ||
            inst->op == V9X_SM_OP_TEXM3X3SPEC ||
            inst->op == V9X_SM_OP_TEXM3X3VSPEC) {
            want = cube ? V9X_I9XX_FS_D0_SAMPLE_CUBE
                        : V9X_I9XX_FS_D0_SAMPLE_VOLUME;
        } else if (inst->op == V9X_SM_OP_TEX ||
                   inst->op == V9X_SM_OP_TEXREG2RGB) {
            want = cube ? V9X_I9XX_FS_D0_SAMPLE_CUBE
                 : v9x_i9xx_ps20_stage_solid(g, stage)
                       ? V9X_I9XX_FS_D0_SAMPLE_VOLUME
                       : V9X_I9XX_FS_D0_SAMPLE_2D;
        } else if (v9x_i9xx_ps20_stage_solid(g, stage)) {
            v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
            return;
        } else {
            want = V9X_I9XX_FS_D0_SAMPLE_2D;
        }
        if (types[stage] != 0xfffffffful && types[stage] != want) {
            v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
            return;
        }
        types[stage] = want;
        if (stage + 1ul > used) {
            used = stage + 1ul;
        }
    }
    v9x_i9xx_fs_dcl_t(&g->fs, V9X_I9XX_PS20_T_COLOUR,
                      V9X_I9XX_FS_MASK_XYZW);
    v9x_i9xx_fs_dcl_t(&g->fs, V9X_I9XX_PS20_T_COLOUR + 1ul,
                      V9X_I9XX_FS_MASK_XYZW);
    for (k = 0ul; k < used; ++k) {
        g->unit_of[k] = k;
        g->unit_sampler[k] = k;
        if (types[k] != 0xfffffffful) {
            v9x_i9xx_fs_dcl_s(&g->fs, k, types[k]);
        }
    }
    g->units = used;
}

/* Whether op is one of the 1.1-1.3 texture instructions. */
static int v9x_i9xx_ps20_is_texture1x(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXCOORD:
    case V9X_SM_OP_TEXKILL:
    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X3PAD:
    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXREG2RGB:
    case V9X_SM_OP_TEXDP3TEX:
    case V9X_SM_OP_TEXDP3:
    case V9X_SM_OP_TEXM3X2TEX:
    case V9X_SM_OP_TEXM3X2DEPTH:
    case V9X_SM_OP_TEXM3X3:
    case V9X_SM_OP_TEXM3X3TEX:
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
        return 1;
    default:
        return 0;
    }
}

/*
 * The coordinate sets a 1.x program reads, and no others: each one
 * declared is four dwords of every vertex, and fog wants one left over.
 * At 1.1 to 1.3 a texture instruction reads its own stage's set, except
 * the texreg2 ones and a lookup on a stage with no texture; the three
 * texm3x3vspec takes w from are its own and its two pads'. At 1.4 they
 * are the t registers named.
 */
static void v9x_i9xx_ps20_sets1x(V9X_I9XX_PS20_GEN *g)
{
    v9x_u32 i;
    v9x_u32 k;

    for (i = 0ul; i < g->program->count; ++i) {
        const V9X_SM_INST *inst = &g->program->inst[i];

        if (g->ps14) {
            for (k = 0ul; k < inst->sources && k < 3ul; ++k) {
                if (inst->src[k].file == V9X_SM_FILE_TEXTURE &&
                    inst->src[k].index < V9X_I9XX_PS20_T_SETS) {
                    v9x_i9xx_fs_dcl_t(&g->fs, inst->src[k].index,
                                      V9X_I9XX_FS_MASK_XYZW);
                }
            }
            if (inst->op != V9X_SM_OP_TEXKILL ||
                inst->dst.file != V9X_SM_FILE_TEXTURE) {
                continue;
            }
        } else if (!v9x_i9xx_ps20_is_texture1x(inst->op) ||
                   inst->op == V9X_SM_OP_TEXREG2AR ||
                   inst->op == V9X_SM_OP_TEXREG2GB ||
                   inst->op == V9X_SM_OP_TEXREG2RGB ||
                   (inst->op == V9X_SM_OP_TEX &&
                    inst->dst.index < V9X_I9XX_PS20_STAGES &&
                    v9x_i9xx_ps20_unbound(g, inst->dst.index))) {
            continue;
        }
        if (inst->dst.index < V9X_I9XX_PS20_T_SETS) {
            v9x_i9xx_fs_dcl_t(&g->fs, inst->dst.index,
                              V9X_I9XX_FS_MASK_XYZW);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Fog                                                                 */
/* ------------------------------------------------------------------ */

/* The highest bit below `count` that used does not have, or count. */
static v9x_u32 v9x_i9xx_ps20_highest_free(v9x_u32 used, v9x_u32 count)
{
    v9x_u32 n;

    for (n = count; n != 0ul; --n) {
        if ((used & (1ul << (n - 1ul))) == 0ul) {
            return n - 1ul;
        }
    }
    return count;
}

/*
 * The set, constant and (at 2.0) temporary fog takes, after the shader's
 * own declarations and before its first instruction. The lowest set free:
 * a vertex holds every set up to the highest declared. A 2.0 shader's
 * registers are read off its instructions; a matrix macro reads the rows
 * after the one it names.
 */
static void v9x_i9xx_ps20_fog_declare(V9X_I9XX_PS20_GEN *g)
{
    v9x_u32 constants = 0ul;
    v9x_u32 temps = 0ul;
    v9x_u32 i;
    v9x_u32 k;
    v9x_u32 row;

    for (k = 0ul; k < V9X_I9XX_PS20_T_SETS; ++k) {
        if ((g->fs.t_declared & (1ul << k)) == 0ul) {
            break;
        }
    }
    g->fog_set = k;
    g->fog_constant = V9X_I9XX_PS20_C1X_FOG;
    if (g->program->major != 1ul) {
        for (i = 0ul; i < g->program->count; ++i) {
            const V9X_SM_INST *inst = &g->program->inst[i];
            v9x_u32 rows = inst->op == V9X_SM_OP_M4X4 ||
                           inst->op == V9X_SM_OP_M4X3 ||
                           inst->op == V9X_SM_OP_M3X4 ||
                           inst->op == V9X_SM_OP_M3X3 ||
                           inst->op == V9X_SM_OP_M3X2 ? 4ul : 1ul;

            if (inst->op == V9X_SM_OP_DEF) {
                continue;
            }
            if (inst->dst.file == V9X_SM_FILE_TEMP &&
                inst->dst.index < V9X_I9XX_PS20_R_SHADER) {
                temps |= 1ul << inst->dst.index;
            }
            for (k = 0ul; k < inst->sources && k < 4ul; ++k) {
                if (inst->src[k].file == V9X_SM_FILE_TEMP &&
                    inst->src[k].index < V9X_I9XX_PS20_R_SHADER) {
                    temps |= 1ul << inst->src[k].index;
                }
                for (row = 0ul; row < rows; ++row) {
                    if (inst->src[k].file == V9X_SM_FILE_CONST &&
                        inst->src[k].index + row <
                            V9X_I9XX_PS20_CONSTANTS) {
                        constants |= 1ul << (inst->src[k].index + row);
                    }
                }
            }
        }
        g->fog_constant = v9x_i9xx_ps20_highest_free(
            constants, V9X_I9XX_PS20_CONSTANTS);
        g->fog_colour = v9x_i9xx_ps20_highest_free(temps,
                                                   V9X_I9XX_PS20_R_SHADER);
    }
    if (g->fog_set >= V9X_I9XX_PS20_T_SETS ||
        g->fog_constant >= V9X_I9XX_PS20_CONSTANTS ||
        g->fog_colour >= V9X_I9XX_PS20_R_SHADER) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    v9x_i9xx_fs_dcl_t(&g->fs, g->fog_set, V9X_I9XX_FS_MASK_XYZW);
}

/* The shader's colour, in R fog_colour, fogged into oC: (sat(c) - fog) f
 * + fog, i9xx_ps11.c's rule; alpha, whose fog is 0 and factor 1, as it
 * is. */
static void v9x_i9xx_ps20_fog(V9X_I9XX_PS20_GEN *g)
{
    v9x_u32 work = v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_WORK);
    v9x_u32 result = v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_RESULT);
    v9x_u32 fog = v9x_i9xx_fs_swizzle(
        V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_CONST, g->fog_constant),
        V9X_I9XX_FS_SEL_X, V9X_I9XX_FS_SEL_Y, V9X_I9XX_FS_SEL_Z,
        V9X_I9XX_FS_SEL_ZERO);
    v9x_u32 factor = v9x_i9xx_fs_swizzle(
        V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_T, g->fog_set),
        V9X_I9XX_FS_SEL_X, V9X_I9XX_FS_SEL_X, V9X_I9XX_FS_SEL_X,
        V9X_I9XX_FS_SEL_ONE);

    v9x_i9xx_ps20_define(g, g->fog_colour);
    v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_R,
                       V9X_I9XX_PS20_R_WORK, V9X_I9XX_FS_MASK_XYZW, V9X_TRUE,
                       v9x_i9xx_ps20_r(g->fog_colour), 0ul, 0ul);
    v9x_i9xx_ps20_r_op(g, V9X_I9XX_FS_A0_ADD, V9X_I9XX_PS20_R_RESULT,
                       V9X_I9XX_FS_MASK_XYZW, work,
                       v9x_i9xx_fs_negate(fog, V9X_I9XX_FS_MASK_XYZW), 0ul);
    v9x_i9xx_ps20_emit(g, V9X_I9XX_FS_A0_MAD, V9X_I9XX_FS_REG_TYPE_OC, 0ul,
                       V9X_I9XX_FS_MASK_XYZW, V9X_FALSE, result, factor, fog);
}

/* A 1.1-1.4 program's body, then r0 into oC, or into fog. */
static void v9x_i9xx_ps20_body1x(V9X_I9XX_PS20_GEN *g)
{
    const V9X_SM_PROGRAM *program = g->program;
    v9x_u32 i;

    v9x_i9xx_ps20_sets1x(g);
    v9x_i9xx_ps20_declare1x(g);
    if (g->desc->fog != 0ul) {
        v9x_i9xx_ps20_fog_declare(g);
    }
    for (i = 0ul; i < program->count && g->failed == V9X_STATUS_OK; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        const V9X_SM_INST *next = i + 1ul < program->count
                                      ? &program->inst[i + 1ul] : 0;

        switch (inst->op) {
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_COMMENT:
        case V9X_SM_OP_END:
            continue;
        default:
            break;
        }
        if (g->ps14 && (inst->op == V9X_SM_OP_PHASE ||
                        inst->op == V9X_SM_OP_TEX ||
                        inst->op == V9X_SM_OP_TEXCOORD ||
                        inst->op == V9X_SM_OP_TEXKILL ||
                        inst->op == V9X_SM_OP_TEXDEPTH)) {
            v9x_i9xx_ps20_texture14(g, inst);
            continue;
        }
        if (!g->ps14 && v9x_i9xx_ps20_is_texture1x(inst->op)) {
            v9x_i9xx_ps20_texture1x(g, inst);
            continue;
        }
        /* A co-issued pair: the first half's result waits in R11 while
         * the second reads its sources, then moves to its register. */
        if (next != 0 && (next->flags & V9X_SM_INST_COISSUE) != 0u) {
            v9x_u32 nr;

            g->hold = 1ul;
            v9x_i9xx_ps20_arith1x(g, inst);
            g->hold = 0ul;
            v9x_i9xx_ps20_arith1x(g, next);
            if (v9x_i9xx_ps20_dest1x(g, &inst->dst, &nr)) {
                v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV,
                                V9X_I9XX_FS_REG_TYPE_R, nr, inst->dst.mask,
                                V9X_FALSE,
                                v9x_i9xx_ps20_r(V9X_I9XX_PS20_R_HOLD), 0ul,
                                0ul);
            }
            ++i;
            continue;
        }
        v9x_i9xx_ps20_arith1x(g, inst);
    }
    if (g->failed == V9X_STATUS_OK && g->desc->fog == 0ul) {
        V9X_SM_REG reg;

        reg.file = V9X_SM_FILE_TEMP;
        reg.index = 0u;
        reg.swizzle = V9X_I9XX_PS20_IDENTITY;
        reg.mod = V9X_SM_SRC_NONE;
        reg.rel = 0u;
        v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV, V9X_I9XX_FS_REG_TYPE_OC,
                        0ul, V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                        v9x_i9xx_ps20_plain1x(g, &reg), 0ul, 0ul);
    }
}

v9x_status v9x_i9xx_ps20_build(v9x_u32 *out, v9x_u32 capacity,
                               const V9X_SM_PROGRAM *program,
                               const struct v9x_i9xx_ps20_desc *desc,
                               v9x_u32 *used,
                               struct v9x_i9xx_ps20_info *info)
{
    V9X_I9XX_PS20_GEN g;
    v9x_status status;
    v9x_u32 i;

    *used = 0ul;
    info->units = 0ul;
    if (program == 0 || desc == 0 || program->pixel == 0ul ||
        !((program->major == 2ul && program->minor == 0ul) ||
          (program->major == 1ul && program->minor >= 1ul &&
           program->minor <= 4ul))) {
        return V9X_STATUS_UNSUPPORTED;
    }
    g.program = program;
    g.desc = desc;
    g.defined = 0ul;
    g.units = 0ul;
    g.ps14 = program->major == 1ul && program->minor == 4ul;
    g.pads = 0ul;
    g.hold = 0ul;
    g.samplers = 0ul;
    g.fog_set = 0ul;
    g.fog_constant = 0ul;
    g.fog_colour = 0ul;
    for (i = 0ul; i < V9X_I9XX_PS20_SAMPLERS; ++i) {
        g.unit_of[i] = V9X_I9XX_PS20_NO_UNIT;
    }
    g.failed = V9X_STATUS_OK;
    v9x_i9xx_fs_begin(&g.fs, out, capacity);
    if (program->major == 1ul) {
        v9x_i9xx_ps20_body1x(&g);
    } else {
        v9x_i9xx_ps20_declare(&g);
        if (desc->fog != 0ul) {
            v9x_i9xx_ps20_fog_declare(&g);
        }
    }

    for (i = 0ul; program->major == 2ul && i < program->count &&
                  g.failed == V9X_STATUS_OK; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u) {
            v9x_i9xx_ps20_fail(&g, V9X_STATUS_UNSUPPORTED);
            break;
        }
        switch (inst->op) {
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_COMMENT:
        case V9X_SM_OP_END:
            break;
        case V9X_SM_OP_TEX:
            v9x_i9xx_ps20_texld(&g, inst);
            break;
        case V9X_SM_OP_TEXKILL:
            v9x_i9xx_ps20_texkill(&g, inst);
            break;
        case V9X_SM_OP_LRP:
            v9x_i9xx_ps20_lrp(&g, inst, v9x_i9xx_ps20_sat(inst));
            break;
        case V9X_SM_OP_POW:
            v9x_i9xx_ps20_pow(&g, inst, v9x_i9xx_ps20_sat(inst));
            break;
        case V9X_SM_OP_NRM:
            v9x_i9xx_ps20_nrm(&g, inst, v9x_i9xx_ps20_sat(inst));
            break;
        case V9X_SM_OP_CRS:
            v9x_i9xx_ps20_crs(&g, inst, v9x_i9xx_ps20_sat(inst));
            break;
        case V9X_SM_OP_SINCOS:
            v9x_i9xx_ps20_sincos(&g, inst, v9x_i9xx_ps20_sat(inst));
            break;
        case V9X_SM_OP_M4X4:
        case V9X_SM_OP_M4X3:
        case V9X_SM_OP_M3X4:
        case V9X_SM_OP_M3X3:
        case V9X_SM_OP_M3X2:
            v9x_i9xx_ps20_matrix(&g, inst, v9x_i9xx_ps20_sat(inst));
            break;
        default:
            if (v9x_i9xx_ps20_alu_opcode(inst->op) == 0ul) {
                v9x_i9xx_ps20_fail(&g, V9X_STATUS_UNSUPPORTED);
            } else {
                v9x_i9xx_ps20_arith(&g, inst);
            }
            break;
        }
    }
    if (desc->fog != 0ul && g.failed == V9X_STATUS_OK) {
        v9x_i9xx_ps20_fog(&g);
    }
    status = v9x_i9xx_fs_end(&g.fs, used);
    if (g.failed != V9X_STATUS_OK) {
        *used = 0ul;
        return g.failed;
    }
    if (status != V9X_STATUS_OK) {
        *used = 0ul;
        return status;
    }
    info->units = g.units;
    info->samplers = g.samplers;
    info->fog_set = g.fog_set;
    info->fog_constant = g.fog_constant;
    for (i = 0ul; i < V9X_I9XX_PS20_UNITS; ++i) {
        info->unit_sampler[i] = i < g.units ? g.unit_sampler[i] : 0ul;
    }
    return V9X_STATUS_OK;
}
