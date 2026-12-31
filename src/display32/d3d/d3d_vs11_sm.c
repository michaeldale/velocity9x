/* A DirectX 8 vertex shader as DirectX 9's instructions: d3d_vs11_sm.h. */
#include "d3d_vs11_sm.h"

#define VS11_SM_VERSION_11 0xfffe0101ul
#define VS11_SM_XXXX       0x00u
#define VS11_SM_YYYY       0x55u
#define VS11_SM_ZZZZ       0xaau
#define VS11_SM_XYZW       0xe4u
/* 1.1 has r0 to r11: the next is free. */
#define VS11_SM_SCRATCH    V9X_VS11_TEMPS

/* The next instruction, zeroed; null when there is no room. */
static V9X_SM_INST *vs11_sm_next(V9X_SM_PROGRAM *out, v9x_u32 op,
                                 v9x_u32 sources)
{
    V9X_SM_INST *inst;
    v9x_u8 *bytes;
    v9x_u32 index;

    if (out->count >= out->room) {
        return 0;
    }
    inst = &out->inst[out->count++];
    bytes = (v9x_u8 *)inst;
    for (index = 0u; index < (v9x_u32)sizeof(*inst); ++index) {
        bytes[index] = 0u;
    }
    inst->op = (v9x_u16)op;
    inst->sources = (v9x_u8)sources;
    return inst;
}

static void vs11_sm_source(V9X_SM_REG *to, const V9X_VS11_OPERAND *from,
                           int scalar)
{
    v9x_u32 fourth = ((v9x_u32)from->swizzle >> 6) & 3u;

    to->file = from->file;
    to->index = from->index;
    to->swizzle = scalar ? (v9x_u8)(fourth * 0x55u) : from->swizzle;
    to->mod = from->negate != 0u ? V9X_SM_SRC_NEG : V9X_SM_SRC_NONE;
    if (from->relative != 0u) {
        to->rel = 1u;
        to->rel_file = V9X_SM_FILE_ADDR;
        to->rel_component = (v9x_u8)(from->relative - 1u);
    }
}

/* The scratch register, component c, from op of itself. */
static int vs11_sm_scratch(V9X_SM_PROGRAM *out, v9x_u32 op, v9x_u32 mask,
                           v9x_u32 a, v9x_u32 b, int negate_b)
{
    V9X_SM_INST *inst = vs11_sm_next(
        out, op, op == V9X_SM_OP_ADD || op == V9X_SM_OP_SGE ? 2u : 1u);

    if (inst == 0) {
        return 0;
    }
    inst->dst.file = V9X_SM_FILE_TEMP;
    inst->dst.index = VS11_SM_SCRATCH;
    inst->dst.mask = (v9x_u8)mask;
    inst->src[0].file = V9X_SM_FILE_TEMP;
    inst->src[0].index = VS11_SM_SCRATCH;
    inst->src[0].swizzle = (v9x_u8)a;
    if (inst->sources == 2u) {
        inst->src[1] = inst->src[0];
        inst->src[1].swizzle = (v9x_u8)b;
        inst->src[1].mod = negate_b ? V9X_SM_SRC_NEG : V9X_SM_SRC_NONE;
    }
    return 1;
}

/*
 * logp: with l = log2 |s| and e = floor(l), (e, |s| / 2^e, l, 1). |s| / 2^e
 * is 2 to the fraction of l. The one is a comparison that always holds, there
 * being no constant to spare. The destination is written last: it may be the
 * source.
 */
static int vs11_sm_logp(V9X_SM_PROGRAM *out, const V9X_VS11_INST *from)
{
    V9X_SM_INST *inst = vs11_sm_next(out, V9X_SM_OP_LOG, 1u);

    if (inst == 0) {
        return 0;
    }
    inst->dst.file = V9X_SM_FILE_TEMP;
    inst->dst.index = VS11_SM_SCRATCH;
    inst->dst.mask = 0x4u;
    vs11_sm_source(&inst->src[0], &from->src[0], 1);
    if (!vs11_sm_scratch(out, V9X_SM_OP_FRC, 0x2u, VS11_SM_ZZZZ, 0u, 0) ||
        !vs11_sm_scratch(out, V9X_SM_OP_ADD, 0x1u, VS11_SM_ZZZZ,
                         VS11_SM_YYYY, 1) ||
        !vs11_sm_scratch(out, V9X_SM_OP_EXP, 0x2u, VS11_SM_YYYY, 0u, 0) ||
        !vs11_sm_scratch(out, V9X_SM_OP_SGE, 0x8u, VS11_SM_XXXX,
                         VS11_SM_XXXX, 0) ||
        (inst = vs11_sm_next(out, V9X_SM_OP_MOV, 1u)) == 0) {
        return 0;
    }
    inst->dst.file = from->dst.file;
    inst->dst.index = from->dst.index;
    inst->dst.mask = from->dst.mask;
    inst->src[0].file = V9X_SM_FILE_TEMP;
    inst->src[0].index = VS11_SM_SCRATCH;
    inst->src[0].swizzle = VS11_SM_XYZW;
    return 1;
}

static int vs11_sm_is_scalar(v9x_u32 opcode)
{
    return opcode == V9X_VS11_RCP || opcode == V9X_VS11_RSQ ||
           opcode == V9X_VS11_EXP || opcode == V9X_VS11_LOG ||
           opcode == V9X_VS11_EXPP;
}

v9x_status v9x_d3d_vs11_sm(const V9X_VS11_PROGRAM *program,
                           V9X_SM_PROGRAM *out)
{
    v9x_u32 index;
    v9x_u32 s;

    if (program->version != 0x0100ul && program->version != 0x0101ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    out->version = VS11_SM_VERSION_11;
    out->pixel = 0u;
    out->major = 1u;
    out->minor = 1u;
    out->count = 0u;
    for (index = 0u; index < program->count; ++index) {
        const V9X_VS11_INST *from = &program->inst[index];
        V9X_SM_INST *inst;

        if (from->pred[0] != 0u || from->pred[3] != 0u) {
            return V9X_STATUS_UNSUPPORTED;
        }
        if (from->opcode == V9X_VS11_NOP) {
            continue;
        }
        if (from->opcode == V9X_VS11_LOGP) {
            if (!vs11_sm_logp(out, from)) {
                return V9X_STATUS_INSUFFICIENT_MEMORY;
            }
            continue;
        }
        inst = vs11_sm_next(out, from->opcode, from->sources);
        if (inst == 0) {
            return V9X_STATUS_INSUFFICIENT_MEMORY;
        }
        inst->dst.file = from->dst.file;
        inst->dst.index = from->dst.index;
        inst->dst.mask = from->dst.mask;
        for (s = 0u; s < from->sources && s < 3u; ++s) {
            vs11_sm_source(&inst->src[s], &from->src[s],
                           vs11_sm_is_scalar(from->opcode));
        }
    }
    return V9X_STATUS_OK;
}
