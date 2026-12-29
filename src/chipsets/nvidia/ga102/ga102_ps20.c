/*
 * Pixel shaders 2.0, and 1.1 to 1.4, as GA102 pixel programs. See
 * velocity9x\ga102_ps20.h for what a program expects.
 *
 * The rules are the reference interpreter's (d3d_shader9_ref.c). Where the
 * chip's instruction differs from the rule, the program adds what is
 * missing:
 *
 *   rsq, log, pow   of |x|, a source modifier.
 *   log      the chip gives -infinity for 0, the rule -FLT_MAX: a maximum.
 *   pow      2^(src1 log2|src0|) with the multiply in which zero wins, so
 *            0^0 is 2^0 = 1 and not a number that is none.
 *   nrm      1/sqrt of the dot product held to FLT_MAX, so that a zero
 *            vector gives zeros.
 *   sincos   the chip takes turns, not radians.
 *   frc      x - floor(x): there is no fraction instruction.
 *   rcp      of -0 is -infinity here, +infinity in the interpreter; the
 *            page gives no sign. Not reconciled.
 *
 * The chip is scalar: each channel is its own instruction, with negation,
 * |x| and a clamp to [0, 1] as modifiers. A channel is written straight to
 * its destination unless a later channel would then read what this one
 * wrote; then all are computed into result registers first. 1.x results
 * always are: they are shifted and held to a range before they count.
 *
 * Kills come last: a kill changes no value, and keeping it after every
 * fetch leaves the fetches' derivatives with whole quads. What texkill tests
 * is folded into a running minimum, as a temporary may change later.
 *
 * Registers. A fetch wants its coordinates and its result on a multiple of
 * four, which each shader register is:
 *
 *   R0-R3    oC0; a 1.x program's r0, which is its colour
 *   R4       an intermediate;  R7 a second one
 *   R5       the depth, where the chip looks for it beside a colour
 *   R6       w
 *   R8-R11   an instruction's result channels;  R12-R15 a co-issued one's
 *   R16-R19  a fetch's coordinates;  R20-R23 its result
 *   R24-R26  sources that needed an instruction of their own
 *   R27      the kill minimum;  R28 a fetch's bias;  R29 the fog factor
 *   R30, R31 the texm3x pad rows
 *   R32 on   the temporaries, 1.1 to 1.3's texture registers, coordinates
 *            and colours that the program names, four registers each
 */
#include "velocity9x/ga102_ps20.h"
#include "velocity9x/ga102_shader.h"

#define V9X_GA102_PS20_R_OC          0ul
#define V9X_GA102_PS20_R_WORK        4ul
#define V9X_GA102_PS20_R_DEPTH       5ul
#define V9X_GA102_PS20_R_W           6ul
#define V9X_GA102_PS20_R_WORK2       7ul
#define V9X_GA102_PS20_R_RESULT      8ul
#define V9X_GA102_PS20_R_RESULT2     12ul
#define V9X_GA102_PS20_R_COORDS      16ul
#define V9X_GA102_PS20_R_TEXEL       20ul
#define V9X_GA102_PS20_R_SOURCE      24ul
#define V9X_GA102_PS20_R_KILL        27ul
#define V9X_GA102_PS20_R_BIAS        28ul
#define V9X_GA102_PS20_R_FOG         29ul
#define V9X_GA102_PS20_R_PAD         30ul
#define V9X_GA102_PS20_R_FIRST       32ul

/* The varying whose reciprocal is w. */
#define V9X_GA102_PS20_ATTR_W        0x07cul
#define V9X_GA102_PS20_PRED          0ul
/* As ga102_ps11.c: two registers over those named. */
#define V9X_GA102_PS20_REGS_KEPT     2ul

/* The version's registers (um\d3dhal.h). 1.4 has six temporaries, 1.1 to
 * 1.3 two and four texture registers. */
#define V9X_GA102_PS20_TEMPS         12ul
#define V9X_GA102_PS20_COLOURS       2ul
#define V9X_GA102_PS20_TEXCOORDS     8ul
#define V9X_GA102_PS20_TREGS         4ul
#define V9X_GA102_PS20_STAGES        8ul
/* 1.4's texdepth reads r5. */
#define V9X_GA102_PS20_DEPTH_TEMP    5ul
#define V9X_GA102_PS20_NONE          0xfffffffful
#define V9X_GA102_PS20_IDENTITY      0xe4u

/* dcl's sampler types (shader9.h). */
#define V9X_GA102_PS20_2D            2ul
#define V9X_GA102_PS20_CUBE          3ul
#define V9X_GA102_PS20_VOLUME        4ul

/* Floats' bits. */
#define V9X_GA102_PS20_HALF          0x3f000000ul
#define V9X_GA102_PS20_MINUS_HALF    0xbf000000ul
#define V9X_GA102_PS20_ONE           0x3f800000ul
#define V9X_GA102_PS20_MINUS_ONE     0xbf800000ul
#define V9X_GA102_PS20_SIGN          0x80000000ul
#define V9X_GA102_PS20_FLT_MAX       0x7f7ffffful
#define V9X_GA102_PS20_INV_TWO_PI    0x3e22f983ul

#define R(n)    V9X_GA102_SH_R(n)
#define RZ      V9X_GA102_SH_RZ
#define IMM     V9X_GA102_SH_IMM
#define NEG(x)  V9X_GA102_SH_NEG(x)
#define ABS(x)  V9X_GA102_SH_ABS(x)
#define SAT(x)  V9X_GA102_SH_SAT(x)
#define C(word) V9X_GA102_SH_C(0ul, (word) * 4ul)

typedef struct v9x_ga102_ps20_gen {
    struct v9x_ga102_sh sh;
    const struct v9x_ga102_ps20_desc *desc;
    v9x_u32 ps1x;
    v9x_u32 ps14;
    v9x_u32 max1x;          /* the 1.x range's end, a float's bits */
    /* Each shader register's first, or NONE when nothing names it. */
    v9x_u32 temp[V9X_GA102_PS20_TEMPS];
    v9x_u32 treg[V9X_GA102_PS20_TREGS];
    v9x_u32 coords[V9X_GA102_PS20_TEXCOORDS];
    v9x_u32 colour[V9X_GA102_PS20_COLOURS];
    v9x_u32 next;
    v9x_u32 type[V9X_GA102_PS20_SAMPLERS];
    /* Channels read before they are written, which read zero, and those
     * written so far: four bits a register. */
    v9x_u32 temp_zero[V9X_GA102_PS20_TEMPS];
    v9x_u32 temp_written[V9X_GA102_PS20_TEMPS];
    v9x_u32 treg_zero[V9X_GA102_PS20_TREGS];
    v9x_u32 treg_written[V9X_GA102_PS20_TREGS];
    v9x_u32 oc_written;
    v9x_u32 pads;           /* texm3x pad rows so far */
    v9x_u32 kills;
    v9x_u32 depth;
    v9x_u32 unsupported;
} V9X_GA102_PS20_GEN;

typedef union v9x_ga102_ps20_float {
    float f;
    v9x_u32 bits;
} V9X_GA102_PS20_FLOAT;

/* ---- Constants. ---- */

static v9x_u32 v9x_ga102_ps20_bits(float value)
{
    V9X_GA102_PS20_FLOAT u;

    u.f = value;
    return u.bits;
}

/* Held to [-1, 1]; not a number becomes -1, as in the interpreter. */
static v9x_u32 v9x_ga102_ps20_held(v9x_u32 bits)
{
    V9X_GA102_PS20_FLOAT u;

    u.bits = bits;
    if (!(u.f >= -1.0f)) {
        return V9X_GA102_PS20_MINUS_ONE;
    }
    return u.f > 1.0f ? V9X_GA102_PS20_ONE : bits;
}

void v9x_ga102_ps20_constants(const V9X_SM_PROGRAM *program,
                              const float (*c)[4], v9x_u32 c_count,
                              const V9X_SM_STAGES *stages,
                              v9x_u32 out[V9X_GA102_PS20_C_WORDS])
{
    v9x_u32 count = program->major == 1ul ? 8ul : V9X_GA102_PS20_CONSTANTS;
    const V9X_SM_INST *inst;
    v9x_u32 index;
    v9x_u32 k;

    for (index = 0ul; index < V9X_GA102_PS20_C_WORDS; ++index) {
        out[index] = 0ul;
    }
    for (index = 0ul; index < count && index < c_count && c != 0; ++index) {
        for (k = 0ul; k < 4ul; ++k) {
            out[index * 4ul + k] = v9x_ga102_ps20_bits(c[index][k]);
        }
    }
    for (index = 0ul; index < program->count; ++index) {
        inst = &program->inst[index];
        if (inst->op != V9X_SM_OP_DEF || inst->dst.index >= count) {
            continue;
        }
        for (k = 0ul; k < 4ul; ++k) {
            out[inst->dst.index * 4ul + k] = inst->imm[k];
        }
    }
    if (program->major != 1ul) {
        return;
    }
    for (index = 0ul; index < count * 4ul; ++index) {
        out[index] = v9x_ga102_ps20_held(out[index]);
    }
    for (index = 0ul; index < V9X_GA102_PS20_STAGES && stages != 0;
         ++index) {
        for (k = 0ul; k < 4ul; ++k) {
            out[V9X_GA102_PS20_C_BUMP + index * 4ul + k] =
                v9x_ga102_ps20_bits(stages->bump[index][k]);
        }
        for (k = 0ul; k < 2ul; ++k) {
            out[V9X_GA102_PS20_C_LUMINANCE + index * 2ul + k] =
                v9x_ga102_ps20_bits(stages->luminance[index][k]);
        }
    }
}

/* ---- What a program names. ---- */

/* 1.1 to 1.3's texture instructions, which name a stage by their
 * destination: whether one looks its texture up. */
static int v9x_ga102_ps20_looks_up1x(v9x_u32 op)
{
    switch (op) {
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
        return 1;
    default:
        return 0;
    }
}

static int v9x_ga102_ps20_texture1x(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_TEXCOORD:
    case V9X_SM_OP_TEXKILL:
    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X3PAD:
    case V9X_SM_OP_TEXM3X2DEPTH:
    case V9X_SM_OP_TEXM3X3:
    case V9X_SM_OP_TEXDP3:
        return 1;
    default:
        return v9x_ga102_ps20_looks_up1x(op);
    }
}

void v9x_ga102_ps20_scan(const V9X_SM_PROGRAM *program,
                         struct v9x_ga102_ps20_samplers *samplers)
{
    const V9X_SM_INST *inst;
    v9x_u32 bit;
    v9x_u32 index;

    samplers->used = 0ul;
    samplers->cube = 0ul;
    samplers->volume = 0ul;
    for (index = 0ul; index < program->count; ++index) {
        inst = &program->inst[index];
        if (program->major == 1ul) {
            if (v9x_ga102_ps20_looks_up1x(inst->op) &&
                inst->dst.index < V9X_GA102_PS20_STAGES) {
                bit = 1ul << inst->dst.index;
                samplers->used |= bit;
                if (inst->op == V9X_SM_OP_TEXM3X3TEX ||
                    inst->op == V9X_SM_OP_TEXM3X3SPEC ||
                    inst->op == V9X_SM_OP_TEXM3X3VSPEC) {
                    samplers->cube |= bit;
                }
            }
            continue;
        }
        if (inst->op == V9X_SM_OP_TEX &&
            inst->src[1].index < V9X_GA102_PS20_SAMPLERS) {
            samplers->used |= 1ul << inst->src[1].index;
        }
        if (inst->op == V9X_SM_OP_DCL &&
            inst->dst.file == V9X_SM_FILE_SAMPLER &&
            inst->dst.index < V9X_GA102_PS20_SAMPLERS) {
            bit = 1ul << inst->dst.index;
            if (inst->imm[2] == V9X_GA102_PS20_CUBE) {
                samplers->cube |= bit;
            } else if (inst->imm[2] == V9X_GA102_PS20_VOLUME) {
                samplers->volume |= bit;
            }
        }
    }
    samplers->cube &= samplers->used;
    samplers->volume &= samplers->used;
}

/* The register file's entry n takes four registers, once. */
static void v9x_ga102_ps20_name(V9X_GA102_PS20_GEN *gen, v9x_u32 *file,
                                v9x_u32 entries, v9x_u32 n)
{
    if (n >= entries) {
        gen->unsupported = 1ul;
        return;
    }
    if (file[n] == V9X_GA102_PS20_NONE) {
        file[n] = gen->next;
        gen->next += 4ul;
    }
}

/* Four channels a swizzle picks, as a mask. */
static v9x_u32 v9x_ga102_ps20_picks(v9x_u32 swizzle)
{
    return (1ul << (swizzle & 3ul)) | (1ul << ((swizzle >> 2) & 3ul)) |
           (1ul << ((swizzle >> 4) & 3ul)) | (1ul << ((swizzle >> 6) & 3ul));
}

static void v9x_ga102_ps20_name_source(V9X_GA102_PS20_GEN *gen,
                                       const V9X_SM_REG *src)
{
    v9x_u32 n = src->index;
    v9x_u32 reads = v9x_ga102_ps20_picks(src->swizzle);

    if (src->rel != 0u) {
        gen->unsupported = 1ul;
        return;
    }
    switch (src->file) {
    case V9X_SM_FILE_TEMP:
        v9x_ga102_ps20_name(gen, gen->temp, V9X_GA102_PS20_TEMPS, n);
        if (n < V9X_GA102_PS20_TEMPS) {
            gen->temp_zero[n] |= reads & ~gen->temp_written[n];
        }
        break;
    case V9X_SM_FILE_INPUT:
        v9x_ga102_ps20_name(gen, gen->colour, V9X_GA102_PS20_COLOURS, n);
        break;
    case V9X_SM_FILE_TEXTURE:
        if (gen->ps1x != 0ul && gen->ps14 == 0ul) {
            v9x_ga102_ps20_name(gen, gen->treg, V9X_GA102_PS20_TREGS, n);
            if (n < V9X_GA102_PS20_TREGS) {
                gen->treg_zero[n] |= reads & ~gen->treg_written[n];
            }
        } else {
            v9x_ga102_ps20_name(gen, gen->coords, V9X_GA102_PS20_TEXCOORDS,
                                n);
        }
        break;
    case V9X_SM_FILE_CONST:
    case V9X_SM_FILE_SAMPLER:
        break;
    default:
        gen->unsupported = 1ul;
        break;
    }
}

static void v9x_ga102_ps20_name_result(V9X_GA102_PS20_GEN *gen,
                                       const V9X_SM_REG *dst, v9x_u32 mask)
{
    v9x_u32 n = dst->index;

    if (dst->rel != 0u) {
        gen->unsupported = 1ul;
        return;
    }
    switch (dst->file) {
    case V9X_SM_FILE_TEMP:
        v9x_ga102_ps20_name(gen, gen->temp, V9X_GA102_PS20_TEMPS, n);
        if (n < V9X_GA102_PS20_TEMPS) {
            gen->temp_written[n] |= mask;
        }
        break;
    case V9X_SM_FILE_TEXTURE:
        if (gen->ps1x == 0ul || gen->ps14 != 0ul) {
            gen->unsupported = 1ul;
            break;
        }
        v9x_ga102_ps20_name(gen, gen->treg, V9X_GA102_PS20_TREGS, n);
        if (n < V9X_GA102_PS20_TREGS) {
            gen->treg_written[n] |= mask;
        }
        break;
    case V9X_SM_FILE_COLOROUT:
        if (n != 0ul) {
            gen->unsupported = 1ul;
        }
        gen->oc_written |= mask;
        break;
    case V9X_SM_FILE_DEPTHOUT:
        gen->depth = 1ul;
        break;
    default:
        gen->unsupported = 1ul;
        break;
    }
}

/* A 1.1 to 1.3 texture instruction: its stage's coordinate set, and the two
 * before for texm3x3vspec, whose w it reads. */
static void v9x_ga102_ps20_name_stage(V9X_GA102_PS20_GEN *gen,
                                      const V9X_SM_INST *inst)
{
    v9x_u32 stage = inst->dst.index;
    v9x_u32 back;

    if (stage >= V9X_GA102_PS20_TREGS) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_ga102_ps20_name(gen, gen->coords, V9X_GA102_PS20_TEXCOORDS, stage);
    for (back = 1ul; back <= 2ul && inst->op == V9X_SM_OP_TEXM3X3VSPEC;
         ++back) {
        if (stage < back) {
            gen->unsupported = 1ul;
            return;
        }
        v9x_ga102_ps20_name(gen, gen->coords, V9X_GA102_PS20_TEXCOORDS,
                            stage - back);
    }
}

/* Rows of a matrix form, and the channels each multiplies. */
static void v9x_ga102_ps20_matrix_size(v9x_u32 op, v9x_u32 *rows,
                                       v9x_u32 *columns)
{
    *rows = op == V9X_SM_OP_M4X4 || op == V9X_SM_OP_M3X4 ? 4ul :
            op == V9X_SM_OP_M3X2 ? 2ul : 3ul;
    *columns = op == V9X_SM_OP_M4X4 || op == V9X_SM_OP_M4X3 ? 4ul : 3ul;
}

static void v9x_ga102_ps20_name_inst(V9X_GA102_PS20_GEN *gen,
                                     const V9X_SM_INST *inst)
{
    v9x_u32 s;

    if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u) {
        gen->unsupported = 1ul;
        return;
    }
    if (inst->op == V9X_SM_OP_DCL) {
        if (inst->dst.file == V9X_SM_FILE_SAMPLER &&
            inst->dst.index < V9X_GA102_PS20_SAMPLERS) {
            gen->type[inst->dst.index] = inst->imm[2];
        }
        return;
    }
    if (inst->op == V9X_SM_OP_NOP || inst->op == V9X_SM_OP_DEF) {
        return;
    }
    if (inst->op == V9X_SM_OP_PHASE) {
        return;             /* the alphas are cleared where it stands */
    }
    if (inst->op == V9X_SM_OP_TEXDEPTH) {
        v9x_ga102_ps20_name(gen, gen->temp, V9X_GA102_PS20_TEMPS,
                            V9X_GA102_PS20_DEPTH_TEMP);
        gen->temp_zero[V9X_GA102_PS20_DEPTH_TEMP] |=
            3ul & ~gen->temp_written[V9X_GA102_PS20_DEPTH_TEMP];
        gen->depth = 1ul;
        return;
    }
    for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
        V9X_SM_REG src = inst->src[s];
        v9x_u32 rows = 1ul;
        v9x_u32 columns;

        if (src.file == V9X_SM_FILE_SAMPLER &&
            (inst->op != V9X_SM_OP_TEX || s != 1ul)) {
            gen->unsupported = 1ul;
            return;
        }
        if (inst->op >= V9X_SM_OP_M4X4 && inst->op <= V9X_SM_OP_M3X2 &&
            s == 1ul) {
            v9x_ga102_ps20_matrix_size(inst->op, &rows, &columns);
        }
        for (; rows != 0ul; --rows) {
            v9x_ga102_ps20_name_source(gen, &src);
            ++src.index;
        }
    }
    if (gen->ps1x != 0ul && gen->ps14 == 0ul &&
        v9x_ga102_ps20_texture1x(inst->op)) {
        v9x_ga102_ps20_name_stage(gen, inst);
        if (inst->op == V9X_SM_OP_TEXKILL) {
            gen->kills = 1ul;
        } else if (inst->op == V9X_SM_OP_TEXM3X2DEPTH) {
            gen->depth = 1ul;
        } else if (inst->op != V9X_SM_OP_TEXM3X2PAD &&
                   inst->op != V9X_SM_OP_TEXM3X3PAD) {
            v9x_ga102_ps20_name_result(gen, &inst->dst, 0xful);
        }
        return;
    }
    if (inst->op == V9X_SM_OP_TEXKILL) {
        V9X_SM_REG tested = inst->dst;

        tested.swizzle = 0x24u;             /* x y z, and x again */
        v9x_ga102_ps20_name_source(gen, &tested);
        gen->kills = 1ul;
        return;
    }
    v9x_ga102_ps20_name_result(gen, &inst->dst,
                               inst->op == V9X_SM_OP_SINCOS
                                   ? inst->dst.mask & 3ul
                                   : inst->dst.mask);
}

/* ---- Operands. ---- */

static v9x_u32 v9x_ga102_ps20_plain(v9x_u32 operand)
{
    return operand & ~V9X_GA102_SH_MODS;
}

static int v9x_ga102_ps20_is_reg(v9x_u32 operand)
{
    return (operand >> V9X_GA102_SH_FILE_SHIFT) == V9X_GA102_SH_FILE_R;
}

/* The operand as a register, a constant moved to source register slot; its
 * signs stay with it. */
static v9x_u32 v9x_ga102_ps20_reg(V9X_GA102_PS20_GEN *gen, v9x_u32 operand,
                                  v9x_u32 slot)
{
    v9x_u32 scratch = R(V9X_GA102_PS20_R_SOURCE + slot);

    if (v9x_ga102_ps20_is_reg(operand)) {
        return operand;
    }
    v9x_ga102_sh_mov(&gen->sh, scratch, v9x_ga102_ps20_plain(operand));
    return scratch | (operand & V9X_GA102_SH_MODS);
}

/* The operand with its signs in the value, which mov and sel need. */
static v9x_u32 v9x_ga102_ps20_signed(V9X_GA102_PS20_GEN *gen,
                                     v9x_u32 operand, v9x_u32 slot)
{
    v9x_u32 scratch = R(V9X_GA102_PS20_R_SOURCE + slot);

    if ((operand & V9X_GA102_SH_MODS) == 0ul) {
        return operand;
    }
    v9x_ga102_sh_fadd(&gen->sh, scratch, v9x_ga102_ps20_reg(gen, operand,
                                                            slot), RZ);
    return scratch;
}

/* The instructions with their operands put where the encoding has room for
 * a constant: one of them, and not the first. */
static void v9x_ga102_ps20_add(V9X_GA102_PS20_GEN *gen, v9x_u32 dst,
                               v9x_u32 a, v9x_u32 b)
{
    if (!v9x_ga102_ps20_is_reg(a) && v9x_ga102_ps20_is_reg(b)) {
        v9x_ga102_sh_fadd(&gen->sh, dst, b, a);
        return;
    }
    v9x_ga102_sh_fadd(&gen->sh, dst, v9x_ga102_ps20_reg(gen, a, 0ul), b);
}

static void v9x_ga102_ps20_mul(V9X_GA102_PS20_GEN *gen, v9x_u32 dst,
                               v9x_u32 a, v9x_u32 b)
{
    if (!v9x_ga102_ps20_is_reg(a) && v9x_ga102_ps20_is_reg(b)) {
        v9x_ga102_sh_fmul(&gen->sh, dst, b, a);
        return;
    }
    v9x_ga102_sh_fmul(&gen->sh, dst, v9x_ga102_ps20_reg(gen, a, 0ul), b);
}

static void v9x_ga102_ps20_mad(V9X_GA102_PS20_GEN *gen, v9x_u32 dst,
                               v9x_u32 a, v9x_u32 b, v9x_u32 c)
{
    v9x_u32 swap;

    if (!v9x_ga102_ps20_is_reg(a) && v9x_ga102_ps20_is_reg(b)) {
        swap = a;
        a = b;
        b = swap;
    }
    a = v9x_ga102_ps20_reg(gen, a, 0ul);
    if (!v9x_ga102_ps20_is_reg(b)) {
        c = v9x_ga102_ps20_reg(gen, c, 2ul);
    }
    v9x_ga102_sh_fmad(&gen->sh, dst, a, b, c);
}

static void v9x_ga102_ps20_least(V9X_GA102_PS20_GEN *gen, v9x_u32 dst,
                                 v9x_u32 a, v9x_u32 b, int largest)
{
    a = v9x_ga102_ps20_reg(gen, a, 0ul);
    if (largest) {
        v9x_ga102_sh_fmax(&gen->sh, dst, a, b);
    } else {
        v9x_ga102_sh_fmin(&gen->sh, dst, a, b);
    }
}

static void v9x_ga102_ps20_load(V9X_GA102_PS20_GEN *gen, v9x_u32 dst,
                                v9x_u32 bits)
{
    v9x_ga102_sh_imm(&gen->sh, bits);
    v9x_ga102_sh_mov(&gen->sh, dst, IMM);
}

static void v9x_ga102_ps20_add_bits(V9X_GA102_PS20_GEN *gen, v9x_u32 dst,
                                    v9x_u32 a, v9x_u32 bits)
{
    v9x_ga102_sh_imm(&gen->sh, bits);
    v9x_ga102_sh_fadd(&gen->sh, dst, a, IMM);
}

/* The first register of the one src names. */
static v9x_u32 v9x_ga102_ps20_base(const V9X_GA102_PS20_GEN *gen,
                                   const V9X_SM_REG *src)
{
    switch (src->file) {
    case V9X_SM_FILE_TEMP:
        return gen->temp[src->index];
    case V9X_SM_FILE_INPUT:
        return gen->colour[src->index];
    default:
        return gen->ps1x != 0ul && gen->ps14 == 0ul ? gen->treg[src->index]
                                                    : gen->coords[src->index];
    }
}

/*
 * Channel c of a source, swizzled and modified, as an operand: the shader
 * register or constant itself with its signs, or source register slot when
 * the modifier took an instruction. row steps the index, for the matrix
 * forms.
 */
static v9x_u32 v9x_ga102_ps20_source(V9X_GA102_PS20_GEN *gen,
                                     const V9X_SM_REG *src, v9x_u32 row,
                                     v9x_u32 c, v9x_u32 slot)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 lane = ((v9x_u32)src->swizzle >> (2ul * c)) & 3ul;
    v9x_u32 index = (v9x_u32)src->index + row;
    v9x_u32 scratch = R(V9X_GA102_PS20_R_SOURCE + slot);
    V9X_SM_REG at = *src;
    v9x_u32 x;

    at.index = (v9x_u16)index;
    if (src->file == V9X_SM_FILE_CONST) {
        x = index < (gen->ps1x != 0ul ? 8ul : V9X_GA102_PS20_CONSTANTS)
                ? C(V9X_GA102_PS20_C_CONST + index * 4ul + lane) : RZ;
    } else {
        x = R(v9x_ga102_ps20_base(gen, &at) + lane);
    }
    switch (src->mod) {
    case V9X_SM_SRC_NONE:
        return x;
    case V9X_SM_SRC_NEG:
        return NEG(x);
    case V9X_SM_SRC_ABS:
        return ABS(x);
    case V9X_SM_SRC_ABSNEG:
        return NEG(ABS(x));
    default:
        break;
    }
    x = v9x_ga102_ps20_reg(gen, x, slot);
    switch (src->mod) {
    case V9X_SM_SRC_BIAS:
        v9x_ga102_ps20_add_bits(gen, scratch, x, V9X_GA102_PS20_MINUS_HALF);
        return scratch;
    case V9X_SM_SRC_BIASNEG:
        v9x_ga102_ps20_add_bits(gen, scratch, x, V9X_GA102_PS20_MINUS_HALF);
        return NEG(scratch);
    case V9X_SM_SRC_SIGN:
    case V9X_SM_SRC_SIGNNEG:
        /* x + x is exact, so less 1 it is 2 x - 1. */
        v9x_ga102_sh_fadd(sh, scratch, x, x);
        v9x_ga102_ps20_add_bits(gen, scratch, scratch,
                                V9X_GA102_PS20_MINUS_ONE);
        return src->mod == V9X_SM_SRC_SIGN ? scratch : NEG(scratch);
    case V9X_SM_SRC_COMP:
        v9x_ga102_ps20_add_bits(gen, scratch, NEG(x), V9X_GA102_PS20_ONE);
        return scratch;
    case V9X_SM_SRC_X2:
        v9x_ga102_sh_fadd(sh, scratch, x, x);
        return scratch;
    case V9X_SM_SRC_X2NEG:
        v9x_ga102_sh_fadd(sh, scratch, x, x);
        return NEG(scratch);
    default:
        gen->unsupported = 1ul;
        return x;
    }
}

/* ---- Arithmetic. ---- */

/* The first register a destination's channels are in. */
static v9x_u32 v9x_ga102_ps20_target(const V9X_GA102_PS20_GEN *gen,
                                     const V9X_SM_REG *dst)
{
    if (dst->file == V9X_SM_FILE_COLOROUT) {
        return V9X_GA102_PS20_R_OC;
    }
    return dst->file == V9X_SM_FILE_TEMP ? gen->temp[dst->index]
                                         : gen->treg[dst->index];
}

/* How an instruction's channels come about. */
#define V9X_GA102_PS20_EACH    0ul  /* c from the sources' channel c */
#define V9X_GA102_PS20_ONCE    1ul  /* one value, then copied */
#define V9X_GA102_PS20_MIXED   2ul  /* from other channels too */

static v9x_u32 v9x_ga102_ps20_kind(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_DP3:
    case V9X_SM_OP_DP4:
    case V9X_SM_OP_DP2ADD:
    case V9X_SM_OP_RCP:
    case V9X_SM_OP_RSQ:
    case V9X_SM_OP_EXP:
    case V9X_SM_OP_EXPP:
    case V9X_SM_OP_LOG:
    case V9X_SM_OP_LOGP:
    case V9X_SM_OP_POW:
    case V9X_SM_OP_SINCOS:
        return V9X_GA102_PS20_ONCE;
    case V9X_SM_OP_CRS:
    case V9X_SM_OP_BEM:
    case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M4X3:
    case V9X_SM_OP_M3X4:
    case V9X_SM_OP_M3X3:
    case V9X_SM_OP_M3X2:
        return V9X_GA102_PS20_MIXED;
    default:
        return V9X_GA102_PS20_EACH;
    }
}

/* Whether a channel written straight to the destination would be read by a
 * later one. */
static int v9x_ga102_ps20_aliased(const V9X_SM_INST *inst)
{
    v9x_u32 kind = v9x_ga102_ps20_kind(inst->op);
    v9x_u32 lane;
    v9x_u32 s;
    v9x_u32 c;

    if (kind == V9X_GA102_PS20_ONCE) {
        return 0;
    }
    for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
        if (inst->src[s].file != inst->dst.file ||
            inst->src[s].index != inst->dst.index) {
            continue;
        }
        if (kind == V9X_GA102_PS20_MIXED) {
            return 1;
        }
        for (c = 0ul; c < 4ul; ++c) {
            lane = ((v9x_u32)inst->src[s].swizzle >> (2ul * c)) & 3ul;
            if ((inst->dst.mask & (1u << c)) != 0u && lane < c &&
                (inst->dst.mask & (1u << lane)) != 0u) {
                return 1;
            }
        }
    }
    return 0;
}

/* dst = the first count channels of src0 . src1's row. */
static void v9x_ga102_ps20_dot(V9X_GA102_PS20_GEN *gen, v9x_u32 dst,
                               const V9X_SM_INST *inst, v9x_u32 row,
                               v9x_u32 count)
{
    v9x_u32 a;
    v9x_u32 b;
    v9x_u32 c;

    for (c = 0ul; c < count; ++c) {
        a = v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, c, 0ul);
        b = v9x_ga102_ps20_source(gen, &inst->src[1], row, c, 1ul);
        if (c == 0ul) {
            v9x_ga102_ps20_mul(gen, dst, a, b);
        } else {
            v9x_ga102_ps20_mad(gen, dst, a, b, dst);
        }
    }
}

/* The instructions with one result, into work. */
static void v9x_ga102_ps20_once(V9X_GA102_PS20_GEN *gen,
                                const V9X_SM_INST *inst, v9x_u32 work)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 a;
    v9x_u32 b;

    switch (inst->op) {
    case V9X_SM_OP_DP3:
        v9x_ga102_ps20_dot(gen, work, inst, 0ul, 3ul);
        return;
    case V9X_SM_OP_DP4:
        v9x_ga102_ps20_dot(gen, work, inst, 0ul, 4ul);
        return;
    case V9X_SM_OP_DP2ADD:
        v9x_ga102_ps20_dot(gen, work, inst, 0ul, 2ul);
        v9x_ga102_ps20_add(gen, work, work,
                           v9x_ga102_ps20_source(gen, &inst->src[2], 0ul,
                                                 0ul, 2ul));
        return;
    default:
        break;
    }
    a = v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, 0ul, 0ul);
    switch (inst->op) {
    case V9X_SM_OP_RCP:
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP, a);
        return;
    case V9X_SM_OP_RSQ:
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RSQ,
                          ABS(v9x_ga102_ps20_plain(a)));
        return;
    case V9X_SM_OP_EXP:
    case V9X_SM_OP_EXPP:
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_EX2, a);
        return;
    case V9X_SM_OP_LOG:
    case V9X_SM_OP_LOGP:
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_LG2,
                          ABS(v9x_ga102_ps20_plain(a)));
        v9x_ga102_sh_imm(sh, V9X_GA102_PS20_FLT_MAX | V9X_GA102_PS20_SIGN);
        v9x_ga102_sh_fmax(sh, work, work, IMM);
        return;
    default:                /* POW */
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_LG2,
                          ABS(v9x_ga102_ps20_plain(a)));
        b = v9x_ga102_ps20_source(gen, &inst->src[1], 0ul, 0ul, 1ul);
        v9x_ga102_sh_fmul_dnz(sh, work, work, b);
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_EX2, work);
        return;
    }
}

/* sincos: x the cosine, y the sine. */
static void v9x_ga102_ps20_sincos(V9X_GA102_PS20_GEN *gen,
                                  const V9X_SM_INST *inst, v9x_u32 to)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 c;

    v9x_ga102_sh_imm(sh, V9X_GA102_PS20_INV_TWO_PI);
    v9x_ga102_sh_fmul(sh, work, v9x_ga102_ps20_reg(
                                    gen, v9x_ga102_ps20_source(
                                             gen, &inst->src[0], 0ul, 0ul,
                                             0ul), 0ul), IMM);
    for (c = 0ul; c < 2ul; ++c) {
        if ((inst->dst.mask & (1u << c)) != 0u) {
            v9x_ga102_sh_mufu(sh, R(to + c), c == 0ul ?
                                                 V9X_GA102_SH_MUFU_COS :
                                                 V9X_GA102_SH_MUFU_SIN,
                              work);
        }
    }
}

/* Channel c of an instruction whose channels mix the sources'. */
static void v9x_ga102_ps20_mixed(V9X_GA102_PS20_GEN *gen,
                                 const V9X_SM_INST *inst, v9x_u32 c,
                                 v9x_u32 out)
{
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 m;
    v9x_u32 y;
    v9x_u32 z;
    v9x_u32 rows;
    v9x_u32 columns;

    if (inst->op == V9X_SM_OP_CRS) {
        if (c == 3ul) {
            v9x_ga102_sh_mov(&gen->sh, out, RZ);
            return;
        }
        /* a.y b.z - a.z b.y, and so round. */
        y = (c + 1ul) % 3ul;
        z = (c + 2ul) % 3ul;
        v9x_ga102_ps20_mul(gen, work,
                           v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, z,
                                                 0ul),
                           v9x_ga102_ps20_source(gen, &inst->src[1], 0ul, y,
                                                 1ul));
        v9x_ga102_ps20_mad(gen, out,
                           v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, y,
                                                 0ul),
                           v9x_ga102_ps20_source(gen, &inst->src[1], 0ul, z,
                                                 1ul), NEG(work));
        return;
    }
    if (inst->op == V9X_SM_OP_BEM) {
        /* src0 + src1.r m[c] + src1.g m[2 + c], M the matrix of the stage
         * the destination's number names; r and g alone. */
        if (c > 1ul) {
            v9x_ga102_sh_mov(&gen->sh, out, RZ);
            return;
        }
        m = V9X_GA102_PS20_C_BUMP + 4ul * inst->dst.index + c;
        y = v9x_ga102_ps20_reg(
            gen, v9x_ga102_ps20_source(gen, &inst->src[1], 0ul, 0ul, 1ul),
            1ul);
        v9x_ga102_ps20_mad(gen, work, y, C(m),
                           v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, c,
                                                 0ul));
        y = v9x_ga102_ps20_reg(
            gen, v9x_ga102_ps20_source(gen, &inst->src[1], 0ul, 1ul, 1ul),
            1ul);
        v9x_ga102_ps20_mad(gen, out, y, C(m + 2ul), work);
        return;
    }
    v9x_ga102_ps20_matrix_size(inst->op, &rows, &columns);
    if (c >= rows) {
        v9x_ga102_sh_mov(&gen->sh, out, RZ);
        return;
    }
    v9x_ga102_ps20_dot(gen, out, inst, c, columns);
}

/* out = a compared with the bits ? src1 : src2, channel c. */
static void v9x_ga102_ps20_choose(V9X_GA102_PS20_GEN *gen,
                                  const V9X_SM_INST *inst, v9x_u32 c,
                                  v9x_u32 out, v9x_u32 cc, v9x_u32 bits)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 a = v9x_ga102_ps20_reg(
        gen, v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, c, 0ul), 0ul);
    v9x_u32 b;
    v9x_u32 d;

    v9x_ga102_sh_imm(sh, bits);
    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, cc, a, IMM);
    b = v9x_ga102_ps20_reg(
        gen, v9x_ga102_ps20_signed(
                 gen, v9x_ga102_ps20_source(gen, &inst->src[1], 0ul, c, 1ul),
                 1ul), 1ul);
    d = v9x_ga102_ps20_signed(
        gen, v9x_ga102_ps20_source(gen, &inst->src[2], 0ul, c, 2ul), 2ul);
    v9x_ga102_sh_sel(sh, out, b, d, V9X_GA102_PS20_PRED);
}

/*
 * Channel c of an instruction that takes the sources channel by channel.
 * sat clamps the result where the instruction can; 1 when it still has to
 * be.
 */
static int v9x_ga102_ps20_each(V9X_GA102_PS20_GEN *gen,
                               const V9X_SM_INST *inst, v9x_u32 c,
                               v9x_u32 out, int sat)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 to = sat ? SAT(out) : out;
    v9x_u32 a;
    v9x_u32 b;
    v9x_u32 d;

    if (inst->op == V9X_SM_OP_CMP) {
        v9x_ga102_ps20_choose(gen, inst, c, out, V9X_GA102_SH_CC_GE, 0ul);
        return sat;
    }
    if (inst->op == V9X_SM_OP_CND) {
        v9x_ga102_ps20_choose(gen, inst, c, out, V9X_GA102_SH_CC_GT,
                              V9X_GA102_PS20_HALF);
        return sat;
    }
    a = v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, c, 0ul);
    b = inst->sources > 1u
            ? v9x_ga102_ps20_source(gen, &inst->src[1], 0ul, c, 1ul) : RZ;
    d = inst->sources > 2u
            ? v9x_ga102_ps20_source(gen, &inst->src[2], 0ul, c, 2ul) : RZ;
    switch (inst->op) {
    case V9X_SM_OP_ADD:
        v9x_ga102_ps20_add(gen, to, a, b);
        return 0;
    case V9X_SM_OP_SUB:
        v9x_ga102_ps20_add(gen, to, a, b ^ V9X_GA102_SH_MOD_NEG);
        return 0;
    case V9X_SM_OP_MUL:
        v9x_ga102_ps20_mul(gen, to, a, b);
        return 0;
    case V9X_SM_OP_MAD:
        v9x_ga102_ps20_mad(gen, to, a, b, d);
        return 0;
    case V9X_SM_OP_MIN:
        v9x_ga102_ps20_least(gen, out, a, b, 0);
        return sat;
    case V9X_SM_OP_MAX:
        v9x_ga102_ps20_least(gen, out, a, b, 1);
        return sat;
    case V9X_SM_OP_LRP:
        /* a b + (1 - a) d as a (b - d) + d; d is read twice. */
        d = v9x_ga102_ps20_reg(gen, d, 2ul);
        v9x_ga102_ps20_add(gen, work, d ^ V9X_GA102_SH_MOD_NEG, b);
        v9x_ga102_ps20_mad(gen, to, work, a, d);
        return 0;
    case V9X_SM_OP_FRC:
        a = v9x_ga102_ps20_reg(gen, a, 0ul);
        v9x_ga102_sh_floor(sh, work, a);
        v9x_ga102_sh_fadd(sh, to, a, NEG(work));
        return 0;
    case V9X_SM_OP_ABS:
        v9x_ga102_ps20_add(gen, to, ABS(v9x_ga102_ps20_plain(a)), RZ);
        return 0;
    case V9X_SM_OP_MOV:
        if (sat || (a & V9X_GA102_SH_MODS) != 0ul) {
            v9x_ga102_ps20_add(gen, to, a, RZ);
        } else if (a != out) {
            v9x_ga102_sh_mov(sh, out, a);
        }
        return 0;
    default:
        gen->unsupported = 1ul;
        return 0;
    }
}

/* nrm: every channel times 1/sqrt of the first three's squares. */
static void v9x_ga102_ps20_normal(V9X_GA102_PS20_GEN *gen,
                                  const V9X_SM_INST *inst, v9x_u32 to,
                                  int sat)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 scale = R(V9X_GA102_PS20_R_WORK2);
    v9x_u32 a;
    v9x_u32 c;

    for (c = 0ul; c < 3ul; ++c) {
        a = v9x_ga102_ps20_reg(
            gen, v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, c, 0ul),
            0ul);
        if (c == 0ul) {
            v9x_ga102_sh_fmul(sh, scale, a, a);
        } else {
            v9x_ga102_sh_fmad(sh, scale, a, a, scale);
        }
    }
    v9x_ga102_sh_mufu(sh, scale, V9X_GA102_SH_MUFU_RSQ, scale);
    v9x_ga102_sh_imm(sh, V9X_GA102_PS20_FLT_MAX);
    v9x_ga102_sh_fmin(sh, scale, scale, IMM);
    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) != 0u) {
            v9x_ga102_ps20_mul(gen, sat ? SAT(R(to + c)) : R(to + c), scale,
                               v9x_ga102_ps20_source(gen, &inst->src[0], 0ul,
                                                     c, 0ul));
        }
    }
}

static void v9x_ga102_ps20_clamp(V9X_GA102_PS20_GEN *gen, v9x_u32 reg)
{
    v9x_ga102_sh_fadd(&gen->sh, SAT(reg), reg, RZ);
}

/* An arithmetic instruction's written channels into the four registers from
 * to on. */
static void v9x_ga102_ps20_compute(V9X_GA102_PS20_GEN *gen,
                                   const V9X_SM_INST *inst, v9x_u32 to,
                                   int sat)
{
    v9x_u32 kind = v9x_ga102_ps20_kind(inst->op);
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 c;

    if (inst->op == V9X_SM_OP_NRM) {
        v9x_ga102_ps20_normal(gen, inst, to, sat);
        return;
    }
    if (inst->op == V9X_SM_OP_SINCOS) {
        v9x_ga102_ps20_sincos(gen, inst, to);
        for (c = 0ul; c < 2ul && sat; ++c) {
            if ((inst->dst.mask & (1u << c)) != 0u) {
                v9x_ga102_ps20_clamp(gen, R(to + c));
            }
        }
        return;
    }
    if (kind == V9X_GA102_PS20_ONCE) {
        v9x_ga102_ps20_once(gen, inst, work);
        if (sat) {
            v9x_ga102_ps20_clamp(gen, work);
        }
    }
    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) == 0u) {
            continue;
        }
        if (kind == V9X_GA102_PS20_ONCE) {
            v9x_ga102_sh_mov(&gen->sh, R(to + c), work);
        } else if (kind == V9X_GA102_PS20_MIXED) {
            v9x_ga102_ps20_mixed(gen, inst, c, R(to + c));
            if (sat) {
                v9x_ga102_ps20_clamp(gen, R(to + c));
            }
        } else if (v9x_ga102_ps20_each(gen, inst, c, R(to + c), sat)) {
            v9x_ga102_ps20_clamp(gen, R(to + c));
        }
    }
}

/* A 1.x result: shifted, then saturated or held to the range. */
static void v9x_ga102_ps20_finish1x(V9X_GA102_PS20_GEN *gen,
                                    const V9X_SM_INST *inst, v9x_u32 from)
{
    /* _x2 _x4 _x8 are 1 to 3, _d8 _d4 _d2 13 to 15. */
    static const v9x_u32 scales[16] = {
        0ul, 0x40000000ul, 0x40800000ul, 0x41000000ul, 0ul, 0ul, 0ul, 0ul,
        0ul, 0ul, 0ul, 0ul, 0ul, 0x3e000000ul, 0x3e800000ul, 0x3f000000ul
    };
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 scale = scales[inst->dst.shift & 15u];
    v9x_u32 reg;
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) == 0u) {
            continue;
        }
        reg = R(from + c);
        if (scale != 0ul) {
            v9x_ga102_sh_imm(sh, scale);
            v9x_ga102_sh_fmul(sh, reg, reg, IMM);
        }
        if ((inst->dst.mod & V9X_SM_DST_SAT) != 0u) {
            v9x_ga102_ps20_clamp(gen, reg);
            continue;
        }
        v9x_ga102_sh_imm(sh, gen->max1x | V9X_GA102_PS20_SIGN);
        v9x_ga102_sh_fmax(sh, reg, reg, IMM);
        v9x_ga102_sh_imm(sh, gen->max1x);
        v9x_ga102_sh_fmin(sh, reg, reg, IMM);
    }
}

static void v9x_ga102_ps20_write(V9X_GA102_PS20_GEN *gen,
                                 const V9X_SM_REG *dst, v9x_u32 from)
{
    v9x_u32 to = v9x_ga102_ps20_target(gen, dst);
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((dst->mask & (1u << c)) != 0u) {
            v9x_ga102_sh_mov(&gen->sh, R(to + c), R(from + c));
        }
    }
}

static void v9x_ga102_ps20_arithmetic(V9X_GA102_PS20_GEN *gen,
                                      const V9X_SM_INST *inst)
{
    int sat = (inst->dst.mod & V9X_SM_DST_SAT) != 0u;

    if (inst->dst.file == V9X_SM_FILE_DEPTHOUT) {
        V9X_SM_INST depth = *inst;

        /* The value is replicated: any channel, so the first. */
        depth.dst.file = V9X_SM_FILE_TEMP;
        depth.dst.index = V9X_GA102_PS20_TEMPS;     /* no source's */
        depth.dst.mask = 1u;
        v9x_ga102_ps20_compute(gen, &depth, V9X_GA102_PS20_R_RESULT, 0);
        v9x_ga102_sh_mov(&gen->sh, R(V9X_GA102_PS20_R_DEPTH),
                         R(V9X_GA102_PS20_R_RESULT));
        return;
    }
    if (gen->ps1x != 0ul) {
        v9x_ga102_ps20_compute(gen, inst, V9X_GA102_PS20_R_RESULT, 0);
        v9x_ga102_ps20_finish1x(gen, inst, V9X_GA102_PS20_R_RESULT);
        v9x_ga102_ps20_write(gen, &inst->dst, V9X_GA102_PS20_R_RESULT);
        return;
    }
    if (v9x_ga102_ps20_aliased(inst)) {
        v9x_ga102_ps20_compute(gen, inst, V9X_GA102_PS20_R_RESULT, sat);
        v9x_ga102_ps20_write(gen, &inst->dst, V9X_GA102_PS20_R_RESULT);
        return;
    }
    v9x_ga102_ps20_compute(gen, inst, v9x_ga102_ps20_target(gen, &inst->dst),
                           sat);
}

/* A co-issued pair: both read before either writes. */
static void v9x_ga102_ps20_pair(V9X_GA102_PS20_GEN *gen,
                                const V9X_SM_INST *first,
                                const V9X_SM_INST *second)
{
    v9x_ga102_ps20_compute(gen, first, V9X_GA102_PS20_R_RESULT, 0);
    v9x_ga102_ps20_finish1x(gen, first, V9X_GA102_PS20_R_RESULT);
    v9x_ga102_ps20_compute(gen, second, V9X_GA102_PS20_R_RESULT2, 0);
    v9x_ga102_ps20_finish1x(gen, second, V9X_GA102_PS20_R_RESULT2);
    v9x_ga102_ps20_write(gen, &first->dst, V9X_GA102_PS20_R_RESULT);
    v9x_ga102_ps20_write(gen, &second->dst, V9X_GA102_PS20_R_RESULT2);
}

/* ---- Lookups. ---- */

/*
 * Sampler n's texel into the four registers from to on, its coordinates in
 * those from at on, biased by register bias (RZ for none). A cube's
 * direction is divided by its largest magnitude first, in place, as Mesa's
 * older compiler does for every chip.
 */
static void v9x_ga102_ps20_lookup(V9X_GA102_PS20_GEN *gen, v9x_u32 n,
                                  v9x_u32 type, v9x_u32 at, v9x_u32 bias,
                                  v9x_u32 to)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 c;

    if ((gen->desc->unbound & (1ul << n)) != 0ul) {
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_sh_mov(sh, R(to + c), RZ);
        }
        v9x_ga102_ps20_load(gen, R(to + 3ul), V9X_GA102_PS20_ONE);
        return;
    }
    if (type == V9X_GA102_PS20_CUBE) {
        v9x_ga102_sh_fmax(sh, work, ABS(R(at)), ABS(R(at + 1ul)));
        v9x_ga102_sh_fmax(sh, work, work, ABS(R(at + 2ul)));
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP, work);
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_sh_fmul(sh, R(at + c), R(at + c), work);
        }
    }
    /* live clear: a later fetch may take its coordinates, and so its level
     * of detail, from this one. */
    v9x_ga102_sh_tex(sh, R(to), R(to + 2ul), R(at), bias, 0ul,
                     V9X_GA102_PS20_C_HANDLE + n,
                     type == V9X_GA102_PS20_2D ? V9X_GA102_SH_TEX_2D :
                     type == V9X_GA102_PS20_CUBE ? V9X_GA102_SH_TEX_CUBE :
                                                   V9X_GA102_SH_TEX_3D,
                     bias == RZ ? V9X_GA102_SH_LOD_AUTO :
                                  V9X_GA102_SH_LOD_BIAS, 0xful, 0ul);
}

/* texld, texldp and texldb of 2.0. */
static void v9x_ga102_ps20_texld(V9X_GA102_PS20_GEN *gen,
                                 const V9X_SM_INST *inst)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    const V9X_SM_REG *src = &inst->src[0];
    v9x_u32 n = inst->src[1].index;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 at = V9X_GA102_PS20_R_COORDS;
    v9x_u32 to = V9X_GA102_PS20_R_TEXEL;
    v9x_u32 bias = RZ;
    v9x_u32 type;
    v9x_u32 count;
    v9x_u32 x;
    v9x_u32 c;
    int whole = inst->dst.file == V9X_SM_FILE_TEMP &&
                inst->dst.mask == 0xfu &&
                (inst->dst.mod & V9X_SM_DST_SAT) == 0u &&
                inst->src[1].swizzle == V9X_GA102_PS20_IDENTITY;

    if (n >= V9X_GA102_PS20_SAMPLERS || src->file == V9X_SM_FILE_CONST) {
        gen->unsupported = 1ul;
        return;
    }
    type = gen->type[n];
    if (type < V9X_GA102_PS20_2D || type > V9X_GA102_PS20_VOLUME) {
        gen->unsupported = 1ul;
        return;
    }
    count = type == V9X_GA102_PS20_2D ? 2ul : 3ul;
    if ((inst->control & V9X_SM_TEX_BIAS) != 0u) {
        bias = R(V9X_GA102_PS20_R_BIAS);
        v9x_ga102_ps20_add(gen, bias, v9x_ga102_ps20_source(gen, src, 0ul,
                                                            3ul, 0ul), RZ);
    }
    if ((inst->control & V9X_SM_TEX_PROJECT) != 0u) {
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP,
                          v9x_ga102_ps20_source(gen, src, 0ul, 3ul, 0ul));
        for (c = 0ul; c < count; ++c) {
            v9x_ga102_ps20_mul(gen, R(at + c), work,
                               v9x_ga102_ps20_source(gen, src, 0ul, c, 0ul));
        }
    } else if (type != V9X_GA102_PS20_CUBE &&
               src->mod == V9X_SM_SRC_NONE &&
               src->swizzle == V9X_GA102_PS20_IDENTITY) {
        at = v9x_ga102_ps20_base(gen, src);
    } else {
        for (c = 0ul; c < count; ++c) {
            x = v9x_ga102_ps20_signed(
                gen, v9x_ga102_ps20_source(gen, src, 0ul, c, 0ul), 0ul);
            v9x_ga102_sh_mov(sh, R(at + c), x);
        }
    }
    if (whole) {
        to = gen->temp[inst->dst.index];
    }
    v9x_ga102_ps20_lookup(gen, n, type, at, bias, to);
    if (whole) {
        return;
    }
    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) == 0u) {
            continue;
        }
        x = R(to + (((v9x_u32)inst->src[1].swizzle >> (2ul * c)) & 3ul));
        v9x_ga102_sh_fadd(sh, (inst->dst.mod & V9X_SM_DST_SAT) != 0u ?
                                  SAT(R(V9X_GA102_PS20_R_RESULT + c)) :
                                  R(V9X_GA102_PS20_R_RESULT + c), x, RZ);
    }
    v9x_ga102_ps20_write(gen, &inst->dst, V9X_GA102_PS20_R_RESULT);
}

/* The four coordinates a 1.4 texld or texcrd takes: the source swizzled, x
 * and y over z (_dz) or w (_dw), each 1 where that is 0. */
static void v9x_ga102_ps20_coords14(V9X_GA102_PS20_GEN *gen,
                                    const V9X_SM_REG *src)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    V9X_SM_REG plain = *src;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 by;
    v9x_u32 to;
    v9x_u32 c;

    plain.mod = V9X_SM_SRC_NONE;
    for (c = 0ul; c < 4ul; ++c) {
        v9x_ga102_sh_mov(sh, R(V9X_GA102_PS20_R_COORDS + c),
                         v9x_ga102_ps20_source(gen, &plain, 0ul, c, 0ul));
    }
    if (src->mod != V9X_SM_SRC_DZ && src->mod != V9X_SM_SRC_DW) {
        return;
    }
    by = R(V9X_GA102_PS20_R_COORDS + (src->mod == V9X_SM_SRC_DZ ? 2ul :
                                                                  3ul));
    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, V9X_GA102_SH_CC_NEU, by, RZ);
    v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP, by);
    for (c = 0ul; c < 2ul; ++c) {
        to = R(V9X_GA102_PS20_R_COORDS + c);
        v9x_ga102_sh_fmul(sh, to, to, work);
        v9x_ga102_sh_imm(sh, V9X_GA102_PS20_ONE);
        v9x_ga102_sh_sel(sh, to, to, IMM, V9X_GA102_PS20_PRED);
    }
}

/* The depth a / b, 1 where b is 0. */
static void v9x_ga102_ps20_ratio(V9X_GA102_PS20_GEN *gen, v9x_u32 a,
                                 v9x_u32 b)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK2);
    v9x_u32 depth = R(V9X_GA102_PS20_R_DEPTH);

    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, V9X_GA102_SH_CC_NEU, b, RZ);
    v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP, b);
    v9x_ga102_sh_fmul(sh, depth, a, work);
    v9x_ga102_sh_imm(sh, V9X_GA102_PS20_ONE);
    v9x_ga102_sh_sel(sh, depth, depth, IMM, V9X_GA102_PS20_PRED);
}

/* 1.4's texld, texcrd and texdepth. */
static void v9x_ga102_ps20_texture14(V9X_GA102_PS20_GEN *gen,
                                     const V9X_SM_INST *inst)
{
    v9x_u32 stage = inst->dst.index;
    v9x_u32 r5;

    if (inst->op == V9X_SM_OP_TEXDEPTH) {
        r5 = gen->temp[V9X_GA102_PS20_DEPTH_TEMP];
        v9x_ga102_ps20_ratio(gen, R(r5), R(r5 + 1ul));
        return;
    }
    v9x_ga102_ps20_coords14(gen, &inst->src[0]);
    if (inst->op == V9X_SM_OP_TEXCOORD) {
        v9x_ga102_ps20_write(gen, &inst->dst, V9X_GA102_PS20_R_COORDS);
        return;
    }
    v9x_ga102_ps20_lookup(gen, stage,
                          (gen->desc->cube & (1ul << stage)) != 0ul ?
                              V9X_GA102_PS20_CUBE : V9X_GA102_PS20_2D,
                          V9X_GA102_PS20_R_COORDS, RZ,
                          V9X_GA102_PS20_R_TEXEL);
    v9x_ga102_ps20_write(gen, &inst->dst, V9X_GA102_PS20_R_TEXEL);
}

/* What texkill tests, x y z of the registers from reg on. */
static void v9x_ga102_ps20_kill(V9X_GA102_PS20_GEN *gen, v9x_u32 reg)
{
    v9x_u32 least = R(V9X_GA102_PS20_R_KILL);
    v9x_u32 c;

    for (c = 0ul; c < 3ul; ++c) {
        v9x_ga102_sh_fmin(&gen->sh, least, least, R(reg + c));
    }
}

/* ---- 1.1 to 1.3's texture instructions, by ga102_ps11.c's rules. ---- */

/* dst = the stage's coordinate set . the source's first three channels. */
static void v9x_ga102_ps20_row(V9X_GA102_PS20_GEN *gen,
                               const V9X_SM_INST *inst, v9x_u32 dst)
{
    v9x_u32 tc = gen->coords[inst->dst.index];
    v9x_u32 n;
    v9x_u32 c;

    for (c = 0ul; c < 3ul; ++c) {
        n = v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, c, 1ul);
        if (c == 0ul) {
            v9x_ga102_ps20_mul(gen, dst, R(tc), n);
        } else {
            v9x_ga102_ps20_mad(gen, dst, R(tc + c), n, dst);
        }
    }
}

/* The stage's u and v at the fetch's coordinates, over w when projected. */
static void v9x_ga102_ps20_uv(V9X_GA102_PS20_GEN *gen, v9x_u32 stage)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 tc = gen->coords[stage];
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 at = V9X_GA102_PS20_R_COORDS;
    v9x_u32 c;
    int projected = (gen->desc->projected & (1ul << stage)) != 0ul;

    if (projected) {
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP, R(tc + 3ul));
    }
    for (c = 0ul; c < 2ul; ++c) {
        if (projected) {
            v9x_ga102_sh_fmul(sh, R(at + c), R(tc + c), work);
        } else {
            v9x_ga102_sh_mov(sh, R(at + c), R(tc + c));
        }
    }
}

/* texm3x3tex, spec and vspec: the three dots N, or N reflected about the
 * eye vector E, R = 2 (N.E) / (N.N) N - E. */
static void v9x_ga102_ps20_matrix1x(V9X_GA102_PS20_GEN *gen,
                                    const V9X_SM_INST *inst)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 stage = inst->dst.index;
    v9x_u32 at = V9X_GA102_PS20_R_COORDS;
    v9x_u32 ne = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 nn = R(V9X_GA102_PS20_R_WORK2);
    v9x_u32 e[3];
    v9x_u32 c;

    v9x_ga102_ps20_row(gen, inst, R(at + 2ul));
    v9x_ga102_sh_mov(sh, R(at), R(V9X_GA102_PS20_R_PAD));
    v9x_ga102_sh_mov(sh, R(at + 1ul), R(V9X_GA102_PS20_R_PAD + 1ul));
    if (inst->op == V9X_SM_OP_TEXM3X3TEX) {
        return;
    }
    for (c = 0ul; c < 3ul; ++c) {
        if (inst->op == V9X_SM_OP_TEXM3X3VSPEC) {
            e[c] = R(gen->coords[stage - 2ul + c] + 3ul);
        } else {
            e[c] = v9x_ga102_ps20_reg(
                gen, v9x_ga102_ps20_source(gen, &inst->src[1], 0ul, c, c),
                c);
        }
    }
    v9x_ga102_sh_fmul(sh, ne, R(at), e[0]);
    v9x_ga102_sh_fmul(sh, nn, R(at), R(at));
    for (c = 1ul; c < 3ul; ++c) {
        v9x_ga102_sh_fmad(sh, ne, R(at + c), e[c], ne);
        v9x_ga102_sh_fmad(sh, nn, R(at + c), R(at + c), nn);
    }
    v9x_ga102_sh_mufu(sh, nn, V9X_GA102_SH_MUFU_RCP, nn);
    v9x_ga102_sh_fadd(sh, ne, ne, ne);
    v9x_ga102_sh_fmul(sh, ne, ne, nn);
    for (c = 0ul; c < 3ul; ++c) {
        v9x_ga102_sh_fmad(sh, R(at + c), ne, R(at + c),
                          e[c] ^ V9X_GA102_SH_MOD_NEG);
    }
}

/* texbem and texbeml's coordinates: moved by the source's r and g through
 * the stage's matrix. */
static void v9x_ga102_ps20_bump(V9X_GA102_PS20_GEN *gen,
                                const V9X_SM_INST *inst)
{
    v9x_u32 m = V9X_GA102_PS20_C_BUMP + 4ul * inst->dst.index;
    v9x_u32 at = V9X_GA102_PS20_R_COORDS;
    v9x_u32 d;
    v9x_u32 k;
    v9x_u32 c;

    v9x_ga102_ps20_uv(gen, inst->dst.index);
    for (k = 0ul; k < 2ul; ++k) {
        d = v9x_ga102_ps20_reg(
            gen, v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, k, k), k);
        for (c = 0ul; c < 2ul; ++c) {
            v9x_ga102_sh_fmad(&gen->sh, R(at + c), d, C(m + 2ul * k + c),
                              R(at + c));
        }
    }
}

/* texbeml's colour, by the source's b times the scale plus the offset. */
static void v9x_ga102_ps20_luminance(V9X_GA102_PS20_GEN *gen,
                                     const V9X_SM_INST *inst, v9x_u32 to)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 l = V9X_GA102_PS20_C_LUMINANCE + 2ul * inst->dst.index;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 c;

    v9x_ga102_ps20_mul(gen, work,
                       v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, 2ul,
                                             0ul), C(l));
    v9x_ga102_sh_fadd(sh, work, work, C(l + 1ul));
    for (c = 0ul; c < 3ul; ++c) {
        v9x_ga102_sh_fmul(sh, R(to + c), R(to + c), work);
    }
}

static void v9x_ga102_ps20_stage1x(V9X_GA102_PS20_GEN *gen,
                                   const V9X_SM_INST *inst)
{
    /* The source channels a texreg2 lookup takes: a and r, g and b, or r
     * and g; the third, b, for a cube. */
    static const v9x_u8 from[3][3] = {
        { 3u, 0u, 2u }, { 1u, 2u, 2u }, { 0u, 1u, 2u }
    };
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 stage = inst->dst.index;
    v9x_u32 tc = gen->coords[stage];
    v9x_u32 at = V9X_GA102_PS20_R_COORDS;
    v9x_u32 cube = gen->desc->cube & (1ul << stage);
    v9x_u32 type = cube != 0ul ? V9X_GA102_PS20_CUBE : V9X_GA102_PS20_2D;
    v9x_u32 to;
    v9x_u32 which;
    v9x_u32 c;

    if (inst->op == V9X_SM_OP_TEXKILL) {
        v9x_ga102_ps20_kill(gen, tc);
        return;
    }
    if (inst->op == V9X_SM_OP_TEXM3X2PAD || inst->op == V9X_SM_OP_TEXM3X3PAD) {
        v9x_ga102_ps20_row(gen, inst, R(V9X_GA102_PS20_R_PAD +
                                        (gen->pads & 1ul)));
        ++gen->pads;
        return;
    }
    if (inst->op == V9X_SM_OP_TEXM3X2DEPTH) {
        v9x_ga102_ps20_row(gen, inst, R(V9X_GA102_PS20_R_WORK));
        v9x_ga102_ps20_ratio(gen, R(V9X_GA102_PS20_R_PAD),
                             R(V9X_GA102_PS20_R_WORK));
        gen->pads = 0ul;
        return;
    }
    to = gen->treg[stage];
    switch (inst->op) {
    case V9X_SM_OP_TEXCOORD:
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_sh_fadd(sh, SAT(R(to + c)), R(tc + c), RZ);
        }
        v9x_ga102_ps20_load(gen, R(to + 3ul), V9X_GA102_PS20_ONE);
        return;
    case V9X_SM_OP_TEXDP3:
        v9x_ga102_ps20_row(gen, inst, R(V9X_GA102_PS20_R_WORK));
        for (c = 0ul; c < 4ul; ++c) {
            v9x_ga102_sh_mov(sh, R(to + c), R(V9X_GA102_PS20_R_WORK));
        }
        return;
    case V9X_SM_OP_TEXM3X3:
        v9x_ga102_ps20_row(gen, inst, R(V9X_GA102_PS20_R_WORK));
        v9x_ga102_sh_mov(sh, R(to), R(V9X_GA102_PS20_R_PAD));
        v9x_ga102_sh_mov(sh, R(to + 1ul), R(V9X_GA102_PS20_R_PAD + 1ul));
        v9x_ga102_sh_mov(sh, R(to + 2ul), R(V9X_GA102_PS20_R_WORK));
        v9x_ga102_ps20_load(gen, R(to + 3ul), V9X_GA102_PS20_ONE);
        gen->pads = 0ul;
        return;
    case V9X_SM_OP_TEX:
        if (cube == 0ul) {
            v9x_ga102_ps20_uv(gen, stage);
            break;
        }
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_sh_mov(sh, R(at + c), R(tc + c));
        }
        break;
    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
        if (cube != 0ul) {
            gen->unsupported = 1ul;
            return;
        }
        v9x_ga102_ps20_bump(gen, inst);
        break;
    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXREG2RGB:
        which = inst->op == V9X_SM_OP_TEXREG2AR ? 0ul :
                inst->op == V9X_SM_OP_TEXREG2GB ? 1ul : 2ul;
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_ps20_add(gen, R(at + c),
                               v9x_ga102_ps20_source(gen, &inst->src[0], 0ul,
                                                     from[which][c], 0ul),
                               RZ);
        }
        break;
    case V9X_SM_OP_TEXDP3TEX:
        v9x_ga102_ps20_row(gen, inst, R(at));
        v9x_ga102_sh_mov(sh, R(at + 1ul), RZ);
        v9x_ga102_sh_mov(sh, R(at + 2ul), RZ);
        break;
    case V9X_SM_OP_TEXM3X2TEX:
        v9x_ga102_ps20_row(gen, inst, R(at + 1ul));
        v9x_ga102_sh_mov(sh, R(at), R(V9X_GA102_PS20_R_PAD));
        v9x_ga102_sh_mov(sh, R(at + 2ul), RZ);
        gen->pads = 0ul;
        break;
    default:                /* TEXM3X3TEX, SPEC and VSPEC */
        v9x_ga102_ps20_matrix1x(gen, inst);
        gen->pads = 0ul;
        if (cube == 0ul) {
            type = V9X_GA102_PS20_VOLUME;
        }
        break;
    }
    /* The texel first beside, as the luminance reads the source after. */
    v9x_ga102_ps20_lookup(gen, stage, type, at, RZ, V9X_GA102_PS20_R_TEXEL);
    if (inst->op == V9X_SM_OP_TEXBEML) {
        v9x_ga102_ps20_luminance(gen, inst, V9X_GA102_PS20_R_TEXEL);
    }
    for (c = 0ul; c < 4ul; ++c) {
        v9x_ga102_sh_mov(sh, R(to + c), R(V9X_GA102_PS20_R_TEXEL + c));
    }
}

/* ---- The program. ---- */

/* Every varying the program reads, first over w and all together so that
 * none waits for another, then times w. */
static void v9x_ga102_ps20_inputs(V9X_GA102_PS20_GEN *gen, v9x_u32 *header)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 w = R(V9X_GA102_PS20_R_W);
    v9x_u32 at[V9X_GA102_PS20_INPUTS];
    v9x_u32 count;
    v9x_u32 n;
    v9x_u32 c;

    for (n = 0ul; n < V9X_GA102_PS20_COLOURS; ++n) {
        at[V9X_GA102_PS20_IN_COLOUR + n] = gen->colour[n];
    }
    for (n = 0ul; n < V9X_GA102_PS20_TEXCOORDS; ++n) {
        at[V9X_GA102_PS20_IN_TEXTURE + n] = gen->coords[n];
    }
    at[V9X_GA102_PS20_IN_FOG] = gen->desc->fog != 0ul ?
                                    V9X_GA102_PS20_R_FOG :
                                    V9X_GA102_PS20_NONE;
    v9x_ga102_sh_ipa(sh, w, V9X_GA102_PS20_ATTR_W, V9X_GA102_SH_IPA_PASS);
    v9x_ga102_sh_mufu(sh, w, V9X_GA102_SH_MUFU_RCP, w);
    for (n = 0ul; n < V9X_GA102_PS20_INPUTS; ++n) {
        if (at[n] == V9X_GA102_PS20_NONE) {
            continue;
        }
        count = n == V9X_GA102_PS20_IN_FOG ? 1ul : 4ul;
        v9x_ga102_sph_pixel_in(header, V9X_GA102_ATTR_GENERIC(n), count,
                               V9X_GA102_INTERP_PERSPECTIVE);
        for (c = 0ul; c < count; ++c) {
            v9x_ga102_sh_ipa(sh, R(at[n] + c),
                             V9X_GA102_ATTR_GENERIC(n) + 4ul * c,
                             V9X_GA102_SH_IPA_PASS);
        }
    }
    for (n = 0ul; n < V9X_GA102_PS20_INPUTS; ++n) {
        count = n == V9X_GA102_PS20_IN_FOG ? 1ul : 4ul;
        for (c = 0ul; c < count && at[n] != V9X_GA102_PS20_NONE; ++c) {
            v9x_ga102_sh_fmul_rz(sh, R(at[n] + c), R(at[n] + c), w);
        }
    }
}

/* Zero in the channels of the register at base that mask names. */
static void v9x_ga102_ps20_zero(V9X_GA102_PS20_GEN *gen, v9x_u32 base,
                                v9x_u32 mask)
{
    v9x_u32 c;

    for (c = 0ul; c < 4ul && base != V9X_GA102_PS20_NONE; ++c) {
        if ((mask & (1ul << c)) != 0ul) {
            v9x_ga102_sh_mov(&gen->sh, R(base + c), RZ);
        }
    }
}

/* After the shader: the kill, the fog and the depth. */
static void v9x_ga102_ps20_outputs(V9X_GA102_PS20_GEN *gen)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 factor = R(V9X_GA102_PS20_R_FOG);
    v9x_u32 c;

    if (gen->kills != 0ul) {
        v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, V9X_GA102_SH_CC_LT,
                           R(V9X_GA102_PS20_R_KILL), RZ);
        v9x_ga102_sh_predicate(sh, V9X_GA102_PS20_PRED);
        v9x_ga102_sh_kill(sh);
    }
    /* oC0 clamped, then its colour towards the fog's by the factor. */
    if (gen->desc->fog != 0ul) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_ga102_ps20_clamp(gen, R(V9X_GA102_PS20_R_OC + c));
        }
        for (c = 0ul; c < 3ul; ++c) {
            v9x_ga102_sh_fadd(sh, R(c), R(c),
                              NEG(C(V9X_GA102_PS20_C_FOG + c)));
            v9x_ga102_sh_fmad(sh, R(c), R(c), factor,
                              C(V9X_GA102_PS20_C_FOG + c));
        }
    }
    if (gen->depth != 0ul) {
        v9x_ga102_ps20_clamp(gen, R(V9X_GA102_PS20_R_DEPTH));
    }
}

static void v9x_ga102_ps20_inst(V9X_GA102_PS20_GEN *gen,
                                const V9X_SM_INST *inst)
{
    v9x_u32 n;

    switch (inst->op) {
    case V9X_SM_OP_NOP:
    case V9X_SM_OP_DCL:
    case V9X_SM_OP_DEF:
        return;
    case V9X_SM_OP_PHASE:
        /* The temporaries' alphas do not outlive the marker. */
        for (n = 0ul; n < V9X_GA102_PS20_TEMPS; ++n) {
            v9x_ga102_ps20_zero(gen, gen->temp[n], 8ul);
        }
        return;
    default:
        break;
    }
    if (gen->ps14 != 0ul && (inst->op == V9X_SM_OP_TEX ||
                             inst->op == V9X_SM_OP_TEXCOORD ||
                             inst->op == V9X_SM_OP_TEXDEPTH)) {
        v9x_ga102_ps20_texture14(gen, inst);
    } else if (gen->ps1x != 0ul && gen->ps14 == 0ul &&
               v9x_ga102_ps20_texture1x(inst->op)) {
        v9x_ga102_ps20_stage1x(gen, inst);
    } else if (inst->op == V9X_SM_OP_TEXKILL) {
        v9x_ga102_ps20_kill(gen, v9x_ga102_ps20_base(gen, &inst->dst));
    } else if (inst->op == V9X_SM_OP_TEX) {
        v9x_ga102_ps20_texld(gen, inst);
    } else {
        v9x_ga102_ps20_arithmetic(gen, inst);
    }
}

/* The shader's registers given places, and what it reads unwritten. */
static void v9x_ga102_ps20_begin(V9X_GA102_PS20_GEN *gen,
                                 const V9X_SM_PROGRAM *program,
                                 const struct v9x_ga102_ps20_desc *desc)
{
    v9x_u32 n;

    gen->desc = desc;
    gen->ps1x = program->major == 1ul ? 1ul : 0ul;
    gen->ps14 = gen->ps1x != 0ul && program->minor == 4ul ? 1ul : 0ul;
    gen->max1x = desc->max1x != 0ul ? desc->max1x : V9X_GA102_PS20_ONE;
    for (n = 0ul; n < V9X_GA102_PS20_TEMPS; ++n) {
        gen->temp[n] = V9X_GA102_PS20_NONE;
        gen->temp_zero[n] = 0ul;
        gen->temp_written[n] = 0ul;
    }
    for (n = 0ul; n < V9X_GA102_PS20_TREGS; ++n) {
        gen->treg[n] = V9X_GA102_PS20_NONE;
        gen->treg_zero[n] = 0ul;
        gen->treg_written[n] = 0ul;
    }
    for (n = 0ul; n < V9X_GA102_PS20_TEXCOORDS; ++n) {
        gen->coords[n] = V9X_GA102_PS20_NONE;
    }
    for (n = 0ul; n < V9X_GA102_PS20_COLOURS; ++n) {
        gen->colour[n] = V9X_GA102_PS20_NONE;
    }
    for (n = 0ul; n < V9X_GA102_PS20_SAMPLERS; ++n) {
        gen->type[n] = 0ul;
    }
    gen->next = V9X_GA102_PS20_R_FIRST;
    gen->oc_written = 0ul;
    gen->pads = 0ul;
    gen->kills = 0ul;
    gen->depth = 0ul;
    gen->unsupported = 0ul;
    if (gen->ps1x != 0ul) {
        gen->temp[0] = V9X_GA102_PS20_R_OC;
    }
    for (n = 0ul; n < program->count; ++n) {
        v9x_ga102_ps20_name_inst(gen, &program->inst[n]);
    }
    /* What the colour is made of and nothing wrote is zero as well. */
    if (gen->ps1x != 0ul) {
        gen->temp_zero[0] |= 0xful & ~gen->temp_written[0];
    }
}

v9x_status v9x_ga102_ps20_build(v9x_u32 *words, v9x_u32 max,
                                const V9X_SM_PROGRAM *program,
                                const struct v9x_ga102_ps20_desc *desc,
                                struct v9x_ga102_program *out)
{
    /* Static: the encoder's tables are large and HAL stacks small. Builds
     * run one at a time, under the Win16 lock. */
    static V9X_GA102_PS20_GEN gen;
    v9x_u32 n;

    if (program->pixel == 0ul || program->major == 0ul ||
        program->major > 2ul || (program->major == 2ul &&
                                 program->minor != 0ul) ||
        (program->major == 1ul && (program->minor == 0ul ||
                                   program->minor > 4ul))) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (max < V9X_GA102_SPH_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    v9x_ga102_sph_init(words, V9X_GA102_SPH_PIXEL);
    v9x_ga102_sph_pixel_colour(words);
    v9x_ga102_sh_init(&gen.sh, words + V9X_GA102_SPH_WORDS,
                      max - V9X_GA102_SPH_WORDS);
    v9x_ga102_ps20_begin(&gen, program, desc);
    if (gen.unsupported != 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }

    v9x_ga102_ps20_inputs(&gen, words);
    for (n = 0ul; n < V9X_GA102_PS20_TEMPS; ++n) {
        v9x_ga102_ps20_zero(&gen, gen.temp[n], gen.temp_zero[n]);
    }
    for (n = 0ul; n < V9X_GA102_PS20_TREGS; ++n) {
        v9x_ga102_ps20_zero(&gen, gen.treg[n], gen.treg_zero[n]);
    }
    if (gen.ps1x == 0ul) {
        v9x_ga102_ps20_zero(&gen, V9X_GA102_PS20_R_OC,
                            0xful & ~gen.oc_written);
    }
    if (gen.kills != 0ul) {
        v9x_ga102_sh_mov(&gen.sh, R(V9X_GA102_PS20_R_KILL), RZ);
    }
    for (n = 0ul; n < program->count && gen.unsupported == 0ul; ++n) {
        if (n + 1ul < program->count &&
            (program->inst[n + 1ul].flags & V9X_SM_INST_COISSUE) != 0u) {
            v9x_ga102_ps20_pair(&gen, &program->inst[n],
                                &program->inst[n + 1ul]);
            ++n;
            continue;
        }
        v9x_ga102_ps20_inst(&gen, &program->inst[n]);
    }
    v9x_ga102_ps20_outputs(&gen);
    v9x_ga102_sh_exit(&gen.sh);

    if (gen.kills != 0ul) {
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
    out->words = V9X_GA102_SPH_WORDS + gen.sh.count;
    out->registers = gen.sh.registers + V9X_GA102_PS20_REGS_KEPT;
    return V9X_STATUS_OK;
}
