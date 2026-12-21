/*
 * The vertex shader reference interpreter (host only): vs_1_1 over one
 * vertex, the rules the GCN vertex shader translator is held to (step 4
 * of docs\plans\ati-gcn-hardware-vertex-processing.md). The pixel shader
 * interpreter (d3d_shader9_ref.c) runs a quad of four lanes and has no
 * address or output registers; this one shares its parser and maths, not
 * its state.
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
 *   mov a0.x     a0 = floor(x). vs_1_1's rounding is recalled from the
 *                DX8 reference, unmeasured against the runtime's software
 *                path.
 * The scalar instructions read their source's first swizzled channel and
 * replicate the result.
 */
#include "velocity9x/shader9.h"
#include "d3d_sm_math.h"

#define V9X_SM_VS_TEMPS   12u
#define V9X_SM_VS_CONSTS  256u
#define V9X_SM_VS_TEXOUT  8u
/* The RASTOUT registers (vs_1_1 registers page). */
#define V9X_SM_VS_RAST_POS 0u
#define V9X_SM_VS_RAST_FOG 1u
#define V9X_SM_VS_RAST_PTS 2u
/* lit's power is held to this (lit page). */
#define V9X_SM_VS_LIT_LIMIT 127.9961f

typedef struct v9x_sm_vs_state {
    const V9X_SM_VS_INPUT *input;
    V9X_SM_VS_OUTPUT *output;
    float r[V9X_SM_VS_TEMPS][4];
    float c[V9X_SM_VS_CONSTS][4];
    v9x_u32 c_count;
    v9x_s32 a0;
} V9X_SM_VS_STATE;

static float v9x_sm_vs_abs(float x)
{
    return x < 0.0f ? -x : x;
}

/* A register's four components, row offset on (the matrix forms), before
 * swizzle and modifier. An index outside its file reads 0. */
static void v9x_sm_vs_fetch(const V9X_SM_VS_STATE *s, const V9X_SM_REG *reg,
                            v9x_u32 offset, float out[4])
{
    v9x_s32 index = (v9x_s32)reg->index + (v9x_s32)offset;
    v9x_u32 k;

    for (k = 0u; k < 4u; ++k) {
        out[k] = 0.0f;
    }
    if (reg->rel != 0u) {
        index += s->a0;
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
            out[k] = (float)s->a0;
            break;
        default:
            break;
        }
    }
}

/* A source: register, swizzle, then vs_1_1's one modifier, negation. */
static void v9x_sm_vs_source(const V9X_SM_VS_STATE *s, const V9X_SM_REG *reg,
                             v9x_u32 offset, float out[4])
{
    float raw[4];
    v9x_u32 k;

    v9x_sm_vs_fetch(s, reg, offset, raw);
    for (k = 0u; k < 4u; ++k) {
        float x = raw[(reg->swizzle >> (2u * k)) & 3u];

        out[k] = reg->mod == V9X_SM_SRC_NEG ? -x : x;
    }
}

/* The result into the destination, each channel its mask names. */
static void v9x_sm_vs_write(V9X_SM_VS_STATE *s, const V9X_SM_REG *dst,
                            const float value[4])
{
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
        /* a0.x: floor (the file's rule above). */
        if ((dst->mask & 1u) != 0u) {
            s->a0 = (v9x_s32)v9x_sm_floor(value[0]);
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

v9x_u32 v9x_sm_run_vs(const V9X_SM_PROGRAM *program,
                      const V9X_SM_CONSTANTS *constants,
                      const V9X_SM_VS_INPUT *input,
                      V9X_SM_VS_OUTPUT *output)
{
    static V9X_SM_VS_STATE s;
    float value[4];
    v9x_u32 i;
    v9x_u32 k;

    if (program == 0 || input == 0 || output == 0 || program->pixel != 0u ||
        program->major != 1u) {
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
    /* The shader's def over the application's (registers page). */
    for (i = 0u; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        union {
            v9x_u32 bits;
            float f;
        } u;

        if (inst->op != V9X_SM_OP_DEF || inst->dst.index >= V9X_SM_VS_CONSTS) {
            continue;
        }
        for (k = 0u; k < 4u; ++k) {
            u.bits = inst->imm[k];
            s.c[inst->dst.index][k] = u.f;
        }
        if (inst->dst.index >= s.c_count) {
            s.c_count = inst->dst.index + 1u;
        }
    }

    for (i = 0u; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        switch (inst->op) {
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_COMMENT:
            continue;
        case V9X_SM_OP_END:
            return V9X_SM_OK;
        default:
            break;
        }
        if (!v9x_sm_vs_compute(&s, inst, value)) {
            return V9X_SM_UNSUPPORTED;
        }
        v9x_sm_vs_write(&s, &inst->dst, value);
    }
    return V9X_SM_OK;
}
