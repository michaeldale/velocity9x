/*
 * The GF108's programs again with a register file cut down to 11, as no
 * shader tried needs more than 32 of the 61: here the values that can be
 * fetched again give up their registers, others are moved out of a fetch's
 * way, and the colours end up in each other's places. Under names of its own;
 * test_gf108_tight.c runs the RTX 3080's cases through it.
 */
#include "velocity9x/gf108_d3d.h"
#include "gf108_tight.h"
#define V9X_GF108_VS_GIVEN 11ul
#include "../../src/chipsets/nvidia/gf108/gf108_vs.c"
