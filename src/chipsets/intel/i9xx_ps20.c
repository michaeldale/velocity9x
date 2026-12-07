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

typedef struct v9x_i9xx_ps20_gen {
    struct v9x_i9xx_fs fs;
    const V9X_SM_PROGRAM *program;
    v9x_u32 defined;        /* bit n: Rn (n < 12) holds a whole value */
    v9x_status failed;
} V9X_I9XX_PS20_GEN;

typedef union v9x_i9xx_ps20_float {
    float f;
    v9x_u32 bits;
} V9X_I9XX_PS20_FLOAT;

void v9x_i9xx_ps20_constants(const V9X_SM_PROGRAM *program,
                             const float (*app)[4],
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
}

/* ------------------------------------------------------------------ */
/* Operands                                                            */
/* ------------------------------------------------------------------ */

static v9x_u32 v9x_i9xx_ps20_r(v9x_u32 nr)
{
    return V9X_I9XX_FS_SRC(V9X_I9XX_FS_REG_TYPE_R, nr);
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
    if (dst->file == V9X_SM_FILE_TEMP &&
        dst->index < V9X_I9XX_PS20_R_SHADER) {
        if ((g->defined & (1ul << dst->index)) == 0ul &&
            dst->mask != V9X_I9XX_FS_MASK_XYZW) {
            v9x_i9xx_fs_alu(&g->fs, V9X_I9XX_FS_A0_MOV,
                            V9X_I9XX_FS_REG_TYPE_R, dst->index,
                            V9X_I9XX_FS_MASK_XYZW, V9X_FALSE,
                            v9x_i9xx_ps20_zero(), 0ul, 0ul);
        }
        g->defined |= 1ul << dst->index;
        *type = V9X_I9XX_FS_REG_TYPE_R;
        *nr = dst->index;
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

static void v9x_i9xx_ps20_arith(V9X_I9XX_PS20_GEN *g,
                                const V9X_SM_INST *inst)
{
    v9x_u32 opcode = v9x_i9xx_ps20_alu_opcode(inst->op);
    v9x_u32 operands = v9x_i9xx_ps20_operands(opcode);
    v9x_u32 srcs[3];
    v9x_u32 saturate = (inst->dst.mod & V9X_SM_DST_SAT) != 0u
                           ? V9X_TRUE : V9X_FALSE;
    v9x_u32 type;
    v9x_u32 nr;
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
    if (!v9x_i9xx_ps20_dest(g, &inst->dst, &type, &nr)) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    v9x_i9xx_ps20_emit(g, opcode, type, nr, inst->dst.mask, saturate,
                       srcs[0], srcs[1], srcs[2]);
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

    if (inst->sources < 2u || inst->src[1].file != V9X_SM_FILE_SAMPLER ||
        inst->src[1].index >= V9X_I9XX_PS20_SAMPLERS) {
        v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
        return;
    }
    v9x_i9xx_ps20_address(g, &inst->src[0], &addr_type, &addr_nr);
    if (inst->dst.mask == V9X_I9XX_FS_MASK_XYZW &&
        (inst->dst.mod & V9X_SM_DST_SAT) == 0u &&
        v9x_i9xx_ps20_dest(g, &inst->dst, &type, &nr)) {
        v9x_i9xx_fs_tex(&g->fs, opcode, type, nr, inst->src[1].index,
                        addr_type, addr_nr);
        return;
    }
    v9x_i9xx_fs_tex(&g->fs, opcode, V9X_I9XX_FS_REG_TYPE_R,
                    V9X_I9XX_PS20_R_WORK, inst->src[1].index, addr_type,
                    addr_nr);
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
            if (inst->dst.index >= V9X_I9XX_PS20_SAMPLERS) {
                v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
            } else if (inst->imm[2] == V9X_I9XX_PS20_TYPE_2D) {
                v9x_i9xx_fs_dcl_s(&g->fs, inst->dst.index,
                                  V9X_I9XX_FS_D0_SAMPLE_2D);
            } else if (inst->imm[2] == V9X_I9XX_PS20_TYPE_CUBE) {
                v9x_i9xx_fs_dcl_s(&g->fs, inst->dst.index,
                                  V9X_I9XX_FS_D0_SAMPLE_CUBE);
            } else if (inst->imm[2] == V9X_I9XX_PS20_TYPE_VOLUME) {
                v9x_i9xx_fs_dcl_s(&g->fs, inst->dst.index,
                                  V9X_I9XX_FS_D0_SAMPLE_VOLUME);
            } else {
                v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
            }
            break;
        default:
            v9x_i9xx_ps20_fail(g, V9X_STATUS_UNSUPPORTED);
            break;
        }
    }
}

v9x_status v9x_i9xx_ps20_build(v9x_u32 *out, v9x_u32 capacity,
                               const V9X_SM_PROGRAM *program,
                               const struct v9x_i9xx_ps20_desc *desc,
                               v9x_u32 *used)
{
    V9X_I9XX_PS20_GEN g;
    v9x_status status;
    v9x_u32 i;

    (void)desc;
    *used = 0ul;
    if (program == 0 || program->pixel == 0ul || program->major != 2ul ||
        program->minor != 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    g.program = program;
    g.defined = 0ul;
    g.failed = V9X_STATUS_OK;
    v9x_i9xx_fs_begin(&g.fs, out, capacity);
    v9x_i9xx_ps20_declare(&g);

    for (i = 0ul; i < program->count && g.failed == V9X_STATUS_OK; ++i) {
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
        default:
            if (v9x_i9xx_ps20_alu_opcode(inst->op) == 0ul) {
                v9x_i9xx_ps20_fail(&g, V9X_STATUS_UNSUPPORTED);
            } else {
                v9x_i9xx_ps20_arith(&g, inst);
            }
            break;
        }
    }
    status = v9x_i9xx_fs_end(&g.fs, used);
    if (g.failed != V9X_STATUS_OK) {
        *used = 0ul;
        return g.failed;
    }
    return status;
}
