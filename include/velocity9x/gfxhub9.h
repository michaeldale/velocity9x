/*
 * GC 9.3's GFXHUB (gfxhub_v1_0) as the Cezanne driver sets it up: Linux
 * v6.12's gfxhub_v1_0_gart_enable for VMID 0, as a register list
 * (src\chipsets\ati\soc15\gfxhub9.c, pure).
 *
 * V9XRNPS's `hub` switch wrote this list on M-VEYK4N at boots 86-88; the
 * CP ran with it at boot 88 (docs\decisions\2026-12-06-cezanne-psp-
 * ring.md). Alone it did not make the CP run (boot 86), and whether the CP
 * needs it at all is not measured; Linux sets it before the CP, so the
 * driver does.
 */
#ifndef VELOCITY9X_GFXHUB9_H
#define VELOCITY9X_GFXHUB9_H

#include "velocity9x/types.h"
#include "velocity9x/psp12.h"

/* gc_9_0_offset.h indices in GC segment 2000h, times four: BAR5 offsets. */
#define V9X_GFXHUB9_VM_L2_CNTL          0x0a100ul
#define V9X_GFXHUB9_VM_L2_CNTL2         0x0a104ul
#define V9X_GFXHUB9_VM_L2_CNTL3         0x0a108ul
#define V9X_GFXHUB9_VM_L2_STATUS        0x0a10cul
#define V9X_GFXHUB9_FAULT_CNTL2         0x0a120ul
#define V9X_GFXHUB9_FAULT_STATUS        0x0a12cul
#define V9X_GFXHUB9_FAULT_ADDR_LO       0x0a130ul
#define V9X_GFXHUB9_FAULT_ADDR_HI       0x0a134ul
#define V9X_GFXHUB9_FAULT_DEFAULT_LO    0x0a138ul
#define V9X_GFXHUB9_FAULT_DEFAULT_HI    0x0a13cul
#define V9X_GFXHUB9_ID_LOW_LO           0x0a144ul
#define V9X_GFXHUB9_ID_LOW_HI           0x0a148ul
#define V9X_GFXHUB9_ID_HIGH_LO          0x0a14cul
#define V9X_GFXHUB9_ID_HIGH_HI          0x0a150ul
#define V9X_GFXHUB9_ID_PHYS_LO          0x0a154ul
#define V9X_GFXHUB9_ID_PHYS_HI          0x0a158ul
#define V9X_GFXHUB9_VM_L2_CNTL4         0x0a15cul
#define V9X_GFXHUB9_CTX0_CNTL           0x0a200ul
#define V9X_GFXHUB9_INV_ENG17_REQ       0x0a2d0ul
#define V9X_GFXHUB9_INV_ENG17_ACK       0x0a318ul
#define V9X_GFXHUB9_INV_ENG0_RANGE_LO   0x0a31cul   /* engine n at + n * 8 */
#define V9X_GFXHUB9_INV_ENG0_RANGE_HI   0x0a320ul
#define V9X_GFXHUB9_CTX0_PT_BASE_LO     0x0a3acul
#define V9X_GFXHUB9_CTX0_PT_BASE_HI     0x0a3b0ul
#define V9X_GFXHUB9_CTX0_PT_START_LO    0x0a42cul
#define V9X_GFXHUB9_CTX0_PT_START_HI    0x0a430ul
#define V9X_GFXHUB9_CTX0_PT_END_LO      0x0a4acul
#define V9X_GFXHUB9_CTX0_PT_END_HI      0x0a4b0ul
#define V9X_GFXHUB9_DEFAULT_ADDR_LSB    0x0a5b0ul
#define V9X_GFXHUB9_DEFAULT_ADDR_MSB    0x0a5b4ul
#define V9X_GFXHUB9_MX_L1_TLB_CNTL      0x0a61cul

/* gmc_v9_0_flush_gpu_tlb by MMIO for VMID 0 on engine 17: the request
 * (PER_VMID_INVALIDATE_REQ bit 0, INVALIDATE_L2_PTES/PDE0-2 and L1_PTES),
 * then this bit in the ACK register. Acked on the first poll at boot 86. */
#define V9X_GFXHUB9_INV_REQ_VMID0       0x007c0001ul
#define V9X_GFXHUB9_INV_ACK_VMID0       0x00000001ul

/* Context 0's GART: 2 MiB at GPU address 0, 512 4 KiB pages, so its page
 * table is one 4 KiB page. */
#define V9X_GFXHUB9_GART_LAST_PAGE      0x1fful
#define V9X_GFXHUB9_PAGE_TABLE_BYTES    0x1000ul

/* One register write: new = (old & keep) | set. keep 0 is a plain write
 * and needs no read. */
struct v9x_soc15_reg_op {
    v9x_u32 offset;
    v9x_u32 keep;
    v9x_u32 set;
};

#define V9X_GFXHUB9_OP_MAX              64u

/* gfxhub_v1_0_gart_enable's writes for VMID 0, PAGE_TABLE being the
 * system physical address of a zeroed 4 KiB page (the page table, and
 * the default and fault page, as the probe used one page for all three).
 * The invalidation request follows the list, by the caller, with its ACK
 * polled. Returns the number of operations. */
unsigned int v9x_gfxhub9_gart_enable(const struct v9x_soc15_addr *page_table,
                                     struct v9x_soc15_reg_op *ops);

#endif
