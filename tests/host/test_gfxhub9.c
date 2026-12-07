/*
 * GFXHUB gart_enable for VMID 0 (gfxhub9.c), against V9XRNPS `cp bcast
 * hub` on M-VEYK4N, boot 86
 * (docs\probe\2026-12-02-cezanne-audio-m-veyk4n\V9XRNPS-b86-cp-bcast-
 * hub.INI): the three read-modify-writes applied to the values read
 * before must give the values read after, and the page-table base must
 * read back as it did (CpHubPtBaseReadBack). The run raised no GFXHUB
 * fault, and the invalidation acked on its first poll.
 */
#include <stdio.h>

#include "velocity9x/gfxhub9.h"

static unsigned int hub_failures = 0u;

#define HUBCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++hub_failures; \
    } \
} while (0)

/* The op for OFFSET, or 0. */
static const struct v9x_soc15_reg_op *hub_find(
    const struct v9x_soc15_reg_op *ops, unsigned int count, v9x_u32 offset)
{
    unsigned int index;

    for (index = 0u; index < count; ++index) {
        if (ops[index].offset == offset) {
            return &ops[index];
        }
    }
    return 0;
}

static v9x_u32 hub_apply(const struct v9x_soc15_reg_op *op, v9x_u32 before)
{
    return (before & op->keep) | op->set;
}

static void test_gfxhub9_boot86(void)
{
    struct v9x_soc15_reg_op ops[V9X_GFXHUB9_OP_MAX];
    struct v9x_soc15_addr page_table;
    const struct v9x_soc15_reg_op *op;
    unsigned int count;
    unsigned int index;

    /* The zeroed page at carve-out 76 MiB + 16 KiB, FB_OFFSET 7F0h. */
    v9x_soc15_vram_pa(0x7f0ul, 0x04c04000ul, &page_table);
    count = v9x_gfxhub9_gart_enable(&page_table, ops);
    HUBCHECK(count > 0u && count <= V9X_GFXHUB9_OP_MAX);

    op = hub_find(ops, count, V9X_GFXHUB9_MX_L1_TLB_CNTL);
    HUBCHECK(op != 0 && hub_apply(op, 0x00002501ul) == 0x00003d59ul);
    op = hub_find(ops, count, V9X_GFXHUB9_VM_L2_CNTL);
    HUBCHECK(op != 0 && hub_apply(op, 0x00080602ul) == 0x00080603ul);
    op = hub_find(ops, count, V9X_GFXHUB9_CTX0_CNTL);
    HUBCHECK(op != 0 && hub_apply(op, 0x007ffe80ul) == 0x007ffe01ul);

    op = hub_find(ops, count, V9X_GFXHUB9_CTX0_PT_BASE_LO);
    HUBCHECK(op != 0 && op->keep == 0ul && op->set == 0xf4c04001ul);
    op = hub_find(ops, count, V9X_GFXHUB9_CTX0_PT_BASE_HI);
    HUBCHECK(op != 0 && op->set == 7ul);
    op = hub_find(ops, count, V9X_GFXHUB9_CTX0_PT_END_LO);
    HUBCHECK(op != 0 && op->set == V9X_GFXHUB9_GART_LAST_PAGE);

    /* The same page, in 4 KiB units, as the default and fault page. */
    op = hub_find(ops, count, V9X_GFXHUB9_DEFAULT_ADDR_LSB);
    HUBCHECK(op != 0 && op->set == 0x007f4c04ul);
    op = hub_find(ops, count, V9X_GFXHUB9_DEFAULT_ADDR_MSB);
    HUBCHECK(op != 0 && op->set == 0ul);
    op = hub_find(ops, count, V9X_GFXHUB9_FAULT_DEFAULT_LO);
    HUBCHECK(op != 0 && op->set == 0x007f4c04ul);

    op = hub_find(ops, count, V9X_GFXHUB9_VM_L2_CNTL3);
    HUBCHECK(op != 0 && op->keep == 0ul && op->set == 0x8014800cul);
    op = hub_find(ops, count, V9X_GFXHUB9_VM_L2_CNTL4);
    HUBCHECK(op != 0 && op->keep == 0ul && op->set == 0x00000001ul);

    /* Every invalidation engine's range, the last one's included. */
    op = hub_find(ops, count, V9X_GFXHUB9_INV_ENG0_RANGE_LO + 17ul * 8ul);
    HUBCHECK(op != 0 && op->set == 0xfffffffful);
    op = hub_find(ops, count, V9X_GFXHUB9_INV_ENG0_RANGE_HI + 17ul * 8ul);
    HUBCHECK(op != 0 && op->set == 0x1ful);

    /* Every write inside GFXHUB's block, and the page table set before
     * the context goes on. */
    for (index = 0u; index < count; ++index) {
        HUBCHECK(ops[index].offset >= 0x0a100ul &&
                 ops[index].offset <= 0x0a61cul);
    }
    HUBCHECK(ops[0].offset == V9X_GFXHUB9_CTX0_PT_BASE_LO);
}

unsigned int v9x_run_gfxhub9_tests(void)
{
    test_gfxhub9_boot86();
    if (hub_failures == 0u) {
        printf("gfxhub9: ok\n");
    }
    return hub_failures;
}
