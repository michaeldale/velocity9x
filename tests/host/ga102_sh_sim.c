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
    case 0x108ul: /* mufu */
        insn->variable = op == 0x108ul;
        span_set(&insn->writes[0], field(w, 16u, 8u), 1ul);
        if (form == 1ul) {
            span_set(&insn->reads[0], field(w, 32u, 8u), 1ul);
        }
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
        insn->variable = 1;
        for (mask = field(w, 72u, 4u); mask != 0ul; mask >>= 1) {
            parts += mask & 1ul;
        }
        span_set(&insn->writes[0], field(w, 16u, 8u),
                 parts > 1ul ? 2ul : 1ul);
        span_set(&insn->writes[1], field(w, 64u, 8u),
                 parts > 3ul ? 2ul : 1ul);
        span_set(&insn->reads[0], field(w, 24u, 8u), 2ul);
        span_set(&insn->reads[1], field(w, 32u, 8u), 1ul);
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
    if (insn->last) {
        for (r = 0ul; r < REGS; ++r) {
            if (m->write_done[r] > m->now || m->read_done[r] > m->now) {
                return 0;
            }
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
        m.now += field(w, 105u, 4u);
    }
    return count / 4ul + 1ul;
}
