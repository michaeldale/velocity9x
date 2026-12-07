/*
 * DCN 2.1 flip arithmetic (dcn21_scanout.c). The heap is M-VEYK4N's: the
 * desktop at carve-out offset 0, GPU F4_0000_0000, which is where boot 58
 * read HUBPREQ0's primary surface address low half (0), and the family's
 * 16 MiB mapping.
 */
#include <stdio.h>

#include "velocity9x/dcn21_scanout.h"

static unsigned int scan_failures = 0u;

#define SCANCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++scan_failures; \
    } \
} while (0)

#define SCAN_HEAP_BYTES 0x01000000ul

static void test_dcn21_flip_address(void)
{
    struct v9x_soc15_addr heap;
    struct v9x_soc15_addr out;

    heap.lo = 0ul;
    heap.hi = 0xf4ul;

    /* A back buffer one 1024x768x16 page on. */
    SCANCHECK(v9x_dcn21_flip_address(&heap, SCAN_HEAP_BYTES, 0x00180000ul,
                                     &out));
    SCANCHECK(out.lo == 0x00180000ul && out.hi == 0xf4ul);

    /* Unaligned, or past the heap: refused. */
    SCANCHECK(!v9x_dcn21_flip_address(&heap, SCAN_HEAP_BYTES, 0x00180040ul,
                                      &out));
    SCANCHECK(!v9x_dcn21_flip_address(&heap, SCAN_HEAP_BYTES,
                                      SCAN_HEAP_BYTES, &out));

    /* A heap just below a 4 GiB line carries into the high half. */
    heap.lo = 0xfff00000ul;
    SCANCHECK(v9x_dcn21_flip_address(&heap, SCAN_HEAP_BYTES, 0x00200000ul,
                                     &out));
    SCANCHECK(out.lo == 0x00100000ul && out.hi == 0xf5ul);

    /* A high half past the register's 16 bits: refused. */
    heap.lo = 0ul;
    heap.hi = 0x10000ul;
    SCANCHECK(!v9x_dcn21_flip_address(&heap, SCAN_HEAP_BYTES, 0ul, &out));
}

static void test_dcn21_scans_heap(void)
{
    struct v9x_soc15_addr heap;

    heap.lo = 0ul;
    heap.hi = 0xf4ul;

    /* Boot 58's desktop: low 0, high (unread) F4h. */
    SCANCHECK(v9x_dcn21_scans_heap(&heap, SCAN_HEAP_BYTES, 0ul, 0xf4ul));
    SCANCHECK(v9x_dcn21_scans_heap(&heap, SCAN_HEAP_BYTES, 0x00ffff00ul,
                                   0xf4ul));
    SCANCHECK(!v9x_dcn21_scans_heap(&heap, SCAN_HEAP_BYTES, 0x01000000ul,
                                    0xf4ul));

    /* The system physical address of the same bytes (7_F000_0000) is not
     * the heap's: flips would land elsewhere. */
    SCANCHECK(!v9x_dcn21_scans_heap(&heap, SCAN_HEAP_BYTES, 0xf0000000ul,
                                    0x7ul));
}

static void test_dcn21_flip_pending(void)
{
    struct v9x_soc15_addr requested;

    requested.lo = 0x00180000ul;
    requested.hi = 0xf4ul;
    SCANCHECK(v9x_dcn21_flip_pending_state(0x00000100ul, 0x00180000ul,
                                           0xf4ul, &requested));
    SCANCHECK(v9x_dcn21_flip_pending_state(0ul, 0ul, 0xf4ul, &requested));
    SCANCHECK(!v9x_dcn21_flip_pending_state(0ul, 0x00180000ul, 0xf4ul,
                                            &requested));
    /* Bits above the high half's 16 are not the address's. */
    SCANCHECK(!v9x_dcn21_flip_pending_state(0ul, 0x00180000ul,
                                            0xabcd00f4ul, &requested));
}

unsigned int v9x_run_dcn21_scanout_tests(void)
{
    test_dcn21_flip_address();
    test_dcn21_scans_heap();
    test_dcn21_flip_pending();
    if (scan_failures == 0u) {
        printf("dcn21_scanout: ok\n");
    }
    return scan_failures;
}
