/*
 * A model of the GCN 3 instructions vi_shader.c, vi_ps11.c and vi_ps20.c
 * emit, so pixel shaders can be run on the host: step 1 of
 * docs\plans\ati-gcn-ps11.md, and step 3b of
 * docs\plans\directx9c-shader-model-3.md. It runs one pixel (lane 0) or
 * one quad (lanes 0-3: (x, y), (x + 1, y), (x, y + 1), (x + 1, y + 1), the
 * order the reference interpreter's quad has), each lane under EXEC, with
 * the scalar branches structured flow control is built from. What each
 * instruction does is the GCN 3 ISA guide's, cross-checked against Mesa
 * (aco, ac_llvm_build.c) where noted in gcn_sim.c. GCN 1 and 2 words are
 * not run: those are the GCN 3 words rewritten by cik_shader.c, which its
 * own test holds to LLVM's bytes.
 */
#ifndef V9X_TEST_GCN_SIM_H
#define V9X_TEST_GCN_SIM_H

#include "velocity9x/types.h"

#define V9X_GCN_SIM_VGPRS   256ul
#define V9X_GCN_SIM_SGPRS   104ul
#define V9X_GCN_SIM_ATTRS   32ul
#define V9X_GCN_SIM_MEMORY  256ul
#define V9X_GCN_SIM_LANES   4ul
#define V9X_GCN_SIM_ADDRESS 8ul
/* Words run before a program counts as runaway: a ps_3_0 of 512 slots
 * lowers to some 10,000 words, and loops run them again. The PS 3.0
 * claim allows 65535 instructions executed, each some words with its
 * flow control: V9XD9's Sm3Limits loops 28561 times and ran past the
 * former 262,144. */
#define V9X_GCN_SIM_STEPS   4194304ul

/* An image_sample for one lane (sim->lane): the T# and S# (eight and
 * four dwords as the SGPRs hold them), that lane's four VGPRs from vaddr
 * as floats, the dmask; rgba out. sim->address holds every lane's. */
typedef void (*v9x_gcn_sim_sample_fn)(const v9x_u32 *t_sharp,
                                      const v9x_u32 *s_sharp,
                                      const float *address, v9x_u32 dmask,
                                      float rgba[4]);

struct v9x_gcn_sim {
    v9x_u32 lanes;          /* 1 (a pixel, the reset) or 4 (a quad)   */
    v9x_u32 v[V9X_GCN_SIM_LANES][V9X_GCN_SIM_VGPRS];   /* bits        */
    v9x_u32 s[V9X_GCN_SIM_SGPRS];
    v9x_u32 vcc[2];         /* bit n for lane n, as on the hardware   */
    v9x_u32 exec[2];
    v9x_u32 m0;
    v9x_u32 scc;
    /* GFX9 (the Cezanne): v_movrels_b32 is refused (GFX9 has none), and
     * s_set_gpr_idx_on/off run; gpr_idx is the mode they leave, the
     * VALU sources M0[7:0] offsets (vi_shader.h). */
    v9x_u32 gfx9;
    v9x_u32 gpr_idx;
    /* What v_interp yields for attribute a, channel c in a lane: the
     * value at that pixel (the model does not interpolate). */
    float attr[V9X_GCN_SIM_LANES][V9X_GCN_SIM_ATTRS][4];
    /* What s_load reads: memory_dwords dwords at the 64-bit GPU address
     * memory_low/high. */
    const v9x_u32 *memory;
    v9x_u32 memory_low;
    v9x_u32 memory_high;
    v9x_u32 memory_dwords;
    v9x_gcn_sim_sample_fn sample;
    /* While sample runs: the image_sample's first word (its op and DA,
     * bit 14), the lane sampled, and the address VGPRs (image_sample_d's
     * six the most) in every lane of the quad whether EXEC has it or
     * not, which is what the hardware's implicit derivatives read. */
    v9x_u32 mimg_word;
    v9x_u32 lane;
    float address[V9X_GCN_SIM_LANES][V9X_GCN_SIM_ADDRESS];
    /* What a MUBUF load reads (vertex shaders, docs\plans\ati-gcn-
     * hardware-vertex-processing.md step 3): buffer_bytes bytes at the
     * 64-bit GPU address buffer_low/high. A V#'s NUM_RECORDS counts
     * records (vertices), as GFX9 and an unstrided GFX6 count them; the
     * GFX8 bytes rule is the engine's to apply, not modelled. */
    const v9x_u8 *buffer;
    v9x_u32 buffer_low;
    v9x_u32 buffer_high;
    v9x_u32 buffer_bytes;
    /* Results, bit n or entry n for lane n. */
    float mrt0[V9X_GCN_SIM_LANES][4];
    /* A vertex shader's POS0 and PARAM0-31 exports. */
    float pos[V9X_GCN_SIM_LANES][4];
    v9x_u32 pos_exported;
    float param[V9X_GCN_SIM_LANES][V9X_GCN_SIM_ATTRS][4];
    v9x_u32 params_exported[V9X_GCN_SIM_LANES];
    v9x_u32 exported;       /* MRT0 was exported                      */
    int done;               /* an export with done was seen           */
    v9x_u32 killed;         /* not in EXEC at s_endpgm                */
    float depth[V9X_GCN_SIM_LANES];     /* MRTZ's channel 0           */
    v9x_u32 depth_exported;
    v9x_u32 executed;       /* instructions run                       */
    v9x_u32 error_at;       /* the word that stopped the model        */
    const char *error;
};

/* Clear sim: one lane, EXEC lane 0 on. For a quad the caller sets lanes
 * to 4 and EXEC to the quad's live pixels, then fills attributes, user
 * SGPRs, memory and sample. */
void v9x_gcn_sim_reset(struct v9x_gcn_sim *sim);

/* Run code from word 0 to s_endpgm. 1 when it ended there, 0 on a word
 * the model does not know or a fault, with error and error_at set. */
int v9x_gcn_sim_run(struct v9x_gcn_sim *sim, const v9x_u32 *code,
                    v9x_u32 count);

/* VGPR n as a float, in lane 0 or in lane. */
float v9x_gcn_sim_vgpr(const struct v9x_gcn_sim *sim, v9x_u32 n);
float v9x_gcn_sim_lane_vgpr(const struct v9x_gcn_sim *sim, v9x_u32 lane,
                            v9x_u32 n);

#endif
