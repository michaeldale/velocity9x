/*
 * Reads a GA102 program back from its words: once looking for a value used
 * before it is ready, since the chip has no such check and just uses the
 * old one, and once for what it computes.
 */
#ifndef GA102_SH_SIM_H
#define GA102_SH_SIM_H

#include "velocity9x/types.h"

/* 0 when no instruction runs too early; else 1 plus the index of the first
 * that does, or of one the reader does not know. The last must be exit. A
 * branch and a label must find nothing pending, whichever way they are come
 * to; a branch must go to a label. */
v9x_u32 ga102_sh_hazard(const v9x_u32 *words, v9x_u32 count);

#define GA102_SIM_CONSTANTS 1056ul

/* A lookup: the handle's word index in constant buffer 0, the shape
 * (V9X_GA102_SH_TEX_*) and its coordinates, two or three, then the bias or
 * level at [3] and which of them it is (V9X_GA102_SH_LOD_*), or
 * GA102_SIM_LOD_GRADIENTS with du/dx, du/dy, dv/dx and dv/dy at [4]. */
#define GA102_SIM_LOD_GRADIENTS 8ul
typedef void (*ga102_sim_texel_fn)(v9x_u32 handle, v9x_u32 shape,
                                   v9x_u32 lod, const float *coords,
                                   float rgba[4]);

/* One fragment. The caller sets in and c and clears the rest, or fills reg
 * with something that shows when it is read before it is written. */
struct ga102_sim {
    v9x_u32 reg[256];
    int pred[8];
    v9x_u32 in[256];         /* varyings, by byte address / 4 */
    v9x_u32 in_read[256];    /* 1 where the program read one, 2 flat */
    v9x_u32 c[GA102_SIM_CONSTANTS];
    /* A vertex program's: the constant buffer's size, past which an indexed
     * read gives zero, and what it writes, by byte address / 4. */
    v9x_u32 c_words;
    v9x_u32 out[256];
    v9x_u32 out_written[256];
    int killed;
    const char *error;
    v9x_u32 error_at;
};

/* Runs the code (not the header) to its exit; 0 when the model stopped,
 * with error and error_at saying why and at which instruction. */
int ga102_sim_run(struct ga102_sim *sim, const v9x_u32 *words, v9x_u32 count,
                  ga102_sim_texel_fn texel);
/* The same for the four of a quad together: left and right, then the row
 * below. They may not part at a branch. The error is in the first. */
int ga102_sim_run_quad(struct ga102_sim quad[4], const v9x_u32 *words,
                       v9x_u32 count, ga102_sim_texel_fn texel);
float ga102_sim_reg(const struct ga102_sim *sim, v9x_u32 reg);

#endif
