/*
 * A host model of the Haswell EU, for the subset the vertex kernels use
 * (src\chipsets\intel\hsw_vs.c). Host tests only.
 *
 * It decodes each instruction with v9x_intel_hsw_eu_decode and executes it
 * as this tree reads the ISA: Align16 SIMD4x2 (vertex v in channels 4v to
 * 4v + 3, a source's vec4 at subnr + v * vstride elements, swizzled), and
 * Align1 for the URB header's MOV and OR. Math is IEEE double rounded to
 * float, POW as exp(y log x); the EU's own precision is not modelled, and
 * agreement here shows the program's logic, not the hardware's numbers.
 *
 * Supported: MOV, OR, ADD, MUL, FRC, DP3, DP4, SEL (by predicate or condition),
 * CMP into the flags, MATH INV/RSQ/SQRT/EXP/LOG/POW/SIN/COS, and a URB SEND, which
 * is captured; EOT ends the run. Anything else stops the run as an error.
 * A MOV from a float into an integer register converts toward zero. The
 * address register a0 may be written (Align1, word type) and a source read
 * through it, VxH: channel n from the byte a0.(subnr + n) + imm.
 *
 * For the pixel kernels (src\chipsets\intel\hsw_ps11.c), Align1 SIMD8 as
 * well: PLN against the barycentrics in the register pair src1 names; a
 * sampler SEND, its parameters one register per coordinate, answered per
 * channel by the test's sample callback into four response registers; and
 * a render target write (data port render cache), whose payload is
 * captured as the URB's is, and whose enabled channels - all eight, or the
 * predicate's - are kept in rt_mask, so a kill is seen.
 */
#ifndef VELOCITY9X_TEST_HSW_EU_SIM_H
#define VELOCITY9X_TEST_HSW_EU_SIM_H

#include "velocity9x/types.h"

#define V9X_HSW_SIM_GRFS 128u

/* A sampler answer: the coordinates of one channel (count of them, as the
 * message carried) for sampler and binding table entry bti, into rgba. */
typedef void (*v9x_hsw_sim_sample_fn)(void *user, v9x_u32 sampler,
                                      v9x_u32 bti, v9x_u32 count,
                                      const float *coords, float rgba[4]);

struct v9x_hsw_sim {
    v9x_u32 grf[V9X_HSW_SIM_GRFS][8];
    v9x_u32 flag[4];            /* f0.0, f0.1, f1.0, f1.1: 16 bits each */
    v9x_u32 message[16][8];     /* the URB write's payload, header first */
    v9x_u32 message_length;
    /* The VUE the URB writes built, a 128-bit slot of each vertex a row,
     * as their global offsets (13:3, in pairs of slots) place them. */
    v9x_u32 urb[32][8];
    v9x_u32 urb_slots;
    v9x_u32 executed;
    int ended;                  /* an EOT send ran */
    int error;                  /* an instruction outside the subset */
    v9x_hsw_sim_sample_fn sample;   /* null: a sampler send is an error */
    void *sample_user;
    v9x_u32 rt_mask;            /* channels the render target write took */
    v9x_u32 samples;            /* sampler sends run                     */
    v9x_u32 sample_type;        /* the send's message type (16:12), set  */
                                /* before each sample callback           */
    /* Flow control (H5b of docs\plans\haswell-ps20-ps30-pixel-shaders.md):
     * the enabled channels, and the IF and loop frames open. */
    v9x_u32 mask;
    v9x_u32 depth;
    struct v9x_hsw_sim_frame {
        v9x_u32 loop;           /* 1 a loop, 0 an IF                     */
        v9x_u32 parent;         /* the channels enabled at entry         */
        v9x_u32 taken;          /* IF: the channels that took it         */
        v9x_u32 broken;         /* loop: the channels that broke         */
        v9x_u32 cont;           /* loop: the channels that continued     */
    } frame[32];
    v9x_u32 jumps;              /* jumps taken, for the tests            */
    /* The address register's eight 16-bit subregisters (the vertex
     * shaders' c[a0.x + n], V9X_HSW_EU_FILE_GRF_IND). */
    v9x_u32 a0[8];
};

/* Run from the first word until EOT, an error, or `dwords` run out.
 * Returns 1 for a clean EOT. */
int v9x_hsw_sim_run(struct v9x_hsw_sim *sim, const v9x_u32 *words,
                    v9x_u32 dwords);

float v9x_hsw_sim_float(v9x_u32 bits);
v9x_u32 v9x_hsw_sim_bits(float value);

#endif
