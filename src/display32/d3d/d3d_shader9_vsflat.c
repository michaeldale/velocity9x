/*
 * A vs_2_0's static flow control unrolled (shader9.h's
 * v9x_sm_vs_flatten): the GCN vertex shader translator (vi_vs.c) takes
 * straight-line code, and 2.0's flow control is static, decided by the
 * integer and boolean constants alone, so a draw can be given the
 * instructions its constants run.
 *
 * The walk is the reference interpreter's (d3d_shader9_vs_ref.c), with
 * the same rules: if b# (its NOT modifier honoured), rep i#, loop aL, i#
 * (aL from i.y, at most 255 turns of i.x, aL += i.z), call and callnz to
 * a label, ret, and a label reached in order ending the main program.
 * Where the interpreter computes, this copies the instruction out, an
 * aL-relative register made direct at aL's value then. The tests hold
 * the two to the same results (tests\host\test_d3d_shader9_vs_ref.c).
 *
 * Pure, in the HAL; no C runtime.
 */
#include "velocity9x/shader9.h"

#define V9X_SM_FLAT_INTS      16u
#define V9X_SM_FLAT_NEST      32u
#define V9X_SM_FLAT_MAX_COUNT 255
/* Instructions walked before the program is called runaway: well past
 * what room allows to be copied. */
#define V9X_SM_FLAT_BUDGET    1000000ul

#define V9X_SM_FLAT_IF        1u
#define V9X_SM_FLAT_REP       2u
#define V9X_SM_FLAT_LOOP      3u

typedef struct v9x_sm_flat_frame {
    v9x_u32 kind;
    v9x_u32 saved;
    v9x_u32 other;
    v9x_s32 count;
    v9x_u32 body;
    v9x_s32 al;
    v9x_s32 step;
} V9X_SM_FLAT_FRAME;

typedef struct v9x_sm_flat {
    v9x_s32 i[V9X_SM_FLAT_INTS][4];
    v9x_u32 b[V9X_SM_FLAT_INTS];
    v9x_s32 al;
    v9x_u32 active;
    V9X_SM_FLAT_FRAME frame[V9X_SM_FLAT_NEST];
    v9x_u32 depth;
    v9x_u32 back[V9X_SM_FLAT_CALLS];
    v9x_u32 saved[V9X_SM_FLAT_CALLS];
    v9x_u32 call_depth[V9X_SM_FLAT_CALLS];
    v9x_u32 calls;
} V9X_SM_FLAT;

/* A boolean source: b#, through NOT. Anything else is not static. */
static int v9x_sm_flat_holds(const V9X_SM_FLAT *f, const V9X_SM_REG *reg,
                             v9x_u32 *holds)
{
    v9x_u32 value;

    if (reg->file != V9X_SM_FILE_CONSTBOOL ||
        reg->index >= V9X_SM_FLAT_INTS || reg->rel != 0u) {
        return 0;
    }
    value = f->b[reg->index];
    if (reg->mod == V9X_SM_SRC_NOT) {
        value ^= 1u;
    } else if (reg->mod != V9X_SM_SRC_NONE) {
        return 0;
    }
    *holds = value;
    return 1;
}

/* reg with an aL-relative index made direct; 0 when it falls below 0. */
static int v9x_sm_flat_direct(const V9X_SM_FLAT *f, V9X_SM_REG *reg)
{
    v9x_s32 index;

    if (reg->rel == 0u || reg->rel_file != V9X_SM_FILE_LOOP) {
        return 1;
    }
    index = (v9x_s32)reg->index + f->al;
    if (index < 0 || index > 0xffff) {
        return 0;
    }
    reg->index = (v9x_u16)index;
    reg->rel = 0u;
    reg->rel_file = 0u;
    reg->rel_component = 0u;
    return 1;
}

static v9x_u32 v9x_sm_flat_label(const V9X_SM_PROGRAM *program, v9x_u32 n)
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

static v9x_u32 v9x_sm_flat_put(V9X_SM_PROGRAM *out, const V9X_SM_INST *inst)
{
    if (out->count >= out->room) {
        return V9X_SM_FULL;
    }
    out->inst[out->count++] = *inst;
    return V9X_SM_OK;
}

/* One flow-control instruction, as v9x_sm_vs_flow walks it. */
static v9x_u32 v9x_sm_flat_flow(V9X_SM_FLAT *f, const V9X_SM_PROGRAM *p,
                                const V9X_SM_INST *inst, v9x_u32 at,
                                v9x_u32 *pc, int *stop)
{
    V9X_SM_FLAT_FRAME *fr;
    v9x_u32 holds = 0u;

    switch (inst->op) {
    case V9X_SM_OP_IF:
        if (f->depth >= V9X_SM_FLAT_NEST ||
            !v9x_sm_flat_holds(f, &inst->src[0], &holds)) {
            return f->depth >= V9X_SM_FLAT_NEST ? V9X_SM_INVALID
                                                : V9X_SM_UNSUPPORTED;
        }
        fr = &f->frame[f->depth++];
        fr->kind = V9X_SM_FLAT_IF;
        fr->saved = f->active;
        fr->other = f->active & (holds ^ 1u);
        f->active &= holds;
        return V9X_SM_OK;

    case V9X_SM_OP_ELSE:
        f->active = f->frame[f->depth - 1u].other;
        return V9X_SM_OK;

    case V9X_SM_OP_ENDIF:
        f->active = f->frame[--f->depth].saved;
        return V9X_SM_OK;

    case V9X_SM_OP_REP:
    case V9X_SM_OP_LOOP:
    {
        const V9X_SM_REG *counter = inst->op == V9X_SM_OP_REP ? &inst->src[0]
                                                               : &inst->src[1];
        const v9x_s32 *i;

        if (counter->file != V9X_SM_FILE_CONSTINT ||
            counter->index >= V9X_SM_FLAT_INTS) {
            return V9X_SM_UNSUPPORTED;
        }
        if (f->depth >= V9X_SM_FLAT_NEST) {
            return V9X_SM_INVALID;
        }
        i = f->i[counter->index];
        fr = &f->frame[f->depth++];
        fr->kind = inst->op == V9X_SM_OP_REP ? V9X_SM_FLAT_REP
                                             : V9X_SM_FLAT_LOOP;
        fr->saved = f->active;
        fr->body = at + 1u;
        fr->count = i[0] < 0 ? 0 : (i[0] > V9X_SM_FLAT_MAX_COUNT
                                        ? V9X_SM_FLAT_MAX_COUNT : i[0]);
        fr->al = f->al;
        fr->step = i[2];
        if (inst->op == V9X_SM_OP_LOOP) {
            f->al = i[1];
        }
        if (fr->count == 0 || f->active == 0u) {
            fr->count = 1;
            f->active = 0u;
        }
        return V9X_SM_OK;
    }

    case V9X_SM_OP_ENDREP:
    case V9X_SM_OP_ENDLOOP:
        fr = &f->frame[f->depth - 1u];
        --fr->count;
        if (fr->kind == V9X_SM_FLAT_LOOP) {
            f->al += fr->step;
        }
        if (fr->count > 0 && f->active != 0u) {
            *pc = fr->body;
            return V9X_SM_OK;
        }
        if (fr->kind == V9X_SM_FLAT_LOOP) {
            f->al = fr->al;
        }
        --f->depth;
        f->active = fr->saved;
        return V9X_SM_OK;

    case V9X_SM_OP_CALL:
    case V9X_SM_OP_CALLNZ:
    {
        v9x_u32 target = v9x_sm_flat_label(p, inst->src[0].index);

        if (inst->op == V9X_SM_OP_CALLNZ &&
            !v9x_sm_flat_holds(f, &inst->src[1], &holds)) {
            return V9X_SM_UNSUPPORTED;
        }
        if (f->active == 0u ||
            (inst->op == V9X_SM_OP_CALLNZ && holds == 0u)) {
            return V9X_SM_OK;
        }
        if (f->calls >= V9X_SM_FLAT_CALLS || target >= p->count) {
            return V9X_SM_INVALID;
        }
        f->back[f->calls] = at + 1u;
        f->saved[f->calls] = f->active;
        f->call_depth[f->calls] = f->depth;
        ++f->calls;
        *pc = target + 1u;
        return V9X_SM_OK;
    }

    case V9X_SM_OP_RET:
        if (f->calls == 0u) {
            *stop = 1;
            return V9X_SM_OK;
        }
        --f->calls;
        *pc = f->back[f->calls];
        f->active = f->saved[f->calls];
        f->depth = f->call_depth[f->calls];
        return V9X_SM_OK;

    case V9X_SM_OP_LABEL:
        *stop = 1;
        return V9X_SM_OK;

    default:
        /* ifc, break, breakc, breakp: 2.x's dynamic flow control. */
        return V9X_SM_UNSUPPORTED;
    }
}

static int v9x_sm_flat_is_flow(v9x_u32 op)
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

v9x_u32 v9x_sm_vs_flatten(const V9X_SM_PROGRAM *program,
                          const V9X_SM_CONSTANTS *constants,
                          V9X_SM_PROGRAM *out)
{
    static V9X_SM_FLAT f;
    v9x_u32 budget = V9X_SM_FLAT_BUDGET;
    v9x_u32 status;
    v9x_u32 pc;
    v9x_u32 n;
    v9x_u32 k;
    int stop = 0;

    if (program == 0 || out == 0 || out->inst == 0 ||
        program->pixel != 0u || program->major != 2u) {
        return V9X_SM_UNSUPPORTED;
    }
    out->version = program->version;
    out->pixel = 0u;
    out->major = program->major;
    out->minor = program->minor;
    out->count = 0u;
    for (n = 0u; n < sizeof(f); ++n) {
        ((v9x_u8 *)&f)[n] = 0u;
    }
    f.active = 1u;
    for (n = 0u; constants != 0 && n < V9X_SM_FLAT_INTS; ++n) {
        for (k = 0u; k < 4u; ++k) {
            f.i[n][k] = constants->i[n][k];
        }
        f.b[n] = constants->b[n] != 0u ? 1u : 0u;
    }

    /* The declarations and definitions first, as written; the shader's
     * defi and defb over the application's for the walk. */
    for (n = 0u; n < program->count; ++n) {
        const V9X_SM_INST *inst = &program->inst[n];
        v9x_u32 r = inst->dst.index;

        switch (inst->op) {
        case V9X_SM_OP_DEFI:
            if (r < V9X_SM_FLAT_INTS) {
                for (k = 0u; k < 4u; ++k) {
                    f.i[r][k] = (v9x_s32)inst->imm[k];
                }
            }
            break;
        case V9X_SM_OP_DEFB:
            if (r < V9X_SM_FLAT_INTS) {
                f.b[r] = inst->imm[0] != 0ul ? 1u : 0u;
            }
            break;
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
            break;
        default:
            continue;
        }
        status = v9x_sm_flat_put(out, inst);
        if (status != V9X_SM_OK) {
            return status;
        }
    }

    for (pc = 0u; pc < program->count && !stop;) {
        const V9X_SM_INST *inst = &program->inst[pc];
        V9X_SM_INST copy;
        v9x_u32 at = pc;

        ++pc;
        if (budget-- == 0u) {
            return V9X_SM_FULL;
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
            return V9X_SM_OK;
        default:
            break;
        }
        if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u ||
            inst->op == V9X_SM_OP_SETP) {
            return V9X_SM_UNSUPPORTED;
        }
        if (v9x_sm_flat_is_flow(inst->op)) {
            status = v9x_sm_flat_flow(&f, program, inst, at, &pc, &stop);
            if (status != V9X_SM_OK) {
                return status;
            }
            continue;
        }
        if (f.active == 0u) {
            continue;
        }
        copy = *inst;
        for (k = 0u; k < 4u; ++k) {
            if (!v9x_sm_flat_direct(&f, &copy.src[k])) {
                return V9X_SM_INVALID;
            }
        }
        status = v9x_sm_flat_put(out, &copy);
        if (status != V9X_SM_OK) {
            return status;
        }
    }
    return V9X_SM_OK;
}
