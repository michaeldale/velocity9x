/*
 * Pixel shader 2.0 as a list of TeraScale groups and clauses. See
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

#define V9X_TS20_TEMPS      12u
#define V9X_TS20_SAMPLERS   16u
#define V9X_TS20_TEXCOORDS  8u
#define V9X_TS20_COLORS     2u
#define V9X_TS20_NONE       0xffffffffu
#define V9X_TS20_ALL        0xfu
#define V9X_TS20_RGB        0x7u
#define V9X_TS20_XYZW       0xe4u
/* Lookups in a texture clause (r600_asm.c, R700 on). */
#define V9X_TS20_CLAUSE_FETCHES 16u
/* dcl's sampler types (shader9.h); 0 is one not declared. */
#define V9X_TS20_SAMPLER_2D 2u
#define V9X_TS20_SAMPLER_CUBE 3u
#define V9X_TS20_SAMPLER_VOLUME 4u
/* texld's control: texldp and texldb. */
#define V9X_TS20_PROJECT    1u
#define V9X_TS20_BIAS       2u
#define V9X_TS20_LINE       16u     /* constants */

/* 1 / (2 pi): SIN and COS take turns, not radians, from R700 on, and want
 * them within -1 and 1 (LLVM 17, R600ISelLowering.cpp LowerTrig). */
#define V9X_TS20_PER_TURN   0x3e22f983ul
#define V9X_TS20_1_5        0x3fc00000ul

/* Temporaries. */
#define V9X_TS20_TEMP_WORK   0u     /* scalars, and vectors on their way */
#define V9X_TS20_TEMP_SOURCE 1u     /* three: a second constant each */
#define V9X_TS20_TEMP_ADDRESS 4u    /* a lookup's worked coordinates */
#define V9X_TS20_TEMP_KILL   5u     /* the least of texkill's x, y, z */
#define V9X_TS20_TEMP_COUNT  6u

typedef struct v9x_ts20_vec {
    struct v9x_ts_src c[4];
} V9X_TS20_VEC;

typedef struct v9x_ts20_gen {
    struct v9x_ts_program *out;
    const struct v9x_ts_ps20_desc *desc;
    v9x_u32 input_reg[V9X_TS_PS20_PARAMS];
    v9x_u32 r[V9X_TS20_TEMPS];
    v9x_u32 oc;
    v9x_u32 temp[V9X_TS20_TEMP_COUNT];
    v9x_u32 constant;           /* the one this instruction reads in place */
    v9x_u32 od;
    v9x_u8 kind[V9X_TS20_SAMPLERS]; /* V9X_TS20_SAMPLER_*, 0 for none */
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
        vec->c[c].reg = (v9x_u8)reg;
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
                /* c0 to c31 are two lines, locked together; the fog
                 * colour's is locked alone. The register is counted from
                 * the first line locked. */
                if (slot->src[s].reg >= V9X_TS_PS20_CONSTS) {
                    line = V9X_TS_PS20_CONSTS / V9X_TS20_LINE;
                    lines = 1u;
                    slot->src[s].reg =
                        (v9x_u8)(slot->src[s].reg - V9X_TS_PS20_CONSTS);
                } else {
                    lines = 2u;
                }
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

/* The register a source is in, offset on (a matrix's rows), or NONE where
 * this step has none for it. A constant's is its place in the table. */
static v9x_u32 v9x_ts20_source_reg(V9X_TS20_GEN *gen, const V9X_SM_REG *src,
                                   v9x_u32 offset)
{
    v9x_u32 index = (v9x_u32)src->index + offset;

    if (src->rel != 0u || (src->mod != V9X_SM_SRC_NONE &&
                           src->mod != V9X_SM_SRC_NEG)) {
        return V9X_TS20_NONE;
    }
    if (src->file == V9X_SM_FILE_TEMP && index < V9X_TS20_TEMPS) {
        return v9x_ts20_take(&gen->r[index], gen->out);
    }
    if (src->file == V9X_SM_FILE_INPUT && index < V9X_TS20_COLORS) {
        return gen->input_reg[V9X_TS_PS20_PARAM_COLOR + index];
    }
    if (src->file == V9X_SM_FILE_TEXTURE && index < V9X_TS20_TEXCOORDS) {
        return gen->input_reg[V9X_TS_PS20_PARAM_TEXTURE + index];
    }
    if (src->file == V9X_SM_FILE_CONST && index < V9X_TS_PS20_CONSTS) {
        return V9X_TS_PS20_CONST + index;
    }
    return V9X_TS20_NONE;
}

/* Source n of an instruction as an operand, row registers on. The first
 * constant an instruction reads is read in place, and any other through
 * SOURCE + n. */
static void v9x_ts20_source_at(V9X_TS20_GEN *gen, const V9X_SM_REG *src,
                               v9x_u32 n, v9x_u32 row, V9X_TS20_VEC *vec)
{
    v9x_u32 reg = v9x_ts20_source_reg(gen, src, row);
    v9x_u32 temp;

    if (reg == V9X_TS20_NONE) {
        gen->unsupported = 1ul;
        v9x_ts20_value(vec, V9X_TS_SRC_ZERO, 0u);
        return;
    }
    v9x_ts20_reg(vec, src->file == V9X_SM_FILE_CONST ? V9X_TS_SRC_CONST
                                                     : V9X_TS_SRC_GPR,
                 reg, src->swizzle);
    if (src->mod == V9X_SM_SRC_NEG) {
        v9x_ts20_negate(vec);
    }
    if (src->file != V9X_SM_FILE_CONST) {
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
    if (dst->rel != 0u || dst->shift != 0u) {
        return V9X_TS20_NONE;
    }
    if (dst->file == V9X_SM_FILE_TEMP && dst->index < V9X_TS20_TEMPS) {
        return v9x_ts20_take(&gen->r[dst->index], gen->out);
    }
    if (dst->file == V9X_SM_FILE_COLOROUT && dst->index == 0u) {
        return v9x_ts20_take(&gen->oc, gen->out);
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
    v9x_u32 row;

    v9x_ts20_source_at(gen, &inst->src[0], 0u, 0u, &a);
    for (row = 0u; row < rows; ++row) {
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

static void v9x_ts20_arithmetic(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    V9X_TS20_VEC s[3];
    V9X_TS20_VEC x;
    V9X_TS20_VEC y;
    v9x_u32 mask = inst->dst.mask;
    v9x_u32 clamp = (inst->dst.mod & V9X_SM_DST_SAT) != 0u;
    v9x_u32 dst = v9x_ts20_destination(gen, &inst->dst);
    v9x_u32 columns;
    v9x_u32 work;
    v9x_u32 n;

    if (dst == V9X_TS20_NONE) {
        gen->unsupported = 1ul;
        return;
    }
    if (mask == 0u) {
        return;
    }
    gen->constant = V9X_TS20_NONE;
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

/* ---- Lookups ---------------------------------------------------------- */

/* The texture clause the next lookup, of R(src), goes in. A lookup does not
 * see what another in its clause returned, so one that reads such a register
 * starts a new clause. */
static struct v9x_ts_clause *v9x_ts20_fetch_clause(V9X_TS20_GEN *gen,
                                                   v9x_u32 src)
{
    struct v9x_ts_program *out = gen->out;
    struct v9x_ts_clause *clause;
    v9x_u32 i;

    if (out->clause_count != 0ul) {
        clause = &out->clause[out->clause_count - 1ul];
        if (clause->type == V9X_TS_CLAUSE_TEXTURE &&
            clause->count < V9X_TS20_CLAUSE_FETCHES) {
            for (i = 0ul; i < clause->count; ++i) {
                if (out->fetch[clause->first + i].dst == src) {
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

/* texld, texldp and texldb. */
static void v9x_ts20_texld(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    struct v9x_ts_program *out = gen->out;
    struct v9x_ts_clause *clause;
    struct v9x_ts_fetch *fetch;
    V9X_TS20_VEC value;
    V9X_TS20_VEC one;
    V9X_TS20_VEC at;
    const V9X_SM_REG *coord = &inst->src[0];
    v9x_u32 sampler = inst->src[1].index;
    v9x_u32 clamp = (inst->dst.mod & V9X_SM_DST_SAT) != 0u;
    v9x_u32 biased = inst->control == V9X_TS20_BIAS;
    v9x_u32 dst = v9x_ts20_destination(gen, &inst->dst);
    v9x_u32 kind;
    v9x_u32 src;
    v9x_u32 into;

    if (dst == V9X_TS20_NONE || inst->control > V9X_TS20_BIAS ||
        inst->sources != 2u || inst->src[1].swizzle != V9X_TS20_XYZW ||
        coord->file == V9X_SM_FILE_CONST || sampler >= V9X_TS20_SAMPLERS) {
        gen->unsupported = 1ul;
        return;
    }
    kind = gen->kind[sampler];
    src = v9x_ts20_source_reg(gen, coord, 0u);
    if (kind < V9X_TS20_SAMPLER_2D || kind > V9X_TS20_SAMPLER_VOLUME ||
        src == V9X_TS20_NONE || coord->mod != V9X_SM_SRC_NONE) {
        gen->unsupported = 1ul;
        return;
    }
    if ((gen->desc->unbound & (1ul << sampler)) != 0ul) {
        v9x_ts20_value(&value, V9X_TS_SRC_ZERO, 0u);
        v9x_ts20_value(&one, V9X_TS_SRC_ONE, 0u);
        value.c[3] = one.c[3];
        v9x_ts20_op(gen, V9X_TS_OP_MOV, dst, inst->dst.mask, &value, 0, 0);
        return;
    }

    v9x_ts20_reg(&at, V9X_TS_SRC_GPR, src, coord->swizzle);
    if (inst->control == V9X_TS20_PROJECT) {
        v9x_ts20_project(gen, &at);
    }
    if (kind == V9X_TS20_SAMPLER_CUBE) {
        v9x_ts20_cube(gen, &at, biased);
    }
    src = at.c[0].reg;

    /* The lookup writes four channels, unclamped; anything less is moved. */
    into = clamp == 0u && inst->dst.mask == V9X_TS20_ALL
               ? dst : v9x_ts20_temp(gen, V9X_TS20_TEMP_WORK);
    clause = v9x_ts20_fetch_clause(gen, src);
    if (clause == 0 || out->fetch_count == V9X_TS_FETCHES_MAX) {
        gen->overflow = 1ul;
        return;
    }
    ++clause->count;
    ++clause->length;
    fetch = &out->fetch[out->fetch_count++];
    fetch->unit = (v9x_u8)sampler;
    fetch->src = (v9x_u8)src;
    fetch->dst = (v9x_u8)into;
    fetch->bias = (v9x_u8)biased;
    fetch->normalised = kind == V9X_TS20_SAMPLER_CUBE ? 0xfu :
                        kind == V9X_TS20_SAMPLER_VOLUME ? 0x7u : 0x3u;
    fetch->sel[0] = at.c[0].chan;
    fetch->sel[1] = at.c[1].chan;
    fetch->sel[2] = kind == V9X_TS20_SAMPLER_2D ? V9X_TS_SEL_ZERO
                                                : at.c[2].chan;
    fetch->sel[3] = biased != 0u || kind == V9X_TS20_SAMPLER_CUBE
                        ? at.c[3].chan : V9X_TS_SEL_ZERO;
    if (into != dst) {
        v9x_ts20_reg(&value, V9X_TS_SRC_GPR, into, V9X_TS20_XYZW);
        v9x_ts20_group(gen, V9X_TS_OP_MOV, dst, inst->dst.mask, &value, 0, 0,
                       clamp, 0ul);
    }
}

/* texkill: its register's x, y and z as they are now, into the least so far.
 * The kill itself waits for the end (v9x_ts20_kill): a killed pixel's results
 * are not used, so when it goes does not matter. */
static void v9x_ts20_texkill(V9X_TS20_GEN *gen, const V9X_SM_INST *inst)
{
    V9X_TS20_VEC x;
    V9X_TS20_VEC least;
    v9x_u32 first = gen->temp[V9X_TS20_TEMP_KILL] == V9X_TS20_NONE;
    v9x_u32 reg = v9x_ts20_source_reg(gen, &inst->dst, 0u);
    v9x_u32 kill = v9x_ts20_temp(gen, V9X_TS20_TEMP_KILL);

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

/* ---- The whole program ------------------------------------------------ */

/* dcl, def, defi and defb: nothing to run. */
static int v9x_ts20_is_declaration(v9x_u32 op)
{
    return op == V9X_SM_OP_NOP || op == V9X_SM_OP_DCL || op == V9X_SM_OP_DEF ||
           op == V9X_SM_OP_DEFI || op == V9X_SM_OP_DEFB;
}

/* The inputs the program reads, in V9X_TS_PS20_PARAM_* order, a register
 * each, and what each sampler is declared. The hardware wants one input at
 * least. */
static void v9x_ts20_inputs(V9X_TS20_GEN *gen, const V9X_SM_PROGRAM *program)
{
    struct v9x_ts_program *out = gen->out;
    v9x_u32 read = 0ul;
    v9x_u32 i;
    v9x_u32 s;

    if (gen->desc->fog != 0ul) {
        read |= 1ul << V9X_TS_PS20_PARAM_FOG;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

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

            if (src->file == V9X_SM_FILE_INPUT &&
                src->index < V9X_TS20_COLORS) {
                read |= 1ul << (V9X_TS_PS20_PARAM_COLOR + src->index);
            } else if (src->file == V9X_SM_FILE_TEXTURE &&
                       src->index < V9X_TS20_TEXCOORDS) {
                read |= 1ul << (V9X_TS_PS20_PARAM_TEXTURE + src->index);
            }
        }
        /* texkill's register is written as a destination. */
        if (inst->op == V9X_SM_OP_TEXKILL &&
            inst->dst.file == V9X_SM_FILE_TEXTURE &&
            inst->dst.index < V9X_TS20_TEXCOORDS) {
            read |= 1ul << (V9X_TS_PS20_PARAM_TEXTURE + inst->dst.index);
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
}

/*
 * The registers read before all of what they are read for was written start
 * at zero, as the interpreter's do; and oC0, if the program leaves some of
 * it. Direct3D refuses such a program, so this costs a valid one nothing.
 * Each source is taken to read all its swizzle names, which can clear a
 * register for no need but never misses one.
 */
static void v9x_ts20_clear(V9X_TS20_GEN *gen, const V9X_SM_PROGRAM *program)
{
    V9X_TS20_VEC zero;
    v9x_u32 written[V9X_TS20_TEMPS];
    v9x_u32 clear = 0ul;
    v9x_u32 colour = 0ul;
    v9x_u32 columns;
    v9x_u32 rows;
    v9x_u32 mask;
    v9x_u32 i;
    v9x_u32 s;
    v9x_u32 n;

    for (i = 0ul; i < V9X_TS20_TEMPS; ++i) {
        written[i] = 0ul;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (v9x_ts20_is_declaration(inst->op)) {
            continue;
        }
        if (inst->op == V9X_SM_OP_TEXKILL) {
            if (inst->dst.file == V9X_SM_FILE_TEMP &&
                inst->dst.index < V9X_TS20_TEMPS &&
                (V9X_TS20_RGB & ~written[inst->dst.index]) != 0ul) {
                clear |= 1ul << inst->dst.index;
            }
            continue;
        }
        rows = v9x_ts20_matrix(inst->op, &columns);
        for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
            if (inst->src[s].file != V9X_SM_FILE_TEMP) {
                continue;
            }
            mask = 0ul;
            for (n = 0ul; n < 4ul; ++n) {
                mask |= 1ul << ((inst->src[s].swizzle >> (2ul * n)) & 3ul);
            }
            for (n = 0ul; n == 0ul || (s == 1ul && n < rows); ++n) {
                if (inst->src[s].index + n < V9X_TS20_TEMPS &&
                    (mask & ~written[inst->src[s].index + n]) != 0ul) {
                    clear |= 1ul << (inst->src[s].index + n);
                }
            }
        }
        if (inst->dst.file == V9X_SM_FILE_TEMP &&
            inst->dst.index < V9X_TS20_TEMPS) {
            written[inst->dst.index] |= inst->dst.mask;
        } else if (inst->dst.file == V9X_SM_FILE_COLOROUT) {
            colour |= inst->dst.mask;
        }
    }

    v9x_ts20_value(&zero, V9X_TS_SRC_ZERO, 0u);
    for (i = 0ul; i < V9X_TS20_TEMPS; ++i) {
        if ((clear & (1ul << i)) != 0ul) {
            v9x_ts20_op(gen, V9X_TS_OP_MOV,
                        v9x_ts20_take(&gen->r[i], gen->out), V9X_TS20_ALL,
                        &zero, 0, 0);
        }
    }
    if (colour != V9X_TS20_ALL) {
        v9x_ts20_op(gen, V9X_TS_OP_MOV, v9x_ts20_take(&gen->oc, gen->out),
                    V9X_TS20_ALL, &zero, 0, 0);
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
    v9x_ts20_reg(&fog, V9X_TS_SRC_CONST, V9X_TS_PS20_FOG, V9X_TS20_XYZW);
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
    if (program->pixel == 0ul || program->major != 2ul ||
        program->minor != 0ul) {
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
    gen.unsupported = 0ul;
    gen.overflow = 0ul;
    for (i = 0ul; i < V9X_TS20_TEMPS; ++i) {
        gen.r[i] = V9X_TS20_NONE;
    }
    for (i = 0ul; i < V9X_TS20_TEMP_COUNT; ++i) {
        gen.temp[i] = V9X_TS20_NONE;
    }
    out->slot_count = 0ul;
    out->fetch_count = 0ul;
    out->clause_count = 0ul;
    out->kills = 0ul;
    v9x_ts20_inputs(&gen, program);
    v9x_ts20_clear(&gen, program);

    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (v9x_ts20_is_declaration(inst->op)) {
            continue;
        }
        if ((inst->flags & (V9X_SM_INST_PREDICATED |
                            V9X_SM_INST_COISSUE)) != 0u) {
            gen.unsupported = 1ul;
        } else if (inst->op == V9X_SM_OP_TEX) {
            v9x_ts20_texld(&gen, inst);
        } else if (inst->op == V9X_SM_OP_TEXKILL) {
            v9x_ts20_texkill(&gen, inst);
        } else {
            v9x_ts20_arithmetic(&gen, inst);
        }
    }
    if (desc->fog != 0ul && gen.oc != V9X_TS20_NONE) {
        v9x_ts20_fog(&gen);
    }
    if (gen.temp[V9X_TS20_TEMP_KILL] != V9X_TS20_NONE) {
        v9x_ts20_kill(&gen);
    }
    out->colour = gen.oc;
    out->depth = gen.od;        /* NONE is V9X_TS_NO_DEPTH */

    if (gen.unsupported != 0ul || gen.oc == V9X_TS20_NONE) {
        return V9X_STATUS_UNSUPPORTED;
    }
    return gen.overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY
                               : V9X_STATUS_OK;
}

/* ---- The constant table ----------------------------------------------- */

static v9x_u32 v9x_ts20_float_bits(float value)
{
    v9x_u32 *bits = (v9x_u32 *)&value;

    return *bits;
}

void v9x_ts_ps20_constants(const V9X_SM_PROGRAM *program,
                           const float (*c)[4], v9x_u32 c_count,
                           v9x_u32 table[V9X_TS_PS20_TABLE_DWORDS])
{
    v9x_u32 at;
    v9x_u32 k;
    v9x_u32 i;

    for (k = 0ul; k < V9X_TS_PS20_CONSTS; ++k) {
        at = (V9X_TS_PS20_CONST + k) * 4ul;
        for (i = 0ul; i < 4ul; ++i) {
            table[at + i] = c != 0 && k < c_count
                                ? v9x_ts20_float_bits(c[k][i]) : 0ul;
        }
    }
    for (k = 0ul; k < program->count; ++k) {
        const V9X_SM_INST *inst = &program->inst[k];

        if (inst->op == V9X_SM_OP_DEF &&
            inst->dst.index < V9X_TS_PS20_CONSTS) {
            at = (V9X_TS_PS20_CONST + inst->dst.index) * 4ul;
            for (i = 0ul; i < 4ul; ++i) {
                table[at + i] = inst->imm[i];
            }
        }
    }
}
