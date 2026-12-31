/*
 * Surface footprints against stolen memory and the texture pool.
 *
 * The cases that matter are the edges: a footprint that ends exactly at a
 * range's end fits and one byte more does not; one that starts in stolen
 * memory and runs into an adjacent pool is refused; and a pool footprint is
 * refused unless the engine allows targets there.
 */
#include <stdio.h>

#include "velocity9x/surface_range.h"

static unsigned int range_failures = 0u;

#define RANGECHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++range_failures; \
    } \
} while (0)

/* The GMA 900 on M-NGMX0T: 7.7 MiB of stolen memory below the reserve, the
 * pool 32 MiB at aperture offset 8 MiB. */
#define STOLEN   0x007B0000ul
#define POOL     0x00800000ul
#define POOL_LEN 0x02000000ul

static void test_stolen(void)
{
    RANGECHECK(v9x_surface_range_fits(0ul, 0x300000ul, STOLEN, POOL,
                                      POOL_LEN, 0ul) == V9X_TRUE);
    RANGECHECK(v9x_surface_range_fits(STOLEN - 0x1000ul, 0x1000ul, STOLEN,
                                      POOL, POOL_LEN, 0ul) == V9X_TRUE);
    RANGECHECK(v9x_surface_range_fits(STOLEN - 0x1000ul, 0x1001ul, STOLEN,
                                      POOL, POOL_LEN, 1ul) == V9X_FALSE);
    RANGECHECK(v9x_surface_range_fits(STOLEN, 4ul, STOLEN, POOL, POOL_LEN,
                                      0ul) == V9X_FALSE);
}

static void test_pool_needs_the_engine(void)
{
    RANGECHECK(v9x_surface_range_fits(POOL, 0x100000ul, STOLEN, POOL,
                                      POOL_LEN, 0ul) == V9X_FALSE);
    RANGECHECK(v9x_surface_range_fits(POOL, 0x100000ul, STOLEN, POOL,
                                      POOL_LEN, 1ul) == V9X_TRUE);
    RANGECHECK(v9x_surface_range_fits(POOL, 0x100000ul, STOLEN, POOL, 0ul,
                                      1ul) == V9X_FALSE);
}

static void test_pool_edges(void)
{
    RANGECHECK(v9x_surface_range_fits(POOL + POOL_LEN - 0x1000ul, 0x1000ul,
                                      STOLEN, POOL, POOL_LEN, 1ul) ==
               V9X_TRUE);
    RANGECHECK(v9x_surface_range_fits(POOL + POOL_LEN - 0x1000ul, 0x1001ul,
                                      STOLEN, POOL, POOL_LEN, 1ul) ==
               V9X_FALSE);
    RANGECHECK(v9x_surface_range_fits(POOL + POOL_LEN, 4ul, STOLEN, POOL,
                                      POOL_LEN, 1ul) == V9X_FALSE);
    RANGECHECK(v9x_surface_range_fits(POOL - 4ul, 8ul, STOLEN, POOL,
                                      POOL_LEN, 1ul) == V9X_FALSE);
    /* A footprint as long as the whole aperture cannot wrap into a fit. */
    RANGECHECK(v9x_surface_range_fits(POOL, 0xfffffff0ul, STOLEN, POOL,
                                      POOL_LEN, 1ul) == V9X_FALSE);
}

/* Adjacent ranges are still two: stolen memory ending where the pool
 * starts, and a footprint across the seam. */
static void test_no_straddle(void)
{
    RANGECHECK(v9x_surface_range_fits(POOL - 0x800ul, 0x1000ul, POOL, POOL,
                                      POOL_LEN, 1ul) == V9X_FALSE);
    RANGECHECK(v9x_surface_range_fits(POOL - 0x800ul, 0x800ul, POOL, POOL,
                                      POOL_LEN, 1ul) == V9X_TRUE);
}

static void test_refusals(void)
{
    RANGECHECK(v9x_surface_range_fits(0ul, 0ul, STOLEN, POOL, POOL_LEN,
                                      1ul) == V9X_FALSE);
    RANGECHECK(v9x_surface_range_fits(0xfffffffful, 1ul, STOLEN, POOL,
                                      POOL_LEN, 1ul) == V9X_FALSE);
    RANGECHECK(v9x_surface_range_fits(0ul, 4ul, 0ul, POOL, POOL_LEN, 0ul) ==
               V9X_FALSE);
}

/* VMware's pool lies below the frame buffer: its offsets wrap. */
static void test_wrapped_pool(void)
{
    v9x_u32 pool = 0xf0000000ul;

    RANGECHECK(v9x_surface_range_fits(pool + 0x100ul, 0x1000ul, STOLEN, pool,
                                      POOL_LEN, 1ul) == V9X_TRUE);
    RANGECHECK(v9x_surface_range_fits(pool - 0x100ul, 0x1000ul, STOLEN, pool,
                                      POOL_LEN, 1ul) == V9X_FALSE);
}

/* Whole 4 KiB pages: the row count that ends a flip buffer on one. */
static void test_page_rows(void)
{
    /* 800x600x16 is EA600h: 640 rows of 1600 are FA000h. */
    RANGECHECK(v9x_surface_page_rows(1600ul, 600ul) == 640ul);
    /* 800x600x32, and pitches that need fewer rows more. */
    RANGECHECK(v9x_surface_page_rows(3200ul, 600ul) == 608ul);
    RANGECHECK(v9x_surface_page_rows(832ul, 600ul) == 640ul);
    /* Whole already: 640x480 at 16 and 32 bpp, 1366x768x32, 1024x768. */
    RANGECHECK(v9x_surface_page_rows(1280ul, 480ul) == 480ul);
    RANGECHECK(v9x_surface_page_rows(2560ul, 480ul) == 480ul);
    RANGECHECK(v9x_surface_page_rows(5504ul, 768ul) == 768ul);
    RANGECHECK(v9x_surface_page_rows(4096ul, 768ul) == 768ul);
    /* 8 bytes is the least a pitch is rounded to; past that, and for an
     * empty one, the rows come back as given. */
    RANGECHECK(v9x_surface_page_rows(8ul, 1ul) == 512ul);
    RANGECHECK(v9x_surface_page_rows(6ul, 5ul) == 5ul);
    RANGECHECK(v9x_surface_page_rows(0ul, 600ul) == 600ul);
    RANGECHECK(v9x_surface_page_rows(1600ul, 0ul) == 0ul);
}

unsigned int v9x_run_surface_range_tests(void)
{
    range_failures = 0u;
    test_page_rows();
    test_stolen();
    test_pool_needs_the_engine();
    test_pool_edges();
    test_no_straddle();
    test_refusals();
    test_wrapped_pool();

    return range_failures;
}
