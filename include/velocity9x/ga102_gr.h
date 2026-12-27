/*
 * GA102 (GeForce RTX 3080) graphics engine set-up, as ordered lists of
 * register steps: what follows NVIDIA's register lists before the engine's
 * processors start, and the first drawing state after. Pure policy, integer
 * only, no I/O. Step 1 of docs\plans\nvidia-ga102-3d.md.
 *
 * The steps are Linux nouveau's (nvkm/engine/gr/gf100.c gf100_gr_init and
 * gf100_gr_icmd, ga102.c, tu102.c, gv100.c, gm200.c and their ctx*.c files,
 * MIT-licensed, read 2026-12-27). Its zero-bandwidth-clear tables
 * (gf100_gr_zbc_init) are left out: only compressed surfaces use them, and
 * we have none.
 */
#ifndef VELOCITY9X_GA102_GR_H
#define VELOCITY9X_GA102_GR_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/ga102_3d.h"

/* ---- The units. ---- */

#define V9X_GA102_TPCS_PER_GPC       6ul
#define V9X_GA102_MAX_TPCS           (V9X_GA102_MAX_GPCS * \
                                      V9X_GA102_TPCS_PER_GPC)

/* Where the counts are read: 409604h's low five bits, then in each GPC. */
#define V9X_GA102_GR_GPCS            0x409604ul
#define V9X_GA102_GR_GPCS_MASK       0x0000001ful
#define V9X_GA102_GPC(gpc, offset) \
    (0x500000ul + (gpc) * 0x8000ul + (offset))
#define V9X_GA102_GPC_TPCS           0x2608ul
#define V9X_GA102_GPC_PPC_MASK       0x0c30ul   /* one register a PPC */
#define V9X_GA102_GPC_PES            0x0c50ul
#define V9X_GA102_GPC_PES_MASK       0x0000000ful

/* The counts as the card gives them. */
struct v9x_ga102_gr_read {
    v9x_u32 gpcs;
    v9x_u32 tpcs[V9X_GA102_MAX_GPCS];
    v9x_u32 masks[V9X_GA102_MAX_GPCS][V9X_GA102_PPCS_PER_GPC];
    v9x_u32 pes[V9X_GA102_MAX_GPCS];
};

struct v9x_ga102_gr {
    struct v9x_ga102_gr_read read;
    struct v9x_ga102_units units;      /* for ga102_3d.h's buffers */
    v9x_u32 total;                     /* TPCs */
    v9x_u32 ppcs;
    v9x_u32 fewest;                    /* TPCs behind any one PPC */
    /* Which GPC draws each screen tile, and the shift from row to row. */
    v9x_u32 tile[V9X_GA102_MAX_TPCS];
    v9x_u32 row_offset;
    /* The TPC each shader number stands for. */
    v9x_u32 sm_gpc[V9X_GA102_MAX_TPCS];
    v9x_u32 sm_tpc[V9X_GA102_MAX_TPCS];
};

/* Works out the maps. V9X_STATUS_INVALID_ARGUMENT when the counts disagree
 * with each other or are not a GA102's; the engine is then left alone. */
v9x_status v9x_ga102_gr_units(const struct v9x_ga102_gr_read *read,
                              struct v9x_ga102_gr *gr);

/* ---- The steps. ---- */

#define V9X_GA102_STEP_WRITE         1ul  /* address = value */
#define V9X_GA102_STEP_MASK          2ul  /* bits of address under mask */
#define V9X_GA102_STEP_COPY          3ul  /* address = [mask] | value */
#define V9X_GA102_STEP_IDLE          4ul  /* until the engine is idle */
#define V9X_GA102_STEP_READY         5ul  /* until a bundle is taken */

/* What the two waits look at: the bit clear. */
#define V9X_GA102_GR_STATUS          0x400700ul
#define V9X_GA102_GR_STATUS_BUNDLE   0x00000004ul
#define V9X_GA102_GR_BUSY            0x40060cul
#define V9X_GA102_GR_BUSY_BIT        0x00000001ul

struct v9x_ga102_step {
    v9x_u32 op;
    v9x_u32 address;
    v9x_u32 mask;
    v9x_u32 value;
};

struct v9x_ga102_steps {
    struct v9x_ga102_step *steps;
    v9x_u32 max;
    v9x_u32 count;
    /* Set by a step past max; the list is then unusable. */
    v9x_u32 overflow;
};

#define V9X_GA102_INIT_MAX_STEPS     640ul
#define V9X_GA102_STATE_MAX_STEPS    320ul

void v9x_ga102_steps_init(struct v9x_ga102_steps *list,
                          struct v9x_ga102_step *steps, v9x_u32 max);

/* After lists 48 to 51 and an idle wait, before the processors start. */
void v9x_ga102_gr_init_steps(const struct v9x_ga102_gr *gr,
                             struct v9x_ga102_steps *list);

/* Between the register list (5) and the first bundle list (4). The engine's
 * idle limit, 404154h, must be read before and given to _state_end. */
#define V9X_GA102_GR_IDLE_LIMIT      0x404154ul
v9x_status v9x_ga102_gr_state_begin(const struct v9x_ga102_gr *gr,
                                    const struct v9x_ga102_buffers *buffers,
                                    struct v9x_ga102_steps *list);
/* Between the last bundle list and the methods (7). */
void v9x_ga102_gr_state_end(v9x_u32 idle_limit,
                            struct v9x_ga102_steps *list);

/* ---- NVIDIA's lists, from gr/NET_img. ---- */

#define V9X_GA102_NET_BUNDLES        4ul
#define V9X_GA102_NET_STATE          5ul
#define V9X_GA102_NET_METHODS        7ul
#define V9X_GA102_NET_BUNDLES_VEID   28ul
#define V9X_GA102_NET_BUNDLES_64     34ul

/* Dwords in one entry of a list, 0 for a list not named above. */
v9x_u32 v9x_ga102_net_entry(v9x_u32 id);

/* A place in a list; all zero to start. */
struct v9x_ga102_net_cursor {
    v9x_u32 entry;
    v9x_u32 repeat;
    v9x_u32 low;             /* the data last sent */
    v9x_u32 high;
    v9x_u32 done;
};

/* The most steps one entry's turn takes. */
#define V9X_GA102_NET_MIN_ROOM       8ul

/*
 * Adds as much of list id as list has room for, and moves the cursor.
 * False once nothing is left. words is the region's content, entries its
 * length in entries.
 */
v9x_u16 v9x_ga102_net_steps(v9x_u32 id, const v9x_u32 *words,
                            v9x_u32 entries,
                            struct v9x_ga102_net_cursor *cursor,
                            struct v9x_ga102_steps *list);

#endif
