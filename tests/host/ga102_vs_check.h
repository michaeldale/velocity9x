/*
 * A parsed vertex shader against its GA102 translation (tests\host\
 * test_ga102_vs.c): every program test_ts_vs.c runs is handed here too.
 */
#ifndef VELOCITY9X_TEST_GA102_VS_CHECK_H
#define VELOCITY9X_TEST_GA102_VS_CHECK_H

#include "ts_vs_check.h"

/* As v9x_ts_check_vs, within tolerance. */
unsigned int v9x_ga102_check_vs(const char *name,
                                const V9X_SM_PROGRAM *program,
                                const float (*c)[4], v9x_u32 c_count,
                                const V9X_SM_VS_INPUT *input,
                                const V9X_SM_VS_OUTPUT *want,
                                const struct v9x_ts_vs_case *with,
                                float tolerance);

#endif
