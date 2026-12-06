/*
 * Transcendental functions without a C runtime (d3d_sm_math.h).
 */
#include "d3d_sm_math.h"

/* IEEE single bits (sign 31, exponent 30:23 biased 127, mantissa 22:0). */
#define V9X_SM_F32_INF      0x7f800000ul
#define V9X_SM_F32_MAX      0x7f7ffffful
#define V9X_SM_F32_EXP_MASK 0x7f800000ul
#define V9X_SM_F32_MAN_MASK 0x007ffffful
#define V9X_SM_F32_BIAS     127
#define V9X_SM_F32_ONE      0x3f800000ul

/* 2^23: every float this large or larger is an integer. */
#define V9X_SM_INTEGRAL     8388608.0

#define V9X_SM_LN2          0.69314718055994530942
#define V9X_SM_PI           3.14159265358979323846
#define V9X_SM_TWO_PI       6.28318530717958647692

typedef union v9x_sm_bits {
    float f;
    v9x_u32 u;
} V9X_SM_BITS;

float v9x_sm_infinity(void)
{
    V9X_SM_BITS b;

    b.u = V9X_SM_F32_INF;
    return b.f;
}

float v9x_sm_flt_max(void)
{
    V9X_SM_BITS b;

    b.u = V9X_SM_F32_MAX;
    return b.f;
}

static double v9x_sm_floor_d(double x)
{
    long n;

    if (x >= V9X_SM_INTEGRAL || x <= -V9X_SM_INTEGRAL) {
        return x;
    }
    n = (long)x;
    if ((double)n > x) {
        --n;
    }
    return (double)n;
}

float v9x_sm_floor(float x)
{
    return (float)v9x_sm_floor_d((double)x);
}

/* Newton's method on 1/sqrt from the exponent's halving, then one product:
 * four steps take the first guess (within a factor of two) to double
 * precision. */
float v9x_sm_sqrt(float x)
{
    V9X_SM_BITS b;
    double y;
    double d = (double)x;
    int i;

    if (!(x > 0.0f)) {
        return 0.0f;
    }
    if (x == v9x_sm_infinity()) {
        return x;
    }
    b.f = x;
    b.u = 0x5f375a86ul - (b.u >> 1);
    y = (double)b.f;
    for (i = 0; i < 5; ++i) {
        y = y * (1.5 - 0.5 * d * y * y);
    }
    return (float)(d * y);
}

/* e^r for |r| <= ln 2 by its series; 16 terms reach double precision. */
static double v9x_sm_exp_small(double r)
{
    double sum = 1.0;
    double term = 1.0;
    int k;

    for (k = 1; k <= 16; ++k) {
        term *= r / (double)k;
        sum += term;
    }
    return sum;
}

float v9x_sm_exp2(float x)
{
    double n;
    double value;
    long e;

    if (x >= 128.0f) {
        return v9x_sm_infinity();
    }
    if (x < -150.0f) {
        return 0.0f;
    }
    n = v9x_sm_floor_d((double)x);
    value = v9x_sm_exp_small(((double)x - n) * V9X_SM_LN2);
    /* Scale by 2^n a factor of two at a time: n is at most 150 away. */
    for (e = (long)n; e > 0; --e) {
        value *= 2.0;
    }
    for (e = (long)n; e < 0; ++e) {
        value *= 0.5;
    }
    return (float)value;
}

/* ln(m) for m in [1, 2) as 2 atanh((m-1)/(m+1)); t is at most 1/3, so
 * 20 odd terms reach double precision. */
static double v9x_sm_ln_mantissa(double m)
{
    double t = (m - 1.0) / (m + 1.0);
    double t2 = t * t;
    double power = t;
    double sum = 0.0;
    int k;

    for (k = 1; k <= 39; k += 2) {
        sum += power / (double)k;
        power *= t2;
    }
    return 2.0 * sum;
}

float v9x_sm_log2(float x)
{
    V9X_SM_BITS b;
    double m;
    long e;

    if (!(x > 0.0f)) {
        return -v9x_sm_infinity();
    }
    if (x == v9x_sm_infinity()) {
        return x;
    }
    b.f = x;
    e = (long)((b.u & V9X_SM_F32_EXP_MASK) >> 23) - V9X_SM_F32_BIAS;
    if ((b.u & V9X_SM_F32_EXP_MASK) == 0ul) {
        /* Subnormal: scale into the normal range first. */
        b.f = x * 16777216.0f;
        e = (long)((b.u & V9X_SM_F32_EXP_MASK) >> 23) - V9X_SM_F32_BIAS -
            24l;
    }
    b.u = (b.u & V9X_SM_F32_MAN_MASK) | V9X_SM_F32_ONE;
    m = (double)b.f;
    return (float)((double)e + v9x_sm_ln_mantissa(m) / V9X_SM_LN2);
}

/* sin of x reduced to [-pi, pi], by its series to x^25. */
static double v9x_sm_sin_d(double x)
{
    double r = x - V9X_SM_TWO_PI * v9x_sm_floor_d(x / V9X_SM_TWO_PI + 0.5);
    double r2 = r * r;
    double term = r;
    double sum = r;
    int k;

    for (k = 1; k <= 12; ++k) {
        term *= -r2 / (double)((2 * k) * (2 * k + 1));
        sum += term;
    }
    return sum;
}

float v9x_sm_sin(float x)
{
    return (float)v9x_sm_sin_d((double)x);
}

float v9x_sm_cos(float x)
{
    return (float)v9x_sm_sin_d((double)x + 0.5 * V9X_SM_PI);
}
