/*
 * SDMA 4.1 packets (sdma41.c) against the program V9XRNPS's SDMA0 test
 * ran byte-exact on M-VEYK4N at boot 62 (tools\diag\renoir_psp_ring.asm,
 * PS_Sdma_Test; docs\decisions\2026-12-06-cezanne-psp-ring.md): a 4 KiB
 * fill at carve-out 75 MiB, a 4 KiB copy from 75 MiB + 64 KiB to
 * 75 MiB + 128 KiB, and a fence at 74 MiB + 12 KiB, the carve-out at GPU
 * F4_0000_0000.
 *
 * One difference is deliberate: the probe's fill header had no fill size,
 * and its value was byte-uniform (5A5A5A5Ah), so a byte fill and a dword
 * fill wrote the same. The builder keeps SDMA 3's dword fill size, which
 * Carrizo measured with real colours; the first SDMA 4.1 fill of a
 * non-uniform value on the machine is what settles it.
 */
#include <stdio.h>

#include "velocity9x/sdma41.h"

static unsigned int sdma41_failures = 0u;

#define SD41CHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++sdma41_failures; \
    } \
} while (0)

#define SD41_HIGH       0xf4ul
#define SD41_DATA       0x04b00000ul
#define SD41_FENCE      0x04a03000ul

static void test_sdma41_probe_program(void)
{
    struct v9x_eg_dma_plan plan;
    v9x_u32 out[V9X_VI_SDMA_ROW_DWORDS_MAX];

    plan.kind = V9X_EG_DMA_PLAN_FILL;
    plan.rows = 1ul;
    plan.row_bytes = 0x1000ul;
    plan.destination = SD41_DATA;
    plan.source = 0ul;
    plan.destination_step = 0ul;
    plan.source_step = 0ul;
    plan.value = 0x5a5a5a5aul;
    plan.byte_copy = 0ul;
    SD41CHECK(v9x_sdma41_plan_row(&plan, 0ul, SD41_HIGH, out) == 5ul);
    SD41CHECK((out[0] & 0x3ffffffful) == 0x0000000bul);
    SD41CHECK(out[1] == SD41_DATA && out[2] == SD41_HIGH);
    SD41CHECK(out[3] == 0x5a5a5a5aul && out[4] == 0x00000ffful);

    plan.kind = V9X_EG_DMA_PLAN_COPY;
    plan.destination = SD41_DATA + 0x20000ul;
    plan.source = SD41_DATA + 0x10000ul;
    SD41CHECK(v9x_sdma41_plan_row(&plan, 0ul, SD41_HIGH, out) == 7ul);
    SD41CHECK(out[0] == 0x00000001ul);
    SD41CHECK(out[1] == 0x00000ffful && out[2] == 0ul);
    SD41CHECK(out[3] == SD41_DATA + 0x10000ul && out[4] == SD41_HIGH);
    SD41CHECK(out[5] == SD41_DATA + 0x20000ul && out[6] == SD41_HIGH);

    SD41CHECK(v9x_vi_sdma_fence(SD41_FENCE, SD41_HIGH, 0x600df00dul, out) ==
              4ul);
    SD41CHECK(out[0] == 0x00000005ul && out[1] == SD41_FENCE &&
              out[2] == SD41_HIGH && out[3] == 0x600df00dul);
}

/* A row over one packet's limit is two fills, each count one less. */
static void test_sdma41_split_fill(void)
{
    struct v9x_eg_dma_plan plan;
    v9x_u32 out[V9X_VI_SDMA_ROW_DWORDS_MAX];

    plan.kind = V9X_EG_DMA_PLAN_FILL;
    plan.rows = 1ul;
    plan.row_bytes = V9X_VI_SDMA_CHUNK_BYTES_MAX + 0x100ul;
    plan.destination = 0ul;
    plan.source = 0ul;
    plan.destination_step = 0ul;
    plan.source_step = 0ul;
    plan.value = 0x12345678ul;
    plan.byte_copy = 0ul;
    SD41CHECK(v9x_sdma41_plan_row(&plan, 0ul, 0ul, out) == 10ul);
    SD41CHECK(out[4] == V9X_VI_SDMA_CHUNK_BYTES_MAX - 1ul);
    SD41CHECK(out[6] == V9X_VI_SDMA_CHUNK_BYTES_MAX);
    SD41CHECK(out[9] == 0xfful);

    /* A row out of range writes nothing. */
    SD41CHECK(v9x_sdma41_plan_row(&plan, 1ul, 0ul, out) == 0ul);
}

/* The write pointer keeps growing past the ring's end (boot 100: written
 * back to 0, SDMA 4 stopped at 7E80h). */
static void test_sdma41_wptr(void)
{
    v9x_u32 low;
    v9x_u32 high;

    v9x_sdma41_wptr(0ul, 0x1fa0ul, &low, &high);
    SD41CHECK(low == 0x00007e80ul && high == 0ul);

    /* The first lap's end is 8000h bytes, not 0. */
    v9x_sdma41_wptr(1ul, 0ul, &low, &high);
    SD41CHECK(low == 0x00008000ul && high == 0ul);
    v9x_sdma41_wptr(1ul, 0x10ul, &low, &high);
    SD41CHECK(low == 0x00008040ul && high == 0ul);

    /* 2^17 laps of 32 KiB carry into the high half. */
    v9x_sdma41_wptr(0x20000ul, 0ul, &low, &high);
    SD41CHECK(low == 0ul && high == 1ul);
    v9x_sdma41_wptr(0x1fffful, 0x1ffcul, &low, &high);
    SD41CHECK(low == 0xfffffff0ul && high == 0ul);
}

unsigned int v9x_run_sdma41_tests(void)
{
    test_sdma41_probe_program();
    test_sdma41_split_fill();
    test_sdma41_wptr();
    if (sdma41_failures == 0u) {
        printf("sdma41: ok\n");
    }
    return sdma41_failures;
}
