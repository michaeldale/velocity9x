/*
 * A parsed pixel shader against its TeraScale translation (tests\host\
 * test_ts_ps20.c): test_vi_ps20.c's shaders, every one of which it runs for
 * GCN, are handed here too, with what the interpreter made of them.
 */
#ifndef VELOCITY9X_TEST_TS_PS20_CHECK_H
#define VELOCITY9X_TEST_TS_PS20_CHECK_H

#include "velocity9x/shader9.h"

/* A texel: test_vi_ps20.c's texture. */
typedef void (*v9x_ts_texel_fn)(v9x_u32 sampler, v9x_u32 count,
                                const float *coords, float bias,
                                float rgba[4]);

/* What the draw would have: samplers with no texture, and fog, with each
 * pixel's factor. */
struct v9x_ts_ps20_case {
    v9x_u32 unbound;
    v9x_u32 fog;
    float fog_rgb[3];
    float fog_factor[V9X_SM_LANES];
    v9x_ts_texel_fn texel;
    float tolerance;
};

/* quad and result are the interpreter's. A shader the translator does not
 * take yet must be refused. The failures found, each printed. */
unsigned int v9x_ts_check_ps20(const char *name,
                               const V9X_SM_PROGRAM *program,
                               const V9X_SM_CONSTANTS *constants,
                               const V9X_SM_QUAD *quad,
                               const V9X_SM_RESULT *result,
                               const struct v9x_ts_ps20_case *with);

#endif
