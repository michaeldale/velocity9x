/*
 * The shader reference interpreter (include\velocity9x\shader9.h): a
 * 2.0, 2.x or 3.0 pixel shader over one 2x2 quad.
 *
 * The four lanes run in lock-step under a mask. Every instruction is
 * walked in order whatever the mask, and an inactive lane is written
 * nothing; so a branch is two masks, not two paths, and a texture
 * instruction always has its three neighbours' coordinates for the level
 * of detail, as the hardware's quads do. Loops go back to their first
 * instruction; a break takes its lanes out of the mask until the loop
 * ends.
 *
 * Each instruction's meaning is its Microsoft Learn asm reference page as
 * docs\specifications\ddi9-on-win9x.md section 6 tables it. Where a page
 * is silent the choice is named in a comment: rcp of 0 is +infinity; the
 * derivatives are fine (each row, each column its own); the components
 * sincos leaves "undefined" are left as they were.
 *
 * Host only, like d3d_ps11_ref.c: the oracle the back ends' lowering is
 * held to, never linked into the HAL. No C runtime (d3d_sm_math.h), so a
 * probe built with -zl can link it to judge what it drew.
 */
#include "velocity9x/shader9.h"
#include "d3d_sm_math.h"

#define V9X_SM_REF_TEMPS     32u
#define V9X_SM_REF_CONSTS    256u    /* ps 3.0's 224, rounded up */
#define V9X_SM_REF_INTS      16u
#define V9X_SM_REF_COLOURS   4u
#define V9X_SM_REF_INPUTS    10u
#define V9X_SM_REF_TEXCOORDS 8u
#define V9X_SM_REF_SAMPLERS  16u
#define V9X_SM_REF_NEST      32u
#define V9X_SM_REF_CALLS     8u      /* 4 nest (flow-control page) */
#define V9X_SM_REF_ALL_LANES 0xful
/* rep and loop counts are at most 255 (rep and loop pages). */
#define V9X_SM_REF_MAX_COUNT 255
/* Instructions executed before a shader is called runaway: four nested
 * loops of 255 cannot reach it with a sensible body, a mistake can. */
#define V9X_SM_REF_BUDGET    16000000ul

/* What is open: an if (its lanes for the else), a rep or a loop (count
 * left, first instruction, lanes broken, aL to restore and its step). */
#define V9X_SM_REF_IF        1u
#define V9X_SM_REF_REP       2u
#define V9X_SM_REF_LOOP      3u

typedef struct v9x_sm_ref_frame {
    v9x_u32 kind;
    v9x_u32 saved;
    v9x_u32 other;
    v9x_s32 count;
    v9x_u32 body;
    v9x_u32 broken;
    v9x_s32 al;
    v9x_s32 step;
} V9X_SM_REF_FRAME;

typedef struct v9x_sm_ref_call {
    v9x_u32 back;           /* the instruction after the call */
    v9x_u32 saved;          /* lanes active at the call */
    v9x_u32 depth;          /* control frames open at the call */
} V9X_SM_REF_CALL;

typedef struct v9x_sm_ref {
    const V9X_SM_PROGRAM *program;
    const V9X_SM_QUAD *quad;
    v9x_sm_sample_fn sample;
    void *user;
    V9X_SM_RESULT *result;
    float r[V9X_SM_LANES][V9X_SM_REF_TEMPS][4];
    float c[V9X_SM_REF_CONSTS][4];
    v9x_s32 i[V9X_SM_REF_INTS][4];
    v9x_u32 b[V9X_SM_REF_INTS];
    v9x_u32 p[V9X_SM_LANES][4];
    v9x_u32 sampler_type[V9X_SM_REF_SAMPLERS];
    /* A 1.x shader: its texture registers (written by the texture
     * instructions, read by the arithmetic), the texm3x3 sequence's first
     * two dot products, the stages, and the range it is held to. */
    int ps1x;
    int ps14;               /* 1.4: t# read as coordinates, no tr */
    float tr[V9X_SM_LANES][V9X_SM_REF_TEXCOORDS][4];
    float pad[V9X_SM_LANES][2];
    v9x_u32 pads;
    const V9X_SM_STAGES *stages;
    float max1x;
    v9x_s32 al;
    v9x_u32 mask;
    V9X_SM_REF_FRAME frame[V9X_SM_REF_NEST];
    v9x_u32 depth;
    V9X_SM_REF_CALL call[V9X_SM_REF_CALLS];
    v9x_u32 calls;
} V9X_SM_REF;

static float v9x_sm_ref_abs(float x)
{
    return x < 0.0f ? -x : x;
}

static void v9x_sm_ref_zero(void *memory, v9x_u32 bytes)
{
    v9x_u8 *at = (v9x_u8 *)memory;
    v9x_u32 i;

    for (i = 0ul; i < bytes; ++i) {
        at[i] = 0u;
    }
}

static float v9x_sm_ref_float(v9x_u32 bits)
{
    union {
        v9x_u32 u;
        float f;
    } value;

    value.u = bits;
    return value.f;
}

/* A register's index after its relative address: aL's value added (a0
 * belongs to vertex shaders, not run here). */
static v9x_s32 v9x_sm_ref_index(const V9X_SM_REF *s, const V9X_SM_REG *reg,
                                v9x_u32 offset)
{
    v9x_s32 index = (v9x_s32)reg->index + (v9x_s32)offset;

    if (reg->rel != 0u && reg->rel_file == V9X_SM_FILE_LOOP) {
        index += s->al;
    }
    return index;
}

/* A register's four components for one lane, before swizzle and
 * modifier; offset steps the index for the matrix instructions' rows. An
 * index outside its file reads 0. */
static void v9x_sm_ref_fetch(const V9X_SM_REF *s, v9x_u32 lane,
                             const V9X_SM_REG *reg, v9x_u32 offset,
                             float out[4])
{
    v9x_s32 index = v9x_sm_ref_index(s, reg, offset);
    v9x_u32 k;

    for (k = 0ul; k < 4ul; ++k) {
        out[k] = 0.0f;
    }
    if (index < 0) {
        return;
    }
    switch (reg->file) {
    case V9X_SM_FILE_TEMP:
        if ((v9x_u32)index < V9X_SM_REF_TEMPS) {
            for (k = 0ul; k < 4ul; ++k) {
                out[k] = s->r[lane][index][k];
            }
        }
        break;
    case V9X_SM_FILE_INPUT:
        if ((v9x_u32)index < V9X_SM_REF_INPUTS) {
            for (k = 0ul; k < 4ul; ++k) {
                out[k] = s->quad->v[lane][index][k];
            }
        }
        break;
    case V9X_SM_FILE_CONST:
        if ((v9x_u32)index < V9X_SM_REF_CONSTS) {
            for (k = 0ul; k < 4ul; ++k) {
                out[k] = s->c[index][k];
                /* 1.x constants are held where they are read to -1..1,
                 * the registers page's c# range at every 1.x version,
                 * whatever PixelShader1xMaxValue is (at 1.0, the 1.1
                 * rule of ddi8-on-win9x.md section 6 is the same). */
                if (s->ps1x) {
                    out[k] = out[k] < -1.0f ? -1.0f :
                             (out[k] > 1.0f ? 1.0f : out[k]);
                }
            }
        }
        break;
    case V9X_SM_FILE_TEXTURE:
        if ((v9x_u32)index < V9X_SM_REF_TEXCOORDS) {
            for (k = 0ul; k < 4ul; ++k) {
                out[k] = s->ps1x && !s->ps14 ? s->tr[lane][index][k]
                                             : s->quad->t[lane][index][k];
            }
        }
        break;
    case V9X_SM_FILE_CONSTINT:
        if ((v9x_u32)index < V9X_SM_REF_INTS) {
            for (k = 0ul; k < 4ul; ++k) {
                out[k] = (float)s->i[index][k];
            }
        }
        break;
    case V9X_SM_FILE_CONSTBOOL:
        if ((v9x_u32)index < V9X_SM_REF_INTS) {
            for (k = 0ul; k < 4ul; ++k) {
                out[k] = s->b[index] != 0ul ? 1.0f : 0.0f;
            }
        }
        break;
    case V9X_SM_FILE_LOOP:
        for (k = 0ul; k < 4ul; ++k) {
            out[k] = (float)s->al;
        }
        break;
    case V9X_SM_FILE_MISCTYPE:
        /* vPos x and y (z and w undefined: 0 here), or vFace's sign
         * (ps_3_0 registers page). */
        if (index == 0) {
            out[0] = s->quad->pos[lane][0];
            out[1] = s->quad->pos[lane][1];
        } else if (index == 1) {
            for (k = 0ul; k < 4ul; ++k) {
                out[k] = s->quad->face;
            }
        }
        break;
    case V9X_SM_FILE_PREDICATE:
        for (k = 0ul; k < 4ul; ++k) {
            out[k] = s->p[lane][k] != 0ul ? 1.0f : 0.0f;
        }
        break;
    default:
        break;
    }
}

/* A source operand for one lane: register, swizzle, then modifier. */
static void v9x_sm_ref_source_at(const V9X_SM_REF *s, v9x_u32 lane,
                                 const V9X_SM_REG *reg, v9x_u32 offset,
                                 float out[4])
{
    float raw[4];
    v9x_u32 k;

    v9x_sm_ref_fetch(s, lane, reg, offset, raw);
    for (k = 0ul; k < 4ul; ++k) {
        float x = raw[(reg->swizzle >> (2ul * k)) & 3ul];

        switch (reg->mod) {
        case V9X_SM_SRC_NEG:     x = -x;                       break;
        case V9X_SM_SRC_BIAS:    x = x - 0.5f;                 break;
        case V9X_SM_SRC_BIASNEG: x = -(x - 0.5f);              break;
        case V9X_SM_SRC_SIGN:    x = 2.0f * x - 1.0f;          break;
        case V9X_SM_SRC_SIGNNEG: x = -(2.0f * x - 1.0f);       break;
        case V9X_SM_SRC_COMP:    x = 1.0f - x;                 break;
        case V9X_SM_SRC_X2:      x = 2.0f * x;                 break;
        case V9X_SM_SRC_X2NEG:   x = -2.0f * x;                break;
        case V9X_SM_SRC_ABS:     x = v9x_sm_ref_abs(x);        break;
        case V9X_SM_SRC_ABSNEG:  x = -v9x_sm_ref_abs(x);       break;
        case V9X_SM_SRC_NOT:     x = x != 0.0f ? 0.0f : 1.0f;  break;
        default:                                               break;
        }
        out[k] = x;
    }
}

static void v9x_sm_ref_source(const V9X_SM_REF *s, v9x_u32 lane,
                              const V9X_SM_REG *reg, float out[4])
{
    v9x_sm_ref_source_at(s, lane, reg, 0ul, out);
}

/* Whether a predicated instruction writes channel k of lane: the
 * predicate source's swizzled channel, negated by its NOT modifier. */
static int v9x_sm_ref_predicate(const V9X_SM_REF *s, const V9X_SM_INST *inst,
                                v9x_u32 lane, v9x_u32 k)
{
    float value[4];

    if ((inst->flags & V9X_SM_INST_PREDICATED) == 0u) {
        return 1;
    }
    v9x_sm_ref_source(s, lane, &inst->pred, value);
    return value[k] != 0.0f;
}

/*
 * The result of one lane into the destination: saturate, then each
 * channel the mask and predicate allow. oDepth takes the replicated value
 * and records it written; oC# go to the result.
 */
static void v9x_sm_ref_write(V9X_SM_REF *s, const V9X_SM_INST *inst,
                             v9x_u32 lane, const float value[4])
{
    const V9X_SM_REG *dst = &inst->dst;
    v9x_s32 index = v9x_sm_ref_index(s, dst, 0ul);
    float *target = 0;
    v9x_u32 k;

    if (index < 0) {
        return;
    }
    if (dst->file == V9X_SM_FILE_DEPTHOUT) {
        float d = value[0];

        if (!v9x_sm_ref_predicate(s, inst, lane, 0ul)) {
            return;
        }
        if ((dst->mod & V9X_SM_DST_SAT) != 0u) {
            d = d < 0.0f ? 0.0f : (d > 1.0f ? 1.0f : d);
        }
        s->result->depth[lane] = d;
        s->result->depth_written |= 1ul << lane;
        return;
    }
    if (dst->file == V9X_SM_FILE_TEMP &&
        (v9x_u32)index < V9X_SM_REF_TEMPS) {
        target = s->r[lane][index];
    } else if (dst->file == V9X_SM_FILE_TEXTURE && s->ps1x &&
               (v9x_u32)index < V9X_SM_REF_TEXCOORDS) {
        target = s->tr[lane][index];
    } else if (dst->file == V9X_SM_FILE_COLOROUT &&
               (v9x_u32)index < V9X_SM_REF_COLOURS) {
        target = s->result->oc[lane][index];
    }
    if (target == 0) {
        return;
    }
    for (k = 0ul; k < 4ul; ++k) {
        float x = value[k];

        if ((dst->mask & (1u << k)) == 0u ||
            !v9x_sm_ref_predicate(s, inst, lane, k)) {
            continue;
        }
        if ((dst->mod & V9X_SM_DST_SAT) != 0u) {
            x = x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
        }
        target[k] = x;
    }
}

static int v9x_sm_ref_compare(v9x_u32 how, float a, float b)
{
    switch (how) {
    case V9X_SM_CMP_GT: return a > b;
    case V9X_SM_CMP_EQ: return a == b;
    case V9X_SM_CMP_GE: return a >= b;
    case V9X_SM_CMP_LT: return a < b;
    case V9X_SM_CMP_NE: return a != b;
    case V9X_SM_CMP_LE: return a <= b;
    default:            return 0;
    }
}

/* The lanes for which a flow-control condition holds: a boolean constant
 * (uniform), the predicate's first swizzled channel, or src0.x compared
 * with src1.x (ifc, breakc). */
static v9x_u32 v9x_sm_ref_condition(const V9X_SM_REF *s,
                                    const V9X_SM_INST *inst)
{
    v9x_u32 lanes = 0ul;
    v9x_u32 lane;

    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        float a[4];
        float b[4];
        int holds;

        v9x_sm_ref_source(s, lane, &inst->src[0], a);
        if (inst->sources == 2u) {
            v9x_sm_ref_source(s, lane, &inst->src[1], b);
            holds = v9x_sm_ref_compare(inst->control, a[0], b[0]);
        } else {
            holds = a[0] != 0.0f;
        }
        if (holds) {
            lanes |= 1ul << lane;
        }
    }
    return lanes;
}

/* The lanes broken out of the innermost open rep or loop. */
static v9x_u32 v9x_sm_ref_broken(const V9X_SM_REF *s)
{
    v9x_u32 at = s->depth;

    while (at > 0ul) {
        --at;
        if (s->frame[at].kind != V9X_SM_REF_IF) {
            return s->frame[at].broken;
        }
    }
    return 0ul;
}

/*
 * A texture instruction for every lane: the coordinates (over w for
 * texldp), their derivatives across the quad (texldd's own src2 and
 * src3), then one lookup for each active lane. ps 3.0 swizzles the result
 * by the sampler operand's swizzle (texld page).
 */
static v9x_u32 v9x_sm_ref_texture(V9X_SM_REF *s, const V9X_SM_INST *inst)
{
    float coord[V9X_SM_LANES][4];
    float grad[V9X_SM_LANES][2][4];
    v9x_u32 sampler = inst->src[1].index;
    v9x_u32 lane;
    v9x_u32 k;

    if (s->sample == 0) {
        return V9X_SM_INVALID;
    }
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        v9x_sm_ref_source(s, lane, &inst->src[0], coord[lane]);
        if (inst->op == V9X_SM_OP_TEX &&
            (inst->control & V9X_SM_TEX_PROJECT) != 0u) {
            float w = coord[lane][3];

            for (k = 0ul; k < 4ul; ++k) {
                coord[lane][k] = coord[lane][k] / w;
            }
        }
        if (inst->op == V9X_SM_OP_TEXLDD) {
            v9x_sm_ref_source(s, lane, &inst->src[2], grad[lane][0]);
            v9x_sm_ref_source(s, lane, &inst->src[3], grad[lane][1]);
        }
    }
    if (inst->op != V9X_SM_OP_TEXLDD) {
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            v9x_u32 left = lane & 2ul;
            v9x_u32 top = lane & 1ul;

            for (k = 0ul; k < 4ul; ++k) {
                grad[lane][0][k] = coord[left + 1ul][k] - coord[left][k];
                grad[lane][1][k] = coord[top + 2ul][k] - coord[top][k];
            }
        }
    }
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        V9X_SM_TEXREQ req;
        float rgba[4];
        float out[4];

        if ((s->mask & (1ul << lane)) == 0ul) {
            continue;
        }
        req.lane = lane;
        req.sampler = sampler;
        req.type = sampler < V9X_SM_REF_SAMPLERS ? s->sampler_type[sampler]
                                                 : 0ul;
        req.lod = V9X_SM_LOD_IMPLICIT;
        req.value = 0.0f;
        if (inst->op == V9X_SM_OP_TEXLDL) {
            req.lod = V9X_SM_LOD_EXPLICIT;
            req.value = coord[lane][3];
        } else if (inst->op == V9X_SM_OP_TEXLDD) {
            req.lod = V9X_SM_LOD_GRADIENTS;
        } else if ((inst->control & V9X_SM_TEX_BIAS) != 0u) {
            req.lod = V9X_SM_LOD_BIASED;
            req.value = coord[lane][3];
        }
        for (k = 0ul; k < 4ul; ++k) {
            req.coord[k] = coord[lane][k];
            req.ddx[k] = grad[lane][0][k];
            req.ddy[k] = grad[lane][1][k];
        }
        s->sample(s->user, &req, rgba);
        for (k = 0ul; k < 4ul; ++k) {
            out[k] = rgba[(inst->src[1].swizzle >> (2ul * k)) & 3ul];
        }
        v9x_sm_ref_write(s, inst, lane, out);
    }
    return V9X_SM_OK;
}

/* One arithmetic instruction for one lane, into out. 0 for an opcode
 * this does not run. */
static int v9x_sm_ref_arithmetic(const V9X_SM_REF *s, const V9X_SM_INST *inst,
                                 v9x_u32 lane, float out[4])
{
    float a[4];
    float b[4];
    float c[4];
    float x = 0.0f;
    v9x_u32 k;

    v9x_sm_ref_zero(a, sizeof(a));
    v9x_sm_ref_zero(b, sizeof(b));
    v9x_sm_ref_zero(c, sizeof(c));
    if (inst->sources > 0u) {
        v9x_sm_ref_source(s, lane, &inst->src[0], a);
    }
    if (inst->sources > 1u && inst->op != V9X_SM_OP_M4X4 &&
        inst->op != V9X_SM_OP_M4X3 && inst->op != V9X_SM_OP_M3X4 &&
        inst->op != V9X_SM_OP_M3X3 && inst->op != V9X_SM_OP_M3X2) {
        v9x_sm_ref_source(s, lane, &inst->src[1], b);
    }
    if (inst->sources > 2u) {
        v9x_sm_ref_source(s, lane, &inst->src[2], c);
    }
    for (k = 0ul; k < 4ul; ++k) {
        out[k] = 0.0f;
    }

    switch (inst->op) {
    case V9X_SM_OP_MOV:
        for (k = 0ul; k < 4ul; ++k) {
            out[k] = a[k];
        }
        return 1;
    case V9X_SM_OP_ADD:
    case V9X_SM_OP_SUB:
    case V9X_SM_OP_MUL:
    case V9X_SM_OP_MAD:
    case V9X_SM_OP_MIN:
    case V9X_SM_OP_MAX:
    case V9X_SM_OP_LRP:
    case V9X_SM_OP_CMP:
    case V9X_SM_OP_CND:
    case V9X_SM_OP_FRC:
    case V9X_SM_OP_ABS:
        for (k = 0ul; k < 4ul; ++k) {
            switch (inst->op) {
            case V9X_SM_OP_ADD: out[k] = a[k] + b[k];                 break;
            case V9X_SM_OP_SUB: out[k] = a[k] - b[k];                 break;
            case V9X_SM_OP_MUL: out[k] = a[k] * b[k];                 break;
            case V9X_SM_OP_MAD: out[k] = a[k] * b[k] + c[k];          break;
            case V9X_SM_OP_MIN: out[k] = a[k] < b[k] ? a[k] : b[k];   break;
            case V9X_SM_OP_MAX: out[k] = a[k] >= b[k] ? a[k] : b[k];  break;
            /* lrp page: src0 * src1 + (1 - src0) * src2. */
            case V9X_SM_OP_LRP:
                out[k] = a[k] * b[k] + (1.0f - a[k]) * c[k];
                break;
            /* cmp page: src1 where src0 >= 0, else src2. */
            case V9X_SM_OP_CMP: out[k] = a[k] >= 0.0f ? b[k] : c[k];  break;
            /* 1.x cnd: src1 where src0 > 0.5, strictly (ddi8-on-win9x.md
             * section 6). */
            case V9X_SM_OP_CND: out[k] = a[k] > 0.5f ? b[k] : c[k];   break;
            /* frc page: x - floor(x). */
            case V9X_SM_OP_FRC: out[k] = a[k] - v9x_sm_floor(a[k]);   break;
            default:            out[k] = v9x_sm_ref_abs(a[k]);        break;
            }
        }
        return 1;
    case V9X_SM_OP_SLT:
    case V9X_SM_OP_SGE:
        for (k = 0ul; k < 4ul; ++k) {
            int lt = a[k] < b[k];

            out[k] = (inst->op == V9X_SM_OP_SLT ? lt : !lt) ? 1.0f : 0.0f;
        }
        return 1;
    case V9X_SM_OP_DP3:
    case V9X_SM_OP_DP4:
        x = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
        if (inst->op == V9X_SM_OP_DP4) {
            x += a[3] * b[3];
        }
        break;
    /* dp2add page: src0.x src1.x + src0.y src1.y + src2's replicate. */
    case V9X_SM_OP_DP2ADD:
        x = a[0] * b[0] + a[1] * b[1] + c[0];
        break;
    /* rcp page: 1/x, 1 exact, 0 infinity (positive here; the page gives
     * no sign). */
    case V9X_SM_OP_RCP:
        x = a[0] == 0.0f ? v9x_sm_infinity() : 1.0f / a[0];
        break;
    /* rsq page: 1/sqrt(|x|), 0 infinity. */
    case V9X_SM_OP_RSQ:
        x = v9x_sm_ref_abs(a[0]);
        x = x == 0.0f ? v9x_sm_infinity() : 1.0f / v9x_sm_sqrt(x);
        break;
    /* exp page: 2^x. */
    case V9X_SM_OP_EXP:
    case V9X_SM_OP_EXPP:
        x = v9x_sm_exp2(a[0]);
        break;
    /* log page: log2|x|, -FLT_MAX for 0. */
    case V9X_SM_OP_LOG:
    case V9X_SM_OP_LOGP:
        x = v9x_sm_ref_abs(a[0]);
        x = x != 0.0f ? v9x_sm_log2(x) : -v9x_sm_flt_max();
        break;
    /* pow page: |src0|^src1. 0 to a positive power is 0, to 0 is 1 (the
     * page states neither). */
    case V9X_SM_OP_POW:
        x = v9x_sm_ref_abs(a[0]);
        if (x == 0.0f) {
            x = b[0] > 0.0f ? 0.0f : (b[0] == 0.0f ? 1.0f
                                                   : v9x_sm_infinity());
        } else {
            x = v9x_sm_exp2(b[0] * v9x_sm_log2(x));
        }
        break;
    /* nrm page: all four by 1/sqrt(x^2 + y^2 + z^2), FLT_MAX for 0. */
    case V9X_SM_OP_NRM:
        x = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
        x = x != 0.0f ? 1.0f / v9x_sm_sqrt(x) : v9x_sm_flt_max();
        for (k = 0ul; k < 4ul; ++k) {
            out[k] = a[k] * x;
        }
        return 1;
    /* crs page: the right-handed cross of xyz; w is not written. */
    case V9X_SM_OP_CRS:
        out[0] = a[1] * b[2] - a[2] * b[1];
        out[1] = a[2] * b[0] - a[0] * b[2];
        out[2] = a[0] * b[1] - a[1] * b[0];
        out[3] = 0.0f;
        return 1;
    /* bem page (1.4): r = src0.r + M00 src1.r + M10 src1.g, g = src0.g +
     * M01 src1.r + M11 src1.g, M the bump matrix of the stage the
     * destination's number names. */
    case V9X_SM_OP_BEM:
    {
        v9x_u32 n = inst->dst.index;
        const float *m = s->stages != 0 && n < 8ul ? s->stages->bump[n] : 0;

        out[0] = a[0] + (m != 0 ? m[0] * b[0] + m[2] * b[1] : 0.0f);
        out[1] = a[1] + (m != 0 ? m[1] * b[0] + m[3] * b[1] : 0.0f);
        return 1;
    }
    /* sincos page: x the cosine, y the sine of src0's replicate. */
    case V9X_SM_OP_SINCOS:
        out[0] = v9x_sm_cos(a[0]);
        out[1] = v9x_sm_sin(a[0]);
        return 1;
    /* The matrix forms: a row per register from src1 (dp4 for the 4
     * column forms, dp3 for the 3). */
    case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M4X3:
    case V9X_SM_OP_M3X4:
    case V9X_SM_OP_M3X3:
    case V9X_SM_OP_M3X2:
    {
        v9x_u32 rows = inst->op == V9X_SM_OP_M4X4 ||
                       inst->op == V9X_SM_OP_M3X4 ? 4ul :
                       inst->op == V9X_SM_OP_M3X2 ? 2ul : 3ul;
        int four = inst->op == V9X_SM_OP_M4X4 || inst->op == V9X_SM_OP_M4X3;
        v9x_u32 row;

        for (row = 0ul; row < rows; ++row) {
            v9x_sm_ref_source_at(s, lane, &inst->src[1], row, b);
            out[row] = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] +
                       (four ? a[3] * b[3] : 0.0f);
        }
        return 1;
    }
    default:
        return 0;
    }
    /* The scalar results replicate to every channel. */
    for (k = 0ul; k < 4ul; ++k) {
        out[k] = x;
    }
    return 1;
}

/* Where label n is, or count when it is not there. */
static v9x_u32 v9x_sm_ref_label(const V9X_SM_PROGRAM *program, v9x_u32 n)
{
    v9x_u32 at;

    for (at = 0ul; at < program->count; ++at) {
        if (program->inst[at].op == V9X_SM_OP_LABEL &&
            program->inst[at].src[0].index == n) {
            return at;
        }
    }
    return program->count;
}

/* The constants: the application's, then the shader's def, defi and defb
 * over them; and each declared sampler's texture type. */
static void v9x_sm_ref_setup(V9X_SM_REF *s, const V9X_SM_CONSTANTS *k)
{
    const V9X_SM_PROGRAM *program = s->program;
    v9x_u32 at;
    v9x_u32 j;

    for (at = 0ul; at < V9X_SM_REF_CONSTS && k->c != 0 && at < k->c_count;
         ++at) {
        for (j = 0ul; j < 4ul; ++j) {
            s->c[at][j] = k->c[at][j];
        }
    }
    for (at = 0ul; at < V9X_SM_REF_INTS; ++at) {
        for (j = 0ul; j < 4ul; ++j) {
            s->i[at][j] = k->i[at][j];
        }
        s->b[at] = k->b[at];
    }
    for (at = 0ul; at < program->count; ++at) {
        const V9X_SM_INST *inst = &program->inst[at];
        v9x_u32 n = inst->dst.index;

        if (inst->op == V9X_SM_OP_DEF && n < V9X_SM_REF_CONSTS) {
            for (j = 0ul; j < 4ul; ++j) {
                s->c[n][j] = v9x_sm_ref_float(inst->imm[j]);
            }
        } else if (inst->op == V9X_SM_OP_DEFI && n < V9X_SM_REF_INTS) {
            for (j = 0ul; j < 4ul; ++j) {
                s->i[n][j] = (v9x_s32)inst->imm[j];
            }
        } else if (inst->op == V9X_SM_OP_DEFB && n < V9X_SM_REF_INTS) {
            s->b[n] = inst->imm[0] != 0ul ? 1ul : 0ul;
        } else if (inst->op == V9X_SM_OP_DCL &&
                   inst->dst.file == V9X_SM_FILE_SAMPLER &&
                   n < V9X_SM_REF_SAMPLERS) {
            s->sampler_type[n] = inst->imm[2];
        }
    }
}

/* A rep or loop count, as the pages bound it. */
static v9x_s32 v9x_sm_ref_count(v9x_s32 count)
{
    return count < 0 ? 0 : (count > V9X_SM_REF_MAX_COUNT
                                ? V9X_SM_REF_MAX_COUNT : count);
}

/*
 * The flow-control instructions. *pc is the next instruction to run and
 * may be moved; *stop is set at the end of the main program (its ret, or
 * the first label reached without a call).
 */
static v9x_u32 v9x_sm_ref_flow(V9X_SM_REF *s, const V9X_SM_INST *inst,
                               v9x_u32 at, v9x_u32 *pc, int *stop)
{
    V9X_SM_REF_FRAME *f;
    v9x_u32 lanes;

    switch (inst->op) {
    case V9X_SM_OP_IF:
    case V9X_SM_OP_IFC:
        if (s->depth >= V9X_SM_REF_NEST) {
            return V9X_SM_INVALID;
        }
        lanes = v9x_sm_ref_condition(s, inst);
        f = &s->frame[s->depth++];
        f->kind = V9X_SM_REF_IF;
        f->saved = s->mask;
        f->other = s->mask & ~lanes;
        s->mask &= lanes;
        return V9X_SM_OK;

    case V9X_SM_OP_ELSE:
        f = &s->frame[s->depth - 1ul];
        s->mask = f->other & ~v9x_sm_ref_broken(s);
        return V9X_SM_OK;

    case V9X_SM_OP_ENDIF:
        f = &s->frame[--s->depth];
        s->mask = f->saved & ~v9x_sm_ref_broken(s);
        return V9X_SM_OK;

    case V9X_SM_OP_REP:
    case V9X_SM_OP_LOOP:
    {
        const V9X_SM_REG *counter = inst->op == V9X_SM_OP_REP ? &inst->src[0]
                                                               : &inst->src[1];
        const v9x_s32 *i = counter->index < V9X_SM_REF_INTS
                               ? s->i[counter->index] : 0;

        if (s->depth >= V9X_SM_REF_NEST || i == 0) {
            return V9X_SM_INVALID;
        }
        f = &s->frame[s->depth++];
        f->kind = inst->op == V9X_SM_OP_REP ? V9X_SM_REF_REP
                                            : V9X_SM_REF_LOOP;
        f->saved = s->mask;
        f->broken = 0ul;
        f->body = at + 1ul;
        f->count = v9x_sm_ref_count(i[0]);
        f->al = s->al;
        f->step = i[2];
        if (inst->op == V9X_SM_OP_LOOP) {
            s->al = i[1];
        }
        /* A loop of no turns, or one no lane enters, is walked once with
         * no lane active, so its end is found. */
        if (f->count == 0 || s->mask == 0ul) {
            f->count = 1;
            s->mask = 0ul;
        }
        return V9X_SM_OK;
    }

    case V9X_SM_OP_ENDREP:
    case V9X_SM_OP_ENDLOOP:
        f = &s->frame[s->depth - 1ul];
        --f->count;
        if (f->kind == V9X_SM_REF_LOOP) {
            s->al += f->step;
        }
        s->mask = f->saved & ~f->broken;
        if (f->count > 0 && s->mask != 0ul) {
            *pc = f->body;
            return V9X_SM_OK;
        }
        if (f->kind == V9X_SM_REF_LOOP) {
            s->al = f->al;
        }
        --s->depth;
        s->mask = f->saved & ~v9x_sm_ref_broken(s);
        return V9X_SM_OK;

    case V9X_SM_OP_BREAK:
    case V9X_SM_OP_BREAKC:
    case V9X_SM_OP_BREAKP:
    {
        v9x_u32 depth = s->depth;

        lanes = inst->op == V9X_SM_OP_BREAK ? V9X_SM_REF_ALL_LANES
                                            : v9x_sm_ref_condition(s, inst);
        lanes &= s->mask;
        while (depth > 0ul && s->frame[depth - 1ul].kind == V9X_SM_REF_IF) {
            --depth;
        }
        if (depth == 0ul) {
            return V9X_SM_INVALID;
        }
        s->frame[depth - 1ul].broken |= lanes;
        s->mask &= ~lanes;
        return V9X_SM_OK;
    }

    case V9X_SM_OP_CALL:
    case V9X_SM_OP_CALLNZ:
    {
        v9x_u32 target = v9x_sm_ref_label(s->program, inst->src[0].index);
        V9X_SM_REF_CALL *call;

        if (s->calls >= V9X_SM_REF_CALLS || target >= s->program->count) {
            return V9X_SM_INVALID;
        }
        call = &s->call[s->calls++];
        call->back = at + 1ul;
        call->saved = s->mask;
        call->depth = s->depth;
        if (inst->op == V9X_SM_OP_CALLNZ) {
            V9X_SM_INST test = *inst;

            test.sources = 1u;
            test.src[0] = inst->src[1];
            s->mask &= v9x_sm_ref_condition(s, &test);
        }
        *pc = target + 1ul;
        return V9X_SM_OK;
    }

    case V9X_SM_OP_RET:
        if (s->calls == 0ul) {
            *stop = 1;
            return V9X_SM_OK;
        }
        --s->calls;
        *pc = s->call[s->calls].back;
        s->mask = s->call[s->calls].saved;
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

static int v9x_sm_ref_is_flow(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_IF:
    case V9X_SM_OP_IFC:
    case V9X_SM_OP_ELSE:
    case V9X_SM_OP_ENDIF:
    case V9X_SM_OP_REP:
    case V9X_SM_OP_ENDREP:
    case V9X_SM_OP_LOOP:
    case V9X_SM_OP_ENDLOOP:
    case V9X_SM_OP_BREAK:
    case V9X_SM_OP_BREAKC:
    case V9X_SM_OP_BREAKP:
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
 * A 1.x lookup for every active lane: coords per lane, their derivatives
 * across the quad, the texture register of stage written with the result
 * (scaled by scale[lane] in rgb when scale is given, texbeml's luminance).
 * A stage's type is 3 for a cube, else 2 for two coordinates and 4 for
 * three (texm3x3tex on a volume).
 */
static v9x_u32 v9x_sm_ref_lookup1x(V9X_SM_REF *s, v9x_u32 stage,
                                   v9x_u32 count,
                                   float coord[V9X_SM_LANES][4],
                                   const float *scale)
{
    v9x_u32 cube = s->stages != 0 &&
                   (s->stages->cube & (1ul << stage)) != 0ul;
    v9x_u32 lane;
    v9x_u32 k;

    if (s->sample == 0) {
        return V9X_SM_INVALID;
    }
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        V9X_SM_TEXREQ req;
        v9x_u32 left = lane & 2ul;
        v9x_u32 top = lane & 1ul;

        if ((s->mask & (1ul << lane)) == 0ul) {
            continue;
        }
        req.lane = lane;
        req.sampler = stage;
        req.type = cube ? 3ul : (count == 2ul ? 2ul : 4ul);
        req.lod = V9X_SM_LOD_IMPLICIT;
        req.value = 0.0f;
        for (k = 0ul; k < 4ul; ++k) {
            req.coord[k] = k < count ? coord[lane][k] : 0.0f;
            req.ddx[k] = k < count ? coord[left + 1ul][k] - coord[left][k]
                                   : 0.0f;
            req.ddy[k] = k < count ? coord[top + 2ul][k] - coord[top][k]
                                   : 0.0f;
        }
        s->sample(s->user, &req, s->tr[lane][stage]);
        if (scale != 0) {
            for (k = 0ul; k < 3ul; ++k) {
                s->tr[lane][stage][k] *= scale[lane];
            }
        }
    }
    return V9X_SM_OK;
}

/*
 * The 1.0/1.1 texture instructions, by the PS 1.1 rules
 * (ddi8-on-win9x.md section 6; d3d_ps11_ref.c makes the same choices):
 * stage N reads coordinate set N; tex and texbem divide u and v by w on a
 * projected stage; texcoord clamps to [0, 1] with w 1; texkill tests the
 * set, not the register; texbem adds the bump matrix times the source's
 * r and g, texbeml then scales rgb by b times the luminance scale plus
 * its offset, unclamped; texm3x3 dots the set with the source's rgb, the
 * third reflecting the eye vector (a constant, or the three sets' w) for
 * spec and vspec. The 1.1-1.3 rest (ddi9-on-win9x.md section 6's 1.1-1.3
 * table): texreg2ar/gb/rgb sample at the source's channels; texm3x2
 * dots two sets, then samples (tex) or makes depth (depth); texdp3(tex)
 * and texm3x3 dot without a matrix lookup or without any lookup.
 */
static v9x_u32 v9x_sm_ref_texture1x(V9X_SM_REF *s, const V9X_SM_INST *inst)
{
    static const V9X_SM_STAGES none;
    const V9X_SM_STAGES *stages = s->stages != 0 ? s->stages : &none;
    v9x_u32 stage = inst->dst.index;
    float coord[V9X_SM_LANES][4];
    float scale[V9X_SM_LANES];
    int projected = (stages->projected & (1ul << stage)) != 0ul;
    int cube = (stages->cube & (1ul << stage)) != 0ul;
    v9x_u32 lane;
    v9x_u32 k;

    if (stage >= V9X_SM_REF_TEXCOORDS) {
        return V9X_SM_INVALID;
    }
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        const float *tc = s->quad->t[lane][stage];
        float n[4];
        float u = tc[0];
        float v = tc[1];

        if (projected) {
            u /= tc[3];
            v /= tc[3];
        }
        switch (inst->op) {
        case V9X_SM_OP_TEX:
            coord[lane][0] = cube ? tc[0] : u;
            coord[lane][1] = cube ? tc[1] : v;
            coord[lane][2] = tc[2];
            break;

        case V9X_SM_OP_TEXCOORD:
            if ((s->mask & (1ul << lane)) != 0ul) {
                for (k = 0ul; k < 3ul; ++k) {
                    s->tr[lane][stage][k] = tc[k] < 0.0f ? 0.0f :
                                            (tc[k] > 1.0f ? 1.0f : tc[k]);
                }
                s->tr[lane][stage][3] = 1.0f;
            }
            break;

        case V9X_SM_OP_TEXKILL:
            if ((s->mask & (1ul << lane)) != 0ul &&
                (tc[0] < 0.0f || tc[1] < 0.0f || tc[2] < 0.0f)) {
                s->result->killed |= 1ul << lane;
            }
            break;

        case V9X_SM_OP_TEXBEM:
        case V9X_SM_OP_TEXBEML:
        {
            const float *m = stages->bump[stage];

            v9x_sm_ref_source(s, lane, &inst->src[0], n);
            coord[lane][0] = u + m[0] * n[0] + m[2] * n[1];
            coord[lane][1] = v + m[1] * n[0] + m[3] * n[1];
            scale[lane] = n[2] * stages->luminance[stage][0] +
                          stages->luminance[stage][1];
            break;
        }

        case V9X_SM_OP_TEXM3X2PAD:
        case V9X_SM_OP_TEXM3X3PAD:
            v9x_sm_ref_source(s, lane, &inst->src[0], n);
            s->pad[lane][s->pads & 1ul] = tc[0] * n[0] + tc[1] * n[1] +
                                          tc[2] * n[2];
            break;

        /* texreg2ar, texreg2gb, texreg2rgb pages: the source's (a, r),
         * (g, b) or (r, g, b) as coordinates. */
        case V9X_SM_OP_TEXREG2AR:
        case V9X_SM_OP_TEXREG2GB:
        case V9X_SM_OP_TEXREG2RGB:
            v9x_sm_ref_source(s, lane, &inst->src[0], n);
            coord[lane][0] = inst->op == V9X_SM_OP_TEXREG2AR ? n[3] :
                             (inst->op == V9X_SM_OP_TEXREG2GB ? n[1] : n[0]);
            coord[lane][1] = inst->op == V9X_SM_OP_TEXREG2AR ? n[0] :
                             (inst->op == V9X_SM_OP_TEXREG2GB ? n[2] : n[1]);
            coord[lane][2] = n[2];
            break;

        /* texdp3tex page: (set . n, 0, 0); texdp3 page: set . n into all
         * four channels of the register, no lookup. */
        case V9X_SM_OP_TEXDP3TEX:
        case V9X_SM_OP_TEXDP3:
        {
            float d;

            v9x_sm_ref_source(s, lane, &inst->src[0], n);
            d = tc[0] * n[0] + tc[1] * n[1] + tc[2] * n[2];
            coord[lane][0] = d;
            coord[lane][1] = 0.0f;
            coord[lane][2] = 0.0f;
            if (inst->op == V9X_SM_OP_TEXDP3 &&
                (s->mask & (1ul << lane)) != 0ul) {
                for (k = 0ul; k < 4ul; ++k) {
                    s->tr[lane][stage][k] = d;
                }
            }
            break;
        }

        /* texm3x2tex page: (pad, set . n); texm3x2depth page (1.3): the
         * depth z / w of the same two, 1 where w is 0; texm3x3 page
         * (1.2): (pad, pad, set . n, 1) into the register, no lookup. */
        case V9X_SM_OP_TEXM3X2TEX:
        case V9X_SM_OP_TEXM3X2DEPTH:
        case V9X_SM_OP_TEXM3X3:
        {
            float d;

            v9x_sm_ref_source(s, lane, &inst->src[0], n);
            d = tc[0] * n[0] + tc[1] * n[1] + tc[2] * n[2];
            coord[lane][0] = s->pad[lane][0];
            coord[lane][1] = d;
            coord[lane][2] = 0.0f;
            if ((s->mask & (1ul << lane)) == 0ul) {
                break;
            }
            if (inst->op == V9X_SM_OP_TEXM3X2DEPTH) {
                s->result->depth[lane] = d == 0.0f ? 1.0f
                                                   : s->pad[lane][0] / d;
                s->result->depth_written |= 1ul << lane;
            } else if (inst->op == V9X_SM_OP_TEXM3X3) {
                s->tr[lane][stage][0] = s->pad[lane][0];
                s->tr[lane][stage][1] = s->pad[lane][1];
                s->tr[lane][stage][2] = d;
                s->tr[lane][stage][3] = 1.0f;
            }
            break;
        }

        default:
        {
            /* The third row, then N itself (tex) or N reflected about the
             * eye vector E: R = 2 (N.E) / (N.N) N - E. */
            float e[4];
            float ne;
            float nn;
            float kk;

            v9x_sm_ref_source(s, lane, &inst->src[0], n);
            coord[lane][0] = s->pad[lane][0];
            coord[lane][1] = s->pad[lane][1];
            coord[lane][2] = tc[0] * n[0] + tc[1] * n[1] + tc[2] * n[2];
            if (inst->op == V9X_SM_OP_TEXM3X3TEX) {
                break;
            }
            if (inst->op == V9X_SM_OP_TEXM3X3VSPEC) {
                e[0] = stage >= 2ul ? s->quad->t[lane][stage - 2ul][3] : 0.0f;
                e[1] = stage >= 1ul ? s->quad->t[lane][stage - 1ul][3] : 0.0f;
                e[2] = tc[3];
            } else {
                v9x_sm_ref_source(s, lane, &inst->src[1], e);
            }
            ne = coord[lane][0] * e[0] + coord[lane][1] * e[1] +
                 coord[lane][2] * e[2];
            nn = coord[lane][0] * coord[lane][0] +
                 coord[lane][1] * coord[lane][1] +
                 coord[lane][2] * coord[lane][2];
            kk = 2.0f * ne / nn;
            for (k = 0ul; k < 3ul; ++k) {
                coord[lane][k] = kk * coord[lane][k] - e[k];
            }
            break;
        }
        }
    }

    switch (inst->op) {
    case V9X_SM_OP_TEX:
        return v9x_sm_ref_lookup1x(s, stage, cube ? 3ul : 2ul, coord, 0);
    case V9X_SM_OP_TEXBEM:
        return v9x_sm_ref_lookup1x(s, stage, 2ul, coord, 0);
    case V9X_SM_OP_TEXBEML:
        return v9x_sm_ref_lookup1x(s, stage, 2ul, coord, scale);
    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXDP3TEX:
        return v9x_sm_ref_lookup1x(s, stage, 2ul, coord, 0);
    case V9X_SM_OP_TEXREG2RGB:
        return v9x_sm_ref_lookup1x(s, stage, cube ? 3ul : 2ul, coord, 0);
    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X3PAD:
        ++s->pads;
        return V9X_SM_OK;
    case V9X_SM_OP_TEXM3X2TEX:
        s->pads = 0ul;
        return v9x_sm_ref_lookup1x(s, stage, 2ul, coord, 0);
    case V9X_SM_OP_TEXM3X2DEPTH:
    case V9X_SM_OP_TEXM3X3:
        s->pads = 0ul;
        return V9X_SM_OK;
    case V9X_SM_OP_TEXM3X3TEX:
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
        s->pads = 0ul;
        return v9x_sm_ref_lookup1x(s, stage, 3ul, coord, 0);
    default:
        return V9X_SM_OK;
    }
}

static int v9x_sm_ref_is_texture1x(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXCOORD:
    case V9X_SM_OP_TEXKILL:
    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
    case V9X_SM_OP_TEXM3X3PAD:
    case V9X_SM_OP_TEXM3X3TEX:
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXREG2RGB:
    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X2TEX:
    case V9X_SM_OP_TEXM3X2DEPTH:
    case V9X_SM_OP_TEXM3X3:
    case V9X_SM_OP_TEXDP3:
    case V9X_SM_OP_TEXDP3TEX:
        return 1;
    default:
        return 0;
    }
}

/*
 * One arithmetic instruction for every lane, into in. A 1.x result is
 * then shifted (_x2, _x4, _x8, _d2, _d4, _d8) and saturated, or held to
 * the shader's range (ddi8-on-win9x.md section 6). 0 for an opcode this
 * does not run.
 */
static int v9x_sm_ref_compute(const V9X_SM_REF *s, const V9X_SM_INST *inst,
                              float in[V9X_SM_LANES][4])
{
    static const float shifts[16] = {
        1.0f, 2.0f, 4.0f, 8.0f, 1.0f, 1.0f, 1.0f, 1.0f,
        1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.125f, 0.25f, 0.5f
    };
    v9x_u32 lane;
    v9x_u32 k;

    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        if (!v9x_sm_ref_arithmetic(s, inst, lane, in[lane])) {
            return 0;
        }
        if (!s->ps1x) {
            continue;
        }
        for (k = 0ul; k < 4ul; ++k) {
            float x = in[lane][k] * shifts[inst->dst.shift & 15u];
            float low = (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? 0.0f
                                                              : -s->max1x;
            float high = (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? 1.0f
                                                               : s->max1x;

            /* NaN goes to the low end, as d3d_ps11_ref.c's clamp does. */
            in[lane][k] = !(x > low) ? low : (x > high ? high : x);
        }
    }
    return 1;
}

/*
 * A 1.4 texld or texcrd source for one lane: the register swizzled, then
 * _dz or _dw (modifiers page: x and y over z or w, each 1 where the
 * divisor is 0; z and w undefined, left as read here).
 */
static void v9x_sm_ref_coord14(const V9X_SM_REF *s, v9x_u32 lane,
                               const V9X_SM_REG *src, float out[4])
{
    V9X_SM_REG reg = *src;
    float d;

    reg.mod = V9X_SM_SRC_NONE;
    v9x_sm_ref_source(s, lane, &reg, out);
    if (src->mod != V9X_SM_SRC_DZ && src->mod != V9X_SM_SRC_DW) {
        return;
    }
    d = src->mod == V9X_SM_SRC_DZ ? out[2] : out[3];
    out[0] = d == 0.0f ? 1.0f : out[0] / d;
    out[1] = d == 0.0f ? 1.0f : out[1] / d;
}

/*
 * The 1.4 texture instructions (docs\specifications\ddi9-on-win9x.md
 * section 6): texld samples stage N, the destination's number, at the
 * source's coordinates (a cube stage's three, else two; the projected
 * flag ignored); texcrd copies them; texdepth makes r5.r / r5.g the
 * pixel's depth, 1 where r5.g is 0.
 */
static v9x_u32 v9x_sm_ref_texture14(V9X_SM_REF *s, const V9X_SM_INST *inst)
{
    float coord[V9X_SM_LANES][4];
    v9x_u32 stage = inst->dst.index;
    v9x_u32 cube = s->stages != 0 && stage < 8ul &&
                   (s->stages->cube & (1ul << stage)) != 0ul;
    v9x_u32 lane;
    v9x_u32 k;

    if (inst->op == V9X_SM_OP_TEXDEPTH) {
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            float g = s->r[lane][5][1];

            if ((s->mask & (1ul << lane)) == 0ul) {
                continue;
            }
            s->result->depth[lane] = g == 0.0f ? 1.0f
                                               : s->r[lane][5][0] / g;
            s->result->depth_written |= 1ul << lane;
        }
        return V9X_SM_OK;
    }
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        v9x_sm_ref_coord14(s, lane, &inst->src[0], coord[lane]);
    }
    if (inst->op == V9X_SM_OP_TEXCOORD) {
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            if ((s->mask & (1ul << lane)) != 0ul) {
                v9x_sm_ref_write(s, inst, lane, coord[lane]);
            }
        }
        return V9X_SM_OK;
    }
    if (s->sample == 0) {
        return V9X_SM_INVALID;
    }
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        V9X_SM_TEXREQ req;
        float rgba[4];
        v9x_u32 left = lane & 2ul;
        v9x_u32 top = lane & 1ul;
        v9x_u32 count = cube ? 3ul : 2ul;

        if ((s->mask & (1ul << lane)) == 0ul) {
            continue;
        }
        req.lane = lane;
        req.sampler = stage;
        req.type = cube ? 3ul : 2ul;
        req.lod = V9X_SM_LOD_IMPLICIT;
        req.value = 0.0f;
        for (k = 0ul; k < 4ul; ++k) {
            req.coord[k] = k < count ? coord[lane][k] : 0.0f;
            req.ddx[k] = k < count ? coord[left + 1ul][k] - coord[left][k]
                                   : 0.0f;
            req.ddy[k] = k < count ? coord[top + 2ul][k] - coord[top][k]
                                   : 0.0f;
        }
        s->sample(s->user, &req, rgba);
        v9x_sm_ref_write(s, inst, lane, rgba);
    }
    return V9X_SM_OK;
}

/* One instruction that is neither flow control nor a declaration. */
static v9x_u32 v9x_sm_ref_step(V9X_SM_REF *s, const V9X_SM_INST *inst)
{
    float in[V9X_SM_LANES][4];
    float out[4];
    v9x_u32 lane;
    v9x_u32 k;

    if (s->ps1x && !s->ps14 && v9x_sm_ref_is_texture1x(inst->op)) {
        return v9x_sm_ref_texture1x(s, inst);
    }
    if (s->ps14) {
        switch (inst->op) {
        case V9X_SM_OP_TEX:
        case V9X_SM_OP_TEXCOORD:
        case V9X_SM_OP_TEXDEPTH:
            return v9x_sm_ref_texture14(s, inst);
        /* phase page: the temporaries' alpha does not persist across
         * the marker; 0 here, the page leaving it undefined. */
        case V9X_SM_OP_PHASE:
            for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
                for (k = 0ul; k < V9X_SM_REF_TEMPS; ++k) {
                    s->r[lane][k][3] = 0.0f;
                }
            }
            return V9X_SM_OK;
        default:
            break;
        }
    }
    switch (inst->op) {
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXLDL:
    case V9X_SM_OP_TEXLDD:
        return v9x_sm_ref_texture(s, inst);

    /* texkill page: the pixel goes when any of x, y, z is below 0. */
    case V9X_SM_OP_TEXKILL:
    {
        V9X_SM_REG reg = inst->dst;

        reg.swizzle = 0xe4u;
        reg.mod = V9X_SM_SRC_NONE;
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            float t[4];

            if ((s->mask & (1ul << lane)) == 0ul) {
                continue;
            }
            v9x_sm_ref_source(s, lane, &reg, t);
            if (t[0] < 0.0f || t[1] < 0.0f || t[2] < 0.0f) {
                s->result->killed |= 1ul << lane;
            }
        }
        return V9X_SM_OK;
    }

    /* dsx, dsy: across the quad's row or column. */
    case V9X_SM_OP_DSX:
    case V9X_SM_OP_DSY:
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            v9x_sm_ref_source(s, lane, &inst->src[0], in[lane]);
        }
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            v9x_u32 from = inst->op == V9X_SM_OP_DSX ? (lane & 2ul)
                                                     : (lane & 1ul);
            v9x_u32 to = from + (inst->op == V9X_SM_OP_DSX ? 1ul : 2ul);

            if ((s->mask & (1ul << lane)) == 0ul) {
                continue;
            }
            for (k = 0ul; k < 4ul; ++k) {
                out[k] = in[to][k] - in[from][k];
            }
            v9x_sm_ref_write(s, inst, lane, out);
        }
        return V9X_SM_OK;

    /* setp_comp page: per channel of the mask, src0 against src1. */
    case V9X_SM_OP_SETP:
        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            float a[4];
            float b[4];

            if ((s->mask & (1ul << lane)) == 0ul) {
                continue;
            }
            v9x_sm_ref_source(s, lane, &inst->src[0], a);
            v9x_sm_ref_source(s, lane, &inst->src[1], b);
            for (k = 0ul; k < 4ul; ++k) {
                if ((inst->dst.mask & (1u << k)) != 0u &&
                    v9x_sm_ref_predicate(s, inst, lane, k)) {
                    s->p[lane][k] = v9x_sm_ref_compare(inst->control, a[k],
                                                       b[k]) ? 1ul : 0ul;
                }
            }
        }
        return V9X_SM_OK;

    default:
        break;
    }

    /* Arithmetic: every source read before any lane is written. */
    if (!v9x_sm_ref_compute(s, inst, in)) {
        return V9X_SM_UNSUPPORTED;
    }
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        if ((s->mask & (1ul << lane)) != 0ul) {
            v9x_sm_ref_write(s, inst, lane, in[lane]);
        }
    }
    return V9X_SM_OK;
}

/* A 1.x co-issued pair: both read their sources before either writes. */
static v9x_u32 v9x_sm_ref_pair(V9X_SM_REF *s, const V9X_SM_INST *first,
                               const V9X_SM_INST *second)
{
    float a[V9X_SM_LANES][4];
    float b[V9X_SM_LANES][4];
    v9x_u32 lane;

    if (!v9x_sm_ref_compute(s, first, a) ||
        !v9x_sm_ref_compute(s, second, b)) {
        return V9X_SM_UNSUPPORTED;
    }
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        if ((s->mask & (1ul << lane)) != 0ul) {
            v9x_sm_ref_write(s, first, lane, a[lane]);
            v9x_sm_ref_write(s, second, lane, b[lane]);
        }
    }
    return V9X_SM_OK;
}

v9x_u32 v9x_sm_run(const V9X_SM_PROGRAM *program,
                   const V9X_SM_CONSTANTS *constants,
                   const V9X_SM_QUAD *quad, v9x_sm_sample_fn sample,
                   void *user, V9X_SM_RESULT *result)
{
    static V9X_SM_REF state;
    V9X_SM_REF *s = &state;
    v9x_u32 pc = 0ul;
    v9x_u32 budget = 0ul;
    v9x_u32 status;
    int stop = 0;

    if (program->pixel == 0ul) {
        return V9X_SM_UNSUPPORTED;
    }
    v9x_sm_ref_zero(s, sizeof(*s));
    v9x_sm_ref_zero(result, sizeof(*result));
    s->program = program;
    s->quad = quad;
    s->sample = sample;
    s->user = user;
    s->result = result;
    s->mask = V9X_SM_REF_ALL_LANES;
    s->ps1x = program->major == 1ul;
    s->ps14 = program->major == 1ul && program->minor == 4ul;
    s->stages = constants->stages;
    s->max1x = constants->ps1x_max > 0.0f ? constants->ps1x_max : 1.0f;
    v9x_sm_ref_setup(s, constants);

    while (pc < program->count && !stop) {
        const V9X_SM_INST *inst = &program->inst[pc];
        v9x_u32 at = pc;

        if (++budget > V9X_SM_REF_BUDGET) {
            return V9X_SM_INVALID;
        }
        ++pc;
        switch (inst->op) {
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_DEFI:
        case V9X_SM_OP_DEFB:
            continue;
        default:
            break;
        }
        if (v9x_sm_ref_is_flow(inst->op)) {
            status = v9x_sm_ref_flow(s, inst, at, &pc, &stop);
        } else if (pc < program->count &&
                   (program->inst[pc].flags & V9X_SM_INST_COISSUE) != 0u) {
            status = v9x_sm_ref_pair(s, inst, &program->inst[pc]);
            ++pc;
        } else {
            status = v9x_sm_ref_step(s, inst);
        }
        if (status != V9X_SM_OK) {
            return status;
        }
    }
    /* A 1.x shader's result is r0. */
    if (s->ps1x) {
        v9x_u32 lane;
        v9x_u32 k;

        for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
            for (k = 0ul; k < 4ul; ++k) {
                result->oc[lane][0][k] = s->r[lane][0][k];
            }
        }
    }
    return V9X_SM_OK;
}
