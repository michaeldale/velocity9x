/*
 * A parsed pixel shader of any version against its SVGA3D tokens
 * (tests\host\test_d3d_svga_ps.c): test_vi_ps20.c's shaders, every one of
 * which it runs for GCN, are handed here too.
 */
#ifndef VELOCITY9X_TEST_SVGA_PS_CHECK_H
#define VELOCITY9X_TEST_SVGA_PS_CHECK_H

#include "velocity9x/shader9.h"

/* fog and unbound as the draw would have them; constants with its stages,
 * integers, booleans and ps1x_max. The failures found, each printed. */
unsigned int v9x_check_svga_ps(const char *name, const V9X_SM_PROGRAM *program,
                               const V9X_SM_CONSTANTS *constants,
                               v9x_u32 fog, v9x_u32 unbound, float tolerance);

/* How many were held to the interpreter, and how many had no register to
 * spare for the fog or an empty sampler. */
void v9x_report_svga_ps(void);

#endif
