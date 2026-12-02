#include <stdio.h>

#include "velocity9x/avivo_lut.h"

typedef struct v9x_avivo_lut_case {
    unsigned int red;
    unsigned int green;
    unsigned int blue;
    unsigned long entry;
} v9x_avivo_lut_case;

/* One AVIVO LUT entry from 8-bit channels: each widened to 10 bits by
 * repeating its top two bits, red in 29:20, green in 19:10, blue in 9:0
 * (Linux radeon avivo_crtc_load_lut's packing of 16-bit gamma). */
static const v9x_avivo_lut_case v9x_avivo_lut_cases[] = {
    { 0x00u, 0x00u, 0x00u, 0x00000000ul },
    { 0xffu, 0xffu, 0xffu, 0x3ffffffful },
    { 0xffu, 0x00u, 0x00u, 0x3ff00000ul },
    { 0x00u, 0xffu, 0x00u, 0x000ffc00ul },
    { 0x00u, 0x00u, 0xffu, 0x000003fful },
    /* 80h widens to 202h. */
    { 0x80u, 0x80u, 0x80u, 0x20280a02ul },
    /* 40h to 101h, 01h to 004h. */
    { 0x40u, 0x01u, 0x00u, 0x10101000ul }
};

unsigned int v9x_run_avivo_lut_tests(void)
{
    unsigned int failures;
    unsigned int index;
    unsigned long entry;
    const v9x_avivo_lut_case *test;

    failures = 0u;
    for (index = 0u;
         index < sizeof(v9x_avivo_lut_cases) / sizeof(v9x_avivo_lut_cases[0]);
         ++index) {
        test = &v9x_avivo_lut_cases[index];
        entry = v9x_avivo_lut_entry(test->red, test->green, test->blue);
        if (entry != test->entry) {
            printf("FAIL avivo_lut %02X %02X %02X: %08lX, expected %08lX\n",
                   test->red, test->green, test->blue, entry, test->entry);
            ++failures;
        }
    }

    return failures;
}
