/*
 * The vertex shader reference interpreter (host only): vs_1_1 and vs_2_0
 * over one vertex, the rules the GCN vertex shader translator is held to
 * (step 4 of docs\plans\ati-gcn-hardware-vertex-processing.md). The pixel
 * shader interpreter (d3d_shader9_ref.c) runs a quad of four lanes and has
 * no address or output registers; this one shares its parser and maths,
 * not its state.
 *
 * The rules, from the vertex shader asm reference's instruction pages
 * (Microsoft Learn), as the pixel side keeps them where the instruction
 * is shared (docs\specifications\ddi9-on-win9x.md section 6):
 *   rcp, rsq     1/0 is +infinity; rsq of |x|.
 *   exp, log     2^x; log2|x|, -FLT_MAX for 0. logp as log.
 *   expp         vs_1_1's four results: 2^floor(x), x - floor(x), 2^x,
 *                1. The page gives z at reduced precision; full here.
 *   lit          (1, max(x, 0), x > 0 && y > 0 ? y^w : 0, 1), w held to
 *                +-127.9961 first.
 *   dst          (1, src0.y src1.y, src0.z, src1.w).
 *   sge, slt     1 or 0 per channel.
 *   frc          x - floor(x).
 *   mov a0.x     a0.x = floor(x). vs_1_1's rounding is recalled from the
 *                DX8 reference, unmeasured against the runtime's software
 *                path.
 *   mova         (2.0) each a0 component the mask names, rounded to the
 *                nearest integer (mova page), as floor(x + 0.5): the
 *                page does not say which way a half goes.
 *   pow          |src0|^src1; 0 to a positive power 0, to 0 1.
 *   nrm          xyzw times 1/sqrt(x^2 + y^2 + z^2), FLT_MAX for 0.
 *   crs          the right-handed cross of xyz.
 *   sgn          -1, 0 or 1 per channel (2.0's two scratch sources are
 *                not read).
 *   sincos       x the cosine, y the sine of src0's replicate; 2.0's two
 *                constant sources (the Taylor coefficients) are not read:
 *                the hardware's sine is used whole.
 *   lrp, abs     src0 src1 + (1 - src0) src2; |x|.
 * The scalar instructions read their source's first swizzled channel and
 * replicate the result.
 *
 * Flow control (2.0): if b#, else, endif; rep i#; loop aL, i# (aL from
 * i.y, i.x turns at most 255, aL += i.z each turn); call l#; callnz l#,
 * b#; ret; label. One vertex, so a branch is a jump; the walk is the
 * pixel interpreter's, one lane wide. 2.x's ifc, break, breakc, setp and
 * predicates are not run.
 */
#include "velocity9x/shader9.h"
#include "d3d_sm_math.h"

#define V9X_SM_VS_TEMPS   12u
#define V9X_SM_VS_CONSTS  256u
#define V9X_SM_VS_INTS    16u
#define V9X_SM_VS_TEXOUT  8u
/* The RASTOUT registers (vs_1_1 registers page). */
#define V9X_SM_VS_RAST_POS 0u
#define V9X_SM_VS_RAST_FOG 1u
#define V9X_SM_VS_RAST_PTS 2u
/* lit's power is held to this (lit page). */
#define V9X_SM_VS_LIT_LIMIT 127.9961f
/* Flow control: frames open at once, calls deep, a rep or loop's turns
 * (rep and loop pages), and instructions run before a shader is called
 * runaway. */
#define V9X_SM_VS_NEST    32u
#define V9X_SM_VS_CALLS   V9X_SM_FLAT_CALLS
#define V9X_SM_VS_MAX_COUNT 255
#define V9X_SM_VS_BUDGET  4000000ul

#define V9X_SM_VS_IF      1u
#define V9X_SM_VS_REP     2u
#define V9X_SM_VS_LOOP    3u

typedef struct v9x_sm_vs_frame {
    v9x_u32 kind;
    v9x_u32 saved;          /* active at the if, rep or loop */
    v9x_u32 other;          /* an if's else: active, its condition false */
    v9x_s32 count;
    v9x_u32 body;
    v9x_s32 al;
    v9x_s32 step;
} V9X_SM_VS_FRAME;

typedef struct v9x_sm_vs_call {
    v9x_u32 back;
    v9x_u32 saved;
    v9x_u32 depth;
} V9X_SM_VS_CALL;

typedef struct v9x_sm_vs_state {
    const V9X_SM_VS_INPUT *input;
    V9X_SM_VS_OUTPUT *output;
    float r[V9X_SM_VS_TEMPS][4];
    float c[V9X_SM_VS_CONSTS][4];
    v9x_u32 c_count;
    v9x_s32 i[V9X_SM_VS_INTS][4];
    v9x_u32 b[V9X_SM_VS_INTS];
    v9x_s32 a0[4];
    v9x_s32 al;
    v9x_u32 active;         /* 1 while the vertex runs this instruction */
    V9X_SM_VS_FRAME frame[V9X_SM_VS_NEST];
    v9x_u32 depth;
    V9X_SM_VS_CALL call[V9X_SM_VS_CALLS];
    v9x_u32 calls;
} V9X_SM_VS_STATE;

static float v9x_sm_vs_abs(float x)
{
    return x < 0.0f ? -x : x;
}

/* A register's index after its relative address: a0's component, or aL. */
static v9x_s32 v9x_sm_vs_index(const V9X_SM_VS_STATE *s,
                               const V9X_SM_REG *reg, v9x_u32 offset)
{
    v9x_s32 index = (v9x_s32)reg->index + (v9x_s32)offset;

    if (reg->rel != 0u) {
        index += reg->rel_file == V9X_SM_FILE_LOOP
                     ? s->al : s->a0[reg->rel_component & 3u];
    }
    return index;
}

/* A register's four components, row offset on (the matrix forms), before
 * swizzle and modifier. An index outside its file reads 0. */
static void v9x_sm_vs_fetch(const V9X_SM_VS_STATE *s, const V9X_SM_REG *reg,
                            v9x_u32 offset, float out[4])
{
    v9x_s32 index = v9x_sm_vs_index(s, reg, offset);
    v9x_u32 k;

    for (k = 0u; k < 4u; ++k) {
        out[k] = 0.0f;
    }
    if (index < 0) {
        return;
    }
    for (k = 0u; k < 4u; ++k) {
        switch (reg->file) {
        case V9X_SM_FILE_TEMP:
            if ((v9x_u32)index < V9X_SM_VS_TEMPS) {
                out[k] = s->r[index][k];
            }
            break;
        case V9X_SM_FILE_INPUT:
            if ((v9x_u32)index < V9X_SM_VS_INPUTS) {
                out[k] = s->input->v[index][k];
            }
            break;
        case V9X_SM_FILE_CONST:
            if ((v9x_u32)index < s->c_count) {
                out[k] = s->c[index][k];
            }
            break;
        case V9X_SM_FILE_ADDR:
            out[k] = (float)s->a0[k];
            break;
        case V9X_SM_FILE_CONSTINT:
            if ((v9x_u32)index < V9X_SM_VS_INTS) {
                out[k] = (float)s->i[index][k];
            }
            break;
        case V9X_SM_FILE_CONSTBOOL:
            if ((v9x_u32)index < V9X_SM_VS_INTS) {
                out[k] = s->b[index] != 0u ? 1.0f : 0.0f;
            }
            break;
        case V9X_SM_FILE_LOOP:
            out[k] = (float)s->al;
            break;
        default:
            break;
        }
    }
}

/* A source: register, swizzle, then its modifier: negation (1.1), and
 * abs and not, which 2.0's parser lets through. */
static void v9x_sm_vs_source(const V9X_SM_VS_STATE *s, const V9X_SM_REG *reg,
                             v9x_u32 offset, float out[4])
{
    float raw[4];
    v9x_u32 k;

    v9x_sm_vs_fetch(s, reg, offset, raw);
    for (k = 0u; k < 4u; ++k) {
        float x = raw[(reg->swizzle >> (2u * k)) & 3u];

        switch (reg->mod) {
        case V9X_SM_SRC_NEG:    x = -x;                       break;
        case V9X_SM_SRC_ABS:    x = v9x_sm_vs_abs(x);         break;
        case V9X_SM_SRC_ABSNEG: x = -v9x_sm_vs_abs(x);        break;
        case V9X_SM_SRC_NOT:    x = x != 0.0f ? 0.0f : 1.0f;  break;
        default:                                              break;
        }
        out[k] = x;
    }
}

/* The result into the destination, each channel its mask names. */
static void v9x_sm_vs_write(V9X_SM_VS_STATE *s, const V9X_SM_INST *inst,
                            const float value[4])
{
    const V9X_SM_REG *dst = &inst->dst;
    V9X_SM_VS_OUTPUT *o = s->output;
    float *target = 0;
    v9x_u32 index = dst->index;
    v9x_u32 k;

    switch (dst->file) {
    case V9X_SM_FILE_TEMP:
        if (index < V9X_SM_VS_TEMPS) {
            target = s->r[index];
        }
        break;
    case V9X_SM_FILE_ADDR:
        /* mov a0.x floors (1.x); mova rounds to nearest, each component
         * the mask names (the file's rules above). */
        for (k = 0u; k < 4u; ++k) {
            if ((dst->mask & (1u << k)) == 0u) {
                continue;
            }
            s->a0[k] = inst->op == V9X_SM_OP_MOVA
                           ? (v9x_s32)v9x_sm_floor(value[k] + 0.5f)
                           : (v9x_s32)v9x_sm_floor(value[k]);
        }
        return;
    case V9X_SM_FILE_RASTOUT:
        if (index == V9X_SM_VS_RAST_POS) {
            target = o->pos;
            o->written |= V9X_SM_VS_WROTE_POS;
        } else if (index == V9X_SM_VS_RAST_FOG) {
            o->fog = value[0];
            o->written |= V9X_SM_VS_WROTE_FOG;
            return;
        } else if (index == V9X_SM_VS_RAST_PTS) {
            o->pts = value[0];
            o->written |= V9X_SM_VS_WROTE_PTS;
            return;
        }
        break;
    case V9X_SM_FILE_ATTROUT:
        if (index < 2u) {
            target = o->d[index];
            o->written |= V9X_SM_VS_WROTE_D0 << index;
        }
        break;
    case V9X_SM_FILE_OUTPUT:
        if (index < V9X_SM_VS_TEXOUT) {
            target = o->t[index];
            o->written |= V9X_SM_VS_WROTE_T0 << index;
        }
        break;
    default:
        break;
    }
    if (target == 0) {
        return;
    }
    for (k = 0u; k < 4u; ++k) {
        float x = value[k];

        if ((dst->mask & (1u << k)) == 0u) {
            continue;
        }
        if ((dst->mod & V9X_SM_DST_SAT) != 0u) {
            x = x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
        }
        target[k] = x;
    }
}

/* One instruction's four results; 0 for an op this does not run. */
static int v9x_sm_vs_compute(const V9X_SM_VS_STATE *s,
                             const V9X_SM_INST *inst, float out[4])
{
    float a[4];
    float b[4];
    float c[4];
    float x = 0.0f;
    v9x_u32 rows = 0u;
    v9x_u32 k;

    for (k = 0u; k < 4u; ++k) {
        a[k] = 0.0f;
        b[k] = 0.0f;
        c[k] = 0.0f;
        out[k] = 0.0f;
    }
    if (inst->sources > 0u) {
        v9x_sm_vs_source(s, &inst->src[0], 0u, a);
    }
    if (inst->sources > 1u) {
        v9x_sm_vs_source(s, &inst->src[1], 0u, b);
    }
    if (inst->sources > 2u) {
        v9x_sm_vs_source(s, &inst->src[2], 0u, c);
    }

    switch (inst->op) {
    case V9X_SM_OP_MOV:
    case V9X_SM_OP_MOVA:
        for (k = 0u; k < 4u; ++k) {
            out[k] = a[k];
        }
        return 1;
    case V9X_SM_OP_ADD:
    case V9X_SM_OP_SUB:
    case V9X_SM_OP_MUL:
    case V9X_SM_OP_MAD:
    case V9X_SM_OP_MIN:
    case V9X_SM_OP_MAX:
    case V9X_SM_OP_SLT:
    case V9X_SM_OP_SGE:
    case V9X_SM_OP_FRC:
    case V9X_SM_OP_LRP:
    case V9X_SM_OP_ABS:
    case V9X_SM_OP_SGN:
        for (k = 0u; k < 4u; ++k) {
            switch (inst->op) {
            case V9X_SM_OP_ADD: out[k] = a[k] + b[k];                 break;
            case V9X_SM_OP_SUB: out[k] = a[k] - b[k];                 break;
            case V9X_SM_OP_MUL: out[k] = a[k] * b[k];                 break;
            case V9X_SM_OP_MAD: out[k] = a[k] * b[k] + c[k];          break;
            case V9X_SM_OP_MIN: out[k] = a[k] < b[k] ? a[k] : b[k];   break;
            case V9X_SM_OP_MAX: out[k] = a[k] >= b[k] ? a[k] : b[k];  break;
            case V9X_SM_OP_SLT: out[k] = a[k] < b[k] ? 1.0f : 0.0f;   break;
            case V9X_SM_OP_SGE: out[k] = a[k] >= b[k] ? 1.0f : 0.0f;  break;
            case V9X_SM_OP_LRP:
                out[k] = a[k] * b[k] + (1.0f - a[k]) * c[k];
                break;
            case V9X_SM_OP_ABS: out[k] = v9x_sm_vs_abs(a[k]);         break;
            case V9X_SM_OP_SGN:
                out[k] = a[k] > 0.0f ? 1.0f : (a[k] < 0.0f ? -1.0f : 0.0f);
                break;
            default:            out[k] = a[k] - v9x_sm_floor(a[k]);   break;
            }
        }
        return 1;
    case V9X_SM_OP_DP3:
        x = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
        break;
    case V9X_SM_OP_DP4:
        x = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
        break;
    case V9X_SM_OP_RCP:
        x = a[0] == 0.0f ? v9x_sm_infinity() : 1.0f / a[0];
        break;
    case V9X_SM_OP_RSQ:
        x = v9x_sm_vs_abs(a[0]);
        x = x == 0.0f ? v9x_sm_infinity() : 1.0f / v9x_sm_sqrt(x);
        break;
    case V9X_SM_OP_EXP:
        x = v9x_sm_exp2(a[0]);
        break;
    case V9X_SM_OP_LOG:
    case V9X_SM_OP_LOGP:
        x = v9x_sm_vs_abs(a[0]);
        x = x != 0.0f ? v9x_sm_log2(x) : -v9x_sm_flt_max();
        break;
    case V9X_SM_OP_POW:
        x = v9x_sm_vs_abs(a[0]);
        if (x == 0.0f) {
            x = b[0] > 0.0f ? 0.0f : (b[0] == 0.0f ? 1.0f
                                                   : v9x_sm_infinity());
        } else {
            x = v9x_sm_exp2(b[0] * v9x_sm_log2(x));
        }
        break;
    case V9X_SM_OP_NRM:
        x = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
        x = x != 0.0f ? 1.0f / v9x_sm_sqrt(x) : v9x_sm_flt_max();
        for (k = 0u; k < 4u; ++k) {
            out[k] = a[k] * x;
        }
        return 1;
    case V9X_SM_OP_CRS:
        out[0] = a[1] * b[2] - a[2] * b[1];
        out[1] = a[2] * b[0] - a[0] * b[2];
        out[2] = a[0] * b[1] - a[1] * b[0];
        return 1;
    case V9X_SM_OP_SINCOS:
        out[0] = v9x_sm_cos(a[0]);
        out[1] = v9x_sm_sin(a[0]);
        return 1;
    case V9X_SM_OP_EXPP:
        x = v9x_sm_floor(a[0]);
        out[0] = v9x_sm_exp2(x);
        out[1] = a[0] - x;
        out[2] = v9x_sm_exp2(a[0]);
        out[3] = 1.0f;
        return 1;
    case V9X_SM_OP_LIT:
    {
        float power = a[3];

        if (power > V9X_SM_VS_LIT_LIMIT) {
            power = V9X_SM_VS_LIT_LIMIT;
        } else if (power < -V9X_SM_VS_LIT_LIMIT) {
            power = -V9X_SM_VS_LIT_LIMIT;
        }
        out[0] = 1.0f;
        out[3] = 1.0f;
        if (a[0] > 0.0f) {
            out[1] = a[0];
            if (a[1] > 0.0f) {
                out[2] = v9x_sm_exp2(power * v9x_sm_log2(a[1]));
            }
        }
        return 1;
    }
    case V9X_SM_OP_DST:
        out[0] = 1.0f;
        out[1] = a[1] * b[1];
        out[2] = a[2];
        out[3] = b[3];
        return 1;
    case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M3X4:
        rows = 4u;
        break;
    case V9X_SM_OP_M4X3:
    case V9X_SM_OP_M3X3:
        rows = 3u;
        break;
    case V9X_SM_OP_M3X2:
        rows = 2u;
        break;
    default:
        return 0;
    }
    if (rows != 0u) {
        int four = inst->op == V9X_SM_OP_M4X4 || inst->op == V9X_SM_OP_M4X3;
        v9x_u32 row;

        for (row = 0u; row < rows; ++row) {
            v9x_sm_vs_source(s, &inst->src[1], row, b);
            out[row] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] +
                       (four ? a[3] * b[3] : 0.0f);
        }
        return 1;
    }
    for (k = 0u; k < 4u; ++k) {
        out[k] = x;
    }
    return 1;
}

/* Where label n is, or count when it is not there. */
static v9x_u32 v9x_sm_vs_label(const V9X_SM_PROGRAM *program, v9x_u32 n)
{
    v9x_u32 at;

    for (at = 0u; at < program->count; ++at) {
        if (program->inst[at].op == V9X_SM_OP_LABEL &&
            program->inst[at].src[0].index == n) {
            return at;
        }
    }
    return program->count;
}

/* A boolean source (if, callnz): b#'s value, through its NOT modifier. */
static v9x_u32 v9x_sm_vs_holds(const V9X_SM_VS_STATE *s,
                               const V9X_SM_REG *reg)
{
    float value[4];

    v9x_sm_vs_source(s, reg, 0u, value);
    return value[0] != 0.0f ? 1u : 0u;
}

/*
 * The flow-control instructions, the pixel interpreter's walk one lane
 * wide: every instruction is walked in order and an inactive vertex is
 * written nothing, so an if is a flag, not a jump. *pc is the next
 * instruction and may be moved; *stop is set at the main program's end
 * (its ret, or the first label reached without a call).
 */
static v9x_u32 v9x_sm_vs_flow(V9X_SM_VS_STATE *s, const V9X_SM_PROGRAM *p,
                              const V9X_SM_INST *inst, v9x_u32 at,
                              v9x_u32 *pc, int *stop)
{
    V9X_SM_VS_FRAME *f;

    switch (inst->op) {
    case V9X_SM_OP_IF:
        if (s->depth >= V9X_SM_VS_NEST) {
            return V9X_SM_INVALID;
        }
        f = &s->frame[s->depth++];
        f->kind = V9X_SM_VS_IF;
        f->saved = s->active;
        f->other = s->active & (v9x_sm_vs_holds(s, &inst->src[0]) ^ 1u);
        s->active &= v9x_sm_vs_holds(s, &inst->src[0]);
        return V9X_SM_OK;

    case V9X_SM_OP_ELSE:
        s->active = s->frame[s->depth - 1u].other;
        return V9X_SM_OK;

    case V9X_SM_OP_ENDIF:
        s->active = s->frame[--s->depth].saved;
        return V9X_SM_OK;

    case V9X_SM_OP_REP:
    case V9X_SM_OP_LOOP:
    {
        const V9X_SM_REG *counter = inst->op == V9X_SM_OP_REP ? &inst->src[0]
                                                               : &inst->src[1];
        const v9x_s32 *i = counter->index < V9X_SM_VS_INTS
                               ? s->i[counter->index] : 0;

        if (s->depth >= V9X_SM_VS_NEST || i == 0) {
            return V9X_SM_INVALID;
        }
        f = &s->frame[s->depth++];
        f->kind = inst->op == V9X_SM_OP_REP ? V9X_SM_VS_REP : V9X_SM_VS_LOOP;
        f->saved = s->active;
        f->body = at + 1u;
        f->count = i[0] < 0 ? 0 : (i[0] > V9X_SM_VS_MAX_COUNT
                                       ? V9X_SM_VS_MAX_COUNT : i[0]);
        f->al = s->al;
        f->step = i[2];
        if (inst->op == V9X_SM_OP_LOOP) {
            s->al = i[1];
        }
        /* No turns: walked once inactive, so its end is found. */
        if (f->count == 0 || s->active == 0u) {
            f->count = 1;
            s->active = 0u;
        }
        return V9X_SM_OK;
    }

    case V9X_SM_OP_ENDREP:
    case V9X_SM_OP_ENDLOOP:
        f = &s->frame[s->depth - 1u];
        --f->count;
        if (f->kind == V9X_SM_VS_LOOP) {
            s->al += f->step;
        }
        if (f->count > 0 && s->active != 0u) {
            *pc = f->body;
            return V9X_SM_OK;
        }
        if (f->kind == V9X_SM_VS_LOOP) {
            s->al = f->al;
        }
        --s->depth;
        s->active = f->saved;
        return V9X_SM_OK;

    case V9X_SM_OP_CALL:
    case V9X_SM_OP_CALLNZ:
    {
        v9x_u32 target = v9x_sm_vs_label(p, inst->src[0].index);

        if (s->active == 0u) {
            return V9X_SM_OK;
        }
        if (inst->op == V9X_SM_OP_CALLNZ &&
            v9x_sm_vs_holds(s, &inst->src[1]) == 0u) {
            return V9X_SM_OK;
        }
        if (s->calls >= V9X_SM_VS_CALLS || target >= p->count) {
            return V9X_SM_INVALID;
        }
        s->call[s->calls].back = at + 1u;
        s->call[s->calls].saved = s->active;
        s->call[s->calls].depth = s->depth;
        ++s->calls;
        *pc = target + 1u;
        return V9X_SM_OK;
    }

    case V9X_SM_OP_RET:
        if (s->calls == 0u) {
            *stop = 1;
            return V9X_SM_OK;
        }
        --s->calls;
        *pc = s->call[s->calls].back;
        s->active = s->call[s->calls].saved;
        s->depth = s->call[s->calls].depth;
        return V9X_SM_OK;

    case V9X_SM_OP_LABEL:
        /* Reached in order, not by a call: the main program is over. */
        *stop = 1;
        return V9X_SM_OK;

    default:
        return V9X_SM_UNSUPPORTED;
    }
}

static int v9x_sm_vs_is_flow(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_IF:
    case V9X_SM_OP_ELSE:
    case V9X_SM_OP_ENDIF:
    case V9X_SM_OP_REP:
    case V9X_SM_OP_ENDREP:
    case V9X_SM_OP_LOOP:
    case V9X_SM_OP_ENDLOOP:
    case V9X_SM_OP_CALL:
    case V9X_SM_OP_CALLNZ:
    case V9X_SM_OP_RET:
    case V9X_SM_OP_LABEL:
        return 1;
    default:
        return 0;
    }
}

/*
 * The range the rasterizer takes from a vertex shader before 3.0: each
 * channel of oD0 and oD1, and oFog, held to 0..1 however the program wrote
 * it. 3DMark03's Mother Nature lights a rock with an oD0 of about -13 and
 * adds its textures to it: black if the -13 reaches the pixel shader.
 */
static float v9x_sm_vs_unit(float value)
{
    if (!(value > 0.0f)) {
        return 0.0f;
    }
    return value > 1.0f ? 1.0f : value;
}

static void v9x_sm_vs_range(V9X_SM_VS_OUTPUT *output)
{
    v9x_u32 i;
    v9x_u32 k;

    for (i = 0u; i < 2u; ++i) {
        for (k = 0u; k < 4u; ++k) {
            output->d[i][k] = v9x_sm_vs_unit(output->d[i][k]);
        }
    }
    output->fog = v9x_sm_vs_unit(output->fog);
}

v9x_u32 v9x_sm_run_vs(const V9X_SM_PROGRAM *program,
                      const V9X_SM_CONSTANTS *constants,
                      const V9X_SM_VS_INPUT *input,
                      V9X_SM_VS_OUTPUT *output)
{
    static V9X_SM_VS_STATE s;
    float value[4];
    v9x_u32 budget = V9X_SM_VS_BUDGET;
    v9x_u32 pc;
    v9x_u32 i;
    v9x_u32 k;
    int stop = 0;

    if (program == 0 || input == 0 || output == 0 || program->pixel != 0u ||
        (program->major != 1u && program->major != 2u)) {
        return V9X_SM_UNSUPPORTED;
    }
    for (i = 0u; i < sizeof(s); ++i) {
        ((v9x_u8 *)&s)[i] = 0u;
    }
    for (i = 0u; i < sizeof(*output); ++i) {
        ((v9x_u8 *)output)[i] = 0u;
    }
    /* What a register the program does not write holds, and the channels
     * a partial write leaves: oD0 white, oT# (0, 0, 0, 1), oFog 1 (no
     * fog), the rest 0. The CPU path's wide-vertex defaults where it has
     * them (vi_vsfetch.c); a choice, unmeasured against the runtime's
     * software path. The translator (vi_vs.c) holds the same. */
    for (k = 0u; k < 4u; ++k) {
        output->d[0][k] = 1.0f;
    }
    for (i = 0u; i < V9X_SM_VS_TEXOUT; ++i) {
        output->t[i][3] = 1.0f;
    }
    output->fog = 1.0f;
    s.input = input;
    s.output = output;
    s.active = 1u;
    s.c_count = V9X_SM_VS_CONSTS;
    if (constants != 0 && constants->c != 0) {
        for (i = 0u; i < constants->c_count && i < V9X_SM_VS_CONSTS; ++i) {
            for (k = 0u; k < 4u; ++k) {
                s.c[i][k] = constants->c[i][k];
            }
        }
        s.c_count = constants->c_count < V9X_SM_VS_CONSTS
                        ? constants->c_count : V9X_SM_VS_CONSTS;
    }
    if (constants != 0) {
        for (i = 0u; i < V9X_SM_VS_INTS; ++i) {
            for (k = 0u; k < 4u; ++k) {
                s.i[i][k] = constants->i[i][k];
            }
            s.b[i] = constants->b[i] != 0u ? 1u : 0u;
        }
    }
    /* The shader's def, defi and defb over the application's (registers
     * page). */
    for (i = 0u; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        v9x_u32 n = inst->dst.index;
        union {
            v9x_u32 bits;
            float f;
        } u;

        if (inst->op == V9X_SM_OP_DEFI && n < V9X_SM_VS_INTS) {
            for (k = 0u; k < 4u; ++k) {
                s.i[n][k] = (v9x_s32)inst->imm[k];
            }
        } else if (inst->op == V9X_SM_OP_DEFB && n < V9X_SM_VS_INTS) {
            s.b[n] = inst->imm[0] != 0ul ? 1u : 0u;
        }
        if (inst->op != V9X_SM_OP_DEF || n >= V9X_SM_VS_CONSTS) {
            continue;
        }
        for (k = 0u; k < 4u; ++k) {
            u.bits = inst->imm[k];
            s.c[n][k] = u.f;
        }
        if (n >= s.c_count) {
            s.c_count = n + 1u;
        }
    }

    for (pc = 0u; pc < program->count && !stop;) {
        const V9X_SM_INST *inst = &program->inst[pc];
        v9x_u32 at = pc;

        ++pc;
        if (budget-- == 0u) {
            return V9X_SM_INVALID;
        }
        switch (inst->op) {
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_DEFI:
        case V9X_SM_OP_DEFB:
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_COMMENT:
            continue;
        case V9X_SM_OP_END:
            v9x_sm_vs_range(output);
            return V9X_SM_OK;
        default:
            break;
        }
        if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u) {
            return V9X_SM_UNSUPPORTED;
        }
        if (v9x_sm_vs_is_flow(inst->op)) {
            v9x_u32 status = v9x_sm_vs_flow(&s, program, inst, at, &pc,
                                            &stop);

            if (status != V9X_SM_OK) {
                return status;
            }
            continue;
        }
        if (!v9x_sm_vs_compute(&s, inst, value)) {
            return V9X_SM_UNSUPPORTED;
        }
        if (s.active != 0u) {
            v9x_sm_vs_write(&s, inst, value);
        }
    }
    v9x_sm_vs_range(output);
    return V9X_SM_OK;
}
