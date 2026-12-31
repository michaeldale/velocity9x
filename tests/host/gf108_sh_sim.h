/*
 * ga102_sh_sim.h's functions for GF108 programs (gf108_sh_sim.c), so that
 * the RTX 3080's shader tests hold this chip's encoder to the same cases.
 */
#ifndef GF108_SH_SIM_H
#define GF108_SH_SIM_H

#define ga102_sh_hazard gf108_sh_hazard
#define ga102_sim_run gf108_sim_run
#define ga102_sim_run_quad gf108_sim_run_quad
#define ga102_sim_reg gf108_sim_reg
#include "ga102_sh_sim.h"

#endif
