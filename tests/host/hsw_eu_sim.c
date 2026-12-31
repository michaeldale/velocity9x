/*
 * The host EU model (hsw_eu_sim.h).
 */
#include <math.h>
#include <string.h>

#include "hsw_eu_sim.h"
#include "velocity9x/intel_hsw_eu.h"

float v9x_hsw_sim_float(v9x_u32 bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

v9x_u32 v9x_hsw_sim_bits(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* The element a register region names, as a flat dword index from g0. */
static v9x_u32 *v9x_hsw_sim_element(struct v9x_hsw_sim *sim, v9x_u32 nr,
                                    v9x_u32 element)
{
    v9x_u32 flat = nr * 8u + element;

    if (flat >= V9X_HSW_SIM_GRFS * 8u) {
        sim->error = 1;
        return &sim->grf[0][0];
    }
    return &sim->grf[flat / 8u][flat % 8u];
}

static v9x_u32 v9x_hsw_sim_vstride(v9x_u8 code)
{
    return code == 0u ? 0u : (1u << (code - 1u));
}

static v9x_u32 v9x_hsw_sim_width(v9x_u8 code)
{
    return 1u << code;
}

static v9x_u32 v9x_hsw_sim_hstride(v9x_u8 code)
{
    return code == 0u ? 0u : (1u << (code - 1u));
}

/* A register type's size in bytes; 0 for an immediate's packed vector. */
static v9x_u32 v9x_hsw_sim_size(v9x_u8 type)
{
    switch (type) {
    case V9X_HSW_EU_TYPE_UW:
    case V9X_HSW_EU_TYPE_W:
        return 2u;
    case V9X_HSW_EU_TYPE_UB:
    case V9X_HSW_EU_TYPE_B:
        return 1u;
    default:
        return 4u;
    }
}

/* Whether an operand of this type and file holds integers. */
static int v9x_hsw_sim_integer(const struct v9x_hsw_eu_operand *op)
{
    if (op->file == V9X_HSW_EU_FILE_IMM) {
        return op->type != V9X_HSW_EU_TYPE_F;
    }
    return op->type != V9X_HSW_EU_TYPE_F;
}

/* Whether an integer operand's value is signed (D, W, B, the V vector). */
static int v9x_hsw_sim_signed(const struct v9x_hsw_eu_operand *op)
{
    if (op->file == V9X_HSW_EU_FILE_IMM) {
        return op->type == V9X_HSW_EU_TYPE_D ||
               op->type == V9X_HSW_EU_TYPE_W ||
               op->type == V9X_HSW_EU_TYPE_IMM_V;
    }
    return op->type == V9X_HSW_EU_TYPE_D || op->type == V9X_HSW_EU_TYPE_W ||
           op->type == V9X_HSW_EU_TYPE_B;
}

/*
 * A source's bits for channel c: a dword as it is; a word or byte (H5c's
 * payload reads) zero- or sign-extended by its type; an immediate's V
 * vector the channel's signed nibble, sign-extended. Regions are in
 * elements of the type's size, from subnr's byte.
 */
static v9x_u32 v9x_hsw_sim_source(struct v9x_hsw_sim *sim,
                                  const struct v9x_hsw_eu_inst *inst,
                                  const struct v9x_hsw_eu_operand *op,
                                  v9x_u32 c)
{
    v9x_u32 size = v9x_hsw_sim_size(op->type);
    v9x_u32 element;
    v9x_u32 byte;
    v9x_u32 dword;
    v9x_u32 value;

    if (op->file == V9X_HSW_EU_FILE_IMM) {
        if (op->type == V9X_HSW_EU_TYPE_IMM_V) {
            value = (op->imm >> (4u * (c % 8u))) & 0xfu;
            return (value & 0x8u) != 0u ? (value | 0xfffffff0ul) : value;
        }
        if (op->type == V9X_HSW_EU_TYPE_IMM_UV) {
            return (op->imm >> (4u * (c % 8u))) & 0xfu;
        }
        return op->imm;
    }
    if (op->file == V9X_HSW_EU_FILE_GRF_IND) {
        v9x_s32 address;

        /* VxH, a dword type: one address subregister a channel. */
        if (inst->align16 || op->vstride != V9X_HSW_EU_VSTRIDE_VXH ||
            op->width != V9X_HSW_EU_WIDTH_1 || size != 4u) {
            sim->error = 1;
            return 0u;
        }
        /* The immediate's register part and byte part apart, as the
         * HD 4600 adds them (V9XTNLP's VsBoneCol3, 2026-12-19): a byte
         * part that carries past the register's end wraps inside it. */
        {
            v9x_s32 base = (v9x_s32)(sim->a0[(op->subnr + c) & 7u] & 0xffffu);
            v9x_s32 imm = (v9x_s32)op->imm;

            address = ((base & ~31) + (imm & ~31)) | ((base + imm) & 31);
        }
        if (address < 0 || (address & 3) != 0 ||
            address >= (v9x_s32)(V9X_HSW_SIM_GRFS * 32u)) {
            sim->error = 1;
            return 0u;
        }
        return *v9x_hsw_sim_element(sim, 0u, (v9x_u32)address / 4u);
    }
    /* A flag register as a scalar word (Ivy Bridge's texkill header: f0.0
     * ANDed into g1.14's pixel mask), f0.0 at subnr 0, f0.1 at 2. */
    if (op->file == V9X_HSW_EU_FILE_ARF && (op->nr & 0xf0u) == 0x30u) {
        v9x_u32 which = ((v9x_u32)op->nr & 1u) * 2u + op->subnr / 2u;

        if (size != 2u || op->width != V9X_HSW_EU_WIDTH_1 ||
            op->hstride != V9X_HSW_EU_HSTRIDE_0 || which > 3u) {
            sim->error = 1;
            return 0u;
        }
        return sim->flag[which] & 0xfffful;
    }
    if (op->file != V9X_HSW_EU_FILE_GRF) {
        return 0u;  /* null */
    }
    if (inst->align16) {
        v9x_u32 vertex = c >> 2;
        v9x_u32 component = c & 3u;
        v9x_u32 swizzle = (op->chan >> (2u * component)) & 3u;

        element = op->subnr / 4u + vertex * v9x_hsw_sim_vstride(op->vstride) +
                  swizzle;
        return *v9x_hsw_sim_element(sim, op->nr, element);
    }
    {
        v9x_u32 width = v9x_hsw_sim_width(op->width);

        element = (c / width) * v9x_hsw_sim_vstride(op->vstride) +
                  (c % width) * v9x_hsw_sim_hstride(op->hstride);
    }
    byte = op->subnr + element * size;
    if (size == 4u) {
        return *v9x_hsw_sim_element(sim, op->nr, byte / 4u);
    }
    dword = *v9x_hsw_sim_element(sim, op->nr, byte / 4u);
    value = (dword >> (8u * (byte % 4u))) &
            (size == 2u ? 0xfffful : 0xfful);
    if (v9x_hsw_sim_signed(op) &&
        (value & (size == 2u ? 0x8000ul : 0x80ul)) != 0ul) {
        value |= size == 2u ? 0xffff0000ul : 0xffffff00ul;
    }
    return value;
}

static float v9x_hsw_sim_fsource(struct v9x_hsw_sim *sim,
                                 const struct v9x_hsw_eu_inst *inst,
                                 const struct v9x_hsw_eu_operand *op,
                                 v9x_u32 c)
{
    v9x_u32 bits = v9x_hsw_sim_source(sim, inst, op, c);
    float value = v9x_hsw_sim_float(bits);

    /* An integer source converts, as the EU converts a mixed-type
     * operation (vPos's mov to float, H5c). */
    if (op->file != V9X_HSW_EU_FILE_ARF && v9x_hsw_sim_integer(op)) {
        value = v9x_hsw_sim_signed(op) ? (float)(v9x_s32)bits
                                       : (float)bits;
    }
    if (op->file == V9X_HSW_EU_FILE_IMM) {
        return value;
    }
    if ((op->mod & V9X_HSW_EU_MOD_ABS) != 0u) {
        value = (float)fabs((double)value);
    }
    if ((op->mod & V9X_HSW_EU_MOD_NEG) != 0u) {
        value = -value;
    }
    return value;
}

static int v9x_hsw_sim_compare(v9x_u8 cond, float a, float b)
{
    switch (cond) {
    case V9X_HSW_EU_COND_Z:
        return a == b;
    case V9X_HSW_EU_COND_NZ:
        return a != b;
    case V9X_HSW_EU_COND_G:
        return a > b;
    case V9X_HSW_EU_COND_GE:
        return a >= b;
    case V9X_HSW_EU_COND_L:
        return a < b;
    case V9X_HSW_EU_COND_LE:
        return a <= b;
    default:
        return 0;
    }
}

static float v9x_hsw_sim_saturate(float value)
{
    if (!(value > 0.0f)) {
        return 0.0f;  /* NaN too */
    }
    return value > 1.0f ? 1.0f : value;
}

static float v9x_hsw_sim_math(struct v9x_hsw_sim *sim, v9x_u8 function,
                              float a, float b)
{
    double x = (double)a;

    switch (function) {
    case V9X_HSW_EU_MATH_INV:
        return (float)(1.0 / x);
    case V9X_HSW_EU_MATH_RSQ:
        return (float)(1.0 / sqrt(x));
    case V9X_HSW_EU_MATH_SQRT:
        return (float)sqrt(x);
    case V9X_HSW_EU_MATH_EXP:
        return (float)exp(x * 0.69314718055994530942);
    case V9X_HSW_EU_MATH_LOG:
        return (float)(log(x) / 0.69314718055994530942);
    case V9X_HSW_EU_MATH_POW:
        return (float)exp((double)b * log(x));
    case V9X_HSW_EU_MATH_SIN:
        return (float)sin(x);
    case V9X_HSW_EU_MATH_COS:
        return (float)cos(x);
    default:
        sim->error = 1;
        return 0.0f;
    }
}

/* The destination dword for channel c, or null when the channel is not
 * written (Align16 writemask). */
static v9x_u32 *v9x_hsw_sim_dest(struct v9x_hsw_sim *sim,
                                 const struct v9x_hsw_eu_inst *inst,
                                 v9x_u32 c)
{
    if (inst->dst.file != V9X_HSW_EU_FILE_GRF) {
        return 0;
    }
    if (inst->align16) {
        if (((inst->dst.chan >> (c & 3u)) & 1u) == 0u) {
            return 0;
        }
        return v9x_hsw_sim_element(sim, inst->dst.nr,
                                   inst->dst.subnr / 4u + (c >> 2) * 4u +
                                       (c & 3u));
    }
    return v9x_hsw_sim_element(sim, inst->dst.nr,
                               inst->dst.subnr / 4u +
                                   c * v9x_hsw_sim_hstride(inst->dst.hstride));
}

static int v9x_hsw_sim_flag(const struct v9x_hsw_sim *sim,
                            const struct v9x_hsw_eu_inst *inst, v9x_u32 c)
{
    v9x_u32 which = (v9x_u32)inst->flag_reg * 2u + inst->flag_subreg;

    return (int)((sim->flag[which] >> c) & 1u);
}

static void v9x_hsw_sim_set_flag(struct v9x_hsw_sim *sim,
                                 const struct v9x_hsw_eu_inst *inst,
                                 v9x_u32 c, int value)
{
    v9x_u32 which = (v9x_u32)inst->flag_reg * 2u + inst->flag_subreg;

    if (value) {
        sim->flag[which] |= 1u << c;
    } else {
        sim->flag[which] &= ~(1u << c);
    }
}

/* A sampler send, SIMD8 without a header: each channel's coordinates from
 * the message registers, its answer into four response registers. */
static void v9x_hsw_sim_sampler(struct v9x_hsw_sim *sim,
                                const struct v9x_hsw_eu_inst *inst,
                                v9x_u32 mlen)
{
    v9x_u32 rlen = (inst->desc >> 20) & 0x1fu;
    v9x_u32 bti = inst->desc & 0xffu;
    v9x_u32 sampler = (inst->desc >> 8) & 0xfu;
    v9x_u32 c;
    v9x_u32 k;

    /* SIMD4x2 (descriptor 18:17 0), a vertex kernel's: each vertex's
     * parameters in its half of the one message register, its answer
     * in its half of one response register (rlen 1). */
    if (((inst->desc >> 17) & 3u) == 0u) {
        v9x_u32 h;

        if (sim->sample == 0 || rlen != 1u || mlen != 1u ||
            (v9x_u32)inst->dst.nr + 1u > V9X_HSW_SIM_GRFS) {
            sim->error = 1;
            return;
        }
        for (h = 0u; h < 2u; ++h) {
            float coords[4];
            float rgba[4];

            if (!inst->mask_disable && ((sim->mask >> (4u * h)) & 0xfu) == 0u) {
                continue;
            }
            for (k = 0u; k < 4u; ++k) {
                coords[k] = v9x_hsw_sim_float(
                    sim->grf[inst->src0.nr][4u * h + k]);
            }
            sim->sample_type = (inst->desc >> 12) & 0x1fu;
            sim->sample(sim->sample_user, sampler, bti, 4u, coords, rgba);
            for (k = 0u; k < 4u; ++k) {
                sim->grf[inst->dst.nr][4u * h + k] = v9x_hsw_sim_bits(rgba[k]);
            }
        }
        ++sim->samples;
        return;
    }
    /* Up to nine parameters: sample_d's u dudx dudy v dvdx dvdy r drdx
     * drdy (H5d). */
    if (sim->sample == 0 || rlen != 4u || mlen > 9u ||
        (v9x_u32)inst->dst.nr + 4u > V9X_HSW_SIM_GRFS) {
        sim->error = 1;
        return;
    }
    for (c = 0u; c < 8u; ++c) {
        float coords[9];
        float rgba[4];

        if (!inst->mask_disable && ((sim->mask >> c) & 1u) == 0u) {
            continue;   /* a disabled channel sends nothing */
        }
        for (k = 0u; k < mlen; ++k) {
            coords[k] = v9x_hsw_sim_float(sim->grf[inst->src0.nr + k][c]);
        }
        sim->sample_type = (inst->desc >> 12) & 0x1fu;
        sim->sample(sim->sample_user, sampler, bti, mlen, coords, rgba);
        for (k = 0u; k < 4u; ++k) {
            sim->grf[inst->dst.nr + k][c] = v9x_hsw_sim_bits(rgba[k]);
        }
    }
    ++sim->samples;
}

static void v9x_hsw_sim_send(struct v9x_hsw_sim *sim,
                             const struct v9x_hsw_eu_inst *inst)
{
    v9x_u32 mlen = (inst->desc >> 25) & 0xfu;
    v9x_u32 index;

    if (mlen == 0u || mlen > 16u || inst->src0.nr + mlen > V9X_HSW_SIM_GRFS) {
        sim->error = 1;
        return;
    }
    if (inst->sfid == V9X_HSW_SFID_SAMPLER) {
        v9x_hsw_sim_sampler(sim, inst, mlen);
        return;
    }
    if (inst->sfid == V9X_HSW_SFID_DP_RC) {
        v9x_u32 c;

        sim->rt_mask = 0u;
        for (c = 0u; c < 8u; ++c) {
            if (inst->pred_ctrl == 0u ||
                (v9x_hsw_sim_flag(sim, inst, c) ^ inst->pred_inv) != 0) {
                sim->rt_mask |= 1u << c;
            }
        }
        sim->rt_mask &= sim->mask;
        /* A header (g0, g1 copies, Ivy Bridge's texkill write): the
         * pixels its g1.14 mask keeps; the payload after it is the same
         * as a write without one. */
        if (((inst->desc >> 19) & 1u) != 0u) {
            if (mlen < 3u || inst->src0.nr + 2u > V9X_HSW_SIM_GRFS) {
                sim->error = 1;
                return;
            }
            sim->rt_mask &= sim->grf[inst->src0.nr + 1u][7] & 0xffu;
            for (index = 2u; index < mlen; ++index) {
                memcpy(sim->message[index - 2u],
                       sim->grf[inst->src0.nr + index],
                       sizeof(sim->message[0]));
            }
            sim->message_length = mlen - 2u;
            sim->ended = inst->eot != 0u;
            return;
        }
    } else if (inst->sfid != V9X_HSW_SFID_URB) {
        sim->error = 1;
        return;
    }
    for (index = 0u; index < mlen; ++index) {
        memcpy(sim->message[index], sim->grf[inst->src0.nr + index],
               sizeof(sim->message[index]));
    }
    sim->message_length = mlen;
    if (inst->sfid == V9X_HSW_SFID_URB) {
        v9x_u32 at = ((inst->desc >> 3) & 0x7ffu) * 2u;

        for (index = 1u; index < mlen && at + index - 1u < 32u; ++index) {
            memcpy(sim->urb[at + index - 1u], sim->message[index],
                   sizeof(sim->urb[0]));
            if (at + index > sim->urb_slots) {
                sim->urb_slots = at + index;
            }
        }
    }
    if (inst->eot) {
        sim->ended = 1;
    }
}

/*
 * A three-source operand's float for channel c (Vol 7 "3-src", Align16):
 * the dword at subnr for every channel under RepCtrl, else channel c's
 * vec4 half of the register (four dwords a half) through the swizzle;
 * then its abs and negate.
 */
static float v9x_hsw_sim_source3(struct v9x_hsw_sim *sim,
                                 const struct v9x_hsw_eu_operand *op,
                                 v9x_u32 c)
{
    v9x_u32 element = op->subnr / 4u;
    float value;

    if (!op->rep) {
        element += (c >> 2) * 4u + ((op->chan >> (2u * (c & 3u))) & 3u);
    }
    value = v9x_hsw_sim_float(*v9x_hsw_sim_element(sim, op->nr, element));
    if ((op->mod & V9X_HSW_EU_MOD_ABS) != 0u) {
        value = (float)fabs((double)value);
    }
    if ((op->mod & V9X_HSW_EU_MOD_NEG) != 0u) {
        value = -value;
    }
    return value;
}

/* mad: src0 + src1 src2, the three-source form, floats only (H5e3). Every
 * source is read before any channel is written. */
static void v9x_hsw_sim_mad(struct v9x_hsw_sim *sim,
                            const struct v9x_hsw_eu_inst *inst)
{
    v9x_u32 channels = 1u << inst->exec_size;
    v9x_u32 results[16];
    int writes[16];
    v9x_u32 c;

    if (!inst->align16 || channels > 16u ||
        inst->dst.type != V9X_HSW_EU_TYPE3_F ||
        inst->src0.type != V9X_HSW_EU_TYPE3_F) {
        sim->error = 1;
        return;
    }
    for (c = 0u; c < channels; ++c) {
        float r = v9x_hsw_sim_source3(sim, &inst->src0, c) +
                  v9x_hsw_sim_source3(sim, &inst->src1, c) *
                      v9x_hsw_sim_source3(sim, &inst->src2, c);

        writes[c] = inst->mask_disable || ((sim->mask >> c) & 1u) != 0u;
        if (writes[c] && inst->pred_ctrl != 0u) {
            writes[c] = v9x_hsw_sim_flag(sim, inst, c) ^ inst->pred_inv;
        }
        if (inst->saturate) {
            r = v9x_hsw_sim_saturate(r);
        }
        results[c] = v9x_hsw_sim_bits(r);
    }
    for (c = 0u; c < channels; ++c) {
        v9x_u32 *dst;

        if (!writes[c]) {
            continue;
        }
        dst = v9x_hsw_sim_dest(sim, inst, c);
        if (dst != 0) {
            *dst = results[c];
        }
    }
}

/* One instruction. */
static void v9x_hsw_sim_step(struct v9x_hsw_sim *sim,
                             const struct v9x_hsw_eu_inst *inst)
{
    v9x_u32 channels = 1u << inst->exec_size;
    v9x_u32 results[16];
    int writes[16];
    v9x_u32 c;
    int is_float = inst->dst.type == V9X_HSW_EU_TYPE_F ||
                   (inst->dst.file == V9X_HSW_EU_FILE_ARF &&
                    inst->src0.type == V9X_HSW_EU_TYPE_F);

    if (inst->opcode == V9X_HSW_EU_OP_SEND) {
        v9x_hsw_sim_send(sim, inst);
        return;
    }
    if (inst->opcode == V9X_HSW_EU_OP_MAD) {
        v9x_hsw_sim_mad(sim, inst);
        return;
    }
    if (inst->opcode == V9X_HSW_EU_OP_NOP) {
        return;
    }
    if (channels > 16u) {
        sim->error = 1;
        return;
    }
    /*
     * A V immediate only into a word destination, Mesa's form for the
     * pixel X/Y. Into a D destination the 4570 gave each subspan's pixels
     * x the offsets (0, 0, 1, 1) and y (0, 1, 0, 1) (Sm3DerivVpos, boot
     * 457, 2026-12-11), where this model had read the nibbles in order.
     * What the hardware does there is not known, so the model refuses it.
     */
    if (inst->src1.file == V9X_HSW_EU_FILE_IMM &&
        inst->src1.type == V9X_HSW_EU_TYPE_IMM_V &&
        inst->dst.type != V9X_HSW_EU_TYPE_UW &&
        inst->dst.type != V9X_HSW_EU_TYPE_W) {
        sim->error = 1;
        return;
    }

    /* Read every source before any write, as the EU does. */
    for (c = 0u; c < channels; ++c) {
        float a;
        float b;
        float r = 0.0f;
        v9x_u32 bits = 0u;
        int keep = 1;

        writes[c] = inst->mask_disable || ((sim->mask >> c) & 1u) != 0u;
        if (writes[c] && inst->pred_ctrl != 0u &&
            inst->opcode != V9X_HSW_EU_OP_SEL) {
            writes[c] = v9x_hsw_sim_flag(sim, inst, c) ^ inst->pred_inv;
        }
        switch (inst->opcode) {
        case V9X_HSW_EU_OP_MOV:
            if (is_float) {
                r = v9x_hsw_sim_fsource(sim, inst, &inst->src0, c);
            } else if (inst->src0.type == V9X_HSW_EU_TYPE_F &&
                       inst->src0.file != V9X_HSW_EU_FILE_IMM) {
                /* Float to integer: toward zero (the vertex shaders'
                 * a0 addresses, whole numbers already). */
                a = v9x_hsw_sim_fsource(sim, inst, &inst->src0, c);
                bits = (v9x_u32)(v9x_s32)a;
                keep = 0;
            } else {
                bits = v9x_hsw_sim_source(sim, inst, &inst->src0, c);
                keep = 0;
            }
            break;
        case V9X_HSW_EU_OP_OR:
            bits = v9x_hsw_sim_source(sim, inst, &inst->src0, c) |
                   v9x_hsw_sim_source(sim, inst, &inst->src1, c);
            keep = 0;
            break;
        case V9X_HSW_EU_OP_AND:
            bits = v9x_hsw_sim_source(sim, inst, &inst->src0, c) &
                   v9x_hsw_sim_source(sim, inst, &inst->src1, c);
            keep = 0;
            break;
        case V9X_HSW_EU_OP_ADD:
            /* An integer destination adds the sources as integers (vPos's
             * subspan X/Y plus the V offsets, H5c). */
            if (!is_float) {
                bits = v9x_hsw_sim_source(sim, inst, &inst->src0, c) +
                       v9x_hsw_sim_source(sim, inst, &inst->src1, c);
                keep = 0;
                break;
            }
            r = v9x_hsw_sim_fsource(sim, inst, &inst->src0, c) +
                v9x_hsw_sim_fsource(sim, inst, &inst->src1, c);
            break;
        case V9X_HSW_EU_OP_MUL:
            r = v9x_hsw_sim_fsource(sim, inst, &inst->src0, c) *
                v9x_hsw_sim_fsource(sim, inst, &inst->src1, c);
            break;
        /* frc: x - floor(x) (Vol 7 frc), for the PS 2.0 kernels. */
        case V9X_HSW_EU_OP_FRC:
            a = v9x_hsw_sim_fsource(sim, inst, &inst->src0, c);
            r = a - (float)floor((double)a);
            break;
        case V9X_HSW_EU_OP_DP3:
        case V9X_HSW_EU_OP_DP4: {
            v9x_u32 base = c & ~3u;
            v9x_u32 terms = inst->opcode == V9X_HSW_EU_OP_DP4 ? 4u : 3u;
            v9x_u32 k;

            if (!inst->align16) {
                sim->error = 1;
                return;
            }
            for (k = 0u; k < terms; ++k) {
                r += v9x_hsw_sim_fsource(sim, inst, &inst->src0, base + k) *
                     v9x_hsw_sim_fsource(sim, inst, &inst->src1, base + k);
            }
            break;
        }
        case V9X_HSW_EU_OP_SEL:
            a = v9x_hsw_sim_fsource(sim, inst, &inst->src0, c);
            b = v9x_hsw_sim_fsource(sim, inst, &inst->src1, c);
            if (inst->pred_ctrl != 0u) {
                r = (v9x_hsw_sim_flag(sim, inst, c) ^ inst->pred_inv) ? a : b;
            } else {
                r = v9x_hsw_sim_compare(inst->cond_mod, a, b) ? a : b;
            }
            break;
        case V9X_HSW_EU_OP_CMP:
            a = v9x_hsw_sim_fsource(sim, inst, &inst->src0, c);
            b = v9x_hsw_sim_fsource(sim, inst, &inst->src1, c);
            if (writes[c]) {
                v9x_hsw_sim_set_flag(sim, inst, c,
                                     v9x_hsw_sim_compare(inst->cond_mod, a,
                                                         b));
            }
            writes[c] = 0;
            break;
        case V9X_HSW_EU_OP_PLN: {
            /* src0's p, q and r (elements 0, 1 and 3 from subnr) against
             * the barycentrics in src1 and the register after it (Vol 7
             * pln): p b1 + q b2 + r. Align1 only. */
            v9x_u32 at = inst->src0.subnr / 4u;
            float p = v9x_hsw_sim_float(
                *v9x_hsw_sim_element(sim, inst->src0.nr, at));
            float q = v9x_hsw_sim_float(
                *v9x_hsw_sim_element(sim, inst->src0.nr, at + 1u));
            float k = v9x_hsw_sim_float(
                *v9x_hsw_sim_element(sim, inst->src0.nr, at + 3u));

            if (inst->align16) {
                sim->error = 1;
                return;
            }
            r = p * v9x_hsw_sim_float(
                        *v9x_hsw_sim_element(sim, inst->src1.nr, c)) +
                q * v9x_hsw_sim_float(
                        *v9x_hsw_sim_element(sim, inst->src1.nr + 1u, c)) +
                k;
            break;
        }
        case V9X_HSW_EU_OP_MATH:
            a = v9x_hsw_sim_fsource(sim, inst, &inst->src0, c);
            b = inst->cond_mod == V9X_HSW_EU_MATH_POW
                ? v9x_hsw_sim_fsource(sim, inst, &inst->src1, c) : 0.0f;
            r = v9x_hsw_sim_math(sim, inst->cond_mod, a, b);
            break;
        default:
            sim->error = 1;
            return;
        }
        if (keep) {
            if (inst->saturate) {
                r = v9x_hsw_sim_saturate(r);
            }
            bits = v9x_hsw_sim_bits(r);
        }
        results[c] = bits;
    }
    for (c = 0u; c < channels; ++c) {
        v9x_u32 *dst;

        if (!writes[c]) {
            continue;
        }
        /* The address register: Align1, a word type. */
        if (inst->dst.file == V9X_HSW_EU_FILE_ARF &&
            inst->dst.nr == V9X_HSW_EU_ARF_A0) {
            v9x_u32 sub = inst->dst.subnr / 2u +
                          c * v9x_hsw_sim_hstride(inst->dst.hstride);

            if (inst->align16 || v9x_hsw_sim_size(inst->dst.type) != 2u ||
                sub >= 8u) {
                sim->error = 1;
                return;
            }
            sim->a0[sub] = results[c] & 0xfffful;
            continue;
        }
        /* A word destination (vPos's add): the low 16 bits into its
         * element, the rest of the dword kept. Align1 only. */
        if (v9x_hsw_sim_size(inst->dst.type) == 2u &&
            inst->dst.file == V9X_HSW_EU_FILE_GRF) {
            v9x_u32 byte = inst->dst.subnr +
                           c * v9x_hsw_sim_hstride(inst->dst.hstride) * 2u;
            v9x_u32 shift = 8u * (byte % 4u);

            if (inst->align16 || shift > 16u) {
                sim->error = 1;
                return;
            }
            dst = v9x_hsw_sim_element(sim, inst->dst.nr, byte / 4u);
            *dst = (*dst & ~(0xfffful << shift)) |
                   ((results[c] & 0xfffful) << shift);
            continue;
        }
        dst = v9x_hsw_sim_dest(sim, inst, c);
        if (dst != 0) {
            *dst = results[c];
        }
    }
}

/*
 * Flow control (H5b of docs\plans\haswell-ps20-ps30-pixel-shaders.md), as
 * this tree reads Gen7's structured instructions (intel_hsw_eu.h): the
 * enabled channels in sim->mask, an IF or loop frame for each open block.
 * A jump is taken only when no channel stays enabled, which is when the
 * hardware takes it, so a wrong JIP lands on the wrong instruction and
 * shows in the pixels. Gen7 has no DO: a loop's start is the target of a
 * WHILE's negative JIP, found before the run, and a frame opens when the
 * run reaches that start other than by the WHILE's own jump.
 */
#define V9X_HSW_SIM_LOOPS 64u

static v9x_s32 v9x_hsw_sim_jip(const struct v9x_hsw_eu_inst *inst)
{
    v9x_s32 j = (v9x_s32)(inst->src1.imm & 0xfffful);

    if (j >= 0x8000) {
        j -= 0x10000;
    }
    return j / V9X_HSW_EU_JUMP_UNIT;
}

/* The channels a flow instruction's predicate selects among `mask`. */
static v9x_u32 v9x_hsw_sim_cond(struct v9x_hsw_sim *sim,
                                const struct v9x_hsw_eu_inst *inst,
                                v9x_u32 mask)
{
    v9x_u32 c;
    v9x_u32 out = 0u;

    if (inst->pred_ctrl == 0u) {
        return mask;
    }
    for (c = 0u; c < 16u; ++c) {
        if ((v9x_hsw_sim_flag(sim, inst, c) ^ inst->pred_inv) != 0) {
            out |= 1u << c;
        }
    }
    return mask & out;
}

/* The channels broken out of the innermost loop below frame `at` in the
 * stack: an ELSE or ENDIF inside a loop must not turn them back on. */
static v9x_u32 v9x_hsw_sim_broken_below(const struct v9x_hsw_sim *sim,
                                        v9x_u32 at)
{
    while (at > 0u) {
        --at;
        if (sim->frame[at].loop) {
            return sim->frame[at].broken;
        }
    }
    return 0u;
}

/* The innermost open loop's frame, or null. */
static struct v9x_hsw_sim_frame *v9x_hsw_sim_loop(struct v9x_hsw_sim *sim)
{
    v9x_u32 at = sim->depth;

    while (at > 0u) {
        --at;
        if (sim->frame[at].loop) {
            return &sim->frame[at];
        }
    }
    return 0;
}

static int v9x_hsw_sim_is_flow(v9x_u8 opcode)
{
    return opcode == V9X_HSW_EU_OP_IF || opcode == V9X_HSW_EU_OP_ELSE ||
           opcode == V9X_HSW_EU_OP_ENDIF || opcode == V9X_HSW_EU_OP_WHILE ||
           opcode == V9X_HSW_EU_OP_BREAK || opcode == V9X_HSW_EU_OP_CONT;
}

/* One flow instruction at index pc of count; the next index. */
static v9x_s32 v9x_hsw_sim_flow(struct v9x_hsw_sim *sim,
                                const struct v9x_hsw_eu_inst *inst,
                                const v9x_u32 *words, v9x_s32 pc,
                                v9x_s32 count, int *back)
{
    struct v9x_hsw_sim_frame *f;
    v9x_s32 target = pc + v9x_hsw_sim_jip(inst);
    v9x_u32 bits;

    *back = 0;
    switch (inst->opcode) {
    case V9X_HSW_EU_OP_IF:
        if (sim->depth >= 32u) {
            sim->error = 1;
            return pc + 1;
        }
        f = &sim->frame[sim->depth++];
        f->loop = 0u;
        f->parent = sim->mask;
        f->taken = v9x_hsw_sim_cond(sim, inst, sim->mask);
        f->broken = 0u;
        f->cont = 0u;
        sim->mask = f->taken;
        if (sim->mask != 0u) {
            return pc + 1;
        }
        /* No channel took it: to the ELSE + 1, every channel into the
         * else branch, or to the ENDIF, which closes it. */
        ++sim->jumps;
        if (target <= pc || target > count) {
            sim->error = 1;
            return pc + 1;
        }
        if (target - 1 > pc && (words[4u * (v9x_u32)(target - 1)] & 0x7ful) ==
                                   V9X_HSW_EU_OP_ELSE) {
            sim->mask = f->parent & ~f->taken &
                        ~v9x_hsw_sim_broken_below(sim, sim->depth - 1u);
        }
        return target;

    case V9X_HSW_EU_OP_ELSE:
        if (sim->depth == 0u || sim->frame[sim->depth - 1u].loop) {
            sim->error = 1;
            return pc + 1;
        }
        f = &sim->frame[sim->depth - 1u];
        sim->mask = f->parent & ~f->taken &
                    ~v9x_hsw_sim_broken_below(sim, sim->depth - 1u);
        if (sim->mask != 0u) {
            return pc + 1;
        }
        ++sim->jumps;
        return target;

    case V9X_HSW_EU_OP_ENDIF:
        if (sim->depth == 0u || sim->frame[sim->depth - 1u].loop) {
            sim->error = 1;
            return pc + 1;
        }
        --sim->depth;
        sim->mask = sim->frame[sim->depth].parent &
                    ~v9x_hsw_sim_broken_below(sim, sim->depth);
        return pc + 1;

    case V9X_HSW_EU_OP_BREAK:
    case V9X_HSW_EU_OP_CONT:
        f = v9x_hsw_sim_loop(sim);
        if (f == 0) {
            sim->error = 1;
            return pc + 1;
        }
        bits = v9x_hsw_sim_cond(sim, inst, sim->mask);
        if (inst->opcode == V9X_HSW_EU_OP_BREAK) {
            f->broken |= bits;
        } else {
            f->cont |= bits;
        }
        sim->mask &= ~bits;
        if (sim->mask != 0u) {
            return pc + 1;
        }
        ++sim->jumps;
        if (target <= pc || target >= count) {
            sim->error = 1;
            return pc + 1;
        }
        return target;

    case V9X_HSW_EU_OP_WHILE:
        if (sim->depth == 0u || !sim->frame[sim->depth - 1u].loop ||
            target > pc) {
            sim->error = 1;
            return pc + 1;
        }
        f = &sim->frame[sim->depth - 1u];
        /* The channels that continued come back for the next pass. */
        bits = v9x_hsw_sim_cond(sim, inst, sim->mask | f->cont);
        f->cont = 0u;
        if (bits != 0u) {
            sim->mask = bits;
            ++sim->jumps;
            *back = 1;
            return target;
        }
        --sim->depth;
        sim->mask = f->parent & ~v9x_hsw_sim_broken_below(sim, sim->depth);
        return pc + 1;

    default:
        sim->error = 1;
        return pc + 1;
    }
}

int v9x_hsw_sim_run(struct v9x_hsw_sim *sim, const v9x_u32 *words,
                    v9x_u32 dwords)
{
    struct v9x_hsw_eu_inst inst;
    v9x_s32 start[V9X_HSW_SIM_LOOPS];
    v9x_s32 end[V9X_HSW_SIM_LOOPS];
    v9x_u32 loops = 0u;
    v9x_s32 count = (v9x_s32)(dwords / 4u);
    v9x_s32 pc = 0;
    v9x_u32 budget = 0u;
    int back = 0;
    v9x_s32 back_from = -1;     /* the WHILE that jumped here, or -1 */
    v9x_u32 n;

    sim->ended = 0;
    sim->error = 0;
    sim->executed = 0u;
    sim->message_length = 0u;
    sim->rt_mask = 0u;
    sim->samples = 0u;
    /* SIMD8: eight channels (every kernel this models dispatches so). */
    sim->mask = 0xffu;
    sim->depth = 0u;
    sim->jumps = 0u;

    /* Every loop: a WHILE and the start its JIP names. */
    for (pc = 0; pc < count; ++pc) {
        if (v9x_intel_hsw_eu_decode(words + 4u * (v9x_u32)pc, &inst) !=
                V9X_STATUS_OK) {
            continue;
        }
        if (inst.opcode == V9X_HSW_EU_OP_WHILE) {
            if (loops == V9X_HSW_SIM_LOOPS) {
                sim->error = 1;
                return 0;
            }
            start[loops] = pc + v9x_hsw_sim_jip(&inst);
            end[loops] = pc;
            ++loops;
        }
    }

    pc = 0;
    while (pc >= 0 && pc < count && !sim->ended && !sim->error) {
        v9x_u32 opened;

        if (++budget > 1000000u) {
            sim->error = 1;
            break;
        }
        /* Loops starting here open, outermost (last WHILE) first, unless
         * this is the WHILE's own jump back to its loop. */
        for (opened = 0u; opened < loops; ++opened) {
            v9x_u32 pick = loops;

            for (n = 0u; n < loops; ++n) {
                if (start[n] == pc && end[n] != back_from &&
                    (pick == loops || end[n] > end[pick])) {
                    pick = n;
                }
            }
            if (pick == loops) {
                break;
            }
            if (sim->depth >= 32u) {
                sim->error = 1;
                break;
            }
            sim->frame[sim->depth].loop = 1u;
            sim->frame[sim->depth].parent = sim->mask;
            sim->frame[sim->depth].taken = 0u;
            sim->frame[sim->depth].broken = 0u;
            sim->frame[sim->depth].cont = 0u;
            ++sim->depth;
            /* Mark it opened by moving its start out of the way for this
             * pass; restored when its WHILE falls through. */
            start[pick] = -1 - start[pick];
        }
        back = 0;
        back_from = -1;
        if (v9x_intel_hsw_eu_decode(words + 4u * (v9x_u32)pc, &inst) !=
                V9X_STATUS_OK) {
            sim->error = 1;
            break;
        }
        ++sim->executed;
        if (v9x_hsw_sim_is_flow(inst.opcode)) {
            v9x_u32 before = sim->depth;
            v9x_s32 next = v9x_hsw_sim_flow(sim, &inst, words, pc, count,
                                            &back);

            /* A WHILE that fell through closed its loop: its start opens
             * a frame again if the run comes back to it from outside. */
            if (inst.opcode == V9X_HSW_EU_OP_WHILE && !back &&
                sim->depth < before) {
                for (n = 0u; n < loops; ++n) {
                    if (end[n] == pc && start[n] < 0) {
                        start[n] = -1 - start[n];
                    }
                }
            }
            if (back) {
                back_from = pc;
            }
            pc = next;
            continue;
        }
        v9x_hsw_sim_step(sim, &inst);
        ++pc;
    }
    if (sim->depth != 0u && sim->ended) {
        sim->error = 1;     /* a block still open at the end */
    }
    return sim->ended && !sim->error;
}
