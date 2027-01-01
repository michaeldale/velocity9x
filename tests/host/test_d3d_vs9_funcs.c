/*
 * DirectX 9's vertex shader functions as kept for later pairing
 * (src\display32\d3d\d3d_vs9_funcs.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_vs9_funcs.h"

static unsigned int failures;

#define CHECK(condition)                                                   \
    do {                                                                   \
        if (!(condition)) {                                                \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static V9X_VS9_FUNCS funcs;
static v9x_u32 code[V9X_VS9_FUNC_MAX + 1u];

/* Every word names its function, so one written over shows. */
static v9x_u32 keep(v9x_u32 handle, v9x_u32 dwords)
{
    v9x_u32 status;
    v9x_u32 n;

    for (n = 0ul; n < dwords; ++n) {
        code[n] = (handle << 16) ^ n;
    }
    status = v9x_vs9_funcs_keep(&funcs, handle, code, dwords);
    if (status == V9X_VS9_WANT_BLOCK) {
        CHECK(v9x_vs9_funcs_give(
            &funcs, (v9x_u32 *)malloc(V9X_VS9_BLOCK_DWORDS * 4u)));
        status = v9x_vs9_funcs_keep(&funcs, handle, code, dwords);
    }
    return status;
}

static int whole(v9x_u32 handle, v9x_u32 dwords)
{
    v9x_u32 got = 0ul;
    v9x_u32 n;
    const v9x_u32 *words = v9x_vs9_funcs_find(&funcs, handle, &got);

    if (words == 0 || got != dwords) {
        return 0;
    }
    for (n = 0ul; n < dwords; ++n) {
        if (words[n] != ((handle << 16) ^ n)) {
            return 0;
        }
    }
    return 1;
}

static void start_over(void)
{
    v9x_u32 b;

    for (b = 0ul; b < funcs.blocks; ++b) {
        free(funcs.block[b].words);
    }
    memset(&funcs, 0, sizeof(funcs));
}

/* What one level of Portal names on the RTX 3080 (V9XPS.LOG, boot 106):
 * 587 functions, up to 432 DWORDs, 245 on average. All of them, twice
 * over, are there at once. */
static void portal_test(void)
{
    v9x_u32 lost = 0ul;
    v9x_u32 n;

    for (n = 1ul; n <= 1200ul; ++n) {
        if (keep(n, 58ul + n * 37ul % 375ul) != V9X_VS9_KEPT) {
            ++lost;
        }
    }
    CHECK(lost == 0ul);
    CHECK(funcs.count == 1200ul);
    CHECK(funcs.blocks > 1ul);
    for (n = 1ul; n <= 1200ul; ++n) {
        if (!whole(n, 58ul + n * 37ul % 375ul)) {
            ++lost;
        }
    }
    CHECK(lost == 0ul);
    start_over();
}

/* One given up is gone, those beside it are not, and a program that makes
 * and gives up functions for hours does not use up its blocks. */
static void forget_test(void)
{
    v9x_u32 got;
    v9x_u32 n;

    CHECK(keep(1ul, 100ul) == V9X_VS9_KEPT);
    CHECK(keep(2ul, 200ul) == V9X_VS9_KEPT);
    CHECK(keep(3ul, 300ul) == V9X_VS9_KEPT);
    CHECK(v9x_vs9_funcs_forget(&funcs, 2ul) == 1);
    CHECK(v9x_vs9_funcs_forget(&funcs, 2ul) == 0);
    CHECK(v9x_vs9_funcs_find(&funcs, 2ul, &got) == 0);
    CHECK(whole(1ul, 100ul) && whole(3ul, 300ul));
    CHECK(keep(4ul, 150ul) == V9X_VS9_KEPT);    /* where 2 was */
    CHECK(funcs.block[0].used == 600ul);
    CHECK(whole(1ul, 100ul) && whole(3ul, 300ul) && whole(4ul, 150ul));
    for (n = 5ul; n < 60000ul; ++n) {
        if (keep(n, 1ul + n % 400ul) != V9X_VS9_KEPT ||
            !v9x_vs9_funcs_forget(&funcs, n)) {
            break;
        }
    }
    CHECK(n == 60000ul);
    CHECK(whole(1ul, 100ul) && whole(3ul, 300ul) && whole(4ul, 150ul));
    CHECK(v9x_vs9_funcs_forget(&funcs, 1ul) == 1);
    CHECK(v9x_vs9_funcs_forget(&funcs, 3ul) == 1);
    CHECK(v9x_vs9_funcs_forget(&funcs, 4ul) == 1);
    for (n = 0ul; n < funcs.blocks; ++n) {
        CHECK(funcs.block[n].used == 0ul);
    }
    CHECK(keep(7ul, V9X_VS9_FUNC_MAX) == V9X_VS9_KEPT);
    CHECK(whole(7ul, V9X_VS9_FUNC_MAX));
    start_over();
}

/* Two handles of one place, no handle, no code, too much code, and no
 * slot left. */
static void edge_test(void)
{
    v9x_u32 got;
    v9x_u32 n;

    CHECK(keep(5ul, 10ul) == V9X_VS9_KEPT);
    CHECK(keep(5ul + V9X_VS9_FUNC_SLOTS, 20ul) == V9X_VS9_KEPT);
    CHECK(whole(5ul, 10ul) && whole(5ul + V9X_VS9_FUNC_SLOTS, 20ul));
    CHECK(v9x_vs9_funcs_forget(&funcs, 5ul) == 1);
    CHECK(whole(5ul + V9X_VS9_FUNC_SLOTS, 20ul));
    CHECK(keep(0ul, 10ul) == V9X_VS9_FULL);
    CHECK(keep(6ul, 0ul) == V9X_VS9_FULL);
    CHECK(keep(6ul, V9X_VS9_FUNC_MAX + 1ul) == V9X_VS9_FULL);
    CHECK(v9x_vs9_funcs_find(&funcs, 0ul, &got) == 0);
    for (n = 10000ul; funcs.count < V9X_VS9_FUNC_SLOTS; ++n) {
        if (keep(n, 4ul) != V9X_VS9_KEPT) {
            break;
        }
    }
    CHECK(funcs.count == V9X_VS9_FUNC_SLOTS);
    CHECK(keep(n, 4ul) == V9X_VS9_FULL);
    CHECK(v9x_vs9_funcs_forget(&funcs, 10001ul) == 1);
    /* The last slot free has a run too short for this one. */
    CHECK(keep(n, 40ul) == V9X_VS9_KEPT);
    CHECK(whole(n, 40ul) && whole(10002ul, 4ul));
    start_over();
}

/* Half-Life 2: Episode One's 4,903, 220 DWORDs each on average. */
static void episode_test(void)
{
    v9x_u32 lost = 0ul;
    v9x_u32 n;

    for (n = 1ul; n <= 4903ul; ++n) {
        if (keep(n, 220ul) != V9X_VS9_KEPT) {
            ++lost;
        }
    }
    CHECK(lost == 0ul && whole(1ul, 220ul) && whole(4903ul, 220ul));
    start_over();
}

unsigned int v9x_run_d3d_vs9_funcs_tests(void)
{
    failures = 0u;
    episode_test();
    portal_test();
    forget_test();
    edge_test();
    if (failures == 0u) {
        puts("PASS: DirectX 9's vertex shader functions kept as they come");
    }
    return failures;
}
