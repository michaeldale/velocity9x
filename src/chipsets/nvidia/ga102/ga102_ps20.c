/*
 * Pixel shaders 2.0 and 3.0, and 1.1 to 1.4, as GA102 pixel programs. See
 * velocity9x\ga102_ps20.h for what a program expects. And vertex shaders 1.1
 * and 2.0, velocity9x\ga102_vs.h, whose arithmetic is the same.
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
 * 3.0's branches. All pixels of a group of 32 run every instruction together,
 * and one that is not in a branch only has its writes held back. So a lookup
 * or a derivative always has its whole quad, as in the interpreter, and the
 * chip's barriers for pixels that part are not needed. What is jumped over is
 * a branch, or another turn of a loop, that no pixel of the group is in.
 *
 * Which pixels are in is one number each, R30: 0 for one that is, else how
 * many branches and loops must end before it is again. An if adds 1 to one
 * that is out and gives 1 to one its test puts out; else swaps 0 and 1; endif
 * and the end of a loop take 1 off. break gives a pixel one more than the ifs
 * open inside its loop, so that it is back when the loop has ended.
 *
 * Registers. A fetch wants its coordinates and its result on a multiple of
 * four, which each shader register is:
 *
 *   R0-R3    oC0; a 1.x program's r0, which is its colour
 *   R4       an intermediate;  R7 a second one
 *   R5       the depth, where the chip looks for it beside a colour
 *   R6       w
 *   R8-R11   an instruction's result channels;  R12-R15 a co-issued one's,
 *            or texldd's gradients
 *   R16-R19  a fetch's coordinates;  R20-R23 its result
 *   R24-R26  sources that needed an instruction of their own
 *   R27      the kill minimum;  R28 a fetch's bias;  R29 the fog factor
 *   R30, R31 the texm3x pad rows; R30 in 3.0 as above
 *   R32 on   the temporaries, 1.1 to 1.3's texture registers, coordinates
 *            and colours that the program names, four registers each, then
 *            vPos, vFace, and each loop's turns left and aL
 *
 * In a vertex program R12 to R23 keep the last row of constants each of three
 * sources had by a0, and R32 on has the inputs, a0 and the outputs too.
 *
 * Predicates: P0 a test on its way; P1 whether the pixel is in; P2 to P5 p0's
 * four channels; P6 a relative index found.
 */
#include "velocity9x/ga102_ps20.h"
#include "velocity9x/ga102_shader.h"
#include "velocity9x/ga102_vs.h"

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
#define V9X_GA102_PS20_R_OUT         30ul
#define V9X_GA102_PS20_R_FIRST       32ul

/* A vertex program's: a row of constants for each source. */
#define V9X_GA102_VS_R_ROW           12ul
#define V9X_GA102_VS_ROWS            3ul
#define V9X_GA102_VS_OUTPUTS         13ul

/* The varying whose reciprocal is w. */
#define V9X_GA102_PS20_ATTR_W        0x07cul
#define V9X_GA102_PS20_ATTR_POSITION 0x070ul
/* Not a float: all ones for a front face, else 0. */
#define V9X_GA102_PS20_ATTR_FACE     0x3fcul
#define V9X_GA102_PS20_PRED          0ul
#define V9X_GA102_PS20_PRED_IN       1ul
#define V9X_GA102_PS20_PRED_P0       2ul
#define V9X_GA102_PS20_PRED_INDEX    6ul
/* As ga102_ps11.c: two registers over those named. The GF108's build has its
 * own (gf108_vs.c). */
#ifndef V9X_GA102_PS20_REGS_KEPT
#define V9X_GA102_PS20_REGS_KEPT     2ul
#endif

/* The version's registers (um\d3dhal.h). 1.4 has six temporaries, 1.1 to
 * 1.3 two and four texture registers, 2.0 twelve and 3.0 thirty-two. */
#define V9X_GA102_PS20_TEMPS         32ul
#define V9X_GA102_PS20_INPUTS30      10ul
#define V9X_GA102_PS20_COLOURS       2ul
#define V9X_GA102_PS20_TEXCOORDS     8ul
#define V9X_GA102_PS20_TREGS         4ul
#define V9X_GA102_PS20_STAGES        8ul
/* 1.4's texdepth reads r5. */
#define V9X_GA102_PS20_DEPTH_TEMP    5ul
#define V9X_GA102_PS20_NONE          0xfffffffful
#define V9X_GA102_PS20_IDENTITY      0xe4u

/* dcl's usages a vertex carries here (d3d9types.h). */
#define V9X_GA102_PS20_USAGE_TEXCOORD 5ul
#define V9X_GA102_PS20_USAGE_COLOUR   10ul
/* The misc registers. */
#define V9X_GA102_PS20_VPOS          0ul
#define V9X_GA102_PS20_VFACE         1ul
/* How deep 3.0's flow goes: 24 branches and four loops are what the driver
 * claims, and each of four calls may hold as many again. */
#define V9X_GA102_PS20_LOOPS         4ul
#define V9X_GA102_PS20_CALLS         4ul
#define V9X_GA102_PS20_FRAMES        64ul
/* From how many instructions on a branch is worth a jump over it: the vote
 * and the two waits for everything pending take about as long as this. */
#define V9X_GA102_PS20_WORTH         6ul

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

/* An if or a loop not yet ended. */
struct v9x_ga102_ps20_frame {
    v9x_u32 loop;
    v9x_u32 skip;           /* the branch over it, or NONE */
    v9x_u32 top;            /* a loop's label */
    v9x_u32 turns;          /* its register; aL's is the next */
    v9x_u32 count;          /* which i# it runs by */
    v9x_u32 al;             /* the aL to go back to, or NONE */
};

typedef struct v9x_ga102_ps20_gen {
    struct v9x_ga102_sh sh;
    const struct v9x_ga102_ps20_desc *desc;
    const V9X_SM_PROGRAM *program;
    /* Where constant buffer 0 has the constants, the handles and the fog. */
    v9x_u32 c_first;
    v9x_u32 c_count;
    v9x_u32 c_handle;
    v9x_u32 c_fog;
    /* 3.0's: the varying each v# is, or NONE; vPos and vFace; what its flow
     * control has open, and whether it has any, or a predicate. */
    v9x_u32 sm3;
    v9x_u32 varying[V9X_GA102_PS20_INPUTS30];
    v9x_u32 misc[2];
    struct v9x_ga102_ps20_frame frame[V9X_GA102_PS20_FRAMES];
    v9x_u32 frames;
    v9x_u32 loops;
    v9x_u32 loop_registers;
    v9x_u32 al;             /* the register aL is in, or NONE */
    v9x_u32 flow;
    v9x_u32 predicates;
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
    /* A vertex program's: its inputs and outputs, the channels it writes
     * of those, a0, the end of the constants it names, and which row each
     * source's registers hold: index * 4 + a0's component, or NONE. */
    v9x_u32 vs;
    v9x_u32 vs_in[V9X_GA102_VS_INPUTS];
    v9x_u32 vs_out[V9X_GA102_VS_OUTPUTS];
    v9x_u32 vs_written[V9X_GA102_VS_OUTPUTS];
    v9x_u32 a0;
    v9x_u32 reach;
    v9x_u32 row[V9X_GA102_VS_ROWS];
} V9X_GA102_PS20_GEN;

typedef union v9x_ga102_ps20_float {
    float f;
    v9x_u32 bits;
} V9X_GA102_PS20_FLOAT;

/* Vertex programs' own, at the end of the file. */
static v9x_u32 v9x_ga102_vs_output(const V9X_SM_REG *dst);
static v9x_u32 v9x_ga102_vs_relative(V9X_GA102_PS20_GEN *gen,
                                     const V9X_SM_REG *src, v9x_u32 index,
                                     v9x_u32 slot);
static void v9x_ga102_vs_forget_rows(V9X_GA102_PS20_GEN *gen);
static void v9x_ga102_vs_compare(V9X_GA102_PS20_GEN *gen, v9x_u32 out,
                                 v9x_u32 cc, v9x_u32 a, v9x_u32 b);
static void v9x_ga102_vs_sign(V9X_GA102_PS20_GEN *gen, v9x_u32 out,
                              v9x_u32 a);
static void v9x_ga102_vs_whole(V9X_GA102_PS20_GEN *gen,
                               const V9X_SM_INST *inst, v9x_u32 c,
                               v9x_u32 out);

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

/* i#, a count of turns held to what Direct3D allows, and b#. */
static void v9x_ga102_ps20_int(const v9x_s32 *value, v9x_u32 *out)
{
    v9x_s32 turns = value[0] < 0l ? 0l : value[0] > 255l ? 255l : value[0];
    v9x_u32 k;

    out[0] = v9x_ga102_ps20_bits((float)turns);
    for (k = 1ul; k < 4ul; ++k) {
        out[k] = v9x_ga102_ps20_bits((float)value[k]);
    }
}

static v9x_u32 v9x_ga102_ps20_bool(v9x_u32 value)
{
    return value != 0ul ? V9X_GA102_PS20_ONE : 0ul;
}

static void v9x_ga102_ps20_flags(const V9X_SM_PROGRAM *program,
                                 const v9x_s32 (*ints)[4],
                                 const v9x_u32 *bools, v9x_u32 *out)
{
    const V9X_SM_INST *inst;
    v9x_s32 value[4];
    v9x_u32 index;
    v9x_u32 k;

    for (index = 0ul; index < V9X_GA102_PS30_FLAGS; ++index) {
        if (ints != 0) {
            v9x_ga102_ps20_int(ints[index],
                               out + V9X_GA102_PS30_C_INT + index * 4ul);
        }
        if (bools != 0) {
            out[V9X_GA102_PS30_C_BOOL + index] =
                v9x_ga102_ps20_bool(bools[index]);
        }
    }
    for (index = 0ul; index < program->count; ++index) {
        inst = &program->inst[index];
        if (inst->dst.index >= V9X_GA102_PS30_FLAGS) {
            continue;
        }
        if (inst->op == V9X_SM_OP_DEFI) {
            for (k = 0ul; k < 4ul; ++k) {
                value[k] = (v9x_s32)inst->imm[k];
            }
            v9x_ga102_ps20_int(value, out + V9X_GA102_PS30_C_INT +
                                          inst->dst.index * 4ul);
        } else if (inst->op == V9X_SM_OP_DEFB) {
            out[V9X_GA102_PS30_C_BOOL + inst->dst.index] =
                v9x_ga102_ps20_bool(inst->imm[0]);
        }
    }
}

void v9x_ga102_ps20_constants(const V9X_SM_PROGRAM *program,
                              const struct v9x_ga102_ps20_samplers *needs,
                              const float (*c)[4], v9x_u32 c_count,
                              const V9X_SM_STAGES *stages,
                              const v9x_s32 (*ints)[4], const v9x_u32 *bools,
                              v9x_u32 out[V9X_GA102_PS20_C_MOST])
{
    v9x_u32 count = program->major == 1ul ? 8ul : V9X_GA102_PS20_CONSTANTS;
    const V9X_SM_INST *inst;
    v9x_u32 index;
    v9x_u32 k;

    for (index = 0ul; index < needs->words; ++index) {
        out[index] = 0ul;
    }
    if (program->major == 3ul) {
        v9x_ga102_ps20_flags(program, ints, bools, out);
        out += V9X_GA102_PS30_C_CONST;
        count = (needs->words - V9X_GA102_PS30_C_CONST) / 4ul;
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

/* Rows of a matrix form, and the channels each multiplies. */
static void v9x_ga102_ps20_matrix_size(v9x_u32 op, v9x_u32 *rows,
                                       v9x_u32 *columns)
{
    *rows = op == V9X_SM_OP_M4X4 || op == V9X_SM_OP_M3X4 ? 4ul :
            op == V9X_SM_OP_M3X2 ? 2ul : 3ul;
    *columns = op == V9X_SM_OP_M4X4 || op == V9X_SM_OP_M4X3 ? 4ul : 3ul;
}

/* How many registers source s of the instruction names. */
static v9x_u32 v9x_ga102_ps20_rows(const V9X_SM_INST *inst, v9x_u32 s)
{
    v9x_u32 rows = 1ul;
    v9x_u32 columns;

    if (inst->op >= V9X_SM_OP_M4X4 && inst->op <= V9X_SM_OP_M3X2 &&
        s == 1ul) {
        v9x_ga102_ps20_matrix_size(inst->op, &rows, &columns);
    }
    return rows;
}

/* The end of the constants a 3.0 program reads. */
static v9x_u32 v9x_ga102_ps20_reach(const V9X_SM_PROGRAM *program)
{
    const V9X_SM_INST *inst;
    v9x_u32 most = 0ul;
    v9x_u32 index;
    v9x_u32 end;
    v9x_u32 s;

    for (index = 0ul; index < program->count; ++index) {
        inst = &program->inst[index];
        for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
            end = (v9x_u32)inst->src[s].index + v9x_ga102_ps20_rows(inst, s);
            if (inst->src[s].file == V9X_SM_FILE_CONST && end > most) {
                most = end;
            }
        }
    }
    return most < V9X_GA102_PS30_CONSTANTS ? most : V9X_GA102_PS30_CONSTANTS;
}

static int v9x_ga102_ps20_is_lookup(v9x_u32 op)
{
    return op == V9X_SM_OP_TEX || op == V9X_SM_OP_TEXLDL ||
           op == V9X_SM_OP_TEXLDD;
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
    samplers->words = V9X_GA102_PS20_C_WORDS;
    samplers->handle = V9X_GA102_PS20_C_HANDLE;
    samplers->fog = V9X_GA102_PS20_C_FOG;
    if (program->major == 3ul) {
        samplers->words = V9X_GA102_PS30_C_CONST +
                          v9x_ga102_ps20_reach(program) * 4ul;
        samplers->handle = V9X_GA102_PS30_C_HANDLE;
        samplers->fog = V9X_GA102_PS30_C_FOG;
    }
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
        if (v9x_ga102_ps20_is_lookup(inst->op) &&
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

/* A 3.0 input, by the varying its dcl names. */
static void v9x_ga102_ps20_name_varying(V9X_GA102_PS20_GEN *gen, v9x_u32 n)
{
    v9x_u32 varying = n < V9X_GA102_PS20_INPUTS30 ? gen->varying[n]
                                                  : V9X_GA102_PS20_NONE;

    if (varying == V9X_GA102_PS20_NONE) {
        gen->unsupported = 1ul;
    } else if (varying < V9X_GA102_PS20_IN_TEXTURE) {
        v9x_ga102_ps20_name(gen, gen->colour, V9X_GA102_PS20_COLOURS,
                            varying);
    } else {
        v9x_ga102_ps20_name(gen, gen->coords, V9X_GA102_PS20_TEXCOORDS,
                            varying - V9X_GA102_PS20_IN_TEXTURE);
    }
}

static void v9x_ga102_ps20_name_source(V9X_GA102_PS20_GEN *gen,
                                       const V9X_SM_REG *src)
{
    v9x_u32 n = src->index;
    v9x_u32 reads = v9x_ga102_ps20_picks(src->swizzle);

    if (gen->vs != 0ul && src->file == V9X_SM_FILE_CONST) {
        if (src->rel == 0u) {
            gen->reach = n >= gen->reach ? n + 1ul : gen->reach;
        } else if (src->rel_file == V9X_SM_FILE_ADDR) {
            v9x_ga102_ps20_name(gen, &gen->a0, 1ul, 0ul);
        } else {
            gen->unsupported = 1ul;
        }
        return;
    }
    if (src->rel != 0u) {
        /* v#[aL]: any input there is. */
        if (gen->sm3 == 0ul || src->file != V9X_SM_FILE_INPUT ||
            src->rel_file != V9X_SM_FILE_LOOP) {
            gen->unsupported = 1ul;
            return;
        }
        for (n = 0ul; n < V9X_GA102_PS20_INPUTS30; ++n) {
            if (gen->varying[n] != V9X_GA102_PS20_NONE) {
                v9x_ga102_ps20_name_varying(gen, n);
            }
        }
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
        if (gen->vs != 0ul) {
            v9x_ga102_ps20_name(gen, gen->vs_in, V9X_GA102_VS_INPUTS, n);
            break;
        }
        if (gen->sm3 != 0ul) {
            v9x_ga102_ps20_name_varying(gen, n);
            break;
        }
        v9x_ga102_ps20_name(gen, gen->colour, V9X_GA102_PS20_COLOURS, n);
        break;
    case V9X_SM_FILE_MISCTYPE:
        v9x_ga102_ps20_name(gen, gen->misc, 2ul, n);
        break;
    case V9X_SM_FILE_TEXTURE:
        if (gen->vs != 0ul) {
            gen->unsupported = 1ul;         /* a0 is no source */
            break;
        }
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
    if (gen->vs != 0ul && dst->file == V9X_SM_FILE_ADDR) {
        if (n != 0ul) {
            gen->unsupported = 1ul;
        }
        v9x_ga102_ps20_name(gen, &gen->a0, 1ul, 0ul);
        return;
    }
    if (gen->vs != 0ul && dst->file != V9X_SM_FILE_TEMP) {
        n = v9x_ga102_vs_output(dst);
        v9x_ga102_ps20_name(gen, gen->vs_out, V9X_GA102_VS_OUTPUTS, n);
        if (n < V9X_GA102_VS_OUTPUTS) {
            gen->vs_written[n] |= n == V9X_GA102_PS20_IN_FOG ||
                                          n == V9X_GA102_PS20_INPUTS + 1ul ?
                                      1ul : mask;
        }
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
    case V9X_SM_FILE_PREDICATE:
        gen->predicates = 1ul;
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

/* A dcl: a sampler's kind, or which varying a 3.0 input is. One that the
 * vertex does not carry stays NONE, which only matters if it is read. */
static void v9x_ga102_ps20_name_dcl(V9X_GA102_PS20_GEN *gen,
                                    const V9X_SM_INST *inst)
{
    v9x_u32 n = inst->dst.index;
    v9x_u32 which = inst->imm[1];

    if (inst->dst.file == V9X_SM_FILE_SAMPLER &&
        n < V9X_GA102_PS20_SAMPLERS) {
        gen->type[n] = inst->imm[2];
    }
    if (gen->sm3 == 0ul || inst->dst.file != V9X_SM_FILE_INPUT ||
        n >= V9X_GA102_PS20_INPUTS30) {
        return;
    }
    if (inst->imm[0] == V9X_GA102_PS20_USAGE_COLOUR &&
        which < V9X_GA102_PS20_COLOURS) {
        gen->varying[n] = V9X_GA102_PS20_IN_COLOUR + which;
    } else if (inst->imm[0] == V9X_GA102_PS20_USAGE_TEXCOORD &&
               which < V9X_GA102_PS20_TEXCOORDS) {
        gen->varying[n] = V9X_GA102_PS20_IN_TEXTURE + which;
    }
}

/* Whether the instruction is 3.0's flow control, and what it names: ifc and
 * breakc compare two values. */
static int v9x_ga102_ps20_name_flow(V9X_GA102_PS20_GEN *gen,
                                    const V9X_SM_INST *inst)
{
    switch (inst->op) {
    case V9X_SM_OP_IFC:
    case V9X_SM_OP_BREAKC:
        v9x_ga102_ps20_name_source(gen, &inst->src[0]);
        v9x_ga102_ps20_name_source(gen, &inst->src[1]);
        break;
    case V9X_SM_OP_REP:
    case V9X_SM_OP_LOOP:
        gen->loop_registers = 1ul;
        break;
    case V9X_SM_OP_IF:
    case V9X_SM_OP_BREAKP:
    case V9X_SM_OP_ELSE:
    case V9X_SM_OP_ENDIF:
    case V9X_SM_OP_ENDREP:
    case V9X_SM_OP_ENDLOOP:
    case V9X_SM_OP_BREAK:
    case V9X_SM_OP_CALL:
    case V9X_SM_OP_CALLNZ:
    case V9X_SM_OP_RET:
    case V9X_SM_OP_LABEL:
        break;
    default:
        return 0;
    }
    gen->flow = 1ul;
    return 1;
}

static void v9x_ga102_ps20_name_inst(V9X_GA102_PS20_GEN *gen,
                                     const V9X_SM_INST *inst)
{
    v9x_u32 s;

    if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u) {
        /* texkill is refused with one: the pages do not say which of p0's
         * channels it would go by. */
        if (gen->sm3 == 0ul || inst->op == V9X_SM_OP_TEXKILL ||
            (inst->pred.mod != V9X_SM_SRC_NONE &&
             inst->pred.mod != V9X_SM_SRC_NOT)) {
            gen->unsupported = 1ul;
            return;
        }
        gen->predicates = 1ul;
    }
    if (inst->op == V9X_SM_OP_DCL) {
        v9x_ga102_ps20_name_dcl(gen, inst);
        return;
    }
    if (inst->op == V9X_SM_OP_NOP || inst->op == V9X_SM_OP_DEF ||
        (gen->vs != 0ul && (inst->op == V9X_SM_OP_DEFI ||
                            inst->op == V9X_SM_OP_DEFB))) {
        return;
    }
    if (gen->sm3 != 0ul &&
        (inst->op == V9X_SM_OP_DEFI || inst->op == V9X_SM_OP_DEFB ||
         v9x_ga102_ps20_name_flow(gen, inst))) {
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
        v9x_u32 rows = v9x_ga102_ps20_rows(inst, s);

        if (src.file == V9X_SM_FILE_SAMPLER &&
            (!v9x_ga102_ps20_is_lookup(inst->op) || s != 1ul)) {
            gen->unsupported = 1ul;
            return;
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
                               inst->op == V9X_SM_OP_SINCOS &&
                                       gen->vs == 0ul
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
    v9x_u32 varying;

    switch (src->file) {
    case V9X_SM_FILE_TEMP:
        return gen->temp[src->index];
    case V9X_SM_FILE_INPUT:
        if (gen->vs != 0ul) {
            return gen->vs_in[src->index];
        }
        if (gen->sm3 != 0ul) {
            varying = gen->varying[src->index];
            return varying < V9X_GA102_PS20_IN_TEXTURE ?
                       gen->colour[varying] :
                       gen->coords[varying - V9X_GA102_PS20_IN_TEXTURE];
        }
        return gen->colour[src->index];
    case V9X_SM_FILE_MISCTYPE:
        return gen->misc[src->index];
    default:
        return gen->ps1x != 0ul && gen->ps14 == 0ul ? gen->treg[src->index]
                                                    : gen->coords[src->index];
    }
}

/* Lane lane of v#[aL] into scratch: the chip has no index into registers, so
 * every input there is has its turn. One there is not reads zero. */
static void v9x_ga102_ps20_relative(V9X_GA102_PS20_GEN *gen,
                                    const V9X_SM_REG *src, v9x_u32 lane,
                                    v9x_u32 scratch)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    V9X_SM_REG at = *src;
    v9x_u32 n;

    if (gen->al == V9X_GA102_PS20_NONE) {
        gen->unsupported = 1ul;             /* outside a loop */
        return;
    }
    v9x_ga102_sh_mov(sh, scratch, RZ);
    for (n = 0ul; n < V9X_GA102_PS20_INPUTS30; ++n) {
        if (gen->varying[n] == V9X_GA102_PS20_NONE) {
            continue;
        }
        at.index = (v9x_u16)n;
        v9x_ga102_sh_imm(sh, v9x_ga102_ps20_bits(
                                 (float)((v9x_s32)n - (v9x_s32)src->index)));
        v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED_INDEX, V9X_GA102_SH_CC_EQ,
                           R(gen->al), IMM);
        v9x_ga102_sh_predicate(sh, V9X_GA102_PS20_PRED_INDEX);
        v9x_ga102_sh_mov(sh, scratch,
                         R(v9x_ga102_ps20_base(gen, &at) + lane));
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
    if (src->rel != 0u && gen->vs != 0ul) {
        x = R(v9x_ga102_vs_relative(gen, src, index, slot) + lane);
    } else if (src->rel != 0u) {
        v9x_ga102_ps20_relative(gen, src, lane, scratch);
        x = scratch;
    } else if (src->file == V9X_SM_FILE_CONST) {
        x = index < gen->c_count ? C(gen->c_first + index * 4ul + lane) : RZ;
    } else if (src->file == V9X_SM_FILE_MISCTYPE) {
        /* vPos has no z and w; vFace is the same in every channel. */
        x = index == V9X_GA102_PS20_VFACE ? R(gen->misc[index]) :
            lane < 2ul ? R(gen->misc[index] + lane) : RZ;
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
    if (gen->vs != 0ul && dst->file != V9X_SM_FILE_TEMP) {
        return gen->vs_out[v9x_ga102_vs_output(dst)];
    }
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

static v9x_u32 v9x_ga102_ps20_kind(const V9X_GA102_PS20_GEN *gen,
                                   v9x_u32 op)
{
    if (gen->vs != 0ul && op == V9X_SM_OP_EXPP) {
        return V9X_GA102_PS20_MIXED;
    }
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
    case V9X_SM_OP_LIT:
    case V9X_SM_OP_DST:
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
 * later one. A matrix is as many registers as it has rows. */
static int v9x_ga102_ps20_aliased(const V9X_GA102_PS20_GEN *gen,
                                  const V9X_SM_INST *inst)
{
    v9x_u32 kind = v9x_ga102_ps20_kind(gen, inst->op);
    v9x_u32 lane;
    v9x_u32 s;
    v9x_u32 c;

    if (kind == V9X_GA102_PS20_ONCE) {
        return 0;
    }
    for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
        if (inst->src[s].file != inst->dst.file ||
            inst->dst.index < inst->src[s].index ||
            inst->dst.index >= (v9x_u32)inst->src[s].index +
                                   v9x_ga102_ps20_rows(inst, s)) {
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
    v9x_u32 a = v9x_ga102_ps20_reg(
        gen, v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, 0ul, 0ul), 0ul);
    v9x_u32 c;

    v9x_ga102_sh_imm(sh, V9X_GA102_PS20_INV_TWO_PI);
    v9x_ga102_sh_fmul(sh, work, a, IMM);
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
    if (inst->op == V9X_SM_OP_LIT || inst->op == V9X_SM_OP_DST ||
        inst->op == V9X_SM_OP_EXPP) {
        v9x_ga102_vs_whole(gen, inst, c, out);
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
    if (inst->op == V9X_SM_OP_SGN) {        /* its others are scratch */
        v9x_ga102_vs_sign(gen, out, a);
        return sat;
    }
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
    case V9X_SM_OP_SLT:
    case V9X_SM_OP_SGE:
        v9x_ga102_vs_compare(gen, out, inst->op == V9X_SM_OP_SLT ?
                                           V9X_GA102_SH_CC_LT :
                                           V9X_GA102_SH_CC_GE, a, b);
        return sat;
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
    case V9X_SM_OP_DSX:
    case V9X_SM_OP_DSY:
        a = v9x_ga102_ps20_reg(gen, v9x_ga102_ps20_signed(gen, a, 0ul), 0ul);
        c = inst->op == V9X_SM_OP_DSX ? V9X_GA102_SH_ACROSS :
                                        V9X_GA102_SH_DOWN;
        v9x_ga102_sh_neighbour(sh, work, a, c);
        v9x_ga102_sh_difference(sh, out, work, a, c);
        return sat;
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
    v9x_u32 kind = v9x_ga102_ps20_kind(gen, inst->op);
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 c;

    if (inst->op == V9X_SM_OP_NRM) {
        v9x_ga102_ps20_normal(gen, inst, to, sat);
        return;
    }
    if (inst->op == V9X_SM_OP_SINCOS) {
        v9x_ga102_ps20_sincos(gen, inst, to);
        /* A vertex shader's z and w are zero (the reference's rule); a pixel
         * shader's are left. */
        for (c = 2ul; c < 4ul && gen->vs != 0ul; ++c) {
            if ((inst->dst.mask & (1u << c)) != 0u) {
                v9x_ga102_sh_mov(&gen->sh, R(to + c), RZ);
            }
        }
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

/* p0's channel the instruction's channel c goes by, as a predicate. */
static v9x_u32 v9x_ga102_ps20_channel(const V9X_SM_REG *pred, v9x_u32 c)
{
    return (V9X_GA102_PS20_PRED_P0 +
            (((v9x_u32)pred->swizzle >> (2ul * c)) & 3ul)) |
           (pred->mod == V9X_SM_SRC_NOT ? V9X_GA102_SH_PNOT : 0ul);
}

/*
 * The predicate under which channel c of the instruction's result counts: the
 * pixel is in, and p0 says so. PT when it always does. Uses P0 and the
 * intermediate.
 */
static v9x_u32 v9x_ga102_ps20_guard(V9X_GA102_PS20_GEN *gen,
                                    const V9X_SM_INST *inst, v9x_u32 c)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    int predicated = (inst->flags & V9X_SM_INST_PREDICATED) != 0u;

    if (!predicated) {
        return gen->frames != 0ul ? V9X_GA102_PS20_PRED_IN : V9X_GA102_SH_PT;
    }
    if (gen->frames == 0ul) {
        return v9x_ga102_ps20_channel(&inst->pred, c);
    }
    /* What the pixel is out by, which is 0 when it is in, or 1 where p0
     * says no. */
    v9x_ga102_sh_imm(sh, V9X_GA102_PS20_ONE);
    v9x_ga102_sh_sel(sh, work, R(V9X_GA102_PS20_R_OUT), IMM,
                     v9x_ga102_ps20_channel(&inst->pred, c));
    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, V9X_GA102_SH_CC_EQ, work, RZ);
    return V9X_GA102_PS20_PRED;
}

/* The next instruction only where guard holds. */
static void v9x_ga102_ps20_only(V9X_GA102_PS20_GEN *gen, v9x_u32 guard)
{
    if (guard != V9X_GA102_SH_PT) {
        v9x_ga102_sh_predicate(&gen->sh, guard);
    }
}

/* The four registers from from on into the destination's written channels,
 * where they count. */
static void v9x_ga102_ps20_put(V9X_GA102_PS20_GEN *gen,
                               const V9X_SM_INST *inst, v9x_u32 to,
                               v9x_u32 from)
{
    v9x_u32 guard;
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) != 0u) {
            guard = v9x_ga102_ps20_guard(gen, inst, c);
            v9x_ga102_ps20_only(gen, guard);
            v9x_ga102_sh_mov(&gen->sh, R(to + c), R(from + c));
        }
    }
}

/* Whether what the instruction writes may not count for every pixel. */
static int v9x_ga102_ps20_guarded(const V9X_GA102_PS20_GEN *gen,
                                  const V9X_SM_INST *inst)
{
    return gen->frames != 0ul ||
           (inst->flags & V9X_SM_INST_PREDICATED) != 0u;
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
        v9x_ga102_ps20_put(gen, &depth, V9X_GA102_PS20_R_DEPTH,
                           V9X_GA102_PS20_R_RESULT);
        return;
    }
    if (gen->ps1x != 0ul) {
        v9x_ga102_ps20_compute(gen, inst, V9X_GA102_PS20_R_RESULT, 0);
        v9x_ga102_ps20_finish1x(gen, inst, V9X_GA102_PS20_R_RESULT);
        v9x_ga102_ps20_write(gen, &inst->dst, V9X_GA102_PS20_R_RESULT);
        return;
    }
    if (v9x_ga102_ps20_guarded(gen, inst) ||
        v9x_ga102_ps20_aliased(gen, inst)) {
        v9x_ga102_ps20_compute(gen, inst, V9X_GA102_PS20_R_RESULT, sat);
        v9x_ga102_ps20_put(gen, inst, v9x_ga102_ps20_target(gen, &inst->dst),
                           V9X_GA102_PS20_R_RESULT);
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
 * those from at on, biased by register bias (RZ for none), or at the level in
 * it, as lod says (V9X_GA102_SH_LOD_*); or with the level that the gradients
 * in the four registers from bias on give (V9X_GA102_PS20_GRADIENTS). A cube's
 * direction is divided by its largest magnitude first, in place, as Mesa's
 * older compiler does for every chip.
 */
#define V9X_GA102_PS20_GRADIENTS     0x100ul

static void v9x_ga102_ps20_lookup(V9X_GA102_PS20_GEN *gen, v9x_u32 n,
                                  v9x_u32 type, v9x_u32 at, v9x_u32 lod,
                                  v9x_u32 bias, v9x_u32 to)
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
    if (lod == V9X_GA102_PS20_GRADIENTS) {
        v9x_ga102_sh_tex_gradients(sh, R(to), R(to + 2ul), R(at), bias, 0ul,
                                   gen->c_handle + n, 0xful, 0ul);
        return;
    }
    v9x_ga102_sh_tex(sh, R(to), R(to + 2ul), R(at), bias, 0ul,
                     gen->c_handle + n,
                     type == V9X_GA102_PS20_2D ? V9X_GA102_SH_TEX_2D :
                     type == V9X_GA102_PS20_CUBE ? V9X_GA102_SH_TEX_CUBE :
                                                   V9X_GA102_SH_TEX_3D,
                     lod, 0xful, 0ul);
}

/* texldd's src2 and src3, du/dx du/dy dv/dx dv/dy. */
static void v9x_ga102_ps20_gradients(V9X_GA102_PS20_GEN *gen,
                                     const V9X_SM_INST *inst)
{
    v9x_u32 k;

    for (k = 0ul; k < 4ul; ++k) {
        v9x_ga102_ps20_add(gen, R(V9X_GA102_PS20_R_RESULT2 + k),
                           v9x_ga102_ps20_source(gen,
                                                 &inst->src[2ul + (k & 1ul)],
                                                 0ul, k >> 1, 0ul), RZ);
    }
}

/* texld, texldp and texldb of 2.0, and 3.0's texldl and texldd. */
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
    v9x_u32 lod = V9X_GA102_SH_LOD_AUTO;
    v9x_u32 type;
    v9x_u32 count;
    v9x_u32 x;
    v9x_u32 c;
    int plain = inst->op == V9X_SM_OP_TEX;
    int whole = inst->dst.file == V9X_SM_FILE_TEMP &&
                inst->dst.mask == 0xfu &&
                (inst->dst.mod & V9X_SM_DST_SAT) == 0u &&
                inst->src[1].swizzle == V9X_GA102_PS20_IDENTITY &&
                !v9x_ga102_ps20_guarded(gen, inst);

    if (n >= V9X_GA102_PS20_SAMPLERS ||
        (src->file == V9X_SM_FILE_CONST && gen->sm3 == 0ul)) {
        gen->unsupported = 1ul;
        return;
    }
    type = gen->type[n];
    if (type < V9X_GA102_PS20_2D || type > V9X_GA102_PS20_VOLUME ||
        (inst->op == V9X_SM_OP_TEXLDD && type != V9X_GA102_PS20_2D)) {
        gen->unsupported = 1ul;
        return;
    }
    count = type == V9X_GA102_PS20_2D ? 2ul : 3ul;
    if (inst->op == V9X_SM_OP_TEXLDD) {
        lod = V9X_GA102_PS20_GRADIENTS;
        bias = R(V9X_GA102_PS20_R_RESULT2);
        v9x_ga102_ps20_gradients(gen, inst);
    } else if (!plain || (inst->control & V9X_SM_TEX_BIAS) != 0u) {
        lod = plain ? V9X_GA102_SH_LOD_BIAS : V9X_GA102_SH_LOD_LEVEL;
        bias = R(V9X_GA102_PS20_R_BIAS);
        v9x_ga102_ps20_add(gen, bias, v9x_ga102_ps20_source(gen, src, 0ul,
                                                            3ul, 0ul), RZ);
    }
    if (plain && (inst->control & V9X_SM_TEX_PROJECT) != 0u) {
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP,
                          v9x_ga102_ps20_source(gen, src, 0ul, 3ul, 0ul));
        for (c = 0ul; c < count; ++c) {
            v9x_ga102_ps20_mul(gen, R(at + c), work,
                               v9x_ga102_ps20_source(gen, src, 0ul, c, 0ul));
        }
    } else if (type != V9X_GA102_PS20_CUBE && src->rel == 0u &&
               (src->file == V9X_SM_FILE_TEMP ||
                src->file == V9X_SM_FILE_INPUT ||
                src->file == V9X_SM_FILE_TEXTURE) &&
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
    v9x_ga102_ps20_lookup(gen, n, type, at, lod, bias, to);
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
    v9x_ga102_ps20_put(gen, inst, v9x_ga102_ps20_target(gen, &inst->dst),
                       V9X_GA102_PS20_R_RESULT);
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
                          V9X_GA102_PS20_R_COORDS, V9X_GA102_SH_LOD_AUTO, RZ,
                          V9X_GA102_PS20_R_TEXEL);
    v9x_ga102_ps20_write(gen, &inst->dst, V9X_GA102_PS20_R_TEXEL);
}

/* What texkill tests, x y z of the registers from reg on. */
static void v9x_ga102_ps20_kill(V9X_GA102_PS20_GEN *gen, v9x_u32 reg)
{
    v9x_u32 least = R(V9X_GA102_PS20_R_KILL);
    v9x_u32 to = gen->frames != 0ul ? R(V9X_GA102_PS20_R_WORK) : least;
    v9x_u32 c;

    for (c = 0ul; c < 3ul; ++c) {
        v9x_ga102_sh_fmin(&gen->sh, to, c == 0ul ? least : to, R(reg + c));
    }
    if (to != least) {
        v9x_ga102_sh_predicate(&gen->sh, V9X_GA102_PS20_PRED_IN);
        v9x_ga102_sh_mov(&gen->sh, least, to);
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
    v9x_ga102_ps20_lookup(gen, stage, type, at, V9X_GA102_SH_LOD_AUTO, RZ,
                          V9X_GA102_PS20_R_TEXEL);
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
    v9x_u32 flat;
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
        flat = gen->desc->flat != 0ul && n < V9X_GA102_PS20_IN_TEXTURE ?
                   1ul : 0ul;
        v9x_ga102_sph_pixel_in(header, V9X_GA102_ATTR_GENERIC(n), count,
                               flat != 0ul ? V9X_GA102_INTERP_FLAT :
                                             V9X_GA102_INTERP_PERSPECTIVE);
        for (c = 0ul; c < count; ++c) {
            v9x_ga102_sh_ipa(sh, R(at[n] + c),
                             V9X_GA102_ATTR_GENERIC(n) + 4ul * c,
                             flat != 0ul ? V9X_GA102_SH_IPA_FLAT :
                                           V9X_GA102_SH_IPA_PASS);
        }
    }
    /* A flat one is a corner's own value, not over w. */
    n = gen->desc->flat != 0ul ? V9X_GA102_PS20_IN_TEXTURE : 0ul;
    for (; n < V9X_GA102_PS20_INPUTS; ++n) {
        count = n == V9X_GA102_PS20_IN_FOG ? 1ul : 4ul;
        for (c = 0ul; c < count && at[n] != V9X_GA102_PS20_NONE; ++c) {
            v9x_ga102_sh_fmul_rz(sh, R(at[n] + c), R(at[n] + c), w);
        }
    }
}

/*
 * vPos and vFace. The chip's position is the pixel's centre, half a pixel past
 * the whole number Direct3D 9 gives, and is not over w. The face is made the
 * sign of 1: its all ones are no number, so not equal to 0 in the comparison
 * that also holds for those.
 */
static void v9x_ga102_ps20_misc(V9X_GA102_PS20_GEN *gen, v9x_u32 *header)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 at = gen->misc[V9X_GA102_PS20_VPOS];
    v9x_u32 face = gen->misc[V9X_GA102_PS20_VFACE];
    v9x_u32 c;

    if (at != V9X_GA102_PS20_NONE) {
        v9x_ga102_sph_pixel_position(header);
        for (c = 0ul; c < 2ul; ++c) {
            v9x_ga102_sh_ipa(sh, R(at + c),
                             V9X_GA102_PS20_ATTR_POSITION + 4ul * c,
                             V9X_GA102_SH_IPA_PASS);
        }
        for (c = 0ul; c < 2ul; ++c) {
            v9x_ga102_ps20_add_bits(gen, R(at + c), R(at + c),
                                    V9X_GA102_PS20_MINUS_HALF);
        }
    }
    if (face != V9X_GA102_PS20_NONE) {
        v9x_ga102_sh_ipa(sh, R(face), V9X_GA102_PS20_ATTR_FACE,
                         V9X_GA102_SH_IPA_FLAT);
        v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, V9X_GA102_SH_CC_NEU,
                           R(face), RZ);
        v9x_ga102_ps20_load(gen, R(face), V9X_GA102_PS20_MINUS_ONE);
        v9x_ga102_sh_predicate(sh, V9X_GA102_PS20_PRED);
        v9x_ga102_ps20_load(gen, R(face), V9X_GA102_PS20_ONE);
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
            v9x_ga102_sh_fadd(sh, R(c), R(c), NEG(C(gen->c_fog + c)));
            v9x_ga102_sh_fmad(sh, R(c), R(c), factor, C(gen->c_fog + c));
        }
    }
    if (gen->depth != 0ul) {
        v9x_ga102_ps20_clamp(gen, R(V9X_GA102_PS20_R_DEPTH));
    }
}

/* ---- 3.0's flow control. ---- */

/* The comparison's code. Only not-equal holds for what is no number, as in
 * C. */
static v9x_u32 v9x_ga102_ps20_compare(v9x_u32 control)
{
    switch (control) {
    case V9X_SM_CMP_GT:
        return V9X_GA102_SH_CC_GT;
    case V9X_SM_CMP_EQ:
        return V9X_GA102_SH_CC_EQ;
    case V9X_SM_CMP_GE:
        return V9X_GA102_SH_CC_GE;
    case V9X_SM_CMP_LT:
        return V9X_GA102_SH_CC_LT;
    case V9X_SM_CMP_LE:
        return V9X_GA102_SH_CC_LE;
    default:
        return V9X_GA102_SH_CC_NEU;
    }
}

/* setp: p0's written channels, where they count. */
static void v9x_ga102_ps20_setp(V9X_GA102_PS20_GEN *gen,
                                const V9X_SM_INST *inst)
{
    v9x_u32 guard;
    v9x_u32 a;
    v9x_u32 b;
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) == 0u) {
            continue;
        }
        a = v9x_ga102_ps20_reg(
            gen, v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, c, 0ul),
            0ul);
        b = v9x_ga102_ps20_source(gen, &inst->src[1], 0ul, c, 1ul);
        guard = v9x_ga102_ps20_guard(gen, inst, c);
        v9x_ga102_ps20_only(gen, guard);
        v9x_ga102_sh_fsetp(&gen->sh, V9X_GA102_PS20_PRED_P0 + c,
                           v9x_ga102_ps20_compare(inst->control), a, b);
    }
}

/* The predicate that says what a branch turns on: a boolean constant or p0 at
 * flag, or with flag null the comparison of ifc and breakc. */
static v9x_u32 v9x_ga102_ps20_test(V9X_GA102_PS20_GEN *gen,
                                   const V9X_SM_INST *inst,
                                   const V9X_SM_REG *flag)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 a;

    if (flag == 0) {
        a = v9x_ga102_ps20_reg(
            gen, v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, 0ul, 0ul),
            0ul);
        v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED,
                           v9x_ga102_ps20_compare(inst->control), a,
                           v9x_ga102_ps20_source(gen, &inst->src[1], 0ul, 0ul,
                                                 1ul));
        return V9X_GA102_PS20_PRED;
    }
    if (flag->rel != 0u || (flag->mod != V9X_SM_SRC_NONE &&
                            flag->mod != V9X_SM_SRC_NOT)) {
        gen->unsupported = 1ul;
        return V9X_GA102_SH_PT;
    }
    if (flag->file == V9X_SM_FILE_PREDICATE) {
        return v9x_ga102_ps20_channel(flag, 0ul);
    }
    if (flag->file != V9X_SM_FILE_CONSTBOOL ||
        flag->index >= V9X_GA102_PS30_FLAGS) {
        gen->unsupported = 1ul;
        return V9X_GA102_SH_PT;
    }
    a = v9x_ga102_ps20_reg(gen, C(V9X_GA102_PS30_C_BOOL + flag->index), 0ul);
    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED,
                       flag->mod == V9X_SM_SRC_NOT ? V9X_GA102_SH_CC_EQ :
                                                     V9X_GA102_SH_CC_NE,
                       a, RZ);
    return V9X_GA102_PS20_PRED;
}

/* P1 again, after what the pixel is out by has changed. */
static void v9x_ga102_ps20_settle(V9X_GA102_PS20_GEN *gen)
{
    v9x_ga102_sh_fsetp(&gen->sh, V9X_GA102_PS20_PRED_IN, V9X_GA102_SH_CC_EQ,
                       R(V9X_GA102_PS20_R_OUT), RZ);
}

/* One more thing open, whose test is predicate test. */
static struct v9x_ga102_ps20_frame *v9x_ga102_ps20_open(
    V9X_GA102_PS20_GEN *gen, v9x_u32 test)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    struct v9x_ga102_ps20_frame *frame;
    v9x_u32 out = R(V9X_GA102_PS20_R_OUT);
    v9x_u32 further = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 by = R(V9X_GA102_PS20_R_WORK2);

    if (gen->frames == V9X_GA102_PS20_FRAMES) {
        gen->unsupported = 1ul;
        return 0;
    }
    if (gen->frames == 0ul) {
        v9x_ga102_sh_imm(sh, V9X_GA102_PS20_ONE);
        v9x_ga102_sh_sel(sh, out, RZ, IMM, test);
    } else {
        v9x_ga102_ps20_add_bits(gen, further, out, V9X_GA102_PS20_ONE);
        v9x_ga102_sh_imm(sh, V9X_GA102_PS20_ONE);
        v9x_ga102_sh_sel(sh, by, RZ, IMM, test);
        v9x_ga102_sh_sel(sh, out, by, further, V9X_GA102_PS20_PRED_IN);
    }
    v9x_ga102_ps20_settle(gen);
    frame = &gen->frame[gen->frames++];
    frame->loop = 0ul;
    frame->skip = V9X_GA102_PS20_NONE;
    return frame;
}

/* And one less. With nothing open every pixel is in, and nothing asks. */
static void v9x_ga102_ps20_close(V9X_GA102_PS20_GEN *gen)
{
    v9x_u32 out = R(V9X_GA102_PS20_R_OUT);

    --gen->frames;
    if (gen->frames == 0ul) {
        return;
    }
    v9x_ga102_ps20_add_bits(gen, out, out, V9X_GA102_PS20_MINUS_ONE);
    v9x_ga102_sh_fmax(&gen->sh, out, out, RZ);
    v9x_ga102_ps20_settle(gen);
}

/* A branch past what follows, for when no pixel of the group is in. */
static v9x_u32 v9x_ga102_ps20_skip(V9X_GA102_PS20_GEN *gen)
{
    struct v9x_ga102_sh *sh = &gen->sh;

    v9x_ga102_sh_any(sh, V9X_GA102_PS20_PRED, V9X_GA102_PS20_PRED_IN);
    v9x_ga102_sh_predicate(sh, V9X_GA102_PS20_PRED | V9X_GA102_SH_PNOT);
    return v9x_ga102_sh_branch(sh);
}

static void v9x_ga102_ps20_land(V9X_GA102_PS20_GEN *gen, v9x_u32 skip)
{
    if (skip != V9X_GA102_PS20_NONE) {
        v9x_ga102_sh_target(&gen->sh, skip, v9x_ga102_sh_label(&gen->sh));
    }
}

/* Whether the half of an if after instruction at is worth a jump: it has a
 * lookup, a loop or a call, or is long. */
static int v9x_ga102_ps20_worth(const V9X_SM_PROGRAM *program, v9x_u32 at)
{
    v9x_u32 depth = 0ul;
    v9x_u32 count;
    v9x_u32 op;

    for (count = 0ul; count < V9X_GA102_PS20_WORTH; ++count) {
        ++at;
        if (at >= program->count) {
            return 0;
        }
        op = program->inst[at].op;
        if (v9x_ga102_ps20_is_lookup(op) || op == V9X_SM_OP_REP ||
            op == V9X_SM_OP_LOOP || op == V9X_SM_OP_CALL ||
            op == V9X_SM_OP_CALLNZ) {
            return 1;
        }
        if (op == V9X_SM_OP_IF || op == V9X_SM_OP_IFC) {
            ++depth;
        } else if (op == V9X_SM_OP_ENDIF || op == V9X_SM_OP_ELSE) {
            if (depth == 0ul) {
                return 0;
            }
            depth -= op == V9X_SM_OP_ENDIF ? 1ul : 0ul;
        }
    }
    return 1;
}

static void v9x_ga102_ps20_if(V9X_GA102_PS20_GEN *gen, v9x_u32 at)
{
    const V9X_SM_INST *inst = &gen->program->inst[at];
    struct v9x_ga102_ps20_frame *frame;

    frame = v9x_ga102_ps20_open(
        gen, v9x_ga102_ps20_test(gen, inst, inst->op == V9X_SM_OP_IF ?
                                                &inst->src[0] : 0));
    if (frame != 0 && v9x_ga102_ps20_worth(gen->program, at)) {
        frame->skip = v9x_ga102_ps20_skip(gen);
    }
}

/* What was out by 1 is in and the reverse; what is out by more stays. */
static void v9x_ga102_ps20_else(V9X_GA102_PS20_GEN *gen, v9x_u32 at)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    struct v9x_ga102_ps20_frame *frame = &gen->frame[gen->frames - 1ul];
    v9x_u32 out = R(V9X_GA102_PS20_R_OUT);

    v9x_ga102_ps20_land(gen, frame->skip);
    frame->skip = V9X_GA102_PS20_NONE;
    v9x_ga102_sh_imm(sh, V9X_GA102_PS20_ONE);
    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, V9X_GA102_SH_CC_LE, out, IMM);
    v9x_ga102_sh_predicate(sh, V9X_GA102_PS20_PRED);
    v9x_ga102_ps20_add_bits(gen, out, NEG(out), V9X_GA102_PS20_ONE);
    v9x_ga102_ps20_settle(gen);
    if (v9x_ga102_ps20_worth(gen->program, at)) {
        frame->skip = v9x_ga102_ps20_skip(gen);
    }
}

/*
 * rep and loop: the turns left, and aL, are the same in every pixel. A turn is
 * run whenever a pixel of the group is in, and the first is jumped over when
 * none is.
 */
static void v9x_ga102_ps20_loop(V9X_GA102_PS20_GEN *gen,
                                const V9X_SM_INST *inst)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    int counts = inst->op == V9X_SM_OP_LOOP;
    const V9X_SM_REG *count = &inst->src[counts ? 1 : 0];
    struct v9x_ga102_ps20_frame *frame;
    v9x_u32 turns = gen->loop_registers + gen->loops * 2ul;
    v9x_u32 i = V9X_GA102_PS30_C_INT + count->index * 4ul;

    if (gen->loops == V9X_GA102_PS20_LOOPS ||
        count->file != V9X_SM_FILE_CONSTINT ||
        count->index >= V9X_GA102_PS30_FLAGS) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_ga102_sh_mov(sh, R(turns), C(i));
    if (counts) {
        v9x_ga102_sh_mov(sh, R(turns + 1ul), C(i + 1ul));
    }
    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, V9X_GA102_SH_CC_GT, R(turns),
                       RZ);
    frame = v9x_ga102_ps20_open(gen, V9X_GA102_PS20_PRED);
    if (frame == 0) {
        return;
    }
    ++gen->loops;
    frame->loop = 1ul;
    frame->turns = turns;
    frame->count = i;
    frame->al = gen->al;
    if (counts) {
        gen->al = turns + 1ul;
    }
    frame->skip = v9x_ga102_ps20_skip(gen);
    frame->top = v9x_ga102_sh_label(sh);
}

static void v9x_ga102_ps20_loop_end(V9X_GA102_PS20_GEN *gen,
                                    const V9X_SM_INST *inst)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    struct v9x_ga102_ps20_frame *frame = &gen->frame[gen->frames - 1ul];
    v9x_u32 turns = R(frame->turns);
    v9x_u32 al = R(frame->turns + 1ul);
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);

    v9x_ga102_ps20_add_bits(gen, turns, turns, V9X_GA102_PS20_MINUS_ONE);
    if (inst->op == V9X_SM_OP_ENDLOOP) {
        v9x_ga102_sh_fadd(sh, al, al, C(frame->count + 2ul));
    }
    /* Another turn: some are left, for a pixel that is in. */
    v9x_ga102_sh_sel(sh, work, turns, RZ, V9X_GA102_PS20_PRED_IN);
    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, V9X_GA102_SH_CC_GT, work, RZ);
    v9x_ga102_sh_any(sh, V9X_GA102_PS20_PRED, V9X_GA102_PS20_PRED);
    v9x_ga102_sh_predicate(sh, V9X_GA102_PS20_PRED);
    v9x_ga102_sh_target(sh, v9x_ga102_sh_branch(sh), frame->top);
    v9x_ga102_ps20_land(gen, frame->skip);
    gen->al = frame->al;
    --gen->loops;
    v9x_ga102_ps20_close(gen);
}

/* break, breakc and breakp. */
static void v9x_ga102_ps20_break(V9X_GA102_PS20_GEN *gen,
                                 const V9X_SM_INST *inst)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 out = R(V9X_GA102_PS20_R_OUT);
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 ifs = 0ul;
    v9x_u32 test;
    v9x_u32 by;

    while (ifs < gen->frames &&
           gen->frame[gen->frames - 1ul - ifs].loop == 0ul) {
        ++ifs;
    }
    if (ifs == gen->frames) {
        gen->unsupported = 1ul;             /* no loop to leave */
        return;
    }
    by = v9x_ga102_ps20_bits((float)(ifs + 1ul));
    if (inst->op == V9X_SM_OP_BREAK) {
        v9x_ga102_sh_predicate(sh, V9X_GA102_PS20_PRED_IN);
        v9x_ga102_ps20_load(gen, out, by);
    } else {
        test = v9x_ga102_ps20_test(gen, inst, inst->op == V9X_SM_OP_BREAKP ?
                                                  &inst->src[0] : 0);
        v9x_ga102_sh_imm(sh, by);
        v9x_ga102_sh_sel(sh, work, RZ, IMM, test ^ V9X_GA102_SH_PNOT);
        v9x_ga102_sh_predicate(sh, V9X_GA102_PS20_PRED_IN);
        v9x_ga102_sh_mov(sh, out, work);
    }
    v9x_ga102_ps20_settle(gen);
}

static void v9x_ga102_ps20_walk(V9X_GA102_PS20_GEN *gen, v9x_u32 from,
                                v9x_u32 calls);

/* A subroutine's body in place of the call; callnz as an if around it. */
static void v9x_ga102_ps20_call(V9X_GA102_PS20_GEN *gen,
                                const V9X_SM_INST *inst, v9x_u32 calls)
{
    const V9X_SM_PROGRAM *program = gen->program;
    struct v9x_ga102_ps20_frame *frame = 0;
    v9x_u32 at;

    for (at = 0ul; at < program->count; ++at) {
        if (program->inst[at].op == V9X_SM_OP_LABEL &&
            program->inst[at].src[0].index == inst->src[0].index) {
            break;
        }
    }
    if (at == program->count || calls == V9X_GA102_PS20_CALLS) {
        gen->unsupported = 1ul;
        return;
    }
    if (inst->op == V9X_SM_OP_CALLNZ) {
        frame = v9x_ga102_ps20_open(
            gen, v9x_ga102_ps20_test(gen, inst, &inst->src[1]));
        if (frame == 0) {
            return;
        }
        frame->skip = v9x_ga102_ps20_skip(gen);
    }
    v9x_ga102_ps20_walk(gen, at + 1ul, calls + 1ul);
    if (frame != 0) {
        v9x_ga102_ps20_land(gen, frame->skip);
        v9x_ga102_ps20_close(gen);
    }
}

static void v9x_ga102_ps20_inst(V9X_GA102_PS20_GEN *gen,
                                const V9X_SM_INST *inst);

/* Whether the innermost thing open since base is a loop, or an if. */
static int v9x_ga102_ps20_inside(V9X_GA102_PS20_GEN *gen, v9x_u32 base,
                                 v9x_u32 loop)
{
    if (gen->frames == base ||
        gen->frame[gen->frames - 1ul].loop != loop) {
        gen->unsupported = 1ul;
        return 0;
    }
    return 1;
}

/* A 3.0 program from instruction from to its ret, or for the main program to
 * the first label. */
static void v9x_ga102_ps20_walk(V9X_GA102_PS20_GEN *gen, v9x_u32 from,
                                v9x_u32 calls)
{
    const V9X_SM_PROGRAM *program = gen->program;
    const V9X_SM_INST *inst;
    v9x_u32 base = gen->frames;
    v9x_u32 at;

    for (at = from; at < program->count && gen->unsupported == 0ul &&
                    gen->sh.overflow == 0ul; ++at) {
        inst = &program->inst[at];
        switch (inst->op) {
        case V9X_SM_OP_RET:
        case V9X_SM_OP_LABEL:
            if (gen->frames != base) {
                gen->unsupported = 1ul;
            }
            return;
        case V9X_SM_OP_IF:
        case V9X_SM_OP_IFC:
            v9x_ga102_ps20_if(gen, at);
            break;
        case V9X_SM_OP_ELSE:
            if (v9x_ga102_ps20_inside(gen, base, 0ul)) {
                v9x_ga102_ps20_else(gen, at);
            }
            break;
        case V9X_SM_OP_ENDIF:
            if (v9x_ga102_ps20_inside(gen, base, 0ul)) {
                v9x_ga102_ps20_land(gen,
                                    gen->frame[gen->frames - 1ul].skip);
                v9x_ga102_ps20_close(gen);
            }
            break;
        case V9X_SM_OP_REP:
        case V9X_SM_OP_LOOP:
            v9x_ga102_ps20_loop(gen, inst);
            break;
        case V9X_SM_OP_ENDREP:
        case V9X_SM_OP_ENDLOOP:
            if (v9x_ga102_ps20_inside(gen, base, 1ul)) {
                v9x_ga102_ps20_loop_end(gen, inst);
            }
            break;
        case V9X_SM_OP_BREAK:
        case V9X_SM_OP_BREAKC:
        case V9X_SM_OP_BREAKP:
            v9x_ga102_ps20_break(gen, inst);
            break;
        case V9X_SM_OP_CALL:
        case V9X_SM_OP_CALLNZ:
            v9x_ga102_ps20_call(gen, inst, calls);
            break;
        default:
            v9x_ga102_ps20_inst(gen, inst);
            break;
        }
    }
}

/* ---- Any instruction, and the program. ---- */

static void v9x_ga102_ps20_inst(V9X_GA102_PS20_GEN *gen,
                                const V9X_SM_INST *inst)
{
    v9x_u32 n;

    switch (inst->op) {
    case V9X_SM_OP_NOP:
    case V9X_SM_OP_DCL:
    case V9X_SM_OP_DEF:
    case V9X_SM_OP_DEFI:
    case V9X_SM_OP_DEFB:
        return;
    case V9X_SM_OP_SETP:
        v9x_ga102_ps20_setp(gen, inst);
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
    } else if (v9x_ga102_ps20_is_lookup(inst->op)) {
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
    /* A vertex shader's instructions, 1.1's too, are read as 2.0's. */
    v9x_u32 major = program->pixel != 0ul ? program->major : 2ul;
    v9x_u32 n;

    gen->desc = desc;
    gen->program = program;
    gen->vs = program->pixel != 0ul ? 0ul : 1ul;
    gen->a0 = V9X_GA102_PS20_NONE;
    gen->reach = 0ul;
    for (n = 0ul; n < V9X_GA102_VS_INPUTS; ++n) {
        gen->vs_in[n] = V9X_GA102_PS20_NONE;
    }
    for (n = 0ul; n < V9X_GA102_VS_OUTPUTS; ++n) {
        gen->vs_out[n] = V9X_GA102_PS20_NONE;
        gen->vs_written[n] = 0ul;
    }
    v9x_ga102_vs_forget_rows(gen);
    gen->sm3 = major == 3ul ? 1ul : 0ul;
    gen->c_first = V9X_GA102_PS20_C_CONST;
    gen->c_count = gen->vs != 0ul ? V9X_GA102_VS_CONSTANTS :
                   major == 1ul ? 8ul : V9X_GA102_PS20_CONSTANTS;
    gen->c_handle = V9X_GA102_PS20_C_HANDLE;
    gen->c_fog = V9X_GA102_PS20_C_FOG;
    if (gen->sm3 != 0ul) {
        gen->c_first = V9X_GA102_PS30_C_CONST;
        gen->c_count = V9X_GA102_PS30_CONSTANTS;
        gen->c_handle = V9X_GA102_PS30_C_HANDLE;
        gen->c_fog = V9X_GA102_PS30_C_FOG;
    }
    for (n = 0ul; n < V9X_GA102_PS20_INPUTS30; ++n) {
        gen->varying[n] = V9X_GA102_PS20_NONE;
    }
    gen->misc[0] = V9X_GA102_PS20_NONE;
    gen->misc[1] = V9X_GA102_PS20_NONE;
    gen->frames = 0ul;
    gen->loops = 0ul;
    gen->loop_registers = 0ul;
    gen->al = V9X_GA102_PS20_NONE;
    gen->flow = 0ul;
    gen->predicates = 0ul;
    gen->ps1x = major == 1ul ? 1ul : 0ul;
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
    /* A write that may not count is none: all of it starts as zero. */
    if (gen->flow != 0ul || gen->predicates != 0ul) {
        for (n = 0ul; n < V9X_GA102_PS20_TEMPS; ++n) {
            gen->temp_zero[n] = 0xful;
        }
        gen->oc_written = 0ul;
    }
    if (gen->loop_registers != 0ul) {
        gen->loop_registers = gen->next;
        gen->next += V9X_GA102_PS20_LOOPS * 2ul;
    }
}

/* What a program finds before its first instruction. */
static void v9x_ga102_ps20_start(V9X_GA102_PS20_GEN *gen, v9x_u32 *header)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 n;

    v9x_ga102_ps20_inputs(gen, header);
    v9x_ga102_ps20_misc(gen, header);
    for (n = 0ul; n < V9X_GA102_PS20_TEMPS; ++n) {
        v9x_ga102_ps20_zero(gen, gen->temp[n], gen->temp_zero[n]);
    }
    for (n = 0ul; n < V9X_GA102_PS20_TREGS; ++n) {
        v9x_ga102_ps20_zero(gen, gen->treg[n], gen->treg_zero[n]);
    }
    if (gen->ps1x == 0ul) {
        v9x_ga102_ps20_zero(gen, V9X_GA102_PS20_R_OC,
                            0xful & ~gen->oc_written);
    }
    if (gen->kills != 0ul) {
        v9x_ga102_sh_mov(sh, R(V9X_GA102_PS20_R_KILL), RZ);
    }
    if (gen->depth != 0ul && gen->sm3 != 0ul) {
        v9x_ga102_sh_mov(sh, R(V9X_GA102_PS20_R_DEPTH), RZ);
    }
    /* p0 is false: nothing is less than itself. */
    for (n = 0ul; n < 4ul && gen->predicates != 0ul; ++n) {
        v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED_P0 + n,
                           V9X_GA102_SH_CC_LT, RZ, RZ);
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
        program->major > 3ul || (program->major != 1ul &&
                                 program->minor != 0ul) ||
        (program->major == 1ul && (program->minor == 0ul ||
                                   program->minor > 4ul))) {
        return V9X_STATUS_UNSUPPORTED;
    }
#ifdef V9X_GA102_AS_GF108
    /* Branches, and 32 temporaries for 63 registers: not taken on. */
    if (program->major == 3ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
#endif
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

    v9x_ga102_ps20_start(&gen, words);
    if (gen.sm3 != 0ul) {
        v9x_ga102_ps20_walk(&gen, 0ul, 0ul);
    }
    for (n = 0ul; n < program->count && gen.unsupported == 0ul &&
                  gen.sm3 == 0ul; ++n) {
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

/* ---- Vertex shaders (ga102_vs.h). ---- */

/* The outputs: the varyings, in V9X_GA102_PS20_IN_*'s order, then the
 * position and oPts. */
#define V9X_GA102_VS_OUT_POS         V9X_GA102_PS20_INPUTS
#define V9X_GA102_VS_OUT_SIZE        (V9X_GA102_PS20_INPUTS + 1ul)
/* The registers of RASTOUT (d3d9types.h, D3DSRO_*). */
#define V9X_GA102_VS_RAST_POS        0ul
#define V9X_GA102_VS_RAST_FOG        1ul
#define V9X_GA102_VS_RAST_SIZE       2ul

/* A constant register's bytes, a float: what a0 counts in here. */
#define V9X_GA102_VS_SIXTEEN         0x41800000ul
/* lit's most power, 127.9961, and the least w that table fog divides by. */
#define V9X_GA102_VS_LIT_LIMIT       0x42fffefaul
#define V9X_GA102_VS_LEAST_W         0x358637bdul
#define V9X_GA102_VS_TWO             0x40000000ul

/* Which output a destination names, or NONE. */
static v9x_u32 v9x_ga102_vs_output(const V9X_SM_REG *dst)
{
    v9x_u32 n = dst->index;

    switch (dst->file) {
    case V9X_SM_FILE_RASTOUT:
        return n == V9X_GA102_VS_RAST_POS ? V9X_GA102_VS_OUT_POS :
               n == V9X_GA102_VS_RAST_FOG ? V9X_GA102_PS20_IN_FOG :
               n == V9X_GA102_VS_RAST_SIZE ? V9X_GA102_VS_OUT_SIZE :
                                             V9X_GA102_PS20_NONE;
    case V9X_SM_FILE_ATTROUT:
        return n < V9X_GA102_PS20_COLOURS ? V9X_GA102_PS20_IN_COLOUR + n :
                                            V9X_GA102_PS20_NONE;
    case V9X_SM_FILE_OUTPUT:
        return n < V9X_GA102_PS20_TEXCOORDS ? V9X_GA102_PS20_IN_TEXTURE + n :
                                              V9X_GA102_PS20_NONE;
    default:
        return V9X_GA102_PS20_NONE;
    }
}

/* Whether a vertex program may have the instruction here: its flow control
 * is unrolled before it comes. */
static int v9x_ga102_vs_takes(const V9X_SM_INST *inst)
{
    if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u) {
        return 0;
    }
    switch (inst->op) {
    case V9X_SM_OP_NOP:
    case V9X_SM_OP_MOV:
    case V9X_SM_OP_ADD:
    case V9X_SM_OP_SUB:
    case V9X_SM_OP_MAD:
    case V9X_SM_OP_MUL:
    case V9X_SM_OP_RCP:
    case V9X_SM_OP_RSQ:
    case V9X_SM_OP_DP3:
    case V9X_SM_OP_DP4:
    case V9X_SM_OP_MIN:
    case V9X_SM_OP_MAX:
    case V9X_SM_OP_SLT:
    case V9X_SM_OP_SGE:
    case V9X_SM_OP_EXP:
    case V9X_SM_OP_LOG:
    case V9X_SM_OP_LIT:
    case V9X_SM_OP_DST:
    case V9X_SM_OP_LRP:
    case V9X_SM_OP_FRC:
    case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M4X3:
    case V9X_SM_OP_M3X4:
    case V9X_SM_OP_M3X3:
    case V9X_SM_OP_M3X2:
    case V9X_SM_OP_DCL:
    case V9X_SM_OP_POW:
    case V9X_SM_OP_CRS:
    case V9X_SM_OP_SGN:
    case V9X_SM_OP_ABS:
    case V9X_SM_OP_NRM:
    case V9X_SM_OP_SINCOS:
    case V9X_SM_OP_MOVA:
    case V9X_SM_OP_DEFB:
    case V9X_SM_OP_DEFI:
    case V9X_SM_OP_EXPP:
    case V9X_SM_OP_LOGP:
    case V9X_SM_OP_DEF:
        return inst->op == V9X_SM_OP_MOVA ?
                   inst->dst.file == V9X_SM_FILE_ADDR :
                   inst->dst.file != V9X_SM_FILE_ADDR ||
                       inst->op == V9X_SM_OP_MOV;
    default:
        return 0;
    }
}

/* A constant's register a0 moves: its row into the four registers kept for
 * source slot, unless it is what they hold. */
static v9x_u32 v9x_ga102_vs_relative(V9X_GA102_PS20_GEN *gen,
                                     const V9X_SM_REG *src, v9x_u32 index,
                                     v9x_u32 slot)
{
    v9x_u32 base = V9X_GA102_VS_R_ROW + slot * 4ul;
    v9x_u32 component = (v9x_u32)src->rel_component & 3ul;
    v9x_u32 row = (index << 2) | component;

    if (gen->row[slot] != row) {
        v9x_ga102_sh_constants(&gen->sh, R(base), R(gen->a0 + component),
                               0ul, index * 16ul);
        v9x_ga102_sh_constants(&gen->sh, R(base + 2ul),
                               R(gen->a0 + component), 0ul,
                               index * 16ul + 8ul);
        gen->row[slot] = row;
    }
    return base;
}

static void v9x_ga102_vs_forget_rows(V9X_GA102_PS20_GEN *gen)
{
    v9x_u32 slot;

    for (slot = 0ul; slot < V9X_GA102_VS_ROWS; ++slot) {
        gen->row[slot] = V9X_GA102_PS20_NONE;
    }
}

/* mov a0 and mova: floor(x), or for mova the nearest, floor(x + 1/2), in
 * bytes of the table. */
static void v9x_ga102_vs_address(V9X_GA102_PS20_GEN *gen,
                                 const V9X_SM_INST *inst)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 to;
    v9x_u32 x;
    v9x_u32 c;

    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) == 0u) {
            continue;
        }
        /* The sources first: a component may be one a row is found by. */
        to = R(V9X_GA102_PS20_R_RESULT + c);
        x = v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, c, 0ul);
        if (inst->op == V9X_SM_OP_MOVA) {
            x = v9x_ga102_ps20_reg(gen, x, 0ul);
            v9x_ga102_ps20_add_bits(gen, work, x, V9X_GA102_PS20_HALF);
            x = work;
        }
        v9x_ga102_sh_floor(sh, work, x);
        v9x_ga102_sh_imm(sh, V9X_GA102_VS_SIXTEEN);
        v9x_ga102_sh_fmul(sh, work, work, IMM);
        v9x_ga102_sh_whole(sh, to, work);
    }
    for (c = 0ul; c < 4ul; ++c) {
        if ((inst->dst.mask & (1u << c)) != 0u) {
            v9x_ga102_sh_mov(sh, R(gen->a0 + c),
                             R(V9X_GA102_PS20_R_RESULT + c));
        }
    }
    v9x_ga102_vs_forget_rows(gen);
}

/* out = 1 or 0 as a compares with b. */
static void v9x_ga102_vs_compare(V9X_GA102_PS20_GEN *gen, v9x_u32 out,
                                 v9x_u32 cc, v9x_u32 a, v9x_u32 b)
{
    struct v9x_ga102_sh *sh = &gen->sh;

    a = v9x_ga102_ps20_reg(gen, a, 0ul);
    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, cc, a, b);
    v9x_ga102_sh_imm(sh, V9X_GA102_PS20_ONE);
    v9x_ga102_sh_sel(sh, out, RZ, IMM,
                     V9X_GA102_PS20_PRED | V9X_GA102_SH_PNOT);
}

/* sgn's channel. */
static void v9x_ga102_vs_sign(V9X_GA102_PS20_GEN *gen, v9x_u32 out,
                              v9x_u32 a)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);

    a = v9x_ga102_ps20_reg(gen, a, 0ul);
    v9x_ga102_vs_compare(gen, work, V9X_GA102_SH_CC_GT, a, RZ);
    v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, V9X_GA102_SH_CC_LT, a, RZ);
    v9x_ga102_sh_imm(sh, V9X_GA102_PS20_MINUS_ONE);
    v9x_ga102_sh_sel(sh, out, work, IMM,
                     V9X_GA102_PS20_PRED | V9X_GA102_SH_PNOT);
}

/* lit's z: y to the power w, where x and y are both above zero. */
static void v9x_ga102_vs_lit(V9X_GA102_PS20_GEN *gen,
                             const V9X_SM_INST *inst, v9x_u32 out)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 log = R(V9X_GA102_PS20_R_WORK2);
    v9x_u32 a;
    v9x_u32 c;

    a = v9x_ga102_ps20_reg(
        gen, v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, 3ul, 0ul), 0ul);
    v9x_ga102_sh_imm(sh, V9X_GA102_VS_LIT_LIMIT);
    v9x_ga102_sh_fmin(sh, work, a, IMM);
    v9x_ga102_sh_imm(sh, V9X_GA102_VS_LIT_LIMIT | V9X_GA102_PS20_SIGN);
    v9x_ga102_sh_fmax(sh, work, work, IMM);
    /* Of |y|: a y below zero is dropped after. */
    a = v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, 1ul, 0ul);
    v9x_ga102_sh_mufu(sh, log, V9X_GA102_SH_MUFU_LG2,
                      ABS(v9x_ga102_ps20_plain(a)));
    v9x_ga102_sh_fmul_dnz(sh, work, work, log);
    v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_EX2, work);
    for (c = 0ul; c < 2ul; ++c) {
        a = v9x_ga102_ps20_reg(
            gen, v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, c, 0ul),
            0ul);
        v9x_ga102_sh_fsetp(sh, V9X_GA102_PS20_PRED, V9X_GA102_SH_CC_GT, a,
                           RZ);
        v9x_ga102_sh_sel(sh, work, work, RZ, V9X_GA102_PS20_PRED);
    }
    v9x_ga102_sh_mov(sh, out, work);
}

/* Channel c of lit, dst and expp, each channel its own rule. */
static void v9x_ga102_vs_whole(V9X_GA102_PS20_GEN *gen,
                               const V9X_SM_INST *inst, v9x_u32 c,
                               v9x_u32 out)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 a;

    if (inst->op == V9X_SM_OP_LIT) {
        if (c == 1ul) {
            a = v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, 0ul, 0ul);
            v9x_ga102_ps20_least(gen, out, a, RZ, 1);
            return;
        }
        if (c == 2ul) {
            v9x_ga102_vs_lit(gen, inst, out);
            return;
        }
    } else if (inst->op == V9X_SM_OP_DST) {
        if (c != 0ul) {
            a = v9x_ga102_ps20_source(gen, &inst->src[c == 3ul ? 1 : 0], 0ul,
                                      c, 0ul);
            if (c == 1ul) {
                v9x_ga102_ps20_mul(gen, out, a, v9x_ga102_ps20_source(
                                                    gen, &inst->src[1], 0ul,
                                                    1ul, 1ul));
            } else {
                v9x_ga102_ps20_add(gen, out, a, RZ);
            }
            return;
        }
    } else if (c != 3ul) {              /* expp */
        a = v9x_ga102_ps20_reg(
            gen, v9x_ga102_ps20_source(gen, &inst->src[0], 0ul, 0ul, 0ul),
            0ul);
        if (c == 2ul) {
            v9x_ga102_sh_mufu(sh, out, V9X_GA102_SH_MUFU_EX2, a);
            return;
        }
        v9x_ga102_sh_floor(sh, work, a);
        if (c == 0ul) {
            v9x_ga102_sh_mufu(sh, out, V9X_GA102_SH_MUFU_EX2, work);
        } else {
            v9x_ga102_sh_fadd(sh, out, a, NEG(work));
        }
        return;
    }
    v9x_ga102_ps20_load(gen, out, V9X_GA102_PS20_ONE);
}

/* The inputs into their registers. */
static void v9x_ga102_vs_inputs(V9X_GA102_PS20_GEN *gen, v9x_u32 *header,
                                const struct v9x_ga102_vs_desc *desc,
                                struct v9x_ga102_vs_info *info)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 at;
    v9x_u32 c;
    v9x_u32 n;

    for (n = 0ul; n < V9X_GA102_VS_INPUTS; ++n) {
        at = gen->vs_in[n];
        if (at == V9X_GA102_PS20_NONE) {
            continue;
        }
        info->inputs |= 1ul << n;
        if ((desc->defaulted & (1ul << n)) != 0ul) {
            for (c = 0ul; c < 3ul; ++c) {
                v9x_ga102_sh_mov(sh, R(at + c), RZ);
            }
        } else {
            v9x_ga102_sph_vertex_in(header, V9X_GA102_ATTR_GENERIC(n), 4ul);
            v9x_ga102_sh_ald(sh, R(at), V9X_GA102_ATTR_GENERIC(n), 4ul);
        }
        if (((desc->defaulted | desc->ones) & (1ul << n)) != 0ul) {
            v9x_ga102_ps20_load(gen, R(at + 3ul), V9X_GA102_PS20_ONE);
        }
    }
}

/* What channel c of an output is that nothing writes. */
static v9x_u32 v9x_ga102_vs_unwritten(v9x_u32 output, v9x_u32 c)
{
    if (output == V9X_GA102_PS20_IN_COLOUR) {
        return V9X_GA102_PS20_ONE;
    }
    if (output == V9X_GA102_PS20_IN_FOG) {
        return c == 0ul ? V9X_GA102_PS20_ONE : 0ul;
    }
    return output >= V9X_GA102_PS20_IN_TEXTURE &&
                   output < V9X_GA102_PS20_IN_FOG && c == 3ul ?
               V9X_GA102_PS20_ONE : 0ul;
}

/* A word of the figures. */
static v9x_u32 v9x_ga102_vs_figure(const struct v9x_ga102_vs_info *info,
                                   v9x_u32 word)
{
    return C(info->figures * 4ul + word);
}

/*
 * A point's corner (vi_vs.h's rule, which GCN draws by). The size, oPts or
 * the state's, held to its least and most, is the square's side in pixels, so
 * half of it is size over the viewport's width in clip x, times w. With
 * sprites every coordinate set is the corner's.
 */
static void v9x_ga102_vs_corner(V9X_GA102_PS20_GEN *gen, v9x_u32 *header,
                                const struct v9x_ga102_vs_info *info,
                                v9x_u32 points)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 corner = V9X_GA102_PS20_R_RESULT;       /* x right, y bottom */
    v9x_u32 size = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 way = R(V9X_GA102_PS20_R_WORK2);
    v9x_u32 pos = gen->vs_out[V9X_GA102_VS_OUT_POS];
    v9x_u32 n;
    v9x_u32 c;

    v9x_ga102_sph_vertex_in(header, V9X_GA102_ATTR_GENERIC(info->corner),
                            2ul);
    v9x_ga102_sh_ald(sh, R(corner), V9X_GA102_ATTR_GENERIC(info->corner),
                     2ul);
    v9x_ga102_sh_mov(sh, size,
                     gen->vs_out[V9X_GA102_VS_OUT_SIZE] !=
                             V9X_GA102_PS20_NONE ?
                         R(gen->vs_out[V9X_GA102_VS_OUT_SIZE]) :
                         v9x_ga102_vs_figure(info, 4ul));
    v9x_ga102_sh_fmax(sh, size, size, v9x_ga102_vs_figure(info, 2ul));
    v9x_ga102_sh_fmin(sh, size, size, v9x_ga102_vs_figure(info, 3ul));
    for (c = 0ul; c < 2ul; ++c) {
        /* 2 right - 1 and 1 - 2 bottom: clip y is up. */
        v9x_ga102_sh_imm(sh, V9X_GA102_VS_TWO);
        v9x_ga102_sh_fmul(sh, way, R(corner + c), IMM);
        v9x_ga102_ps20_add_bits(gen, way, c == 0ul ? way : NEG(way),
                                c == 0ul ? V9X_GA102_PS20_MINUS_ONE :
                                           V9X_GA102_PS20_ONE);
        v9x_ga102_sh_fmul(sh, way, way, size);
        v9x_ga102_sh_fmul(sh, way, way, v9x_ga102_vs_figure(info, c));
        v9x_ga102_sh_fmad(sh, R(pos + c), way, R(pos + 3ul), R(pos + c));
    }
    for (n = 0ul; (points & V9X_GA102_VS_SPRITE) != 0ul &&
                  n < V9X_GA102_PS20_TEXCOORDS; ++n) {
        for (c = 0ul; c < 2ul; ++c) {
            v9x_ga102_sh_mov(sh, R(gen->vs_out[V9X_GA102_PS20_IN_TEXTURE +
                                               n] + c), R(corner + c));
        }
    }
}

/*
 * The distance to each user clip plane: the position in clip space times the
 * plane, as Direct3D has it under a vertex shader. The chip cuts where one is
 * below zero. Before a point's corner moves the position.
 */
static void v9x_ga102_vs_planes(V9X_GA102_PS20_GEN *gen, v9x_u32 *header,
                                const struct v9x_ga102_vs_info *info,
                                v9x_u32 planes)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 pos = gen->vs_out[V9X_GA102_VS_OUT_POS];
    v9x_u32 sum = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 word;
    v9x_u32 n;
    v9x_u32 c;

    for (n = 0ul; n < planes; ++n) {
        word = (info->planes + n) * 4ul;
        v9x_ga102_sh_fmul(sh, sum, R(pos), C(word));
        for (c = 1ul; c < 4ul; ++c) {
            v9x_ga102_sh_fmad(sh, sum, R(pos + c), C(word + c), sum);
        }
        v9x_ga102_sph_vertex_out(header, V9X_GA102_VS_ATTR_DISTANCE + n * 4ul,
                                 1ul);
        v9x_ga102_sh_ast(sh, V9X_GA102_VS_ATTR_DISTANCE + n * 4ul, sum, 1ul);
    }
}

/* Table fog's factor from the position, in place of oFog. */
static void v9x_ga102_vs_fog(V9X_GA102_PS20_GEN *gen,
                             const struct v9x_ga102_vs_info *info,
                             v9x_u32 fog)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 pos = gen->vs_out[V9X_GA102_VS_OUT_POS];
    v9x_u32 work = R(V9X_GA102_PS20_R_WORK);
    v9x_u32 d = R(pos + 3ul);

    if ((fog & V9X_GA102_VS_FOG_W) == 0ul) {
        v9x_ga102_sh_imm(sh, V9X_GA102_VS_LEAST_W);
        v9x_ga102_sh_fmax(sh, work, d, IMM);
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP, work);
        v9x_ga102_sh_fmul(sh, work, work, R(pos + 2ul));
        d = work;
    }
    v9x_ga102_sh_fmul(sh, work, d, v9x_ga102_vs_figure(info, 6ul));
    v9x_ga102_sh_fadd(sh, work, work, v9x_ga102_vs_figure(info, 5ul));
    if ((fog & V9X_GA102_VS_FOG_MODE) == V9X_GA102_VS_FOG_EXP2) {
        v9x_ga102_sh_fmul(sh, work, NEG(work), work);
    }
    if ((fog & V9X_GA102_VS_FOG_MODE) != V9X_GA102_VS_FOG_LINEAR) {
        v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_EX2, work);
    }
    v9x_ga102_sh_mov(sh, R(gen->vs_out[V9X_GA102_PS20_IN_FOG]), work);
}

/* The registers output n is in, one that nothing writes included: all ones,
 * all zeros, or a one last, each made once in the registers the relative rows
 * no longer need. */
static v9x_u32 v9x_ga102_vs_output_at(V9X_GA102_PS20_GEN *gen, v9x_u32 n,
                                      v9x_u32 *made)
{
    v9x_u32 at = gen->vs_out[n];
    v9x_u32 kind;
    v9x_u32 c;

    if (at != V9X_GA102_PS20_NONE) {
        return at;
    }
    kind = v9x_ga102_vs_unwritten(n, 0ul) != 0ul ? 0ul :
           v9x_ga102_vs_unwritten(n, 3ul) == 0ul ? 1ul : 2ul;
    at = V9X_GA102_VS_R_ROW + kind * 4ul;
    for (c = 0ul; c < 4ul && made[kind] == 0ul; ++c) {
        v9x_ga102_ps20_load(gen, R(at + c),
                            kind == 0ul || (kind == 2ul && c == 3ul) ?
                                V9X_GA102_PS20_ONE : 0ul);
    }
    made[kind] = 1ul;
    return at;
}

/* The outputs to the next stage. Those nothing writes are given all the same:
 * what a pixel program would read of one is not known here. */
static void v9x_ga102_vs_give(V9X_GA102_PS20_GEN *gen, v9x_u32 *header,
                              const struct v9x_ga102_vs_desc *desc)
{
    struct v9x_ga102_sh *sh = &gen->sh;
    v9x_u32 made[V9X_GA102_VS_ROWS];
    v9x_u32 count;
    v9x_u32 at;
    v9x_u32 n;
    v9x_u32 c;

    for (n = 0ul; n < V9X_GA102_VS_ROWS; ++n) {
        made[n] = 0ul;
    }
    v9x_ga102_sph_vertex_out(header, V9X_GA102_ATTR_POSITION, 4ul);
    v9x_ga102_sh_ast(sh, V9X_GA102_ATTR_POSITION,
                     R(gen->vs_out[V9X_GA102_VS_OUT_POS]), 4ul);
    /* The colours and the fog are held to 0 to 1 before they are
     * interpolated, as Direct3D's own vertex processing holds them. */
    for (n = 0ul; n < V9X_GA102_PS20_INPUTS; ++n) {
        at = gen->vs_out[n];
        count = n == V9X_GA102_PS20_IN_FOG ? 1ul : 4ul;
        for (c = 0ul; c < count && at != V9X_GA102_PS20_NONE &&
                      (n < V9X_GA102_PS20_IN_TEXTURE ||
                       n == V9X_GA102_PS20_IN_FOG); ++c) {
            v9x_ga102_ps20_clamp(gen, R(at + c));
        }
    }
    if ((desc->give & V9X_GA102_VS_GIVE_FOG_ALPHA) != 0ul) {
        /* Both have registers of their own (v9x_ga102_vs_open). */
        v9x_ga102_sh_mov(sh, R(gen->vs_out[V9X_GA102_PS20_IN_COLOUR + 1ul] +
                               3ul), R(gen->vs_out[V9X_GA102_PS20_IN_FOG]));
    }
    for (n = 0ul; n < V9X_GA102_PS20_INPUTS; ++n) {
        if (n == V9X_GA102_PS20_IN_TEXTURE &&
            (desc->give & V9X_GA102_VS_GIVE_PAIRS) != 0ul) {
            v9x_ga102_sph_vertex_out(header, V9X_GA102_ATTR_GENERIC(n), 4ul);
            for (c = 0ul; c < 2ul; ++c) {
                at = v9x_ga102_vs_output_at(
                    gen, n + ((desc->from >> (4u * (unsigned)c)) & 7ul),
                    made);
                v9x_ga102_sh_ast(sh, V9X_GA102_ATTR_GENERIC(n) + 8ul * c,
                                 R(at), 2ul);
            }
            return;
        }
        at = n;
        if (n >= V9X_GA102_PS20_IN_TEXTURE && n < V9X_GA102_PS20_IN_FOG) {
            c = n - V9X_GA102_PS20_IN_TEXTURE;
            at = V9X_GA102_PS20_IN_TEXTURE +
                 ((desc->from >> (4u * (unsigned)c)) & 7ul);
        }
        at = v9x_ga102_vs_output_at(gen, at, made);
        count = n == V9X_GA102_PS20_IN_FOG ? 1ul : 4ul;
        v9x_ga102_sph_vertex_out(header, V9X_GA102_ATTR_GENERIC(n), count);
        v9x_ga102_sh_ast(sh, V9X_GA102_ATTR_GENERIC(n), R(at), count);
    }
}

/* The table's rows, the figures' place, and a point's attribute. */
static void v9x_ga102_vs_survey(V9X_GA102_PS20_GEN *gen,
                                const struct v9x_ga102_vs_desc *desc,
                                struct v9x_ga102_vs_info *info)
{
    v9x_u32 n;

    info->inputs = 0ul;
    info->corner = V9X_GA102_VS_NO_CORNER;
    info->rows = gen->a0 != V9X_GA102_PS20_NONE ? V9X_GA102_VS_CONSTANTS :
                                                  gen->reach;
    if (info->rows > V9X_GA102_VS_CONSTANTS) {
        info->rows = V9X_GA102_VS_CONSTANTS;
    }
    info->figures = info->rows;
    if (desc->points != 0ul || desc->fog != 0ul) {
        info->rows += V9X_GA102_VS_FIGURES;
    }
    info->planes = info->rows;
    info->rows += desc->planes;
    if (info->rows == 0ul) {
        info->rows = 1ul;
        info->figures = 1ul;
    }
    for (n = 0ul; n < V9X_GA102_VS_INPUTS && desc->points != 0ul; ++n) {
        if (gen->vs_in[n] == V9X_GA102_PS20_NONE) {
            info->corner = n;
            return;
        }
    }
    if (desc->points != 0ul) {
        gen->unsupported = 1ul;
    }
}

/* The outputs that something writes, or that the end adds to, given
 * registers and what they hold where the program writes nothing. */
static void v9x_ga102_vs_open(V9X_GA102_PS20_GEN *gen,
                              const struct v9x_ga102_vs_desc *desc)
{
    v9x_u32 n;
    v9x_u32 c;

    v9x_ga102_ps20_name(gen, gen->vs_out, V9X_GA102_VS_OUTPUTS,
                        V9X_GA102_VS_OUT_POS);
    if (desc->fog != 0ul ||
        (desc->give & V9X_GA102_VS_GIVE_FOG_ALPHA) != 0ul) {
        v9x_ga102_ps20_name(gen, gen->vs_out, V9X_GA102_VS_OUTPUTS,
                            V9X_GA102_PS20_IN_FOG);
    }
    if ((desc->give & V9X_GA102_VS_GIVE_FOG_ALPHA) != 0ul) {
        v9x_ga102_ps20_name(gen, gen->vs_out, V9X_GA102_VS_OUTPUTS,
                            V9X_GA102_PS20_IN_COLOUR + 1ul);
    }
    for (n = 0ul; (desc->points & V9X_GA102_VS_SPRITE) != 0ul &&
                  n < V9X_GA102_PS20_TEXCOORDS; ++n) {
        v9x_ga102_ps20_name(gen, gen->vs_out, V9X_GA102_VS_OUTPUTS,
                            V9X_GA102_PS20_IN_TEXTURE + n);
    }
    for (n = 0ul; n < V9X_GA102_VS_OUTPUTS; ++n) {
        for (c = 0ul; c < 4ul && gen->vs_out[n] != V9X_GA102_PS20_NONE;
             ++c) {
            if ((gen->vs_written[n] & (1ul << c)) == 0ul) {
                v9x_ga102_ps20_load(gen, R(gen->vs_out[n] + c),
                                    v9x_ga102_vs_unwritten(n, c));
            }
        }
    }
}

v9x_status v9x_ga102_vs_build(v9x_u32 *words, v9x_u32 max,
                              const V9X_SM_PROGRAM *program,
                              const struct v9x_ga102_vs_desc *desc,
                              struct v9x_ga102_vs_info *info,
                              struct v9x_ga102_program *out)
{
    static const struct v9x_ga102_ps20_desc plain = {
        0ul, 0ul, 0ul, 0ul, 0ul, 0ul
    };
    /* Static for v9x_ga102_ps20_build's reason. */
    static V9X_GA102_PS20_GEN gen;
    V9X_SM_INST one;
    v9x_u32 n;

    if (program->pixel != 0ul ||
        (program->major != 1ul && program->major != 2ul) ||
        desc->planes > V9X_GA102_VS_PLANES) {
        return V9X_STATUS_UNSUPPORTED;
    }
    for (n = 0ul; n < program->count; ++n) {
        if (!v9x_ga102_vs_takes(&program->inst[n])) {
            return V9X_STATUS_UNSUPPORTED;
        }
    }
    if (max < V9X_GA102_SPH_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    v9x_ga102_sph_init(words, V9X_GA102_SPH_VERTEX);
    v9x_ga102_sh_init(&gen.sh, words + V9X_GA102_SPH_WORDS,
                      max - V9X_GA102_SPH_WORDS);
    v9x_ga102_ps20_begin(&gen, program, &plain);
    v9x_ga102_vs_survey(&gen, desc, info);
    if (gen.unsupported != 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }

    v9x_ga102_vs_inputs(&gen, words, desc, info);
    for (n = 0ul; n < V9X_GA102_PS20_TEMPS; ++n) {
        v9x_ga102_ps20_zero(&gen, gen.temp[n], gen.temp_zero[n]);
    }
    v9x_ga102_ps20_zero(&gen, gen.a0, 0xful);
    v9x_ga102_vs_open(&gen, desc);

    for (n = 0ul; n < program->count && gen.unsupported == 0ul; ++n) {
        const V9X_SM_INST *inst = &program->inst[n];

        if (inst->dst.file == V9X_SM_FILE_ADDR &&
            (inst->op == V9X_SM_OP_MOV || inst->op == V9X_SM_OP_MOVA)) {
            v9x_ga102_vs_address(&gen, inst);
            continue;
        }
        /* oFog and oPts are one value, whatever the mask says. */
        if (inst->dst.file == V9X_SM_FILE_RASTOUT &&
            inst->dst.index != V9X_GA102_VS_RAST_POS) {
            one = *inst;
            one.dst.mask = 1u;
            inst = &one;
        }
        v9x_ga102_ps20_inst(&gen, inst);
    }

    v9x_ga102_vs_planes(&gen, words, info, desc->planes);
    if (desc->points != 0ul) {
        v9x_ga102_vs_corner(&gen, words, info, desc->points);
    }
    if (desc->fog != 0ul) {
        v9x_ga102_vs_fog(&gen, info, desc->fog);
    }
    v9x_ga102_vs_give(&gen, words, desc);
    v9x_ga102_sh_exit(&gen.sh);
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

void v9x_ga102_vs_constants(const V9X_SM_PROGRAM *program,
                            const struct v9x_ga102_vs_info *info,
                            const v9x_u32 (*c)[4], v9x_u32 c_count,
                            const v9x_u32 figures[V9X_GA102_VS_FIGURE_WORDS],
                            v9x_u32 *table)
{
    const V9X_SM_INST *inst;
    v9x_u32 n;
    v9x_u32 k;

    for (n = 0ul; n < info->figures; ++n) {
        for (k = 0ul; k < 4ul; ++k) {
            table[n * 4ul + k] = n < c_count ? c[n][k] : 0ul;
        }
    }
    for (n = 0ul; n < program->count; ++n) {
        inst = &program->inst[n];
        if (inst->op != V9X_SM_OP_DEF || inst->dst.index >= info->figures) {
            continue;
        }
        for (k = 0ul; k < 4ul; ++k) {
            table[(v9x_u32)inst->dst.index * 4ul + k] = inst->imm[k];
        }
    }
    for (k = info->figures * 4ul; k < info->rows * 4ul; ++k) {
        n = k - info->figures * 4ul;
        table[k] = n < V9X_GA102_VS_FIGURE_WORDS ? figures[n] : 0ul;
    }
}
