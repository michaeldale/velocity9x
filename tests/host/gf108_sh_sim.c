/*
 * ga102_sh_sim.h's model for the GF108's instructions, under GF108 names:
 * what a program computes, read back from its words alone. The bits are
 * taken from envytools' envydis/gf100.c, the disassembler written from
 * watching NVIDIA's own driver, and not from Mesa, which
 * gf108_shader.c follows. An instruction with a bit this does not know set
 * stops it.
 *
 * The chip waits for results itself, so there is no hazard to look for:
 * gf108_sh_hazard only holds a program to being whole instructions that end
 * with exit.
 */
#include <math.h>
#include <string.h>

#include "gf108_sh_sim.h"

#define ZERO 63ul

static float as_float(v9x_u32 bits)
{
    float value;

    memcpy(&value, &bits, sizeof value);
    return value;
}

static v9x_u32 as_bits(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof bits);
    return bits;
}

float gf108_sim_reg(const struct ga102_sim *sim, v9x_u32 reg)
{
    return as_float(sim->reg[reg]);
}

static int stop(struct ga102_sim *sim, const char *error)
{
    sim->error = error;
    return 0;
}

static v9x_u32 field(v9x_u32 word, unsigned int at, unsigned int width)
{
    return (word >> at) & ((1ul << width) - 1ul);
}

static v9x_u32 reg_bits(const struct ga102_sim *sim, v9x_u32 reg)
{
    return reg == ZERO ? 0ul : sim->reg[reg];
}

static void write_reg(struct ga102_sim *sim, v9x_u32 low, v9x_u32 bits)
{
    if (field(low, 14u, 6u) != ZERO) {
        sim->reg[field(low, 14u, 6u)] = bits;
    }
}

static void write_float(struct ga102_sim *sim, v9x_u32 low, float value,
                        int saturate)
{
    if (saturate) {
        value = value > 0.0f ? value : 0.0f;
        value = value > 1.0f ? 1.0f : value;
    }
    write_reg(sim, low, as_bits(value));
}

/* Absolute first, then negated. */
static float with_signs(v9x_u32 bits, v9x_u32 negate, v9x_u32 absolute)
{
    if (absolute != 0ul) {
        bits &= 0x7ffffffful;
    }
    if (negate != 0ul) {
        bits ^= 0x80000000ul;
    }
    return as_float(bits);
}

static int constant(struct ga102_sim *sim, v9x_u32 low, v9x_u32 high,
                    v9x_u32 *bits)
{
    v9x_u32 at = field(low, 26u, 6u) | (field(high, 0u, 10u) << 6);

    if (field(high, 10u, 4u) != 0ul || (at & 3ul) != 0ul ||
        at / 4ul >= GA102_SIM_CONSTANTS) {
        return stop(sim, "a constant outside buffer 0");
    }
    *bits = sim->c[at / 4ul];
    return 1;
}

/* The second and third sources of the long arithmetic form: which of them
 * is a constant or an immediate is in bits 15:14 of the second word. */
static int sources(struct ga102_sim *sim, v9x_u32 low, v9x_u32 high,
                   v9x_u32 *b, v9x_u32 *c)
{
    v9x_u32 third = field(high, 17u, 6u);

    *c = reg_bits(sim, third);
    switch (field(high, 14u, 2u)) {
    case 0ul:
        if (field(high, 0u, 14u) != 0ul) {
            return stop(sim, "bits where there is no constant");
        }
        *b = reg_bits(sim, field(low, 26u, 6u));
        return 1;
    case 1ul:
        return constant(sim, low, high, b);
    case 2ul:
        *b = reg_bits(sim, third);
        return constant(sim, low, high, c);
    default:
        *b = (field(low, 26u, 6u) << 12) | (field(high, 0u, 14u) << 18);
        return 1;
    }
}

static int not_a_number(float value)
{
    return value != value;
}

/* Bits 0 less, 1 equal, 2 greater, 3 unordered. */
static int compare(v9x_u32 cc, float a, float b)
{
    if (not_a_number(a) || not_a_number(b)) {
        return (cc & 8ul) != 0ul;
    }
    return a < b ? (cc & 1ul) != 0ul :
           a == b ? (cc & 2ul) != 0ul : (cc & 4ul) != 0ul;
}

static int predicate(const struct ga102_sim *sim, v9x_u32 number,
                     v9x_u32 inverted)
{
    return (number == 7ul ? 1 : sim->pred[number]) ^ (int)inverted;
}

/* Low bits 2:0 are 0: 32-bit floats. */
static int step_float(struct ga102_sim *sim, v9x_u32 low, v9x_u32 high)
{
    v9x_u32 op = field(high, 26u, 6u);
    v9x_u32 a_bits = reg_bits(sim, field(low, 20u, 6u));
    v9x_u32 b_bits;
    v9x_u32 c_bits;
    v9x_u32 pick;
    float a;
    float b;
    float c;

    switch (op) {
    case 0x30ul: /* interp */
        pick = field(high, 0u, 16u);
        if (field(low, 20u, 6u) != ZERO || field(low, 26u, 6u) != ZERO ||
            field(high, 17u, 6u) != ZERO || field(low, 3u, 3u) != 0ul ||
            (field(low, 6u, 4u) != 0ul && field(low, 6u, 4u) != 2ul) ||
            pick >= 0x400ul || (pick & 3ul) != 0ul) {
            return stop(sim, "an interpolation the model does not have");
        }
        /* 1 as it is, over w; 2 flat. */
        sim->in_read[pick / 4ul] = field(low, 6u, 4u) != 0ul ? 2ul : 1ul;
        write_reg(sim, low, sim->in[pick / 4ul]);
        return 1;
    case 0x32ul: /* rcp and its kind */
        a = with_signs(a_bits, field(low, 9u, 1u), field(low, 7u, 1u));
        switch (field(low, 26u, 6u)) {
        /* What the step before made ready: the model keeps it as it is. */
        case 0ul: a = (float)cos((double)a); break;
        case 1ul: a = (float)sin((double)a); break;
        case 2ul: a = (float)pow(2.0, (double)a); break;
        case 3ul: a = (float)(log((double)a) / log(2.0)); break;
        case 4ul: a = 1.0f / a; break;
        case 5ul: a = (float)(1.0 / sqrt((double)a)); break;
        default: return stop(sim, "a function the model does not have");
        }
        write_float(sim, low, a, field(low, 5u, 1u) != 0ul);
        return 1;
    default:
        break;
    }
    if (!sources(sim, low, high, &b_bits, &c_bits)) {
        return 0;
    }
    switch (op) {
    case 0x14ul: /* add */
        a = with_signs(a_bits, field(low, 9u, 1u), field(low, 7u, 1u));
        b = with_signs(b_bits, field(low, 8u, 1u), field(low, 6u, 1u));
        if ((high & 0x03f40000ul) != 0ul || (low & 0x38ul) != 0ul) {
            return stop(sim, "an addition the model does not have");
        }
        write_float(sim, low, a + b, field(high, 17u, 1u) != 0ul);
        return 1;
    case 0x16ul: /* mul */
        if ((high & 0x007e0000ul) != 0ul || (low & 0x358ul) != 0ul ||
            (field(high, 23u, 2u) != 0ul && field(high, 23u, 2u) != 3ul)) {
            return stop(sim, "a product the model does not have");
        }
        a = as_float(a_bits);
        b = as_float(b_bits);
        c = field(low, 7u, 1u) != 0ul && (a == 0.0f || b == 0.0f) ? 0.0f :
                                                                    a * b;
        write_float(sim, low, field(high, 25u, 1u) != 0ul ? -c : c,
                    field(low, 5u, 1u) != 0ul);
        return 1;
    case 0x18ul: /* made ready for a sine, or with bit 5 a power of two */
        if (field(low, 20u, 6u) != 0ul || field(high, 14u, 9u) != 0ul ||
            field(high, 23u, 3u) != 0ul || (low & 0x298ul) != 0ul) {
            return stop(sim, "a preparation the model does not have");
        }
        write_float(sim, low, with_signs(b_bits, field(low, 8u, 1u),
                                         field(low, 6u, 1u)), 0);
        return 1;
    case 0x0cul: /* fma */
        if ((high & 0x03800000ul) != 0ul || (low & 0xd8ul) != 0ul) {
            return stop(sim, "a fused product the model does not have");
        }
        a = with_signs(a_bits, field(low, 9u, 1u), 0ul);
        c = with_signs(c_bits, field(low, 8u, 1u), 0ul);
        write_float(sim, low, a * as_float(b_bits) + c,
                    field(low, 5u, 1u) != 0ul);
        return 1;
    case 0x02ul: /* min where the predicate at 17 holds, else max */
        if ((high & 0x03e10000ul) != 0ul) {
            return stop(sim, "a minimum the model does not have");
        }
        a = with_signs(a_bits, field(low, 9u, 1u), field(low, 7u, 1u));
        b = with_signs(b_bits, field(low, 8u, 1u), field(low, 6u, 1u));
        if (not_a_number(a)) {
            write_reg(sim, low, as_bits(b));
        } else if (not_a_number(b) ||
                   (predicate(sim, field(high, 17u, 3u),
                              field(high, 20u, 1u)) ? a <= b : a >= b)) {
            write_reg(sim, low, as_bits(a));
        } else {
            write_reg(sim, low, as_bits(b));
        }
        return 1;
    case 0x08ul: /* set to a predicate, and PT */
    case 0x09ul: /* the condition's fourth bit, unordered, is bit 26 */
        if (field(high, 17u, 3u) != 7ul || field(high, 20u, 3u) != 0ul ||
            field(low, 14u, 3u) != 7ul || (low & 0x38ul) != 0ul) {
            return stop(sim, "a comparison the model does not have");
        }
        a = with_signs(a_bits, field(low, 9u, 1u), field(low, 7u, 1u));
        b = with_signs(b_bits, field(low, 8u, 1u), field(low, 6u, 1u));
        sim->pred[field(low, 17u, 3u)] =
            compare(field(high, 23u, 4u), a, b);
        return 1;
    default:
        return stop(sim, "a float instruction the model does not have");
    }
}

/* Low bits 2:0 are 2: the second source is 32 bits. */
static int step_long(struct ga102_sim *sim, v9x_u32 low, v9x_u32 high)
{
    v9x_u32 op = field(high, 26u, 6u);
    v9x_u32 bits = field(low, 26u, 6u) | (field(high, 0u, 26u) << 6);
    float a = with_signs(reg_bits(sim, field(low, 20u, 6u)),
                         op == 0x0aul ? field(low, 9u, 1u) : 0ul,
                         op == 0x0aul ? field(low, 7u, 1u) : 0ul);

    if (op == 0x06ul) { /* mov */
        if (field(low, 3u, 6u) != 0x3cul) {
            return stop(sim, "a move of part of a word");
        }
        write_reg(sim, low, bits);
        return 1;
    }
    if (op == 0x0aul) { /* add */
        write_float(sim, low, a + as_float(bits), 0);
        return 1;
    }
    if (op == 0x0cul) { /* mul */
        write_float(sim, low, a * as_float(bits), field(low, 5u, 1u) != 0ul);
        return 1;
    }
    return stop(sim, "a long instruction the model does not have");
}

/* Low bits 2:0 are 4: moves, selects and conversions. */
static int step_move(struct ga102_sim *sim, v9x_u32 low, v9x_u32 high)
{
    v9x_u32 b_bits;
    v9x_u32 c_bits;

    if (field(high, 14u, 2u) == 3ul) {
        return stop(sim, "an immediate of 20 bits");
    }
    if (field(high, 26u, 6u) != 0x08ul && field(high, 17u, 6u) != 0ul &&
        field(high, 26u, 6u) != 0x04ul && field(high, 26u, 6u) != 0x05ul) {
        return stop(sim, "a move the model does not have");
    }
    if (!sources(sim, low, high, &b_bits, &c_bits)) {
        return 0;
    }
    switch (field(high, 26u, 6u)) {
    case 0x0aul: /* mov */
        if (field(low, 5u, 4u) != 0xful) {
            return stop(sim, "a move of part of a word");
        }
        write_reg(sim, low, b_bits);
        return 1;
    case 0x08ul: /* selp */
        write_reg(sim, low, predicate(sim, field(high, 17u, 3u),
                                      field(high, 20u, 1u)) ?
                            reg_bits(sim, field(low, 20u, 6u)) : b_bits);
        return 1;
    case 0x04ul: /* cvt: f32 to f32, rounded down to a whole number */
        if (field(low, 20u, 3u) != 2ul || field(low, 23u, 3u) != 2ul ||
            field(low, 7u, 1u) != 1ul || field(high, 17u, 9u) != 1ul) {
            return stop(sim, "a conversion the model does not have");
        }
        write_reg(sim, low, as_bits((float)floor((double)with_signs(
            b_bits, field(low, 8u, 1u), field(low, 6u, 1u)))));
        return 1;
    case 0x05ul: /* cvt: f32 to s32, towards zero */
        if (field(low, 20u, 3u) != 2ul || field(low, 23u, 3u) != 2ul ||
            field(low, 7u, 1u) != 1ul || field(low, 9u, 1u) != 0ul ||
            field(high, 17u, 9u) != 3ul) {
            return stop(sim, "a conversion the model does not have");
        }
        write_reg(sim, low, (v9x_u32)(v9x_s32)with_signs(
            b_bits, field(low, 8u, 1u), field(low, 6u, 1u)));
        return 1;
    default:
        return stop(sim, "a move the model does not have");
    }
}

static int step_texture(struct ga102_sim *sim, v9x_u32 low, v9x_u32 high,
                        ga102_sim_texel_fn texel)
{
    v9x_u32 kind = field(high, 25u, 7u);
    v9x_u32 shape = field(high, 20u, 2u);
    v9x_u32 to = field(low, 14u, 6u);
    v9x_u32 xyz = field(low, 20u, 6u);
    v9x_u32 extra = field(low, 26u, 6u);
    v9x_u32 lod;
    float coords[8];
    float rgba[4];
    v9x_u32 channel;

    switch (kind) {
    case 0x40ul: lod = 0ul; break;
    case 0x41ul: lod = 1ul; break;
    case 0x42ul: lod = 2ul; break;
    case 0x43ul: lod = 3ul; break;
    default: return stop(sim, "a fetch the model does not have");
    }
    if (texel == 0 || shape == 0ul || field(high, 18u, 2u) != 0ul ||
        field(high, 22u, 3u) != 0ul || field(high, 13u, 1u) != 0ul ||
        field(high, 0u, 8u) != field(high, 8u, 5u) ||
        field(low, 7u, 2u) != 2ul || field(low, 3u, 4u) != 0ul) {
        return stop(sim, "a fetch the model does not have");
    }
    if ((lod >= 2ul) != (extra != ZERO)) {
        return stop(sim, "a level without its register, or the reverse");
    }
    memset(coords, 0, sizeof coords);
    for (channel = 0ul; channel < (shape == 1ul ? 2ul : 3ul); ++channel) {
        coords[channel] = as_float(reg_bits(sim, xyz + channel));
    }
    coords[3] = as_float(reg_bits(sim, extra));
    texel(field(high, 0u, 8u), shape, lod, coords, rgba);
    for (channel = 0ul; channel < 4ul; ++channel) {
        if (field(high, 14u + (unsigned int)channel, 1u) != 0ul) {
            sim->reg[to] = as_bits(rgba[channel]);
            ++to;
        }
    }
    return 1;
}

/* Low bits 2:0 are 6: attributes and textures. */
static int step_memory(struct ga102_sim *sim, v9x_u32 low, v9x_u32 high,
                       ga102_sim_texel_fn texel)
{
    v9x_u32 count = field(low, 5u, 2u) + 1ul;
    v9x_u32 at = field(high, 0u, 16u);
    v9x_u32 gives = field(high, 26u, 6u) == 0x02ul;
    v9x_u32 reg = gives ? field(low, 26u, 6u) : field(low, 14u, 6u);
    v9x_u32 n;

    if (field(high, 26u, 6u) == 0x05ul) { /* ld from c0 by a register */
        if (field(high, 10u, 16u) != 0ul || field(low, 3u, 7u) != 0x10ul) {
            return stop(sim, "a load the model does not have");
        }
        at = (field(low, 26u, 6u) | (field(high, 0u, 10u) << 6)) +
             reg_bits(sim, field(low, 20u, 6u));
        at &= 0xfffffffful;
        write_reg(sim, low, (at & 3ul) == 0ul && at / 4ul < sim->c_words ?
                                sim->c[at / 4ul] : 0ul);
        return 1;
    }
    if (field(high, 31u, 1u) != 0ul) {
        return step_texture(sim, low, high, texel);
    }
    if ((high & 0xfe000000ul) != (gives ? 0x0a000000ul : 0x06000000ul) ||
        field(low, 20u, 6u) != ZERO || field(low, 7u, 3u) != 0ul ||
        (at & 3ul) != 0ul || at / 4ul + count > 256ul || reg == ZERO ||
        (gives ? field(high, 17u, 6u) : field(low, 26u, 6u)) != ZERO) {
        return stop(sim, "an attribute access the model does not have");
    }
    for (n = 0ul; n < count; ++n) {
        if (gives) {
            sim->out[at / 4ul + n] = sim->reg[reg + n];
            sim->out_written[at / 4ul + n] = 1ul;
        } else {
            sim->reg[reg + n] = sim->in[at / 4ul + n];
            sim->in_read[at / 4ul + n] = 1ul;
        }
    }
    return 1;
}

int gf108_sim_run(struct ga102_sim *sim, const v9x_u32 *words, v9x_u32 count,
                  ga102_sim_texel_fn texel)
{
    v9x_u32 at;
    v9x_u32 low;
    v9x_u32 high;
    int right;

    sim->error = 0;
    for (at = 0ul; at + 2ul <= count; at += 2ul) {
        low = words[at];
        high = words[at + 1ul];
        sim->error_at = at / 2ul;
        if (!predicate(sim, field(low, 10u, 3u), field(low, 13u, 1u))) {
            continue;
        }
        switch (field(low, 0u, 3u)) {
        case 0ul:
            right = step_float(sim, low, high);
            break;
        case 2ul:
            right = step_long(sim, low, high);
            break;
        case 4ul:
            right = step_move(sim, low, high);
            break;
        case 6ul:
            right = step_memory(sim, low, high, texel);
            break;
        case 7ul:
            if ((low & 0xffffc3fful) != 0x1e7ul) {
                return stop(sim, "a branch the model does not have");
            }
            if (high == 0x80000000ul) {
                return 1;
            }
            right = high == 0x98000000ul ||
                    stop(sim, "a branch the model does not have");
            sim->killed = 1;
            break;
        default:
            return stop(sim, "an instruction the model does not have");
        }
        if (!right) {
            return 0;
        }
    }
    return stop(sim, "no exit");
}

/* No branches here, so each pixel runs by itself. */
int gf108_sim_run_quad(struct ga102_sim quad[4], const v9x_u32 *words,
                       v9x_u32 count, ga102_sim_texel_fn texel)
{
    v9x_u32 lane;

    for (lane = 0ul; lane < 4ul; ++lane) {
        if (!gf108_sim_run(&quad[lane], words, count, texel)) {
            quad[0].error = quad[lane].error;
            quad[0].error_at = quad[lane].error_at;
            return 0;
        }
    }
    return 1;
}

v9x_u32 gf108_sh_hazard(const v9x_u32 *words, v9x_u32 count)
{
    if (count < 2ul || (count & 1ul) != 0ul) {
        return 1ul;
    }
    return words[count - 2ul] == 0x00001de7ul &&
           words[count - 1ul] == 0x80000000ul ? 0ul : count / 2ul;
}
