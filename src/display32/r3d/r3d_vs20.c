/*
 * Direct3D 9 vertex shaders 2.0 and 3.0 as the straight-line program the
 * 1.1 path runs (include\velocity9x\r3d_vs11.h, v9x_vs20_parse9;
 * 2026-12-21, 3.0 2026-12-22).
 *
 * A vs_2_0's flow control is static: if, rep, loop and callnz read only
 * integer and boolean constants, which hold for a whole draw. So the
 * function is walked here once with their values, each loop turn and each
 * subroutine called written out, and what is left is arithmetic both the
 * interpreter (r3d_vs11.c) and the GPU kernels (hsw_vs11.c) already take.
 * Another set of values is another program; bools_used and ints_used say
 * which of the application's the walk read.
 *
 * vs_3_0 adds flow that depends on each vertex: if_comp, if p0, break_comp,
 * breakp, a break inside either, and callnz p0. That is written out too,
 * as predication (pred in V9X_VS11_INST): each open dynamic block has a
 * mask, one component of a hidden temporary, 1.0 where a vertex is inside
 * it and 0.0 where not, and every instruction inside writes only where its
 * innermost mask is set. An if's mask is its parent's times its
 * condition, its else's the parent's less that; a loop that may break has
 * one that each break clears where it is taken, and every mask opened
 * inside the loop is cut by it. Both sides of an if run, every turn of a
 * loop runs: the result is the same, the time the longer side's. The
 * hidden temporaries are r32 up:
 *
 *   r32-r37  the masks, four to a register (24 blocks open at once, the
 *            depth the caps claim)
 *   r38      p0
 *   r39      a predicated instruction's mask under a block's
 *   r40 r41  a comparison's scratch
 *   r42-r46  outputs declared several to one o#, moved out at the end
 *   r47      (1, 1, 1, 1) where something needs a one
 *
 * vs_3_0's outputs are o0-o11, each declared with a semantic: POSITION,
 * COLOR0-1, TEXCOORD0-7, FOG and PSIZE are the program's oPos, oD#, oT#,
 * oFog and oPts (a 3.0 pixel shader reads COLOR and TEXCOORD by semantic,
 * hsw_ps20.c); any other semantic nothing reads, and writes to it are
 * dropped. texldl reads (0, 0, 0, 0): no format is offered for a vertex
 * texture.
 */
#include "velocity9x/r3d_vs11.h"
#include "velocity9x/shader9.h"

/* Loops open at once, subroutine calls open at once, and the instructions
 * a walk may visit (the version's own bound). */
#define V9X_VS20_LOOPS 8u
#define V9X_VS20_CALLS 4u
#define V9X_VS20_STEPS 65536ul
#define V9X_VS20_IFS   32u

/* vs_3_0's hidden temporaries. */
#define V9X_VS30_LEVELS   24u
#define V9X_VS30_T_MASK   32u
#define V9X_VS30_T_P0     38u
#define V9X_VS30_T_PT     39u
#define V9X_VS30_T_C1     40u
#define V9X_VS30_T_C2     41u
#define V9X_VS30_T_PACK   42u
#define V9X_VS30_PACKS    5u
#define V9X_VS30_T_ONE    47u
#define V9X_VS30_OUTPUTS  12u
#define V9X_VS30_DCLS     4u

#define V9X_VS20_XYZW     0xe4u
#define V9X_VS20_NONE     0u

/* D3DDECLUSAGE. */
#define V9X_VS30_USAGE_POSITION 0ul
#define V9X_VS30_USAGE_PSIZE    4ul
#define V9X_VS30_USAGE_TEXCOORD 5ul
#define V9X_VS30_USAGE_COLOR    10ul
#define V9X_VS30_USAGE_FOG      11ul

/* How an o# is written: not at all, as the output its one dcl names, or
 * into a hidden temporary moved out to each of its dcls' at the end. */
#define V9X_VS30_O_DROP   0u
#define V9X_VS30_O_DIRECT 1u
#define V9X_VS30_O_PACKED 2u

typedef struct v9x_vs20_loop {
    v9x_u32 start;          /* the first instruction inside */
    v9x_s32 left;           /* turns after this one */
    v9x_s32 al;             /* the enclosing loop's aL, put back after */
    v9x_s32 step;
    v9x_u32 mask;           /* 1 + its mask's level, or 0: cannot break */
    v9x_u32 parent;         /* the mask outside it (cur), 0 none */
    v9x_u32 ifs;            /* the if stack's height outside it */
} V9X_VS20_LOOP;

/* An if open: dynamic ones say their mask's level and the mask outside. */
typedef struct v9x_vs20_if {
    v9x_u32 dynamic;
    v9x_u32 level;
    v9x_u32 parent;
} V9X_VS20_IF;

typedef struct v9x_vs30_dcl {
    v9x_u8 file;            /* the output, V9X_VS11_FILE_*; 0 none */
    v9x_u8 index;
    v9x_u8 mask;            /* the dcl's components of the o# */
    v9x_u8 pad;
} V9X_VS30_DCL;

typedef struct v9x_vs30_out {
    v9x_u32 mode;
    v9x_u32 dcls;
    V9X_VS30_DCL dcl[V9X_VS30_DCLS];
    v9x_u32 temp;           /* packed: its hidden temporary */
} V9X_VS30_OUT;

typedef struct v9x_vs20_walker {
    const V9X_SM_PROGRAM *sm;
    const V9X_VS20_FLOW *flow;
    v9x_u32 bools;
    v9x_u32 ints;
    V9X_VS11_PROGRAM *p;
    int v3;
    v9x_u32 cur;            /* 1 + the innermost mask's level, 0 none */
    v9x_u32 levels;         /* masks open */
    int one;                /* r47 holds its ones */
    V9X_VS30_OUT out[V9X_VS30_OUTPUTS];
} V9X_VS20_WALKER;

static void v9x_vs20_zero(void *object, v9x_u32 bytes)
{
    v9x_u8 *b = (v9x_u8 *)object;
    v9x_u32 i;

    for (i = 0ul; i < bytes; ++i) {
        b[i] = 0u;
    }
}

static void v9x_vs20_mark(V9X_VS11_PROGRAM *p, v9x_u32 index)
{
    if (index < 32ul) {
        p->temps_used |= 1ul << index;
    } else if (index < V9X_VS_TEMPS_MAX) {
        p->temps_used_hi |= 1ul << (index - 32ul);
    }
}

/* A temporary as an operand: swizzle for a source, mask for a
 * destination. */
static V9X_VS11_OPERAND v9x_vs20_temp(v9x_u32 index, v9x_u8 swizzle_or_mask,
                                      int negate)
{
    V9X_VS11_OPERAND op;

    v9x_vs20_zero(&op, sizeof(op));
    op.file = V9X_VS11_FILE_TEMP;
    op.index = (v9x_u8)index;
    op.swizzle = swizzle_or_mask;
    op.mask = swizzle_or_mask;
    op.negate = (v9x_u8)(negate ? 1u : 0u);
    return op;
}

/* A mask's level: its register and component, replicated. */
static v9x_u32 v9x_vs30_mask_temp(v9x_u32 level)
{
    return V9X_VS30_T_MASK + level / 4ul;
}

static V9X_VS11_OPERAND v9x_vs30_mask_src(v9x_u32 level, int negate)
{
    return v9x_vs20_temp(v9x_vs30_mask_temp(level),
                         (v9x_u8)((level % 4ul) * 0x55ul), negate);
}

static V9X_VS11_OPERAND v9x_vs30_mask_dst(v9x_u32 level)
{
    return v9x_vs20_temp(v9x_vs30_mask_temp(level),
                         (v9x_u8)(1u << (level % 4ul)), 0);
}

/* One instruction of the walk's own into the program: pred 0 or 1 + a
 * mask's level, which gates it. */
static v9x_status v9x_vs20_put(V9X_VS20_WALKER *w, v9x_u32 opcode,
                               V9X_VS11_OPERAND dst, v9x_u32 sources,
                               const V9X_VS11_OPERAND *src, v9x_u32 pred)
{
    V9X_VS11_PROGRAM *p = w->p;
    V9X_VS11_INST *inst;
    v9x_u32 k;

    if (p->count >= V9X_VS11_INSTRUCTIONS) {
        return V9X_STATUS_UNSUPPORTED;
    }
    inst = &p->inst[p->count++];
    v9x_vs20_zero(inst, sizeof(*inst));
    inst->opcode = opcode;
    inst->sources = sources;
    inst->dst = dst;
    for (k = 0ul; k < sources; ++k) {
        inst->src[k] = src[k];
        if (src[k].file == V9X_VS11_FILE_TEMP) {
            v9x_vs20_mark(p, src[k].index);
        }
    }
    if (dst.file == V9X_VS11_FILE_TEMP) {
        v9x_vs20_mark(p, dst.index);
    }
    if (pred != 0ul) {
        inst->pred[0] = (v9x_u8)(1u + v9x_vs30_mask_temp(pred - 1ul));
        inst->pred[1] = (v9x_u8)(((pred - 1ul) % 4ul) * 0x55ul);
        v9x_vs20_mark(p, v9x_vs30_mask_temp(pred - 1ul));
    }
    ++p->instructions;
    return V9X_STATUS_OK;
}

static v9x_status v9x_vs20_put2(V9X_VS20_WALKER *w, v9x_u32 opcode,
                                V9X_VS11_OPERAND dst, V9X_VS11_OPERAND a,
                                V9X_VS11_OPERAND b, v9x_u32 pred)
{
    V9X_VS11_OPERAND src[2];

    src[0] = a;
    src[1] = b;
    return v9x_vs20_put(w, opcode, dst, opcode == V9X_VS11_MOV ? 1ul : 2ul,
                        src, pred);
}

static v9x_status v9x_vs20_put3(V9X_VS20_WALKER *w, v9x_u32 opcode,
                                V9X_VS11_OPERAND dst, V9X_VS11_OPERAND a,
                                V9X_VS11_OPERAND b, V9X_VS11_OPERAND c)
{
    V9X_VS11_OPERAND src[3];

    src[0] = a;
    src[1] = b;
    src[2] = c;
    return v9x_vs20_put(w, opcode, dst, 3ul, src, 0ul);
}

/* r47 = (1, 1, 1, 1), once, ahead of anything that reads it: sge of a
 * register with itself, which starts at 0. */
static v9x_status v9x_vs30_one(V9X_VS20_WALKER *w)
{
    V9X_VS11_OPERAND one = v9x_vs20_temp(V9X_VS30_T_ONE, V9X_VS20_XYZW, 0);

    if (w->one) {
        return V9X_STATUS_OK;
    }
    w->one = 1;
    one.mask = 0xfu;
    return v9x_vs20_put2(w, V9X_VS11_SGE, one, one, one, 0ul);
}

/* dst (its mask) = a cmp b, 1.0 or 0.0 a component, under pred; r41 is
 * scratch for EQ and NE. */
static v9x_status v9x_vs30_compare(V9X_VS20_WALKER *w, v9x_u32 cmp,
                                   V9X_VS11_OPERAND dst, V9X_VS11_OPERAND a,
                                   V9X_VS11_OPERAND b, v9x_u32 pred)
{
    V9X_VS11_OPERAND c2 = v9x_vs20_temp(V9X_VS30_T_C2, dst.mask, 0);
    V9X_VS11_OPERAND d_src = dst;
    v9x_status status;

    d_src.swizzle = V9X_VS20_XYZW;
    switch (cmp) {
    case V9X_SM_CMP_GT:
        return v9x_vs20_put2(w, V9X_VS11_SLT, dst, b, a, pred);
    case V9X_SM_CMP_GE:
        return v9x_vs20_put2(w, V9X_VS11_SGE, dst, a, b, pred);
    case V9X_SM_CMP_LT:
        return v9x_vs20_put2(w, V9X_VS11_SLT, dst, a, b, pred);
    case V9X_SM_CMP_LE:
        return v9x_vs20_put2(w, V9X_VS11_SGE, dst, b, a, pred);
    case V9X_SM_CMP_EQ:
    case V9X_SM_CMP_NE:
        status = v9x_vs20_put2(w, cmp == V9X_SM_CMP_EQ ? V9X_VS11_SGE
                                                        : V9X_VS11_SLT,
                               c2, b, a, 0ul);
        if (status == V9X_STATUS_OK) {
            status = v9x_vs20_put2(w, cmp == V9X_SM_CMP_EQ ? V9X_VS11_SGE
                                                            : V9X_VS11_SLT,
                                   dst, a, b, pred);
        }
        c2.swizzle = V9X_VS20_XYZW;
        if (status == V9X_STATUS_OK) {
            status = v9x_vs20_put2(w, cmp == V9X_SM_CMP_EQ ? V9X_VS11_MUL
                                                            : V9X_VS11_ADD,
                                   dst, d_src, c2, pred);
        }
        return status;
    default:
        return V9X_STATUS_UNSUPPORTED;
    }
}

/* dst = cur and cond (and not cond with negate), cond a replicated or
 * swizzled operand of 1.0 and 0.0; cur 0 means everywhere. */
static v9x_status v9x_vs30_and(V9X_VS20_WALKER *w, V9X_VS11_OPERAND dst,
                               v9x_u32 cur, V9X_VS11_OPERAND cond,
                               int negate)
{
    V9X_VS11_OPERAND parent;
    v9x_status status;

    if (cur == 0ul) {
        if (!negate) {
            return v9x_vs20_put2(w, V9X_VS11_MOV, dst, cond, cond, 0ul);
        }
        status = v9x_vs30_one(w);
        if (status != V9X_STATUS_OK) {
            return status;
        }
        parent = v9x_vs20_temp(V9X_VS30_T_ONE, V9X_VS20_XYZW, 0);
    } else {
        parent = v9x_vs30_mask_src(cur - 1ul, 0);
    }
    if (!negate) {
        return v9x_vs20_put2(w, V9X_VS11_MUL, dst, parent, cond, 0ul);
    }
    /* parent - cond parent */
    cond.negate = (v9x_u8)(cond.negate ^ 1u);
    return v9x_vs20_put3(w, V9X_VS11_MAD, dst, cond, parent, parent);
}

/* A new mask, cur and cond, made the innermost. */
static v9x_status v9x_vs30_open(V9X_VS20_WALKER *w, V9X_VS11_OPERAND cond,
                                int negate, v9x_u32 *level)
{
    v9x_status status;

    if (w->levels >= V9X_VS30_LEVELS) {
        return V9X_STATUS_UNSUPPORTED;
    }
    *level = w->levels;
    status = v9x_vs30_and(w, v9x_vs30_mask_dst(*level), w->cur, cond,
                          negate);
    if (status == V9X_STATUS_OK) {
        ++w->levels;
        w->cur = 1ul + *level;
    }
    return status;
}

/* One source of the walk's instruction, aL's value in. */
static v9x_status v9x_vs20_source(const V9X_VS20_WALKER *w,
                                  const V9X_SM_REG *reg, v9x_s32 al,
                                  v9x_u32 rows, V9X_VS11_OPERAND *op,
                                  V9X_VS11_PROGRAM *p)
{
    v9x_s32 index = (v9x_s32)reg->index;

    if (reg->mod != V9X_SM_SRC_NONE && reg->mod != V9X_SM_SRC_NEG) {
        return V9X_STATUS_UNSUPPORTED;
    }
    v9x_vs20_zero(op, sizeof(*op));
    op->file = reg->file;
    op->swizzle = reg->swizzle;
    op->negate = reg->mod == V9X_SM_SRC_NEG ? 1u : 0u;
    op->relative = 0u;
    if (reg->rel != 0u) {
        if (reg->rel_file == V9X_SM_FILE_LOOP &&
            (reg->file == V9X_SM_FILE_CONST ||
             (w->v3 && reg->file == V9X_SM_FILE_INPUT))) {
            index += al;
        } else if (reg->file == V9X_SM_FILE_CONST &&
                   reg->rel_file == V9X_SM_FILE_ADDR) {
            op->relative = (v9x_u8)(1u + reg->rel_component);
        } else {
            return V9X_STATUS_UNSUPPORTED;
        }
    }
    switch (reg->file) {
    case V9X_SM_FILE_TEMP:
        if (index < 0 || index + (v9x_s32)rows >
                             (v9x_s32)(w->v3 ? V9X_VS30_TEMPS
                                             : V9X_VS11_TEMPS)) {
            return V9X_STATUS_UNSUPPORTED;
        }
        break;
    case V9X_SM_FILE_INPUT:
        if (index < 0 || index >= (v9x_s32)V9X_VS11_INPUTS || rows != 1ul) {
            return V9X_STATUS_UNSUPPORTED;
        }
        p->inputs_read |= 1ul << index;
        break;
    case V9X_SM_FILE_CONST: {
        v9x_s32 last = index + (v9x_s32)rows - 1;

        if (index < 0 || last >= (v9x_s32)V9X_VS_CONSTANTS_MAX) {
            return V9X_STATUS_UNSUPPORTED;
        }
        if (op->relative != 0u) {
            if (!p->relative || index < p->relative_low) {
                p->relative_low = index;
            }
            if (!p->relative || last > p->relative_high) {
                p->relative_high = last;
            }
            p->relative = 1ul;
        } else if ((v9x_u32)last + 1ul > p->const_limit) {
            p->const_limit = (v9x_u32)last + 1ul;
        }
        break;
    }
    default:
        return V9X_STATUS_UNSUPPORTED;
    }
    op->index = (v9x_u8)index;
    return V9X_STATUS_OK;
}

/* The destination; *drop set for a vs_3_0 output nothing reads. */
static v9x_status v9x_vs20_destination(V9X_VS20_WALKER *w,
                                       const V9X_SM_REG *reg, v9x_u32 op,
                                       v9x_s32 al, V9X_VS11_OPERAND *to,
                                       int *drop)
{
    V9X_VS11_PROGRAM *p = w->p;
    v9x_u32 index = reg->index;

    *drop = 0;
    if (((reg->mod & V9X_SM_DST_SAT) != 0u && !w->v3) ||
        reg->mask == 0u ||
        (reg->file == V9X_SM_FILE_ADDR) != (op == V9X_SM_OP_MOVA)) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (reg->rel != 0u) {
        if (!w->v3 || reg->file != V9X_SM_FILE_OUTPUT ||
            reg->rel_file != V9X_SM_FILE_LOOP) {
            return V9X_STATUS_UNSUPPORTED;
        }
        index = (v9x_u32)((v9x_s32)index + al);
    }
    v9x_vs20_zero(to, sizeof(*to));
    to->file = reg->file;
    to->index = (v9x_u8)index;
    to->mask = reg->mask;
    switch (reg->file) {
    case V9X_SM_FILE_TEMP:
        if (index >= (w->v3 ? V9X_VS30_TEMPS : V9X_VS11_TEMPS)) {
            return V9X_STATUS_UNSUPPORTED;
        }
        p->temps_used |= 1ul << index;
        return V9X_STATUS_OK;
    case V9X_SM_FILE_ADDR:
        return V9X_STATUS_OK;
    case V9X_SM_FILE_RASTOUT:
        if (w->v3) {
            return V9X_STATUS_UNSUPPORTED;
        }
        p->outputs |= V9X_VS11_WRITES_POS << index;
        return V9X_STATUS_OK;
    case V9X_SM_FILE_ATTROUT:
        if (w->v3) {
            return V9X_STATUS_UNSUPPORTED;
        }
        p->outputs |= V9X_VS11_WRITES_D0 << index;
        return V9X_STATUS_OK;
    case V9X_SM_FILE_OUTPUT:
        if (w->v3) {
            const V9X_VS30_OUT *o;

            if (index >= V9X_VS30_OUTPUTS || w->out[index].dcls == 0ul) {
                return V9X_STATUS_UNSUPPORTED;
            }
            o = &w->out[index];
            if (o->mode == V9X_VS30_O_DROP) {
                *drop = 1;
                return V9X_STATUS_OK;
            }
            if (o->mode == V9X_VS30_O_PACKED) {
                to->file = V9X_VS11_FILE_TEMP;
                to->index = (v9x_u8)o->temp;
                v9x_vs20_mark(p, o->temp);
                return V9X_STATUS_OK;
            }
            to->file = o->dcl[0].file;
            to->index = o->dcl[0].index;
        }
        p->outputs |= to->file == V9X_VS11_FILE_RASTOUT
                          ? V9X_VS11_WRITES_POS << to->index
                      : to->file == V9X_VS11_FILE_ATTROUT
                          ? V9X_VS11_WRITES_D0 << to->index
                          : V9X_VS11_WRITES_T(to->index);
        return V9X_STATUS_OK;
    default:
        return V9X_STATUS_UNSUPPORTED;
    }
}

/*
 * What gates an instruction: 0, the innermost mask, or for one vs_3_0
 * predicates by p0 a register of its own - the predicate's components,
 * cut by the innermost mask in r39 when one is open.
 */
static v9x_status v9x_vs30_gate(V9X_VS20_WALKER *w, const V9X_SM_INST *in,
                                v9x_u8 pred[3])
{
    V9X_VS11_OPERAND p0;
    int negate;
    v9x_status status;

    pred[0] = 0u;
    pred[1] = 0u;
    pred[2] = 0u;
    if ((in->flags & V9X_SM_INST_PREDICATED) == 0u) {
        if (w->cur != 0ul) {
            pred[0] = (v9x_u8)(1u + v9x_vs30_mask_temp(w->cur - 1ul));
            pred[1] = (v9x_u8)(((w->cur - 1ul) % 4ul) * 0x55ul);
        }
        return V9X_STATUS_OK;
    }
    if (!w->v3) {
        return V9X_STATUS_UNSUPPORTED;
    }
    negate = in->pred.mod == V9X_SM_SRC_NOT;
    if (w->cur == 0ul) {
        pred[0] = (v9x_u8)(1u + V9X_VS30_T_P0);
        pred[1] = in->pred.swizzle;
        pred[2] = (v9x_u8)(negate ? 1u : 0u);
        v9x_vs20_mark(w->p, V9X_VS30_T_P0);
        return V9X_STATUS_OK;
    }
    p0 = v9x_vs20_temp(V9X_VS30_T_P0, in->pred.swizzle, 0);
    status = v9x_vs30_and(w, v9x_vs20_temp(V9X_VS30_T_PT, 0xfu, 0), w->cur,
                          p0, negate);
    pred[0] = (v9x_u8)(1u + V9X_VS30_T_PT);
    pred[1] = V9X_VS20_XYZW;
    return status;
}

/* One arithmetic instruction into the program. */
static v9x_status v9x_vs20_emit(V9X_VS20_WALKER *w, const V9X_SM_INST *in,
                                v9x_s32 al)
{
    V9X_VS11_PROGRAM *p = w->p;
    V9X_VS11_INST inst;
    v9x_status status;
    v9x_u32 rows = 1ul;
    v9x_u32 sources = in->sources;
    v9x_u32 opcode = in->op;
    v9x_u32 k;
    v9x_u8 pred[3];
    int drop = 0;

    switch (opcode) {
    case V9X_SM_OP_NOP:
        return V9X_STATUS_OK;
    case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M3X4:
        rows = 4ul;
        break;
    case V9X_SM_OP_M4X3:
    case V9X_SM_OP_M3X3:
        rows = 3ul;
        break;
    case V9X_SM_OP_M3X2:
        rows = 2ul;
        break;
    case V9X_SM_OP_EXPP:    /* from 2.0 they are exp and log, no more */
        opcode = V9X_SM_OP_EXP;
        break;
    case V9X_SM_OP_LOGP:
        opcode = V9X_SM_OP_LOG;
        break;
    case V9X_SM_OP_SINCOS:  /* the two after are a series' constants */
    case V9X_SM_OP_SGN:     /* and scratch registers (2.0) */
        sources = 1ul;
        break;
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
    case V9X_SM_OP_POW:
    case V9X_SM_OP_CRS:
    case V9X_SM_OP_ABS:
    case V9X_SM_OP_NRM:
    case V9X_SM_OP_MOVA:
        break;
    default:
        return V9X_STATUS_UNSUPPORTED;
    }
    if (sources > 3ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    v9x_vs20_zero(&inst, sizeof(inst));
    inst.opcode = opcode;
    inst.sources = sources;
    status = v9x_vs20_destination(w, &in->dst, in->op, al, &inst.dst, &drop);
    for (k = 0ul; k < sources && status == V9X_STATUS_OK; ++k) {
        status = v9x_vs20_source(w, &in->src[k], al, k == 1ul ? rows : 1ul,
                                 &inst.src[k], p);
    }
    if (status != V9X_STATUS_OK || drop) {
        return status;
    }
    status = v9x_vs30_gate(w, in, pred);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    if (p->count >= V9X_VS11_INSTRUCTIONS) {
        return V9X_STATUS_UNSUPPORTED;
    }
    inst.pred[0] = pred[0];
    inst.pred[1] = pred[1];
    inst.pred[2] = pred[2];
    inst.pred[3] = (v9x_u8)((in->dst.mod & V9X_SM_DST_SAT) != 0u ? 1u : 0u);
    if (pred[0] != 0u) {
        v9x_vs20_mark(p, pred[0] - 1ul);
    }
    p->inst[p->count++] = inst;
    p->instructions += rows;
    return V9X_STATUS_OK;
}

/* setp and texldl (vs_3_0). */
static v9x_status v9x_vs30_setp(V9X_VS20_WALKER *w, const V9X_SM_INST *in,
                                v9x_s32 al)
{
    V9X_VS11_OPERAND a;
    V9X_VS11_OPERAND b;
    V9X_VS11_OPERAND dst;
    v9x_u8 pred[3];
    v9x_status status;
    V9X_VS11_INST *inst;
    v9x_u32 first = w->p->count;
    v9x_u32 i;

    if (in->dst.file != V9X_SM_FILE_PREDICATE || in->sources != 2u) {
        return V9X_STATUS_UNSUPPORTED;
    }
    status = v9x_vs20_source(w, &in->src[0], al, 1ul, &a, w->p);
    if (status == V9X_STATUS_OK) {
        status = v9x_vs20_source(w, &in->src[1], al, 1ul, &b, w->p);
    }
    if (status == V9X_STATUS_OK) {
        status = v9x_vs30_gate(w, in, pred);
    }
    if (status != V9X_STATUS_OK) {
        return status;
    }
    first = w->p->count;
    dst = v9x_vs20_temp(V9X_VS30_T_P0, in->dst.mask, 0);
    status = v9x_vs30_compare(w, in->control, dst, a, b, 0ul);
    /* Its gate on the instructions that write p0. */
    for (i = first; status == V9X_STATUS_OK && i < w->p->count; ++i) {
        inst = &w->p->inst[i];
        if (inst->dst.file == V9X_VS11_FILE_TEMP &&
            inst->dst.index == V9X_VS30_T_P0) {
            inst->pred[0] = pred[0];
            inst->pred[1] = pred[1];
            inst->pred[2] = pred[2];
        }
    }
    return status;
}

static v9x_status v9x_vs30_texldl(V9X_VS20_WALKER *w, const V9X_SM_INST *in,
                                  v9x_s32 al)
{
    V9X_VS11_OPERAND one = v9x_vs20_temp(V9X_VS30_T_ONE, V9X_VS20_XYZW, 0);
    V9X_VS11_OPERAND dst;
    V9X_VS11_INST *inst;
    v9x_u8 pred[3];
    v9x_status status;
    int drop = 0;

    status = v9x_vs20_destination(w, &in->dst, in->op, al, &dst, &drop);
    if (status != V9X_STATUS_OK || drop) {
        return status;
    }
    status = v9x_vs30_one(w);
    if (status == V9X_STATUS_OK) {
        status = v9x_vs30_gate(w, in, pred);
    }
    /* slt of a register with itself: 0. */
    if (status == V9X_STATUS_OK) {
        status = v9x_vs20_put2(w, V9X_VS11_SLT, dst, one, one, 0ul);
    }
    if (status == V9X_STATUS_OK) {
        inst = &w->p->inst[w->p->count - 1ul];
        inst->pred[0] = pred[0];
        inst->pred[1] = pred[1];
        inst->pred[2] = pred[2];
    }
    return status;
}

/* The instruction after the block `at` opens: past its endif, endrep or
 * endloop, or with to_else just past an else of its own first. */
static v9x_u32 v9x_vs20_skip(const V9X_SM_PROGRAM *sm, v9x_u32 at,
                             int to_else)
{
    v9x_u32 depth = 0ul;

    for (++at; at < sm->count; ++at) {
        switch (sm->inst[at].op) {
        case V9X_SM_OP_IF:
        case V9X_SM_OP_IFC:
        case V9X_SM_OP_REP:
        case V9X_SM_OP_LOOP:
            ++depth;
            break;
        case V9X_SM_OP_ELSE:
            if (depth == 0ul && to_else) {
                return at + 1ul;
            }
            break;
        case V9X_SM_OP_ENDIF:
        case V9X_SM_OP_ENDREP:
        case V9X_SM_OP_ENDLOOP:
            if (depth == 0ul) {
                return at + 1ul;
            }
            --depth;
            break;
        default:
            break;
        }
    }
    return at;
}

/* Whether the loop opened at `at` has a break of its own. */
static int v9x_vs30_breaks(const V9X_SM_PROGRAM *sm, v9x_u32 at)
{
    v9x_u32 depth = 0ul;

    for (++at; at < sm->count; ++at) {
        switch (sm->inst[at].op) {
        case V9X_SM_OP_REP:
        case V9X_SM_OP_LOOP:
            ++depth;
            break;
        case V9X_SM_OP_ENDREP:
        case V9X_SM_OP_ENDLOOP:
            if (depth == 0ul) {
                return 0;
            }
            --depth;
            break;
        case V9X_SM_OP_BREAK:
        case V9X_SM_OP_BREAKC:
        case V9X_SM_OP_BREAKP:
            if (depth == 0ul) {
                return 1;
            }
            break;
        default:
            break;
        }
    }
    return 0;
}

/* A b# operand's value, `!b#` read so; noted unless the shader defines
 * it. */
static int v9x_vs20_bool(const V9X_SM_REG *reg, const V9X_VS20_FLOW *flow,
                         v9x_u32 defined, V9X_VS11_PROGRAM *p)
{
    v9x_u32 n = (v9x_u32)reg->index & 15ul;
    int value = flow->b[n] != 0ul;

    if (((defined >> n) & 1ul) == 0ul) {
        p->bools_used |= 1ul << n;
    }
    return reg->mod == V9X_SM_SRC_NOT ? !value : value;
}

/* A vs_3_0 condition, if_comp's and break_comp's (into r40.x) or a p0
 * component's: the operand to and with the mask, and whether negated. */
static v9x_status v9x_vs30_condition(V9X_VS20_WALKER *w,
                                     const V9X_SM_INST *in, v9x_s32 al,
                                     V9X_VS11_OPERAND *cond, int *negate)
{
    V9X_VS11_OPERAND a;
    V9X_VS11_OPERAND b;
    v9x_status status;

    *negate = 0;
    if (in->src[0].file == V9X_SM_FILE_PREDICATE) {
        *cond = v9x_vs20_temp(V9X_VS30_T_P0,
                              (v9x_u8)((in->src[0].swizzle & 3u) * 0x55u),
                              0);
        *negate = in->src[0].mod == V9X_SM_SRC_NOT;
        v9x_vs20_mark(w->p, V9X_VS30_T_P0);
        return V9X_STATUS_OK;
    }
    status = v9x_vs20_source(w, &in->src[0], al, 1ul, &a, w->p);
    if (status == V9X_STATUS_OK) {
        status = v9x_vs20_source(w, &in->src[1], al, 1ul, &b, w->p);
    }
    if (status == V9X_STATUS_OK) {
        status = v9x_vs30_compare(w, in->control,
                                  v9x_vs20_temp(V9X_VS30_T_C1, 0x1u, 0), a, b,
                                  0ul);
    }
    *cond = v9x_vs20_temp(V9X_VS30_T_C1, 0x00u, 0);
    return status;
}

/*
 * A break where the innermost mask is set and `cond` (none: always): the
 * loop's mask cleared there, and every mask opened inside the loop cut
 * by it. *out set when it is the loop's whole mask that breaks.
 */
static v9x_status v9x_vs30_break(V9X_VS20_WALKER *w, V9X_VS20_LOOP *loop,
                                 const V9X_VS11_OPERAND *cond, int negate)
{
    V9X_VS11_OPERAND taken;
    V9X_VS11_OPERAND alive;
    v9x_status status = V9X_STATUS_OK;
    v9x_u32 l;

    if (loop->mask == 0ul || w->cur == 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    taken = v9x_vs30_mask_src(w->cur - 1ul, 0);
    if (cond != 0) {
        status = v9x_vs30_and(w, v9x_vs20_temp(V9X_VS30_T_C1, 0x2u, 0),
                              w->cur, *cond, negate);
        taken = v9x_vs20_temp(V9X_VS30_T_C1, 0x55u, 0);
    }
    alive = v9x_vs30_mask_src(loop->mask - 1ul, 0);
    if (status == V9X_STATUS_OK) {
        /* alive - taken alive */
        taken.negate = 1u;
        status = v9x_vs20_put3(w, V9X_VS11_MAD,
                               v9x_vs30_mask_dst(loop->mask - 1ul), taken,
                               alive, alive);
    }
    for (l = loop->mask; status == V9X_STATUS_OK && l < w->levels; ++l) {
        status = v9x_vs20_put2(w, V9X_VS11_MUL, v9x_vs30_mask_dst(l),
                               v9x_vs30_mask_src(l, 0), alive, 0ul);
    }
    return status;
}

static v9x_status v9x_vs20_walk(V9X_VS20_WALKER *w)
{
    const V9X_SM_PROGRAM *sm = w->sm;
    const V9X_VS20_FLOW *flow = w->flow;
    V9X_VS11_PROGRAM *p = w->p;
    V9X_VS20_LOOP loop[V9X_VS20_LOOPS];
    V9X_VS20_IF ifs[V9X_VS20_IFS];
    v9x_u32 calls[V9X_VS20_CALLS];
    v9x_u32 call_mask[V9X_VS20_CALLS];      /* 1 + a level it opened */
    v9x_u32 call_ifs[V9X_VS20_CALLS];
    v9x_u32 call_loops[V9X_VS20_CALLS];
    v9x_u32 call_parent[V9X_VS20_CALLS];
    v9x_u32 nifs = 0ul;
    v9x_u32 loops = 0ul;
    v9x_u32 depth = 0ul;
    v9x_u32 steps = 0ul;
    v9x_u32 at = 0ul;
    v9x_s32 al = 0;
    v9x_status status;

    while (at < sm->count) {
        const V9X_SM_INST *in = &sm->inst[at];

        if (++steps > V9X_VS20_STEPS) {
            return V9X_STATUS_UNSUPPORTED;
        }
        switch (in->op) {
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_DEFI:
        case V9X_SM_OP_DEFB:
            ++at;
            break;

        case V9X_SM_OP_ENDIF:
            if (nifs == 0ul) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
            --nifs;
            if (ifs[nifs].dynamic) {
                --w->levels;
                w->cur = ifs[nifs].parent;
            }
            ++at;
            break;

        case V9X_SM_OP_IF:
        case V9X_SM_OP_IFC: {
            V9X_VS11_OPERAND cond;
            int negate;

            if (nifs == V9X_VS20_IFS) {
                return V9X_STATUS_UNSUPPORTED;
            }
            if (in->op == V9X_SM_OP_IF &&
                in->src[0].file == V9X_SM_FILE_CONSTBOOL) {
                if (v9x_vs20_bool(&in->src[0], flow, w->bools, p)) {
                    ++at;
                } else {
                    at = v9x_vs20_skip(sm, at, 1);
                    /* Inside its else, or past its endif. */
                    if (sm->inst[at - 1ul].op != V9X_SM_OP_ELSE) {
                        break;
                    }
                }
                ifs[nifs].dynamic = 0ul;
                ++nifs;
                break;
            }
            if (!w->v3) {
                return V9X_STATUS_UNSUPPORTED;
            }
            status = v9x_vs30_condition(w, in, al, &cond, &negate);
            ifs[nifs].dynamic = 1ul;
            ifs[nifs].parent = w->cur;
            if (status == V9X_STATUS_OK) {
                status = v9x_vs30_open(w, cond, negate, &ifs[nifs].level);
            }
            if (status != V9X_STATUS_OK) {
                return status;
            }
            ++nifs;
            ++at;
            break;
        }

        case V9X_SM_OP_ELSE:
            if (nifs == 0ul) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
            if (!ifs[nifs - 1ul].dynamic) {
                /* The first half has run. */
                --nifs;
                at = v9x_vs20_skip(sm, at, 0);
                break;
            }
            /* parent and not this mask */
            status = v9x_vs30_and(w, v9x_vs30_mask_dst(ifs[nifs - 1ul].level),
                                  ifs[nifs - 1ul].parent,
                                  v9x_vs30_mask_src(ifs[nifs - 1ul].level, 0),
                                  1);
            if (status != V9X_STATUS_OK) {
                return status;
            }
            ++at;
            break;

        case V9X_SM_OP_REP:
        case V9X_SM_OP_LOOP: {
            const V9X_SM_REG *reg =
                &in->src[in->op == V9X_SM_OP_LOOP ? 1 : 0];
            v9x_u32 n = (v9x_u32)reg->index & 15ul;
            V9X_VS20_LOOP *l;

            if (reg->file != V9X_SM_FILE_CONSTINT ||
                loops == V9X_VS20_LOOPS) {
                return V9X_STATUS_UNSUPPORTED;
            }
            if (((w->ints >> n) & 1ul) == 0ul) {
                p->ints_used |= 1ul << n;
            }
            if (flow->i[n][0] <= 0) {
                at = v9x_vs20_skip(sm, at, 0);
                break;
            }
            l = &loop[loops];
            l->start = at + 1ul;
            l->left = flow->i[n][0] - 1;
            l->al = al;
            l->step = 0;
            l->mask = 0ul;
            l->parent = w->cur;
            l->ifs = nifs;
            if (in->op == V9X_SM_OP_LOOP) {
                al = flow->i[n][1];
                l->step = flow->i[n][2];
            }
            if (w->v3 && v9x_vs30_breaks(sm, at)) {
                V9X_VS11_OPERAND all;
                v9x_u32 level;

                status = v9x_vs30_one(w);
                all = v9x_vs20_temp(V9X_VS30_T_ONE, 0x00u, 0);
                if (status == V9X_STATUS_OK) {
                    status = v9x_vs30_open(w, all, 0, &level);
                }
                if (status != V9X_STATUS_OK) {
                    return status;
                }
                l->mask = 1ul + level;
            }
            ++loops;
            ++at;
            break;
        }

        case V9X_SM_OP_ENDREP:
        case V9X_SM_OP_ENDLOOP:
            if (loops == 0ul) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
            if (loop[loops - 1ul].left > 0) {
                --loop[loops - 1ul].left;
                al += loop[loops - 1ul].step;
                at = loop[loops - 1ul].start;
            } else {
                --loops;
                al = loop[loops].al;
                if (loop[loops].mask != 0ul) {
                    --w->levels;
                    w->cur = loop[loops].parent;
                }
                ++at;
            }
            break;

        case V9X_SM_OP_BREAK:
        case V9X_SM_OP_BREAKC:
        case V9X_SM_OP_BREAKP: {
            V9X_VS20_LOOP *l;
            V9X_VS11_OPERAND cond;
            int negate = 0;

            if (loops == 0ul || !w->v3) {
                return V9X_STATUS_UNSUPPORTED;
            }
            l = &loop[loops - 1ul];
            if (in->op == V9X_SM_OP_BREAK && w->cur == l->mask) {
                /* Every vertex still in the loop leaves it: past its end,
                 * the ifs inside it closed. */
                --loops;
                al = l->al;
                --w->levels;
                w->cur = l->parent;
                nifs = l->ifs;
                at = v9x_vs20_skip(sm, l->start - 1ul, 0);
                break;
            }
            if (in->op == V9X_SM_OP_BREAK) {
                status = v9x_vs30_break(w, l, 0, 0);
            } else {
                status = v9x_vs30_condition(w, in, al, &cond, &negate);
                if (status == V9X_STATUS_OK) {
                    status = v9x_vs30_break(w, l, &cond, negate);
                }
            }
            if (status != V9X_STATUS_OK) {
                return status;
            }
            ++at;
            break;
        }

        case V9X_SM_OP_CALLNZ:
        case V9X_SM_OP_CALL: {
            v9x_u32 to;
            v9x_u32 opened = 0ul;
            v9x_u32 parent = w->cur;

            if (depth == V9X_VS20_CALLS) {
                return V9X_STATUS_UNSUPPORTED;
            }
            if (in->op == V9X_SM_OP_CALLNZ) {
                if (in->src[1].file == V9X_SM_FILE_PREDICATE && w->v3) {
                    V9X_VS11_OPERAND cond = v9x_vs20_temp(
                        V9X_VS30_T_P0,
                        (v9x_u8)((in->src[1].swizzle & 3u) * 0x55u), 0);
                    v9x_u32 level;

                    v9x_vs20_mark(p, V9X_VS30_T_P0);
                    status = v9x_vs30_open(w, cond,
                                           in->src[1].mod == V9X_SM_SRC_NOT,
                                           &level);
                    if (status != V9X_STATUS_OK) {
                        return status;
                    }
                    opened = 1ul + level;
                } else if (in->src[1].file != V9X_SM_FILE_CONSTBOOL) {
                    return V9X_STATUS_UNSUPPORTED;
                } else if (!v9x_vs20_bool(&in->src[1], flow, w->bools, p)) {
                    ++at;
                    break;
                }
            }
            for (to = 0ul; to < sm->count; ++to) {
                if (sm->inst[to].op == V9X_SM_OP_LABEL &&
                    sm->inst[to].src[0].index == in->src[0].index) {
                    break;
                }
            }
            if (to == sm->count) {
                return V9X_STATUS_UNSUPPORTED;
            }
            call_mask[depth] = opened;
            call_parent[depth] = parent;
            call_ifs[depth] = nifs;
            call_loops[depth] = loops;
            calls[depth++] = at + 1ul;
            at = to + 1ul;
            break;
        }

        case V9X_SM_OP_RET:
            if (depth == 0ul) {
                return V9X_STATUS_OK;
            }
            --depth;
            if (nifs != call_ifs[depth] || loops != call_loops[depth]) {
                return V9X_STATUS_UNSUPPORTED;
            }
            if (call_mask[depth] != 0ul) {
                /* callnz p0's mask closed: the one outside the call. */
                if (w->cur != call_mask[depth]) {
                    return V9X_STATUS_UNSUPPORTED;
                }
                --w->levels;
                w->cur = call_parent[depth];
            }
            at = calls[depth];
            break;

        case V9X_SM_OP_LABEL:       /* the main program's end */
            return depth == 0ul ? V9X_STATUS_OK
                                : V9X_STATUS_INVALID_ARGUMENT;

        case V9X_SM_OP_SETP:
            if (!w->v3) {
                return V9X_STATUS_UNSUPPORTED;
            }
            status = v9x_vs30_setp(w, in, al);
            if (status != V9X_STATUS_OK) {
                return status;
            }
            ++at;
            break;

        case V9X_SM_OP_TEXLDL:
            if (!w->v3) {
                return V9X_STATUS_UNSUPPORTED;
            }
            status = v9x_vs30_texldl(w, in, al);
            if (status != V9X_STATUS_OK) {
                return status;
            }
            ++at;
            break;

        default:
            status = v9x_vs20_emit(w, in, al);
            if (status != V9X_STATUS_OK) {
                return status;
            }
            ++at;
            break;
        }
    }
    return loops == 0ul && depth == 0ul && nifs == 0ul
               ? V9X_STATUS_OK : V9X_STATUS_INVALID_ARGUMENT;
}

/* A vs_3_0 output dcl's own output: file and index, 0 file for none. */
static void v9x_vs30_target(v9x_u32 usage, v9x_u32 index, V9X_VS30_DCL *d)
{
    d->file = 0u;
    d->index = 0u;
    if (usage == V9X_VS30_USAGE_POSITION && index == 0ul) {
        d->file = V9X_VS11_FILE_RASTOUT;
        d->index = (v9x_u8)V9X_VS11_OUT_POS;
    } else if (usage == V9X_VS30_USAGE_FOG && index == 0ul) {
        d->file = V9X_VS11_FILE_RASTOUT;
        d->index = (v9x_u8)V9X_VS11_OUT_FOG;
    } else if (usage == V9X_VS30_USAGE_PSIZE && index == 0ul) {
        d->file = V9X_VS11_FILE_RASTOUT;
        d->index = (v9x_u8)V9X_VS11_OUT_PTS;
    } else if (usage == V9X_VS30_USAGE_COLOR && index < 2ul) {
        d->file = V9X_VS11_FILE_ATTROUT;
        d->index = (v9x_u8)index;
    } else if (usage == V9X_VS30_USAGE_TEXCOORD &&
               index < V9X_VS11_TEXCOORDS) {
        d->file = V9X_VS11_FILE_TEXOUT;
        d->index = (v9x_u8)index;
    }
}

/* How each o# is written, from its dcls. */
static v9x_status v9x_vs30_outputs(V9X_VS20_WALKER *w)
{
    v9x_u32 packs = 0ul;
    v9x_u32 r;
    v9x_u32 k;

    for (r = 0ul; r < V9X_VS30_OUTPUTS; ++r) {
        V9X_VS30_OUT *o = &w->out[r];
        v9x_u32 carried = 0ul;

        for (k = 0ul; k < o->dcls; ++k) {
            if (o->dcl[k].file != 0u) {
                ++carried;
            }
        }
        if (carried == 0ul) {
            o->mode = V9X_VS30_O_DROP;
        } else if (o->dcls == 1ul && (o->dcl[0].mask & 1u) != 0u) {
            o->mode = V9X_VS30_O_DIRECT;
        } else {
            if (packs == V9X_VS30_PACKS) {
                return V9X_STATUS_UNSUPPORTED;
            }
            o->mode = V9X_VS30_O_PACKED;
            o->temp = V9X_VS30_T_PACK + packs++;
        }
    }
    return V9X_STATUS_OK;
}

/* The packed outputs moved out: each dcl's components, x up, into its
 * output. */
static v9x_status v9x_vs30_unpack(V9X_VS20_WALKER *w)
{
    v9x_u32 r;
    v9x_u32 k;

    for (r = 0ul; r < V9X_VS30_OUTPUTS; ++r) {
        const V9X_VS30_OUT *o = &w->out[r];

        if (o->mode != V9X_VS30_O_PACKED) {
            continue;
        }
        for (k = 0ul; k < o->dcls; ++k) {
            const V9X_VS30_DCL *d = &o->dcl[k];
            V9X_VS11_OPERAND dst;
            V9X_VS11_OPERAND src;
            v9x_u32 n = 0ul;
            v9x_u32 last = 0ul;
            v9x_u32 c;
            v9x_u32 swizzle = 0ul;
            v9x_status status;

            if (d->file == 0u) {
                continue;
            }
            for (c = 0ul; c < 4ul; ++c) {
                if ((d->mask >> c) & 1u) {
                    swizzle |= c << (2ul * n);
                    last = c;
                    ++n;
                }
            }
            for (c = n; c < 4ul; ++c) {
                swizzle |= last << (2ul * c);
            }
            v9x_vs20_zero(&dst, sizeof(dst));
            dst.file = d->file;
            dst.index = d->index;
            dst.mask = (v9x_u8)((1u << n) - 1u);
            src = v9x_vs20_temp(o->temp, (v9x_u8)swizzle, 0);
            status = v9x_vs20_put2(w, V9X_VS11_MOV, dst, src, src, 0ul);
            if (status != V9X_STATUS_OK) {
                return status;
            }
            w->p->outputs |= d->file == V9X_VS11_FILE_RASTOUT
                                 ? V9X_VS11_WRITES_POS << d->index
                             : d->file == V9X_VS11_FILE_ATTROUT
                                 ? V9X_VS11_WRITES_D0 << d->index
                                 : V9X_VS11_WRITES_T(d->index);
        }
    }
    return V9X_STATUS_OK;
}

v9x_status v9x_vs20_parse9(const v9x_u8 *elements, v9x_u32 element_count,
                           const v9x_u32 *code, v9x_u32 code_dwords,
                           const V9X_VS20_FLOW *flow, V9X_SM_INST *work,
                           v9x_u32 work_room, V9X_VS11_PROGRAM *program)
{
    static V9X_VS20_FLOW with;      /* no HAL callback re-enters */
    static V9X_VS20_WALKER w;
    V9X_SM_PROGRAM sm;
    v9x_u32 declared[V9X_VS11_INPUTS];
    v9x_u32 bools = 0ul;
    v9x_u32 ints = 0ul;
    v9x_u32 where;
    v9x_u32 i;
    v9x_u32 k;
    v9x_status status;

    if (elements == 0 || code == 0 || flow == 0 || work == 0 ||
        program == 0 || code_dwords < 2ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (code[0] != 0xfffe0200ul && code[0] != 0xfffe0300ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    v9x_vs20_zero(program, (v9x_u32)sizeof(*program));
    v9x_vs20_zero(&w, (v9x_u32)sizeof(w));
    sm.inst = work;
    sm.room = work_room;
    if (v9x_sm_parse(code, code_dwords, &sm, &where) != V9X_SM_OK) {
        return V9X_STATUS_UNSUPPORTED;
    }
    w.v3 = code[0] == 0xfffe0300ul;
    program->version = w.v3 ? 0x0300ul : 0x0200ul;
    program->constants = V9X_VS_CONSTANTS_MAX;
    for (i = 0ul; i < V9X_VS11_INPUTS; ++i) {
        declared[i] = 0ul;
    }
    with = *flow;
    for (i = 0ul; i < sm.count; ++i) {
        const V9X_SM_INST *in = &work[i];
        v9x_u32 n = in->dst.index;

        switch (in->op) {
        case V9X_SM_OP_DCL:
            if (w.v3 && in->dst.file == V9X_SM_FILE_OUTPUT) {
                V9X_VS30_OUT *o;

                if (n >= V9X_VS30_OUTPUTS ||
                    w.out[n].dcls == V9X_VS30_DCLS) {
                    return V9X_STATUS_UNSUPPORTED;
                }
                o = &w.out[n];
                v9x_vs30_target(in->imm[0], in->imm[1], &o->dcl[o->dcls]);
                o->dcl[o->dcls].mask = in->dst.mask;
                ++o->dcls;
                break;
            }
            if (w.v3 && in->dst.file == V9X_SM_FILE_SAMPLER) {
                break;      /* texldl reads 0 */
            }
            if (in->dst.file != V9X_SM_FILE_INPUT || declared[n] != 0ul) {
                return V9X_STATUS_UNSUPPORTED;
            }
            declared[n] = 1ul + (in->imm[0] | (in->imm[1] << 8));
            break;
        case V9X_SM_OP_DEF:
            if (n >= V9X_VS_CONSTANTS_MAX) {
                return V9X_STATUS_UNSUPPORTED;
            }
            for (k = 0ul; k < 4ul; ++k) {
                const float *f = (const float *)&in->imm[k];

                program->value[n][k] = *f;
            }
            program->defined[n >> 5] |= 1ul << (n & 31ul);
            break;
        case V9X_SM_OP_DEFI:
            for (k = 0ul; k < 4ul; ++k) {
                with.i[n][k] = (v9x_s32)in->imm[k];
            }
            ints |= 1ul << n;
            break;
        case V9X_SM_OP_DEFB:
            with.b[n] = in->imm[0];
            bools |= 1ul << n;
            break;
        default:
            break;
        }
    }
    w.sm = &sm;
    w.flow = &with;
    w.bools = bools;
    w.ints = ints;
    w.p = program;
    if (w.v3) {
        status = v9x_vs30_outputs(&w);
        if (status != V9X_STATUS_OK) {
            return status;
        }
    }
    status = v9x_vs20_walk(&w);
    if (status == V9X_STATUS_OK && w.v3) {
        status = v9x_vs30_unpack(&w);
    }
    if (status != V9X_STATUS_OK) {
        return status;
    }
    return v9x_vs11_bind9(elements, element_count, declared, program);
}
