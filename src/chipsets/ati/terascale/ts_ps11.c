/*
 * Pixel shaders 1.0 and 1.1 as a list of TeraScale groups and clauses. See
 * velocity9x\ts_ps11.h for the list and what it keeps to.
 *
 * The rules are the reference interpreter's (d3d_ps11_ref.c), as the GCN,
 * Gen3, Haswell and Tesla translators keep them: every arithmetic result
 * shifted, then saturated or held to [-1, 1]; a co-issued pair reads its
 * sources before either writes; registers read before they are written read
 * zero.
 *
 * An instruction is computed into a register of its own and written to its
 * destination by its last group, so a destination that is also a source,
 * and a co-issued pair, both read what was there before. A source with a
 * modifier other than a negation takes a group and a register first; so
 * does a second constant, which the group could not fetch beside the
 * first. The result is longer than AMD's compiler would make it, and never
 * needs a search for a legal arrangement of read ports.
 *
 * The shift is the output scale, which a three-source instruction does not
 * have, so MULADD and CNDGT results take it in a move afterwards.
 *
 * Registers, in the order they are taken: the inputs, r0 and r1, then each
 * t register and temporary when it is first needed.
 */
#include "velocity9x/ts_ps11.h"

#define V9X_TS_PS11_STAGES  4u
#define V9X_TS_PS11_NONE    0xffffffffu
#define V9X_TS_MASK_ALL     0xfu
#define V9X_TS_MASK_RGB     0x7u
#define V9X_TS_1_5          0x3fc00000ul    /* 1.5f */

/* Temporaries. */
#define V9X_TS_TEMP_RESULT  0u
#define V9X_TS_TEMP_RESULT2 1u      /* a co-issued second instruction's */
#define V9X_TS_TEMP_SOURCE  2u      /* three: a modified source each */
#define V9X_TS_TEMP_ADDRESS 5u      /* a lookup's coordinates */
#define V9X_TS_TEMP_DOTS    6u      /* the texm3x3 rows' products */
#define V9X_TS_TEMP_EYE     7u      /* texm3x3vspec's eye vector */
#define V9X_TS_TEMP_WORK    8u      /* scalars */
#define V9X_TS_TEMP_KILL    9u
#define V9X_TS_TEMP_COUNT   10u

/* One operand: a source for each of the four slots. */
typedef struct v9x_ts_vec {
    struct v9x_ts_src c[4];
} V9X_TS_VEC;

typedef struct v9x_ts_gen {
    struct v9x_ts_program *out;
    const V9X_PS11_PROGRAM *program;
    const struct v9x_ts_ps11_desc *desc;
    v9x_u32 input_reg[V9X_TS_PS11_INPUTS];
    v9x_u32 r;                          /* r0; r1 follows */
    v9x_u32 t[V9X_TS_PS11_STAGES];
    v9x_u32 temp[V9X_TS_TEMP_COUNT];
    v9x_u32 pads;                       /* texm3x3 rows already in DOTS */
    v9x_u32 kill_stages;
    v9x_u32 unsupported;
    v9x_u32 overflow;
} V9X_TS_GEN;

/* ---- Registers and operands ----------------------------------------- */

static v9x_u32 v9x_ts_take(v9x_u32 *reg, struct v9x_ts_program *out)
{
    if (*reg == V9X_TS_PS11_NONE) {
        *reg = out->gprs++;
    }
    return *reg;
}

static v9x_u32 v9x_ts_temp(V9X_TS_GEN *gen, v9x_u32 which)
{
    return v9x_ts_take(&gen->temp[which], gen->out);
}

static v9x_u32 v9x_ts_stage(V9X_TS_GEN *gen, v9x_u32 stage)
{
    return v9x_ts_take(&gen->t[stage], gen->out);
}

/* The same value in all four slots: V9X_TS_SRC_ZERO, _ONE, _HALF or
 * _LITERAL. */
static void v9x_ts_value(V9X_TS_VEC *vec, v9x_u32 kind, v9x_u32 neg)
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
#define V9X_TS_XYZW 0xe4u
#define V9X_TS_XXXX 0x00u
#define V9X_TS_YYYY 0x55u
#define V9X_TS_ZZZZ 0xaau
#define V9X_TS_WWWW 0xffu
static void v9x_ts_reg(V9X_TS_VEC *vec, v9x_u32 kind, v9x_u32 reg,
                       v9x_u32 swizzle)
{
    v9x_u32 c;

    v9x_ts_value(vec, kind, 0u);
    for (c = 0u; c < 4u; ++c) {
        vec->c[c].reg = (v9x_u8)reg;
        vec->c[c].chan = (v9x_u8)((swizzle >> (2u * c)) & 3u);
    }
}

static void v9x_ts_gpr(V9X_TS_VEC *vec, v9x_u32 reg, v9x_u32 swizzle)
{
    v9x_ts_reg(vec, V9X_TS_SRC_GPR, reg, swizzle);
}

static void v9x_ts_negate(V9X_TS_VEC *vec)
{
    v9x_u32 c;

    for (c = 0u; c < 4u; ++c) {
        vec->c[c].neg ^= 1u;
    }
}

/* ---- Groups --------------------------------------------------------- */

/* The clause the next group goes in: the last one, if it is of this type
 * and has room, else a new one. */
static struct v9x_ts_clause *v9x_ts_clause_for(V9X_TS_GEN *gen, v9x_u32 type,
                                               v9x_u32 first, v9x_u32 length)
{
    struct v9x_ts_program *out = gen->out;
    struct v9x_ts_clause *clause;

    if (out->clause_count != 0ul) {
        clause = &out->clause[out->clause_count - 1ul];
        if (clause->type == type &&
            clause->length + length <= V9X_TS_CLAUSE_SLOTS) {
            return clause;
        }
    }
    if (out->clause_count == V9X_TS_CLAUSES_MAX) {
        gen->overflow = 1ul;
        return 0;
    }
    clause = &out->clause[out->clause_count++];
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
 * mask, into dst. DOT4 and CUBE fill all four slots and write only mask's; a
 * kill writes nothing.
 */
static void v9x_ts_group(V9X_TS_GEN *gen, v9x_u32 op, v9x_u32 dst,
                         v9x_u32 mask, const V9X_TS_VEC *a,
                         const V9X_TS_VEC *b, const V9X_TS_VEC *c,
                         v9x_u32 scale, v9x_u32 clamp, v9x_u32 literal)
{
    struct v9x_ts_program *out = gen->out;
    struct v9x_ts_clause *clause;
    struct v9x_ts_slot *slot = 0;
    const V9X_TS_VEC *vec[3];
    V9X_TS_VEC zero;
    v9x_u32 first = out->slot_count;
    v9x_u32 fill = op == V9X_TS_OP_DOT4 || op == V9X_TS_OP_CUBE
                       ? V9X_TS_MASK_ALL : mask;
    v9x_u32 constants = 0u;
    v9x_u32 literals = 0u;
    v9x_u32 chan;
    v9x_u32 s;

    if (first + 4ul > V9X_TS_SLOTS_MAX) {
        gen->overflow = 1ul;
        return;
    }
    v9x_ts_value(&zero, V9X_TS_SRC_ZERO, 0u);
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
        slot->write = (v9x_u8)(op != V9X_TS_OP_KILLGT &&
                               (mask & (1u << chan)) != 0u);
        slot->scale = (v9x_u8)scale;
        slot->clamp = (v9x_u8)clamp;
        slot->last = 0u;
        slot->literal = literal;
        for (s = 0u; s < 3u; ++s) {
            slot->src[s] = vec[s]->c[chan];
            constants |= slot->src[s].kind == V9X_TS_SRC_CONST;
            literals |= slot->src[s].kind == V9X_TS_SRC_LITERAL;
        }
    }
    if (slot == 0) {
        return;
    }
    slot->last = 1u;

    clause = v9x_ts_clause_for(gen, V9X_TS_CLAUSE_ALU, first,
                               out->slot_count - first + literals);
    if (clause == 0) {
        return;
    }
    clause->constants |= (v9x_u8)constants;
    clause->count = (v9x_u16)(clause->count + out->slot_count - first);
    clause->length = (v9x_u16)(clause->length + out->slot_count - first +
                               literals);
}

/* The plain case: no scale, clamp or literal. */
static void v9x_ts_op(V9X_TS_GEN *gen, v9x_u32 op, v9x_u32 dst, v9x_u32 mask,
                      const V9X_TS_VEC *a, const V9X_TS_VEC *b,
                      const V9X_TS_VEC *c)
{
    v9x_ts_group(gen, op, dst, mask, a, b, c, V9X_TS_SCALE_NONE, 0u, 0ul);
}

/* R(work).chan = 1 / R(reg).(from), or of its magnitude. */
static void v9x_ts_reciprocal(V9X_TS_GEN *gen, v9x_u32 chan, v9x_u32 reg,
                              v9x_u32 from, v9x_u32 magnitude)
{
    V9X_TS_VEC x;
    v9x_u32 c;

    v9x_ts_gpr(&x, reg, V9X_TS_YYYY * from);
    for (c = 0u; c < 4u; ++c) {
        x.c[c].abs = (v9x_u8)magnitude;
    }
    v9x_ts_op(gen, V9X_TS_OP_RECIP, v9x_ts_temp(gen, V9X_TS_TEMP_WORK),
              1u << chan, &x, 0, 0);
}

/* ---- Arithmetic ------------------------------------------------------ */

/* Source n of an instruction as an operand of the channels in mask, its
 * modifier applied. *constants counts the constants the group already
 * reads: a second goes through a register. */
static void v9x_ts_source(V9X_TS_GEN *gen, const V9X_PS11_SRC *src, v9x_u32 n,
                          v9x_u32 mask, v9x_u32 *constants, V9X_TS_VEC *vec)
{
    V9X_TS_VEC offset;
    v9x_u32 op = V9X_TS_OP_ADD;
    v9x_u32 scale = V9X_TS_SCALE_NONE;
    v9x_u32 temp;

    switch (src->file) {
    case V9X_PS11_FILE_TEMP:
        v9x_ts_gpr(vec, gen->r + src->reg, src->swizzle);
        break;
    case V9X_PS11_FILE_INPUT:
        v9x_ts_gpr(vec, gen->input_reg[src->reg], src->swizzle);
        break;
    case V9X_PS11_FILE_CONST:
        v9x_ts_reg(vec, V9X_TS_SRC_CONST, V9X_TS_PS11_CONST + src->reg,
                   src->swizzle);
        break;
    default:
        v9x_ts_gpr(vec, gen->t[src->reg], src->swizzle);
        break;
    }

    /* 2 x - 1 is (x - 0.5) doubled, which needs no literal. */
    switch (src->mod) {
    case V9X_PS11_SRC_BIAS:
    case V9X_PS11_SRC_SIGN:
        v9x_ts_value(&offset, V9X_TS_SRC_HALF, 1u);
        break;
    case V9X_PS11_SRC_BIASNEG:
    case V9X_PS11_SRC_SIGNNEG:
        v9x_ts_negate(vec);
        v9x_ts_value(&offset, V9X_TS_SRC_HALF, 0u);
        break;
    case V9X_PS11_SRC_COMP:
        v9x_ts_negate(vec);
        v9x_ts_value(&offset, V9X_TS_SRC_ONE, 0u);
        break;
    default:
        if (src->mod == V9X_PS11_SRC_NEG) {
            v9x_ts_negate(vec);
        }
        if (src->file != V9X_PS11_FILE_CONST || (*constants)++ == 0ul) {
            return;
        }
        op = V9X_TS_OP_MOV;
        break;
    }
    if (src->mod == V9X_PS11_SRC_SIGN || src->mod == V9X_PS11_SRC_SIGNNEG) {
        scale = V9X_TS_SCALE_MUL2;
    }
    temp = v9x_ts_temp(gen, V9X_TS_TEMP_SOURCE + n);
    v9x_ts_group(gen, op, temp, mask, vec,
                 op == V9X_TS_OP_MOV ? 0 : &offset, 0, scale, 0u, 0ul);
    v9x_ts_gpr(vec, temp, V9X_TS_XYZW);
}

/*
 * An arithmetic instruction into the temporary `result`, shifted and, for
 * _sat, clamped to [0, 1]; or held above -1, v9x_ts_finish doing the rest.
 */
static void v9x_ts_arithmetic(V9X_TS_GEN *gen, const V9X_PS11_INST *inst,
                              v9x_u32 result)
{
    V9X_TS_VEC s[3];
    V9X_TS_VEC x;
    V9X_TS_VEC one;
    v9x_u32 constants = 0ul;
    v9x_u32 mask = inst->dst_mask;
    v9x_u32 reads = inst->op == V9X_PS11_DP3 ? V9X_TS_MASK_RGB : mask;
    v9x_u32 scale = inst->shift == 1l ? V9X_TS_SCALE_MUL2 :
                    inst->shift == 2l ? V9X_TS_SCALE_MUL4 :
                    inst->shift == -1l ? V9X_TS_SCALE_DIV2 :
                                         V9X_TS_SCALE_NONE;
    v9x_u32 clamp = inst->saturate != 0u;
    v9x_u32 three = V9X_TS_OP_MULADD;
    v9x_u32 n;

    result = v9x_ts_temp(gen, result);
    for (n = 0u; n < inst->sources && n < 3u; ++n) {
        v9x_ts_source(gen, &inst->src[n], n, reads, &constants, &s[n]);
    }
    v9x_ts_gpr(&x, result, V9X_TS_XYZW);

    switch (inst->op) {
    case V9X_PS11_ADD:
    case V9X_PS11_SUB:
        if (inst->op == V9X_PS11_SUB) {
            v9x_ts_negate(&s[1]);
        }
        v9x_ts_group(gen, V9X_TS_OP_ADD, result, mask, &s[0], &s[1], 0, scale,
                     clamp, 0ul);
        break;
    case V9X_PS11_MUL:
        v9x_ts_group(gen, V9X_TS_OP_MUL, result, mask, &s[0], &s[1], 0, scale,
                     clamp, 0ul);
        break;
    case V9X_PS11_DP3:
        /* The fourth product is zero times zero. */
        v9x_ts_value(&one, V9X_TS_SRC_ZERO, 0u);
        s[0].c[3] = one.c[3];
        s[1].c[3] = one.c[3];
        v9x_ts_group(gen, V9X_TS_OP_DOT4, result, mask, &s[0], &s[1], 0,
                     scale, clamp, 0ul);
        break;
    case V9X_PS11_MAD:
    case V9X_PS11_LRP:
    case V9X_PS11_CND:
        if (inst->op == V9X_PS11_LRP) {
            /* a b + (1 - a) c, as the interpreter adds it up. */
            v9x_ts_negate(&s[0]);
            v9x_ts_value(&one, V9X_TS_SRC_ONE, 0u);
            v9x_ts_op(gen, V9X_TS_OP_ADD, result, mask, &s[0], &one, 0);
            v9x_ts_negate(&s[0]);
            v9x_ts_op(gen, V9X_TS_OP_MUL, result, mask, &x, &s[2], 0);
            s[2] = x;
        } else if (inst->op == V9X_PS11_CND) {
            v9x_ts_value(&one, V9X_TS_SRC_HALF, 1u);
            v9x_ts_op(gen, V9X_TS_OP_ADD, result, mask, &s[0], &one, 0);
            s[0] = x;
            three = V9X_TS_OP_CNDGT;
        }
        if (scale == V9X_TS_SCALE_NONE) {
            v9x_ts_group(gen, three, result, mask, &s[0], &s[1], &s[2],
                         V9X_TS_SCALE_NONE, clamp, 0ul);
        } else {
            v9x_ts_op(gen, three, result, mask, &s[0], &s[1], &s[2]);
            v9x_ts_group(gen, V9X_TS_OP_MOV, result, mask, &x, 0, 0, scale,
                         clamp, 0ul);
        }
        break;
    default:
        v9x_ts_group(gen, V9X_TS_OP_MOV, result, mask, &s[0], 0, 0, scale,
                     clamp, 0ul);
        break;
    }
    if (clamp == 0u) {
        v9x_ts_value(&one, V9X_TS_SRC_ONE, 1u);
        v9x_ts_op(gen, V9X_TS_OP_MAX, result, mask, &x, &one, 0);
    }
}

/* The result to its destination, held to 1 if nothing clamped it. */
static void v9x_ts_finish(V9X_TS_GEN *gen, const V9X_PS11_INST *inst,
                          v9x_u32 result)
{
    V9X_TS_VEC x;
    V9X_TS_VEC one;
    v9x_u32 dst = inst->dst_file == V9X_PS11_FILE_TEMP
                      ? gen->r + inst->dst_reg
                      : v9x_ts_stage(gen, inst->dst_reg);

    v9x_ts_gpr(&x, v9x_ts_temp(gen, result), V9X_TS_XYZW);
    v9x_ts_value(&one, V9X_TS_SRC_ONE, 0u);
    v9x_ts_op(gen, inst->saturate != 0u ? V9X_TS_OP_MOV : V9X_TS_OP_MIN, dst,
              inst->dst_mask, &x, inst->saturate != 0u ? 0 : &one, 0);
}

/* ---- Texture instructions -------------------------------------------- */

static v9x_u32 v9x_ts_coords(const V9X_TS_GEN *gen, v9x_u32 stage)
{
    return gen->input_reg[V9X_TS_PARAM_COORDS + stage];
}

/* The register with stage's u and v in x and y: its coordinates, or when it
 * is projected those over w, in ADDRESS. */
static v9x_u32 v9x_ts_uv(V9X_TS_GEN *gen, v9x_u32 stage)
{
    V9X_TS_VEC tc;
    V9X_TS_VEC over;
    v9x_u32 address;

    if ((gen->desc->projected & (1ul << stage)) == 0ul) {
        return v9x_ts_coords(gen, stage);
    }
    v9x_ts_reciprocal(gen, 0u, v9x_ts_coords(gen, stage), 3u, 0u);
    address = v9x_ts_temp(gen, V9X_TS_TEMP_ADDRESS);
    v9x_ts_gpr(&tc, v9x_ts_coords(gen, stage), V9X_TS_XYZW);
    v9x_ts_gpr(&over, v9x_ts_temp(gen, V9X_TS_TEMP_WORK), V9X_TS_XXXX);
    v9x_ts_op(gen, V9X_TS_OP_MUL, address, 0x3u, &tc, &over, 0);
    return address;
}

/*
 * The direction in R(reg).xyz as a cube lookup's coordinates, in ADDRESS:
 * CUBE on zzxy and yxzz gives T, S, twice the major axis and the face
 * (AMD's manual, page 9-75); then T and S over the axis's magnitude, plus
 * 1.5 (LLVM's llvm.r600.cube.ll).
 */
static v9x_u32 v9x_ts_cube(V9X_TS_GEN *gen, v9x_u32 reg)
{
    V9X_TS_VEC a;
    V9X_TS_VEC b;
    V9X_TS_VEC c;
    v9x_u32 address = v9x_ts_temp(gen, V9X_TS_TEMP_ADDRESS);

    v9x_ts_gpr(&a, reg, 0x4au);             /* z z x y */
    v9x_ts_gpr(&b, reg, 0xa1u);             /* y x z z */
    v9x_ts_op(gen, V9X_TS_OP_CUBE, address, V9X_TS_MASK_ALL, &a, &b, 0);
    v9x_ts_reciprocal(gen, 0u, address, 2u, 1u);
    v9x_ts_gpr(&a, address, V9X_TS_XYZW);
    v9x_ts_gpr(&b, v9x_ts_temp(gen, V9X_TS_TEMP_WORK), V9X_TS_XXXX);
    v9x_ts_value(&c, V9X_TS_SRC_LITERAL, 0u);
    v9x_ts_group(gen, V9X_TS_OP_MULADD, address, 0x3u, &a, &b, &c,
                 V9X_TS_SCALE_NONE, 0u, V9X_TS_1_5);
    return address;
}

/* Look stage up at R(reg), count coordinates (2 or 3), into its t. */
static void v9x_ts_lookup(V9X_TS_GEN *gen, v9x_u32 stage, v9x_u32 reg,
                          v9x_u32 count)
{
    struct v9x_ts_program *out = gen->out;
    struct v9x_ts_clause *clause;
    struct v9x_ts_fetch *fetch;
    V9X_TS_VEC empty;
    V9X_TS_VEC one;
    v9x_u32 t = v9x_ts_stage(gen, stage);
    v9x_u32 cube = (gen->desc->cube & (1ul << stage)) != 0ul;

    if ((gen->desc->unbound & (1ul << stage)) != 0ul) {
        v9x_ts_value(&empty, V9X_TS_SRC_ZERO, 0u);
        v9x_ts_value(&one, V9X_TS_SRC_ONE, 0u);
        empty.c[3] = one.c[3];
        v9x_ts_op(gen, V9X_TS_OP_MOV, t, V9X_TS_MASK_ALL, &empty, 0, 0);
        return;
    }
    if (cube != 0u) {
        reg = v9x_ts_cube(gen, reg);
    }
    /* Lookups with nothing between them share a clause: a stage's
     * coordinates never come from another in the same one, as that takes
     * arithmetic. */
    clause = v9x_ts_clause_for(gen, V9X_TS_CLAUSE_TEXTURE, out->fetch_count,
                               1u);
    if (clause == 0 || out->fetch_count == V9X_TS_FETCHES_MAX) {
        gen->overflow = 1ul;
        return;
    }
    ++clause->count;
    ++clause->length;
    fetch = &out->fetch[out->fetch_count++];
    fetch->unit = (v9x_u8)stage;
    fetch->src = (v9x_u8)reg;
    fetch->dst = (v9x_u8)t;
    fetch->op = V9X_TS_FETCH_SAMPLE;
    if (cube != 0u) {
        /* S, T, the face, and S again, which nothing reads. */
        fetch->normalised = 0xfu;
        fetch->sel[0] = 1u;
        fetch->sel[1] = 0u;
        fetch->sel[2] = 3u;
        fetch->sel[3] = 1u;
        return;
    }
    fetch->normalised = (v9x_u8)((1u << count) - 1u);
    fetch->sel[0] = 0u;
    fetch->sel[1] = 1u;
    fetch->sel[2] = count == 3u ? 2u : V9X_TS_SEL_ZERO;
    fetch->sel[3] = V9X_TS_SEL_ZERO;
}

/* A dot product of three channels, into R(dst).chan, scaled. */
static void v9x_ts_dot3(V9X_TS_GEN *gen, v9x_u32 dst, v9x_u32 chan,
                        V9X_TS_VEC *a, V9X_TS_VEC *b, v9x_u32 scale)
{
    V9X_TS_VEC zero;

    v9x_ts_value(&zero, V9X_TS_SRC_ZERO, 0u);
    a->c[3] = zero.c[3];
    b->c[3] = zero.c[3];
    v9x_ts_group(gen, V9X_TS_OP_DOT4, dst, 1u << chan, a, b, 0, scale, 0u,
                 0ul);
}

/* A texm3x3 row: the stage's coordinates dot the source, into DOTS. */
static void v9x_ts_row(V9X_TS_GEN *gen, const V9X_PS11_INST *inst,
                       v9x_u32 row)
{
    V9X_TS_VEC tc;
    V9X_TS_VEC n;
    v9x_u32 constants = 0ul;

    v9x_ts_source(gen, &inst->src[0], 0u, V9X_TS_MASK_RGB, &constants, &n);
    v9x_ts_gpr(&tc, v9x_ts_coords(gen, inst->dst_reg), V9X_TS_XYZW);
    v9x_ts_dot3(gen, v9x_ts_temp(gen, V9X_TS_TEMP_DOTS), row, &tc, &n,
                V9X_TS_SCALE_NONE);
}

/* The reflection of the eye vector in the normal N, both of three
 * channels: R = 2 (N.E) / (N.N) N - E, into ADDRESS. */
static v9x_u32 v9x_ts_reflect(V9X_TS_GEN *gen, const V9X_PS11_INST *inst)
{
    V9X_TS_VEC n;
    V9X_TS_VEC n2;
    V9X_TS_VEC e;
    V9X_TS_VEC k;
    V9X_TS_VEC over;
    v9x_u32 stage = inst->dst_reg;
    v9x_u32 dots = v9x_ts_temp(gen, V9X_TS_TEMP_DOTS);
    v9x_u32 work = v9x_ts_temp(gen, V9X_TS_TEMP_WORK);
    v9x_u32 address = v9x_ts_temp(gen, V9X_TS_TEMP_ADDRESS);
    v9x_u32 c;

    if (inst->op == V9X_PS11_TEXM3X3VSPEC) {
        /* The three stages' w, a group each: they are one channel of three
         * registers. */
        v9x_u32 eye = v9x_ts_temp(gen, V9X_TS_TEMP_EYE);

        for (c = 0u; c < 3u; ++c) {
            v9x_ts_gpr(&e, v9x_ts_coords(gen, stage - 2u + c), V9X_TS_WWWW);
            v9x_ts_op(gen, V9X_TS_OP_MOV, eye, 1u << c, &e, 0, 0);
        }
        v9x_ts_gpr(&e, eye, V9X_TS_XYZW);
    } else {
        v9x_ts_reg(&e, V9X_TS_SRC_CONST, V9X_TS_PS11_CONST + inst->src[1].reg,
                   V9X_TS_XYZW);
    }
    v9x_ts_gpr(&n, dots, V9X_TS_XYZW);
    n2 = n;
    k = e;
    v9x_ts_dot3(gen, work, 1u, &n, &k, V9X_TS_SCALE_MUL2);
    n = n2;
    v9x_ts_dot3(gen, work, 2u, &n, &n2, V9X_TS_SCALE_NONE);
    v9x_ts_reciprocal(gen, 0u, work, 2u, 0u);
    v9x_ts_gpr(&k, work, V9X_TS_YYYY);
    v9x_ts_gpr(&over, work, V9X_TS_XXXX);
    v9x_ts_op(gen, V9X_TS_OP_MUL, work, 0x2u, &k, &over, 0);
    v9x_ts_gpr(&n, dots, V9X_TS_XYZW);
    v9x_ts_negate(&e);
    v9x_ts_op(gen, V9X_TS_OP_MULADD, address, V9X_TS_MASK_RGB, &k, &n, &e);
    return address;
}

/* texbem and texbeml: u + m00 du + m10 dv, v + m01 du + m11 dv. */
static void v9x_ts_bump(V9X_TS_GEN *gen, const V9X_PS11_INST *inst)
{
    V9X_TS_VEC source;
    V9X_TS_VEC d;
    V9X_TS_VEC m;
    V9X_TS_VEC uv;
    v9x_u32 constants = 0ul;
    v9x_u32 stage = inst->dst_reg;
    v9x_u32 address;
    v9x_u32 reg;

    if ((gen->desc->cube & (1ul << stage)) != 0ul) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_ts_source(gen, &inst->src[0], 0u, V9X_TS_MASK_RGB, &constants,
                  &source);
    d = source;
    reg = v9x_ts_uv(gen, stage);
    address = v9x_ts_temp(gen, V9X_TS_TEMP_ADDRESS);

    v9x_ts_reg(&m, V9X_TS_SRC_CONST, V9X_TS_PS11_BUMP + stage, V9X_TS_XYZW);
    v9x_ts_gpr(&uv, reg, V9X_TS_XYZW);
    d.c[1] = source.c[0];               /* du in both */
    v9x_ts_op(gen, V9X_TS_OP_MULADD, address, 0x3u, &d, &m, &uv);

    d.c[0] = source.c[1];               /* dv in both */
    d.c[1] = source.c[1];
    v9x_ts_reg(&m, V9X_TS_SRC_CONST, V9X_TS_PS11_BUMP + stage, 0x0eu);
    v9x_ts_gpr(&uv, address, V9X_TS_XYZW);
    v9x_ts_op(gen, V9X_TS_OP_MULADD, address, 0x3u, &d, &m, &uv);
    v9x_ts_lookup(gen, stage, address, 2u);

    if (inst->op == V9X_PS11_TEXBEML) {
        /* Colour, not alpha, times z scale + offset. */
        v9x_u32 work = v9x_ts_temp(gen, V9X_TS_TEMP_WORK);
        v9x_u32 luminance = V9X_TS_PS11_LUMINANCE + stage / 2u;
        v9x_u32 pair = (stage & 1u) * 2u;
        V9X_TS_VEC offset;

        d.c[0] = source.c[2];
        v9x_ts_reg(&m, V9X_TS_SRC_CONST, luminance, pair);
        v9x_ts_reg(&offset, V9X_TS_SRC_CONST, luminance, pair + 1u);
        v9x_ts_op(gen, V9X_TS_OP_MULADD, work, 0x1u, &d, &m, &offset);
        v9x_ts_gpr(&d, v9x_ts_stage(gen, stage), V9X_TS_XYZW);
        v9x_ts_gpr(&m, work, V9X_TS_XXXX);
        v9x_ts_op(gen, V9X_TS_OP_MUL, v9x_ts_stage(gen, stage),
                  V9X_TS_MASK_RGB, &d, &m, 0);
    }
}

static void v9x_ts_texture(V9X_TS_GEN *gen, const V9X_PS11_INST *inst)
{
    V9X_TS_VEC x;
    v9x_u32 stage = inst->dst_reg;

    switch (inst->op) {
    case V9X_PS11_TEX:
        if ((gen->desc->cube & (1ul << stage)) != 0ul) {
            v9x_ts_lookup(gen, stage, v9x_ts_coords(gen, stage), 3u);
        } else if ((gen->desc->unbound & (1ul << stage)) != 0ul) {
            v9x_ts_lookup(gen, stage, 0u, 2u);
        } else {
            v9x_ts_lookup(gen, stage, v9x_ts_uv(gen, stage), 2u);
        }
        return;

    case V9X_PS11_TEXCOORD:
    {
        V9X_TS_VEC one;

        v9x_ts_gpr(&x, v9x_ts_coords(gen, stage), V9X_TS_XYZW);
        v9x_ts_value(&one, V9X_TS_SRC_ONE, 0u);
        x.c[3] = one.c[3];
        v9x_ts_group(gen, V9X_TS_OP_MOV, v9x_ts_stage(gen, stage),
                     V9X_TS_MASK_ALL, &x, 0, 0, V9X_TS_SCALE_NONE, 1u, 0ul);
        return;
    }

    case V9X_PS11_TEXKILL:
        /* From the coordinates as they came, so it can wait. */
        gen->kill_stages |= 1ul << stage;
        return;

    case V9X_PS11_TEXBEM:
    case V9X_PS11_TEXBEML:
        v9x_ts_bump(gen, inst);
        return;

    case V9X_PS11_TEXM3X3PAD:
        v9x_ts_row(gen, inst, gen->pads & 1u);
        ++gen->pads;
        return;

    default:
        v9x_ts_row(gen, inst, 2u);
        gen->pads = 0ul;
        v9x_ts_lookup(gen, stage,
                      inst->op == V9X_PS11_TEXM3X3TEX
                          ? v9x_ts_temp(gen, V9X_TS_TEMP_DOTS)
                          : v9x_ts_reflect(gen, inst), 3u);
        return;
    }
}

/* ---- The whole program ----------------------------------------------- */

/* The inputs the program reads, in V9X_TS_PARAM_* order, a register each.
 * The hardware wants one at least. */
static void v9x_ts_inputs(V9X_TS_GEN *gen)
{
    struct v9x_ts_program *out = gen->out;
    v9x_u32 read = gen->program->inputs & 3ul;
    v9x_u32 i;

    if (gen->desc->fog != 0ul) {
        read |= 1ul << V9X_TS_PARAM_SPECULAR;
    }
    for (i = 0ul; i < gen->program->count; ++i) {
        const V9X_PS11_INST *inst = &gen->program->inst[i];

        if (!V9X_PS11_IS_TEXTURE(inst->op)) {
            continue;
        }
        read |= 1ul << (V9X_TS_PARAM_COORDS + inst->dst_reg);
        if (inst->op == V9X_PS11_TEXM3X3VSPEC) {
            read |= 3ul << (V9X_TS_PARAM_COORDS + inst->dst_reg - 2u);
        }
    }
    if (read == 0ul) {
        read = 1ul << V9X_TS_PARAM_DIFFUSE;
    }
    out->input_count = 0ul;
    for (i = 0ul; i < V9X_TS_PS11_INPUTS; ++i) {
        gen->input_reg[i] = 0ul;
        if ((read & (1ul << i)) != 0ul) {
            gen->input_reg[i] = out->input_count;
            out->input[out->input_count++] = (v9x_u8)i;
        }
    }
    out->gprs = out->input_count;
}

/* r0 and r1 start at zero, and so does a t register an instruction reads
 * that no texture instruction writes. */
static void v9x_ts_clear(V9X_TS_GEN *gen)
{
    V9X_TS_VEC zero;
    v9x_u32 read = 0ul;
    v9x_u32 written = 0ul;
    v9x_u32 i;
    v9x_u32 s;

    v9x_ts_value(&zero, V9X_TS_SRC_ZERO, 0u);
    v9x_ts_op(gen, V9X_TS_OP_MOV, gen->r, V9X_TS_MASK_ALL, &zero, 0, 0);
    v9x_ts_op(gen, V9X_TS_OP_MOV, gen->r + 1u, V9X_TS_MASK_ALL, &zero, 0, 0);
    for (i = 0ul; i < gen->program->count; ++i) {
        const V9X_PS11_INST *inst = &gen->program->inst[i];

        for (s = 0ul; s < inst->sources && s < 3ul; ++s) {
            if (inst->src[s].file == V9X_PS11_FILE_TEXTURE) {
                read |= 1ul << inst->src[s].reg;
            }
        }
        if (V9X_PS11_IS_TEXTURE(inst->op) && inst->op != V9X_PS11_TEXKILL &&
            inst->op != V9X_PS11_TEXM3X3PAD) {
            written |= 1ul << inst->dst_reg;
        }
    }
    for (i = 0ul; i < V9X_TS_PS11_STAGES; ++i) {
        if ((read & ~written & (1ul << i)) != 0ul) {
            v9x_ts_op(gen, V9X_TS_OP_MOV, v9x_ts_stage(gen, i),
                      V9X_TS_MASK_ALL, &zero, 0, 0);
        }
    }
}

/* r0 clamped, then its colour towards the fog colour by v1.w. */
static void v9x_ts_fog(V9X_TS_GEN *gen)
{
    V9X_TS_VEC r0;
    V9X_TS_VEC fog;
    V9X_TS_VEC factor;
    V9X_TS_VEC less;
    v9x_u32 work = v9x_ts_temp(gen, V9X_TS_TEMP_RESULT);

    v9x_ts_gpr(&r0, gen->r, V9X_TS_XYZW);
    v9x_ts_group(gen, V9X_TS_OP_MOV, gen->r, V9X_TS_MASK_ALL, &r0, 0, 0,
                 V9X_TS_SCALE_NONE, 1u, 0ul);
    v9x_ts_reg(&fog, V9X_TS_SRC_CONST, V9X_TS_PS11_FOG, V9X_TS_XYZW);
    less = fog;
    v9x_ts_negate(&less);
    v9x_ts_op(gen, V9X_TS_OP_ADD, work, V9X_TS_MASK_RGB, &r0, &less, 0);
    v9x_ts_gpr(&less, work, V9X_TS_XYZW);
    v9x_ts_gpr(&factor, gen->input_reg[V9X_TS_PARAM_SPECULAR], V9X_TS_WWWW);
    v9x_ts_op(gen, V9X_TS_OP_MULADD, gen->r, V9X_TS_MASK_RGB, &less, &factor,
              &fog);
}

/* texkill: any stage's x, y or z below zero. The least of them all, then
 * the program's one kill. */
static void v9x_ts_kill(V9X_TS_GEN *gen)
{
    V9X_TS_VEC least;
    V9X_TS_VEC x;
    v9x_u32 reg = v9x_ts_temp(gen, V9X_TS_TEMP_KILL);
    v9x_u32 op = V9X_TS_OP_MOV;
    v9x_u32 stage;

    v9x_ts_gpr(&least, reg, V9X_TS_XYZW);
    for (stage = 0u; stage < V9X_TS_PS11_STAGES; ++stage) {
        if ((gen->kill_stages & (1ul << stage)) != 0ul) {
            v9x_ts_gpr(&x, v9x_ts_coords(gen, stage), V9X_TS_XYZW);
            v9x_ts_op(gen, op, reg, V9X_TS_MASK_RGB, &x,
                      op == V9X_TS_OP_MOV ? 0 : &least, 0);
            op = V9X_TS_OP_MIN;
        }
    }
    v9x_ts_gpr(&x, reg, V9X_TS_YYYY);
    v9x_ts_op(gen, V9X_TS_OP_MIN, reg, 0x1u, &least, &x, 0);
    v9x_ts_gpr(&x, reg, V9X_TS_ZZZZ);
    v9x_ts_op(gen, V9X_TS_OP_MIN, reg, 0x1u, &least, &x, 0);
    v9x_ts_value(&x, V9X_TS_SRC_ZERO, 0u);
    v9x_ts_op(gen, V9X_TS_OP_KILLGT, 0u, 0x1u, &x, &least, 0);
}

v9x_status v9x_ts_ps11_build(const V9X_PS11_PROGRAM *program,
                             const struct v9x_ts_ps11_desc *desc,
                             struct v9x_ts_program *out)
{
    V9X_TS_GEN gen;
    v9x_u32 i;

    if (program == 0 || desc == 0 || out == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    gen.out = out;
    gen.program = program;
    gen.desc = desc;
    gen.pads = 0ul;
    gen.kill_stages = 0ul;
    gen.unsupported = 0ul;
    gen.overflow = 0ul;
    for (i = 0ul; i < V9X_TS_PS11_STAGES; ++i) {
        gen.t[i] = V9X_TS_PS11_NONE;
    }
    for (i = 0ul; i < V9X_TS_TEMP_COUNT; ++i) {
        gen.temp[i] = V9X_TS_PS11_NONE;
    }
    out->vertex = 0ul;
    out->slot_count = 0ul;
    out->fetch_count = 0ul;
    out->clause_count = 0ul;
    v9x_ts_inputs(&gen);
    gen.r = out->gprs;
    out->gprs += 2ul;
    v9x_ts_clear(&gen);

    for (i = 0ul; i < program->count; ++i) {
        const V9X_PS11_INST *inst = &program->inst[i];

        if (inst->op == V9X_PS11_NOP) {
            continue;
        }
        if (V9X_PS11_IS_TEXTURE(inst->op)) {
            v9x_ts_texture(&gen, inst);
            continue;
        }
        v9x_ts_arithmetic(&gen, inst, V9X_TS_TEMP_RESULT);
        if (i + 1ul < program->count && program->inst[i + 1ul].coissue) {
            v9x_ts_arithmetic(&gen, &program->inst[i + 1ul],
                              V9X_TS_TEMP_RESULT2);
            v9x_ts_finish(&gen, inst, V9X_TS_TEMP_RESULT);
            v9x_ts_finish(&gen, &program->inst[i + 1ul], V9X_TS_TEMP_RESULT2);
            ++i;
            continue;
        }
        v9x_ts_finish(&gen, inst, V9X_TS_TEMP_RESULT);
    }

    if (desc->fog != 0ul) {
        v9x_ts_fog(&gen);
    }
    if (gen.kill_stages != 0ul) {
        v9x_ts_kill(&gen);
    }
    out->depth = V9X_TS_NO_DEPTH;
    out->position = V9X_TS_NO_REGISTER;
    out->face = V9X_TS_NO_REGISTER;
    out->stack = 0ul;
    out->kills = gen.kill_stages != 0ul ? 1ul : 0ul;
    out->colour = gen.r;

    if (gen.unsupported != 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    return gen.overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY
                               : V9X_STATUS_OK;
}

/* ---- The constant table ---------------------------------------------- */

static v9x_u32 v9x_ts_float_bits(float value)
{
    v9x_u32 *bits = (v9x_u32 *)&value;

    return *bits;
}

void v9x_ts_ps11_constants(const V9X_PS11_PROGRAM *program,
                           const V9X_PS11_ENV *env,
                           v9x_u32 table[V9X_TS_PS11_TABLE_DWORDS])
{
    v9x_u32 k;
    v9x_u32 c;

    for (k = 0ul; k < 8ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_u32 bits = (program->def_mask & (1ul << k)) != 0ul
                               ? program->def[k][c]
                               : v9x_ts_float_bits(env->c[k][c]);
            float *value = (float *)&bits;

            if (!(*value > -1.0f)) {
                *value = -1.0f;     /* NaN too, as the interpreter */
            } else if (*value > 1.0f) {
                *value = 1.0f;
            }
            table[(V9X_TS_PS11_CONST + k) * 4ul + c] = bits;
        }
    }
    for (k = 0ul; k < V9X_TS_PS11_STAGES; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            table[(V9X_TS_PS11_BUMP + k) * 4ul + c] =
                v9x_ts_float_bits(env->bump[k][c]);
        }
        for (c = 0ul; c < 2ul; ++c) {
            table[V9X_TS_PS11_LUMINANCE * 4ul + k * 2ul + c] =
                v9x_ts_float_bits(env->luminance[k][c]);
        }
    }
}
