/*
 * A parsed vertex shader against its GA102 translation (tests\host\
 * test_ga102_vs.c): every program test_ts_vs.c runs is handed here too.
 */
#ifndef VELOCITY9X_TEST_GA102_VS_CHECK_H
#define VELOCITY9X_TEST_GA102_VS_CHECK_H

#include "ts_vs_check.h"
#include "velocity9x/r3d_vs11.h"

/* As v9x_ts_check_vs, within tolerance. */
unsigned int v9x_ga102_check_vs(const char *name,
                                const V9X_SM_PROGRAM *program,
                                const float (*c)[4], v9x_u32 c_count,
                                const V9X_SM_VS_INPUT *input,
                                const V9X_SM_VS_OUTPUT *want,
                                const struct v9x_ts_vs_case *with,
                                float tolerance);

/* A DirectX 8 shader (test_intel_hsw_vs11.c's) by way of d3d_vs11_sm.c, in
 * both the layouts the hardware vertices of DirectX 8 are given in. from: the
 * output each of the first four sets is. */
unsigned int v9x_ga102_check_vs11(const char *name,
                                  const V9X_VS11_PROGRAM *program,
                                  const float (*c)[4], const float (*v)[4],
                                  const v9x_u8 *from, v9x_u32 fog,
                                  float tolerance);

/* The fixed function's program (test_d3d_ffvs.c's) in every layout. */
struct v9x_ga102_fixed_case {
    const float *input[16];     /* null: not read */
    const float *clip;
    const float (*color)[4];
    const float *fog;
    const float (*texture)[4];
    v9x_u32 sets;
};
unsigned int v9x_ga102_check_fixed(const char *name,
                                   const V9X_SM_PROGRAM *program,
                                   const float (*c)[4], v9x_u32 c_count,
                                   const struct v9x_ga102_fixed_case *with,
                                   float tolerance);

/* The GF108's of each (test_gf108_vs.c). */
#ifndef v9x_ga102_check_vs
unsigned int v9x_gf108_check_vs(const char *name,
                                const V9X_SM_PROGRAM *program,
                                const float (*c)[4], v9x_u32 c_count,
                                const V9X_SM_VS_INPUT *input,
                                const V9X_SM_VS_OUTPUT *want,
                                const struct v9x_ts_vs_case *with,
                                float tolerance);
unsigned int v9x_gf108_check_vs11(const char *name,
                                  const V9X_VS11_PROGRAM *program,
                                  const float (*c)[4], const float (*v)[4],
                                  const v9x_u8 *from, v9x_u32 fog,
                                  float tolerance);
unsigned int v9x_gf108_check_fixed(const char *name,
                                   const V9X_SM_PROGRAM *program,
                                   const float (*c)[4], v9x_u32 c_count,
                                   const struct v9x_ga102_fixed_case *with,
                                   float tolerance);
#endif

#endif
