/*
 * The shader interpreter's runtime-free maths (src\display32\d3d\
 * d3d_sm_math.h) against the host's <math.h>, within 2^-20 relative (or
 * absolute near zero), over each function's working range.
 */
#include <math.h>
#include <stdio.h>
#include "../../src/display32/d3d/d3d_sm_math.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define TOLERANCE (1.0 / 1048576.0)

static int close_to(double got, double want)
{
    double diff = got - want;
    double scale = fabs(want) > 1.0 ? fabs(want) : 1.0;

    if (diff < 0.0) {
        diff = -diff;
    }
    return diff <= TOLERANCE * scale;
}

static void sweep_tests(void)
{
    int i;
    unsigned int bad = 0u;

    for (i = -400; i <= 400; ++i) {
        float x = (float)i * 0.0625f;            /* -25 to 25 */
        double xd = (double)x;

        if (!close_to(v9x_sm_floor(x), floor(xd)) ||
            !close_to(v9x_sm_sin(x), sin(xd)) ||
            !close_to(v9x_sm_cos(x), cos(xd)) ||
            !close_to(v9x_sm_exp2(x), pow(2.0, xd))) {
            ++bad;
        }
        if (x > 0.0f && (!close_to(v9x_sm_sqrt(x), sqrt(xd)) ||
                         !close_to(v9x_sm_log2(x), log(xd) / log(2.0)))) {
            ++bad;
        }
    }
    CHECK(bad == 0u);
}

static void special_tests(void)
{
    float inf = v9x_sm_infinity();

    /* rcp, rsq, log and exp's documented exact points. */
    CHECK(v9x_sm_sqrt(1.0f) == 1.0f);
    CHECK(v9x_sm_log2(1.0f) == 0.0f);
    CHECK(v9x_sm_exp2(0.0f) == 1.0f);
    CHECK(v9x_sm_exp2(10.0f) == 1024.0f);
    CHECK(v9x_sm_log2(1024.0f) == 10.0f);
    CHECK(v9x_sm_sqrt(0.0f) == 0.0f);
    CHECK(v9x_sm_sqrt(-4.0f) == 0.0f);
    CHECK(v9x_sm_exp2(200.0f) == inf);
    CHECK(v9x_sm_exp2(-200.0f) == 0.0f);
    CHECK(v9x_sm_log2(0.0f) == -inf);
    CHECK(v9x_sm_floor(-0.5f) == -1.0f);
    CHECK(v9x_sm_floor(16777216.5f) == 16777216.0f);
    CHECK(v9x_sm_flt_max() > 3.4e38f && v9x_sm_flt_max() < inf);
    /* A subnormal and a large value. */
    CHECK(close_to(v9x_sm_log2(1.0e-40f), log(1.0e-40) / log(2.0)));
    CHECK(close_to(v9x_sm_sqrt(1.0e30f), 1.0e15));
}

unsigned int v9x_run_d3d_sm_math_tests(void)
{
    failures = 0u;
    sweep_tests();
    special_tests();
    return failures;
}
