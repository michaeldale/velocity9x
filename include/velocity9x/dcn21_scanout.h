/*
 * DCN 2.1 flips on the Cezanne: HUBP0's primary surface address, taken at
 * OTG0's vertical update (src\chipsets\ati\soc15\dcn21_scanout.c, pure;
 * the register writes are engines\dcn21_scanout.c in the HAL).
 *
 * Boot 58's register read on M-VEYK4N (V9XRNAU-b58-scanout-1024.INI and
 * -800.INI) found HUBP0 the only pipe not blanked (DCHUBP_CNTL 100F0002h;
 * HUBP1-3 0x...1B, 2B, 3B with HUBP_BLANK_EN), OTG0 the only timing
 * generator with OTG_MASTER_EN (80010301h), and HUBPREQ0's primary
 * surface address low half 0 with the desktop at BAR0's start, which is
 * carve-out offset 0: an MC address, F4_0000_0000, not the system
 * physical 7_F000_0000 (whose low half is F0000000h). The high half was
 * not read; the HAL checks it before the first flip.
 *
 * Offsets: dcn_2_1_0_offset.h indices in DCN segment 34C0h (base index
 * 2), times four. The write order and the pending test are Linux v6.12
 * hubp2_program_surface_flip_and_addr and hubp2_is_flip_pending.
 */
#ifndef VELOCITY9X_DCN21_SCANOUT_H
#define VELOCITY9X_DCN21_SCANOUT_H

#include "velocity9x/types.h"
#include "velocity9x/psp12.h"

#define V9X_DCN21_HUBP0_DCHUBP_CNTL         0x0eaccul
#define V9X_DCN21_HUBPREQ0_PRIMARY_ADDRESS  0x0eb28ul
#define V9X_DCN21_HUBPREQ0_PRIMARY_HIGH     0x0eb2cul
#define V9X_DCN21_HUBPREQ0_FLIP_CONTROL     0x0eb6cul
#define V9X_DCN21_HUBPREQ0_EARLIEST_INUSE   0x0eb94ul
#define V9X_DCN21_HUBPREQ0_EARLIEST_HIGH    0x0eb98ul
#define V9X_DCN21_OTG0_CONTROL              0x14004ul
#define V9X_DCN21_OTG0_STATUS               0x14024ul
#define V9X_DCN21_OTG0_STATUS_POSITION      0x14028ul

/* Fields (dcn_2_1_0_sh_mask.h). */
#define V9X_DCN21_HUBP_BLANK_EN             0x00000001ul
#define V9X_DCN21_HUBP_DISABLE              0x00000004ul
#define V9X_DCN21_OTG_MASTER_EN             0x00000001ul
#define V9X_DCN21_OTG_V_BLANK               0x00000001ul
#define V9X_DCN21_SURFACE_FLIP_TYPE         0x00000002ul  /* 1 immediate */
#define V9X_DCN21_SURFACE_FLIP_PENDING      0x00000100ul
#define V9X_DCN21_ADDRESS_HIGH_MASK         0x0000fffful

/* A surface address must be 256-byte aligned, as on DCE (the address
 * registers' low byte is not an address bit the fetch uses). */
#define V9X_DCN21_SURFACE_ALIGN             0x100ul

/* Nonzero, with OUT the GPU address of heap offset OFFSET, when the offset
 * is aligned and inside the heap (HEAP the heap's GPU address, BYTES its
 * size) and the address does not carry out of the high half's 16 bits. */
int v9x_dcn21_flip_address(const struct v9x_soc15_addr *heap, v9x_u32 bytes,
                           v9x_u32 offset, struct v9x_soc15_addr *out);

/* Nonzero when the address HUBP0 holds (LOW, HIGH as read) lies inside
 * the heap: the HAL's model of where the screen is agrees with the
 * hardware's, so a flip it computes lands on the screen it means. */
int v9x_dcn21_scans_heap(const struct v9x_soc15_addr *heap, v9x_u32 bytes,
                         v9x_u32 low, v9x_u32 high);

/* hubp2_is_flip_pending: pending while SURFACE_FLIP_PENDING is set, or
 * while the address in use (EARLIEST_INUSE) is not yet the one
 * requested. */
int v9x_dcn21_flip_pending_state(v9x_u32 flip_control, v9x_u32 inuse_low,
                                 v9x_u32 inuse_high,
                                 const struct v9x_soc15_addr *requested);

#endif
