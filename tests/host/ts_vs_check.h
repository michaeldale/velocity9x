/*
 * A parsed vertex shader against its TeraScale translation (tests\host\
 * test_ts_vs.c): test_vi_vs.c's programs, every one of which it runs for
 * GCN, are handed here too, with what the reference made of them.
 */
#ifndef VELOCITY9X_TEST_TS_VS_CHECK_H
#define VELOCITY9X_TEST_TS_VS_CHECK_H

#include "velocity9x/shader9.h"

/* What the draw would have (ts_vs.h). */
struct v9x_ts_vs_case {
    v9x_u32 defaulted;
    v9x_u32 points;
    v9x_u32 corner;
    const float *point_fig;     /* five: sx, sy, least, most, size */
    v9x_u32 fog;
    const float *fog_fig;       /* a and b */
};

/* want is the reference's, with the point's corner and table fog already
 * worked in. The failures found, each printed. */
unsigned int v9x_ts_check_vs(const char *name, const V9X_SM_PROGRAM *program,
                             const float (*c)[4], v9x_u32 c_count,
                             const V9X_SM_VS_INPUT *input,
                             const V9X_SM_VS_OUTPUT *want,
                             const struct v9x_ts_vs_case *with);

#endif
