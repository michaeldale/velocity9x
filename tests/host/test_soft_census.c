/* Tests for the software renderer's batch counts (src\common\soft_census.c). */
#include <stdio.h>
#include <string.h>

#include "velocity9x/soft_census.h"

static unsigned int census_failures = 0u;

#define CCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++census_failures; \
    } \
} while (0)

static V9X_SOFT_CENSUS census;

static void census_add(v9x_u32 triangles, v9x_u32 pixels, v9x_u32 whole,
                       v9x_u32 convert, v9x_u32 reached)
{
    V9X_SOFT_CENSUS_BATCH batch;

    batch.triangles = triangles;
    batch.pixels = pixels;
    batch.whole = whole;
    batch.convert = convert;
    batch.reached = reached;
    v9x_soft_census_add(&census, &batch);
}

static void test_sizes_and_bar(void)
{
    v9x_soft_census_clear(&census);
    v9x_soft_census_call_begin(&census);
    census_add(100ul, 800ul, 1500ul, 700ul, 1ul);      /* 8 each */
    census_add(100ul, 900ul, 1500ul, 700ul, 1ul);      /* 9 each */
    census_add(10ul, 1270ul, 10ul, 1ul, 1ul);          /* 127: alone */
    census_add(10ul, 1280ul, 10ul, 1ul, 1ul);          /* 128: shared */
    census_add(1ul, 999ul, 10ul, 1ul, 1ul);            /* too few in all */
    census_add(1ul, 1025ul, 4000000000ul, 1ul, 0ul);   /* the last size */
    census_add(0ul, 0ul, 10ul, 1ul, 1ul);              /* nothing drawn */
    v9x_soft_census_call_end(&census);
    CCHECK(census.size[0].batches == 1ul);
    CCHECK(census.size[1].batches == 1ul);
    CCHECK(census.size[4].batches == 2ul);
    CCHECK(census.size[6].batches == 1ul);
    CCHECK(census.size[7].batches == 1ul);
    CCHECK(census.size[7].whole.thousands == 4000000ul);
    CCHECK(census.alone.batches == 4ul);
    CCHECK(census.alone.triangles == 211ul);
    /* 800 + 900 + 1270 + 999, and 1500 + 1500 + 10 + 10: the carries. */
    CCHECK(census.alone.pixels_k == 3ul && census.alone.pixels_rest == 969ul);
    CCHECK(census.alone.whole.thousands == 3ul &&
           census.alone.whole.rest == 20ul);
    CCHECK(census.alone.convert.thousands == 1ul &&
           census.alone.convert.rest == 402ul);
    CCHECK(census.unreached.batches == 1ul);
    CCHECK(census.outside.batches == 0ul);
}

static void test_calls(void)
{
    static const v9x_u32 sizes[] = {
        0ul, 1ul, 2ul, 3ul, 4ul, 5ul, 8ul, 9ul, 16ul, 17ul, 64ul, 65ul, 500ul
    };
    static const v9x_u32 expected[V9X_SOFT_CENSUS_CALLS] = {
        1ul, 1ul, 1ul, 2ul, 2ul, 2ul, 2ul, 2ul
    };
    unsigned int index;

    v9x_soft_census_clear(&census);
    /* A batch flushed by Lock or Flip, and an end with no begin. */
    census_add(1ul, 10ul, 10ul, 1ul, 1ul);
    v9x_soft_census_call_end(&census);
    CCHECK(census.outside.batches == 1ul);
    CCHECK(census.calls[0] == 0ul);
    for (index = 0u; index < sizeof(sizes) / sizeof(sizes[0]); ++index) {
        v9x_u32 count;

        v9x_soft_census_call_begin(&census);
        for (count = 0ul; count < sizes[index]; ++count) {
            census_add(1ul, 10ul, 10ul, 1ul, 1ul);
        }
        v9x_soft_census_call_end(&census);
    }
    for (index = 0u; index < V9X_SOFT_CENSUS_CALLS; ++index) {
        CCHECK(census.calls[index] == expected[index]);
    }
    CCHECK(census.outside.batches == 1ul);
}

static void test_text(void)
{
    static char text[V9X_SOFT_CENSUS_TEXT + 1ul];
    v9x_u8 *bytes = (v9x_u8 *)&census;
    v9x_u32 length;
    v9x_u32 index;

    v9x_soft_census_clear(&census);
    census_add(3ul, 30ul, 5000ul, 2000ul, 1ul);
    length = v9x_soft_census_text(&census, text, 0ul, V9X_SOFT_CENSUS_TEXT);
    text[length] = '\0';
    CCHECK(strstr(text, "\r\nSize1Triangles=3\r\n") != 0);
    CCHECK(strstr(text, "\r\nAloneKCycles=5\r\n") != 0);
    CCHECK(strstr(text, "\r\nOutsideConvertKCycles=2\r\n") != 0);
    CCHECK(strstr(text, "\r\nCalls7=0\r\n") != 0);

    /* Every number at its longest, with the HAL's own ten lines, still
     * fits. */
    for (index = 0ul; index < sizeof(census); ++index) {
        bytes[index] = 0xffu;
    }
    length = v9x_soft_census_text(&census, text, 0ul, V9X_SOFT_CENSUS_TEXT);
    text[length] = '\0';
    CCHECK(strstr(text, "\r\nCalls7=4294967295\r\n") != 0);
    CCHECK(length + 10ul * 32ul < V9X_SOFT_CENSUS_TEXT);

    /* A line that does not fit is left out, not cut. */
    CCHECK(v9x_soft_census_line(text, 0ul, 7ul, "Key", 12ul) == 0ul);
    CCHECK(v9x_soft_census_line(text, 0ul, 8ul, "Key", 12ul) == 8ul);
    CCHECK(memcmp(text, "Key=12\r\n", 8u) == 0);
}

unsigned int v9x_run_soft_census_tests(void)
{
    test_sizes_and_bar();
    test_calls();
    test_text();
    return census_failures;
}
