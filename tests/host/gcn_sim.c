/*
 * The GCN 3 pixel and quad model; see gcn_sim.h. Field layouts are the
 * ones vi_shader.h documents and test_vi_3d.c pins to LLVM's GFX8 bytes.
 *
 * Every VALU, VINTRP, MIMG and EXP instruction runs in each lane EXEC
 * has, from that lane's VGPRs; a compare writes one bit per lane (0 for a
 * lane EXEC does not have, as the ISA guide's VOPC section states), and
 * v_cndmask and v_addc read theirs. Scalar instructions run once. Lanes
 * past sim->lanes do not exist: EXEC is held to the lanes modelled.
 */
#include <math.h>
#include <string.h>

#include "gcn_sim.h"

/* Source operand numbers (GCN 3 ISA, "Scalar ALU operands"). */
#define SIM_SRC_VCC_LO     106ul
#define SIM_SRC_VCC_HI     107ul
#define SIM_SRC_M0         124ul
#define SIM_SRC_EXEC_LO    126ul
#define SIM_SRC_EXEC_HI    127ul
#define SIM_SRC_INT_FIRST  128ul    /* 0 */
#define SIM_SRC_INT_LAST   192ul    /* 64 */
#define SIM_SRC_NEG_FIRST  193ul    /* -1 */
#define SIM_SRC_NEG_LAST   208ul    /* -16 */
#define SIM_SRC_LITERAL    255ul
#define SIM_SRC_VGPR       256ul

#define SIM_TWO_PI         6.283185307179586

/* The float inline constants 240-247 (0.5, -0.5, 1, -1, 2, -2, 4, -4). */
static const v9x_u32 sim_inline_float[8] = {
    0x3f000000ul, 0xbf000000ul, 0x3f800000ul, 0xbf800000ul,
    0x40000000ul, 0xc0000000ul, 0x40800000ul, 0xc0800000ul
};

static float sim_f(v9x_u32 bits)
{
    union {
        v9x_u32 u;
        float f;
    } c;

    c.u = bits;
    return c.f;
}

static v9x_u32 sim_u(float value)
{
    union {
        v9x_u32 u;
        float f;
    } c;

    c.f = value;
    return c.u;
}

static int sim_fail(struct v9x_gcn_sim *sim, v9x_u32 at, const char *why)
{
    sim->error_at = at;
    sim->error = why;
    return 0;
}

/* The lanes modelled, as an EXEC mask. */
static v9x_u32 sim_lane_mask(const struct v9x_gcn_sim *sim)
{
    v9x_u32 lanes = sim->lanes;

    if (lanes == 0ul || lanes > V9X_GCN_SIM_LANES) {
        lanes = 1ul;
    }
    return (1ul << lanes) - 1ul;
}

static v9x_u32 sim_lane_count(const struct v9x_gcn_sim *sim)
{
    return sim->lanes == V9X_GCN_SIM_LANES ? V9X_GCN_SIM_LANES : 1ul;
}

static int sim_lane_on(const struct v9x_gcn_sim *sim, v9x_u32 lane)
{
    return ((sim->exec[0] >> lane) & 1ul) != 0ul;
}

void v9x_gcn_sim_reset(struct v9x_gcn_sim *sim)
{
    memset(sim, 0, sizeof(*sim));
    sim->lanes = 1ul;
    sim->exec[0] = 1ul;
    sim->error_at = 0xfffffffful;
}

float v9x_gcn_sim_vgpr(const struct v9x_gcn_sim *sim, v9x_u32 n)
{
    return sim_f(sim->v[0][n]);
}

float v9x_gcn_sim_lane_vgpr(const struct v9x_gcn_sim *sim, v9x_u32 lane,
                            v9x_u32 n)
{
    return sim_f(sim->v[lane][n]);
}

/* A 32-bit source in lane; *literal_used set when it took the literal. */
static int sim_read(struct v9x_gcn_sim *sim, v9x_u32 lane, v9x_u32 src,
                    v9x_u32 literal, int has_literal, v9x_u32 *value,
                    int *literal_used)
{
    if (src >= SIM_SRC_VGPR) {
        *value = sim->v[lane][src - SIM_SRC_VGPR];
        return 1;
    }
    if (src < V9X_GCN_SIM_SGPRS) {
        *value = sim->s[src];
        return 1;
    }
    if (src == SIM_SRC_VCC_LO || src == SIM_SRC_VCC_HI) {
        *value = sim->vcc[src - SIM_SRC_VCC_LO];
        return 1;
    }
    if (src == SIM_SRC_EXEC_LO || src == SIM_SRC_EXEC_HI) {
        *value = sim->exec[src - SIM_SRC_EXEC_LO];
        return 1;
    }
    if (src == SIM_SRC_M0) {
        *value = sim->m0;
        return 1;
    }
    if (src >= SIM_SRC_INT_FIRST && src <= SIM_SRC_INT_LAST) {
        *value = src - SIM_SRC_INT_FIRST;
        return 1;
    }
    if (src >= SIM_SRC_NEG_FIRST && src <= SIM_SRC_NEG_LAST) {
        *value = (v9x_u32)0 - (src - SIM_SRC_INT_LAST);
        return 1;
    }
    if (src >= 240ul && src <= 247ul) {
        *value = sim_inline_float[src - 240ul];
        return 1;
    }
    if (src == SIM_SRC_LITERAL && has_literal) {
        *value = literal;
        if (literal_used != 0) {
            *literal_used = 1;
        }
        return 1;
    }
    return 0;
}

/* A 64-bit scalar source: an SGPR pair, VCC, EXEC, or an inline integer
 * (sign-extended, as the ISA guide has 64-bit operands take them). */
static int sim_read64(struct v9x_gcn_sim *sim, v9x_u32 src, v9x_u32 *pair)
{
    if (src + 1ul < V9X_GCN_SIM_SGPRS) {
        pair[0] = sim->s[src];
        pair[1] = sim->s[src + 1ul];
        return 1;
    }
    if (src == SIM_SRC_VCC_LO) {
        pair[0] = sim->vcc[0];
        pair[1] = sim->vcc[1];
        return 1;
    }
    if (src == SIM_SRC_EXEC_LO) {
        pair[0] = sim->exec[0];
        pair[1] = sim->exec[1];
        return 1;
    }
    if (src >= SIM_SRC_INT_FIRST && src <= SIM_SRC_NEG_LAST) {
        (void)sim_read(sim, 0ul, src, 0ul, 0, &pair[0], 0);
        pair[1] = src >= SIM_SRC_NEG_FIRST ? 0xfffffffful : 0ul;
        return 1;
    }
    return 0;
}

/* EXEC holds only the lanes modelled. */
static void sim_hold_exec(struct v9x_gcn_sim *sim)
{
    sim->exec[0] &= sim_lane_mask(sim);
    sim->exec[1] = 0ul;
}

static int sim_write64(struct v9x_gcn_sim *sim, v9x_u32 dst,
                       const v9x_u32 *pair)
{
    if (dst + 1ul < V9X_GCN_SIM_SGPRS) {
        sim->s[dst] = pair[0];
        sim->s[dst + 1ul] = pair[1];
        return 1;
    }
    if (dst == SIM_SRC_VCC_LO) {
        sim->vcc[0] = pair[0];
        sim->vcc[1] = pair[1];
        return 1;
    }
    if (dst == SIM_SRC_EXEC_LO) {
        sim->exec[0] = pair[0];
        sim->exec[1] = pair[1];
        sim_hold_exec(sim);
        return 1;
    }
    return 0;
}

static int sim_write32(struct v9x_gcn_sim *sim, v9x_u32 dst, v9x_u32 value)
{
    if (dst < V9X_GCN_SIM_SGPRS) {
        sim->s[dst] = value;
        return 1;
    }
    if (dst == SIM_SRC_M0) {
        sim->m0 = value;
        return 1;
    }
    if (dst == SIM_SRC_VCC_LO || dst == SIM_SRC_VCC_HI) {
        sim->vcc[dst - SIM_SRC_VCC_LO] = value;
        return 1;
    }
    if (dst == SIM_SRC_EXEC_LO || dst == SIM_SRC_EXEC_HI) {
        sim->exec[dst - SIM_SRC_EXEC_LO] = value;
        sim_hold_exec(sim);
        return 1;
    }
    return 0;
}

/*
 * The constant bus (GCN 3 ISA, "VALU instruction operands"): a VALU
 * instruction reads at most one SGPR, VCC, M0, EXEC or literal; the same
 * SGPR read twice counts once. The model refuses a word that reads more,
 * which the hardware would run with garbage in one of them.
 */
static int sim_scalar(v9x_u32 field)
{
    return field < V9X_GCN_SIM_SGPRS || field == SIM_SRC_VCC_LO ||
           field == SIM_SRC_VCC_HI || field == SIM_SRC_M0 ||
           field == SIM_SRC_EXEC_LO || field == SIM_SRC_EXEC_HI ||
           field == SIM_SRC_LITERAL;
}

/* How many of VOP3's three source fields op reads: v_cndmask_b32 and
 * v_addc_u32 read src2 as their condition pair. */
static v9x_u32 sim_vop3_sources(v9x_u32 op)
{
    if (op == 0x100ul || op == 0x11cul) {
        return 3ul;
    }
    if (op >= 0x140ul && op < 0x1c0ul) {
        return 1ul;
    }
    if (op >= 0x1c0ul && op < 0x200ul) {
        return 3ul;
    }
    return 2ul;
}

static int sim_bus_ok(const v9x_u32 *fields, v9x_u32 count)
{
    v9x_u32 seen = 0xfffffffful;
    v9x_u32 n;

    for (n = 0ul; n < count; ++n) {
        if (!sim_scalar(fields[n]) || fields[n] == seen) {
            continue;
        }
        if (seen != 0xfffffffful) {
            return 0;
        }
        seen = fields[n];
    }
    return 1;
}

/* IEEE single to half, rounded toward zero (v_cvt_pkrtz_f16_f32). */
static v9x_u32 sim_half_rtz(float value)
{
    v9x_u32 bits = sim_u(value);
    v9x_u32 sign = (bits >> 16) & 0x8000ul;
    long exponent = (long)((bits >> 23) & 0xfful) - 127L + 15L;
    v9x_u32 mantissa = bits & 0x7ffffful;

    if (((bits >> 23) & 0xfful) == 0xfful) {
        return sign | 0x7c00ul | (mantissa != 0ul ? 0x200ul : 0ul);
    }
    if (exponent >= 31L) {
        return sign | 0x7bfful;     /* toward zero: the largest finite */
    }
    if (exponent <= 0L) {
        if (exponent < -10L) {
            return sign;
        }
        mantissa |= 0x800000ul;
        return sign | (mantissa >> (unsigned)(14L - exponent));
    }
    return sign | ((v9x_u32)exponent << 10) | (mantissa >> 13);
}

static float sim_from_half(v9x_u32 half)
{
    v9x_u32 sign = (half & 0x8000ul) << 16;
    v9x_u32 exponent = (half >> 10) & 0x1ful;
    v9x_u32 mantissa = half & 0x3fful;

    if (exponent == 0ul) {
        float value = (float)mantissa / 16777216.0f;   /* 2^-24 */

        return sign != 0ul ? -value : value;
    }
    if (exponent == 31ul) {
        return sim_f(sign | 0x7f800000ul | (mantissa << 13));
    }
    return sim_f(sign | ((exponent + 112ul) << 23) | (mantissa << 13));
}

/*
 * One record's components for a buffer data format (BUF_DATA_FORMAT,
 * word 3 18:15) and number format (14:12), from the GCN 3 ISA guide's
 * buffer formats: the ones vertex fetch here uses. Components a format
 * lacks read 0; DST_SEL picks from these.
 */
static v9x_u32 sim_buffer_bits(const v9x_u8 *at, v9x_u32 bytes)
{
    v9x_u32 value = 0ul;
    v9x_u32 index;

    for (index = 0ul; index < bytes; ++index) {
        value |= (v9x_u32)at[index] << (8u * (unsigned)index);
    }
    return value;
}

static float sim_buffer_number(v9x_u32 bits, v9x_u32 width, v9x_u32 number)
{
    v9x_u32 top = width == 32ul ? 0xfffffffful : (1ul << width) - 1ul;
    long signed_value;

    bits &= top;
    if (width < 32ul && (bits & (1ul << (width - 1ul))) != 0ul) {
        signed_value = (long)bits - (long)(1ul << width);
    } else {
        signed_value = (long)bits;
    }
    switch (number) {
    case 0ul:   /* UNORM */
        return (float)bits / (float)top;
    case 1ul: { /* SNORM: the most negative clamps to -1 */
        float value = (float)signed_value /
                      (float)((1ul << (width - 1ul)) - 1ul);

        return value < -1.0f ? -1.0f : value;
    }
    case 2ul:   /* USCALED */
        return (float)bits;
    case 3ul:   /* SSCALED */
        return (float)signed_value;
    default:    /* FLOAT: 16- or 32-bit */
        return width == 16ul ? sim_from_half(bits) : sim_f(bits);
    }
}

static int sim_buffer_format(const struct v9x_gcn_sim *sim, v9x_u32 at,
                             v9x_u32 data, v9x_u32 number, float raw[4])
{
    static const v9x_u32 widths_2_10_10_10[4] = { 10ul, 10ul, 10ul, 2ul };
    v9x_u32 comps;
    v9x_u32 width;
    v9x_u32 bytes;
    v9x_u32 chan;

    switch (data) {
    case 4ul:  comps = 1ul; width = 32ul; break;    /* 32 */
    case 11ul: comps = 2ul; width = 32ul; break;    /* 32_32 */
    case 13ul: comps = 3ul; width = 32ul; break;    /* 32_32_32 */
    case 14ul: comps = 4ul; width = 32ul; break;    /* 32_32_32_32 */
    case 5ul:  comps = 2ul; width = 16ul; break;    /* 16_16 */
    case 12ul: comps = 4ul; width = 16ul; break;    /* 16_16_16_16 */
    case 10ul: comps = 4ul; width = 8ul;  break;    /* 8_8_8_8 */
    case 9ul:  comps = 4ul; width = 0ul;  break;    /* 2_10_10_10 */
    default:
        return 0;
    }
    if (number != 0ul && number != 1ul && number != 2ul && number != 3ul &&
        number != 7ul) {
        return 0;
    }
    /* FLOAT only for 16- and 32-bit components. */
    if (number == 7ul && width != 16ul && width != 32ul) {
        return 0;
    }
    bytes = width == 0ul ? 4ul : comps * width / 8ul;
    if (at > sim->buffer_bytes || sim->buffer_bytes - at < bytes) {
        return 0;
    }
    if (width == 0ul) {
        v9x_u32 packed = sim_buffer_bits(sim->buffer + at, 4ul);
        v9x_u32 shift = 0ul;

        for (chan = 0ul; chan < 4ul; ++chan) {
            raw[chan] = sim_buffer_number(packed >> shift,
                                          widths_2_10_10_10[chan], number);
            shift += widths_2_10_10_10[chan];
        }
        return 1;
    }
    for (chan = 0ul; chan < comps; ++chan) {
        raw[chan] = sim_buffer_number(
            sim_buffer_bits(sim->buffer + at + chan * width / 8ul,
                            width / 8ul),
            width, number);
    }
    return 1;
}

static float sim_min(float a, float b)
{
    return a < b ? a : b;
}

static float sim_max(float a, float b)
{
    return a > b ? a : b;
}

/* v_cmp_*_f32's sixteen predicates, op & 0Fh. */
static int sim_compare(v9x_u32 which, float a, float b)
{
    int unordered = (a != a) || (b != b);

    switch (which) {
    case 0x0ul: return 0;
    case 0x1ul: return a < b;
    case 0x2ul: return a == b;
    case 0x3ul: return a <= b;
    case 0x4ul: return a > b;
    case 0x5ul: return a < b || a > b;
    case 0x6ul: return a >= b;
    case 0x7ul: return !unordered;
    case 0x8ul: return unordered;
    case 0x9ul: return !(a >= b);
    case 0xaul: return !(a < b || a > b);
    case 0xbul: return !(a > b);
    case 0xcul: return !(a <= b);
    case 0xdul: return !(a == b);
    case 0xeul: return !(a < b);
    default:    return 1;
    }
}

/*
 * The cube instructions, as radeonsi's build_cube_select (ac_llvm_build.c)
 * restates them: the major axis is z where |z| >= |x| and |y|, else y
 * where |y| >= |x|, else x; the face id 4/5, 2/3 or 0/1 (odd for a
 * negative axis); sc is x on z faces times the axis's sign, x on y faces,
 * z on x faces times minus the sign; tc is -y on x and z faces, z times
 * the sign on y faces; ma is twice the major coordinate.
 */
static void sim_cube(float x, float y, float z, float *id, float *sc,
                     float *tc, float *ma)
{
    float ax = (float)fabs(x);
    float ay = (float)fabs(y);
    float az = (float)fabs(z);

    if (az >= ax && az >= ay) {
        *id = z < 0.0f ? 5.0f : 4.0f;
        *sc = z < 0.0f ? -x : x;
        *tc = -y;
        *ma = 2.0f * z;
    } else if (ay >= ax) {
        *id = y < 0.0f ? 3.0f : 2.0f;
        *sc = x;
        *tc = y < 0.0f ? -z : z;
        *ma = 2.0f * y;
    } else {
        *id = x < 0.0f ? 1.0f : 0.0f;
        *sc = x < 0.0f ? z : -z;
        *tc = -y;
        *ma = 2.0f * x;
    }
}

/* abs then neg on a float source, VOP3's order. */
static float sim_modify(float value, v9x_u32 abs, v9x_u32 neg, v9x_u32 n)
{
    if ((abs & (1ul << n)) != 0ul) {
        value = (float)fabs(value);
    }
    if ((neg & (1ul << n)) != 0ul) {
        value = -value;
    }
    return value;
}

/* omod then clamp on a float result. */
static float sim_output(float value, v9x_u32 omod, int clamp)
{
    if (omod == 1ul) {
        value *= 2.0f;
    } else if (omod == 2ul) {
        value *= 4.0f;
    } else if (omod == 3ul) {
        value *= 0.5f;
    }
    if (clamp) {
        value = sim_max(0.0f, sim_min(1.0f, value));
    }
    return value;
}

/* The VALU opcodes (by VOP3 number) the model runs. */
static int sim_valu_known(v9x_u32 op)
{
    if ((op >= 0x40ul && op <= 0x5ful) || op == 0xcaul) {
        return 1;
    }
    switch (op) {
    case 0x100ul: case 0x101ul: case 0x102ul: case 0x103ul: case 0x104ul:
    case 0x105ul: case 0x10aul: case 0x10bul: case 0x110ul: case 0x112ul:
    case 0x113ul:
    case 0x116ul: case 0x119ul: case 0x11cul: case 0x141ul: case 0x151ul:
    case 0x152ul: case 0x153ul: case 0x154ul: case 0x15bul: case 0x160ul:
    case 0x161ul: case 0x162ul: case 0x164ul: case 0x169ul: case 0x16aul:
    case 0x148ul: case 0x15ful:
    case 0x1c1ul: case 0x1c4ul: case 0x1c5ul: case 0x1c6ul: case 0x1c7ul:
    case 0x296ul:
        return 1;
    default:
        return 0;
    }
}

/*
 * One VALU operation in one lane EXEC has, by its VOP3 number (VOPC below
 * 100h, VOP2 from 100h, VOP1 from 140h, VOP3-only above), sources as
 * bits. Float results go through omod and clamp. *bit is a compare's
 * result or a carry out; *pair is the 64-bit operand v_cndmask and v_addc
 * read their lane's bit of.
 */
static void sim_valu(struct v9x_gcn_sim *sim, v9x_u32 lane, v9x_u32 op,
                     v9x_u32 vdst, const v9x_u32 *src, v9x_u32 abs,
                     v9x_u32 neg, v9x_u32 omod, int clamp,
                     const v9x_u32 *pair, int *bit)
{
    float a = sim_modify(sim_f(src[0]), abs, neg, 0ul);
    float b = sim_modify(sim_f(src[1]), abs, neg, 1ul);
    float c = sim_modify(sim_f(src[2]), abs, neg, 2ul);
    v9x_u32 *v = sim->v[lane];
    v9x_u32 in = (pair[0] >> lane) & 1ul;
    float id;
    float sc;
    float tc;
    float ma;
    float result;
    v9x_u32 bits;

    if (op >= 0x40ul && op <= 0x5ful) {
        *bit = sim_compare(op & 0xful, a, b);
        return;
    }
    if (op == 0xcaul) {
        *bit = src[0] == src[1];
        return;
    }
    switch (op) {
    case 0x100ul:   /* v_cndmask_b32: the lane's pair bit picks src1 */
        bits = in != 0ul ? src[1] : src[0];
        if ((abs | neg) != 0ul) {
            bits = sim_u(sim_modify(sim_f(bits), abs, neg,
                                    in != 0ul ? 1ul : 0ul));
        }
        v[vdst] = bits;
        return;
    case 0x101ul: result = a + b; break;    /* v_add_f32 */
    case 0x102ul: result = a - b; break;    /* v_sub_f32 */
    case 0x103ul: result = b - a; break;    /* v_subrev_f32 */
    case 0x104ul:   /* v_mul_legacy_f32: DX9's, 0 times anything is 0 */
        result = (a == 0.0f || b == 0.0f) ? 0.0f : a * b;
        break;
    case 0x105ul: result = a * b; break;    /* v_mul_f32 */
    case 0x10aul: result = sim_min(a, b); break;
    case 0x10bul: result = sim_max(a, b); break;
    case 0x110ul:   /* v_lshrrev_b32: src1 >> src0 (GCN3 VOP2 10h) */
        v[vdst] = src[1] >> (src[0] & 31ul);
        return;
    case 0x112ul:   /* v_lshlrev_b32: src1 << src0 */
        v[vdst] = src[1] << (src[0] & 31ul);
        return;
    case 0x113ul:
        v[vdst] = src[0] & src[1];
        return;
    case 0x116ul:   /* v_mac_f32: dst += a b */
        result = a * b + sim_f(v[vdst]);
        break;
    case 0x119ul:   /* v_add_u32, carry out to VCC */
        bits = src[0] + src[1];
        *bit = bits < src[0];
        v[vdst] = bits;
        return;
    case 0x11cul:   /* v_addc_u32, carry in and out VCC */
        bits = src[0] + src[1] + in;
        *bit = bits < src[0] || (bits == src[0] && in != 0ul);
        v[vdst] = bits;
        return;
    case 0x141ul:   /* v_mov_b32 */
        v[vdst] = (abs | neg) != 0ul ? sim_u(a) : src[0];
        if (clamp || omod != 0ul) {
            v[vdst] = sim_u(sim_output(a, omod, clamp));
        }
        return;
    case 0x151ul: case 0x152ul: case 0x153ul: case 0x154ul:
        /* v_cvt_f32_ubyte0-3 */
        v[vdst] = sim_u((float)(long)((src[0] >> (8u * (unsigned)(op - 0x151ul))) & 0xfful));
        return;
    case 0x15bul: result = a - (float)floor(a); break;  /* v_fract_f32 */
    case 0x15ful: result = (float)floor(a); break;      /* v_floor_f32 */
    case 0x148ul:   /* v_cvt_i32_f32: toward zero, as the ISA guide */
        v[vdst] = (v9x_u32)(long)a;
        return;
    /* The GCN 3 ISA guide's transcendentals: v_exp_f32 2^x, v_log_f32
     * log2 x (0 gives -infinity), v_rsq_f32 1/sqrt(x), and v_sin_f32 and
     * v_cos_f32 of S0 * 2 pi, their argument in revolutions. The model
     * runs them in double; the hardware's are approximate (about 1 ulp),
     * which the shader tests' tolerances allow for. */
    case 0x160ul: result = (float)pow(2.0, (double)a); break;
    case 0x161ul:
        result = a == 0.0f ? -(float)HUGE_VAL
                           : (float)(log((double)a) / log(2.0));
        break;
    case 0x162ul: result = 1.0f / a; break;             /* v_rcp_f32 */
    case 0x164ul: result = (float)(1.0 / sqrt((double)a)); break;
    case 0x169ul: result = (float)sin((double)a * SIM_TWO_PI); break;
    case 0x16aul: result = (float)cos((double)a * SIM_TWO_PI); break;
    case 0x1c1ul: result = a * b + c; break;            /* v_mad_f32 */
    case 0x1c4ul: sim_cube(a, b, c, &id, &sc, &tc, &ma); result = id; break;
    case 0x1c5ul: sim_cube(a, b, c, &id, &sc, &tc, &ma); result = sc; break;
    case 0x1c6ul: sim_cube(a, b, c, &id, &sc, &tc, &ma); result = tc; break;
    case 0x1c7ul: sim_cube(a, b, c, &id, &sc, &tc, &ma); result = ma; break;
    default:        /* v_cvt_pkrtz_f16_f32, 296h */
        v[vdst] = sim_half_rtz(a) | (sim_half_rtz(b) << 16);
        return;
    }
    v[vdst] = sim_u(sim_output(result, omod, clamp));
}

/*
 * One VALU instruction over the lanes EXEC has. fields are its source
 * fields (a VGPR as SIM_SRC_VGPR + n), literal the dword after a one-dword
 * form. A compare writes its lanes' bits to VCC, or to sdst in VOP3, and
 * v_cmpx to EXEC too; v_add_u32 and v_addc_u32 write their carries to
 * VCC. Returns the failure, or 0.
 */
static const char *sim_valu_lanes(struct v9x_gcn_sim *sim, v9x_u32 op,
                                  v9x_u32 vdst, const v9x_u32 *fields,
                                  v9x_u32 literal, int has_literal,
                                  v9x_u32 abs, v9x_u32 neg, v9x_u32 omod,
                                  int clamp, const v9x_u32 *pair, int vop3,
                                  v9x_u32 sdst)
{
    v9x_u32 lanes = sim_lane_count(sim);
    v9x_u32 mask = 0ul;
    v9x_u32 out[2];
    v9x_u32 src[3];
    v9x_u32 lane;
    v9x_u32 n;
    int bit;

    if (!sim_valu_known(op)) {
        return "VALU opcode";
    }
    for (lane = 0ul; lane < lanes; ++lane) {
        if (!sim_lane_on(sim, lane)) {
            continue;
        }
        for (n = 0ul; n < 3ul; ++n) {
            if (!sim_read(sim, lane, fields[n], literal, has_literal, &src[n],
                          0)) {
                return "VALU source";
            }
        }
        bit = 0;
        sim_valu(sim, lane, op, vdst, src, abs, neg, omod, clamp, pair, &bit);
        if (bit) {
            mask |= 1ul << lane;
        }
    }

    out[0] = mask;
    out[1] = 0ul;
    if ((op >= 0x40ul && op <= 0x5ful) || op == 0xcaul) {
        if (op >= 0x50ul && op <= 0x5ful) {
            sim->exec[0] = mask;
            sim->exec[1] = 0ul;
        }
        if (!sim_write64(sim, vop3 ? sdst : SIM_SRC_VCC_LO, out)) {
            return "VOPC destination";
        }
    } else if (op == 0x119ul || op == 0x11cul) {
        sim->vcc[0] = mask;
        sim->vcc[1] = 0ul;
    }
    return 0;
}

/* A taken branch's target: simm16 dwords, signed, from the next word. */
static v9x_u32 sim_target(v9x_u32 pc, v9x_u32 word)
{
    v9x_u32 simm = word & 0xfffful;
    long offset = (simm & 0x8000ul) != 0ul ? (long)simm - 65536L : (long)simm;

    return (v9x_u32)((long)pc + 1L + offset);
}

int v9x_gcn_sim_run(struct v9x_gcn_sim *sim, const v9x_u32 *code,
                    v9x_u32 count)
{
    v9x_u32 pc = 0ul;
    v9x_u32 steps = 0ul;
    v9x_u32 lanes = sim_lane_count(sim);

    sim_hold_exec(sim);
    while (pc < count) {
        v9x_u32 word = code[pc];
        v9x_u32 next = pc + 1ul < count ? code[pc + 1ul] : 0ul;
        int has_next = pc + 1ul < count;
        v9x_u32 fields[3];
        v9x_u32 src[3];
        v9x_u32 pair[2];
        v9x_u32 pair2[2];
        v9x_u32 op;
        v9x_u32 lane;
        const char *why;

        if (++steps > V9X_GCN_SIM_STEPS) {
            return sim_fail(sim, pc, "runaway");
        }
        ++sim->executed;
        pair[0] = sim->vcc[0];
        pair[1] = sim->vcc[1];

        /* Under GPR index mode only VOP1 (checked below) and SALU words
         * (10xxxxxx) are modelled; anything else would need the mode's
         * offset applied, which the model does not do. */
        if (sim->gpr_idx != 0ul && (word & 0xfe000000ul) != 0x7e000000ul &&
            (word & 0xc0000000ul) != 0x80000000ul) {
            return sim_fail(sim, pc, "GPR index mode across a non-VOP1");
        }

        /* VOPC 0111110 and VOP1 0111111, then VOP2 (bit 31 clear). */
        if ((word & 0xfe000000ul) == 0x7c000000ul) {
            op = (word >> 17) & 0xfful;
            fields[0] = word & 0x1fful;
            fields[1] = SIM_SRC_VGPR + ((word >> 9) & 0xfful);
            fields[2] = SIM_SRC_INT_FIRST;
            why = sim_valu_lanes(sim, op, 0ul, fields, next, has_next, 0ul,
                                 0ul, 0ul, 0, pair, 0, 0ul);
            if (why != 0) {
                return sim_fail(sim, pc, why);
            }
            pc += fields[0] == SIM_SRC_LITERAL ? 2ul : 1ul;
            continue;
        }
        if ((word & 0xfe000000ul) == 0x7e000000ul) {
            op = (word >> 9) & 0xfful;
            fields[0] = word & 0x1fful;
            /* v_movrels_b32 (37h): vdst = the VGPR M0 past src0, in each
             * lane EXEC has (GCN 3 ISA, VOP1). GFX9 has no v_movrels; its
             * 37h is v_screen_partition_4se_b32 (vi_shader.h). */
            if (op == 0x37ul) {
                v9x_u32 from;

                if (sim->gfx9 != 0ul) {
                    return sim_fail(sim, pc, "v_movrels on GFX9");
                }
                if (fields[0] < SIM_SRC_VGPR) {
                    return sim_fail(sim, pc, "v_movrels source");
                }
                from = fields[0] - SIM_SRC_VGPR + sim->m0;
                if (from >= V9X_GCN_SIM_VGPRS) {
                    return sim_fail(sim, pc, "v_movrels past the VGPRs");
                }
                for (lane = 0ul; lane < lanes; ++lane) {
                    if (sim_lane_on(sim, lane)) {
                        sim->v[lane][(word >> 17) & 0xfful] =
                            sim->v[lane][from];
                    }
                }
                pc += 1ul;
                continue;
            }
            /* GPR index mode SRC0: the first source M0[7:0] VGPRs on.
             * Only a VGPR v_mov_b32 is modelled under it; ps20 emits no
             * other. */
            if (sim->gpr_idx != 0ul) {
                if (op != 0x01ul || fields[0] < SIM_SRC_VGPR) {
                    return sim_fail(sim, pc, "VALU under GPR index mode");
                }
                fields[0] += sim->m0 & 0xfful;
                if (fields[0] - SIM_SRC_VGPR >= V9X_GCN_SIM_VGPRS) {
                    return sim_fail(sim, pc, "GPR index past the VGPRs");
                }
            }
            fields[1] = SIM_SRC_INT_FIRST;
            fields[2] = SIM_SRC_INT_FIRST;
            why = sim_valu_lanes(sim, 0x140ul + op, (word >> 17) & 0xfful,
                                 fields, next, has_next, 0ul, 0ul, 0ul, 0,
                                 pair, 0, 0ul);
            if (why != 0) {
                return sim_fail(sim, pc, why);
            }
            pc += fields[0] == SIM_SRC_LITERAL ? 2ul : 1ul;
            continue;
        }
        if ((word & 0x80000000ul) == 0ul) {
            op = (word >> 25) & 0x3ful;
            if ((op == 0x00ul || op == 0x1cul) && sim_scalar(word & 0x1fful)) {
                return sim_fail(sim, pc, "constant bus");   /* and VCC */
            }
            fields[0] = word & 0x1fful;
            fields[1] = SIM_SRC_VGPR + ((word >> 9) & 0xfful);
            fields[2] = SIM_SRC_INT_FIRST;
            why = sim_valu_lanes(sim, 0x100ul + op, (word >> 17) & 0xfful,
                                 fields, next, has_next, 0ul, 0ul, 0ul, 0,
                                 pair, 0, 0ul);
            if (why != 0) {
                return sim_fail(sim, pc, why);
            }
            pc += fields[0] == SIM_SRC_LITERAL ? 2ul : 1ul;
            continue;
        }

        /* SOPP 101111111: the end, branches, waits. */
        if ((word & 0xff800000ul) == 0xbf800000ul) {
            int taken = 0;

            op = (word >> 16) & 0x7ful;
            switch (op) {
            case 0x00ul:    /* s_nop */
            case 0x0cul:    /* s_waitcnt: the model has no latency */
                break;
            case 0x01ul:    /* s_endpgm */
                sim->killed = sim_lane_mask(sim) & ~sim->exec[0];
                return 1;
            case 0x02ul: taken = 1; break;                  /* s_branch */
            case 0x04ul: taken = sim->scc == 0ul; break;    /* scc0 */
            case 0x05ul: taken = sim->scc != 0ul; break;    /* scc1 */
            case 0x06ul:                                    /* vccz */
                taken = (sim->vcc[0] | sim->vcc[1]) == 0ul;
                break;
            case 0x07ul:                                    /* vccnz */
                taken = (sim->vcc[0] | sim->vcc[1]) != 0ul;
                break;
            case 0x08ul:                                    /* execz */
                taken = (sim->exec[0] | sim->exec[1]) == 0ul;
                break;
            case 0x09ul:                                    /* execnz */
                taken = (sim->exec[0] | sim->exec[1]) != 0ul;
                break;
            case 0x1cul:    /* s_set_gpr_idx_off, modelled on GFX9 only */
                if (sim->gfx9 == 0ul) {
                    return sim_fail(sim, pc, "SOPP opcode");
                }
                sim->gpr_idx = 0ul;
                break;
            default:
                return sim_fail(sim, pc, "SOPP opcode");
            }
            pc = taken ? sim_target(pc, word) : pc + 1ul;
            continue;
        }

        /* SOPC 101111110: s_cmp_*_u32 (6-0Bh) into SCC. */
        if ((word & 0xff800000ul) == 0xbf000000ul) {
            int literal_used = 0;

            op = (word >> 16) & 0x7ful;
            /* s_set_gpr_idx_on (11h), GFX9 only here: ssrc1 is the mode
             * bits themselves (LLVM's gfx9_asm_sopc.s); M0[7:0] = ssrc0's
             * low byte, the mode in M0[15:12] as recalled from the GCN 3
             * ISA guide, not checked against a copy. Nothing ps20 emits
             * reads M0's high bits. Only SRC0 is modelled. */
            if (op == 0x11ul && sim->gfx9 != 0ul) {
                if (((word >> 8) & 0xfful) != 0x01ul ||
                    !sim_read(sim, 0ul, word & 0xfful, next, 0, &src[0],
                              &literal_used)) {
                    return sim_fail(sim, pc, "s_set_gpr_idx_on");
                }
                sim->m0 = (src[0] & 0xfful) | (0x1ul << 12);
                sim->gpr_idx = 1ul;
                pc += 1ul;
                continue;
            }
            if (!sim_read(sim, 0ul, word & 0xfful, next, has_next, &src[0],
                          &literal_used) ||
                !sim_read(sim, 0ul, (word >> 8) & 0xfful, next, has_next,
                          &src[1], &literal_used)) {
                return sim_fail(sim, pc, "SOPC source");
            }
            switch (op) {
            case 0x06ul: sim->scc = src[0] == src[1]; break;
            case 0x07ul: sim->scc = src[0] != src[1]; break;
            case 0x08ul: sim->scc = src[0] > src[1]; break;
            case 0x09ul: sim->scc = src[0] >= src[1]; break;
            case 0x0aul: sim->scc = src[0] < src[1]; break;
            case 0x0bul: sim->scc = src[0] <= src[1]; break;
            default:
                return sim_fail(sim, pc, "SOPC opcode");
            }
            pc += literal_used ? 2ul : 1ul;
            continue;
        }

        /* SOP1 101111101: s_mov_b32, s_mov_b64, s_wqm_b64,
         * s_and_saveexec_b64. */
        if ((word & 0xff800000ul) == 0xbe800000ul) {
            v9x_u32 sdst = (word >> 16) & 0x7ful;
            v9x_u32 ssrc = word & 0xfful;
            int literal_used = 0;

            op = (word >> 8) & 0xfful;
            if (op == 0x00ul) {
                if (!sim_read(sim, 0ul, ssrc, next, has_next, &src[0],
                              &literal_used) ||
                    !sim_write32(sim, sdst, src[0])) {
                    return sim_fail(sim, pc, "s_mov_b32 operand");
                }
                pc += literal_used ? 2ul : 1ul;
                continue;
            }
            if (op != 0x01ul && op != 0x07ul && op != 0x20ul) {
                return sim_fail(sim, pc, "SOP1 opcode");
            }
            if (!sim_read64(sim, ssrc, pair)) {
                return sim_fail(sim, pc, "SOP1 64-bit source");
            }
            if (op == 0x07ul) {     /* s_wqm_b64: every quad with a lane */
                v9x_u32 half;
                v9x_u32 quad;

                for (half = 0ul; half < 2ul; ++half) {
                    v9x_u32 out = 0ul;

                    for (quad = 0ul; quad < 8ul; ++quad) {
                        if (((pair[half] >> (4u * (unsigned)quad)) & 0xful) != 0ul) {
                            out |= 0xful << (4u * (unsigned)quad);
                        }
                    }
                    pair[half] = out;
                }
                sim->scc = (pair[0] | pair[1]) != 0ul;
            }
            if (op == 0x20ul) {     /* s_and_saveexec_b64 */
                pair2[0] = sim->exec[0];
                pair2[1] = sim->exec[1];
                sim->exec[0] &= pair[0];
                sim->exec[1] &= pair[1];
                sim_hold_exec(sim);
                sim->scc = (sim->exec[0] | sim->exec[1]) != 0ul;
                pair[0] = pair2[0];
                pair[1] = pair2[1];
            }
            if (!sim_write64(sim, sdst, pair)) {
                return sim_fail(sim, pc, "SOP1 64-bit destination");
            }
            ++pc;
            continue;
        }

        /* SOP2 10, op 29:23 below 60h (1011 is SOPK and the forms
         * above): s_add_u32, s_sub_u32 and the 64-bit and, or, xor,
         * andn2. */
        if ((word & 0xc0000000ul) == 0x80000000ul &&
            ((word >> 23) & 0x7ful) < 0x60ul) {
            v9x_u32 sdst = (word >> 16) & 0x7ful;
            v9x_u32 s0 = word & 0xfful;
            v9x_u32 s1 = (word >> 8) & 0xfful;
            v9x_u32 result;
            int literal_used = 0;

            op = (word >> 23) & 0x7ful;
            if (op == 0x00ul || op == 0x01ul || op == 0x04ul) {
                v9x_u32 carry = op == 0x04ul && sim->scc != 0ul ? 1ul : 0ul;

                if (!sim_read(sim, 0ul, s0, next, has_next, &src[0],
                              &literal_used) ||
                    !sim_read(sim, 0ul, s1, next, has_next, &src[1],
                              &literal_used)) {
                    return sim_fail(sim, pc, "SOP2 source");
                }
                if (op == 0x01ul) {     /* s_sub_u32: SCC the borrow */
                    result = src[0] - src[1];
                    sim->scc = src[0] < src[1];
                } else {                /* s_add_u32, s_addc_u32 */
                    result = src[0] + src[1] + carry;
                    sim->scc = result < src[0] ||
                               (result == src[0] && carry != 0ul);
                }
                if (!sim_write32(sim, sdst, result)) {
                    return sim_fail(sim, pc, "SOP2 destination");
                }
                pc += literal_used ? 2ul : 1ul;
                continue;
            }
            if (!sim_read64(sim, s0, pair) || !sim_read64(sim, s1, pair2)) {
                return sim_fail(sim, pc, "SOP2 64-bit source");
            }
            for (lane = 0ul; lane < 2ul; ++lane) {
                switch (op) {
                case 0x0dul: pair[lane] &= pair2[lane]; break;
                case 0x0ful: pair[lane] |= pair2[lane]; break;
                case 0x11ul: pair[lane] ^= pair2[lane]; break;
                case 0x13ul: pair[lane] &= ~pair2[lane]; break;
                default:
                    return sim_fail(sim, pc, "SOP2 opcode");
                }
            }
            sim->scc = (pair[0] | pair[1]) != 0ul;
            if (!sim_write64(sim, sdst, pair)) {
                return sim_fail(sim, pc, "SOP2 64-bit destination");
            }
            ++pc;
            continue;
        }

        /* VINTRP 110101, one dword: p1 and p2 both leave the value. */
        if ((word & 0xfc000000ul) == 0xd4000000ul) {
            v9x_u32 attr = (word >> 10) & 0x3ful;

            op = (word >> 16) & 3ul;
            if (op > 1ul || attr >= V9X_GCN_SIM_ATTRS) {
                return sim_fail(sim, pc, "VINTRP form");
            }
            for (lane = 0ul; lane < lanes; ++lane) {
                if (sim_lane_on(sim, lane)) {
                    sim->v[lane][(word >> 18) & 0xfful] =
                        sim_u(sim->attr[lane][attr][(word >> 8) & 3ul]);
                }
            }
            ++pc;
            continue;
        }

        /* The two-dword formats. */
        if (!has_next) {
            return sim_fail(sim, pc, "cut off");
        }

        switch (word & 0xfc000000ul) {
        case 0xc0000000ul: {    /* SMEM s_load_dword(x2/x4/x8) */
            v9x_u32 dwords;
            v9x_u32 base[2];
            v9x_u32 at;
            v9x_u32 index;
            v9x_u32 sdata = (word >> 6) & 0x7ful;

            op = (word >> 18) & 0xfful;
            if (op > 3ul || (word & 0x20000ul) == 0ul) {
                return sim_fail(sim, pc, "SMEM form");
            }
            dwords = 1ul << (unsigned)op;
            base[0] = sim->s[(word & 0x3ful) * 2ul];
            base[1] = sim->s[(word & 0x3ful) * 2ul + 1ul];
            if (sim->memory == 0 || base[1] != sim->memory_high ||
                base[0] < sim->memory_low || (next & 3ul) != 0ul) {
                return sim_fail(sim, pc, "SMEM address");
            }
            at = (base[0] - sim->memory_low + next) / 4ul;
            if (at + dwords > sim->memory_dwords ||
                sdata + dwords > V9X_GCN_SIM_SGPRS) {
                return sim_fail(sim, pc, "SMEM range");
            }
            for (index = 0ul; index < dwords; ++index) {
                sim->s[sdata + index] = sim->memory[at + index];
            }
            pc += 2ul;
            continue;
        }
        case 0xc4000000ul: {    /* EXP */
            v9x_u32 target = (word >> 4) & 0x3ful;

            if ((word & 0x800ul) != 0ul) {
                sim->done = 1;
            }
            if (target == 8ul && (word & 0x401ul) != 0x001ul) {
                return sim_fail(sim, pc, "EXP MRTZ form");
            }
            /* A vertex shader's POS0 (12) and PARAM0-31 (32-63), all four
             * channels uncompressed. */
            if (target == 12ul ||
                (target >= 32ul && target < 32ul + V9X_GCN_SIM_ATTRS)) {
                if ((word & 0x40ful) != 0x00ful) {
                    return sim_fail(sim, pc, "EXP vertex form");
                }
                for (lane = 0ul; lane < lanes; ++lane) {
                    v9x_u32 chan;
                    float *to;

                    if (!sim_lane_on(sim, lane)) {
                        continue;
                    }
                    to = target == 12ul ? sim->pos[lane]
                                        : sim->param[lane][target - 32ul];
                    for (chan = 0ul; chan < 4ul; ++chan) {
                        to[chan] = sim_f(sim->v[lane][(next >>
                                                       (8u * (unsigned)chan)) &
                                                      0xfful]);
                    }
                    if (target == 12ul) {
                        sim->pos_exported |= 1ul << lane;
                    } else {
                        sim->params_exported[lane] |= 1ul << (target - 32ul);
                    }
                }
                pc += 2ul;
                continue;
            }
            if (target != 0ul && target != 8ul && target != 9ul) {
                return sim_fail(sim, pc, "EXP target");
            }
            for (lane = 0ul; lane < lanes; ++lane) {
                v9x_u32 *v = sim->v[lane];
                v9x_u32 chan;

                if (!sim_lane_on(sim, lane)) {
                    continue;
                }
                if (target == 8ul) {    /* MRTZ: depth in channel 0 */
                    sim->depth[lane] = sim_f(v[next & 0xfful]);
                    sim->depth_exported |= 1ul << lane;
                    continue;
                }
                if (target != 0ul) {
                    continue;
                }
                if ((word & 0x400ul) != 0ul) {
                    v9x_u32 lo = v[next & 0xfful];
                    v9x_u32 hi = v[(next >> 8) & 0xfful];

                    sim->mrt0[lane][0] = sim_from_half(lo & 0xfffful);
                    sim->mrt0[lane][1] = sim_from_half(lo >> 16);
                    sim->mrt0[lane][2] = sim_from_half(hi & 0xfffful);
                    sim->mrt0[lane][3] = sim_from_half(hi >> 16);
                } else {
                    for (chan = 0ul; chan < 4ul; ++chan) {
                        sim->mrt0[lane][chan] =
                            sim_f(v[(next >> (8u * (unsigned)chan)) & 0xfful]);
                    }
                }
                sim->exported |= 1ul << lane;
            }
            pc += 2ul;
            continue;
        }
        case 0xe0000000ul: {    /* MUBUF buffer_load_format_xyzw, idxen */
            /* GCN 3 MUBUF: OFFSET 11:0, OFFEN 12, IDXEN 13, op 24:18;
             * VADDR 7:0, VDATA 15:8, SRSRC/4 20:16, SOFFSET 31:24 (80h
             * inline 0). Only the indexed format load vertex fetch uses:
             * address = base + index * STRIDE + OFFSET, the V#'s word 3
             * giving the data and number formats and DST_SEL. */
            const v9x_u32 *rsrc = sim->s + ((next >> 16) & 0x1ful) * 4ul;
            v9x_u32 base_low = rsrc[0];
            v9x_u32 base_high = rsrc[1] & 0xfffful;
            v9x_u32 stride = (rsrc[1] >> 16) & 0x3ffful;
            v9x_u32 records = rsrc[2];
            v9x_u32 word3 = rsrc[3];
            v9x_u32 vdata = (next >> 8) & 0xfful;
            v9x_u32 vaddr = next & 0xfful;

            if ((next >> 16 & 0x1ful) * 4ul + 4ul > V9X_GCN_SIM_SGPRS) {
                return sim_fail(sim, pc, "MUBUF SRSRC");
            }
            /* buffer_load_dword (op 14h) with OFFEN, no index: one dword
             * at base + VGPR + OFFSET, the vertex shader's relative
             * constants (vi_vs.c). An offset at or past NUM_RECORDS, in
             * bytes for a buffer without a stride, reads 0: the raw
             * buffer's range check, recalled, unmeasured on a card. */
            if (((word >> 18) & 0x7ful) == 0x14ul &&
                (word & 0x3000ul) == 0x1000ul && (next >> 24) == 0x80ul) {
                for (lane = 0ul; lane < lanes; ++lane) {
                    v9x_u32 offset = sim->v[lane][vaddr] + (word & 0xffful);
                    v9x_u32 bits = 0ul;

                    if (!sim_lane_on(sim, lane)) {
                        continue;
                    }
                    if (offset < records) {
                        if (base_high != sim->buffer_high ||
                            base_low < sim->buffer_low || sim->buffer == 0 ||
                            base_low - sim->buffer_low + offset + 4ul >
                                sim->buffer_bytes) {
                            return sim_fail(sim, pc, "MUBUF dword address");
                        }
                        bits = sim_buffer_bits(sim->buffer + base_low -
                                                   sim->buffer_low + offset,
                                               4ul);
                    }
                    sim->v[lane][vdata] = bits;
                }
                pc += 2ul;
                continue;
            }
            if (((word >> 18) & 0x7ful) != 3ul ||
                (word & 0x3000ul) != 0x2000ul ||
                (next >> 24) != 0x80ul) {
                return sim_fail(sim, pc, "MUBUF form");
            }
            for (lane = 0ul; lane < lanes; ++lane) {
                v9x_u32 index = sim->v[lane][vaddr];
                float raw[4];
                v9x_u32 chan;
                v9x_u32 at;

                if (!sim_lane_on(sim, lane)) {
                    continue;
                }
                raw[0] = raw[1] = raw[2] = raw[3] = 0.0f;
                if (index < records) {
                    if (base_high != sim->buffer_high ||
                        base_low < sim->buffer_low || sim->buffer == 0) {
                        return sim_fail(sim, pc, "MUBUF address");
                    }
                    at = base_low - sim->buffer_low + index * stride +
                         (word & 0xffful);
                    if (!sim_buffer_format(sim, at, (word3 >> 15) & 0xful,
                                           (word3 >> 12) & 7ul, raw)) {
                        return sim_fail(sim, pc, "MUBUF format or range");
                    }
                }
                for (chan = 0ul; chan < 4ul; ++chan) {
                    v9x_u32 sel = (word3 >> (3u * (unsigned)chan)) & 7ul;
                    float value;

                    if (sel == 0ul) {
                        value = 0.0f;
                    } else if (sel == 1ul) {
                        value = 1.0f;
                    } else if (sel >= 4ul) {
                        value = raw[sel - 4ul];
                    } else {
                        return sim_fail(sim, pc, "MUBUF DST_SEL");
                    }
                    sim->v[lane][vdata + chan] = sim_u(value);
                }
            }
            pc += 2ul;
            continue;
        }
        case 0xd0000000ul: {    /* VOP3 */
            v9x_u32 n;

            op = (word >> 16) & 0x3fful;
            for (n = 0ul; n < 3ul; ++n) {
                fields[n] = (next >> (9u * (unsigned)n)) & 0x1fful;
                if (fields[n] == SIM_SRC_LITERAL) {
                    return sim_fail(sim, pc, "VOP3 source");
                }
            }
            if (!sim_bus_ok(fields, sim_vop3_sources(op))) {
                return sim_fail(sim, pc, "constant bus");
            }
            if (op == 0x100ul || op == 0x11cul) {
                if (!sim_read64(sim, fields[2], pair)) {
                    return sim_fail(sim, pc, "VOP3 condition");
                }
            }
            why = sim_valu_lanes(sim, op, word & 0xfful, fields, 0ul, 0,
                                 (word >> 8) & 7ul, (next >> 29) & 7ul,
                                 (next >> 27) & 3ul,
                                 (word & 0x8000ul) != 0ul, pair, 1,
                                 word & 0xfful);
            if (why != 0) {
                return sim_fail(sim, pc, why);
            }
            pc += 2ul;
            continue;
        }
        case 0xd8000000ul: {    /* DS ds_swizzle_b32 */
            /* GCN 3 DS: offset 15:0, op 24:17; ADDR 7:0, VDST 31:24 of
             * the second word. ds_swizzle_b32 (3Dh) with offset bit 15,
             * the quad mode: lane i of a quad takes lane sel_i of the
             * same quad, sel_i offset bits 2i+1:2i, or 0 when EXEC does
             * not have that lane (GCN 3 ISA, DS_SWIZZLE_B32; Mesa's
             * ac_build_ds_swizzle). The other modes are not modelled. */
            v9x_u32 offset = word & 0xfffful;
            v9x_u32 addr = next & 0xfful;
            v9x_u32 vdst = (next >> 24) & 0xfful;
            v9x_u32 got[V9X_GCN_SIM_LANES];

            if (((word >> 17) & 0xfful) != 0x3dul ||
                (offset & 0x8000ul) == 0ul || (word & 0x10000ul) != 0ul) {
                return sim_fail(sim, pc, "DS opcode");
            }
            for (lane = 0ul; lane < lanes; ++lane) {
                v9x_u32 from = (lane & ~3ul) |
                               ((offset >> (2ul * (lane & 3ul))) & 3ul);

                got[lane] = from < lanes && sim_lane_on(sim, from)
                                ? sim->v[from][addr] : 0ul;
            }
            for (lane = 0ul; lane < lanes; ++lane) {
                if (sim_lane_on(sim, lane)) {
                    sim->v[lane][vdst] = got[lane];
                }
            }
            pc += 2ul;
            continue;
        }
        case 0xf0000000ul: {    /* MIMG image_sample(_b, _l, _d) */
            v9x_u32 dmask = (word >> 8) & 0xful;
            v9x_u32 vaddr = next & 0xfful;
            v9x_u32 vdata = (next >> 8) & 0xfful;
            v9x_u32 srsrc = ((next >> 16) & 0x1ful) * 4ul;
            v9x_u32 ssamp = ((next >> 21) & 0x1ful) * 4ul;
            v9x_u32 mimg_op = (word >> 18) & 0x7ful;
            float rgba[4];
            v9x_u32 chan;

            /* image_sample (20h), _d (22h: the derivatives, then the
             * coordinates), _l (24h: the level after them) or _b (25h:
             * the bias first); the callback tells them apart by
             * mimg_word. The address is read before vdata is written,
             * so they may overlap (vi_shader.c's fixed PSs do). */
            if ((mimg_op != 0x20ul && mimg_op != 0x22ul &&
                 mimg_op != 0x24ul && mimg_op != 0x25ul) ||
                sim->sample == 0) {
                return sim_fail(sim, pc, "MIMG opcode");
            }
            if (vaddr + V9X_GCN_SIM_ADDRESS > V9X_GCN_SIM_VGPRS) {
                return sim_fail(sim, pc, "MIMG registers");
            }
            for (lane = 0ul; lane < lanes; ++lane) {
                for (chan = 0ul; chan < V9X_GCN_SIM_ADDRESS; ++chan) {
                    sim->address[lane][chan] =
                        sim_f(sim->v[lane][vaddr + chan]);
                }
            }
            sim->mimg_word = word;
            for (lane = 0ul; lane < lanes; ++lane) {
                v9x_u32 out = vdata;

                if (!sim_lane_on(sim, lane)) {
                    continue;
                }
                sim->lane = lane;
                sim->sample(&sim->s[srsrc], &sim->s[ssamp],
                            sim->address[lane], dmask, rgba);
                for (chan = 0ul; chan < 4ul; ++chan) {
                    if ((dmask & (1ul << chan)) != 0ul) {
                        sim->v[lane][out++] = sim_u(rgba[chan]);
                    }
                }
            }
            pc += 2ul;
            continue;
        }
        default:
            break;
        }
        return sim_fail(sim, pc, "format");
    }
    return sim_fail(sim, pc, "ran off the end");
}
