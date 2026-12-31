/*
 * A model of the TeraScale shader core as Evergreen encodes it: step 1 of
 * docs\plans\ati-terascale-ps11.md. It decodes the words eg_shader.c emits
 * and runs one vertex or one pixel through them.
 *
 * It also refuses what the hardware does not allow, or what it would do
 * something undefined with: a register read port used twice in a cycle,
 * more constants than a group can fetch, a group with no end, slots out of
 * order, a clause that is misaligned or too long, a fetch that depends on
 * another in its clause, a register read before it is written or past the
 * number the draw allocates, a program with no last export. The rules are
 * Mesa's r600_asm.c (check_vector, check_scalar, reserve_cfile,
 * assign_alu_units, r600_bytecode_add_tex), field layouts its eg_sq.h; both
 * agree with AMD's Evergreen instruction set manual (sections 4.7.9 and 10).
 * What the model does not know, it refuses too.
 *
 * What it cannot show is the hardware disagreeing with Mesa; step 3's
 * probe is for that. R6xx words and VLIW4 (Trinity) are not modelled yet.
 */
#ifndef V9X_TEST_TS_SIM_H
#define V9X_TEST_TS_SIM_H

#include "velocity9x/types.h"

#define V9X_TS_SIM_GPRS      128ul
#define V9X_TS_SIM_PARAMS    32ul
#define V9X_TS_SIM_BUFFERS   16ul
#define V9X_TS_SIM_STREAMS   17ul

#define V9X_TS_SIM_VERTEX    0ul
#define V9X_TS_SIM_PIXEL     1ul

/* A texture lookup: the resource and sampler unit, the four coordinates
 * as the instruction picks them, bit c of normalised for coordinate c;
 * rgba out, before the destination swizzle. */
typedef void (*v9x_ts_sim_sample_fn)(void *user, v9x_u32 unit,
                                     v9x_u32 normalised,
                                     const float coords[4], float rgba[4]);

struct v9x_ts_sim {
    v9x_u32 stage;          /* V9X_TS_SIM_VERTEX or _PIXEL               */
    v9x_u32 gprs;           /* registers the draw allocates              */
    float r[V9X_TS_SIM_GPRS][4];
    v9x_u8 state[V9X_TS_SIM_GPRS][4];   /* unwritten, a value, or i or j */

    /* A pixel's inputs: what INTERP yields for each parameter (the model
     * does not interpolate), and how many the draw has. */
    float param_in[V9X_TS_SIM_PARAMS][4];
    v9x_u32 params_in;
    /* A vertex's: the bytes of vertex buffer 0's one record. */
    const v9x_u8 *vertex;
    v9x_u32 vertex_bytes;
    /* Or, where vertex is null, vertex buffers of records stride apart. One
     * that forgives gives zeros past its end, as the hardware does; past
     * another's the model stops. */
    struct {
        const v9x_u8 *data;
        v9x_u32 bytes;
        v9x_u32 stride;
        v9x_u32 forgives;
    } stream[V9X_TS_SIM_STREAMS];
    /* Constant buffers, in four-float constants. */
    const float *constants[V9X_TS_SIM_BUFFERS];
    v9x_u32 constant_count[V9X_TS_SIM_BUFFERS];
    v9x_ts_sim_sample_fn sample;
    v9x_u32 biased;         /* while sample runs: w is a level, or a  */
                            /* level's bias                           */
    v9x_u32 graded;         /* and gradients are the lookup's own      */
    float gradients[2][4];  /* the last SET_GRADIENTS_H and _V         */
    v9x_u32 gradients_set;
    v9x_u32 predicated;     /* this clause: 1 the predicate held, 2 not */
    v9x_u32 stack_entries;  /* the stack the draw allocates            */
    void *user;

    /* Results. */
    float colour[4];
    v9x_u32 colour_exported;
    float depth;
    v9x_u32 depth_exported;
    float pos[4];
    v9x_u32 pos_exported;
    float param[V9X_TS_SIM_PARAMS][4];
    v9x_u32 params_exported;    /* bit n: parameter n */
    v9x_u32 killed;
    v9x_u32 groups;             /* ALU groups run */
    v9x_u32 error_at;           /* the dword that stopped the model */
    const char *error;
};

/* Clear sim for a stage: a pixel starts with its barycentrics in R0.xy, a
 * vertex with its index in R0.x. The caller then fills the inputs. */
void v9x_ts_sim_reset(struct v9x_ts_sim *sim, v9x_u32 stage, v9x_u32 gprs);

/* Run code to its end of program. 1 when it ended there with its exports
 * complete, else 0 with error and error_at set. */
int v9x_ts_sim_run(struct v9x_ts_sim *sim, const v9x_u32 *code,
                   v9x_u32 count);
/* The same for a quad's four pixels together, (0, 0) (1, 0) (0, 1) (1, 1),
 * which branches may part and gradients need. An error is in lane[0]. */
int v9x_ts_sim_run_quad(struct v9x_ts_sim lane[4], const v9x_u32 *code,
                        v9x_u32 count);

#endif
