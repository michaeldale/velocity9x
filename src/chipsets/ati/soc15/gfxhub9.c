/*
 * GC 9.3's GFXHUB: gfxhub_v1_0_gart_enable for VMID 0 as a register list
 * (gfxhub9.h).
 *
 * Pure: no register access. The list and its order are V9XRNPS's `hub`
 * switch (tools\diag\renoir_psp_ring.asm, PS_Cp_Hub), which raised no
 * fault on M-VEYK4N at boots 86-88; tests\host\test_gfxhub9.c holds the
 * read-modify-writes to the values boot 86 read back.
 *
 * The system aperture and AGP registers are not written: ReBIOS leaves
 * Linux's Renoir values in the aperture (low F4_0000_0000 >> 18, high
 * the carve-out's end >> 18 plus one), and AGP is unused. VMIDs 1-15 are
 * not set up.
 */
#include "velocity9x/gfxhub9.h"

/* AMDGPU_PTE_VALID, which amdgpu_gmc_pd_addr sets on a page-table base. */
#define V9X_HUB_PTE_VALID           0x00000001ul

/* A page address in 4 KiB units: bits 43:12 low, 63:44 high. */
#define V9X_HUB_PAGE_SHIFT          12
#define V9X_HUB_PAGE_HIGH_SHIFT     20

/* VM_L2_PROTECTION_FAULT_CNTL2: ACTIVE_PAGE_MIGRATION_PTE_READ_RETRY. */
#define V9X_HUB_FAULT_PTE_READ_RETRY 0x00040000ul

/* MC_VM_MX_L1_TLB_CNTL (init_tlb_regs): L1 TLB on, SYSTEM_ACCESS_MODE 3,
 * SYSTEM_APERTURE_UNMAPPED_ACCESS 0, the advanced driver model, MTYPE_UC
 * (3), ATC_EN. */
#define V9X_HUB_TLB_ENABLE_L1       0x00000001ul
#define V9X_HUB_TLB_ACCESS_MODE     0x00000018ul
#define V9X_HUB_TLB_UNMAPPED_ACCESS 0x00000020ul
#define V9X_HUB_TLB_ADVANCED_MODEL  0x00000040ul
#define V9X_HUB_TLB_MTYPE_UC        0x00001800ul
#define V9X_HUB_TLB_ATC_EN          0x00002000ul

/* VM_L2_CNTL (init_cache_regs): cache and fragment processing on,
 * PDE0 cache tag mode 0, PDE fault classification 0, context-1 identity
 * access mode 1, identity fragment size 0. */
#define V9X_HUB_L2_ENABLE_CACHE     0x00000001ul
#define V9X_HUB_L2_FRAGMENT         0x00000002ul
#define V9X_HUB_L2_PDE0_TAG_MODE    0x00000100ul
#define V9X_HUB_L2_PDE_FAULT_CLASS  0x00040000ul
#define V9X_HUB_L2_ID_ACCESS_MASK   0x00180000ul
#define V9X_HUB_L2_ID_ACCESS_1      0x00080000ul
#define V9X_HUB_L2_ID_FRAGMENT_MASK 0x03e00000ul

/* VM_L2_CNTL2: INVALIDATE_ALL_L1_TLBS and INVALIDATE_L2_CACHE. */
#define V9X_HUB_L2_INVALIDATE_ALL   0x00000003ul

/* VM_L2_CNTL3: the default 80100007h with translate_further's
 * BANK_SELECT 12 and L2_CACHE_BIGK_FRAGMENT_SIZE 9 (gmc_v9_0_sw_init sets
 * translate_further on Renoir). VM_L2_CNTL4: the default C1h with
 * VMC_TAP_PDE/PTE_REQUEST_PHYSICAL 0. */
#define V9X_HUB_L2_CNTL3_VALUE      0x8014800cul
#define V9X_HUB_L2_CNTL4_VALUE      0x00000001ul

/* VM_CONTEXT0_CNTL (enable_system_domain): enabled, PAGE_TABLE_DEPTH 0,
 * PAGE_TABLE_BLOCK_SIZE 0, RETRY_PERMISSION_OR_INVALID_PAGE_FAULT 0. */
#define V9X_HUB_CTX_ENABLE          0x00000001ul
#define V9X_HUB_CTX_DEPTH_MASK      0x00000006ul
#define V9X_HUB_CTX_BLOCK_MASK      0x00000078ul
#define V9X_HUB_CTX_RETRY           0x00000080ul

/* disable_identity_aperture: low above high. */
#define V9X_HUB_ID_LOW_LO_VALUE     0xfffffffful
#define V9X_HUB_ID_LOW_HI_VALUE     0x0000000ful

/* program_invalidation: 18 engines, each over the whole space. */
#define V9X_HUB_INV_ENGINES         18u
#define V9X_HUB_INV_ENGINE_STRIDE   8ul
#define V9X_HUB_INV_RANGE_LO        0xfffffffful
#define V9X_HUB_INV_RANGE_HI        0x0000001ful

static unsigned int v9x_hub_put(struct v9x_soc15_reg_op *ops,
                                unsigned int count, v9x_u32 offset,
                                v9x_u32 keep, v9x_u32 set)
{
    ops[count].offset = offset;
    ops[count].keep = keep;
    ops[count].set = set;
    return count + 1u;
}

unsigned int v9x_gfxhub9_gart_enable(const struct v9x_soc15_addr *page_table,
                                     struct v9x_soc15_reg_op *ops)
{
    unsigned int count;
    unsigned int engine;
    v9x_u32 page_lsb;
    v9x_u32 page_msb;

    count = 0u;

    /* init_gart_aperture_regs: a page table in VRAM is given by its system
     * physical address (gmc_v9_0_get_vm_pde's amdgpu_gmc_vram_mc2pa) with
     * the valid bit. */
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_CTX0_PT_BASE_LO, 0ul,
                        page_table->lo | V9X_HUB_PTE_VALID);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_CTX0_PT_BASE_HI, 0ul,
                        page_table->hi);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_CTX0_PT_START_LO, 0ul, 0ul);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_CTX0_PT_START_HI, 0ul, 0ul);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_CTX0_PT_END_LO, 0ul,
                        V9X_GFXHUB9_GART_LAST_PAGE);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_CTX0_PT_END_HI, 0ul, 0ul);

    /* init_system_aperture_regs' default page and the protection-fault
     * page: Linux points them at its scratch and dummy pages; one zeroed
     * page does for both here. */
    page_lsb = (page_table->lo >> V9X_HUB_PAGE_SHIFT) |
        (page_table->hi << V9X_HUB_PAGE_HIGH_SHIFT);
    page_msb = page_table->hi >> V9X_HUB_PAGE_SHIFT;
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_DEFAULT_ADDR_LSB, 0ul,
                        page_lsb);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_DEFAULT_ADDR_MSB, 0ul,
                        page_msb);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_FAULT_DEFAULT_LO, 0ul,
                        page_lsb);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_FAULT_DEFAULT_HI, 0ul,
                        page_msb);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_FAULT_CNTL2, 0xfffffffful,
                        V9X_HUB_FAULT_PTE_READ_RETRY);

    /* init_tlb_regs. */
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_MX_L1_TLB_CNTL,
                        ~(V9X_HUB_TLB_UNMAPPED_ACCESS |
                          V9X_HUB_TLB_MTYPE_UC | V9X_HUB_TLB_ACCESS_MODE),
                        V9X_HUB_TLB_ENABLE_L1 | V9X_HUB_TLB_ACCESS_MODE |
                        V9X_HUB_TLB_ADVANCED_MODEL | V9X_HUB_TLB_MTYPE_UC |
                        V9X_HUB_TLB_ATC_EN);

    /* init_cache_regs: the L2 was found off (80602h); then invalidate all,
     * CNTL3 and CNTL4. */
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_VM_L2_CNTL,
                        ~(V9X_HUB_L2_PDE0_TAG_MODE |
                          V9X_HUB_L2_PDE_FAULT_CLASS |
                          V9X_HUB_L2_ID_ACCESS_MASK |
                          V9X_HUB_L2_ID_FRAGMENT_MASK),
                        V9X_HUB_L2_ENABLE_CACHE | V9X_HUB_L2_FRAGMENT |
                        V9X_HUB_L2_ID_ACCESS_1);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_VM_L2_CNTL2, 0xfffffffful,
                        V9X_HUB_L2_INVALIDATE_ALL);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_VM_L2_CNTL3, 0ul,
                        V9X_HUB_L2_CNTL3_VALUE);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_VM_L2_CNTL4, 0ul,
                        V9X_HUB_L2_CNTL4_VALUE);

    /* enable_system_domain. */
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_CTX0_CNTL,
                        ~(V9X_HUB_CTX_DEPTH_MASK | V9X_HUB_CTX_BLOCK_MASK |
                          V9X_HUB_CTX_RETRY),
                        V9X_HUB_CTX_ENABLE);

    /* disable_identity_aperture. */
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_ID_LOW_LO, 0ul,
                        V9X_HUB_ID_LOW_LO_VALUE);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_ID_LOW_HI, 0ul,
                        V9X_HUB_ID_LOW_HI_VALUE);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_ID_HIGH_LO, 0ul, 0ul);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_ID_HIGH_HI, 0ul, 0ul);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_ID_PHYS_LO, 0ul, 0ul);
    count = v9x_hub_put(ops, count, V9X_GFXHUB9_ID_PHYS_HI, 0ul, 0ul);

    /* program_invalidation. */
    for (engine = 0u; engine < V9X_HUB_INV_ENGINES; ++engine) {
        count = v9x_hub_put(ops, count, V9X_GFXHUB9_INV_ENG0_RANGE_LO +
                            engine * V9X_HUB_INV_ENGINE_STRIDE, 0ul,
                            V9X_HUB_INV_RANGE_LO);
        count = v9x_hub_put(ops, count, V9X_GFXHUB9_INV_ENG0_RANGE_HI +
                            engine * V9X_HUB_INV_ENGINE_STRIDE, 0ul,
                            V9X_HUB_INV_RANGE_HI);
    }

    return count;
}
