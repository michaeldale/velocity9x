#include <math.h>
#include <string.h>

#include "ga102_sh_sim.h"

/*
 * The model, written from the instruction words alone and sharing nothing
 * with the encoder. An instruction issues once the delay of the one before
 * has passed and the barriers it names are down. A fixed-latency result is
 * ready FIXED cycles on. A variable-latency instruction is taken to be
 * slow: it reads its sources READ_SLOW cycles after issue and writes its
 * results WRITE_SLOW after, and only its barriers tell. Figures from NAK's
 * sm80_instr_latencies.rs and calc_instr_deps.rs.
 */
#define FIXED 5ul
#define FIXED_GUARD 13ul
#define READ_SLOW 40ul
#define WRITE_SLOW 100ul
#define BARRIER_RISE 2ul
#define VARIABLE_GAP 2ul

#define REGS 255ul
#define PREDS 7ul
#define BARS 6ul

struct span {
    v9x_u32 first;
    v9x_u32 count;
};

struct insn {
    struct span reads[3];
    struct span writes[2];
    v9x_u32 pred_read;
    v9x_u32 pred_write;
    int variable;
    int last;
    int flow;
};

struct model {
    v9x_u32 now;
    v9x_u32 write_done[REGS];
    /* Slow reads finish here; quick ones happened here. */
    v9x_u32 read_done[REGS];
    v9x_u32 read_at[REGS];
    int read_quick[REGS];
    v9x_u32 pred_operand[PREDS];
    v9x_u32 pred_guard[PREDS];
    v9x_u32 bar_set[BARS];
    v9x_u32 bar_done[BARS];
};

static v9x_u32 field(const v9x_u32 *w, unsigned int bit, unsigned int width)
{
    return (w[bit / 32u] >> (bit % 32u)) & ((1ul << width) - 1ul);
}

static void span_set(struct span *span, v9x_u32 reg, v9x_u32 count)
{
    span->first = reg;
    span->count = reg == 255ul ? 0ul : count;
}

static int decode(const v9x_u32 *w, struct insn *insn)
{
    v9x_u32 op = field(w, 0u, 9u);
    v9x_u32 form = field(w, 9u, 3u);
    v9x_u32 parts = 0ul;
    v9x_u32 mask;

    memset(insn, 0, sizeof *insn);
    insn->pred_read = PREDS;
    insn->pred_write = PREDS;
    switch (op) {
    case 0x002ul: /* mov */
    case 0x105ul: /* f2i */
    case 0x107ul: /* frnd */
    case 0x108ul: /* mufu */
        insn->variable = op != 0x002ul;
        span_set(&insn->writes[0], field(w, 16u, 8u), 1ul);
        if (form == 1ul) {
            span_set(&insn->reads[0], field(w, 32u, 8u), 1ul);
        }
        return 1;
    case 0x006ul: /* vote */
        insn->pred_write = field(w, 81u, 3u);
        insn->pred_read = field(w, 87u, 3u);
        span_set(&insn->writes[0], field(w, 16u, 8u), 1ul);
        return 1;
    case 0x022ul: /* fswzadd */
        span_set(&insn->reads[0], field(w, 24u, 8u), 1ul);
        span_set(&insn->reads[1], field(w, 64u, 8u), 1ul);
        span_set(&insn->writes[0], field(w, 16u, 8u), 1ul);
        return 1;
    case 0x189ul: /* shfl */
        insn->variable = 1;
        span_set(&insn->reads[0], field(w, 24u, 8u), 1ul);
        span_set(&insn->writes[0], field(w, 16u, 8u), 1ul);
        return 1;
    case 0x118ul: /* nop */
    case 0x147ul: /* bra */
        insn->flow = 1;
        return 1;
    case 0x007ul: /* sel */
    case 0x009ul: /* fmnmx */
    case 0x00bul: /* fsetp */
    case 0x020ul: /* fmul */
    case 0x021ul: /* fadd */
    case 0x023ul: /* ffma */
        span_set(&insn->reads[0], field(w, 24u, 8u), 1ul);
        if (form == 1ul) {
            span_set(&insn->reads[1], field(w, 32u, 8u), 1ul);
        }
        if (op == 0x020ul || op == 0x023ul ||
            (op == 0x021ul && form != 1ul)) {
            span_set(&insn->reads[2], field(w, 64u, 8u), 1ul);
        }
        if (op == 0x00bul) {
            insn->pred_write = field(w, 81u, 3u);
        } else {
            span_set(&insn->writes[0], field(w, 16u, 8u), 1ul);
        }
        if (op == 0x007ul || op == 0x009ul) {
            insn->pred_read = field(w, 87u, 3u);
        }
        return 1;
    case 0x121ul: /* ald */
        insn->variable = 1;
        span_set(&insn->writes[0], field(w, 16u, 8u),
                 field(w, 74u, 2u) + 1ul);
        return 1;
    case 0x182ul: /* ldc, eight bytes */
        insn->variable = 1;
        span_set(&insn->writes[0], field(w, 16u, 8u), 2ul);
        span_set(&insn->reads[0], field(w, 24u, 8u), 1ul);
        return 1;
    case 0x122ul: /* ast */
        insn->variable = 1;
        span_set(&insn->reads[0], field(w, 32u, 8u),
                 field(w, 74u, 2u) + 1ul);
        return 1;
    case 0x126ul: /* ipa */
        insn->variable = 1;
        span_set(&insn->writes[0], field(w, 16u, 8u), 1ul);
        return 1;
    case 0x160ul: /* tex */
    case 0x16cul: /* txd */
        insn->variable = 1;
        for (mask = field(w, 72u, 4u); mask != 0ul; mask >>= 1) {
            parts += mask & 1ul;
        }
        span_set(&insn->writes[0], field(w, 16u, 8u),
                 parts > 1ul ? 2ul : 1ul);
        span_set(&insn->writes[1], field(w, 64u, 8u),
                 parts > 3ul ? 2ul : 1ul);
        span_set(&insn->reads[0], field(w, 24u, 8u),
                 field(w, 61u, 2u) == 1ul ? 2ul : 3ul);
        span_set(&insn->reads[1], field(w, 32u, 8u),
                 op == 0x16cul ? 4ul : 1ul);
        return 1;
    case 0x15bul: /* kill */
        insn->variable = 1;
        return 1;
    case 0x14dul: /* exit */
        insn->last = 1;
        return 1;
    default:
        return 0;
    }
}

/* Whether the instruction, issuing now, finds everything ready. */
static int ready(const struct model *m, const struct insn *insn,
                 v9x_u32 guard)
{
    v9x_u32 s;
    v9x_u32 r;

    for (s = 0ul; s < 3ul; ++s) {
        for (r = 0ul; r < insn->reads[s].count; ++r) {
            if (m->write_done[insn->reads[s].first + r] > m->now) {
                return 0;
            }
        }
    }
    for (s = 0ul; s < 2ul; ++s) {
        for (r = insn->writes[s].first;
             r < insn->writes[s].first + insn->writes[s].count; ++r) {
            if (m->write_done[r] > m->now || m->read_done[r] > m->now) {
                return 0;
            }
            if (insn->variable && m->read_quick[r] &&
                m->now < m->read_at[r] + VARIABLE_GAP) {
                return 0;
            }
        }
    }
    if (guard != PREDS && m->pred_guard[guard] > m->now) {
        return 0;
    }
    if (insn->pred_read != PREDS &&
        m->pred_operand[insn->pred_read] > m->now) {
        return 0;
    }
    if (insn->last || insn->flow) {
        for (r = 0ul; r < REGS; ++r) {
            if (m->write_done[r] > m->now || m->read_done[r] > m->now) {
                return 0;
            }
        }
    }
    for (r = 0ul; insn->flow && r < PREDS; ++r) {
        if (m->pred_guard[r] > m->now) {
            return 0;
        }
    }
    return 1;
}

/* Raise a barrier that falls at done; one still up is somebody else's. */
static int raise_bar(struct model *m, v9x_u32 bar, v9x_u32 done)
{
    if (bar >= BARS) {
        return bar == 7ul;
    }
    if (m->bar_done[bar] > m->now) {
        return 0;
    }
    m->bar_set[bar] = m->now;
    m->bar_done[bar] = done;
    return 1;
}

static void commit(struct model *m, const struct insn *insn)
{
    v9x_u32 s;
    v9x_u32 r;

    for (s = 0ul; s < 3ul; ++s) {
        for (r = insn->reads[s].first;
             r < insn->reads[s].first + insn->reads[s].count; ++r) {
            if (insn->variable) {
                m->read_done[r] = m->now + READ_SLOW;
            } else {
                m->read_at[r] = m->now;
                m->read_quick[r] = 1;
            }
        }
    }
    for (s = 0ul; s < 2ul; ++s) {
        for (r = insn->writes[s].first;
             r < insn->writes[s].first + insn->writes[s].count; ++r) {
            m->write_done[r] = m->now +
                               (insn->variable ? WRITE_SLOW : FIXED);
        }
    }
    if (insn->pred_write != PREDS) {
        m->pred_operand[insn->pred_write] = m->now + FIXED;
        m->pred_guard[insn->pred_write] = m->now + FIXED_GUARD;
    }
}

/* The instruction a branch at index goes to. */
static v9x_u32 goes_to(const v9x_u32 *w, v9x_u32 index)
{
    v9x_u32 distance = (w[1] >> 2) | (field(w, 64u, 2u) << 30);

    if (field(w, 66u, 16u) != ((distance >> 31) != 0ul ? 0xfffful : 0ul) ||
        (distance & 3ul) != 0ul) {
        return 0xfffffffful;
    }
    return (index + 1ul + (distance >> 2)) & 0x3ffffffful;
}

/* A quick read must be VARIABLE_GAP ago by the time a branch is taken: its
 * own delay covers that. */
#define BRANCH_HOLD 5ul

v9x_u32 ga102_sh_hazard(const v9x_u32 *words, v9x_u32 count)
{
    static struct model m;
    struct insn insn;
    const v9x_u32 *w;
    v9x_u32 index;
    v9x_u32 bar;
    v9x_u32 waits;

    memset(&m, 0, sizeof m);
    /* So that nothing is ready only because the clock starts at 0. */
    m.now = 1ul;
    for (index = 0ul; index < count / 4ul; ++index) {
        w = words + index * 4ul;
        if (!decode(w, &insn)) {
            return index + 1ul;
        }
        waits = field(w, 116u, 6u);
        for (bar = 0ul; bar < BARS; ++bar) {
            if ((waits & (1ul << bar)) == 0ul || m.bar_done[bar] == 0ul) {
                continue;
            }
            if (m.now < m.bar_set[bar] + BARRIER_RISE) {
                return index + 1ul;
            }
        }
        for (bar = 0ul; bar < BARS; ++bar) {
            if ((waits & (1ul << bar)) != 0ul && m.bar_done[bar] > m.now) {
                m.now = m.bar_done[bar];
            }
        }
        if (!ready(&m, &insn, field(w, 12u, 3u)) ||
            !raise_bar(&m, field(w, 110u, 3u), m.now + WRITE_SLOW) ||
            !raise_bar(&m, field(w, 113u, 3u), m.now + READ_SLOW)) {
            return index + 1ul;
        }
        commit(&m, &insn);
        if (insn.last) {
            return index + 1ul == count / 4ul ? 0ul : index + 1ul;
        }
        if (field(w, 105u, 4u) == 0ul) {
            return index + 1ul;
        }
        if (field(w, 0u, 9u) == 0x147ul) {
            v9x_u32 to = goes_to(w, index);

            if (field(w, 105u, 4u) < BRANCH_HOLD || to >= count / 4ul ||
                field(words + to * 4ul, 0u, 9u) != 0x118ul) {
                return index + 1ul;
            }
        }
        m.now += field(w, 105u, 4u);
    }
    return count / 4ul + 1ul;
}

/* ---- What a program computes. ---- */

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

float ga102_sim_reg(const struct ga102_sim *sim, v9x_u32 reg)
{
    return as_float(sim->reg[reg]);
}

static int stop(struct ga102_sim *sim, const char *error)
{
    sim->error = error;
    return 0;
}

/* A register's bits with an instruction's sign fields applied: absolute
 * first, then negated. */
static v9x_u32 signed_reg(const struct ga102_sim *sim, const v9x_u32 *w,
                          unsigned int at, unsigned int negate,
                          unsigned int absolute)
{
    v9x_u32 reg = field(w, at, 8u);
    v9x_u32 bits = reg == 255ul ? 0ul : sim->reg[reg];

    if (field(w, absolute, 1u) != 0ul) {
        bits &= 0x7ffffffful;
    }
    if (field(w, negate, 1u) != 0ul) {
        bits ^= 0x80000000ul;
    }
    return bits;
}

/* The field at 32 by the form: a register, 32 bits or a constant. */
static int middle_bits(struct ga102_sim *sim, const v9x_u32 *w, v9x_u32 *out)
{
    v9x_u32 form = field(w, 9u, 3u);
    v9x_u32 offset;

    if (form == 1ul) {
        *out = signed_reg(sim, w, 32u, 63u, 62u);
        return 1;
    }
    if (form == 2ul || form == 4ul) {
        *out = w[1];
        return 1;
    }
    offset = field(w, 38u, 16u);
    if (field(w, 54u, 5u) != 0ul || offset / 4ul >= GA102_SIM_CONSTANTS) {
        return stop(sim, "a constant outside buffer 0");
    }
    *out = sim->c[offset / 4ul];
    if (field(w, 62u, 1u) != 0ul) {
        *out &= 0x7ffffffful;
    }
    if (field(w, 63u, 1u) != 0ul) {
        *out ^= 0x80000000ul;
    }
    return 1;
}

static int not_a_number(float value)
{
    return value != value;
}

/* The comparisons: bits 0 less, 1 equal, 2 greater, 3 unordered. */
static int compare(v9x_u32 cc, float a, float b)
{
    if (not_a_number(a) || not_a_number(b)) {
        return (cc & 8ul) != 0ul;
    }
    return a < b ? (cc & 1ul) != 0ul :
           a == b ? (cc & 2ul) != 0ul : (cc & 4ul) != 0ul;
}

static void write_reg(struct ga102_sim *sim, const v9x_u32 *w, v9x_u32 bits)
{
    v9x_u32 reg = field(w, 16u, 8u);

    if (reg != 255ul) {
        sim->reg[reg] = bits;
    }
}

/* A float result, clamped to [0, 1] where bit 77 asks; not a number then
 * becomes 0. */
static void write_float(struct ga102_sim *sim, const v9x_u32 *w, float value)
{
    if (field(w, 77u, 1u) != 0ul) {
        value = value > 0.0f ? value : 0.0f;
        value = value > 1.0f ? 1.0f : value;
    }
    write_reg(sim, w, as_bits(value));
}

/* A turn in radians. */
#define TURN 6.283185307179586

static int mufu(struct ga102_sim *sim, const v9x_u32 *w, float x)
{
    double y;

    switch (field(w, 74u, 4u)) {
    case 0ul: y = cos((double)x * TURN); break;
    case 1ul: y = sin((double)x * TURN); break;
    case 2ul: y = pow(2.0, (double)x); break;
    case 3ul: y = log((double)x) / log(2.0); break;
    case 4ul: y = 1.0 / (double)x; break;
    case 5ul: y = 1.0 / sqrt((double)x); break;
    case 8ul: y = sqrt((double)x); break;
    default: return stop(sim, "a function the model does not have");
    }
    write_reg(sim, w, as_bits((float)y));
    return 1;
}

static int fetch(struct ga102_sim *sim, const v9x_u32 *w,
                 ga102_sim_texel_fn texel)
{
    v9x_u32 shape = field(w, 61u, 2u);
    v9x_u32 xyz = field(w, 24u, 8u);
    v9x_u32 extra = field(w, 32u, 8u);
    v9x_u32 lod = field(w, 87u, 3u);
    v9x_u32 handle = field(w, 40u, 8u) | (field(w, 48u, 6u) << 8);
    int gradients = field(w, 0u, 9u) == 0x16cul;
    float coords[8];
    float rgba[4];
    v9x_u32 reg;
    v9x_u32 channel;
    v9x_u32 done = 0ul;

    if (texel == 0 || lod == 1ul || lod > 3ul || field(w, 54u, 5u) != 0ul) {
        return stop(sim, "a fetch the model does not have");
    }
    if ((shape == 1ul ? xyz & 1ul : xyz & 3ul) != 0ul) {
        return stop(sim, "coordinates out of line");
    }
    if (gradients ? lod != 0ul || shape != 1ul || (extra & 3ul) != 0ul :
                    (lod != 0ul) != (extra != 255ul)) {
        return stop(sim, "a level without its register, or the reverse");
    }
    for (channel = 0ul; gradients && channel < 4ul; ++channel) {
        coords[4ul + channel] = as_float(sim->reg[extra + channel]);
    }
    coords[0] = as_float(sim->reg[xyz]);
    coords[1] = as_float(sim->reg[xyz + 1ul]);
    coords[2] = shape == 1ul ? 0.0f : as_float(sim->reg[xyz + 2ul]);
    coords[3] = extra != 255ul ? as_float(sim->reg[extra]) : 0.0f;
    if (gradients) {
        coords[3] = 0.0f;
        lod = GA102_SIM_LOD_GRADIENTS;
    }
    texel(handle, shape, lod, coords, rgba);
    for (channel = 0ul; channel < 4ul; ++channel) {
        if ((field(w, 72u, 4u) & (1ul << channel)) == 0ul) {
            continue;
        }
        reg = (done < 2ul ? field(w, 16u, 8u) : field(w, 64u, 8u)) +
              (done & 1ul);
        sim->reg[reg] = as_bits(rgba[channel]);
        ++done;
    }
    return 1;
}

/* ald and ast: attributes to registers and back. */
static int attribute(struct ga102_sim *sim, const v9x_u32 *w)
{
    v9x_u32 at = field(w, 40u, 10u);
    v9x_u32 count = field(w, 74u, 2u) + 1ul;
    v9x_u32 gives = field(w, 0u, 9u) == 0x122ul;
    v9x_u32 reg = gives ? field(w, 32u, 8u) : field(w, 16u, 8u);
    v9x_u32 n;

    if ((at & 3ul) != 0ul || at / 4ul + count > 256ul ||
        (count > 2ul ? reg & 3ul : count == 2ul ? reg & 1ul : 0ul) != 0ul ||
        reg == 255ul) {
        return stop(sim, "an attribute out of line");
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

/* ldc of eight bytes, as the card stops at sixteen: the register and the
 * offset added, and zero past either end of the buffer. */
static int constants(struct ga102_sim *sim, const v9x_u32 *w)
{
    v9x_u32 reg = field(w, 24u, 8u);
    v9x_u32 to = field(w, 16u, 8u);
    v9x_u32 at = field(w, 38u, 16u) + (reg == 255ul ? 0ul : sim->reg[reg]);
    v9x_u32 n;

    if (field(w, 9u, 3u) != 5ul || field(w, 73u, 3u) != 5ul ||
        field(w, 78u, 2u) != 0ul || field(w, 54u, 5u) != 0ul ||
        (to & 1ul) != 0ul || (at & 7ul) != 0ul) {
        return stop(sim, "a load the model does not have");
    }
    for (n = 0ul; n < 2ul; ++n) {
        sim->reg[to + n] = at / 4ul + n < sim->c_words ?
                           sim->c[at / 4ul + n] : 0ul;
    }
    return 1;
}

/* One instruction whose guard holds. */
static int step(struct ga102_sim *sim, const v9x_u32 *w,
                ga102_sim_texel_fn texel)
{
    v9x_u32 op = field(w, 0u, 9u);
    v9x_u32 form = field(w, 9u, 3u);
    v9x_u32 b_bits = 0ul;
    v9x_u32 a_bits = signed_reg(sim, w, 24u, 72u, 73u);
    v9x_u32 c_bits = signed_reg(sim, w, 64u, 75u, 74u);
    v9x_u32 at;
    float a = as_float(a_bits);
    float b;
    float c = as_float(c_bits);
    int smaller;

    switch (op) {
    case 0x126ul: /* ipa */
        at = field(w, 64u, 8u);
        sim->in_read[at] = 1ul + field(w, 78u, 2u);
        write_reg(sim, w, sim->in[at]);
        return 1;
    case 0x160ul: /* tex */
    case 0x16cul: /* txd */
        return fetch(sim, w, texel);
    case 0x15bul: /* kill */
        sim->killed = 1;
        return 1;
    case 0x121ul: /* ald */
    case 0x122ul: /* ast */
        return attribute(sim, w);
    case 0x182ul: /* ldc */
        return constants(sim, w);
    default:
        break;
    }
    if (!middle_bits(sim, w, &b_bits)) {
        return 0;
    }
    b = as_float(b_bits);
    switch (op) {
    case 0x002ul: /* mov */
        write_reg(sim, w, b_bits);
        return 1;
    case 0x007ul: /* sel */
        at = field(w, 87u, 3u);
        smaller = at == 7ul ? 1 : sim->pred[at];
        smaller ^= (int)field(w, 90u, 1u);
        write_reg(sim, w, smaller ? a_bits : b_bits);
        return 1;
    case 0x009ul: /* fmnmx: the number, where one side is none */
        smaller = field(w, 90u, 1u) == 0ul;
        if (not_a_number(a)) {
            write_reg(sim, w, b_bits);
        } else if (not_a_number(b) || (smaller ? a <= b : a >= b)) {
            write_reg(sim, w, a_bits);
        } else {
            write_reg(sim, w, b_bits);
        }
        return 1;
    case 0x00bul: /* fsetp */
        sim->pred[field(w, 81u, 3u)] = compare(field(w, 76u, 4u), a, b);
        return 1;
    case 0x020ul: /* fmul: with bit 76 a zero wins */
        write_float(sim, w, field(w, 76u, 1u) != 0ul &&
                                    (a == 0.0f || b == 0.0f) ? 0.0f : a * b);
        return 1;
    case 0x021ul: /* fadd */
        write_float(sim, w, a + b);
        return 1;
    case 0x023ul: /* ffma */
        write_float(sim, w, form == 2ul || form == 3ul ? a * c + b :
                                                         a * b + c);
        return 1;
    case 0x105ul: /* f2i: f32 to s32, towards zero */
        if (field(w, 75u, 2u) != 2ul || field(w, 84u, 2u) != 2ul ||
            field(w, 78u, 2u) != 3ul || field(w, 72u, 1u) != 1ul) {
            return stop(sim, "a conversion the model does not have");
        }
        write_reg(sim, w, (v9x_u32)(v9x_s32)b);
        return 1;
    case 0x107ul: /* frnd: f32 to f32, downwards */
        if (field(w, 75u, 2u) != 2ul || field(w, 84u, 2u) != 2ul ||
            field(w, 78u, 2u) != 1ul) {
            return stop(sim, "a rounding the model does not have");
        }
        write_reg(sim, w, as_bits((float)floor((double)b)));
        return 1;
    case 0x108ul:
        return mufu(sim, w, b);
    default:
        return stop(sim, "an instruction the model does not have");
    }
}

/* A predicate of three bits, inverted by the one at not. */
static int predicate_of(const struct ga102_sim *sim, const v9x_u32 *w,
                        unsigned int at, unsigned int inverted)
{
    v9x_u32 pred = field(w, at, 3u);

    return (pred == 7ul ? 1 : sim->pred[pred]) ^ (int)field(w, inverted, 1u);
}

/* What takes the quad's four pixels at once: shfl from each one's
 * neighbour, fswzadd by each one's place, and a vote. */
static int step_quad(struct ga102_sim *sims, v9x_u32 lanes, const v9x_u32 *w,
                     const int *holds)
{
    v9x_u32 op = field(w, 0u, 9u);
    v9x_u32 other[4];
    v9x_u32 lane;
    v9x_u32 how;
    float a;
    float b;
    int any = 0;

    if (lanes != 4ul) {
        return stop(sims, "an instruction for a quad, and one pixel");
    }
    if (op == 0x006ul) {
        if (field(w, 72u, 2u) != 1ul || field(w, 16u, 8u) != 255ul) {
            return stop(sims, "a vote the model does not have");
        }
        for (lane = 0ul; lane < 4ul; ++lane) {
            any = any || (holds[lane] && predicate_of(&sims[lane], w, 87u,
                                                      90u));
        }
        for (lane = 0ul; lane < 4ul; ++lane) {
            if (holds[lane]) {
                sims[lane].pred[field(w, 81u, 3u)] = any;
            }
        }
        return 1;
    }
    if (op == 0x189ul) {
        how = field(w, 53u, 5u);
        if (field(w, 40u, 13u) != 0x1c03ul || field(w, 58u, 2u) != 3ul ||
            how == 0ul || how > 3ul || field(w, 9u, 3u) != 7ul) {
            return stop(sims, "a shuffle the model does not have");
        }
        for (lane = 0ul; lane < 4ul; ++lane) {
            if (!holds[lane]) {
                return stop(sims, "a shuffle that leaves a pixel out");
            }
            other[lane] = signed_reg(&sims[lane ^ how], w, 24u, 127u, 127u);
        }
        for (lane = 0ul; lane < 4ul; ++lane) {
            write_reg(&sims[lane], w, other[lane]);
        }
        return 1;
    }
    for (lane = 0ul; lane < 4ul; ++lane) {
        a = as_float(signed_reg(&sims[lane], w, 24u, 127u, 127u));
        b = as_float(signed_reg(&sims[lane], w, 64u, 127u, 127u));
        how = field(w, 32u + 2u * (3u - (unsigned int)lane), 2u);
        if (how != 1ul && how != 2ul) {
            return stop(sims, "a quad sum the model does not have");
        }
        if (holds[lane]) {
            write_reg(&sims[lane], w, as_bits(how == 1ul ? a - b : b - a));
        }
    }
    return 1;
}

/* Instructions run before a program is taken to be stuck in a loop. */
#define BUDGET 20000000ul

static int run(struct ga102_sim *sims, v9x_u32 lanes, const v9x_u32 *words,
               v9x_u32 count, ga102_sim_texel_fn texel)
{
    v9x_u32 left = BUDGET;
    v9x_u32 at = 0ul;
    const v9x_u32 *w;
    v9x_u32 lane;
    v9x_u32 op;
    int holds[4];
    int all;
    int none;

    sims->error = 0;
    while (at < count / 4ul && left-- != 0ul) {
        sims->error_at = at;
        w = words + at * 4ul;
        op = field(w, 0u, 9u);
        all = 1;
        none = 1;
        for (lane = 0ul; lane < lanes; ++lane) {
            holds[lane] = predicate_of(&sims[lane], w, 12u, 15u);
            all = all && holds[lane];
            none = none && !holds[lane];
        }
        ++at;
        if (op == 0x118ul) {
            continue;
        }
        if (op == 0x147ul || op == 0x14dul) {
            if (!all && !none) {
                return stop(sims, "the pixels part");
            }
            if (all && op == 0x14dul) {
                return 1;
            }
            if (all) {
                at = goes_to(w, at - 1ul);
            }
            continue;
        }
        if (op == 0x006ul || op == 0x189ul || op == 0x022ul) {
            if (!step_quad(sims, lanes, w, holds)) {
                return 0;
            }
            continue;
        }
        for (lane = 0ul; lane < lanes; ++lane) {
            if (holds[lane] && !step(&sims[lane], w, texel)) {
                sims->error = sims[lane].error;
                return 0;
            }
        }
    }
    return stop(sims, "no exit");
}

int ga102_sim_run(struct ga102_sim *sim, const v9x_u32 *words, v9x_u32 count,
                  ga102_sim_texel_fn texel)
{
    return run(sim, 1ul, words, count, texel);
}

int ga102_sim_run_quad(struct ga102_sim quad[4], const v9x_u32 *words,
                       v9x_u32 count, ga102_sim_texel_fn texel)
{
    return run(quad, 4ul, words, count, texel);
}
