/*
 * 256 colours on DCN 2.1 (dcn21_palette.c). The model looks a value up as
 * Linux lays the table out: the region is the value's power of two counted
 * from the start corner, its segments divide it evenly. It proves the
 * arithmetic against that reading, not against the chip.
 */
#include <stdio.h>

#include "velocity9x/dcn21_palette.h"

static unsigned int palette_failures = 0u;

#define PALCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++palette_failures; \
    } \
} while (0)

#define PAL_REGION_0_1  0x1081cul
#define PAL_START_BLUE  0x107ecul
#define PAL_END_BLUE    0x10804ul

static double pal_power(int exponent)
{
    double value = 1.0;

    while (exponent < 0) {
        value /= 2.0;
        ++exponent;
    }
    while (exponent > 0) {
        value *= 2.0;
        --exponent;
    }
    return value;
}

/* A float of the chip's: six exponent bits over MANTISSA bits. */
static double pal_float(v9x_u32 value, unsigned int mantissa)
{
    v9x_u32 fraction = value & ((1ul << mantissa) - 1ul);
    int exponent = (int)((value >> mantissa) & 0x3ful);

    if (exponent == 0 && fraction == 0ul) {
        return 0.0;
    }
    return (1.0 + (double)fraction / pal_power((int)mantissa)) *
           pal_power(exponent - 31);
}

static v9x_u32 pal_register(v9x_u32 offset)
{
    unsigned int index;

    for (index = 0u; index < V9X_DCN21_PALETTE_SETUP_COUNT; ++index) {
        if (v9x_dcn21_palette_setup[index].offset == offset) {
            return v9x_dcn21_palette_setup[index].value;
        }
    }
    printf("FAIL dcn21_palette: %05lX is not written\n",
           (unsigned long)offset);
    ++palette_failures;
    return 0ul;
}

/* The entry an input X reads, or -1 below the first region. */
static int pal_lookup(double x)
{
    double start = pal_float(pal_register(PAL_START_BLUE), 12u);
    v9x_u32 pair;
    unsigned int region;

    /* The start itself counts as below it: on M-VEYK4N (2026-12-31,
     * DCNPAL) value 0 came out black with the start at exactly its place. */
    if (x <= start) {
        return -1;
    }
    for (region = 0u; region < 15u && x >= start * 2.0; ++region) {
        start *= 2.0;
    }
    pair = pal_register(PAL_REGION_0_1 + (v9x_u32)(region / 2u) * 4ul);
    if ((region & 1u) != 0u) {
        pair >>= 16;
    }
    return (int)(pair & 0x1fful) +
           (int)((x - start) / start *
                 pal_power((int)((pair >> 12) & 7ul)));
}

static void test_dcn21_palette_entries(void)
{
    double gain = (double)(pal_register(0x10770ul) & 0xfffful) / 8192.0;
    double half = (double)(pal_register(0x10774ul) >> 16) / 8192.0;
    unsigned int value;

    PALCHECK(gain == 1.0);
    for (value = 0u; value < 256u; ++value) {
        if (pal_lookup((double)value / 256.0 * gain + half) != (int)value) {
            printf("FAIL dcn21_palette: value %u reads entry %d\n", value,
                   pal_lookup((double)value / 256.0 * gain + half));
            ++palette_failures;
        }
    }
    /* The last value stays inside the last region. */
    PALCHECK(255.0 / 256.0 + half < pal_float(pal_register(PAL_END_BLUE),
                                              10u));
}

/* The three channels are set alike. */
static void test_dcn21_palette_channels(void)
{
    PALCHECK(pal_register(0x107f0ul) == pal_register(PAL_START_BLUE));
    PALCHECK(pal_register(0x107f4ul) == pal_register(PAL_START_BLUE));
    PALCHECK(pal_register(0x1080cul) == pal_register(PAL_END_BLUE));
    PALCHECK(pal_register(0x10814ul) == pal_register(PAL_END_BLUE));
    /* Matrix: green from green, blue from blue, the half on each. */
    PALCHECK(pal_register(0x10778ul) == 0x20000000ul);
    PALCHECK(pal_register(0x10780ul) == 0ul);
    PALCHECK(pal_register(0x1077cul) == pal_register(0x10774ul));
    PALCHECK(pal_register(0x10784ul) ==
             (pal_register(0x10774ul) | 0x2000ul));
}

static void test_dcn21_palette_levels(void)
{
    unsigned int level;

    PALCHECK(v9x_dcn21_palette_level(0u) == 0ul);
    PALCHECK(v9x_dcn21_palette_level(255u) == 0x1f000ul);
    for (level = 0u; level < 256u; ++level) {
        double shown = pal_float(
            v9x_dcn21_palette_level((v9x_u8)level), 12u) * 255.0;

        /* The same eight bits come out, well clear of the rounding. */
        PALCHECK(shown > (double)level - 0.05 &&
                 shown < (double)level + 0.05);
    }
}

unsigned int v9x_run_dcn21_palette_tests(void)
{
    palette_failures = 0u;
    test_dcn21_palette_entries();
    test_dcn21_palette_channels();
    test_dcn21_palette_levels();
    if (palette_failures == 0u) {
        printf("dcn21_palette: ok\n");
    }
    return palette_failures;
}
