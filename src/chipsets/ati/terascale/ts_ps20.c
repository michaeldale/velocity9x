/*
 * Pixel shaders 1.1 to 3.0 as a list of TeraScale groups and
 * clauses. See
 * velocity9x\ts_ps20.h for what is taken, velocity9x\ts_ps11.h for the list
 * and what it keeps to.
 *
 * The rules are the reference interpreter's (d3d_shader9_ref.c). A group
 * reads its sources before it writes, so an instruction of one group writes
 * its destination directly; a longer one works in temporaries and only its
 * last group writes the destination, which may then be a source too.
 *
 * A group reads one constant. A second one takes a move to a temporary
 * first, as ts_ps11.c's does.
 *
 * MUL and MULADD here are the hardware's forms in which zero times anything
 * is zero. Direct3D 9 programs lean on that (nrm of a zero vector, rcp of 0
 * times 0); the interpreter, which is IEEE, differs only where it gives a
 * NaN.
 *
 * Registers, in the order they are taken: the inputs, then each r register,
 * oC0 and temporary when it is first needed.
 */
#include "velocity9x/ts_ps20.h"
#include "velocity9x/ts_vs.h"

/* 3.0's r0-r31, and 2.0's: a shader so marked may name what the caps
 * offer (d3d_shader9.c, v9x_sm_limit). r[]'s size too. */
#define V9X_TS20_TEMPS30    32u
#define V9X_TS20_INPUTS30   10u
#define V9X_TS20_SAMPLERS   16u
#define V9X_TS20_TEXCOORDS  8u
/* 1.4's r0 to r5; 1.1 to 1.3's r0, r1 and texture registers t0 to t3,
 * which are kept in r[] from T_REGS on. */
#define V9X_TS20_TEMPS14    6u
#define V9X_TS20_TEMPS11    2u
#define V9X_TS20_STAGES11   4u
#define V9X_TS20_T_REGS     4u
#define V9X_TS20_DEPTH_TEMP 5u     /* texdepth's r5 */
#define V9X_TS20_COLORS     2u
#define V9X_TS20_NONE       0xffffffffu
#define V9X_TS20_ALL        0xfu
#define V9X_TS20_RGB        0x7u
#define V9X_TS20_XYZW       0xe4u
/* Lookups in a texture clause (r600_asm.c, R700 on). */
#define V9X_TS20_CLAUSE_FETCHES 16u
/* dcl's sampler types; 0 is one not declared. */
#define V9X_TS20_SAMPLER_2D V9X_TS_PS20_DCL_2D
#define V9X_TS20_SAMPLER_CUBE V9X_TS_PS20_DCL_CUBE
#define V9X_TS20_SAMPLER_VOLUME V9X_TS_PS20_DCL_VOLUME
/* texld's control: texldp and texldb. */
#define V9X_TS20_PROJECT    1u
#define V9X_TS20_BIAS       2u
/* And two of 3.0's own: texldl and texldd. */
#define V9X_TS20_LEVEL      3u
#define V9X_TS20_GRADIENTS  4u
/* dcl's usages a vertex carries here (d3d9types.h). */
#define V9X_TS20_USAGE_TEXCOORD 5u
#define V9X_TS20_USAGE_COLOR    10u
/* How deep 3.0's flow goes: 24 branches and 4 loops are what the driver
 * claims, and each call may hold as many again. */
#define V9X_TS20_LOOPS      4u
#define V9X_TS20_CALLS      4u
#define V9X_TS20_FRAMES     64u
#define V9X_TS20_LINE       16u     /* constants */

/* 1 / (2 pi): SIN and COS take turns, not radians, from R700 on, and want
 * them within -1 and 1 (LLVM 17, R600ISelLowering.cpp LowerTrig). */
#define V9X_TS20_PER_TURN   0x3e22f983ul
#define V9X_TS20_1_5        0x3fc00000ul
#define V9X_TS20_1_0        0x3f800000ul
#define V9X_TS20_2_0        0x40000000ul

/* 0 to 9 as floats, for v9x_ts20_relative. */
static const v9x_u32 v9x_ts20_small[V9X_TS20_INPUTS30] = {
    0ul, 0x3f800000ul, 0x40000000ul, 0x40400000ul, 0x40800000ul,
    0x40a00000ul, 0x40c00000ul, 0x40e00000ul, 0x41000000ul, 0x41100000ul
};

/* Temporaries. */
#define V9X_TS20_TEMP_WORK   0u     /* scalars, and vectors on their way */
#define V9X_TS20_TEMP_SOURCE 1u     /* three: a second constant each, or a */
                                    /* 1.x source worked out               */
#define V9X_TS20_TEMP_ADDRESS 4u    /* a lookup's worked coordinates */
#define V9X_TS20_TEMP_KILL   5u     /* the least of texkill's x, y, z */
#define V9X_TS20_TEMP_RESULT 6u     /* a 1.x result before its range */
#define V9X_TS20_TEMP_DOTS   7u     /* the texm3x rows' products */
/* 3.0's. RESULT holds what a predicate then takes or leaves. */
#define V9X_TS20_TEMP_PRED   8u     /* p0, 1 or 0 a channel */
#define V9X_TS20_TEMP_POSITION 9u
#define V9X_TS20_TEMP_FACE   10u
#define V9X_TS20_TEMP_LOOP   11u    /* four: turns left, aL, its step */
/* A vertex shader's: a result worked out a channel at a time, and the rows
 * of a matrix read through a0. */
#define V9X_TS20_TEMP_WHOLE  15u
#define V9X_TS20_TEMP_ROWS   16u    /* four */
#define V9X_TS20_TEMP_COUNT  20u
/* 256, as a float and as a whole number: what a0 is kept above, so that a
 * negative one is still a place before the constants (ts_vs.h). */
#define V9X_TS20_A0_FLOAT    0x43800000ul
#define V9X_TS20_A0_WHOLE    0x00000100ul
#define V9X_TS20_FLOAT4      3u     /* D3DDECLTYPE_FLOAT4 */
#define V9X_TS20_LIT_LIMIT   0x42fffefaul   /* 127.9961 */
#define V9X_TS20_LEAST_W     0x358637bdul   /* 1e-6 */
/* The RASTOUT registers. */
#define V9X_TS20_RAST_POS    0u
#define V9X_TS20_RAST_FOG    1u
#define V9X_TS20_RAST_PTS    2u

typedef struct v9x_ts20_vec {
    struct v9x_ts_src c[4];
} V9X_TS20_VEC;

/* An if or a loop not yet ended: its JUMP or ELSE, or its LOOP_START. */
struct v9x_ts20_frame {
    v9x_u32 loop;
    v9x_u32 counts;             /* a loop with an aL */
    v9x_u32 reg;                /* a loop's LOOP register */
    v9x_u32 clause;
};

typedef struct v9x_ts20_gen {
    struct v9x_ts_program *out;
    const struct v9x_ts_ps20_desc *desc;
    v9x_u32 input_reg[V9X_TS_PS20_PARAMS];
    v9x_u32 r[V9X_TS20_TEMPS30];
    v9x_u32 oc;
    v9x_u32 temp[V9X_TS20_TEMP_COUNT];
    v9x_u32 constant;           /* the one this instruction reads in place */
    v9x_u32 od;
    v9x_u8 kind[V9X_TS20_SAMPLERS]; /* V9X_TS20_SAMPLER_*, 0 for none */
    v9x_u32 ps1x;               /* 1.1 to 1.4 */
    v9x_u32 legacy;             /* 1.1 to 1.3 */
    v9x_u32 pads;               /* texm3x rows so far, of pad_rows */
    v9x_u32 pad_rows;
    v9x_u32 sm3;
    v9x_u32 v_param[V9X_TS20_INPUTS30]; /* 3.0's v#: a PARAM, or NONE */
    struct v9x_ts20_frame frame[V9X_TS20_FRAMES];
    v9x_u32 frames;
    v9x_u32 loops;
    v9x_u32 branches;
    v9x_u32 vs;                 /* a vertex shader */
    v9x_u32 vs_in[V9X_TS_VS_INPUTS];
    v9x_u32 vs_out[V9X_TS_VS_OUTPUTS];
    v9x_u32 a0;
    v9x_u32 unsupported;
    v9x_u32 overflow;
} V9X_TS20_GEN;

/* ---- Registers and operands ----------------------------------------- */

static v9x_u32 v9x_ts20_take(v9x_u32 *reg, struct v9x_ts_program *out)
{
    if (*reg == V9X_TS20_NONE) {
        *reg = out->gprs++;
    }
    return *reg;
}

static v9x_u32 v9x_ts20_temp(V9X_TS20_GEN *gen, v9x_u32 which)
{
    return v9x_ts20_take(&gen->temp[which], gen->out);
}

/* An inline value (V9X_TS_SRC_ZERO, _ONE, _HALF) or the group's literal, in
 * all four slots. */
static void v9x_ts20_value(V9X_TS20_VEC *vec, v9x_u32 kind, v9x_u32 neg)
{
    v9x_u32 c;

    for (c = 0u; c < 4u; ++c) {
        vec->c[c].kind = (v9x_u8)kind;
        vec->c[c].reg = 0u;
        vec->c[c].chan = 0u;
        vec->c[c].neg = (v9x_u8)neg;
        vec->c[c].abs = 0u;
    }
}

/* A register or constant, swizzle two bits a slot, x's lowest. */
static void v9x_ts20_reg(V9X_TS20_VEC *vec, v9x_u32 kind, v9x_u32 reg,
                         v9x_u32 swizzle)
{
    v9x_u32 c;

    v9x_ts20_value(vec, kind, 0u);
    for (c = 0u; c < 4u; ++c) {
        vec->c[c].reg = (v9x_u16)reg;
        vec->c[c].chan = (v9x_u8)((swizzle >> (2u * c)) & 3u);
    }
}

static void v9x_ts20_negate(V9X_TS20_VEC *vec)
{
    v9x_u32 c;

    for (c = 0u; c < 4u; ++c) {
        vec->c[c].neg ^= 1u;
    }
}

/* The operand's magnitude: what negated it no longer matters. */
static void v9x_ts20_magnitude(V9X_TS20_VEC *vec)
{
    v9x_u32 c;

    for (c = 0u; c < 4u; ++c) {
        vec->c[c].neg = 0u;
        vec->c[c].abs = 1u;
    }
}

/* Slot n of out reads what slot (order >> 2n) & 3 of in does. */
static void v9x_ts20_reorder(V9X_TS20_VEC *out, const V9X_TS20_VEC *in,
                             v9x_u32 order)
{
    v9x_u32 c;

    for (c = 0u; c < 4u; ++c) {
        out->c[c] = in->c[(order >> (2u * c)) & 3u];
    }
}

/* ---- Groups ---------------------------------------------------------- */

static struct v9x_ts_clause *v9x_ts20_clause(V9X_TS20_GEN *gen, v9x_u32 type,
                                             v9x_u32 first)
{
    struct v9x_ts_clause *clause;

    if (gen->out->clause_count == V9X_TS_CLAUSES_MAX) {
        gen->overflow = 1ul;
        return 0;
    }
    clause = &gen->out->clause[gen->out->clause_count++];
    clause->type = (v9x_u8)type;
    clause->constants = 0u;
    clause->line = 0u;
    clause->first = (v9x_u16)first;
    clause->count = 0u;
    clause->length = 0u;
    clause->target = V9X_TS_NO_TARGET;
    clause->pops = 0u;
    return clause;
}

/*
 * One group: op on a, b and c (null where op reads fewer) in each channel of
 * mask, into dst. DOT4 fills all four slots and writes only mask's; a scalar
 * op's mask has one channel.
 */
static void v9x_ts20_group(V9X_TS20_GEN *gen, v9x_u32 op, v9x_u32 dst,
                           v9x_u32 mask, const V9X_TS20_VEC *a,
                           const V9X_TS20_VEC *b, const V9X_TS20_VEC *c,
                           v9x_u32 clamp, v9x_u32 literal)
{
    struct v9x_ts_program *out = gen->out;
    struct v9x_ts_clause *clause = 0;
    struct v9x_ts_slot *slot = 0;
    const V9X_TS20_VEC *vec[3];
    V9X_TS20_VEC zero;
    v9x_u32 first = out->slot_count;
    v9x_u32 fill = op == V9X_TS_OP_DOT4 ? V9X_TS20_ALL : mask;
    v9x_u32 lines = 0u;
    v9x_u32 line = 0u;
    v9x_u32 literals = 0u;
    v9x_u32 length;
    v9x_u32 chan;
    v9x_u32 s;

    if (first + 4ul > V9X_TS_SLOTS_MAX) {
        gen->overflow = 1ul;
        return;
    }
    v9x_ts20_value(&zero, V9X_TS_SRC_ZERO, 0u);
    vec[0] = a;
    vec[1] = b != 0 ? b : &zero;
    vec[2] = c != 0 ? c : &zero;
    for (chan = 0u; chan < 4u; ++chan) {
        if ((fill & (1u << chan)) == 0u) {
            continue;
        }
        slot = &out->slot[out->slot_count++];
        slot->op = (v9x_u8)op;
        slot->dst = (v9x_u8)dst;
        slot->chan = (v9x_u8)chan;
        slot->write = (v9x_u8)((mask & (1u << chan)) != 0u);
        slot->scale = V9X_TS_SCALE_NONE;
        slot->clamp = (v9x_u8)clamp;
        slot->last = 0u;
        slot->literal = literal;
        for (s = 0u; s < 3u; ++s) {
            slot->src[s] = vec[s]->c[chan];
            if (slot->src[s].kind == V9X_TS_SRC_LITERAL) {
                literals = 1u;
            } else if (slot->src[s].kind == V9X_TS_SRC_CONST) {
                /* The table's lines are locked in pairs, c0 to c31 one of
                 * them, and the last alone. The register is counted from
                 * the first line locked. */
                line = slot->src[s].reg / (2u * V9X_TS20_LINE) * 2u;
                /* Here, as its place in the table is lost below. */
                if (slot->src[s].reg < (gen->vs != 0ul ? V9X_TS_VS_CONSTS :
                                        gen->sm3 != 0ul ? V9X_TS_PS30_FOG
                                                        : V9X_TS_PS20_FOG) &&
                    slot->src[s].reg >= out->constant_rows) {
                    out->constant_rows = (v9x_u32)slot->src[s].reg + 1ul;
                }
                lines = (line + 2u) * V9X_TS20_LINE <=
                                (gen->vs != 0ul ? V9X_TS_VS_CONSTANTS :
                                 gen->sm3 != 0ul ? V9X_TS_PS30_CONSTANTS
                                                 : V9X_TS_PS20_CONSTANTS)
                            ? 2u : 1u;
                slot->src[s].reg = (v9x_u16)(slot->src[s].reg -
                                             line * V9X_TS20_LINE);
            }
        }
    }
    if (slot == 0) {
        return;
    }
    slot->last = 1u;
    length = out->slot_count - first + literals;

    /* The last clause, if it is an ALU one with room, and what it has
     * locked, if anything, is what this group reads. */
    if (out->clause_count != 0ul) {
        clause = &out->clause[out->clause_count - 1ul];
        if (clause->type != V9X_TS_CLAUSE_ALU ||
            clause->length + length > V9X_TS_CLAUSE_SLOTS ||
            (lines != 0u && clause->constants != 0u &&
             clause->line != line)) {
            clause = 0;
        }
    }
    if (clause == 0) {
        clause = v9x_ts20_clause(gen, V9X_TS_CLAUSE_ALU, first);
        if (clause == 0) {
            return;
        }
    }
    if (lines != 0u) {
        clause->constants = (v9x_u8)lines;
        clause->line = (v9x_u8)line;
    }
    clause->count = (v9x_u16)(clause->count + out->slot_count - first);
    clause->length = (v9x_u16)(clause->length + length);
}

/* The plain case: no clamp or literal. */
static void v9x_ts20_op(V9X_TS20_GEN *gen, v9x_u32 op, v9x_u32 dst,
                        v9x_u32 mask, const V9X_TS20_VEC *a,
                        const V9X_TS20_VEC *b, const V9X_TS20_VEC *c)
{
    v9x_ts20_group(gen, op, dst, mask, a, b, c, 0u, 0ul);
}

/* ---- Instructions ---------------------------------------------------- */

/* Where in r[] a register is, offset on, or NONE for one not kept there. */
static v9x_u32 v9x_ts20_index(const V9X_TS20_GEN *gen, const V9X_SM_REG *reg,
                              v9x_u32 offset)
{
    v9x_u32 index = (v9x_u32)reg->index + offset;
    v9x_u32 temps = gen->legacy != 0ul ? V9X_TS20_TEMPS11 :
                    gen->ps1x != 0ul ? V9X_TS20_TEMPS14 : V9X_TS20_TEMPS30;

    if (reg->file == V9X_SM_FILE_TEMP && index < temps) {
        return index;
    }
    if (reg->file == V9X_SM_FILE_TEXTURE && gen->legacy != 0ul &&
        index < V9X_TS20_STAGES11) {
        return V9X_TS20_T_REGS + index;
    }
    return V9X_TS20_NONE;
}

/* The register a source is in, offset on (a matrix's rows), or NONE where
 * this step has none for it. A constant's is its place in the table. */
static v9x_u32 v9x_ts20_source_reg(V9X_TS20_GEN *gen, const V9X_SM_REG *src,
                                   v9x_u32 offset)
{
    v9x_u32 index = (v9x_u32)src->index + offset;
    v9x_u32 at = v9x_ts20_index(gen, src, offset);

    if (src->rel != 0u) {
        return V9X_TS20_NONE;
    }
    if (at != V9X_TS20_NONE) {
        return v9x_ts20_take(&gen->r[at], gen->out);
    }
    if (gen->vs != 0ul) {
        if (src->file == V9X_SM_FILE_INPUT && index < V9X_TS_VS_INPUTS) {
            return gen->vs_in[index];
        }
        return src->file == V9X_SM_FILE_CONST && index < V9X_TS_VS_CONSTS
                   ? index : V9X_TS20_NONE;
    }
    if (gen->sm3 != 0ul) {
        if (src->file == V9X_SM_FILE_INPUT) {
            return index < V9X_TS20_INPUTS30 &&
                           gen->v_param[index] != V9X_TS20_NONE
                       ? gen->input_reg[gen->v_param[index]]
                       : V9X_TS20_NONE;
        }
        if (src->file == V9X_SM_FILE_CONST) {
            return index < V9X_TS_PS30_CONSTS ? index : V9X_TS20_NONE;
        }
        if (src->file == V9X_SM_FILE_CONSTBOOL) {
            return index < V9X_TS_PS30_FLAGS ? V9X_TS_PS30_BOOLS + index
                                             : V9X_TS20_NONE;
        }
        if (src->file == V9X_SM_FILE_PREDICATE) {
            return v9x_ts20_temp(gen, V9X_TS20_TEMP_PRED);
        }
        if (src->file == V9X_SM_FILE_MISCTYPE && index < 2u) {
            return v9x_ts20_temp(gen, index == 0u ? V9X_TS20_TEMP_POSITION
                                                  : V9X_TS20_TEMP_FACE);
        }
        return V9X_TS20_NONE;
    }
    if (src->file == V9X_SM_FILE_INPUT && index < V9X_TS20_COLORS) {
        return gen->input_reg[V9X_TS_PS20_PARAM_COLOR + index];
    }
    if (src->file == V9X_SM_FILE_TEXTURE && gen->legacy == 0ul &&
        index < V9X_TS20_TEXCOORDS) {
        return gen->input_reg[V9X_TS_PS20_PARAM_TEXTURE + index];
    }
    if (src->file == V9X_SM_FILE_CONST &&
        index < (gen->ps1x != 0ul ? V9X_TS_PS20_CONSTS1X
                                  : V9X_TS_PS20_CONSTS)) {
        return V9X_TS_PS20_CONST + index;
    }
    return V9X_TS20_NONE;
}

/* A 1.x source's modifier worked out, in SOURCE + n (the ps_1_x source
 * register modifiers page). NONE and NEG need no work. */
static void v9x_ts20_modify(V9X_TS20_GEN *gen, v9x_u32 mod, v9x_u32 n,
                            V9X_TS20_VEC *vec)
{
    V9X_TS20_VEC less = *vec;
    V9X_TS20_VEC k;
    V9X_TS20_VEC two;
    v9x_u32 temp = v9x_ts20_temp(gen, V9X_TS20_TEMP_SOURCE + n);

    v9x_ts20_negate(&less);
    v9x_ts20_value(&two, V9X_TS_SRC_LITERAL, 0u);
    switch (mod) {
    case V9X_SM_SRC_BIAS:           /* x - 1/2 */
        v9x_ts20_value(&k, V9X_TS_SRC_HALF, 1u);
        v9x_ts20_op(gen, V9X_TS_OP_ADD, temp, V9X_TS20_ALL, vec, &k, 0);
        break;
    case V9X_SM_SRC_BIASNEG:
        v9x_ts20_value(&k, V9X_TS_SRC_HALF, 0u);
        v9x_ts20_op(gen, V9X_TS_OP_ADD, temp, V9X_TS20_ALL, &less, &k, 0);
        break;
    case V9X_SM_SRC_SIGN:           /* 2 x - 1 */
        v9x_ts20_value(&k, V9X_TS_SRC_ONE, 1u);
        v9x_ts20_group(gen, V9X_TS_OP_MULADD, temp, V9X_TS20_ALL, vec, &two,
                       &k, 0u, V9X_TS20_2_0);
        break;
    case V9X_SM_SRC_SIGNNEG:
        v9x_ts20_value(&k, V9X_TS_SRC_ONE, 0u);
        v9x_ts20_group(gen, V9X_TS_OP_MULADD, temp, V9X_TS20_ALL, &less,
                       &two, &k, 0u, V9X_TS20_2_0);
        break;
    case V9X_SM_SRC_COMP:           /* 1 - x */
        v9x_ts20_value(&k, V9X_TS_SRC_ONE, 0u);
        v9x_ts20_op(gen, V9X_TS_OP_ADD, temp, V9X_TS20_ALL, &less, &k, 0);
        break;
    case V9X_SM_SRC_ABS:            /* 3.0's: not all instructions can */
    case V9X_SM_SRC_ABSNEG:
        v9x_ts20_magnitude(vec);
        if (mod == V9X_SM_SRC_ABSNEG) {
            v9x_ts20_negate(vec);
        }
        v9x_ts20_op(gen, V9X_TS_OP_MOV, temp, V9X_TS20_ALL, vec, 0, 0);
        break;
    case V9X_SM_SRC_X2:
        v9x_ts20_op(gen, V9X_TS_OP_ADD, temp, V9X_TS20_ALL, vec, vec, 0);
        break;
    case V9X_SM_SRC_X2NEG:
        v9x_ts20_op(gen, V9X_TS_OP_ADD, temp, V9X_TS20_ALL, &less, &less, 0);
        break;
    default:
        gen->unsupported = 1ul;
        break;
    }
    v9x_ts20_reg(vec, V9X_TS_SRC_GPR, temp, V9X_TS20_XYZW);
}

/*
 * v#[aL], in SOURCE + n: of the inputs there are, the one whose number is
 * aL's more than the register's. The hardware can index its registers, but
 * the inputs are not in v#'s order there, and this is rare.
 */
static void v9x_ts20_relative(V9X_TS20_GEN *gen, const V9X_SM_REG *src,
                              v9x_u32 n, V9X_TS20_VEC *vec)
{
    V9X_TS20_VEC al;
    V9X_TS20_VEC off;
    V9X_TS20_VEC v;
    V9X_TS20_VEC x;
    V9X_TS20_VEC zero;
    v9x_u32 temp = v9x_ts20_temp(gen, V9X_TS20_TEMP_SOURCE + n);
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
    v9x_u32 loop = gen->frames;
    v9x_u32 less;
    v9x_u32 k;

    while (loop != 0ul && (gen->frame[loop - 1ul].loop == 0u ||
                           gen->frame[loop - 1ul].counts == 0u)) {
        --loop;
    }
    v9x_ts20_value(&zero, V9X_TS_SRC_ZERO, 0u);
    v9x_ts20_reg(vec, V9X_TS_SRC_GPR, temp, src->swizzle);
    if (loop == 0ul || src->file != V9X_SM_FILE_INPUT ||
        src->rel_file != V9X_SM_FILE_LOOP) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_ts20_reg(&al, V9X_TS_SRC_GPR, gen->frame[loop - 1ul].reg, 0x55u);
    v9x_ts20_value(&off, V9X_TS_SRC_LITERAL, 0u);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, 0u);
    v9x_ts20_op(gen, V9X_TS_OP_MOV, temp, V9X_TS20_ALL, &zero, 0, 0);
    for (k = 0u; k < V9X_TS20_INPUTS30; ++k) {
        if (gen->v_param[k] == V9X_TS20_NONE) {
            continue;
        }
        /* aL + number - k, zero for the one named. */
        less = k > src->index;
        for (loop = 0ul; loop < 4ul; ++loop) {
            off.c[loop].neg = (v9x_u8)less;
        }
        v9x_ts20_group(gen, V9X_TS_OP_ADD, work, 0x1u, &al, &off, 0, 0u,
                       v9x_ts20_small[less != 0u ? k - src->index
                                                 : src->index - k]);
        v9x_ts20_reg(&v, V9X_TS_SRC_GPR, gen->input_reg[gen->v_param[k]],
                     V9X_TS20_XYZW);
        v9x_ts20_reg(&zero, V9X_TS_SRC_GPR, temp, V9X_TS20_XYZW);
        v9x_ts20_op(gen, V9X_TS_OP_CNDE, temp, V9X_TS20_ALL, &x, &v, &zero);
    }
}

/* c[a0 + number] of a vertex shader, row registers on, into dst: a fetch
 * from the constants as if they were a stream, a0 being the vertex. The
 * fetches of rows follow one another in a clause. */
static void v9x_ts20_indexed(V9X_TS20_GEN *gen, const V9X_SM_REG *src,
                             v9x_u32 row, v9x_u32 dst)
{
    struct v9x_ts_program *out = gen->out;
    struct v9x_ts_clause *clause = 0;
    struct v9x_ts_fetch *fetch;
    v9x_u32 number = (v9x_u32)src->index + row;
    v9x_u32 c;

    if (src->file != V9X_SM_FILE_CONST ||
        src->rel_file != V9X_SM_FILE_ADDR || gen->a0 == V9X_TS20_NONE ||
        number >= V9X_TS_VS_CONSTS) {
        gen->unsupported = 1ul;
        return;
    }
    if (out->fetch_count == V9X_TS_FETCHES_MAX) {
        gen->overflow = 1ul;
        return;
    }
    if (out->clause_count != 0ul) {
        clause = &out->clause[out->clause_count - 1ul];
        if (clause->type != V9X_TS_CLAUSE_VERTEX ||
            clause->count == V9X_TS20_CLAUSE_FETCHES) {
            clause = 0;
        }
    }
    if (clause == 0) {
        clause = v9x_ts20_clause(gen, V9X_TS_CLAUSE_VERTEX,
                                 out->fetch_count);
        if (clause == 0) {
            return;
        }
    }
    fetch = &out->fetch[out->fetch_count++];
    fetch->op = V9X_TS_FETCH_VERTEX;
    fetch->unit = V9X_TS_VS_CONST_BUFFER;
    fetch->src = (v9x_u8)gen->a0;
    fetch->dst = (v9x_u8)dst;
    fetch->type = V9X_TS20_FLOAT4;
    fetch->offset = (v9x_u16)(number * 16ul);
    fetch->normalised = 0u;
    for (c = 0ul; c < 4ul; ++c) {
        fetch->sel[c] = 0u;
    }
    fetch->sel[0] = (v9x_u8)(src->rel_component & 3u);
    ++clause->count;
}

/* Source n of an instruction as an operand, row registers on. The first
 * constant an instruction reads is read in place, and any other through
 * SOURCE + n. */
static void v9x_ts20_source_at(V9X_TS20_GEN *gen, const V9X_SM_REG *src,
                               v9x_u32 n, v9x_u32 row, V9X_TS20_VEC *vec)
{
    v9x_u32 constant = (src->file == V9X_SM_FILE_CONST &&
                        (gen->vs == 0ul || src->rel == 0u)) ||
                       (gen->sm3 != 0ul &&
                        src->file == V9X_SM_FILE_CONSTBOOL);
    v9x_u32 reg = V9X_TS20_NONE;
    v9x_u32 temp;

    if (gen->sm3 != 0ul && src->rel != 0u) {
        v9x_ts20_relative(gen, src, n, vec);
    } else if (gen->vs != 0ul && src->rel != 0u) {
        temp = v9x_ts20_temp(gen, V9X_TS20_TEMP_SOURCE + n);
        v9x_ts20_indexed(gen, src, row, temp);
        v9x_ts20_reg(vec, V9X_TS_SRC_GPR, temp, src->swizzle);
    } else {
        reg = v9x_ts20_source_reg(gen, src, row);
        if (reg == V9X_TS20_NONE) {
            gen->unsupported = 1ul;
            v9x_ts20_value(vec, V9X_TS_SRC_ZERO, 0u);
            return;
        }
        v9x_ts20_reg(vec, constant != 0u ? V9X_TS_SRC_CONST : V9X_TS_SRC_GPR,
                     reg, src->swizzle);
    }
    if (src->mod == V9X_SM_SRC_NEG) {
        v9x_ts20_negate(vec);
    } else if (src->mod != V9X_SM_SRC_NONE) {
        if ((src->mod == V9X_SM_SRC_ABS || src->mod == V9X_SM_SRC_ABSNEG)
                ? (gen->sm3 | gen->vs) == 0ul : gen->ps1x == 0ul) {
            gen->unsupported = 1ul;
            return;
        }
        v9x_ts20_modify(gen, src->mod, n, vec);
        return;
    }
    if (constant == 0u) {
        return;
    }
    if (gen->constant == V9X_TS20_NONE) {
        gen->constant = reg;
    }
    if (gen->constant != reg) {
        temp = v9x_ts20_temp(gen, V9X_TS20_TEMP_SOURCE + n);
        v9x_ts20_op(gen, V9X_TS_OP_MOV, temp, V9X_TS20_ALL, vec, 0, 0);
        v9x_ts20_reg(vec, V9X_TS_SRC_GPR, temp, V9X_TS20_XYZW);
    }
}

/* The register an instruction writes, or NONE. */
static v9x_u32 v9x_ts20_destination(V9X_TS20_GEN *gen, const V9X_SM_REG *dst)
{
    v9x_u32 at = v9x_ts20_index(gen, dst, 0u);

    if (dst->rel != 0u || (dst->shift != 0u && gen->ps1x == 0ul)) {
        return V9X_TS20_NONE;
    }
    if (at != V9X_TS20_NONE) {
        return v9x_ts20_take(&gen->r[at], gen->out);
    }
    if (gen->vs != 0ul) {
        v9x_u32 which = dst->file == V9X_SM_FILE_RASTOUT
                            ? (dst->index == V9X_TS20_RAST_POS
                                   ? V9X_TS_VS_OUT_POS :
                               dst->index == V9X_TS20_RAST_FOG
                                   ? V9X_TS_VS_OUT_FOG :
                               dst->index == V9X_TS20_RAST_PTS
                                   ? V9X_TS_VS_OUT_SIZE : V9X_TS20_NONE) :
                        dst->file == V9X_SM_FILE_ATTROUT && dst->index < 2u
                            ? V9X_TS_VS_OUT_COLOR + dst->index :
                        dst->file == V9X_SM_FILE_OUTPUT &&
                                dst->index < V9X_TS20_TEXCOORDS
                            ? V9X_TS_VS_OUT_TEXTURE + dst->index
                            : V9X_TS20_NONE;

        return which != V9X_TS20_NONE
                   ? v9x_ts20_take(&gen->vs_out[which], gen->out)
                   : V9X_TS20_NONE;
    }
    if (dst->file == V9X_SM_FILE_COLOROUT && dst->index == 0u) {
        return v9x_ts20_take(&gen->oc, gen->out);
    }
    if (dst->file == V9X_SM_FILE_PREDICATE && gen->sm3 != 0ul) {
        return v9x_ts20_temp(gen, V9X_TS20_TEMP_PRED);
    }
    if (dst->file == V9X_SM_FILE_DEPTHOUT && dst->index == 0u) {
        return v9x_ts20_take(&gen->od, gen->out);
    }
    return V9X_TS20_NONE;
}

/* A scalar op on a's first slot, into every channel of mask. The unit
 * writes one channel, so more take a move. */
static void v9x_ts20_scalar(V9X_TS20_GEN *gen, v9x_u32 op, v9x_u32 dst,
                            v9x_u32 mask, const V9X_TS20_VEC *a,
                            v9x_u32 clamp)
{
    V9X_TS20_VEC x;
    v9x_u32 work;

    v9x_ts20_reorder(&x, a, 0u);
    if ((mask & (mask - 1u)) == 0u) {
        v9x_ts20_group(gen, op, dst, mask, &x, 0, 0, clamp, 0ul);
        return;
    }
    work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
    v9x_ts20_op(gen, op, work, 0x1u, &x, 0, 0);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, 0u);
    v9x_ts20_group(gen, V9X_TS_OP_MOV, dst, mask, &x, 0, 0, clamp, 0ul);
}

/* a and b with nothing in their slots from count on, for a dot product of
 * count channels. */
static void v9x_ts20_dot(V9X_TS20_GEN *gen, v9x_u32 dst, v9x_u32 mask,
                         const V9X_TS20_VEC *a, const V9X_TS20_VEC *b,
                         v9x_u32 count, v9x_u32 clamp)
{
    V9X_TS20_VEC p = *a;
    V9X_TS20_VEC q = *b;
    V9X_TS20_VEC zero;
    v9x_u32 c;

    v9x_ts20_value(&zero, V9X_TS_SRC_ZERO, 0u);
    for (c = count; c < 4u; ++c) {
        p.c[c] = zero.c[c];
        q.c[c] = zero.c[c];
    }
    v9x_ts20_group(gen, V9X_TS_OP_DOT4, dst, mask, &p, &q, 0, clamp, 0ul);
}

/* The rows of a matrix form and its columns, or 0 for another opcode. */
static v9x_u32 v9x_ts20_matrix(v9x_u32 op, v9x_u32 *columns)
{
    *columns = op == V9X_SM_OP_M4X4 || op == V9X_SM_OP_M4X3 ? 4u : 3u;
    switch (op) {
    case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M3X4:
        return 4u;
    case V9X_SM_OP_M4X3:
    case V9X_SM_OP_M3X3:
        return 3u;
    case V9X_SM_OP_M3X2:
        return 2u;
    default:
        return 0u;
    }
}

/* A row at a time into WORK, as the destination may be the vector or one of
 * the rows. */
static void v9x_ts20_transform(V9X_TS20_GEN *gen, const V9X_SM_INST *inst,
                               v9x_u32 dst, v9x_u32 clamp)
{
    V9X_TS20_VEC a;
    V9X_TS20_VEC b;
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
    v9x_u32 columns;
    v9x_u32 rows = v9x_ts20_matrix(inst->op, &columns);
    v9x_u32 indexed = gen->vs != 0ul && inst->src[1].rel != 0u;
    v9x_u32 row;

    v9x_ts20_source_at(gen, &inst->src[0], 0u, 0u, &a);
    /* A matrix read through a0: its rows in one clause, then the sums. */
    for (row = 0u; indexed != 0u && row < rows; ++row) {
        v9x_ts20_indexed(gen, &inst->src[1], row,
                         v9x_ts20_temp(gen, V9X_TS20_TEMP_ROWS + row));
    }
    for (row = 0u; row < rows; ++row) {
        if (indexed != 0u) {
            v9x_ts20_reg(&b, V9X_TS_SRC_GPR,
                         v9x_ts20_temp(gen, V9X_TS20_TEMP_ROWS + row),
                         inst->src[1].swizzle);
            if (inst->src[1].mod == V9X_SM_SRC_NEG) {
                v9x_ts20_negate(&b);
            } else if (inst->src[1].mod != V9X_SM_SRC_NONE) {
                gen->unsupported = 1ul;
            }
            v9x_ts20_dot(gen, work, 1u << row, &a, &b, columns, 0u);
            continue;
        }
        /* A group each, so each may read a constant in place, unless the
         * vector is one already. */
        if (inst->src[0].file != V9X_SM_FILE_CONST) {
            gen->constant = V9X_TS20_NONE;
        }
        v9x_ts20_source_at(gen, &inst->src[1], 1u, row, &b);
        v9x_ts20_dot(gen, work, 1u << row, &a, &b, columns, 0u);
    }
    v9x_ts20_reg(&a, V9X_TS_SRC_GPR, work, V9X_TS20_XYZW);
    v9x_ts20_group(gen, V9X_TS_OP_MOV, dst,
                   inst->dst.mask & ((1u << rows) - 1u), &a, 0, 0, clamp,
                   0ul);
}

/* x the cosine and y the sine of a's first slot, in radians. */
static void v9x_ts20_sincos(V9X_TS20_GEN *gen, const V9X_TS20_VEC *a,
                            v9x_u32 dst, v9x_u32 mask, v9x_u32 clamp)
{
    V9X_TS20_VEC x;
    V9X_TS20_VEC per_turn;
    V9X_TS20_VEC half;
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);

    /* fract(x / 2 pi + 1/2) - 1/2: the turn's part, about zero. */
    v9x_ts20_reorder(&x, a, 0u);
    v9x_ts20_value(&per_turn, V9X_TS_SRC_LITERAL, 0u);
    v9x_ts20_value(&half, V9X_TS_SRC_HALF, 0u);
    v9x_ts20_group(gen, V9X_TS_OP_MULADD, work, 0x1u, &x, &per_turn, &half,
                   0u, V9X_TS20_PER_TURN);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, 0u);
    v9x_ts20_op(gen, V9X_TS_OP_FRACT, work, 0x1u, &x, 0, 0);
    v9x_ts20_negate(&half);
    v9x_ts20_op(gen, V9X_TS_OP_ADD, work, 0x1u, &x, &half, 0);
    if ((mask & 0x1u) != 0u) {
        v9x_ts20_group(gen, V9X_TS_OP_COS, dst, 0x1u, &x, 0, 0, clamp, 0ul);
    }
    if ((mask & 0x2u) != 0u) {
        v9x_ts20_group(gen, V9X_TS_OP_SIN, dst, 0x2u, &x, 0, 0, clamp, 0ul);
    }
}

/* One arithmetic instruction into R(dst), its mask's channels, clamped if
 * clamp is set. dst may be one of its sources. */
static void v9x_ts20_compute(V9X_TS20_GEN *gen, const V9X_SM_INST *inst,
                             v9x_u32 dst, v9x_u32 clamp)
{
    V9X_TS20_VEC s[3];
    V9X_TS20_VEC x;
    V9X_TS20_VEC y;
    v9x_u32 mask = inst->dst.mask;
    v9x_u32 columns;
    v9x_u32 work;
    v9x_u32 n;

    if (mask == 0u) {
        return;
    }
    /* bem's groups read its stage's matrix, so no source of its own. */
    gen->constant = inst->op == V9X_SM_OP_BEM
                        ? V9X_TS_PS20_BUMP + inst->dst.index : V9X_TS20_NONE;
    if (v9x_ts20_matrix(inst->op, &columns) != 0u) {
        v9x_ts20_transform(gen, inst, dst, clamp);
        return;
    }
    /* sincos's other two sources are the series the hardware does not
     * need. */
    for (n = 0u; n < 3u && n < inst->sources; ++n) {
        if (n == 0u || inst->op != V9X_SM_OP_SINCOS) {
            v9x_ts20_source_at(gen, &inst->src[n], n, 0u, &s[n]);
        }
    }

    switch (inst->op) {
    case V9X_SM_OP_MOV:
        v9x_ts20_group(gen, V9X_TS_OP_MOV, dst, mask, &s[0], 0, 0, clamp, 0ul);
        return;
    case V9X_SM_OP_ABS:
        v9x_ts20_magnitude(&s[0]);
        v9x_ts20_group(gen, V9X_TS_OP_MOV, dst, mask, &s[0], 0, 0, clamp, 0ul);
        return;
    case V9X_SM_OP_FRC:
        v9x_ts20_group(gen, V9X_TS_OP_FRACT, dst, mask, &s[0], 0, 0, clamp,
                       0ul);
        return;
    case V9X_SM_OP_SUB:
        v9x_ts20_negate(&s[1]);
        /* fall through */
    case V9X_SM_OP_ADD:
        v9x_ts20_group(gen, V9X_TS_OP_ADD, dst, mask, &s[0], &s[1], 0, clamp,
                       0ul);
        return;
    case V9X_SM_OP_MUL:
        v9x_ts20_group(gen, V9X_TS_OP_MUL, dst, mask, &s[0], &s[1], 0, clamp,
                       0ul);
        return;
    case V9X_SM_OP_MIN:
        v9x_ts20_group(gen, V9X_TS_OP_MIN, dst, mask, &s[0], &s[1], 0, clamp,
                       0ul);
        return;
    case V9X_SM_OP_MAX:
        v9x_ts20_group(gen, V9X_TS_OP_MAX, dst, mask, &s[0], &s[1], 0, clamp,
                       0ul);
        return;
    case V9X_SM_OP_MAD:
        v9x_ts20_group(gen, V9X_TS_OP_MULADD, dst, mask, &s[0], &s[1], &s[2],
                       clamp, 0ul);
        return;
    case V9X_SM_OP_CMP:
        v9x_ts20_group(gen, V9X_TS_OP_CNDGE, dst, mask, &s[0], &s[1], &s[2],
                       clamp, 0ul);
        return;
    case V9X_SM_OP_DP3:
        v9x_ts20_dot(gen, dst, mask, &s[0], &s[1], 3u, clamp);
        return;
    case V9X_SM_OP_DP4:
        v9x_ts20_dot(gen, dst, mask, &s[0], &s[1], 4u, clamp);
        return;
    case V9X_SM_OP_RCP:
        v9x_ts20_scalar(gen, V9X_TS_OP_RECIP, dst, mask, &s[0], clamp);
        return;
    case V9X_SM_OP_RSQ:
        v9x_ts20_magnitude(&s[0]);
        v9x_ts20_scalar(gen, V9X_TS_OP_RSQ, dst, mask, &s[0], clamp);
        return;
    case V9X_SM_OP_EXP:
        v9x_ts20_scalar(gen, V9X_TS_OP_EXP, dst, mask, &s[0], clamp);
        return;
    case V9X_SM_OP_LOG:
        /* The clamped form's log of 0 is -FLT_MAX, as Direct3D's is. */
        v9x_ts20_magnitude(&s[0]);
        v9x_ts20_scalar(gen, V9X_TS_OP_LOG_CLAMPED, dst, mask, &s[0], clamp);
        return;
    case V9X_SM_OP_SINCOS:
        v9x_ts20_sincos(gen, &s[0], dst, mask, clamp);
        return;
    default:
        break;
    }

    /* The rest work in WORK first. */
    work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, V9X_TS20_XYZW);
    switch (inst->op) {
    case V9X_SM_OP_CND:
        /* b where a > 1/2, strictly. */
        v9x_ts20_value(&y, V9X_TS_SRC_HALF, 1u);
        v9x_ts20_op(gen, V9X_TS_OP_ADD, work, mask, &s[0], &y, 0);
        v9x_ts20_group(gen, V9X_TS_OP_CNDGT, dst, mask, &x, &s[1], &s[2],
                       clamp, 0ul);
        return;
    case V9X_SM_OP_BEM:
        /* a + (m00, m01) b.r + (m10, m11) b.g; r and g only. */
        if (gen->ps1x == 0ul || inst->dst.index >= V9X_TS_PS20_STAGES ||
            (mask & ~0x3u) != 0u) {
            gen->unsupported = 1ul;
            return;
        }
        v9x_ts20_reorder(&y, &s[1], 0x00u);
        v9x_ts20_reg(&s[2], V9X_TS_SRC_CONST, gen->constant, V9X_TS20_XYZW);
        v9x_ts20_op(gen, V9X_TS_OP_MULADD, work, 0x3u, &y, &s[2], &s[0]);
        v9x_ts20_reorder(&y, &s[1], 0x55u);
        v9x_ts20_reg(&s[2], V9X_TS_SRC_CONST, gen->constant, 0x0eu);
        v9x_ts20_group(gen, V9X_TS_OP_MULADD, dst, mask, &y, &s[2], &x,
                       clamp, 0ul);
        return;
    case V9X_SM_OP_LRP:
        /* a b + (1 - a) c, as the interpreter adds it up. */
        v9x_ts20_value(&y, V9X_TS_SRC_ONE, 0u);
        v9x_ts20_negate(&s[0]);
        v9x_ts20_op(gen, V9X_TS_OP_ADD, work, mask, &s[0], &y, 0);
        v9x_ts20_negate(&s[0]);
        v9x_ts20_op(gen, V9X_TS_OP_MUL, work, mask, &x, &s[2], 0);
        v9x_ts20_group(gen, V9X_TS_OP_MULADD, dst, mask, &s[0], &s[1], &x,
                       clamp, 0ul);
        return;
    case V9X_SM_OP_DP2ADD:
        v9x_ts20_dot(gen, work, 0x1u, &s[0], &s[1], 2u, 0u);
        v9x_ts20_reorder(&y, &x, 0u);
        v9x_ts20_reorder(&s[2], &s[2], 0u);
        v9x_ts20_group(gen, V9X_TS_OP_ADD, dst, mask, &y, &s[2], 0, clamp,
                       0ul);
        return;
    case V9X_SM_OP_POW:
        /* 2 ^ (b log2 |a|): the clamped log keeps 0 ^ 0 at 1, as zero
         * times -FLT_MAX is zero. */
        v9x_ts20_magnitude(&s[0]);
        v9x_ts20_scalar(gen, V9X_TS_OP_LOG_CLAMPED, work, 0x1u, &s[0], 0u);
        v9x_ts20_op(gen, V9X_TS_OP_MUL, work, 0x1u, &x, &s[1], 0);
        v9x_ts20_scalar(gen, V9X_TS_OP_EXP, dst, mask, &x, clamp);
        return;
    case V9X_SM_OP_NRM:
        /* Clamped, so a zero vector's factor is FLT_MAX, the page's. */
        v9x_ts20_dot(gen, work, 0x1u, &s[0], &s[0], 3u, 0u);
        v9x_ts20_scalar(gen, V9X_TS_OP_RSQ_CLAMPED, work, 0x1u, &x, 0u);
        v9x_ts20_reorder(&y, &x, 0u);
        v9x_ts20_group(gen, V9X_TS_OP_MUL, dst, mask, &s[0], &y, 0, clamp,
                       0ul);
        return;
    case V9X_SM_OP_CRS:
        /* a.yzx b.zxy - a.zxy b.yzx; w is not written. */
        v9x_ts20_reorder(&y, &s[0], 0xd2u);         /* z x y w */
        v9x_ts20_reorder(&s[2], &s[1], 0xc9u);      /* y z x w */
        v9x_ts20_op(gen, V9X_TS_OP_MUL, work, V9X_TS20_RGB, &y, &s[2], 0);
        v9x_ts20_reorder(&y, &s[0], 0xc9u);
        v9x_ts20_reorder(&s[2], &s[1], 0xd2u);
        v9x_ts20_negate(&x);
        v9x_ts20_group(gen, V9X_TS_OP_MULADD, dst, mask & V9X_TS20_RGB, &y,
                       &s[2], &x, clamp, 0ul);
        return;
    default:
        gen->unsupported = 1ul;
        return;
    }
}

static void v9x_ts20_arithmetic(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    v9x_u32 dst = v9x_ts20_destination(gen, &inst->dst);

    if (dst == V9X_TS20_NONE) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_ts20_compute(gen, inst, dst,
                     (inst->dst.mod & V9X_SM_DST_SAT) != 0u);
}

/* A 1.x texture instruction. */
static int v9x_ts20_is_texture(v9x_u32 op)
{
    return (op >= V9X_SM_OP_TEXCOORD && op <= V9X_SM_OP_TEXM3X3VSPEC) ||
           (op >= V9X_SM_OP_TEXREG2RGB && op <= V9X_SM_OP_TEXDEPTH);
}

int v9x_ts_ps20_samples1x(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXREG2RGB:
    case V9X_SM_OP_TEXM3X2TEX:
    case V9X_SM_OP_TEXM3X3TEX:
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
    case V9X_SM_OP_TEXDP3TEX:
        return 1;
    default:
        return 0;
    }
}

/* The rows whose dot products a 1.1 to 1.3 texture instruction takes, its
 * pads' among them, or 0 for one that takes none. */
static v9x_u32 v9x_ts20_rows11(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_TEXDP3:
    case V9X_SM_OP_TEXDP3TEX:
        return 1u;
    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X2TEX:
    case V9X_SM_OP_TEXM3X2DEPTH:
        return 2u;
    case V9X_SM_OP_TEXM3X3PAD:
    case V9X_SM_OP_TEXM3X3TEX:
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
    case V9X_SM_OP_TEXM3X3:
        return 3u;
    default:
        return 0u;
    }
}

/* ---- Lookups ---------------------------------------------------------- */

/* The texture clause the next count fetches, of R(a), R(b) and R(c), go in.
 * A fetch does not see what another in its clause returned, so one that
 * reads such a register starts a new clause. */
static struct v9x_ts_clause *v9x_ts20_fetch_clause(V9X_TS20_GEN *gen,
                                                   v9x_u32 a, v9x_u32 b,
                                                   v9x_u32 c,
                                                   v9x_u32 count)
{
    struct v9x_ts_program *out = gen->out;
    struct v9x_ts_clause *clause;
    v9x_u32 i;

    if (out->clause_count != 0ul) {
        clause = &out->clause[out->clause_count - 1ul];
        if (clause->type == V9X_TS_CLAUSE_TEXTURE &&
            clause->count + count <= V9X_TS20_CLAUSE_FETCHES) {
            for (i = 0ul; i < clause->count; ++i) {
                v9x_u32 dst = out->fetch[clause->first + i].dst;

                if (out->fetch[clause->first + i].op <= V9X_TS_FETCH_GET_V &&
                    (dst == a || dst == b || dst == c)) {
                    break;
                }
            }
            if (i == clause->count) {
                return clause;
            }
        }
    }
    return v9x_ts20_clause(gen, V9X_TS_CLAUSE_TEXTURE, out->fetch_count);
}

/* The coordinates at divided by their w, into ADDRESS: texldp. at becomes
 * what the lookup reads. */
static void v9x_ts20_project(V9X_TS20_GEN *gen, V9X_TS20_VEC *at)
{
    V9X_TS20_VEC over;
    v9x_u32 address = v9x_ts20_temp(gen, V9X_TS20_TEMP_ADDRESS);
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);

    v9x_ts20_reorder(&over, at, 0xffu);
    v9x_ts20_op(gen, V9X_TS_OP_RECIP, work, 0x1u, &over, 0, 0);
    v9x_ts20_reg(&over, V9X_TS_SRC_GPR, work, 0u);
    v9x_ts20_op(gen, V9X_TS_OP_MUL, address, V9X_TS20_RGB, at, &over, 0);
    v9x_ts20_reg(at, V9X_TS_SRC_GPR, address, V9X_TS20_XYZW);
}

/*
 * The direction at as a cube lookup's coordinates, into ADDRESS, as
 * ts_ps11.c's v9x_ts_cube works them out: CUBE gives T, S, twice the major
 * axis and the face, and T and S go over the axis's magnitude, plus 1.5. The
 * axis's channel is then free for a bias. at becomes S, T, the face and that
 * channel.
 */
static void v9x_ts20_cube(V9X_TS20_GEN *gen, V9X_TS20_VEC *at, v9x_u32 biased)
{
    V9X_TS20_VEC a;
    V9X_TS20_VEC b;
    V9X_TS20_VEC c;
    v9x_u32 address = v9x_ts20_temp(gen, V9X_TS20_TEMP_ADDRESS);
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);

    v9x_ts20_reorder(&a, at, 0x4au);            /* z z x y */
    v9x_ts20_reorder(&b, at, 0xa1u);            /* y x z z */
    v9x_ts20_op(gen, V9X_TS_OP_CUBE, address, V9X_TS20_ALL, &a, &b, 0);
    v9x_ts20_reg(&a, V9X_TS_SRC_GPR, address, 0xaau);
    v9x_ts20_magnitude(&a);
    v9x_ts20_op(gen, V9X_TS_OP_RECIP, work, 0x1u, &a, 0, 0);
    v9x_ts20_reg(&a, V9X_TS_SRC_GPR, address, V9X_TS20_XYZW);
    v9x_ts20_reg(&b, V9X_TS_SRC_GPR, work, 0u);
    v9x_ts20_value(&c, V9X_TS_SRC_LITERAL, 0u);
    v9x_ts20_group(gen, V9X_TS_OP_MULADD, address, 0x3u, &a, &b, &c, 0u,
                   V9X_TS20_1_5);
    if (biased != 0u) {
        v9x_ts20_reorder(&a, at, 0xffu);
        v9x_ts20_op(gen, V9X_TS_OP_MOV, address, 0x4u, &a, 0, 0);
    }
    v9x_ts20_reg(at, V9X_TS_SRC_GPR, address, 0xb1u);       /* y x w z */
}

/* What a lookup's select c reads: a channel, or nothing. */
static v9x_u8 v9x_ts20_select(const V9X_TS20_VEC *at, v9x_u32 c)
{
    return at->c[c].kind == V9X_TS_SRC_ZERO ? (v9x_u8)V9X_TS_SEL_ZERO
                                            : at->c[c].chan;
}

/* The next fetch of the clause, filled but for its op and selects. The room is
 * v9x_ts20_fetch_clause's to have seen to. */
static struct v9x_ts_fetch *v9x_ts20_fetch(V9X_TS20_GEN *gen,
                                           struct v9x_ts_clause *clause,
                                           v9x_u32 op, v9x_u32 unit,
                                           const V9X_TS20_VEC *at,
                                           v9x_u32 dst)
{
    struct v9x_ts_program *out = gen->out;
    struct v9x_ts_fetch *fetch;
    v9x_u32 c;

    if (clause == 0 || out->fetch_count == V9X_TS_FETCHES_MAX) {
        gen->overflow = 1ul;
        return 0;
    }
    ++clause->count;
    ++clause->length;
    fetch = &out->fetch[out->fetch_count++];
    fetch->op = (v9x_u8)op;
    fetch->unit = (v9x_u8)unit;
    fetch->src = (v9x_u8)at->c[0].reg;
    fetch->dst = (v9x_u8)dst;
    fetch->normalised = V9X_TS20_ALL;
    for (c = 0u; c < 4u; ++c) {
        fetch->sel[c] = v9x_ts20_select(at, c);
    }
    return fetch;
}

/*
 * Sampler's texture at the coordinates coords, a register's channels, into
 * dst's channels of mask, its result swizzled. control is texld's (plain,
 * divided by w or biased by it), LEVEL for a level in w, or GRADIENTS with h
 * and v the coordinates' steps across and down.
 */
static void v9x_ts20_lookup(V9X_TS20_GEN *gen, v9x_u32 sampler,
                            const V9X_TS20_VEC *coords, v9x_u32 control,
                            const V9X_TS20_VEC *h, const V9X_TS20_VEC *v,
                            v9x_u32 swizzle, v9x_u32 dst, v9x_u32 mask,
                            v9x_u32 clamp)
{
    static const v9x_u8 ops[5] = {
        V9X_TS_FETCH_SAMPLE, V9X_TS_FETCH_SAMPLE, V9X_TS_FETCH_SAMPLE_LB,
        V9X_TS_FETCH_SAMPLE_L, V9X_TS_FETCH_SAMPLE_G
    };
    struct v9x_ts_clause *clause;
    struct v9x_ts_fetch *fetch;
    V9X_TS20_VEC value;
    V9X_TS20_VEC one;
    V9X_TS20_VEC at = *coords;
    v9x_u32 with_w = control == V9X_TS20_BIAS || control == V9X_TS20_LEVEL;
    v9x_u32 kind = gen->kind[sampler];
    v9x_u32 into;

    if ((gen->desc->unbound & (1ul << sampler)) != 0ul) {
        v9x_ts20_value(&value, V9X_TS_SRC_ZERO, 0u);
        v9x_ts20_value(&one, V9X_TS_SRC_ONE, 0u);
        value.c[3] = one.c[3];
        at = value;
        v9x_ts20_reorder(&value, &at, swizzle);
        v9x_ts20_op(gen, V9X_TS_OP_MOV, dst, mask, &value, 0, 0);
        return;
    }
    if (control == V9X_TS20_PROJECT) {
        v9x_ts20_project(gen, &at);
    }
    if (kind == V9X_TS20_SAMPLER_CUBE) {
        v9x_ts20_cube(gen, &at, with_w);
    }

    /* The lookup writes four channels, unclamped; anything less is moved. */
    into = clamp == 0u && mask == V9X_TS20_ALL && swizzle == V9X_TS20_XYZW
               ? dst : v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
    if (control == V9X_TS20_GRADIENTS) {
        /* The two steps and the lookup they are for stay together. */
        clause = v9x_ts20_fetch_clause(gen, at.c[0].reg, h->c[0].reg,
                                       v->c[0].reg, 3ul);
        (void)v9x_ts20_fetch(gen, clause, V9X_TS_FETCH_SET_H, sampler, h, 0u);
        (void)v9x_ts20_fetch(gen, clause, V9X_TS_FETCH_SET_V, sampler, v, 0u);
    } else {
        clause = v9x_ts20_fetch_clause(gen, at.c[0].reg, at.c[0].reg,
                                       at.c[0].reg, 1ul);
    }
    fetch = v9x_ts20_fetch(gen, clause, ops[control], sampler, &at, into);
    if (fetch == 0) {
        return;
    }
    fetch->normalised = kind == V9X_TS20_SAMPLER_CUBE ? 0xfu :
                        kind == V9X_TS20_SAMPLER_VOLUME ? 0x7u : 0x3u;
    if (kind == V9X_TS20_SAMPLER_2D) {
        fetch->sel[2] = V9X_TS_SEL_ZERO;
    }
    if (with_w == 0u && kind != V9X_TS20_SAMPLER_CUBE) {
        fetch->sel[3] = V9X_TS_SEL_ZERO;
    }
    if (into != dst) {
        v9x_ts20_reg(&value, V9X_TS_SRC_GPR, into, swizzle);
        v9x_ts20_group(gen, V9X_TS_OP_MOV, dst, mask, &value, 0, 0, clamp,
                       0ul);
    }
}

/* Source n as a register's channels with no sign or magnitude of their own,
 * which is all a fetch can read. */
static void v9x_ts20_plain(V9X_TS20_GEN *gen, const V9X_SM_REG *src,
                           v9x_u32 n, V9X_TS20_VEC *vec)
{
    v9x_u32 temp;

    v9x_ts20_source_at(gen, src, n, 0u, vec);
    if (vec->c[0].kind == V9X_TS_SRC_GPR && vec->c[0].neg == 0u &&
        vec->c[0].abs == 0u) {
        return;
    }
    temp = v9x_ts20_temp(gen, V9X_TS20_TEMP_SOURCE + n);
    v9x_ts20_op(gen, V9X_TS_OP_MOV, temp, V9X_TS20_ALL, vec, 0, 0);
    v9x_ts20_reg(vec, V9X_TS_SRC_GPR, temp, V9X_TS20_XYZW);
}

/* 2.0's and 3.0's texld, texldp and texldb, and 3.0's texldl, texldd, dsx and
 * dsy, into R(dst). */
static void v9x_ts20_texld(V9X_TS20_GEN *gen, const V9X_SM_INST *inst,
                           v9x_u32 dst)
{
    struct v9x_ts_clause *clause;
    V9X_TS20_VEC at;
    V9X_TS20_VEC h;
    V9X_TS20_VEC v;
    v9x_u32 sampler = inst->src[1].index;
    v9x_u32 clamp = (inst->dst.mod & V9X_SM_DST_SAT) != 0u;
    v9x_u32 control = inst->control;
    V9X_SM_REG coords;
    v9x_u32 negate;
    v9x_u32 into;

    gen->constant = V9X_TS20_NONE;
    if (inst->op == V9X_SM_OP_DSX || inst->op == V9X_SM_OP_DSY) {
        /* The register as it is, and its sign on the result: in a branch
         * the pixels held back do not write a temporary, but they are
         * still the others' neighbours. A constant has no steps. */
        coords = inst->src[0];
        negate = coords.mod == V9X_SM_SRC_NEG;
        coords.mod = negate != 0u ? V9X_SM_SRC_NONE : coords.mod;
        if (coords.file == V9X_SM_FILE_CONST) {
            v9x_ts20_value(&at, V9X_TS_SRC_ZERO, 0u);
            v9x_ts20_op(gen, V9X_TS_OP_MOV, dst, inst->dst.mask, &at, 0, 0);
            return;
        }
        v9x_ts20_plain(gen, &coords, 0u, &at);
        into = clamp == 0u && negate == 0u &&
                       inst->dst.mask == V9X_TS20_ALL
                   ? dst : v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
        clause = v9x_ts20_fetch_clause(gen, at.c[0].reg, at.c[0].reg,
                                       at.c[0].reg, 1ul);
        (void)v9x_ts20_fetch(gen, clause,
                             inst->op == V9X_SM_OP_DSX ? V9X_TS_FETCH_GET_H
                                                       : V9X_TS_FETCH_GET_V,
                             0u, &at, into);
        if (into != dst) {
            v9x_ts20_reg(&at, V9X_TS_SRC_GPR, into, V9X_TS20_XYZW);
            if (negate != 0u) {
                v9x_ts20_negate(&at);
            }
            v9x_ts20_group(gen, V9X_TS_OP_MOV, dst, inst->dst.mask, &at, 0, 0,
                           clamp, 0ul);
        }
        return;
    }
    if (control > V9X_TS20_BIAS || inst->sources < 2u ||
        inst->src[1].rel != 0u || sampler >= V9X_TS20_SAMPLERS ||
        gen->kind[sampler] < V9X_TS20_SAMPLER_2D ||
        gen->kind[sampler] > V9X_TS20_SAMPLER_VOLUME) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_ts20_plain(gen, &inst->src[0], 0u, &at);
    h = at;
    v = at;
    if (inst->op == V9X_SM_OP_TEXLDL) {
        control = V9X_TS20_LEVEL;
    } else if (inst->op == V9X_SM_OP_TEXLDD) {
        /* A cube's would have to go through the face's own axes. */
        if (inst->sources != 4u ||
            gen->kind[sampler] != V9X_TS20_SAMPLER_2D) {
            gen->unsupported = 1ul;
            return;
        }
        control = V9X_TS20_GRADIENTS;
        v9x_ts20_plain(gen, &inst->src[2], 1u, &h);
        v9x_ts20_plain(gen, &inst->src[3], 2u, &v);
    }
    v9x_ts20_lookup(gen, sampler, &at, control, &h, &v, inst->src[1].swizzle,
                    dst, inst->dst.mask, clamp);
}

/* texkill: x, y and z of its register as they are now, or at 1.1 to 1.3 of
 * the coordinate set it names, into the least so far. The kill itself waits
 * for the end (v9x_ts20_kill): a killed pixel's results are not used, so when
 * it goes does not matter. */
static void v9x_ts20_texkill(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    V9X_TS20_VEC x;
    V9X_TS20_VEC least;
    v9x_u32 first = gen->temp[V9X_TS20_TEMP_KILL] == V9X_TS20_NONE;
    v9x_u32 reg;
    v9x_u32 kill = v9x_ts20_temp(gen, V9X_TS20_TEMP_KILL);

    if (gen->legacy != 0ul && inst->dst.index < V9X_TS20_STAGES11) {
        reg = gen->input_reg[V9X_TS_PS20_PARAM_TEXTURE + inst->dst.index];
    } else {
        reg = v9x_ts20_source_reg(gen, &inst->dst, 0u);
    }
    if (reg == V9X_TS20_NONE || inst->dst.file == V9X_SM_FILE_CONST) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, reg, V9X_TS20_XYZW);
    v9x_ts20_reg(&least, V9X_TS_SRC_GPR, kill, V9X_TS20_XYZW);
    if (first != 0u) {
        v9x_ts20_op(gen, V9X_TS_OP_MOV, kill, V9X_TS20_RGB, &x, 0, 0);
        return;
    }
    v9x_ts20_op(gen, V9X_TS_OP_MIN, kill, V9X_TS20_RGB, &x, &least, 0);
}

/* ---- Shader 1.1 to 1.4 ------------------------------------------------ */

/* n over the one value d, or 1 where d is zero, into dst: texdepth,
 * texm3x2depth, _dz and _dw. dst is neither n's register nor d's. */
static void v9x_ts20_ratio(V9X_TS20_GEN *gen, v9x_u32 dst, v9x_u32 mask,
                           const V9X_TS20_VEC *n, const V9X_TS20_VEC *d)
{
    V9X_TS20_VEC x;
    V9X_TS20_VEC y;
    V9X_TS20_VEC one;
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);

    v9x_ts20_op(gen, V9X_TS_OP_RECIP, work, 0x1u, d, 0, 0);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, 0u);
    v9x_ts20_op(gen, V9X_TS_OP_MUL, dst, mask, n, &x, 0);
    y = *d;
    v9x_ts20_magnitude(&y);
    v9x_ts20_op(gen, V9X_TS_OP_MOV, work, 0x1u, &y, 0, 0);
    v9x_ts20_reg(&y, V9X_TS_SRC_GPR, dst, V9X_TS20_XYZW);
    v9x_ts20_value(&one, V9X_TS_SRC_ONE, 0u);
    v9x_ts20_op(gen, V9X_TS_OP_CNDGT, dst, mask, &x, &y, &one);
}

/*
 * One 1.x arithmetic instruction into R(into): the result, shifted, then
 * saturated or held to the range PixelShader1xMaxValue gives, as the
 * interpreter orders them. RESULT's channels of the mask are used on the way,
 * and into is written last.
 */
static void v9x_ts20_compute1x(V9X_TS20_GEN *gen, const V9X_SM_INST *inst,
                               v9x_u32 into)
{
    V9X_TS20_VEC x;
    V9X_TS20_VEC literal;
    v9x_u32 mask = inst->dst.mask;
    v9x_u32 clamp = (inst->dst.mod & V9X_SM_DST_SAT) != 0u;
    v9x_u32 max = gen->desc->max1x != 0ul ? gen->desc->max1x : V9X_TS20_1_0;
    v9x_u32 scale = 0ul;
    v9x_u32 result;

    switch (inst->dst.shift) {
    case 0u:                                        break;
    case 1u:  scale = 0x40000000ul;                 break;  /* _x2 */
    case 2u:  scale = 0x40800000ul;                 break;
    case 3u:  scale = 0x41000000ul;                 break;
    case 13u: scale = 0x3e000000ul;                 break;  /* _d8 */
    case 14u: scale = 0x3e800000ul;                 break;
    case 15u: scale = 0x3f000000ul;                 break;
    default:  gen->unsupported = 1ul;               return;
    }
    if (scale == 0ul && clamp != 0u) {
        v9x_ts20_compute(gen, inst, into, 1u);
        return;
    }
    result = v9x_ts20_temp(gen, V9X_TS20_TEMP_RESULT);
    v9x_ts20_compute(gen, inst, result, 0u);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, result, V9X_TS20_XYZW);
    v9x_ts20_value(&literal, V9X_TS_SRC_LITERAL, 0u);
    if (scale != 0ul) {
        v9x_ts20_group(gen, V9X_TS_OP_MUL, clamp != 0u ? into : result, mask,
                       &x, &literal, 0, clamp, scale);
        if (clamp != 0u) {
            return;
        }
    }
    v9x_ts20_group(gen, V9X_TS_OP_MIN, result, mask, &x, &literal, 0, 0u,
                   max);
    v9x_ts20_negate(&literal);
    v9x_ts20_group(gen, V9X_TS_OP_MAX, into, mask, &x, &literal, 0, 0u, max);
}

/*
 * A 1.x arithmetic instruction and the one co-issued with it, or null. Both
 * read their sources before either writes: the first waits in RESULT, whose
 * channels the second, with others, leaves alone.
 */
static void v9x_ts20_arithmetic1x(V9X_TS20_GEN *gen, const V9X_SM_INST *inst,
                                  const V9X_SM_INST *pair)
{
    V9X_TS20_VEC x;
    v9x_u32 dst = v9x_ts20_destination(gen, &inst->dst);
    v9x_u32 other;

    if (dst == V9X_TS20_NONE || gen->pads != 0ul ||
        (inst->flags & V9X_SM_INST_COISSUE) != 0u) {
        gen->unsupported = 1ul;
        return;
    }
    if (pair == 0) {
        v9x_ts20_compute1x(gen, inst, dst);
        return;
    }
    other = v9x_ts20_destination(gen, &pair->dst);
    if (other == V9X_TS20_NONE || (inst->dst.mask & pair->dst.mask) != 0u ||
        v9x_ts20_is_texture(pair->op)) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_ts20_compute1x(gen, inst, v9x_ts20_temp(gen, V9X_TS20_TEMP_RESULT));
    v9x_ts20_compute1x(gen, pair, other);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, v9x_ts20_temp(gen, V9X_TS20_TEMP_RESULT),
                 V9X_TS20_XYZW);
    v9x_ts20_op(gen, V9X_TS_OP_MOV, dst, inst->dst.mask, &x, 0, 0);
}

/* 1.4's texld, texcrd and texdepth. Stage N is the destination's number. */
static void v9x_ts20_texture14(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    V9X_TS20_VEC at;
    V9X_TS20_VEC d;
    const V9X_SM_REG *src = &inst->src[0];
    v9x_u32 stage = inst->dst.index;
    v9x_u32 dst;
    v9x_u32 reg;
    v9x_u32 address;

    if (inst->op == V9X_SM_OP_TEXDEPTH) {
        reg = v9x_ts20_source_reg(gen, &inst->dst, 0u);
        if (reg == V9X_TS20_NONE || stage != V9X_TS20_DEPTH_TEMP) {
            gen->unsupported = 1ul;
            return;
        }
        v9x_ts20_reg(&at, V9X_TS_SRC_GPR, reg, 0u);
        v9x_ts20_reg(&d, V9X_TS_SRC_GPR, reg, 0x55u);
        v9x_ts20_ratio(gen, v9x_ts20_take(&gen->od, gen->out), 0x1u, &at, &d);
        return;
    }
    dst = v9x_ts20_destination(gen, &inst->dst);
    reg = v9x_ts20_source_reg(gen, src, 0u);
    if (dst == V9X_TS20_NONE || reg == V9X_TS20_NONE ||
        inst->dst.file != V9X_SM_FILE_TEMP || inst->dst.shift != 0u ||
        (src->file != V9X_SM_FILE_TEXTURE && src->file != V9X_SM_FILE_TEMP) ||
        (src->mod != V9X_SM_SRC_NONE && src->mod != V9X_SM_SRC_DZ &&
         src->mod != V9X_SM_SRC_DW)) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_ts20_reg(&at, V9X_TS_SRC_GPR, reg, src->swizzle);
    if (src->mod != V9X_SM_SRC_NONE) {
        /* x and y over z or w; z and w, which the modifier leaves
         * undefined, as they came. */
        address = v9x_ts20_temp(gen, V9X_TS20_TEMP_ADDRESS);
        v9x_ts20_reorder(&d, &at, src->mod == V9X_SM_SRC_DZ ? 0xaau : 0xffu);
        v9x_ts20_ratio(gen, address, 0x3u, &at, &d);
        if (inst->op == V9X_SM_OP_TEXCOORD ||
            gen->kind[stage] == V9X_TS20_SAMPLER_CUBE) {
            v9x_ts20_op(gen, V9X_TS_OP_MOV, address, 0xcu, &at, 0, 0);
        }
        v9x_ts20_reg(&at, V9X_TS_SRC_GPR, address, V9X_TS20_XYZW);
    }
    if (inst->op == V9X_SM_OP_TEXCOORD) {
        v9x_ts20_group(gen, V9X_TS_OP_MOV, dst, inst->dst.mask, &at, 0, 0,
                       (inst->dst.mod & V9X_SM_DST_SAT) != 0u, 0ul);
        return;
    }
    v9x_ts20_lookup(gen, stage, &at, 0u, 0, 0, V9X_TS20_XYZW, dst,
                    inst->dst.mask,
                    (inst->dst.mod & V9X_SM_DST_SAT) != 0u);
}

/* phase: the temporaries' alpha does not outlive it. The interpreter gives
 * them zero. */
static void v9x_ts20_phase(V9X_TS20_GEN *gen)
{
    V9X_TS20_VEC zero;
    v9x_u32 n;

    v9x_ts20_value(&zero, V9X_TS_SRC_ZERO, 0u);
    for (n = 0u; n < V9X_TS20_TEMPS14; ++n) {
        if (gen->r[n] != V9X_TS20_NONE) {
            v9x_ts20_op(gen, V9X_TS_OP_MOV, gen->r[n], 0x8u, &zero, 0, 0);
        }
    }
}

/* texbem and texbeml: u + m00 r + m10 g, v + m01 r + m11 g for the source's
 * r and g; texbeml's colour, not its alpha, then times b scale + offset. */
static void v9x_ts20_texbem(V9X_TS20_GEN *gen, const V9X_SM_INST *inst,
                            V9X_TS20_VEC *at, v9x_u32 dst)
{
    V9X_TS20_VEC n;
    V9X_TS20_VEC x;
    V9X_TS20_VEC m;
    V9X_TS20_VEC offset;
    v9x_u32 stage = inst->dst.index;
    v9x_u32 address = v9x_ts20_temp(gen, V9X_TS20_TEMP_ADDRESS);
    v9x_u32 work;

    v9x_ts20_source_at(gen, &inst->src[0], 0u, 0u, &n);
    if ((gen->desc->projected & (1ul << stage)) != 0ul) {
        v9x_ts20_project(gen, at);
    }
    v9x_ts20_reorder(&x, &n, 0x00u);
    v9x_ts20_reg(&m, V9X_TS_SRC_CONST, V9X_TS_PS20_BUMP + stage,
                 V9X_TS20_XYZW);
    v9x_ts20_op(gen, V9X_TS_OP_MULADD, address, 0x3u, &x, &m, at);
    v9x_ts20_reg(at, V9X_TS_SRC_GPR, address, V9X_TS20_XYZW);
    v9x_ts20_reorder(&x, &n, 0x55u);
    v9x_ts20_reg(&m, V9X_TS_SRC_CONST, V9X_TS_PS20_BUMP + stage, 0x0eu);
    v9x_ts20_op(gen, V9X_TS_OP_MULADD, address, 0x3u, &x, &m, at);
    v9x_ts20_lookup(gen, stage, at, 0u, 0, 0, V9X_TS20_XYZW, dst,
                    V9X_TS20_ALL, 0u);
    if (inst->op == V9X_SM_OP_TEXBEM) {
        return;
    }
    work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
    v9x_ts20_reorder(&x, &n, 0xaau);
    v9x_ts20_reg(&m, V9X_TS_SRC_CONST, V9X_TS_PS20_LUMINANCE + stage, 0u);
    v9x_ts20_reg(&offset, V9X_TS_SRC_CONST, V9X_TS_PS20_LUMINANCE + stage,
                 0x55u);
    v9x_ts20_op(gen, V9X_TS_OP_MULADD, work, 0x1u, &x, &m, &offset);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, dst, V9X_TS20_XYZW);
    v9x_ts20_reg(&m, V9X_TS_SRC_GPR, work, 0u);
    v9x_ts20_op(gen, V9X_TS_OP_MUL, dst, V9X_TS20_RGB, &x, &m, 0);
}

/* The eye vector reflected in the normal the three rows left in DOTS: R =
 * 2 (N.E) / (N.N) N - E, into ADDRESS. The eye is a constant, or the three
 * coordinate sets' w. */
static void v9x_ts20_reflect(V9X_TS20_GEN *gen, const V9X_SM_INST *inst,
                             V9X_TS20_VEC *at)
{
    V9X_TS20_VEC n;
    V9X_TS20_VEC e;
    V9X_TS20_VEC x;
    V9X_TS20_VEC y;
    v9x_u32 stage = inst->dst.index;
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
    v9x_u32 address = v9x_ts20_temp(gen, V9X_TS20_TEMP_ADDRESS);
    v9x_u32 eye;
    v9x_u32 c;

    if (inst->op == V9X_SM_OP_TEXM3X3SPEC) {
        v9x_ts20_source_at(gen, &inst->src[1], 1u, 0u, &e);
    } else {
        eye = v9x_ts20_temp(gen, V9X_TS20_TEMP_SOURCE + 1u);
        for (c = 0u; c < 3u; ++c) {
            v9x_ts20_reg(&e, V9X_TS_SRC_GPR,
                         gen->input_reg[V9X_TS_PS20_PARAM_TEXTURE + stage -
                                        2u + c], 0xffu);
            v9x_ts20_op(gen, V9X_TS_OP_MOV, eye, 1u << c, &e, 0, 0);
        }
        v9x_ts20_reg(&e, V9X_TS_SRC_GPR, eye, V9X_TS20_XYZW);
    }
    v9x_ts20_reg(&n, V9X_TS_SRC_GPR, v9x_ts20_temp(gen, V9X_TS20_TEMP_DOTS),
                 V9X_TS20_XYZW);
    v9x_ts20_dot(gen, work, 0x1u, &n, &e, 3u, 0u);
    v9x_ts20_dot(gen, work, 0x2u, &n, &n, 3u, 0u);
    v9x_ts20_reg(&y, V9X_TS_SRC_GPR, work, 0x55u);
    v9x_ts20_op(gen, V9X_TS_OP_RECIP, work, 0x2u, &y, 0, 0);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, 0u);
    v9x_ts20_op(gen, V9X_TS_OP_MUL, work, 0x1u, &x, &y, 0);
    v9x_ts20_op(gen, V9X_TS_OP_ADD, work, 0x1u, &x, &x, 0);
    v9x_ts20_negate(&e);
    v9x_ts20_op(gen, V9X_TS_OP_MULADD, address, V9X_TS20_RGB, &x, &n, &e);
    v9x_ts20_reg(at, V9X_TS_SRC_GPR, address, V9X_TS20_XYZW);
}

/*
 * The texture instructions of 1.1 to 1.3 (docs\specifications\
 * ddi9-on-win9x.md section 6). Stage N is the destination's number, and its
 * coordinate set N. A stage of the wrong kind is refused, and so is a texm3x
 * form without exactly its pad rows before it.
 */
static void v9x_ts20_texture11(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    V9X_TS20_VEC at;
    V9X_TS20_VEC n;
    V9X_TS20_VEC x;
    v9x_u32 stage = inst->dst.index;
    v9x_u32 cube = (gen->desc->cube & (1ul << stage)) != 0ul;
    v9x_u32 dst = v9x_ts20_destination(gen, &inst->dst);
    v9x_u32 rows = v9x_ts20_rows11(inst->op);
    v9x_u32 dots;
    v9x_u32 flat = 1u;          /* the kind of stage it looks up: 2D, */
    v9x_u32 solid = 0u;         /* cube, or neither when both are 0   */

    if (dst == V9X_TS20_NONE || inst->dst.file != V9X_SM_FILE_TEXTURE ||
        inst->dst.shift != 0u || inst->dst.mod != 0u ||
        inst->dst.mask != V9X_TS20_ALL ||
        (inst->flags & V9X_SM_INST_COISSUE) != 0u ||
        (gen->pads != 0ul && gen->pad_rows != rows)) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_ts20_value(&at, V9X_TS_SRC_ZERO, 0u);
    if (gen->input_reg[V9X_TS_PS20_PARAM_TEXTURE + stage] != V9X_TS20_NONE) {
        v9x_ts20_reg(&at, V9X_TS_SRC_GPR,
                     gen->input_reg[V9X_TS_PS20_PARAM_TEXTURE + stage],
                     V9X_TS20_XYZW);
    }
    gen->constant = V9X_TS20_NONE;

    /* The dot product forms: the set by the source, into DOTS or for texdp3
     * and texdp3tex straight to where it goes. */
    if (rows != 0u) {
        v9x_ts20_source_at(gen, &inst->src[0], 0u, 0u, &n);
        dots = v9x_ts20_temp(gen, V9X_TS20_TEMP_DOTS);
        v9x_ts20_dot(gen, dots, 1u << gen->pads, &at, &n, 3u, 0u);
        gen->pad_rows = rows;
        ++gen->pads;
        if (inst->op == V9X_SM_OP_TEXM3X2PAD ||
            inst->op == V9X_SM_OP_TEXM3X3PAD) {
            if (gen->pads == rows) {
                gen->unsupported = 1ul;
            }
            return;
        }
        if (gen->pads != rows) {
            gen->unsupported = 1ul;
            return;
        }
        gen->pads = 0ul;
        v9x_ts20_reg(&at, V9X_TS_SRC_GPR, dots, V9X_TS20_XYZW);
    }

    switch (inst->op) {
    case V9X_SM_OP_TEX:
        flat = cube == 0u;
        solid = cube;
        break;
    case V9X_SM_OP_TEXCOORD:
        v9x_ts20_value(&x, V9X_TS_SRC_ONE, 0u);
        at.c[3] = x.c[3];
        v9x_ts20_group(gen, V9X_TS_OP_MOV, dst, V9X_TS20_ALL, &at, 0, 0, 1u,
                       0ul);
        return;
    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
        break;
    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXREG2RGB:
        v9x_ts20_source_at(gen, &inst->src[0], 0u, 0u, &n);
        /* (a, r), (g, b) or (r, g, b). */
        v9x_ts20_reorder(&at, &n,
                         inst->op == V9X_SM_OP_TEXREG2AR ? 0xe3u :
                         inst->op == V9X_SM_OP_TEXREG2GB ? 0xe9u
                                                         : V9X_TS20_XYZW);
        if (inst->op == V9X_SM_OP_TEXREG2RGB) {
            flat = cube == 0u;
            solid = cube;
        }
        break;
    case V9X_SM_OP_TEXDP3:
        v9x_ts20_reg(&at, V9X_TS_SRC_GPR, at.c[0].reg, 0u);
        v9x_ts20_op(gen, V9X_TS_OP_MOV, dst, V9X_TS20_ALL, &at, 0, 0);
        return;
    case V9X_SM_OP_TEXDP3TEX:
        v9x_ts20_value(&x, V9X_TS_SRC_ZERO, 0u);
        at.c[1] = x.c[1];
        break;
    case V9X_SM_OP_TEXM3X2TEX:
        break;
    case V9X_SM_OP_TEXM3X2DEPTH:
        v9x_ts20_reorder(&x, &at, 0x55u);
        v9x_ts20_ratio(gen, v9x_ts20_take(&gen->od, gen->out), 0x1u, &at, &x);
        return;
    case V9X_SM_OP_TEXM3X3:
        v9x_ts20_value(&x, V9X_TS_SRC_ONE, 0u);
        at.c[3] = x.c[3];
        v9x_ts20_op(gen, V9X_TS_OP_MOV, dst, V9X_TS20_ALL, &at, 0, 0);
        return;
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
        if (stage < 2u) {
            gen->unsupported = 1ul;
            return;
        }
        v9x_ts20_reflect(gen, inst, &at);
        /* fall through */
    case V9X_SM_OP_TEXM3X3TEX:
        flat = 0u;
        solid = 1u;
        break;
    default:
        gen->unsupported = 1ul;
        return;
    }
    if ((cube != 0u ? solid : flat) == 0u) {
        gen->unsupported = 1ul;
        return;
    }
    if (inst->op == V9X_SM_OP_TEXBEM || inst->op == V9X_SM_OP_TEXBEML) {
        v9x_ts20_texbem(gen, inst, &at, dst);
        return;
    }
    v9x_ts20_lookup(gen, stage, &at,
                    inst->op == V9X_SM_OP_TEX && cube == 0u &&
                            (gen->desc->projected & (1ul << stage)) != 0ul
                        ? V9X_TS20_PROJECT : 0u,
                    0, 0, V9X_TS20_XYZW, dst, V9X_TS20_ALL, 0u);
}

/* ---- The whole program ------------------------------------------------ */

/* dcl, def, defi and defb: nothing to run. */
static int v9x_ts20_is_declaration(v9x_u32 op)
{
    return op == V9X_SM_OP_NOP || op == V9X_SM_OP_DCL || op == V9X_SM_OP_DEF ||
           op == V9X_SM_OP_DEFI || op == V9X_SM_OP_DEFB;
}

/* ---- Shader 3.0's flow control ---------------------------------------- */

/*
 * Each piece of flow control is a clause of its own (ts_ps11.h). JUMP and
 * ELSE never pop: they go to the ELSE or the POP that ends their branch, which
 * is right whether the hardware pops before it tests, as AMD's manual says of
 * them, or only when it jumps, as Mesa's compiler has it.
 */
static v9x_u32 v9x_ts20_flow(V9X_TS20_GEN *gen, v9x_u32 type, v9x_u32 pops)
{
    v9x_u32 at = gen->out->clause_count;
    struct v9x_ts_clause *clause = v9x_ts20_clause(gen, type, 0ul);

    if (clause != 0) {
        clause->pops = (v9x_u8)pops;
        clause->target = V9X_TS_NO_TARGET;
    }
    return at;
}

static void v9x_ts20_target(V9X_TS20_GEN *gen, v9x_u32 clause, v9x_u32 target)
{
    if (gen->overflow == 0ul) {
        gen->out->clause[clause].target = (v9x_u16)target;
    }
}

/* The stack the program needs, in the hardware's entries, with loops and
 * branches this deep: Mesa's callstack_update_max_depth, a loop counted as a
 * whole row of eight, which is the widest (Cedar's). */
static void v9x_ts20_stack(V9X_TS20_GEN *gen)
{
    v9x_u32 entries = (gen->loops * 8ul + gen->branches + 1ul + 3ul) / 4ul;

    if (entries > gen->out->stack) {
        gen->out->stack = entries;
    }
}

/* From here on only the pixels for which op holds of a's and b's first slots;
 * the clause that skips the rest when none does, for v9x_ts20_branch_end. */
static v9x_u32 v9x_ts20_branch(V9X_TS20_GEN *gen, v9x_u32 op,
                               const V9X_TS20_VEC *a, const V9X_TS20_VEC *b)
{
    V9X_TS20_VEC x;
    V9X_TS20_VEC y;

    v9x_ts20_reorder(&x, a, 0u);
    v9x_ts20_reorder(&y, b, 0u);
    ++gen->branches;
    v9x_ts20_stack(gen);
    (void)v9x_ts20_flow(gen, V9X_TS_CLAUSE_PUSH, 0u);
    v9x_ts20_op(gen, op, v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK), 0x1u, &x, &y,
                0);
    return v9x_ts20_flow(gen, V9X_TS_CLAUSE_JUMP, 0u);
}

/* skip is the JUMP, or the ELSE after it. */
static void v9x_ts20_branch_end(V9X_TS20_GEN *gen, v9x_u32 skip)
{
    v9x_ts20_target(gen, skip, v9x_ts20_flow(gen, V9X_TS_CLAUSE_POP, 1u));
    --gen->branches;
}

/* A comparison's instruction, V9X_SM_CMP_*, and whether its sources change
 * places: there is no less-than. set is SETGT and its kin, else PRED_SET*. */
static v9x_u32 v9x_ts20_compare(v9x_u32 control, v9x_u32 set, v9x_u32 *swap)
{
    *swap = control == V9X_SM_CMP_LT || control == V9X_SM_CMP_LE;
    switch (control) {
    case V9X_SM_CMP_GT:
    case V9X_SM_CMP_LT:
        return set != 0u ? V9X_TS_OP_SETGT : V9X_TS_OP_PRED_SETGT;
    case V9X_SM_CMP_GE:
    case V9X_SM_CMP_LE:
        return set != 0u ? V9X_TS_OP_SETGE : V9X_TS_OP_PRED_SETGE;
    case V9X_SM_CMP_EQ:
        return set != 0u ? V9X_TS_OP_SETE : V9X_TS_OP_PRED_SETE;
    default:
        return set != 0u ? V9X_TS_OP_SETNE : V9X_TS_OP_PRED_SETNE;
    }
}

/* ifc's and breakc's test, or that of a boolean constant or the predicate
 * (if, callnz, breakp), in flag. */
static v9x_u32 v9x_ts20_test(V9X_TS20_GEN *gen, const V9X_SM_INST *inst,
                             const V9X_SM_REG *flag)
{
    V9X_TS20_VEC a;
    V9X_TS20_VEC b;
    V9X_SM_REG plain;
    v9x_u32 swap;
    v9x_u32 op;

    gen->constant = V9X_TS20_NONE;
    if (flag == 0) {
        v9x_ts20_source_at(gen, &inst->src[0], 0u, 0u, &a);
        v9x_ts20_source_at(gen, &inst->src[1], 1u, 0u, &b);
        op = v9x_ts20_compare(inst->control, 0u, &swap);
        return swap != 0u ? v9x_ts20_branch(gen, op, &b, &a)
                          : v9x_ts20_branch(gen, op, &a, &b);
    }
    plain = *flag;
    plain.mod = V9X_SM_SRC_NONE;
    if (flag->mod != V9X_SM_SRC_NONE && flag->mod != V9X_SM_SRC_NOT) {
        gen->unsupported = 1ul;
    }
    v9x_ts20_source_at(gen, &plain, 0u, 0u, &a);
    v9x_ts20_value(&b, V9X_TS_SRC_ZERO, 0u);
    return v9x_ts20_branch(gen, flag->mod == V9X_SM_SRC_NOT
                                    ? V9X_TS_OP_PRED_SETE
                                    : V9X_TS_OP_PRED_SETNE, &a, &b);
}

/* The innermost loop's clause, or NONE. */
static v9x_u32 v9x_ts20_in_loop(const V9X_TS20_GEN *gen)
{
    v9x_u32 n;

    for (n = gen->frames; n != 0ul; --n) {
        if (gen->frame[n - 1ul].loop != 0u) {
            return n - 1ul;
        }
    }
    return V9X_TS20_NONE;
}

static struct v9x_ts20_frame *v9x_ts20_frame_push(V9X_TS20_GEN *gen)
{
    if (gen->frames == V9X_TS20_FRAMES) {
        gen->unsupported = 1ul;
        return 0;
    }
    return &gen->frame[gen->frames++];
}

/*
 * rep and loop. LOOP + depth holds the turns left, aL and its step, from i#;
 * a turn begins by leaving the loop when none are left, so one of no turns
 * runs none.
 */
static void v9x_ts20_loop(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    const V9X_SM_REG *count = &inst->src[inst->op == V9X_SM_OP_LOOP ? 1 : 0];
    struct v9x_ts20_frame *frame;
    V9X_TS20_VEC x;
    V9X_TS20_VEC one;
    V9X_TS20_VEC zero;
    v9x_u32 reg;
    v9x_u32 skip;

    if (gen->loops == V9X_TS20_LOOPS || count->file != V9X_SM_FILE_CONSTINT ||
        count->index >= V9X_TS_PS30_FLAGS) {
        gen->unsupported = 1ul;
        return;
    }
    frame = v9x_ts20_frame_push(gen);
    if (frame == 0) {
        return;
    }
    reg = v9x_ts20_temp(gen, V9X_TS20_TEMP_LOOP + gen->loops);
    v9x_ts20_reg(&x, V9X_TS_SRC_CONST, V9X_TS_PS30_INTS + count->index,
                 V9X_TS20_XYZW);
    v9x_ts20_op(gen, V9X_TS_OP_MOV, reg, V9X_TS20_RGB, &x, 0, 0);
    ++gen->loops;
    v9x_ts20_stack(gen);
    frame->loop = 1u;
    frame->counts = inst->op == V9X_SM_OP_LOOP;
    frame->reg = reg;
    frame->clause = v9x_ts20_flow(gen, V9X_TS_CLAUSE_LOOP_START, 0u);

    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, reg, 0u);
    v9x_ts20_value(&zero, V9X_TS_SRC_ZERO, 0u);
    skip = v9x_ts20_branch(gen, V9X_TS_OP_PRED_SETGE, &zero, &x);
    (void)v9x_ts20_flow(gen, V9X_TS_CLAUSE_BREAK, 0u);
    v9x_ts20_branch_end(gen, skip);
    v9x_ts20_value(&one, V9X_TS_SRC_ONE, 1u);
    v9x_ts20_op(gen, V9X_TS_OP_ADD, reg, 0x1u, &x, &one, 0);
}

static void v9x_ts20_loop_end(V9X_TS20_GEN *gen)
{
    struct v9x_ts20_frame *frame;
    V9X_TS20_VEC al;
    V9X_TS20_VEC step;
    v9x_u32 end;
    v9x_u32 n;

    if (gen->frames == 0ul || gen->frame[gen->frames - 1ul].loop == 0u) {
        gen->unsupported = 1ul;
        return;
    }
    frame = &gen->frame[--gen->frames];
    if (frame->counts != 0u) {
        v9x_ts20_reg(&al, V9X_TS_SRC_GPR, frame->reg, 0x55u);
        v9x_ts20_reg(&step, V9X_TS_SRC_GPR, frame->reg, 0xaau);
        v9x_ts20_op(gen, V9X_TS_OP_ADD, frame->reg, 0x2u, &al, &step, 0);
    }
    end = v9x_ts20_flow(gen, V9X_TS_CLAUSE_LOOP_END, 0u);
    v9x_ts20_target(gen, end, frame->clause + 1ul);
    v9x_ts20_target(gen, frame->clause, end + 1ul);
    /* Its breaks: those of the loops inside it have theirs already. */
    for (n = frame->clause; gen->overflow == 0ul && n < end; ++n) {
        if (gen->out->clause[n].type == V9X_TS_CLAUSE_BREAK &&
            gen->out->clause[n].target == V9X_TS_NO_TARGET) {
            v9x_ts20_target(gen, n, end);
        }
    }
    --gen->loops;
}

static void v9x_ts20_walk30(V9X_TS20_GEN *gen, const V9X_SM_PROGRAM *program,
                            v9x_u32 from, v9x_u32 calls);

/* A subroutine's body in place of the call. */
static void v9x_ts20_call(V9X_TS20_GEN *gen, const V9X_SM_PROGRAM *program,
                          const V9X_SM_INST *inst, v9x_u32 calls)
{
    v9x_u32 skip = V9X_TS20_NONE;
    v9x_u32 at;

    for (at = 0ul; at < program->count; ++at) {
        if (program->inst[at].op == V9X_SM_OP_LABEL &&
            program->inst[at].src[0].index == inst->src[0].index) {
            break;
        }
    }
    if (at == program->count || calls == V9X_TS20_CALLS) {
        gen->unsupported = 1ul;
        return;
    }
    if (inst->op == V9X_SM_OP_CALLNZ) {
        skip = v9x_ts20_test(gen, inst, &inst->src[1]);
    }
    v9x_ts20_walk30(gen, program, at + 1ul, calls + 1ul);
    if (skip != V9X_TS20_NONE) {
        v9x_ts20_branch_end(gen, skip);
    }
}

/* setp: 1 or 0 in each channel of the mask. */
static void v9x_ts20_setp(V9X_TS20_GEN *gen, const V9X_SM_INST *inst,
                          v9x_u32 dst)
{
    V9X_TS20_VEC a;
    V9X_TS20_VEC b;
    v9x_u32 swap;
    v9x_u32 op = v9x_ts20_compare(inst->control, 1u, &swap);

    gen->constant = V9X_TS20_NONE;
    v9x_ts20_source_at(gen, &inst->src[0], 0u, 0u, &a);
    v9x_ts20_source_at(gen, &inst->src[1], 1u, 0u, &b);
    v9x_ts20_op(gen, op, dst, inst->dst.mask, swap != 0u ? &b : &a,
                swap != 0u ? &a : &b, 0);
}

/*
 * An instruction that writes a register. Under a predicate it writes
 * PREDICATED instead, and then each channel is taken from there or left by
 * the predicate's.
 */
static void v9x_ts20_write30(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    V9X_TS20_VEC p;
    V9X_TS20_VEC made;
    V9X_TS20_VEC old;
    v9x_u32 predicated = (inst->flags & V9X_SM_INST_PREDICATED) != 0u;
    v9x_u32 dst = v9x_ts20_destination(gen, &inst->dst);
    v9x_u32 into = predicated != 0u
                       ? v9x_ts20_temp(gen, V9X_TS20_TEMP_RESULT) : dst;
    v9x_u32 clamp = (inst->dst.mod & V9X_SM_DST_SAT) != 0u;

    if (dst == V9X_TS20_NONE) {
        gen->unsupported = 1ul;
        return;
    }
    switch (inst->op) {
    case V9X_SM_OP_SETP:
        v9x_ts20_setp(gen, inst, into);
        break;
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXLDL:
    case V9X_SM_OP_TEXLDD:
    case V9X_SM_OP_DSX:
    case V9X_SM_OP_DSY:
        v9x_ts20_texld(gen, inst, into);
        break;
    default:
        v9x_ts20_compute(gen, inst, into, clamp);
        break;
    }
    if (predicated == 0u) {
        return;
    }
    v9x_ts20_reg(&p, V9X_TS_SRC_GPR, v9x_ts20_temp(gen, V9X_TS20_TEMP_PRED),
                 inst->pred.swizzle);
    v9x_ts20_reg(&made, V9X_TS_SRC_GPR, into, V9X_TS20_XYZW);
    v9x_ts20_reg(&old, V9X_TS_SRC_GPR, dst, V9X_TS20_XYZW);
    if (inst->pred.mod == V9X_SM_SRC_NOT) {
        v9x_ts20_op(gen, V9X_TS_OP_CNDGT, dst, inst->dst.mask, &p, &old,
                    &made);
    } else {
        v9x_ts20_op(gen, V9X_TS_OP_CNDGT, dst, inst->dst.mask, &p, &made,
                    &old);
    }
}

/* The program from instruction from to its ret, or for the main program to
 * the first label. */
static void v9x_ts20_walk30(V9X_TS20_GEN *gen, const V9X_SM_PROGRAM *program,
                            v9x_u32 from, v9x_u32 calls)
{
    struct v9x_ts20_frame *frame;
    v9x_u32 base = gen->frames;
    v9x_u32 skip;
    v9x_u32 i;

    for (i = from; i < program->count && gen->unsupported == 0ul &&
                   gen->overflow == 0ul; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (v9x_ts20_is_declaration(inst->op)) {
            continue;
        }
        switch (inst->op) {
        case V9X_SM_OP_RET:
        case V9X_SM_OP_LABEL:
            if (gen->frames != base) {
                gen->unsupported = 1ul;
            }
            return;
        case V9X_SM_OP_IF:
        case V9X_SM_OP_IFC:
            skip = v9x_ts20_test(gen, inst, inst->op == V9X_SM_OP_IF
                                                ? &inst->src[0] : 0);
            frame = v9x_ts20_frame_push(gen);
            if (frame != 0) {
                frame->loop = 0u;
                frame->clause = skip;
            }
            break;
        case V9X_SM_OP_ELSE:
            if (gen->frames == base || gen->frame[gen->frames - 1ul].loop) {
                gen->unsupported = 1ul;
                return;
            }
            skip = v9x_ts20_flow(gen, V9X_TS_CLAUSE_ELSE, 0u);
            v9x_ts20_target(gen, gen->frame[gen->frames - 1ul].clause, skip);
            gen->frame[gen->frames - 1ul].clause = skip;
            break;
        case V9X_SM_OP_ENDIF:
            if (gen->frames == base || gen->frame[gen->frames - 1ul].loop) {
                gen->unsupported = 1ul;
                return;
            }
            v9x_ts20_branch_end(gen, gen->frame[--gen->frames].clause);
            break;
        case V9X_SM_OP_REP:
        case V9X_SM_OP_LOOP:
            v9x_ts20_loop(gen, inst);
            break;
        case V9X_SM_OP_ENDREP:
        case V9X_SM_OP_ENDLOOP:
            if (gen->frames == base) {
                gen->unsupported = 1ul;
                return;
            }
            v9x_ts20_loop_end(gen);
            break;
        case V9X_SM_OP_BREAK:
        case V9X_SM_OP_BREAKC:
        case V9X_SM_OP_BREAKP:
            if (v9x_ts20_in_loop(gen) == V9X_TS20_NONE) {
                gen->unsupported = 1ul;
                return;
            }
            skip = inst->op == V9X_SM_OP_BREAK
                       ? V9X_TS20_NONE
                       : v9x_ts20_test(gen, inst,
                                       inst->op == V9X_SM_OP_BREAKP
                                           ? &inst->src[0] : 0);
            (void)v9x_ts20_flow(gen, V9X_TS_CLAUSE_BREAK, 0u);
            if (skip != V9X_TS20_NONE) {
                v9x_ts20_branch_end(gen, skip);
            }
            break;
        case V9X_SM_OP_CALL:
        case V9X_SM_OP_CALLNZ:
            v9x_ts20_call(gen, program, inst, calls);
            break;
        case V9X_SM_OP_TEXKILL:
            v9x_ts20_texkill(gen, inst);
            break;
        default:
            v9x_ts20_write30(gen, inst);
            break;
        }
    }
    if (gen->frames != base) {
        gen->unsupported = 1ul;
    }
}

/* What a 3.0 program finds before its first instruction: vPos, vFace, p0
 * false, and texkill's least at zero, which kills nothing. */
static void v9x_ts20_start30(V9X_TS20_GEN *gen, const V9X_SM_PROGRAM *program)
{
    V9X_TS20_VEC x;
    V9X_TS20_VEC one;
    V9X_TS20_VEC minus;
    V9X_TS20_VEC zero;
    v9x_u32 kills = 0ul;
    v9x_u32 predicates = 0ul;
    v9x_u32 reg;
    v9x_u32 i;

    v9x_ts20_value(&zero, V9X_TS_SRC_ZERO, 0u);
    if (gen->out->position != V9X_TS_NO_REGISTER) {
        /* The hardware's is the pixel's centre, a half on from Direct3D 9's
         * whole numbers. z and w, undefined, are zero. */
        reg = v9x_ts20_temp(gen, V9X_TS20_TEMP_POSITION);
        v9x_ts20_reg(&x, V9X_TS_SRC_GPR, gen->out->position, V9X_TS20_XYZW);
        v9x_ts20_op(gen, V9X_TS_OP_FLOOR, reg, 0x3u, &x, 0, 0);
        v9x_ts20_op(gen, V9X_TS_OP_MOV, reg, 0xcu, &zero, 0, 0);
    }
    if (gen->out->face != V9X_TS_NO_REGISTER) {
        reg = v9x_ts20_temp(gen, V9X_TS20_TEMP_FACE);
        v9x_ts20_reg(&x, V9X_TS_SRC_GPR, gen->out->face, 0u);
        v9x_ts20_value(&one, V9X_TS_SRC_ONE, 0u);
        v9x_ts20_value(&minus, V9X_TS_SRC_ONE, 1u);
        v9x_ts20_op(gen, V9X_TS_OP_CNDGT, reg, V9X_TS20_ALL, &x, &one,
                    &minus);
    }
    for (i = 0ul; i < program->count; ++i) {
        kills |= program->inst[i].op == V9X_SM_OP_TEXKILL;
        predicates |= program->inst[i].op == V9X_SM_OP_SETP ||
                      program->inst[i].src[0].file == V9X_SM_FILE_PREDICATE ||
                      program->inst[i].src[1].file == V9X_SM_FILE_PREDICATE ||
                      (program->inst[i].flags & V9X_SM_INST_PREDICATED) != 0u;
    }
    if (predicates != 0ul) {
        v9x_ts20_op(gen, V9X_TS_OP_MOV,
                    v9x_ts20_temp(gen, V9X_TS20_TEMP_PRED), V9X_TS20_ALL,
                    &zero, 0, 0);
    }
    if (kills != 0ul) {
        v9x_ts20_op(gen, V9X_TS_OP_MOV,
                    v9x_ts20_temp(gen, V9X_TS20_TEMP_KILL), V9X_TS20_RGB,
                    &zero, 0, 0);
    }
}


/* 3.0's dcl of an input: v# is the parameter its usage names. A register
 * declared twice, for two halves, is taken only as the same one. */
static void v9x_ts20_declare30(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    v9x_u32 param = V9X_TS20_NONE;

    if (inst->imm[0] == V9X_TS20_USAGE_COLOR &&
        inst->imm[1] < V9X_TS20_COLORS) {
        param = V9X_TS_PS20_PARAM_COLOR + inst->imm[1];
    } else if (inst->imm[0] == V9X_TS20_USAGE_TEXCOORD &&
               inst->imm[1] < V9X_TS20_TEXCOORDS) {
        param = V9X_TS_PS20_PARAM_TEXTURE + inst->imm[1];
    }
    if (param == V9X_TS20_NONE || inst->dst.index >= V9X_TS20_INPUTS30 ||
        (gen->v_param[inst->dst.index] != V9X_TS20_NONE &&
         gen->v_param[inst->dst.index] != param)) {
        gen->unsupported = 1ul;
        return;
    }
    gen->v_param[inst->dst.index] = param;
}

/* The parameters a 3.0 operand may read: with v#[aL], any of them. */
static v9x_u32 v9x_ts20_reads30(const V9X_TS20_GEN *gen,
                                const V9X_SM_REG *reg)
{
    v9x_u32 read = 0ul;
    v9x_u32 k;

    for (k = 0ul; reg->file == V9X_SM_FILE_INPUT && k < V9X_TS20_INPUTS30;
         ++k) {
        if ((k == reg->index || reg->rel != 0u) &&
            gen->v_param[k] != V9X_TS20_NONE) {
            read |= 1ul << gen->v_param[k];
        }
    }
    return read;
}

/* The inputs the program reads, in V9X_TS_PS20_PARAM_* order, a register
 * each, and what each sampler is declared. The hardware wants one input at
 * least. */
static void v9x_ts20_inputs(V9X_TS20_GEN *gen, const V9X_SM_PROGRAM *program)
{
    struct v9x_ts_program *out = gen->out;
    v9x_u32 position = 0ul;
    v9x_u32 face = 0ul;
    v9x_u32 read = 0ul;
    v9x_u32 i;
    v9x_u32 s;

    if (gen->desc->fog != 0ul) {
        read |= 1ul << V9X_TS_PS20_PARAM_FOG;
    }
    /* 1.x declares none: what the draw says of its stages. */
    for (i = 0ul; gen->ps1x != 0ul && i < V9X_TS_PS20_STAGES; ++i) {
        gen->kind[i] = (gen->desc->cube & (1ul << i)) != 0ul
                           ? V9X_TS20_SAMPLER_CUBE : V9X_TS20_SAMPLER_2D;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op == V9X_SM_OP_DCL && gen->sm3 != 0ul &&
            inst->dst.file == V9X_SM_FILE_INPUT) {
            v9x_ts20_declare30(gen, inst);
            continue;
        }
        if (inst->op == V9X_SM_OP_DCL && gen->sm3 != 0ul &&
            inst->dst.file == V9X_SM_FILE_MISCTYPE) {
            if (inst->dst.index == 0u) {
                position = 1ul;
            } else {
                face = 1ul;
            }
            continue;
        }
        if (inst->op == V9X_SM_OP_DCL) {
            if (inst->dst.file == V9X_SM_FILE_SAMPLER &&
                inst->dst.index < V9X_TS20_SAMPLERS) {
                gen->kind[inst->dst.index] = (v9x_u8)inst->imm[2];
            }
            continue;
        }
        if (v9x_ts20_is_declaration(inst->op)) {
            continue;
        }
        for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
            const V9X_SM_REG *src = &inst->src[s];

            if (gen->sm3 != 0ul) {
                read |= v9x_ts20_reads30(gen, src);
            } else if (src->file == V9X_SM_FILE_INPUT &&
                       src->index < V9X_TS20_COLORS) {
                read |= 1ul << (V9X_TS_PS20_PARAM_COLOR + src->index);
            } else if (src->file == V9X_SM_FILE_TEXTURE &&
                       gen->legacy == 0ul && src->index < V9X_TS20_TEXCOORDS) {
                read |= 1ul << (V9X_TS_PS20_PARAM_TEXTURE + src->index);
            }
        }
        /* texkill's register is written as a destination. */
        if (gen->sm3 != 0ul && inst->op == V9X_SM_OP_TEXKILL) {
            read |= v9x_ts20_reads30(gen, &inst->dst);
        }
        if (inst->op == V9X_SM_OP_TEXKILL &&
            inst->dst.file == V9X_SM_FILE_TEXTURE &&
            inst->dst.index < V9X_TS20_TEXCOORDS) {
            read |= 1ul << (V9X_TS_PS20_PARAM_TEXTURE + inst->dst.index);
        }
        /* 1.1 to 1.3: the instruction's own set, but for texreg2*; and for
         * texm3x3vspec the eye in the two before it too. */
        if (gen->legacy != 0ul && v9x_ts20_is_texture(inst->op) &&
            inst->dst.index < V9X_TS20_STAGES11 &&
            inst->op != V9X_SM_OP_TEXREG2AR &&
            inst->op != V9X_SM_OP_TEXREG2GB &&
            inst->op != V9X_SM_OP_TEXREG2RGB) {
            read |= 1ul << (V9X_TS_PS20_PARAM_TEXTURE + inst->dst.index);
            if (inst->op == V9X_SM_OP_TEXM3X3VSPEC && inst->dst.index >= 2u) {
                read |= 3ul << (V9X_TS_PS20_PARAM_TEXTURE +
                                inst->dst.index - 2u);
            }
        }
    }
    if (read == 0ul) {
        read = 1ul << V9X_TS_PS20_PARAM_COLOR;
    }
    out->input_count = 0ul;
    for (i = 0ul; i < V9X_TS_PS20_PARAMS; ++i) {
        gen->input_reg[i] = V9X_TS20_NONE;
        if ((read & (1ul << i)) != 0ul) {
            gen->input_reg[i] = out->input_count;
            out->input[out->input_count++] = (v9x_u8)i;
        }
    }
    out->gprs = out->input_count;
    out->position = position != 0ul ? out->gprs++ : V9X_TS_NO_REGISTER;
    out->face = face != 0ul ? out->gprs++ : V9X_TS_NO_REGISTER;
}

/*
 * The registers read before all of what they are read for was written start
 * at zero, as the interpreter's do; and oC0, if the program leaves some of
 * it. Direct3D refuses such a 2.0 program, so this costs a valid one nothing;
 * a 1.4 one may leave alpha out (texcrd). A 1.x program's colour is r0.
 * Each source is taken to read all its swizzle names, which can clear a
 * register for no need but never misses one.
 */
static void v9x_ts20_clear(V9X_TS20_GEN *gen, const V9X_SM_PROGRAM *program)
{
    V9X_TS20_VEC zero;
    v9x_u32 written[V9X_TS20_TEMPS30];
    v9x_u32 at_call[V9X_TS20_TEMPS30];
    v9x_u32 clear = 0ul;
    v9x_u32 colour = 0ul;
    v9x_u32 depth = 0ul;        /* oDepth named, and surely written */
    v9x_u32 called = 0ul;
    v9x_u32 deep = 0ul;         /* ifs and loops open, or a subroutine */
    v9x_u32 sure;
    v9x_u32 columns;
    v9x_u32 rows;
    v9x_u32 mask;
    v9x_u32 at;
    v9x_u32 i;
    v9x_u32 s;
    v9x_u32 n;

    for (i = 0ul; i < V9X_TS20_TEMPS30; ++i) {
        written[i] = 0ul;
        at_call[i] = 0ul;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (v9x_ts20_is_declaration(inst->op)) {
            continue;
        }
        if (inst->op == V9X_SM_OP_PHASE) {
            /* v9x_ts20_phase writes the alpha of those in use. */
            for (n = 0ul; n < V9X_TS20_TEMPS14; ++n) {
                written[n] |= written[n] != 0ul ? 0x8ul : 0ul;
            }
            continue;
        }
        /* 3.0: what is written in a branch, a loop or a subroutine may not
         * have been, and a subroutine sees only what was before the first
         * call. */
        switch (inst->op) {
        case V9X_SM_OP_CALL:
        case V9X_SM_OP_CALLNZ:
            for (n = 0ul; called == 0ul && n < V9X_TS20_TEMPS30; ++n) {
                at_call[n] = written[n];
            }
            called = 1ul;
            continue;
        case V9X_SM_OP_LABEL:
            for (n = 0ul; n < V9X_TS20_TEMPS30; ++n) {
                written[n] = at_call[n];
            }
            deep = 0x100ul;
            continue;
        case V9X_SM_OP_ENDIF:
        case V9X_SM_OP_ENDREP:
        case V9X_SM_OP_ENDLOOP:
            deep -= deep != 0ul ? 1ul : 0ul;
            continue;
        default:
            break;
        }
        /* These read what they name as a destination, or at 1.1 to 1.3
         * its coordinate set. */
        if (inst->op == V9X_SM_OP_TEXKILL || inst->op == V9X_SM_OP_TEXDEPTH) {
            at = gen->legacy != 0ul ? V9X_TS20_NONE
                                    : v9x_ts20_index(gen, &inst->dst, 0u);
            mask = inst->op == V9X_SM_OP_TEXKILL ? V9X_TS20_RGB : 0x3ul;
            if (at != V9X_TS20_NONE && (mask & ~written[at]) != 0ul) {
                clear |= 1ul << at;
            }
            continue;
        }
        rows = v9x_ts20_matrix(inst->op, &columns);
        for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
            mask = 0ul;
            for (n = 0ul; n < 4ul; ++n) {
                mask |= 1ul << ((inst->src[s].swizzle >> (2ul * n)) & 3ul);
            }
            for (n = 0ul; n == 0ul || (s == 1ul && n < rows); ++n) {
                at = v9x_ts20_index(gen, &inst->src[s], n);
                if (at != V9X_TS20_NONE && (mask & ~written[at]) != 0ul) {
                    clear |= 1ul << at;
                }
            }
        }
        if (inst->op == V9X_SM_OP_IF || inst->op == V9X_SM_OP_IFC ||
            inst->op == V9X_SM_OP_REP || inst->op == V9X_SM_OP_LOOP) {
            ++deep;
            continue;
        }
        if ((inst->flags & V9X_SM_INST_HAS_DST) == 0u ||
            inst->op == V9X_SM_OP_TEXM3X2PAD ||
            inst->op == V9X_SM_OP_TEXM3X3PAD ||
            inst->op == V9X_SM_OP_TEXM3X2DEPTH) {
            continue;           /* no register written */
        }
        /* A predicate leaves what was there, which is then read. */
        at = v9x_ts20_index(gen, &inst->dst, 0u);
        if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u &&
            at != V9X_TS20_NONE && (inst->dst.mask & ~written[at]) != 0ul) {
            clear |= 1ul << at;
        }
        sure = deep == 0ul && (inst->flags & V9X_SM_INST_PREDICATED) == 0u;
        if (inst->dst.file == V9X_SM_FILE_DEPTHOUT) {
            depth |= sure != 0ul ? 3ul : 1ul;
        } else if (sure == 0ul) {
            continue;
        } else if (at != V9X_TS20_NONE) {
            written[at] |= inst->dst.mask;
        } else if (inst->dst.file == V9X_SM_FILE_COLOROUT) {
            colour |= inst->dst.mask;
        }
    }

    if (gen->ps1x != 0ul && written[0] != V9X_TS20_ALL) {
        clear |= 1ul;
    }
    v9x_ts20_value(&zero, V9X_TS_SRC_ZERO, 0u);
    for (i = 0ul; i < V9X_TS20_TEMPS30; ++i) {
        if ((clear & (1ul << i)) != 0ul) {
            v9x_ts20_op(gen, V9X_TS_OP_MOV,
                        v9x_ts20_take(&gen->r[i], gen->out), V9X_TS20_ALL,
                        &zero, 0, 0);
        }
    }
    if (gen->ps1x == 0ul && gen->vs == 0ul && colour != V9X_TS20_ALL) {
        v9x_ts20_op(gen, V9X_TS_OP_MOV, v9x_ts20_take(&gen->oc, gen->out),
                    V9X_TS20_ALL, &zero, 0, 0);
    }
    if (depth == 1ul) {
        v9x_ts20_op(gen, V9X_TS_OP_MOV, v9x_ts20_take(&gen->od, gen->out),
                    0x1u, &zero, 0, 0);
    }
}

/* oC0 clamped, then its colour towards the fog colour by the factor. */
static void v9x_ts20_fog(V9X_TS20_GEN *gen)
{
    V9X_TS20_VEC colour;
    V9X_TS20_VEC fog;
    V9X_TS20_VEC x;
    V9X_TS20_VEC factor;
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);

    v9x_ts20_reg(&colour, V9X_TS_SRC_GPR, gen->oc, V9X_TS20_XYZW);
    v9x_ts20_group(gen, V9X_TS_OP_MOV, gen->oc, V9X_TS20_ALL, &colour, 0, 0,
                   1u, 0ul);
    v9x_ts20_reg(&fog, V9X_TS_SRC_CONST,
                 gen->sm3 != 0ul ? V9X_TS_PS30_FOG : V9X_TS_PS20_FOG,
                 V9X_TS20_XYZW);
    v9x_ts20_negate(&fog);
    v9x_ts20_op(gen, V9X_TS_OP_ADD, work, V9X_TS20_RGB, &colour, &fog, 0);
    v9x_ts20_negate(&fog);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, V9X_TS20_XYZW);
    v9x_ts20_reg(&factor, V9X_TS_SRC_GPR,
                 gen->input_reg[V9X_TS_PS20_PARAM_FOG], 0u);
    v9x_ts20_op(gen, V9X_TS_OP_MULADD, gen->oc, V9X_TS20_RGB, &x, &factor,
                &fog);
}

/* The program's one kill, in its last group (AMD's manual, 4.8.1.1): the
 * least of all that texkill saw is below zero. */
static void v9x_ts20_kill(V9X_TS20_GEN *gen)
{
    V9X_TS20_VEC least;
    V9X_TS20_VEC x;
    v9x_u32 reg = gen->temp[V9X_TS20_TEMP_KILL];
    v9x_u32 c;

    v9x_ts20_reg(&least, V9X_TS_SRC_GPR, reg, 0u);
    for (c = 1u; c < 3u; ++c) {
        v9x_ts20_reg(&x, V9X_TS_SRC_GPR, reg, c);
        v9x_ts20_op(gen, V9X_TS_OP_MIN, reg, 0x1u, &least, &x, 0);
    }
    v9x_ts20_value(&x, V9X_TS_SRC_ZERO, 0u);
    v9x_ts20_op(gen, V9X_TS_OP_KILLGT, 0u, 0x1u, &x, &least, 0);
    gen->out->kills = 1ul;
}

v9x_status v9x_ts_ps20_build(const V9X_SM_PROGRAM *program,
                             const struct v9x_ts_ps20_desc *desc,
                             struct v9x_ts_program *out)
{
    V9X_TS20_GEN gen;
    v9x_u32 i;

    if (program == 0 || desc == 0 || out == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (program->pixel == 0ul ||
        !((program->major == 2ul && program->minor == 0ul) ||
          (program->major == 3ul && program->minor == 0ul) ||
          (program->major == 1ul && program->minor >= 1ul &&
           program->minor <= 4ul))) {
        return V9X_STATUS_UNSUPPORTED;
    }
    gen.out = out;
    gen.desc = desc;
    gen.oc = V9X_TS20_NONE;
    gen.constant = V9X_TS20_NONE;
    gen.od = V9X_TS20_NONE;
    for (i = 0ul; i < V9X_TS20_SAMPLERS; ++i) {
        gen.kind[i] = 0u;
    }
    gen.ps1x = program->major == 1ul;
    gen.legacy = gen.ps1x != 0ul && program->minor < 4ul;
    gen.pads = 0ul;
    gen.pad_rows = 0ul;
    gen.sm3 = program->major == 3ul;
    gen.frames = 0ul;
    gen.loops = 0ul;
    gen.branches = 0ul;
    gen.vs = 0ul;
    gen.a0 = V9X_TS20_NONE;
    out->vertex = 0ul;
    for (i = 0ul; i < V9X_TS20_INPUTS30; ++i) {
        gen.v_param[i] = V9X_TS20_NONE;
    }
    gen.unsupported = 0ul;
    gen.overflow = 0ul;
    for (i = 0ul; i < V9X_TS20_TEMPS30; ++i) {
        gen.r[i] = V9X_TS20_NONE;
    }
    for (i = 0ul; i < V9X_TS20_TEMP_COUNT; ++i) {
        gen.temp[i] = V9X_TS20_NONE;
    }
    out->slot_count = 0ul;
    out->fetch_count = 0ul;
    out->clause_count = 0ul;
    out->constant_rows = 0ul;
    out->kills = 0ul;
    out->stack = 0ul;
    v9x_ts20_inputs(&gen, program);
    v9x_ts20_clear(&gen, program);

    if (gen.sm3 != 0ul) {
        v9x_ts20_start30(&gen, program);
        v9x_ts20_walk30(&gen, program, 0ul, 0ul);
    }
    for (i = 0ul; gen.sm3 == 0ul && i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        const V9X_SM_INST *pair = 0;

        if (v9x_ts20_is_declaration(inst->op)) {
            continue;
        }
        if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u ||
            (gen.ps1x == 0ul &&
             (inst->flags & V9X_SM_INST_COISSUE) != 0u)) {
            gen.unsupported = 1ul;
        } else if (gen.ps1x != 0ul && inst->op != V9X_SM_OP_TEXKILL) {
            if (gen.legacy == 0ul && inst->op == V9X_SM_OP_PHASE) {
                v9x_ts20_phase(&gen);
            } else if (gen.legacy != 0ul && v9x_ts20_is_texture(inst->op)) {
                v9x_ts20_texture11(&gen, inst);
            } else if (inst->op == V9X_SM_OP_TEX ||
                       inst->op == V9X_SM_OP_TEXCOORD ||
                       inst->op == V9X_SM_OP_TEXDEPTH) {
                v9x_ts20_texture14(&gen, inst);
            } else {
                if (i + 1ul < program->count &&
                    (program->inst[i + 1ul].flags &
                     V9X_SM_INST_COISSUE) != 0u) {
                    ++i;
                    pair = &program->inst[i];
                }
                v9x_ts20_arithmetic1x(&gen, inst, pair);
            }
        } else if (inst->op == V9X_SM_OP_TEX) {
            v9x_u32 dst = v9x_ts20_destination(&gen, &inst->dst);

            if (dst == V9X_TS20_NONE) {
                gen.unsupported = 1ul;
            } else {
                v9x_ts20_texld(&gen, inst, dst);
            }
        } else if (inst->op == V9X_SM_OP_TEXKILL) {
            v9x_ts20_texkill(&gen, inst);
        } else {
            v9x_ts20_arithmetic(&gen, inst);
        }
    }
    if (gen.ps1x != 0ul) {
        gen.oc = gen.r[0];
    }
    if (desc->fog != 0ul && gen.oc != V9X_TS20_NONE) {
        v9x_ts20_fog(&gen);
    }
    if (gen.temp[V9X_TS20_TEMP_KILL] != V9X_TS20_NONE) {
        v9x_ts20_kill(&gen);
    }
    out->colour = gen.oc;
    out->depth = gen.od;        /* NONE is V9X_TS_NO_DEPTH */

    if (gen.unsupported != 0ul || gen.oc == V9X_TS20_NONE ||
        gen.pads != 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    return gen.overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY
                               : V9X_STATUS_OK;
}

/* ---- Vertex shaders (ts_vs.h) ------------------------------------------ */

/* One value, given as a kind for each channel in turn. */
static void v9x_ts20_kinds(V9X_TS20_VEC *vec, v9x_u32 x, v9x_u32 y,
                           v9x_u32 z, v9x_u32 w)
{
    v9x_ts20_value(vec, V9X_TS_SRC_ZERO, 0u);
    vec->c[0].kind = (v9x_u8)x;
    vec->c[1].kind = (v9x_u8)y;
    vec->c[2].kind = (v9x_u8)z;
    vec->c[3].kind = (v9x_u8)w;
}

/* mov a0 and mova: floor(x), or mova's nearest, floor(x + 1/2), as a whole
 * number 256 up. */
static void v9x_ts20_address(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    V9X_TS20_VEC x;
    V9X_TS20_VEC k;
    v9x_u32 mask = inst->dst.mask;
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);

    if (mask == 0u || inst->dst.index != 0u ||
        (inst->op != V9X_SM_OP_MOV && inst->op != V9X_SM_OP_MOVA)) {
        gen->unsupported = 1ul;
        return;
    }
    gen->constant = V9X_TS20_NONE;
    v9x_ts20_source_at(gen, &inst->src[0], 0u, 0u, &x);
    if (inst->op == V9X_SM_OP_MOVA) {
        v9x_ts20_value(&k, V9X_TS_SRC_HALF, 0u);
        v9x_ts20_op(gen, V9X_TS_OP_ADD, work, mask, &x, &k, 0);
        v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, V9X_TS20_XYZW);
    }
    v9x_ts20_op(gen, V9X_TS_OP_FLOOR, work, mask, &x, 0, 0);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, V9X_TS20_XYZW);
    v9x_ts20_value(&k, V9X_TS_SRC_LITERAL, 0u);
    v9x_ts20_group(gen, V9X_TS_OP_ADD, work, mask, &x, &k, 0, 0u,
                   V9X_TS20_A0_FLOAT);
    v9x_ts20_op(gen, V9X_TS_OP_FLT_TO_INT, gen->a0, mask, &x, 0, 0);
}

/* The instructions only a vertex shader has, and the two whose unnamed
 * channels are zero there, whole into WHOLE and then dst; 0 for any other. */
static int v9x_ts20_compute_vs(V9X_TS20_GEN *gen, const V9X_SM_INST *inst,
                               v9x_u32 dst)
{
    V9X_TS20_VEC s[2];
    V9X_TS20_VEC x;
    V9X_TS20_VEC y;
    V9X_TS20_VEC zero;
    V9X_TS20_VEC one;
    V9X_SM_INST part;
    v9x_u32 mask = inst->dst.mask;
    v9x_u32 whole;
    v9x_u32 work;
    v9x_u32 n;

    switch (inst->op) {
    case V9X_SM_OP_SLT:
    case V9X_SM_OP_SGE:
    case V9X_SM_OP_SGN:
    case V9X_SM_OP_EXPP:
    case V9X_SM_OP_LOGP:
    case V9X_SM_OP_LIT:
    case V9X_SM_OP_DST:
        break;
    case V9X_SM_OP_CRS:
    case V9X_SM_OP_SINCOS:
        /* w, and sincos's z, are zero (the reference's rule). */
        n = inst->op == V9X_SM_OP_CRS ? 0x8u : 0xcu;
        v9x_ts20_value(&zero, V9X_TS_SRC_ZERO, 0u);
        if ((mask & ~n) != 0u) {
            part = *inst;
            part.dst.mask = (v9x_u8)(mask & ~n);
            v9x_ts20_compute(gen, &part, dst, 0u);
        }
        if ((mask & n) != 0u) {
            v9x_ts20_op(gen, V9X_TS_OP_MOV, dst, mask & n, &zero, 0, 0);
        }
        return 1;
    default:
        return 0;
    }
    if (mask == 0u) {
        return 1;
    }
    gen->constant = V9X_TS20_NONE;
    for (n = 0u; n < 2u && n < inst->sources; ++n) {
        if (n == 0u || inst->op != V9X_SM_OP_SGN) {
            v9x_ts20_source_at(gen, &inst->src[n], n, 0u, &s[n]);
        }
    }
    v9x_ts20_value(&zero, V9X_TS_SRC_ZERO, 0u);
    v9x_ts20_value(&one, V9X_TS_SRC_ONE, 0u);
    work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
    whole = v9x_ts20_temp(gen, V9X_TS20_TEMP_WHOLE);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, V9X_TS20_XYZW);
    switch (inst->op) {
    case V9X_SM_OP_SLT:         /* a < b is b > a */
        v9x_ts20_op(gen, V9X_TS_OP_SETGT, dst, mask, &s[1], &s[0], 0);
        return 1;
    case V9X_SM_OP_SGE:
        v9x_ts20_op(gen, V9X_TS_OP_SETGE, dst, mask, &s[0], &s[1], 0);
        return 1;
    case V9X_SM_OP_LOGP:
        v9x_ts20_magnitude(&s[0]);
        v9x_ts20_scalar(gen, V9X_TS_OP_LOG_CLAMPED, dst, mask, &s[0], 0u);
        return 1;
    case V9X_SM_OP_SGN:         /* (a > 0) - (0 > a) */
        v9x_ts20_op(gen, V9X_TS_OP_SETGT, work, mask, &s[0], &zero, 0);
        v9x_ts20_op(gen, V9X_TS_OP_SETGT, whole, mask, &zero, &s[0], 0);
        v9x_ts20_reg(&y, V9X_TS_SRC_GPR, whole, V9X_TS20_XYZW);
        v9x_ts20_negate(&y);
        v9x_ts20_op(gen, V9X_TS_OP_ADD, dst, mask, &x, &y, 0);
        return 1;
    case V9X_SM_OP_EXPP:        /* 2^floor(a), a - floor(a), 2^a, 1 */
        v9x_ts20_reorder(&y, &s[0], 0u);
        v9x_ts20_op(gen, V9X_TS_OP_FLOOR, work, 0x1u, &y, 0, 0);
        v9x_ts20_scalar(gen, V9X_TS_OP_EXP, whole, 0x1u, &x, 0u);
        v9x_ts20_op(gen, V9X_TS_OP_FRACT, whole, 0x2u, &y, 0, 0);
        v9x_ts20_scalar(gen, V9X_TS_OP_EXP, whole, 0x4u, &y, 0u);
        v9x_ts20_op(gen, V9X_TS_OP_MOV, whole, 0x8u, &one, 0, 0);
        break;
    case V9X_SM_OP_DST:         /* 1, a.y b.y, a.z, b.w */
        v9x_ts20_op(gen, V9X_TS_OP_MOV, whole, 0x1u, &one, 0, 0);
        v9x_ts20_op(gen, V9X_TS_OP_MUL, whole, 0x2u, &s[0], &s[1], 0);
        v9x_ts20_op(gen, V9X_TS_OP_MOV, whole, 0x4u, &s[0], 0, 0);
        v9x_ts20_op(gen, V9X_TS_OP_MOV, whole, 0x8u, &s[1], 0, 0);
        break;
    default:                    /* lit */
        v9x_ts20_value(&y, V9X_TS_SRC_LITERAL, 0u);
        v9x_ts20_reorder(&s[1], &s[0], 0xffu);
        v9x_ts20_group(gen, V9X_TS_OP_MIN, work, 0x1u, &s[1], &y, 0, 0u,
                       V9X_TS20_LIT_LIMIT);
        v9x_ts20_negate(&y);
        v9x_ts20_group(gen, V9X_TS_OP_MAX, work, 0x1u, &x, &y, 0, 0u,
                       V9X_TS20_LIT_LIMIT);
        /* |y| to that power: a negative y is dropped below, and has no
         * logarithm. */
        v9x_ts20_reorder(&s[1], &s[0], 0x55u);
        y = s[1];
        v9x_ts20_magnitude(&y);
        v9x_ts20_scalar(gen, V9X_TS_OP_LOG_CLAMPED, work, 0x2u, &y, 0u);
        v9x_ts20_reorder(&y, &x, 0x55u);
        v9x_ts20_op(gen, V9X_TS_OP_MUL, work, 0x1u, &x, &y, 0);
        v9x_ts20_scalar(gen, V9X_TS_OP_EXP, whole, 0x4u, &x, 0u);
        /* It counts where x and y are both above zero. */
        v9x_ts20_reorder(&y, &s[0], 0u);
        v9x_ts20_op(gen, V9X_TS_OP_MIN, work, 0x4u, &y, &s[1], 0);
        v9x_ts20_reg(&y, V9X_TS_SRC_GPR, whole, V9X_TS20_XYZW);
        v9x_ts20_op(gen, V9X_TS_OP_CNDGT, whole, 0x4u, &x, &y, &zero);
        v9x_ts20_reorder(&y, &s[0], 0u);
        v9x_ts20_op(gen, V9X_TS_OP_MAX, whole, 0x2u, &y, &zero, 0);
        v9x_ts20_op(gen, V9X_TS_OP_MOV, whole, 0x9u, &one, 0, 0);
        break;
    }
    v9x_ts20_reg(&y, V9X_TS_SRC_GPR, whole, V9X_TS20_XYZW);
    v9x_ts20_op(gen, V9X_TS_OP_MOV, dst, mask, &y, 0, 0);
    return 1;
}

/* What the program reads and writes: a register for each input it reads,
 * outputs' channels written, and whether it uses a0. */
static void v9x_ts20_survey(V9X_TS20_GEN *gen, const V9X_SM_PROGRAM *program,
                            v9x_u32 *written, struct v9x_ts_vs_info *info)
{
    v9x_u32 columns;
    v9x_u32 rows;
    v9x_u32 at;
    v9x_u32 i;
    v9x_u32 s;
    v9x_u32 n;

    for (i = 0ul; i < V9X_TS_VS_OUTPUTS; ++i) {
        written[i] = 0ul;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (v9x_ts20_is_declaration(inst->op)) {
            continue;
        }
        rows = v9x_ts20_matrix(inst->op, &columns);
        for (s = 0ul; s < inst->sources && s < 3ul; ++s) {
            const V9X_SM_REG *src = &inst->src[s];

            if (src->rel != 0u) {
                info->relative = 1ul;
            }
            for (n = 0ul; n == 0ul || (s == 1ul && n < rows); ++n) {
                at = (v9x_u32)src->index + n;
                if (src->file == V9X_SM_FILE_INPUT &&
                    at < V9X_TS_VS_INPUTS) {
                    info->inputs |= 1ul << at;
                } else if (src->file == V9X_SM_FILE_CONST &&
                           src->rel == 0u && at >= info->constants) {
                    info->constants = at + 1ul;
                }
            }
        }
        if (inst->dst.file == V9X_SM_FILE_ADDR) {
            info->relative = 1ul;
        } else if (inst->dst.file == V9X_SM_FILE_RASTOUT) {
            at = inst->dst.index == V9X_TS20_RAST_POS ? V9X_TS_VS_OUT_POS :
                 inst->dst.index == V9X_TS20_RAST_FOG ? V9X_TS_VS_OUT_FOG
                                                      : V9X_TS_VS_OUT_SIZE;
            written[at] |= at == V9X_TS_VS_OUT_POS ? inst->dst.mask : 0x1ul;
        } else if (inst->dst.file == V9X_SM_FILE_ATTROUT &&
                   inst->dst.index < 2u) {
            written[V9X_TS_VS_OUT_COLOR + inst->dst.index] |= inst->dst.mask;
        } else if (inst->dst.file == V9X_SM_FILE_OUTPUT &&
                   inst->dst.index < V9X_TS20_TEXCOORDS) {
            written[V9X_TS_VS_OUT_TEXTURE + inst->dst.index] |=
                inst->dst.mask;
        }
    }
    for (i = 0ul; i < V9X_TS_VS_INPUTS; ++i) {
        gen->vs_in[i] = (info->inputs & (1ul << i)) != 0ul
                            ? gen->out->gprs++ : V9X_TS20_NONE;
    }
    if (info->relative != 0ul) {
        gen->a0 = gen->out->gprs++;
        info->constants = V9X_TS_VS_CONSTS;
    }
}

/* What an output starts as, which an unwritten channel keeps. */
static void v9x_ts20_start_value(v9x_u32 which, V9X_TS20_VEC *vec)
{
    if (which == V9X_TS_VS_OUT_COLOR) {
        v9x_ts20_value(vec, V9X_TS_SRC_ONE, 0u);
    } else if (which == V9X_TS_VS_OUT_FOG) {
        v9x_ts20_kinds(vec, V9X_TS_SRC_ONE, V9X_TS_SRC_ZERO,
                       V9X_TS_SRC_ZERO, V9X_TS_SRC_ZERO);
    } else if (which >= V9X_TS_VS_OUT_TEXTURE &&
               which < V9X_TS_VS_OUT_TEXTURE + V9X_TS20_TEXCOORDS) {
        v9x_ts20_kinds(vec, V9X_TS_SRC_ZERO, V9X_TS_SRC_ZERO,
                       V9X_TS_SRC_ZERO, V9X_TS_SRC_ONE);
    } else {
        v9x_ts20_value(vec, V9X_TS_SRC_ZERO, 0u);
    }
}

/* The inputs from their streams, by the vertex's number, which for a point
 * is the index over eight. One with no element is (0, 0, 0, 1). */
static void v9x_ts20_streams(V9X_TS20_GEN *gen,
                             const struct v9x_ts_vs_desc *desc,
                             struct v9x_ts_vs_info *info)
{
    struct v9x_ts_program *out = gen->out;
    struct v9x_ts_clause *clause = 0;
    struct v9x_ts_fetch *fetch;
    V9X_TS20_VEC x;
    V9X_TS20_VEC k;
    v9x_u32 number = 0ul;
    v9x_u32 n;
    v9x_u32 c;

    if (desc->points != 0ul) {
        number = v9x_ts20_temp(gen, V9X_TS20_TEMP_ADDRESS);
        v9x_ts20_reg(&x, V9X_TS_SRC_GPR, 0ul, 0u);
        v9x_ts20_value(&k, V9X_TS_SRC_LITERAL, 0u);
        v9x_ts20_group(gen, V9X_TS_OP_LSHR_INT, number, 0x1u, &x, &k, 0, 0u,
                       3ul);
    }
    for (n = 0ul; n < V9X_TS_VS_INPUTS; ++n) {
        if (gen->vs_in[n] == V9X_TS20_NONE ||
            (desc->defaulted & (1ul << n)) != 0ul) {
            continue;
        }
        if (desc->type[n] >= V9X_TS_VS_TYPES ||
            desc->stream[n] >= V9X_TS_VS_CONST_BUFFER ||
            desc->offset[n] > 0xfffful) {
            gen->unsupported = 1ul;
            return;
        }
        if (clause == 0 || clause->count == V9X_TS20_CLAUSE_FETCHES) {
            clause = v9x_ts20_clause(gen, V9X_TS_CLAUSE_VERTEX,
                                     out->fetch_count);
            if (clause == 0) {
                return;
            }
        }
        fetch = &out->fetch[out->fetch_count++];
        fetch->op = V9X_TS_FETCH_VERTEX;
        fetch->unit = (v9x_u8)desc->stream[n];
        fetch->src = (v9x_u8)number;
        fetch->dst = (v9x_u8)gen->vs_in[n];
        fetch->type = (v9x_u8)desc->type[n];
        fetch->offset = (v9x_u16)desc->offset[n];
        fetch->normalised = 0u;
        for (c = 0ul; c < 4ul; ++c) {
            fetch->sel[c] = 0u;
        }
        ++clause->count;
        info->streams |= 1ul << desc->stream[n];
    }
    for (n = 0ul; n < V9X_TS_VS_INPUTS; ++n) {
        if (gen->vs_in[n] != V9X_TS20_NONE &&
            (desc->defaulted & (1ul << n)) != 0ul) {
            v9x_ts20_kinds(&x, V9X_TS_SRC_ZERO, V9X_TS_SRC_ZERO,
                           V9X_TS_SRC_ZERO, V9X_TS_SRC_ONE);
            v9x_ts20_op(gen, V9X_TS_OP_MOV, gen->vs_in[n], V9X_TS20_ALL, &x,
                        0, 0);
        }
    }
}

/*
 * A point's corner (vi_vs.h's rule, which GCN draws by): the index's bit 0
 * is right and bit 1 is bottom. The size, oPts or the state's, held to its
 * least and most, is the square's side in pixels, so half of it is size over
 * the viewport's width in clip x, times w. With sprites every coordinate set
 * is the corner's.
 */
static void v9x_ts20_corner(V9X_TS20_GEN *gen, v9x_u32 points)
{
    V9X_TS20_VEC index;
    V9X_TS20_VEC k;
    V9X_TS20_VEC x;
    V9X_TS20_VEC y;
    V9X_TS20_VEC figures;
    v9x_u32 pos = gen->vs_out[V9X_TS_VS_OUT_POS];
    v9x_u32 size = gen->vs_out[V9X_TS_VS_OUT_SIZE];
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
    v9x_u32 corner = v9x_ts20_temp(gen, V9X_TS20_TEMP_WHOLE);
    v9x_u32 n;

    /* corner.x and y: 0 or 1, right and bottom. */
    v9x_ts20_reg(&index, V9X_TS_SRC_GPR, 0ul, 0u);
    v9x_ts20_value(&k, V9X_TS_SRC_LITERAL, 0u);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, V9X_TS20_XYZW);
    for (n = 0ul; n < 2ul; ++n) {
        v9x_ts20_group(gen, V9X_TS_OP_AND_INT, work, 0x1u, &index, &k, 0, 0u,
                       n + 1ul);
        v9x_ts20_scalar(gen, V9X_TS_OP_INT_TO_FLT, corner,
                        (v9x_u32)1u << n, &x, 0u);
    }
    v9x_ts20_reg(&y, V9X_TS_SRC_GPR, corner, V9X_TS20_XYZW);
    v9x_ts20_value(&k, V9X_TS_SRC_HALF, 0u);
    v9x_ts20_op(gen, V9X_TS_OP_MUL, corner, 0x2u, &y, &k, 0);

    /* work.x: the size. */
    v9x_ts20_reg(&figures, V9X_TS_SRC_CONST, V9X_TS_VS_SIZE, 0u);
    if (size != V9X_TS20_NONE) {
        v9x_ts20_reg(&figures, V9X_TS_SRC_GPR, size, 0u);
    }
    v9x_ts20_op(gen, V9X_TS_OP_MOV, work, 0x1u, &figures, 0, 0);
    v9x_ts20_reg(&figures, V9X_TS_SRC_CONST, V9X_TS_VS_POINT, 0xaau);
    v9x_ts20_op(gen, V9X_TS_OP_MAX, work, 0x1u, &x, &figures, 0);
    v9x_ts20_reg(&figures, V9X_TS_SRC_CONST, V9X_TS_VS_POINT, 0xffu);
    v9x_ts20_op(gen, V9X_TS_OP_MIN, work, 0x1u, &x, &figures, 0);

    /* corner.zw: 2 right - 1 and 1 - 2 bottom, clip y being up; times the
     * size over the viewport, and w. */
    v9x_ts20_reg(&y, V9X_TS_SRC_GPR, corner, 0x40u);
    y.c[3].neg = 1u;
    v9x_ts20_value(&k, V9X_TS_SRC_LITERAL, 0u);
    v9x_ts20_value(&figures, V9X_TS_SRC_ONE, 0u);
    figures.c[2].neg = 1u;
    v9x_ts20_group(gen, V9X_TS_OP_MULADD, corner, 0xcu, &y, &k, &figures, 0u,
                   V9X_TS20_2_0);
    v9x_ts20_reg(&y, V9X_TS_SRC_GPR, corner, V9X_TS20_XYZW);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, work, 0u);
    v9x_ts20_op(gen, V9X_TS_OP_MUL, corner, 0xcu, &y, &x, 0);
    v9x_ts20_reg(&figures, V9X_TS_SRC_CONST, V9X_TS_VS_POINT, 0x40u);
    v9x_ts20_op(gen, V9X_TS_OP_MUL, corner, 0xcu, &y, &figures, 0);
    v9x_ts20_reg(&y, V9X_TS_SRC_GPR, corner, 0x0eu);
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, pos, 0xffu);
    v9x_ts20_reg(&k, V9X_TS_SRC_GPR, pos, V9X_TS20_XYZW);
    v9x_ts20_op(gen, V9X_TS_OP_MULADD, pos, 0x3u, &y, &x, &k);

    if ((points & V9X_TS_VS_SPRITE) == 0ul) {
        return;
    }
    v9x_ts20_reg(&y, V9X_TS_SRC_GPR, corner, V9X_TS20_XYZW);
    for (n = 0ul; n < V9X_TS20_TEXCOORDS; ++n) {
        v9x_ts20_op(gen, V9X_TS_OP_MOV,
                    gen->vs_out[V9X_TS_VS_OUT_TEXTURE + n], 0x3u, &y, 0, 0);
    }
}

/* Table fog's factor from the position, in place of oFog (vi_vs.h). */
static void v9x_ts20_table_fog(V9X_TS20_GEN *gen, v9x_u32 fog)
{
    V9X_TS20_VEC x;
    V9X_TS20_VEC y;
    V9X_TS20_VEC k;
    v9x_u32 pos = gen->vs_out[V9X_TS_VS_OUT_POS];
    v9x_u32 work = v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);

    /* work.x: w, or z over it. */
    v9x_ts20_reg(&x, V9X_TS_SRC_GPR, pos, 0xffu);
    v9x_ts20_reg(&y, V9X_TS_SRC_GPR, work, 0u);
    if ((fog & V9X_TS_VS_FOG_W) == 0ul) {
        v9x_ts20_value(&k, V9X_TS_SRC_LITERAL, 0u);
        v9x_ts20_group(gen, V9X_TS_OP_MAX, work, 0x1u, &x, &k, 0, 0u,
                       V9X_TS20_LEAST_W);
        v9x_ts20_scalar(gen, V9X_TS_OP_RECIP, work, 0x1u, &y, 0u);
        v9x_ts20_reg(&x, V9X_TS_SRC_GPR, pos, 0xaau);
        v9x_ts20_op(gen, V9X_TS_OP_MUL, work, 0x1u, &y, &x, 0);
        x = y;
    }
    /* b d, then a: two reads of one constant, but its two halves. */
    v9x_ts20_reg(&k, V9X_TS_SRC_CONST, V9X_TS_VS_SIZE, 0xaau);
    v9x_ts20_op(gen, V9X_TS_OP_MUL, work, 0x1u, &x, &k, 0);
    v9x_ts20_reg(&k, V9X_TS_SRC_CONST, V9X_TS_VS_SIZE, 0x55u);
    v9x_ts20_op(gen, V9X_TS_OP_ADD, work, 0x1u, &y, &k, 0);
    if ((fog & V9X_TS_VS_FOG_MODE) == V9X_TS_VS_FOG_EXP2) {
        x = y;
        v9x_ts20_negate(&x);
        v9x_ts20_op(gen, V9X_TS_OP_MUL, work, 0x1u, &x, &y, 0);
    }
    if ((fog & V9X_TS_VS_FOG_MODE) != V9X_TS_VS_FOG_LINEAR) {
        v9x_ts20_scalar(gen, V9X_TS_OP_EXP, work, 0x1u, &y, 0u);
    }
    v9x_ts20_op(gen, V9X_TS_OP_MOV, gen->vs_out[V9X_TS_VS_OUT_FOG], 0x1u, &y,
                0, 0);
}

v9x_status v9x_ts_vs_build(const V9X_SM_PROGRAM *program,
                           const struct v9x_ts_vs_desc *desc,
                           struct v9x_ts_vs_info *info,
                           struct v9x_ts_program *out)
{
    /* Each output's channels: its own, or what it is where unwritten. */
    static const v9x_u32 own = 0x688ul;     /* x y z w */
    V9X_TS20_GEN gen;
    V9X_TS20_VEC x;
    v9x_u32 written[V9X_TS_VS_OUTPUTS];
    v9x_u32 i;
    v9x_u32 n;

    if (program == 0 || desc == 0 || info == 0 || out == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (program->pixel != 0ul ||
        (program->major != 1ul && program->major != 2ul)) {
        return V9X_STATUS_UNSUPPORTED;
    }
    for (i = 0ul; i < sizeof(gen); ++i) {
        ((v9x_u8 *)&gen)[i] = 0u;
    }
    gen.out = out;
    gen.vs = 1ul;
    gen.oc = V9X_TS20_NONE;
    gen.od = V9X_TS20_NONE;
    gen.constant = V9X_TS20_NONE;
    gen.a0 = V9X_TS20_NONE;
    for (i = 0ul; i < V9X_TS20_TEMPS30; ++i) {
        gen.r[i] = V9X_TS20_NONE;
    }
    for (i = 0ul; i < V9X_TS20_TEMP_COUNT; ++i) {
        gen.temp[i] = V9X_TS20_NONE;
    }
    for (i = 0ul; i < V9X_TS_VS_OUTPUTS; ++i) {
        gen.vs_out[i] = V9X_TS20_NONE;
    }
    out->input_count = 0ul;
    out->gprs = 1ul;                /* register 0: the vertex's number */
    out->colour = V9X_TS_NO_REGISTER;
    out->depth = V9X_TS_NO_DEPTH;
    out->kills = 0ul;
    out->position = V9X_TS_NO_REGISTER;
    out->face = V9X_TS_NO_REGISTER;
    out->stack = 0ul;
    out->vertex = 1ul;
    out->slot_count = 0ul;
    out->fetch_count = 0ul;
    out->clause_count = 0ul;
    out->constant_rows = 0ul;
    info->inputs = 0ul;
    info->streams = 0ul;
    info->relative = 0ul;
    info->constants = 0ul;

    v9x_ts20_survey(&gen, program, written, info);
    v9x_ts20_streams(&gen, desc, info);
    if (gen.a0 != V9X_TS20_NONE) {
        v9x_ts20_value(&x, V9X_TS_SRC_LITERAL, 0u);
        v9x_ts20_group(&gen, V9X_TS_OP_MOV, gen.a0, V9X_TS20_ALL, &x, 0, 0,
                       0u, V9X_TS20_A0_WHOLE);
    }
    /* What the end adds to is written whether the program does or not. */
    written[V9X_TS_VS_OUT_POS] |= 0x10ul;
    if (desc->fog != 0ul) {
        written[V9X_TS_VS_OUT_FOG] |= 0x10ul;
    }
    for (n = 0ul; (desc->points & V9X_TS_VS_SPRITE) != 0ul &&
                  n < V9X_TS20_TEXCOORDS; ++n) {
        written[V9X_TS_VS_OUT_TEXTURE + n] |= 0x10ul;
    }
    for (i = 0ul; i < V9X_TS_VS_OUTPUTS; ++i) {
        if (written[i] == 0ul) {
            continue;
        }
        gen.vs_out[i] = out->gprs++;
        n = i == V9X_TS_VS_OUT_FOG || i == V9X_TS_VS_OUT_SIZE ? 0x1ul
                                                              : V9X_TS20_ALL;
        if ((n & ~written[i]) != 0ul) {
            v9x_ts20_start_value(i, &x);
            v9x_ts20_op(&gen, V9X_TS_OP_MOV, gen.vs_out[i], n, &x, 0, 0);
        }
    }
    v9x_ts20_clear(&gen, program);

    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        V9X_SM_INST one;
        v9x_u32 dst;

        if (v9x_ts20_is_declaration(inst->op) ||
            inst->op == V9X_SM_OP_COMMENT || inst->op == V9X_SM_OP_END) {
            continue;
        }
        /* Flow control is unrolled before a program comes here. */
        if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u ||
            (inst->op >= V9X_SM_OP_CALL && inst->op <= V9X_SM_OP_LABEL) ||
            (inst->op >= V9X_SM_OP_REP && inst->op <= V9X_SM_OP_BREAKC)) {
            gen.unsupported = 1ul;
            continue;
        }
        if (inst->dst.file == V9X_SM_FILE_ADDR) {
            v9x_ts20_address(&gen, inst);
            continue;
        }
        /* oFog and oPts are one value, whatever the mask says. */
        if (inst->dst.file == V9X_SM_FILE_RASTOUT &&
            inst->dst.index != V9X_TS20_RAST_POS) {
            one = *inst;
            one.dst.mask = 0x1u;
            inst = &one;
        }
        dst = v9x_ts20_destination(&gen, &inst->dst);
        if (dst == V9X_TS20_NONE) {
            gen.unsupported = 1ul;
        } else if (!v9x_ts20_compute_vs(&gen, inst, dst)) {
            v9x_ts20_compute(&gen, inst, dst, 0u);
        }
        /* No shader of these versions should ask for it; GCN's translation
         * takes it. */
        if (dst != V9X_TS20_NONE && (inst->dst.mod & V9X_SM_DST_SAT) != 0u) {
            v9x_ts20_reg(&x, V9X_TS_SRC_GPR, dst, V9X_TS20_XYZW);
            v9x_ts20_group(&gen, V9X_TS_OP_MOV, dst, inst->dst.mask, &x, 0,
                           0, 1u, 0ul);
        }
    }

    if (desc->points != 0ul) {
        v9x_ts20_corner(&gen, desc->points);
        info->constants = V9X_TS_VS_CONSTANTS;
    }
    if (desc->fog != 0ul) {
        v9x_ts20_table_fog(&gen, desc->fog);
        info->constants = V9X_TS_VS_CONSTANTS;
    }
    /* The colours and the fog factor are held to 0 to 1 before they are
     * interpolated, as Direct3D's own vertex processing holds them. */
    for (i = 0ul; i < V9X_TS_VS_OUTPUTS; ++i) {
        n = i == V9X_TS_VS_OUT_FOG ? 0x1ul :
            i == V9X_TS_VS_OUT_COLOR || i == V9X_TS_VS_OUT_COLOR + 1ul
                ? V9X_TS20_ALL : 0ul;
        if (n != 0ul && gen.vs_out[i] != V9X_TS20_NONE) {
            v9x_ts20_reg(&x, V9X_TS_SRC_GPR, gen.vs_out[i], V9X_TS20_XYZW);
            v9x_ts20_group(&gen, V9X_TS_OP_MOV, gen.vs_out[i], n, &x, 0, 0,
                           1u, 0ul);
        }
    }

    if (info->relative != 0ul) {
        out->constant_rows = V9X_TS_VS_CONSTS;
    }
    out->pos = gen.vs_out[V9X_TS_VS_OUT_POS];
    for (i = 0ul; i < V9X_TS_PS20_PARAMS; ++i) {
        /* The parameters come first in V9X_TS_VS_OUT_*. */
        if (gen.vs_out[i] != V9X_TS20_NONE) {
            out->param[i] = gen.vs_out[i];
            out->param_sel[i] = i == V9X_TS_VS_OUT_FOG ? 0x920ul : own;
        } else {
            out->param[i] = 0ul;
            out->param_sel[i] = i == V9X_TS_VS_OUT_COLOR ? 0xb6dul :
                                i == V9X_TS_VS_OUT_COLOR + 1ul ? 0x924ul :
                                i == V9X_TS_VS_OUT_FOG ? 0x925ul : 0xb24ul;
        }
    }
    if (gen.unsupported != 0ul || out->gprs > V9X_TS_VS_GPRS_MAX) {
        return V9X_STATUS_UNSUPPORTED;
    }
    return gen.overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY
                               : V9X_STATUS_OK;
}

void v9x_ts_vs_constants(const V9X_SM_PROGRAM *program,
                         const v9x_u32 (*c)[4], v9x_u32 c_count,
                         v9x_u32 rows, v9x_u32 *table)
{
    v9x_u32 i;
    v9x_u32 k;

    if (rows > V9X_TS_VS_CONSTS) {
        rows = V9X_TS_VS_CONSTS;
    }
    for (i = 0ul; i < rows; ++i) {
        for (k = 0ul; k < 4ul; ++k) {
            table[4ul * i + k] = i < c_count ? c[i][k] : 0ul;
        }
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        for (k = 0ul; inst->op == V9X_SM_OP_DEF && inst->dst.index < rows &&
                      k < 4ul; ++k) {
            table[4ul * inst->dst.index + k] = inst->imm[k];
        }
    }
}

/* ---- The constant table ----------------------------------------------- */

static v9x_u32 v9x_ts20_float_bits(float value)
{
    v9x_u32 *bits = (v9x_u32 *)&value;

    return *bits;
}

/* A 1.x constant, held to [-1, 1]. By its bits, as Open Watcom's compares
 * of a NaN are not to be relied on: past 1.0's, whatever it is, it is the
 * end its sign says; the interpreter gives a NaN -1. */
static v9x_u32 v9x_ts20_held(v9x_u32 bits)
{
    v9x_u32 size = bits & 0x7ffffffful;

    if (size > 0x7f800000ul) {
        return V9X_TS20_1_0 | 0x80000000ul;
    }
    return size > V9X_TS20_1_0 ? V9X_TS20_1_0 | (bits & 0x80000000ul) : bits;
}

/* i# as the loops want it: the turns held to 0 to 255, aL's start, its
 * step. */
static void v9x_ts20_int(const v9x_s32 *value, v9x_u32 *out)
{
    v9x_s32 turns = value[0] < 0l ? 0l : value[0] > 255l ? 255l : value[0];

    out[0] = v9x_ts20_float_bits((float)turns);
    out[1] = v9x_ts20_float_bits((float)value[1]);
    out[2] = v9x_ts20_float_bits((float)value[2]);
    out[3] = 0ul;
}

static void v9x_ts20_bool(v9x_u32 value, v9x_u32 *out)
{
    v9x_u32 i;

    for (i = 0ul; i < 4ul; ++i) {
        out[i] = value != 0ul ? V9X_TS20_1_0 : 0ul;
    }
}

static void v9x_ts20_flags(const V9X_SM_PROGRAM *program,
                           const v9x_s32 (*ints)[4], const v9x_u32 *bools,
                           v9x_u32 *table)
{
    static const v9x_s32 none[4];
    v9x_s32 value[4];
    v9x_u32 k;
    v9x_u32 i;

    for (k = 0ul; k < V9X_TS_PS30_FLAGS; ++k) {
        v9x_ts20_int(ints != 0 ? ints[k] : none,
                     table + (V9X_TS_PS30_INTS + k) * 4ul);
        v9x_ts20_bool(bools != 0 ? bools[k] : 0ul,
                      table + (V9X_TS_PS30_BOOLS + k) * 4ul);
    }
    for (k = 0ul; k < program->count; ++k) {
        const V9X_SM_INST *inst = &program->inst[k];

        if (inst->dst.index >= V9X_TS_PS30_FLAGS) {
            continue;
        }
        if (inst->op == V9X_SM_OP_DEFI) {
            for (i = 0ul; i < 4ul; ++i) {
                value[i] = (v9x_s32)inst->imm[i];
            }
            v9x_ts20_int(value, table + (V9X_TS_PS30_INTS +
                                         inst->dst.index) * 4ul);
        } else if (inst->op == V9X_SM_OP_DEFB) {
            v9x_ts20_bool(inst->imm[0], table + (V9X_TS_PS30_BOOLS +
                                                 inst->dst.index) * 4ul);
        }
    }
}

v9x_u32 v9x_ts_ps20_table_dwords(const V9X_SM_PROGRAM *program)
{
    return program->major == 3ul ? V9X_TS_PS30_TABLE_DWORDS
                                 : V9X_TS_PS20_TABLE_DWORDS;
}

v9x_u32 v9x_ts_ps20_table_fog(const V9X_SM_PROGRAM *program)
{
    return (program->major == 3ul ? V9X_TS_PS30_FOG : V9X_TS_PS20_FOG) * 4ul;
}

void v9x_ts_ps20_constants(const V9X_SM_PROGRAM *program,
                           const float (*c)[4], v9x_u32 c_count,
                           const V9X_SM_STAGES *stages,
                           const v9x_s32 (*ints)[4], const v9x_u32 *bools,
                           v9x_u32 rows, v9x_u32 *table)
{
    v9x_u32 consts = program->major == 3ul ? V9X_TS_PS30_CONSTS
                                           : V9X_TS_PS20_CONSTS;
    v9x_u32 at;
    v9x_u32 k;
    v9x_u32 i;

    if (consts > rows) {
        consts = rows;
    }
    for (k = 0ul; k < consts; ++k) {
        at = (V9X_TS_PS20_CONST + k) * 4ul;
        for (i = 0ul; i < 4ul; ++i) {
            table[at + i] = c != 0 && k < c_count
                                ? v9x_ts20_float_bits(c[k][i]) : 0ul;
        }
    }
    for (k = 0ul; k < program->count; ++k) {
        const V9X_SM_INST *inst = &program->inst[k];

        if (inst->op == V9X_SM_OP_DEF && inst->dst.index < consts) {
            at = (V9X_TS_PS20_CONST + inst->dst.index) * 4ul;
            for (i = 0ul; i < 4ul; ++i) {
                table[at + i] = inst->imm[i];
            }
        }
    }
    if (program->major == 3ul && rows > V9X_TS_PS30_INTS) {
        v9x_ts20_flags(program, ints, bools, table);
    }
    if (program->major != 1ul) {
        return;
    }
    for (k = 0ul; k < V9X_TS_PS20_CONSTS1X * 4ul && k < consts * 4ul; ++k) {
        table[V9X_TS_PS20_CONST * 4ul + k] =
            v9x_ts20_held(table[V9X_TS_PS20_CONST * 4ul + k]);
    }
    for (k = 0ul; rows > V9X_TS_PS20_BUMP && k < V9X_TS_PS20_STAGES; ++k) {
        for (i = 0ul; i < 4ul; ++i) {
            table[(V9X_TS_PS20_BUMP + k) * 4ul + i] =
                stages != 0 ? v9x_ts20_float_bits(stages->bump[k][i]) : 0ul;
            table[(V9X_TS_PS20_LUMINANCE + k) * 4ul + i] =
                stages != 0 && i < 2ul
                    ? v9x_ts20_float_bits(stages->luminance[k][i]) : 0ul;
        }
    }
}
