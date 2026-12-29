/*
 * The Evergreen shader core model. See ts_sim.h for the contract and its
 * sources. Field positions are written out here and not shared with
 * eg_shader.c, so a wrong shift there does not cancel out.
 */
#include <math.h>
#include <string.h>

#include "ts_sim.h"

#define FIELD(word, shift, bits) \
    (((word) >> (shift)) & ((1ul << (bits)) - 1ul))

/* What a register channel holds. */
#define TS_UNWRITTEN 0u
#define TS_VALUE     1u
#define TS_BARY_I    2u
#define TS_BARY_J    3u

/* Control flow (CF_WORD1 CF_INST; an ALU clause has bit 29 set and its
 * own four-bit opcode). */
#define TS_CF_TC            0x01ul
#define TS_CF_VC            0x02ul
#define TS_CF_EXPORT        0x53ul
#define TS_CF_EXPORT_DONE   0x54ul
#define TS_CF_ALU           0x08ul
#define TS_CF_FETCHES_MAX   16ul    /* r600_asm.c, R700 on */
#define TS_CF_ALU_SLOTS_MAX 128ul

/* ALU sources. */
#define TS_SRC_KCACHE0      128ul
#define TS_SRC_KCACHE1      160ul
#define TS_SRC_KCACHE_END   192ul
#define TS_SRC_0            248ul
#define TS_SRC_1            249ul
#define TS_SRC_1_INT        250ul
#define TS_SRC_M1_INT       251ul
#define TS_SRC_HALF         252ul
#define TS_SRC_LITERAL      253ul
#define TS_SRC_PARAM        448ul

/* Opcodes, three-source ones marked. */
#define TS_OP3              0x100ul
#define TS_ADD              0x00ul
#define TS_MUL              0x01ul
#define TS_MUL_IEEE         0x02ul
#define TS_MAX              0x03ul
#define TS_MIN              0x04ul
#define TS_SETGT            0x09ul
#define TS_SETGE            0x0aul
#define TS_FRACT            0x10ul
#define TS_MOV              0x19ul
#define TS_SETE             0x08ul
#define TS_SETNE            0x0bul
#define TS_FLOOR            0x14ul
#define TS_PRED_SETE        0x20ul
#define TS_PRED_SETGT       0x21ul
#define TS_PRED_SETGE       0x22ul
#define TS_PRED_SETNE       0x23ul
#define TS_CF_LOOP_END      0x05ul
#define TS_CF_LOOP_START_DX10 0x06ul
#define TS_CF_LOOP_BREAK    0x09ul
#define TS_CF_JUMP          0x0aul
#define TS_CF_PUSH          0x0bul
#define TS_CF_ELSE          0x0dul
#define TS_CF_POP           0x0eul
#define TS_TEX_GET_H        0x07ul
#define TS_TEX_GET_V        0x08ul
#define TS_TEX_SET_H        0x0bul
#define TS_TEX_SET_V        0x0cul
#define TS_TEX_SAMPLE       0x10ul
#define TS_TEX_SAMPLE_L     0x11ul
#define TS_TEX_SAMPLE_LB    0x12ul
#define TS_TEX_SAMPLE_G     0x14ul
#define TS_KILLE            0x2cul
#define TS_KILLGT           0x2dul
#define TS_KILLGE           0x2eul
#define TS_KILLNE           0x2ful
#define TS_EXP_IEEE         0x81ul
#define TS_LOG_CLAMPED      0x82ul
#define TS_RECIP_IEEE       0x86ul
#define TS_RSQ_CLAMPED      0x87ul
#define TS_RSQ_IEEE         0x89ul
#define TS_LSHR_INT         0x16ul
#define TS_AND_INT          0x30ul
#define TS_FLT_TO_INT       0x50ul
#define TS_INT_TO_FLT       0x9bul
#define TS_SIN              0x8dul
#define TS_COS              0x8eul
#define TS_DOT4             0xbeul
#define TS_CUBE             0xc0ul
#define TS_INTERP_XY        0xd6ul
#define TS_INTERP_ZW        0xd7ul
#define TS_MULADD           (TS_OP3 | 0x14ul)
#define TS_CNDE             (TS_OP3 | 0x19ul)
#define TS_CNDGT            (TS_OP3 | 0x1aul)
#define TS_CNDGE            (TS_OP3 | 0x1bul)

/* FLT_MAX's bits. */
#define TS_LARGEST          0x7f7ffffful

/* Where an instruction may run (r600_isa.c's Evergreen column). */
#define TS_SLOT_ANY         1u
#define TS_SLOT_SCALAR      2u
#define TS_SLOT_ALL_FOUR    3u

struct ts_slot {
    v9x_u32 at;
    v9x_u32 op;
    v9x_u32 sources;
    v9x_u32 sel[3];
    v9x_u32 chan[3];
    v9x_u32 neg[3];
    v9x_u32 abs[3];
    v9x_u32 write;
    v9x_u32 omod;
    v9x_u32 clamp;
    v9x_u32 bank;
    v9x_u32 dst;
    v9x_u32 dst_chan;
    float value[3];
};

/* A constant set the clause has locked. */
struct ts_kcache {
    v9x_u32 lines;
    v9x_u32 buffer;
    v9x_u32 line;
};

/* The sources read in each bank swizzle's cycles 0 to 2 (r600_asm.c's
 * cycle_for_bank_swizzle_vec and _scl). */
static const v9x_u8 ts_vector_cycle[6][3] = {
    { 0, 1, 2 }, { 0, 2, 1 }, { 1, 2, 0 }, { 1, 0, 2 }, { 2, 0, 1 },
    { 2, 1, 0 }
};
static const v9x_u8 ts_scalar_cycle[4][3] = {
    { 2, 1, 0 }, { 1, 2, 2 }, { 2, 1, 2 }, { 2, 2, 1 }
};

static int ts_fail(struct v9x_ts_sim *sim, v9x_u32 at, const char *why)
{
    sim->error_at = at;
    sim->error = why;
    return 0;
}

static float ts_float(v9x_u32 bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

void v9x_ts_sim_reset(struct v9x_ts_sim *sim, v9x_u32 stage, v9x_u32 gprs)
{
    memset(sim, 0, sizeof(*sim));
    sim->stage = stage;
    sim->gprs = gprs;
    if (stage == V9X_TS_SIM_PIXEL) {
        sim->state[0][0] = TS_BARY_I;
        sim->state[0][1] = TS_BARY_J;
    } else {
        sim->state[0][0] = TS_VALUE;
    }
}

/* A register channel as a value: refuses one nothing wrote, one past the
 * allocation, and a barycentric read as if it were a value. */
static int ts_read(struct v9x_ts_sim *sim, v9x_u32 gpr, v9x_u32 chan,
                   v9x_u32 at, float *out)
{
    if (gpr >= sim->gprs) {
        return ts_fail(sim, at, "register past the allocation");
    }
    if (sim->state[gpr][chan] == TS_UNWRITTEN) {
        return ts_fail(sim, at, "register read before it is written");
    }
    if (sim->state[gpr][chan] != TS_VALUE) {
        return ts_fail(sim, at, "barycentric read as a value");
    }
    *out = sim->r[gpr][chan];
    return 1;
}

static int ts_write(struct v9x_ts_sim *sim, v9x_u32 gpr, v9x_u32 chan,
                    v9x_u32 at, float value)
{
    if (gpr >= sim->gprs) {
        return ts_fail(sim, at, "register past the allocation");
    }
    sim->r[gpr][chan] = value;
    sim->state[gpr][chan] = TS_VALUE;
    return 1;
}

/* A swizzle select on a register: a channel, 0 or 1. */
static int ts_select(struct v9x_ts_sim *sim, v9x_u32 gpr, v9x_u32 sel,
                     v9x_u32 at, float *out)
{
    if (sel < 4ul) {
        return ts_read(sim, gpr, sel, at, out);
    }
    if (sel == 4ul || sel == 5ul) {
        *out = sel == 5ul ? 1.0f : 0.0f;
        return 1;
    }
    return ts_fail(sim, at, "source swizzle not modelled");
}

/* ---- ALU ---------------------------------------------------------- */

/* Where op may run and how many sources it reads; 0 for one the model
 * does not know. */
static v9x_u32 ts_op_slots(v9x_u32 op, v9x_u32 *sources)
{
    *sources = 2ul;
    switch (op) {
    case TS_ADD:
    case TS_MUL:
    case TS_MUL_IEEE:
    case TS_MAX:
    case TS_MIN:
    case TS_SETGT:
    case TS_SETGE:
    case TS_SETE:
    case TS_SETNE:
    case TS_PRED_SETE:
    case TS_PRED_SETGT:
    case TS_PRED_SETGE:
    case TS_PRED_SETNE:
    case TS_KILLE:
    case TS_KILLGT:
    case TS_KILLGE:
    case TS_KILLNE:
    case TS_LSHR_INT:
    case TS_AND_INT:
        return TS_SLOT_ANY;
    case TS_FLT_TO_INT:
    case TS_FRACT:
    case TS_FLOOR:
    case TS_MOV:
        *sources = 1ul;
        return TS_SLOT_ANY;
    case TS_EXP_IEEE:
    case TS_LOG_CLAMPED:
    case TS_RECIP_IEEE:
    case TS_RSQ_CLAMPED:
    case TS_RSQ_IEEE:
    case TS_SIN:
    case TS_COS:
    case TS_INT_TO_FLT:
        *sources = 1ul;
        return TS_SLOT_SCALAR;
    case TS_DOT4:
    case TS_CUBE:
    case TS_INTERP_XY:
    case TS_INTERP_ZW:
        return TS_SLOT_ALL_FOUR;
    case TS_MULADD:
    case TS_CNDE:
    case TS_CNDGT:
    case TS_CNDGE:
        *sources = 3ul;
        return TS_SLOT_ANY;
    default:
        return 0ul;
    }
}

static int ts_decode_slot(struct v9x_ts_sim *sim, v9x_u32 w0, v9x_u32 w1,
                          v9x_u32 at, struct ts_slot *slot)
{
    memset(slot, 0, sizeof(*slot));
    slot->at = at;
    slot->sel[0] = FIELD(w0, 0, 9);
    slot->chan[0] = FIELD(w0, 10, 2);
    slot->neg[0] = FIELD(w0, 12, 1);
    slot->sel[1] = FIELD(w0, 13, 9);
    slot->chan[1] = FIELD(w0, 23, 2);
    slot->neg[1] = FIELD(w0, 25, 1);
    slot->bank = FIELD(w1, 18, 3);
    slot->dst = FIELD(w1, 21, 7);
    slot->dst_chan = FIELD(w1, 29, 2);
    slot->clamp = FIELD(w1, 31, 1);
    if (FIELD(w0, 9, 1) != 0ul || FIELD(w0, 22, 1) != 0ul ||
        FIELD(w1, 28, 1) != 0ul || FIELD(w0, 26, 3) != 0ul) {
        return ts_fail(sim, at, "relative addressing not modelled");
    }
    if (FIELD(w0, 29, 2) != 0ul) {
        return ts_fail(sim, at, "predication not modelled");
    }
    /* ENCODING, bits 15 to 17, is zero for a two-source word. */
    if (FIELD(w1, 15, 3) != 0ul) {
        slot->op = TS_OP3 | FIELD(w1, 13, 5);
        slot->sel[2] = FIELD(w1, 0, 9);
        slot->chan[2] = FIELD(w1, 10, 2);
        slot->neg[2] = FIELD(w1, 12, 1);
        slot->write = 1ul;
        if (FIELD(w1, 9, 1) != 0ul) {
            return ts_fail(sim, at, "relative addressing not modelled");
        }
    } else {
        slot->op = FIELD(w1, 7, 8);
        slot->abs[0] = FIELD(w1, 0, 1);
        slot->abs[1] = FIELD(w1, 1, 1);
        slot->write = FIELD(w1, 4, 1);
        slot->omod = FIELD(w1, 5, 2);
        /* UPDATE_EXECUTE_MASK and UPDATE_PRED go with a PRED_SET. */
        if (FIELD(w1, 2, 2) != (slot->op >= TS_PRED_SETE &&
                                slot->op <= TS_PRED_SETNE ? 3ul : 0ul)) {
            return ts_fail(sim, at, "predication not modelled");
        }
    }
    if (ts_op_slots(slot->op, &slot->sources) == 0ul) {
        return ts_fail(sim, at, "ALU instruction not modelled");
    }
    return 1;
}

static int ts_is_kcache(v9x_u32 sel)
{
    return sel >= TS_SRC_KCACHE0 && sel < TS_SRC_KCACHE_END;
}

/* The read ports: one register per channel per cycle, and on R700 and
 * later two constant half-registers per group. */
struct ts_ports {
    long gpr[3][4];
    long constant[2];
};

static int ts_take_gpr(struct ts_ports *ports, v9x_u32 cycle, v9x_u32 sel,
                       v9x_u32 chan)
{
    if (ports->gpr[cycle][chan] == -1l) {
        ports->gpr[cycle][chan] = (long)sel;
    }
    return ports->gpr[cycle][chan] == (long)sel;
}

static int ts_take_constant(struct ts_ports *ports, v9x_u32 sel, v9x_u32 chan)
{
    long half = (long)(sel * 2ul + chan / 2ul);
    v9x_u32 port;

    for (port = 0ul; port < 2ul; ++port) {
        if (ports->constant[port] == -1l) {
            ports->constant[port] = half;
        }
        if (ports->constant[port] == half) {
            return 1;
        }
    }
    return 0;
}

static int ts_check_ports(struct v9x_ts_sim *sim,
                          struct ts_slot *const unit[5])
{
    struct ts_ports ports;
    const struct ts_slot *slot;
    v9x_u32 constants = 0ul;
    v9x_u32 cycle;
    v9x_u32 n;
    v9x_u32 s;

    for (n = 0ul; n < 3ul; ++n) {
        for (s = 0ul; s < 4ul; ++s) {
            ports.gpr[n][s] = -1l;
        }
    }
    ports.constant[0] = -1l;
    ports.constant[1] = -1l;

    for (n = 0ul; n < 4ul; ++n) {
        slot = unit[n];
        if (slot == NULL) {
            continue;
        }
        if (slot->bank > 5ul) {
            return ts_fail(sim, slot->at, "bank swizzle does not exist");
        }
        for (s = 0ul; s < slot->sources; ++s) {
            if (slot->sel[s] < V9X_TS_SIM_GPRS) {
                /* The second source shares the first's read. */
                if (s == 1ul && slot->sel[1] == slot->sel[0] &&
                    slot->chan[1] == slot->chan[0]) {
                    continue;
                }
                if (!ts_take_gpr(&ports, ts_vector_cycle[slot->bank][s],
                                 slot->sel[s], slot->chan[s])) {
                    return ts_fail(sim, slot->at,
                                   "register read port conflict");
                }
            } else if (ts_is_kcache(slot->sel[s]) &&
                       !ts_take_constant(&ports, slot->sel[s],
                                         slot->chan[s])) {
                return ts_fail(sim, slot->at, "constant read port conflict");
            }
        }
    }

    /* The scalar unit loads its constants, inline ones too, in its first
     * cycles, and no register then. */
    slot = unit[4];
    if (slot == NULL) {
        return 1;
    }
    if (slot->bank > 3ul) {
        return ts_fail(sim, slot->at, "bank swizzle does not exist");
    }
    for (s = 0ul; s < slot->sources; ++s) {
        if (slot->sel[s] >= V9X_TS_SIM_GPRS) {
            ++constants;
            if (ts_is_kcache(slot->sel[s]) &&
                !ts_take_constant(&ports, slot->sel[s], slot->chan[s])) {
                return ts_fail(sim, slot->at, "constant read port conflict");
            }
        }
    }
    if (constants > 2ul) {
        return ts_fail(sim, slot->at, "scalar slot reads three constants");
    }
    for (s = 0ul; s < slot->sources; ++s) {
        if (slot->sel[s] < V9X_TS_SIM_GPRS) {
            cycle = ts_scalar_cycle[slot->bank][s];
            if (cycle < constants ||
                !ts_take_gpr(&ports, cycle, slot->sel[s], slot->chan[s])) {
                return ts_fail(sim, slot->at, "register read port conflict");
            }
        }
    }
    return 1;
}

/* The units a group's slots land in: a vector slot is its destination
 * channel's; a second instruction for a taken channel, or one only the
 * scalar unit runs, is the fifth. The words come in that order. */
static int ts_assign_units(struct v9x_ts_sim *sim, struct ts_slot *slots,
                           v9x_u32 count, struct ts_slot *unit[5])
{
    v9x_u32 four = 0ul;
    v9x_u32 kills = 0ul;
    v9x_u32 last = 0ul;
    v9x_u32 where;
    v9x_u32 sources;
    v9x_u32 n;
    v9x_u32 at;

    for (n = 0ul; n < 5ul; ++n) {
        unit[n] = NULL;
    }
    for (n = 0ul; n < count; ++n) {
        where = ts_op_slots(slots[n].op, &sources);
        at = slots[n].dst_chan;
        if (where == TS_SLOT_SCALAR ||
            (where == TS_SLOT_ANY && unit[at] != NULL)) {
            at = 4ul;
        }
        if (unit[at] != NULL) {
            return ts_fail(sim, slots[n].at, "two instructions in one slot");
        }
        if (n != 0ul && at < last) {
            return ts_fail(sim, slots[n].at, "slots out of order");
        }
        unit[at] = &slots[n];
        last = at;
        if (where == TS_SLOT_ALL_FOUR) {
            ++four;
        }
    }
    if (four != 0ul) {
        for (n = 0ul; n < 4ul; ++n) {
            if (unit[n] == NULL || unit[n]->op != unit[0]->op) {
                return ts_fail(sim, slots[0].at,
                               "four-slot instruction not in all four");
            }
            /* DOT4 and CUBE have one result unit (manual, 4.8.2.1). */
            if ((unit[n]->op == TS_DOT4 || unit[n]->op == TS_CUBE) &&
                (unit[n]->omod != unit[0]->omod ||
                 unit[n]->clamp != unit[0]->clamp)) {
                return ts_fail(sim, unit[n]->at, "four-slot modifiers differ");
            }
        }
    }
    /* AMD's manual, 4.8.1.1: two kills in a group are undefined, and only
     * a pixel shader may kill. It also wants a kill to end its clause, as
     * what follows still sees the pixel as live; the shipped colour key
     * does not, and is right on the cards, so that is not refused. */
    for (n = 0ul; n < count; ++n) {
        if (slots[n].op >= TS_KILLE && slots[n].op <= TS_KILLNE) {
            if (sim->stage != V9X_TS_SIM_PIXEL) {
                return ts_fail(sim, slots[n].at, "kill outside a pixel shader");
            }
            if (kills != 0ul) {
                return ts_fail(sim, slots[n].at, "two kills in one group");
            }
            ++kills;
        }
    }
    /* Two writes to one channel leave it undefined. */
    if (unit[4] != NULL && unit[4]->write != 0ul) {
        slots = unit[unit[4]->dst_chan];
        if (slots != NULL && slots->write != 0ul &&
            slots->dst == unit[4]->dst) {
            return ts_fail(sim, unit[4]->at, "channel written twice");
        }
    }
    return 1;
}

static int ts_constant(struct v9x_ts_sim *sim, const struct ts_kcache *kcache,
                       v9x_u32 sel, v9x_u32 chan, v9x_u32 at, float *out)
{
    v9x_u32 set = (sel - TS_SRC_KCACHE0) / 32ul;
    v9x_u32 index = (sel - TS_SRC_KCACHE0) % 32ul;

    if (index >= kcache[set].lines * 16ul) {
        return ts_fail(sim, at, "constant outside the locked lines");
    }
    index += kcache[set].line * 16ul;
    if (sim->constants[kcache[set].buffer] == NULL ||
        index >= sim->constant_count[kcache[set].buffer]) {
        return ts_fail(sim, at, "constant past its buffer");
    }
    *out = sim->constants[kcache[set].buffer][index * 4ul + chan];
    return 1;
}

static int ts_source(struct v9x_ts_sim *sim, const struct ts_slot *slot,
                     v9x_u32 n, const struct ts_kcache *kcache,
                     const v9x_u32 *literals, float *out)
{
    v9x_u32 sel = slot->sel[n];
    float value;

    if (sel < V9X_TS_SIM_GPRS) {
        if (!ts_read(sim, sel, slot->chan[n], slot->at, &value)) {
            return 0;
        }
    } else if (ts_is_kcache(sel)) {
        if (!ts_constant(sim, kcache, sel, slot->chan[n], slot->at, &value)) {
            return 0;
        }
    } else if (sel == TS_SRC_LITERAL) {
        value = ts_float(literals[slot->chan[n]]);
    } else if (sel == TS_SRC_0) {
        value = 0.0f;
    } else if (sel == TS_SRC_1) {
        value = 1.0f;
    } else if (sel == TS_SRC_HALF) {
        value = 0.5f;
    } else {
        /* The integers, the previous group's results, and the rest. */
        return ts_fail(sim, slot->at, "ALU source not modelled");
    }
    if (slot->abs[n] != 0ul) {
        value = (float)fabs(value);
    }
    *out = slot->neg[n] != 0ul ? -value : value;
    return 1;
}

/* MUL and MULADD, not the _IEEE forms: zero times anything is zero. */
static float ts_mul(float a, float b)
{
    if (a == 0.0f || b == 0.0f) {
        return 0.0f;
    }
    return a * b;
}

static float ts_output(const struct ts_slot *slot, float value)
{
    if (slot->omod == 1ul) {
        value *= 2.0f;
    } else if (slot->omod == 2ul) {
        value *= 4.0f;
    } else if (slot->omod == 3ul) {
        value *= 0.5f;
    }
    if (slot->clamp != 0ul) {
        if (!(value > 0.0f)) {
            value = 0.0f;
        } else if (value > 1.0f) {
            value = 1.0f;
        }
    }
    return value;
}

/*
 * CUBE on (z, z, x, y) and (y, x, z, z): x the T coordinate, y the S, z
 * twice the major axis, w the face, which no output modifier touches
 * (AMD's Evergreen instruction set manual, page 9-75). The manual does not
 * give each face's axes and signs: those are the ones gcn_sim.c takes
 * from Mesa. Step 6 measures them.
 */
static int ts_cube(struct v9x_ts_sim *sim, struct ts_slot *const unit[5],
                   float result[4])
{
    float x = unit[2]->value[0];
    float y = unit[3]->value[0];
    float z = unit[0]->value[0];
    float ax = (float)fabs(x);
    float ay = (float)fabs(y);
    float az = (float)fabs(z);

    if (unit[1]->value[0] != z || unit[0]->value[1] != y ||
        unit[1]->value[1] != x || unit[2]->value[1] != z ||
        unit[3]->value[1] != z) {
        return ts_fail(sim, unit[0]->at, "CUBE sources not zzxy and yxzz");
    }
    if (az >= ax && az >= ay) {
        result[0] = -y;
        result[1] = z < 0.0f ? -x : x;
        result[2] = 2.0f * z;
        result[3] = z < 0.0f ? 5.0f : 4.0f;
    } else if (ay >= ax) {
        result[0] = y < 0.0f ? -z : z;
        result[1] = x;
        result[2] = 2.0f * y;
        result[3] = y < 0.0f ? 3.0f : 2.0f;
    } else {
        result[0] = -y;
        result[1] = x < 0.0f ? z : -z;
        result[2] = 2.0f * x;
        result[3] = x < 0.0f ? 1.0f : 0.0f;
    }
    return 1;
}

/* INTERP_XY and _ZW: slots x and z read j, y and w read i, all against one
 * parameter, with the bank swizzle Linux's blit and Mesa give them. */
static int ts_interp(struct v9x_ts_sim *sim, struct ts_slot *const unit[5],
                     float result[4])
{
    v9x_u32 param = unit[0]->sel[1] - TS_SRC_PARAM;
    v9x_u32 n;
    v9x_u32 want;

    if (sim->stage != V9X_TS_SIM_PIXEL) {
        return ts_fail(sim, unit[0]->at, "INTERP outside a pixel shader");
    }
    for (n = 0ul; n < 4ul; ++n) {
        want = (n & 1ul) != 0ul ? TS_BARY_I : TS_BARY_J;
        if (unit[n]->sel[0] >= sim->gprs ||
            sim->state[unit[n]->sel[0]][unit[n]->chan[0]] != want) {
            return ts_fail(sim, unit[n]->at, "INTERP without barycentrics");
        }
        if (unit[n]->sel[1] < TS_SRC_PARAM ||
            unit[n]->sel[1] != unit[0]->sel[1] || param >= sim->params_in) {
            return ts_fail(sim, unit[n]->at, "INTERP parameter");
        }
        if (unit[n]->bank != 5ul) {
            return ts_fail(sim, unit[n]->at, "INTERP bank swizzle");
        }
        /* XY makes x and y, ZW z and w; the other slots are masked. */
        if (unit[n]->write != 0ul &&
            (n < 2ul) != (unit[0]->op == TS_INTERP_XY)) {
            return ts_fail(sim, unit[n]->at, "INTERP writes a masked slot");
        }
        result[n] = sim->param_in[param][n];
    }
    return 1;
}

/* The instructions on whole numbers, a register's bits. */
static float ts_whole(const struct ts_slot *slot)
{
    v9x_u32 a;
    v9x_u32 b;

    memcpy(&a, &slot->value[0], sizeof(a));
    memcpy(&b, &slot->value[1], sizeof(b));
    switch (slot->op) {
    case TS_LSHR_INT:   return ts_float(a >> (b & 31ul));
    case TS_AND_INT:    return ts_float(a & b);
    case TS_INT_TO_FLT: return (float)(long)a;
    default:            break;
    }
    /* FLT_TO_INT truncates, and holds what does not fit to the ends. */
    if (slot->value[0] >= 2147483648.0f) {
        return ts_float(0x7ffffffful);
    }
    if (slot->value[0] <= -2147483648.0f) {
        return ts_float(0x80000000ul);
    }
    return ts_float((v9x_u32)(long)slot->value[0]);
}

static float ts_execute(struct v9x_ts_sim *sim, const struct ts_slot *slot)
{
    float a = slot->value[0];
    float b = slot->value[1];
    float c = slot->value[2];
    int kill = 0;

    switch (slot->op) {
    case TS_ADD:        return a + b;
    case TS_MUL:        return ts_mul(a, b);
    case TS_MUL_IEEE:   return a * b;
    case TS_MAX:        return a >= b ? a : b;
    case TS_MIN:        return a < b ? a : b;
    case TS_SETGT:      return a > b ? 1.0f : 0.0f;
    case TS_SETGE:      return a >= b ? 1.0f : 0.0f;
    case TS_SETE:       return a == b ? 1.0f : 0.0f;
    case TS_SETNE:      return a != b ? 1.0f : 0.0f;
    case TS_FLOOR:      return (float)floor(a);
    case TS_PRED_SETE:
    case TS_PRED_SETGT:
    case TS_PRED_SETGE:
    case TS_PRED_SETNE:
        kill = slot->op == TS_PRED_SETE ? a == b :
               slot->op == TS_PRED_SETGT ? a > b :
               slot->op == TS_PRED_SETGE ? a >= b : a != b;
        sim->predicated = kill ? 1ul : 2ul;
        return kill ? 1.0f : 0.0f;
    case TS_FRACT:      return a - (float)floor(a);
    case TS_MOV:        return a;
    case TS_LSHR_INT:
    case TS_AND_INT:
    case TS_INT_TO_FLT:
    case TS_FLT_TO_INT: return ts_whole(slot);
    case TS_MULADD:     return ts_mul(a, b) + c;
    case TS_CNDE:       return a == 0.0f ? b : c;
    case TS_CNDGT:      return a > 0.0f ? b : c;
    case TS_CNDGE:      return a >= 0.0f ? b : c;
    case TS_KILLE:      kill = a == b; break;
    case TS_KILLGT:     kill = a > b; break;
    case TS_KILLGE:     kill = a >= b; break;
    default:            kill = a != b; break;
    }
    if (kill) {
        sim->killed = 1ul;
    }
    return kill ? 1.0f : 0.0f;
}

/*
 * What only the scalar slot runs. 0 where the model does not know: a root
 * or logarithm of a negative, or a sine or cosine of more than one turn,
 * which LLVM 17 (R600ISelLowering.cpp, LowerTrig) keeps from the hardware.
 * The clamped forms give the largest finite number for an infinity.
 */
static int ts_scalar(struct v9x_ts_sim *sim, const struct ts_slot *slot,
                     float *out)
{
    double x = (double)slot->value[0];
    const double turn = 6.283185307179586;

    switch (slot->op) {
    case TS_RECIP_IEEE:
        *out = x == 0.0 ? (float)HUGE_VAL : 1.0f / slot->value[0];
        return 1;
    case TS_EXP_IEEE:
        *out = x >= 128.0 ? (float)HUGE_VAL :
               x < -149.0 ? 0.0f : (float)pow(2.0, x);
        return 1;
    case TS_LOG_CLAMPED:
        if (x < 0.0) {
            return ts_fail(sim, slot->at, "logarithm of a negative");
        }
        *out = x == 0.0 ? -ts_float(TS_LARGEST) :
                          (float)(log(x) / log(2.0));
        return 1;
    case TS_RSQ_IEEE:
    case TS_RSQ_CLAMPED:
        if (x < 0.0) {
            return ts_fail(sim, slot->at, "root of a negative");
        }
        *out = x != 0.0 ? (float)(1.0 / sqrt(x)) :
               slot->op == TS_RSQ_CLAMPED ? ts_float(TS_LARGEST) :
                                            (float)HUGE_VAL;
        return 1;
    case TS_SIN:
    case TS_COS:
        if (!(x >= -1.0 && x <= 1.0)) {
            return ts_fail(sim, slot->at, "sine of more than a turn");
        }
        *out = (float)(slot->op == TS_SIN ? sin(x * turn) : cos(x * turn));
        return 1;
    default:
        *out = ts_execute(sim, slot);
        return 1;
    }
}

/* One group: every source is read before any result is written. */
static int ts_run_group(struct v9x_ts_sim *sim, struct ts_slot *slots,
                        v9x_u32 count, const struct ts_kcache *kcache,
                        const v9x_u32 *literals)
{
    struct ts_slot *unit[5];
    float result[5];
    float sum = 0.0f;
    v9x_u32 n;
    v9x_u32 s;
    int interp;

    if (sim->predicated != 0ul) {
        return ts_fail(sim, slots[0].at, "group after a predicate");
    }
    if (!ts_assign_units(sim, slots, count, unit) ||
        !ts_check_ports(sim, unit)) {
        return 0;
    }
    interp = slots[0].op == TS_INTERP_XY || slots[0].op == TS_INTERP_ZW;
    for (n = 0ul; n < 5ul; ++n) {
        if (unit[n] == NULL || (interp && n < 4ul)) {
            continue;
        }
        for (s = 0ul; s < unit[n]->sources; ++s) {
            if (!ts_source(sim, unit[n], s, kcache, literals,
                           &unit[n]->value[s])) {
                return 0;
            }
        }
    }

    if (interp) {
        if (!ts_interp(sim, unit, result)) {
            return 0;
        }
    } else if (slots[0].op == TS_CUBE) {
        if (!ts_cube(sim, unit, result)) {
            return 0;
        }
    } else if (slots[0].op == TS_DOT4) {
        for (n = 0ul; n < 4ul; ++n) {
            sum += ts_mul(unit[n]->value[0], unit[n]->value[1]);
        }
        for (n = 0ul; n < 4ul; ++n) {
            result[n] = sum;
        }
    } else {
        for (n = 0ul; n < 4ul; ++n) {
            if (unit[n] != NULL) {
                result[n] = ts_execute(sim, unit[n]);
            }
        }
    }
    if (unit[4] != NULL && !ts_scalar(sim, unit[4], &result[4])) {
        return 0;
    }
    for (n = 0ul; n < 5ul; ++n) {
        if (unit[n] != NULL && unit[n]->write != 0ul &&
            !ts_write(sim, unit[n]->dst, unit[n]->dst_chan, unit[n]->at,
                      unit[n]->op == TS_CUBE && n == 3ul ? result[n]
                          : ts_output(unit[n], result[n]))) {
            return 0;
        }
    }
    ++sim->groups;
    return 1;
}

static int ts_run_alu(struct v9x_ts_sim *sim, const v9x_u32 *code,
                      v9x_u32 at, v9x_u32 end, const struct ts_kcache *kcache)
{
    struct ts_slot slots[5];
    v9x_u32 literals[4];
    v9x_u32 literal_dwords;
    v9x_u32 count;
    v9x_u32 last;
    v9x_u32 s;

    while (at < end) {
        count = 0ul;
        literal_dwords = 0ul;
        do {
            if (at >= end) {
                return ts_fail(sim, at - 2ul, "group has no last slot");
            }
            if (count == 5ul) {
                return ts_fail(sim, at, "group of more than five slots");
            }
            if (!ts_decode_slot(sim, code[at], code[at + 1ul], at,
                                &slots[count])) {
                return 0;
            }
            for (s = 0ul; s < slots[count].sources; ++s) {
                if (slots[count].sel[s] == TS_SRC_LITERAL &&
                    literal_dwords < (slots[count].chan[s] | 1ul) + 1ul) {
                    literal_dwords = (slots[count].chan[s] | 1ul) + 1ul;
                }
            }
            last = FIELD(code[at], 31, 1);
            at += 2ul;
            ++count;
        } while (last == 0ul);
        if (at + literal_dwords > end) {
            return ts_fail(sim, at, "literals past the clause");
        }
        memset(literals, 0, sizeof(literals));
        for (s = 0ul; s < literal_dwords; ++s) {
            literals[s] = code[at + s];
        }
        at += literal_dwords;
        if (!ts_run_group(sim, slots, count, kcache, literals)) {
            return 0;
        }
    }
    return 1;
}

/* ---- Fetches ------------------------------------------------------ */

static int ts_put(struct v9x_ts_sim *sim, v9x_u32 gpr, v9x_u32 w1, v9x_u32 at,
                  const float data[4])
{
    v9x_u32 chan;
    v9x_u32 sel;

    if (FIELD(w1, 7, 1) != 0ul) {
        return ts_fail(sim, at, "relative addressing not modelled");
    }
    for (chan = 0ul; chan < 4ul; ++chan) {
        sel = FIELD(w1, 9ul + chan * 3ul, 3);
        if (sel == 7ul) {
            continue;                   /* masked */
        }
        if (sel == 6ul) {
            return ts_fail(sim, at, "destination swizzle does not exist");
        }
        if (!ts_write(sim, gpr, chan, at,
                      sel < 4ul ? data[sel] : sel == 5ul ? 1.0f : 0.0f)) {
            return 0;
        }
    }
    return 1;
}

static int ts_run_sample(struct v9x_ts_sim *sim, const v9x_u32 *word,
                         v9x_u32 at)
{
    v9x_u32 op = FIELD(word[0], 0, 5);
    float coords[4];
    float rgba[4];
    v9x_u32 chan;

    if (op != TS_TEX_SAMPLE && op != TS_TEX_SAMPLE_L &&
        op != TS_TEX_SAMPLE_LB && op != TS_TEX_SAMPLE_G) {
        return ts_fail(sim, at, "texture instruction not modelled");
    }
    sim->biased = op == TS_TEX_SAMPLE_LB || op == TS_TEX_SAMPLE_L;
    sim->graded = op == TS_TEX_SAMPLE_G;
    if (sim->graded != 0ul && sim->gradients_set != 3ul) {
        return ts_fail(sim, at, "gradients not set");
    }
    if (FIELD(word[0], 5, 3) != 0ul || FIELD(word[0], 23, 9) != 0ul ||
        FIELD(word[1], 21, 7) != 0ul || FIELD(word[2], 0, 15) != 0ul ||
        word[3] != 0ul) {
        return ts_fail(sim, at, "texture modifier not modelled");
    }
    if (FIELD(word[0], 8, 8) != FIELD(word[2], 15, 5)) {
        return ts_fail(sim, at, "resource and sampler differ");
    }
    if (sim->sample == NULL) {
        return ts_fail(sim, at, "no texture bound");
    }
    for (chan = 0ul; chan < 4ul; ++chan) {
        if (!ts_select(sim, FIELD(word[0], 16, 7),
                       FIELD(word[2], 20ul + chan * 3ul, 3), at,
                       &coords[chan])) {
            return 0;
        }
    }
    sim->sample(sim->user, FIELD(word[0], 8, 8), FIELD(word[1], 28, 4),
                coords, rgba);
    return ts_put(sim, FIELD(word[1], 0, 7), word[1], at, rgba);
}

/* A format's channel: its first bit and its bits (evergreend.h's FMT_*, the
 * first named in the lowest bits). */
struct ts_vertex_format {
    v9x_u32 format;
    v9x_u32 bytes;
    v9x_u32 bits[4];
    v9x_u32 floats;
};

static const struct ts_vertex_format ts_vertex_formats[] = {
    { 0x0eul,  4ul, { 32ul,  0ul,  0ul,  0ul }, 1ul },  /* 32_FLOAT */
    { 0x1eul,  8ul, { 32ul, 32ul,  0ul,  0ul }, 1ul },
    { 0x30ul, 12ul, { 32ul, 32ul, 32ul,  0ul }, 1ul },
    { 0x23ul, 16ul, { 32ul, 32ul, 32ul, 32ul }, 1ul },
    { 0x10ul,  4ul, { 16ul, 16ul,  0ul,  0ul }, 1ul },
    { 0x20ul,  8ul, { 16ul, 16ul, 16ul, 16ul }, 1ul },
    { 0x0ful,  4ul, { 16ul, 16ul,  0ul,  0ul }, 0ul },
    { 0x1ful,  8ul, { 16ul, 16ul, 16ul, 16ul }, 0ul },
    { 0x1aul,  4ul, {  8ul,  8ul,  8ul,  8ul }, 0ul },
    { 0x19ul,  4ul, { 10ul, 10ul, 10ul,  2ul }, 0ul }
};

/* A half: no infinity or NaN asked of it. */
static float ts_half(v9x_u32 bits)
{
    double value = (double)(long)(bits & 0x3fful);
    long exponent = (long)((bits >> 10) & 31ul);

    value = exponent == 0L ? value * pow(2.0, -24.0)
                           : (value + 1024.0) *
                                 pow(2.0, (double)(exponent - 25L));
    return (float)((bits & 0x8000ul) != 0ul ? -value : value);
}

static int ts_run_vertex(struct v9x_ts_sim *sim, const v9x_u32 *word,
                         v9x_u32 at)
{
    const struct ts_vertex_format *format = NULL;
    const v9x_u8 *data;
    float value[4];
    float index;
    double most;
    v9x_u32 record;
    v9x_u32 buffer = FIELD(word[0], 8, 8);
    v9x_u32 offset = FIELD(word[2], 0, 16);
    v9x_u32 numeric = FIELD(word[1], 28, 2);
    v9x_u32 is_signed = FIELD(word[1], 30, 1);
    v9x_u32 size;
    v9x_u32 stride = 0ul;
    v9x_u32 raw;
    v9x_u32 bit = 0ul;
    v9x_u32 n;
    long whole;

    /* FETCH_TYPE 0, a vertex, or 2, no index offset. */
    if (FIELD(word[0], 0, 5) != 0ul || FIELD(word[0], 7, 1) != 0ul ||
        (FIELD(word[0], 5, 2) & 1ul) != 0ul || buffer >= V9X_TS_SIM_STREAMS ||
        FIELD(word[1], 21, 1) != 0ul || numeric == 3ul || word[3] != 0ul) {
        return ts_fail(sim, at, "vertex fetch not modelled");
    }
    if (!ts_read(sim, FIELD(word[0], 16, 7), FIELD(word[0], 24, 2), at,
                 &index)) {
        return 0;
    }
    memcpy(&record, &index, sizeof(record));
    for (n = 0ul; n < sizeof(ts_vertex_formats) /
                          sizeof(ts_vertex_formats[0]); ++n) {
        if (ts_vertex_formats[n].format == FIELD(word[1], 22, 6)) {
            format = &ts_vertex_formats[n];
        }
    }
    /* NUM_FORMAT says nothing of a float: Linux's blit has it 2. */
    if (format == NULL) {
        return ts_fail(sim, at, "vertex format not modelled");
    }
    if (sim->vertex != NULL) {
        if (buffer != 0ul) {
            return ts_fail(sim, at, "no such vertex buffer");
        }
        data = sim->vertex;
        size = sim->vertex_bytes;
        record = 0ul;
    } else {
        data = sim->stream[buffer].data;
        size = sim->stream[buffer].bytes;
        stride = sim->stream[buffer].stride;
    }
    if (data == NULL) {
        return ts_fail(sim, at, "no such vertex buffer");
    }
    if (FIELD(word[0], 26, 6) + 1ul < format->bytes ||
        (offset & 3ul) != 0ul) {
        return ts_fail(sim, at, "vertex fetch past its bytes");
    }
    if (record > 0xfffful ||
        record * stride + offset + format->bytes > size) {
        if (sim->stream[buffer].forgives == 0ul) {
            return ts_fail(sim, at, "vertex fetch past its bytes");
        }
        memset(value, 0, sizeof(value));
        return ts_put(sim, FIELD(word[1], 0, 7), word[1], at, value);
    }
    data += record * stride + offset;
    for (n = 0ul; n < 4ul; ++n) {
        value[n] = 0.0f;
        if (format->bits[n] == 0ul) {
            continue;
        }
        memcpy(&raw, data + (bit >> 5) * 4ul, sizeof(raw));
        raw >>= bit & 31ul;
        if (format->bits[n] < 32ul) {
            raw &= (1ul << format->bits[n]) - 1ul;
        }
        bit += format->bits[n];
        if (format->bits[n] == 32ul) {
            value[n] = ts_float(raw);
            continue;
        }
        if (format->floats != 0ul) {
            value[n] = ts_half(raw);
            continue;
        }
        whole = (long)raw;
        most = (double)(long)((1ul << format->bits[n]) - 1ul);
        if (is_signed != 0ul) {
            most = (double)(long)((1ul << (format->bits[n] - 1ul)) - 1ul);
            if ((raw >> (format->bits[n] - 1ul)) != 0ul) {
                whole -= (long)(1ul << format->bits[n]);
            }
        }
        if (numeric == 1ul) {
            return ts_fail(sim, at, "vertex format not modelled");
        }
        value[n] = numeric == 2ul ? (float)whole
                                  : (float)((double)whole / most);
        if (numeric == 0ul && value[n] < -1.0f) {
            value[n] = -1.0f;
        }
    }
    return ts_put(sim, FIELD(word[1], 0, 7), word[1], at, value);
}

/* GET_GRADIENTS and SET_GRADIENTS. The first reads all four lanes, those a
 * branch holds back too: they are the pixel's neighbours all the same. */
static int ts_run_gradients(struct v9x_ts_sim *lane, v9x_u32 lanes,
                            v9x_u32 active, const v9x_u32 *word,
                            v9x_u32 at)
{
    float value[4][4];
    float step[4];
    v9x_u32 op = FIELD(word[0], 0, 5);
    v9x_u32 n;
    v9x_u32 c;
    v9x_u32 from;
    v9x_u32 to;
    int set = op == TS_TEX_SET_H || op == TS_TEX_SET_V;

    if (lanes != 4ul || FIELD(word[1], 28, 4) != 0xful ||
        FIELD(word[0], 5, 3) != 0ul || FIELD(word[0], 23, 9) != 0ul ||
        FIELD(word[1], 21, 7) != 0ul || FIELD(word[2], 0, 15) != 0ul ||
        word[3] != 0ul ||
        (set && FIELD(word[1], 9, 12) != 0xffful)) {
        return ts_fail(&lane[0], at, "gradient instruction not modelled");
    }
    for (n = 0ul; n < 4ul; ++n) {
        for (c = 0ul; c < 4ul; ++c) {
            if ((!set || (active & (1ul << n)) != 0ul) &&
                !ts_select(&lane[n], FIELD(word[0], 16, 7),
                           FIELD(word[2], 20ul + c * 3ul, 3), at,
                           &value[n][c])) {
                return ts_fail(&lane[0], at, lane[n].error);
            }
        }
    }
    for (n = 0ul; n < 4ul; ++n) {
        if ((active & (1ul << n)) == 0ul) {
            continue;
        }
        if (set) {
            memcpy(lane[n].gradients[op == TS_TEX_SET_V], value[n],
                   sizeof(value[n]));
            lane[n].gradients_set |= op == TS_TEX_SET_V ? 2ul : 1ul;
            continue;
        }
        from = op == TS_TEX_GET_H ? n & 2ul : n & 1ul;
        to = from + (op == TS_TEX_GET_H ? 1ul : 2ul);
        for (c = 0ul; c < 4ul; ++c) {
            step[c] = value[to][c] - value[from][c];
        }
        if (!ts_put(&lane[n], FIELD(word[1], 0, 7), word[1], at, step)) {
            return ts_fail(&lane[0], at, lane[n].error);
        }
    }
    return 1;
}

static int ts_run_fetches(struct v9x_ts_sim *lane, v9x_u32 lanes,
                          v9x_u32 active, const v9x_u32 *code,
                          v9x_u32 at, v9x_u32 count, int vertex)
{
    struct v9x_ts_sim *sim = &lane[0];
    v9x_u32 op;
    v9x_u32 i;
    v9x_u8 written[V9X_TS_SIM_GPRS];
    v9x_u32 mega_from = 0ul;
    v9x_u32 mega_to = 0ul;
    v9x_u32 offset;
    v9x_u32 n;

    if ((at & 3ul) != 0ul) {
        return ts_fail(sim, at, "fetch clause not on 16 bytes");
    }
    if (count > TS_CF_FETCHES_MAX) {
        return ts_fail(sim, at, "fetch clause too long");
    }
    memset(written, 0, sizeof(written));
    for (i = 0ul; i < lanes; ++i) {
        lane[i].gradients_set = 0ul;
    }
    for (n = 0ul; n < count; ++n, at += 4ul) {
        /* A fetch does not see what another in its clause returns. The
         * shipped vertex shaders overwrite R0, the index, in the middle
         * of theirs and draw correctly, so that is held to samples. */
        if ((!vertex || sim->vertex == NULL) &&
            written[FIELD(code[at], 16, 7)] != 0u) {
            return ts_fail(sim, at, "fetch depends on its own clause");
        }
        /* A mega-fetch brings up to 64 bytes; a mini-fetch after it reads
         * those, so it must lie within them. */
        if (vertex) {
            offset = FIELD(code[at + 2ul], 0, 16);
            if (FIELD(code[at + 2ul], 19, 1) != 0ul) {
                mega_from = offset;
                mega_to = offset + FIELD(code[at], 26, 6) + 1ul;
            } else if (offset < mega_from ||
                       offset + FIELD(code[at], 26, 6) + 1ul > mega_to) {
                return ts_fail(sim, at, "mini-fetch past its mega-fetch");
            }
        }
        op = FIELD(code[at], 0, 5);
        if (!vertex && (op == TS_TEX_GET_H || op == TS_TEX_GET_V ||
                        op == TS_TEX_SET_H || op == TS_TEX_SET_V)) {
            if (!ts_run_gradients(lane, lanes, active, code + at, at)) {
                return 0;
            }
            if (op == TS_TEX_SET_H || op == TS_TEX_SET_V) {
                continue;
            }
        }
        for (i = 0ul; i < lanes && (vertex || op >= TS_TEX_SAMPLE); ++i) {
            if ((active & (1ul << i)) != 0ul &&
                !(vertex ? ts_run_vertex(&lane[i], code + at, at)
                         : ts_run_sample(&lane[i], code + at, at))) {
                return ts_fail(sim, at, lane[i].error);
            }
        }
        written[FIELD(code[at + 1ul], 0, 7)] = 1u;
    }
    return 1;
}

/* ---- Control flow -------------------------------------------------- */

static int ts_run_export(struct v9x_ts_sim *sim, v9x_u32 w0, v9x_u32 w1,
                         v9x_u32 at, v9x_u32 done[3])
{
    float value[4];
    v9x_u32 base = FIELD(w0, 0, 13);
    v9x_u32 type = FIELD(w0, 13, 2);
    v9x_u32 chan;

    if (FIELD(w0, 22, 10) != 0ul || FIELD(w1, 12, 9) != 0ul) {
        return ts_fail(sim, at, "export modifier not modelled");
    }
    if (type > 2ul || (type == 0ul) != (sim->stage == V9X_TS_SIM_PIXEL)) {
        return ts_fail(sim, at, "export type not this stage's");
    }
    if (done[type] != 0ul) {
        return ts_fail(sim, at, "export after its type's last");
    }
    /* The computed depth: x, and nothing in the stencil and mask places. */
    if (type == 0ul && base == 61ul) {
        if (FIELD(w1, 3, 9) != 0x1fful || FIELD(w1, 22, 8) != TS_CF_EXPORT ||
            sim->depth_exported != 0ul) {
            return ts_fail(sim, at, "depth export not modelled");
        }
        sim->depth_exported = 1ul;
        return ts_select(sim, FIELD(w0, 15, 7), FIELD(w1, 0, 3), at,
                         &sim->depth);
    }
    for (chan = 0ul; chan < 4ul; ++chan) {
        if (!ts_select(sim, FIELD(w0, 15, 7), FIELD(w1, chan * 3ul, 3), at,
                       &value[chan])) {
            return 0;
        }
    }
    if (type == 0ul && base == 0ul) {
        memcpy(sim->colour, value, sizeof(value));
        sim->colour_exported = 1ul;
    } else if (type == 1ul && base == 60ul) {
        memcpy(sim->pos, value, sizeof(value));
        sim->pos_exported = 1ul;
    } else if (type == 2ul && base < V9X_TS_SIM_PARAMS) {
        memcpy(sim->param[base], value, sizeof(value));
        sim->params_exported |= 1ul << base;
    } else {
        return ts_fail(sim, at, "export target not modelled");
    }
    if (FIELD(w1, 22, 8) == TS_CF_EXPORT_DONE) {
        done[type] = 1ul;
    }
    return 1;
}

/* The first dword past the control flow, or 0 where it has no end before
 * the first clause it names: the words from there are not control flow,
 * and one can look like an end. */
static v9x_u32 ts_cf_end(const v9x_u32 *code, v9x_u32 count)
{
    v9x_u32 limit = count;
    v9x_u32 addr;
    v9x_u32 inst;
    v9x_u32 at;

    for (at = 0ul; at + 1ul < limit; at += 2ul) {
        addr = limit;
        if (FIELD(code[at + 1ul], 29, 1) != 0ul) {
            addr = FIELD(code[at], 0, 22) * 2ul;
        } else {
            /* Bit 21 of an ALU clause's word is part of its count. */
            if (FIELD(code[at + 1ul], 21, 1) != 0ul) {
                return at + 2ul;
            }
            inst = FIELD(code[at + 1ul], 22, 8);
            if (inst == TS_CF_TC || inst == TS_CF_VC) {
                addr = FIELD(code[at], 0, 24) * 2ul;
            }
        }
        if (addr < limit) {
            limit = addr;
        }
    }
    return 0ul;
}

/*
 * The lanes' branch state: which run, the masks PUSH saved, and the loops.
 * A loop holds the lanes that came in and those that have broken out, which
 * no POP or ELSE brings back (AMD's manual, 3.6.4 and table 3.7).
 */
#define TS_STACK_MAX  64u
#define TS_LOOPS_MAX  8u
#define TS_CF_BUDGET  8000000ul     /* control flow instructions */

struct ts_loop {
    v9x_u32 entered;
    v9x_u32 broken;
    v9x_u32 depth;          /* the stack when it was entered */
    v9x_u32 start;
};

struct ts_flow {
    v9x_u32 active;
    v9x_u32 stack[TS_STACK_MAX];
    v9x_u32 depth;
    v9x_u32 pushes;         /* of the stack's, all but loops' */
    struct ts_loop loop[TS_LOOPS_MAX];
    v9x_u32 loops;
};

static v9x_u32 ts_broken(const struct ts_flow *flow)
{
    v9x_u32 broken = 0ul;
    v9x_u32 n;

    for (n = 0ul; n < flow->loops; ++n) {
        broken |= flow->loop[n].broken;
    }
    return broken;
}

/* One branch or loop instruction at at. *next is where to go on from. */
static int ts_run_flow(struct v9x_ts_sim *sim, struct ts_flow *flow,
                       v9x_u32 inst, v9x_u32 w0, v9x_u32 w1, v9x_u32 at,
                       v9x_u32 cf_end, v9x_u32 *next)
{
    struct ts_loop *loop = flow->loops != 0ul
                               ? &flow->loop[flow->loops - 1ul] : NULL;
    v9x_u32 target = FIELD(w0, 0, 24) * 2ul;
    v9x_u32 pops = FIELD(w1, 0, 3);

    if (FIELD(w0, 24, 8) != 0ul || FIELD(w1, 3, 18) != 0ul ||
        FIELD(w1, 30, 1) != 0ul) {
        return ts_fail(sim, at, "flow control field not modelled");
    }
    if (target >= cf_end) {
        return ts_fail(sim, at, "jump outside the control flow");
    }
    if (inst != TS_CF_POP && pops != 0ul) {
        return ts_fail(sim, at, "manual and Mesa disagree on this pop");
    }
    switch (inst) {
    case TS_CF_PUSH:
        if (flow->depth == TS_STACK_MAX || target != at + 2ul) {
            return ts_fail(sim, at, "PUSH");
        }
        flow->stack[flow->depth++] = flow->active;
        ++flow->pushes;
        break;
    case TS_CF_JUMP:
        if (flow->active == 0ul) {
            *next = target;
        }
        break;
    case TS_CF_ELSE:
        if (flow->depth == 0ul) {
            return ts_fail(sim, at, "ELSE with nothing pushed");
        }
        flow->active = flow->stack[flow->depth - 1ul] & ~flow->active &
                       ~ts_broken(flow);
        if (flow->active == 0ul) {
            *next = target;
        }
        break;
    case TS_CF_POP:
        if (pops != 1ul || flow->depth == 0ul ||
            (loop != NULL && flow->depth == loop->depth)) {
            return ts_fail(sim, at, "POP of what was not pushed");
        }
        flow->active = flow->stack[--flow->depth] & ~ts_broken(flow);
        --flow->pushes;
        break;
    case TS_CF_LOOP_START_DX10:
        if (flow->loops == TS_LOOPS_MAX) {
            return ts_fail(sim, at, "loops too deep");
        }
        loop = &flow->loop[flow->loops++];
        loop->entered = flow->active;
        loop->broken = 0ul;
        loop->depth = flow->depth;
        loop->start = at;
        break;
    case TS_CF_LOOP_BREAK:
        if (loop == NULL) {
            return ts_fail(sim, at, "break outside a loop");
        }
        loop->broken |= flow->active;
        flow->active = 0ul;
        if ((loop->entered & ~loop->broken) == 0ul) {
            flow->pushes -= flow->depth - loop->depth;
            flow->depth = loop->depth;
            *next = target;
        }
        break;
    default:
        if (loop == NULL || target != loop->start + 2ul ||
            flow->depth != loop->depth) {
            return ts_fail(sim, at, "LOOP_END does not match its start");
        }
        flow->active = loop->entered & ~loop->broken;
        if (flow->active != 0ul) {
            *next = target;
        } else {
            flow->active = loop->entered;
            --flow->loops;
        }
        break;
    }
    /* Mesa's callstack_update_max_depth, a loop a whole row of eight. */
    if ((flow->loops * 8ul + flow->pushes + 1ul + 3ul) / 4ul >
            sim->stack_entries && (flow->loops | flow->pushes) != 0ul) {
        return ts_fail(sim, at, "stack past the allocation");
    }
    return 1;
}

/* An ALU clause for each lane that runs. One whose last group was a predicate
 * leaves the lanes it did not hold for. */
static int ts_run_clause(struct v9x_ts_sim *lane, v9x_u32 lanes,
                         struct ts_flow *flow, const v9x_u32 *code,
                         v9x_u32 addr, v9x_u32 length,
                         const struct ts_kcache *kcache)
{
    v9x_u32 n;

    for (n = 0ul; n < lanes; ++n) {
        if ((flow->active & (1ul << n)) == 0ul) {
            continue;
        }
        lane[n].predicated = 0ul;
        if (!ts_run_alu(&lane[n], code, addr, addr + length * 2ul, kcache)) {
            lane[0].error = lane[n].error;
            lane[0].error_at = lane[n].error_at;
            return 0;
        }
        if (lane[n].predicated == 2ul) {
            flow->active &= ~(1ul << n);
        }
    }
    return 1;
}

static int ts_run_lanes(struct v9x_ts_sim *lane, v9x_u32 lanes,
                        const v9x_u32 *code, v9x_u32 count)
{
    struct v9x_ts_sim *sim = &lane[0];
    struct ts_flow flow;
    struct ts_kcache kcache[2];
    v9x_u32 done[4][3];
    v9x_u32 cf_end = ts_cf_end(code, count);
    v9x_u32 pending = 0ul;
    v9x_u32 budget = 0ul;
    v9x_u32 w0;
    v9x_u32 w1;
    v9x_u32 at;
    v9x_u32 next;
    v9x_u32 addr;
    v9x_u32 length;
    v9x_u32 inst;
    v9x_u32 n;

    memset(done, 0, sizeof(done));
    memset(&flow, 0, sizeof(flow));
    flow.active = (1ul << lanes) - 1ul;
    if (cf_end == 0ul) {
        return ts_fail(sim, 0ul, "no end of program");
    }
    for (at = 0ul; at < cf_end; at = next) {
        next = at + 2ul;
        if (++budget > TS_CF_BUDGET) {
            return ts_fail(sim, at, "runs too long");
        }
        w0 = code[at];
        w1 = code[at + 1ul];
        /* Without BARRIER an instruction may start before the clause
         * ahead of it has finished. */
        if (FIELD(w1, 31, 1) != 0ul) {
            pending = 0ul;
        } else if (pending != 0ul) {
            return ts_fail(sim, at, "no barrier after a clause");
        }
        if (FIELD(w1, 29, 1) != 0ul) {
            if (FIELD(w1, 26, 4) != TS_CF_ALU) {
                return ts_fail(sim, at, "ALU clause type not modelled");
            }
            addr = FIELD(w0, 0, 22) * 2ul;
            length = FIELD(w1, 18, 7) + 1ul;
            kcache[0].buffer = FIELD(w0, 22, 4);
            kcache[0].lines = FIELD(w0, 30, 2);
            kcache[0].line = FIELD(w1, 2, 8);
            kcache[1].buffer = FIELD(w0, 26, 4);
            kcache[1].lines = FIELD(w1, 0, 2);
            kcache[1].line = FIELD(w1, 10, 8);
            if (kcache[0].lines > 2ul || kcache[1].lines > 2ul) {
                return ts_fail(sim, at, "constant lock not modelled");
            }
            if (addr < cf_end || addr + length * 2ul > count) {
                return ts_fail(sim, at, "clause outside the program");
            }
            if (!ts_run_clause(lane, lanes, &flow, code, addr, length,
                               kcache)) {
                return 0;
            }
            pending = 1ul;
            continue;
        }
        inst = FIELD(w1, 22, 8);
        if (inst == TS_CF_TC || inst == TS_CF_VC) {
            addr = FIELD(w0, 0, 24) * 2ul;
            length = FIELD(w1, 10, 6) + 1ul;
            if (addr < cf_end || addr + length * 4ul > count) {
                return ts_fail(sim, at, "clause outside the program");
            }
            if (!ts_run_fetches(lane, lanes, flow.active, code, addr, length,
                                inst == TS_CF_VC)) {
                return 0;
            }
            pending = 1ul;
        } else if (inst == TS_CF_EXPORT || inst == TS_CF_EXPORT_DONE) {
            if (flow.active != (1ul << lanes) - 1ul) {
                return ts_fail(sim, at, "export under a branch");
            }
            for (n = 0ul; n < lanes; ++n) {
                if (!ts_run_export(&lane[n], w0, w1, at, done[n])) {
                    sim->error = lane[n].error;
                    sim->error_at = lane[n].error_at;
                    return 0;
                }
            }
        } else if ((inst >= TS_CF_LOOP_END && inst <= TS_CF_LOOP_START_DX10) ||
                   (inst >= TS_CF_LOOP_BREAK && inst <= TS_CF_PUSH) ||
                   inst == TS_CF_ELSE || inst == TS_CF_POP) {
            if (!ts_run_flow(sim, &flow, inst, w0, w1, at, cf_end, &next)) {
                return 0;
            }
        } else {
            return ts_fail(sim, at, "control flow not modelled");
        }
    }
    if (flow.depth != 0ul || flow.loops != 0ul) {
        return ts_fail(sim, cf_end - 2ul, "ends inside a branch or loop");
    }
    /* A shader cut short before its export never finished on Trinity
     * (docs\decisions\2026-11-03-trinity-hal-direct3d-hang.md). */
    if (sim->stage == V9X_TS_SIM_PIXEL ? done[0][0] == 0ul
                                       : done[0][1] == 0ul ||
                                             done[0][2] == 0ul) {
        return ts_fail(sim, cf_end - 2ul, "no last export");
    }
    return 1;
}

int v9x_ts_sim_run(struct v9x_ts_sim *sim, const v9x_u32 *code,
                   v9x_u32 count)
{
    return ts_run_lanes(sim, 1ul, code, count);
}

int v9x_ts_sim_run_quad(struct v9x_ts_sim lane[4], const v9x_u32 *code,
                        v9x_u32 count)
{
    return ts_run_lanes(lane, 4ul, code, count);
}
