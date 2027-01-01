/*
 * A parsed pixel shader against its GA102 translation (tests\host\
 * test_ga102_ps20.c): the shaders test_vi_ps20.c and test_ts_ps20.c run for
 * the Radeons, with what the interpreter made of them.
 */
#ifndef VELOCITY9X_TEST_GA102_PS20_CHECK_H
#define VELOCITY9X_TEST_GA102_PS20_CHECK_H

#include "ts_ps20_check.h"

/* As v9x_ts_check_ps20, whose case it takes. */
unsigned int v9x_ga102_check_ps20(const char *name,
                                  const V9X_SM_PROGRAM *program,
                                  const V9X_SM_CONSTANTS *constants,
                                  const V9X_SM_QUAD *quad,
                                  const V9X_SM_RESULT *result,
                                  const struct v9x_ts_ps20_case *with);

/* And short of registers (test_gf108_tight.c). */
unsigned int v9x_gf108_tight_check_ps20(const char *name,
                                        const V9X_SM_PROGRAM *program,
                                        const V9X_SM_CONSTANTS *constants,
                                        const V9X_SM_QUAD *quad,
                                        const V9X_SM_RESULT *result,
                                        const struct v9x_ts_ps20_case *with);

/* The same for the GT 630 (test_gf108_ps20.c). */
unsigned int v9x_gf108_check_ps20(const char *name,
                                  const V9X_SM_PROGRAM *program,
                                  const V9X_SM_CONSTANTS *constants,
                                  const V9X_SM_QUAD *quad,
                                  const V9X_SM_RESULT *result,
                                  const struct v9x_ts_ps20_case *with);

#endif
