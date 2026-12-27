#include <stdio.h>
#include <string.h>

#include "velocity9x/ga102_gr.h"

/*
 * The RTX 3080's graphics set-up lists (src\chipsets\nvidia\ga102\
 * ga102_gr.c). The maps and the sums of the writes were printed by
 * nouveau's own functions, compiled unchanged, for the same units and the
 * same starting registers (docs\decisions\2026-12-27-ga102-3d-setup-probe.md).
 * They show that we do what nouveau does, not that the card accepts it.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

struct unit_case {
    v9x_u32 gpcs;
    v9x_u32 tpcs[V9X_GA102_MAX_GPCS];
    v9x_u32 total;
    v9x_u32 row_offset;
    const char *tiles;       /* one digit a tile */
    const char *shaders;     /* GPC and TPC, a digit each */
    v9x_u32 init_count;
    v9x_u32 init_sum;
    v9x_u32 state_count;
    v9x_u32 state_sum;
};

static const struct unit_case unit_cases[4] = {
    /* What this card is thought to have. */
    { 6ul, { 6ul, 6ul, 6ul, 6ul, 5ul, 5ul, 0ul }, 34ul, 3ul,
      "0123450123450123450123450123501234",
      "0010203040500111213141510212223242520313233343530414243405152535"
      "4454",
      454ul, 0x968f8e4dul, 209ul, 0xf95ccd5cul },
    /* Every unit the chip has. */
    { 7ul, { 6ul, 6ul, 6ul, 6ul, 6ul, 6ul, 6ul }, 42ul, 5ul,
      "012345601234560123456012345601234560123456",
      "0010203040506001112131415161021222324252620313233343536304142434"
      "44546405152535455565",
      540ul, 0x430d0af9ul, 235ul, 0x30cd1395ul },
    { 3ul, { 4ul, 2ul, 1ul, 0ul, 0ul, 0ul, 0ul }, 7ul, 1ul,
      "0012020", "00011002031120",
      165ul, 0x1ad83544ul, 110ul, 0xbc72338ful },
    { 6ul, { 4ul, 4ul, 4ul, 4ul, 4ul, 4ul, 0ul }, 24ul, 5ul,
      "012345345012012345345012",
      "001020304050011121314151021222324252031323334353",
      361ul, 0x2e04bcbeul, 199ul, 0x7b37eb4cul }
};

/* TPC n is behind PPC n modulo 3. */
static void read_of(const struct unit_case *units,
                    struct v9x_ga102_gr_read *read)
{
    v9x_u32 gpc;
    v9x_u32 tpc;

    memset(read, 0, sizeof *read);
    read->gpcs = units->gpcs;
    for (gpc = 0ul; gpc < units->gpcs; ++gpc) {
        read->tpcs[gpc] = units->tpcs[gpc];
        for (tpc = 0ul; tpc < units->tpcs[gpc]; ++tpc) {
            read->masks[gpc][tpc % 3ul] |= 1ul << tpc;
        }
        /* The register's starting value, below. */
        read->pes[gpc] = V9X_GA102_GPC(gpc, V9X_GA102_GPC_PES) *
                         0x9e3779b1ul;
    }
}

/* ---- A register file: what was written, else a value of the address. ---- */

static v9x_u32 regs[1024][2];
static v9x_u32 reg_count;
static v9x_u32 event_count;
static v9x_u32 event_sum;

static v9x_u32 reg_read(v9x_u32 address)
{
    v9x_u32 index;

    for (index = 0ul; index < reg_count; ++index) {
        if (regs[index][0] == address) {
            return regs[index][1];
        }
    }
    return address * 0x9e3779b1ul;
}

static void reg_write(v9x_u32 address, v9x_u32 value)
{
    v9x_u32 index;

    for (index = 0ul; index < reg_count; ++index) {
        if (regs[index][0] == address) {
            regs[index][1] = value;
            return;
        }
    }
    if (reg_count < 1024ul) {
        regs[reg_count][0] = address;
        regs[reg_count++][1] = value;
    }
}

static void event(v9x_u32 kind, v9x_u32 address, v9x_u32 value)
{
    event_sum = (event_sum ^ kind) * 16777619ul;
    event_sum = (event_sum ^ address) * 16777619ul;
    event_sum = (event_sum ^ value) * 16777619ul;
    ++event_count;
}

static void play_start(void)
{
    reg_count = 0ul;
    event_count = 0ul;
    event_sum = 2166136261ul;
}

static void play(const struct v9x_ga102_steps *list)
{
    const struct v9x_ga102_step *step;
    v9x_u32 index;
    v9x_u32 value;

    CHECK(!list->overflow);
    for (index = 0ul; index < list->count; ++index) {
        step = &list->steps[index];
        if (step->op == V9X_GA102_STEP_IDLE ||
            step->op == V9X_GA102_STEP_READY) {
            event(step->op, 0ul, 0ul);
            continue;
        }
        value = step->value;
        if (step->op == V9X_GA102_STEP_MASK) {
            value |= reg_read(step->address) & ~step->mask;
        } else if (step->op == V9X_GA102_STEP_COPY) {
            value |= reg_read(step->mask);
        } else {
            CHECK(step->op == V9X_GA102_STEP_WRITE);
        }
        reg_write(step->address, value);
        event(1ul, step->address, value);
    }
}

static struct v9x_ga102_step steps[V9X_GA102_INIT_MAX_STEPS];
static struct v9x_ga102_gr gr;

static void test_units(void)
{
    static const struct v9x_ga102_buffers buffers = {
        0x100000ul, 0x200000ul, 0x300000ul, 0x400000ul
    };
    const struct unit_case *units;
    struct v9x_ga102_gr_read read;
    struct v9x_ga102_steps list;
    v9x_u32 at;
    v9x_u32 index;
    v9x_u32 limit;

    for (at = 0ul; at < 4ul; ++at) {
        units = &unit_cases[at];
        read_of(units, &read);
        CHECK(v9x_ga102_gr_units(&read, &gr) == V9X_STATUS_OK);
        CHECK(gr.total == units->total);
        CHECK(gr.row_offset == units->row_offset);
        CHECK(strlen(units->tiles) == units->total);
        CHECK(strlen(units->shaders) == units->total * 2u);
        for (index = 0ul; index < units->total; ++index) {
            CHECK(gr.tile[index] == (v9x_u32)(units->tiles[index] - '0'));
            CHECK(gr.sm_gpc[index] ==
                  (v9x_u32)(units->shaders[index * 2ul] - '0'));
            CHECK(gr.sm_tpc[index] ==
                  (v9x_u32)(units->shaders[index * 2ul + 1ul] - '0'));
        }

        play_start();
        v9x_ga102_steps_init(&list, steps, V9X_GA102_INIT_MAX_STEPS);
        v9x_ga102_gr_init_steps(&gr, &list);
        play(&list);
        CHECK(event_count == units->init_count);
        CHECK(event_sum == units->init_sum);

        play_start();
        limit = reg_read(V9X_GA102_GR_IDLE_LIMIT);
        v9x_ga102_steps_init(&list, steps, V9X_GA102_STATE_MAX_STEPS);
        CHECK(v9x_ga102_gr_state_begin(&gr, &buffers, &list) ==
              V9X_STATUS_OK);
        v9x_ga102_gr_state_end(limit, &list);
        play(&list);
        CHECK(event_count == units->state_count);
        CHECK(event_sum == units->state_sum);
        CHECK(reg_read(V9X_GA102_GR_IDLE_LIMIT) == limit);
    }
}

/* The middle PPC switched off: nouveau's own code does not handle it, so
 * this is by hand. TPCs 0 and 1 sit behind PPC 0, 2 and 3 behind PPC 2. */
static void test_gap(void)
{
    struct v9x_ga102_gr_read read;
    struct v9x_ga102_steps list;
    v9x_u32 index;
    v9x_u32 seen = 0ul;

    memset(&read, 0, sizeof read);
    read.gpcs = 1ul;
    read.tpcs[0] = 4ul;
    read.masks[0][0] = 0x3ul;
    read.masks[0][2] = 0xcul;
    CHECK(v9x_ga102_gr_units(&read, &gr) == V9X_STATUS_OK);
    CHECK(gr.ppcs == 2ul && gr.fewest == 2ul);
    CHECK(gr.units.tpcs[0][0] == 2ul && gr.units.tpcs[0][1] == 0ul &&
          gr.units.tpcs[0][2] == 2ul);
    v9x_ga102_steps_init(&list, steps, V9X_GA102_INIT_MAX_STEPS);
    v9x_ga102_gr_init_steps(&gr, &list);
    for (index = 0ul; index < list.count; ++index) {
        /* No PPC 1; and four TPCs in the four first places. */
        CHECK(steps[index].address != 0x503238ul);
        if (steps[index].address >= 0x500c10ul &&
            steps[index].address < 0x500c20ul) {
            seen |= 1ul << ((steps[index].address - 0x500c10ul) / 4ul);
        }
    }
    CHECK(seen == 0xful);
}

static void test_refused(void)
{
    struct v9x_ga102_gr_read good;
    struct v9x_ga102_gr_read read;

    read_of(&unit_cases[0], &good);
    read = good;
    read.gpcs = 0ul;
    CHECK(v9x_ga102_gr_units(&read, &gr) == V9X_STATUS_INVALID_ARGUMENT);
    read.gpcs = 8ul;
    CHECK(v9x_ga102_gr_units(&read, &gr) == V9X_STATUS_INVALID_ARGUMENT);
    read = good;
    read.tpcs[2] = 0ul;
    CHECK(v9x_ga102_gr_units(&read, &gr) == V9X_STATUS_INVALID_ARGUMENT);
    /* The bus's own word for a register that does not answer. */
    read.tpcs[2] = 0xbadf5040ul;
    CHECK(v9x_ga102_gr_units(&read, &gr) == V9X_STATUS_INVALID_ARGUMENT);
    /* A TPC behind two PPCs, one behind none, three behind one. */
    read = good;
    read.masks[1][1] |= 1ul;
    CHECK(v9x_ga102_gr_units(&read, &gr) == V9X_STATUS_INVALID_ARGUMENT);
    read = good;
    read.masks[1][1] = 0ul;
    CHECK(v9x_ga102_gr_units(&read, &gr) == V9X_STATUS_INVALID_ARGUMENT);
    read = good;
    read.tpcs[0] = 3ul;
    read.masks[0][0] = 7ul;
    read.masks[0][1] = 0ul;
    read.masks[0][2] = 0ul;
    CHECK(v9x_ga102_gr_units(&read, &gr) == V9X_STATUS_INVALID_ARGUMENT);
}

/* Plays list id in pieces of room steps. */
static v9x_u32 pieces(v9x_u32 id, const v9x_u32 *words, v9x_u32 entries,
                      v9x_u32 room)
{
    struct v9x_ga102_net_cursor cursor;
    struct v9x_ga102_steps list;
    v9x_u32 runs = 0ul;

    memset(&cursor, 0, sizeof cursor);
    play_start();
    for (;;) {
        v9x_ga102_steps_init(&list, steps, room);
        if (!v9x_ga102_net_steps(id, words, entries, &cursor, &list)) {
            return runs;
        }
        play(&list);
        ++runs;
        CHECK(runs < 1000ul);
        if (runs >= 1000ul) {
            return runs;
        }
    }
}

static void test_net_lists(void)
{
    static const v9x_u32 bundles[8] = {
        0x0001ul, 5ul, 0x0002ul, 5ul, 0xe100ul, 6ul, 0x0003ul, 0ul
    };
    static const v9x_u32 wide[6] = {
        0x0010ul, 1ul, 2ul, 0x0011ul, 0ul, 2ul
    };
    static const v9x_u32 methods[6] = {
        0x0040c797ul, 0ul, 0x0041c797ul, 0ul, 0x0040902dul, 9ul
    };
    static const v9x_u32 state[6] = {
        0x404014ul, 0ul, 7ul, 0x404018ul, 0ul, 8ul
    };
    struct v9x_ga102_net_cursor cursor;
    struct v9x_ga102_steps list;
    v9x_u32 sum;

    /* On; 5, 1, ready; 2, ready; 6, E100, idle, ready; 0, 3, ready; off. */
    memset(&cursor, 0, sizeof cursor);
    v9x_ga102_steps_init(&list, steps, 64ul);
    CHECK(v9x_ga102_net_steps(V9X_GA102_NET_BUNDLES, bundles, 4ul, &cursor,
                              &list));
    CHECK(list.count == 14ul && cursor.done);
    CHECK(steps[0].address == 0x400208ul && steps[0].value == 0x80000000ul);
    CHECK(steps[1].address == 0x400204ul && steps[1].value == 5ul);
    CHECK(steps[2].address == 0x400200ul && steps[2].value == 1ul);
    CHECK(steps[3].op == V9X_GA102_STEP_READY);
    CHECK(steps[4].address == 0x400200ul && steps[4].value == 2ul);
    CHECK(steps[7].value == 0xe100ul);
    CHECK(steps[8].op == V9X_GA102_STEP_IDLE);
    CHECK(steps[9].op == V9X_GA102_STEP_READY);
    CHECK(steps[10].address == 0x400204ul && steps[10].value == 0ul);
    CHECK(steps[13].address == 0x400208ul && steps[13].value == 0ul);
    CHECK(!v9x_ga102_net_steps(V9X_GA102_NET_BUNDLES, bundles, 4ul, &cursor,
                               &list));

    /* The same in any pieces. */
    pieces(V9X_GA102_NET_BUNDLES, bundles, 4ul, 64ul);
    sum = event_sum;
    CHECK(event_count == 14ul);
    CHECK(pieces(V9X_GA102_NET_BUNDLES, bundles, 4ul, 8ul) > 1ul);
    CHECK(event_sum == sum);

    /* 64 of each but the idle one: on, 3 data, 193 bundles and their
     * waits, one idle wait, off. */
    pieces(V9X_GA102_NET_BUNDLES_VEID, bundles, 4ul, 100ul);
    CHECK(event_count == 1ul + 3ul + 193ul * 2ul + 1ul + 1ul);
    CHECK(reg_read(0x400200ul) == 0x03f00003ul);

    /* The high word alone changes: both are sent again. */
    pieces(V9X_GA102_NET_BUNDLES_64, wide, 2ul, 64ul);
    CHECK(event_count == 10ul);
    CHECK(reg_read(0x40020cul) == 0ul && reg_read(0x400204ul) == 2ul);

    pieces(V9X_GA102_NET_METHODS, methods, 3ul, 64ul);
    CHECK(event_count == 5ul);
    CHECK(reg_read(0x40448cul) == 9ul);
    CHECK(reg_read(0x404488ul) == 0x8040902dul);

    pieces(V9X_GA102_NET_STATE, state, 2ul, 64ul);
    CHECK(event_count == 2ul);
    CHECK(reg_read(0x404014ul) == 7ul && reg_read(0x404018ul) == 8ul);

    CHECK(pieces(36ul, bundles, 4ul, 64ul) == 0ul);
    CHECK(pieces(V9X_GA102_NET_BUNDLES, bundles, 0ul, 64ul) == 0ul);
}

unsigned int v9x_run_ga102_gr_tests(void)
{
    struct v9x_ga102_steps list;
    struct v9x_ga102_gr_read read;

    failures = 0u;
    test_units();
    test_gap();
    test_refused();
    test_net_lists();

    /* A list too short says so and writes nothing past its end. */
    read_of(&unit_cases[0], &read);
    CHECK(v9x_ga102_gr_units(&read, &gr) == V9X_STATUS_OK);
    memset(&steps[10], 0x5a, sizeof steps[10]);
    v9x_ga102_steps_init(&list, steps, 10ul);
    v9x_ga102_gr_init_steps(&gr, &list);
    CHECK(list.overflow && list.count == 10ul &&
          steps[10].op == 0x5a5a5a5aul);
    return failures;
}
