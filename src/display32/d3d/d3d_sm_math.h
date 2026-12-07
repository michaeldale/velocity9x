/*
 * The few transcendental functions the shader interpreter needs, with no
 * C runtime (d3d_sm_math.c). The interpreter is linked into probes built
 * with -zl, as d3d_ps11_ref.c is into V9XD32, so it cannot call <math.h>.
 *
 * Computed in double from series, then rounded to float: the reference
 * these model is fp32 hardware, and the tests hold every function to the
 * host's <math.h> within 2^-20 relative (tests\host\test_d3d_sm_math.c).
 * Not fast; it is the oracle, not a kernel.
 */
#ifndef VELOCITY9X_D3D_SM_MATH_H
#define VELOCITY9X_D3D_SM_MATH_H

#include "velocity9x/types.h"

/* +infinity, and the largest finite float (FLT_MAX), as the shader
 * instructions' special cases name them. */
float v9x_sm_infinity(void);
float v9x_sm_flt_max(void);

float v9x_sm_floor(float x);
/* Square root of x >= 0; 0 for x <= 0. */
float v9x_sm_sqrt(float x);
/* 2^x; +infinity above 128, 0 below -150. */
float v9x_sm_exp2(float x);
/* log2(x) for x > 0; the caller handles x <= 0. */
float v9x_sm_log2(float x);
float v9x_sm_sin(float x);
float v9x_sm_cos(float x);

#endif
