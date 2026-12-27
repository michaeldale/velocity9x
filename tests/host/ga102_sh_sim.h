/*
 * Reads a GA102 program back from its words and looks for a value used
 * before it is ready: the chip has no such check, it just uses the old one.
 */
#ifndef GA102_SH_SIM_H
#define GA102_SH_SIM_H

#include "velocity9x/types.h"

/* 0 when no instruction runs too early; else 1 plus the index of the first
 * that does, or of one the reader does not know. The last must be exit. */
v9x_u32 ga102_sh_hazard(const v9x_u32 *words, v9x_u32 count);

#endif
