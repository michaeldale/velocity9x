#ifndef V9X_COLOR_CHANNEL_H
#define V9X_COLOR_CHANNEL_H

#include "velocity9x/types.h"

/* A float cast pulls __CHP into a Watcom build without a C runtime. */
#ifdef __WATCOMC__
static long v9x_channel_to_long(double value);
#pragma aux v9x_channel_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long v9x_channel_to_long(double value)
{
    return (long)value;     /* truncates; the caller corrects to nearest */
}
#endif

/* A 0..255 channel as a byte, clamped, halves rounded up. The x87 store
 * rounds to nearest-even; the correction makes both compilers agree. */
static v9x_u32 v9x_channel_byte(float value)
{
    long whole;
    double difference;

    if (!(value > 0.0f)) {
        return 0ul;
    }
    if (value >= 255.0f) {
        return 255ul;
    }
    whole = v9x_channel_to_long((double)value);
    difference = (double)value - (double)whole;
    if (difference >= 0.5) {
        ++whole;
    } else if (difference < -0.5) {
        --whole;
    }
    return whole < 0l ? 0ul : (whole > 255l ? 255ul : (v9x_u32)whole);
}

#endif
