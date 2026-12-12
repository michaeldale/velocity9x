/*
 * The Cezanne's graphics CP (GC 9.3) brought up as V9XRNPS's
 * `cp bcast hub golden consts csb rlc mec` ran it on M-VEYK4N at boot 88,
 * the first ring the CP executed under Windows 98
 * (docs\decisions\2026-12-06-cezanne-psp-ring.md): the register list
 * before the ring and the ring's first program
 * (src\chipsets\ati\soc15\gfx9_cp.c, pure). The GFXHUB list is
 * gfxhub9.h's; the waits and the ring registers are the HAL's
 * (engines\eng_soc15.c), with the offsets here.
 *
 * Which of the probe's steps the CP needs is not measured; only that it
 * ran with all of them and did not without the MEC running. Linux does
 * every one, so the driver does too.
 */
#ifndef VELOCITY9X_GFX9_CP_H
#define VELOCITY9X_GFX9_CP_H

#include "velocity9x/types.h"
#include "velocity9x/psp12.h"
#include "velocity9x/gfxhub9.h"

/* GC registers, BAR5 offsets (gc_9_0_offset.h indices in GC segments
 * 2000h and A000h, times four). */
#define V9X_GFX9_GRBM_CNTL          0x08000ul
#define V9X_GFX9_GRBM_STATUS        0x08010ul
#define V9X_GFX9_CP_STAT            0x08680ul
#define V9X_GFX9_CP_ME_CNTL         0x086d8ul
#define V9X_GFX9_CP_RB0_RPTR        0x08700ul
#define V9X_GFX9_CP_RB_WPTR_DELAY   0x08704ul
#define V9X_GFX9_CP_MEC_CNTL        0x08234ul
#define V9X_GFX9_SH_MEM_BASES       0x08c28ul
#define V9X_GFX9_SH_MEM_CONFIG      0x08c34ul
#define V9X_GFX9_CP_RB0_BASE        0x0c100ul
#define V9X_GFX9_CP_RB0_CNTL        0x0c104ul
#define V9X_GFX9_CP_RB0_RPTR_ADDR   0x0c10cul
#define V9X_GFX9_CP_RB0_RPTR_ADDR_HI 0x0c110ul
#define V9X_GFX9_CP_RB_WPTR_POLL_LO 0x0c118ul
#define V9X_GFX9_CP_RB_WPTR_POLL_HI 0x0c11cul
#define V9X_GFX9_CP_DEVICE_ID       0x0c12cul
#define V9X_GFX9_CP_RB_VMID         0x0c144ul
#define V9X_GFX9_CP_RB0_WPTR        0x0c150ul
#define V9X_GFX9_CP_RB0_WPTR_HI     0x0c154ul
#define V9X_GFX9_CP_RB_DOORBELL     0x0c164ul
#define V9X_GFX9_CP_MAX_CONTEXT     0x0c2b8ul
#define V9X_GFX9_CP_RB0_BASE_HI     0x0c2c4ul
#define V9X_GFX9_SCRATCH_REG0       0x30100ul
#define V9X_GFX9_GRBM_GFX_INDEX     0x30800ul
#define V9X_GFX9_RLC_CNTL           0x3b000ul
#define V9X_GFX9_RLC_STAT           0x3b010ul
#define V9X_GFX9_RLC_CGCG_CGLS      0x3b124ul
#define V9X_GFX9_RLC_CSIB_ADDR_LO   0x3b288ul
#define V9X_GFX9_RLC_CSIB_ADDR_HI   0x3b28cul
#define V9X_GFX9_RLC_CSIB_LENGTH    0x3b290ul

/* Values (gc_9_0_sh_mask.h and gfx_v9_0.c). */
#define V9X_GFX9_RB0_CNTL_VALUE     0x0000080aul  /* RB_BUFSZ 10, RB_BLKSZ 8 */
#define V9X_GFX9_CP_HALTS           0x15000000ul  /* CE, PFP and ME halts */
#define V9X_GFX9_DOORBELL_EN        0x40000000ul
#define V9X_GFX9_MAX_CONTEXT_VALUE  7ul
#define V9X_GFX9_RPTR_ADDR_HI_MASK  0x0000fffful
#define V9X_GFX9_RLC_ENABLE_F32     0x00000001ul
#define V9X_GFX9_SCRATCH_BEFORE     0xcafedeadul
#define V9X_GFX9_SCRATCH_VALUE      0xdeadbeeful

/* The ring: 8 KiB (RB_BUFSZ 10 is 2^11 dwords); the first program fills
 * its first 1024 dwords and leaves WPTR there, as boot 88's did. */
#define V9X_GFX9_CP_RING_DWORDS     2048ul
#define V9X_GFX9_CP_PROGRAM_DWORDS  1024ul

/* The clear-state stream, generated (gfx9_clear_state.c). */
#define V9X_GFX9_CLEAR_STATE_DWORDS 904ul
extern const v9x_u32 v9x_gfx9_clear_state[V9X_GFX9_CLEAR_STATE_DWORDS];

#define V9X_GFX9_CP_INIT_OP_MAX     24u

/* The register list before the ring, in the probe's order: GRBM_GFX_INDEX
 * to broadcast; golden_settings_gc_9_1_rn; constants_init's GRBM_CNTL
 * read timeout and VMID 0's SH_MEM_CONFIG and SH_MEM_BASES; the RLC's
 * CSIB at CLEAR_STATE, the GPU address of a copy of the stream. The
 * GFXHUB list goes between the first operation and the rest, and the
 * RLC restart after the list; the caller does both. Returns the number
 * of operations. */
unsigned int v9x_gfx9_cp_init_ops(const struct v9x_soc15_addr *clear_state,
                                  struct v9x_soc15_reg_op *ops);

/* The ring's first program, gfx_v9_0_cp_gfx_start's packets and
 * gfx_v9_0_ring_test_ring's scratch write: the clear-state stream, SET_BASE
 * CE_PARTITION_BASE, VGT_INDEX_TYPE, SCRATCH_REG0 = DEADBEEFh, then one NOP
 * to V9X_GFX9_CP_PROGRAM_DWORDS. OUT has room for that many. Returns
 * V9X_GFX9_CP_PROGRAM_DWORDS. */
v9x_u32 v9x_gfx9_cp_ring_program(v9x_u32 *out);

/* A scratch test for a CP left running: SET_UCONFIG_REG SCRATCH_REG0 =
 * VALUE, three dwords written into RING (V9X_GFX9_CP_RING_DWORDS long) from
 * WPTR on, the index wrapping at the ring's end. Returns WPTR + 3: the
 * write pointer counts on and is never folded back, as Linux's ring->wptr
 * (the hardware takes it modulo the ring). */
#define V9X_GFX9_CP_SCRATCH_DWORDS  3ul
/* The later tests' values: this, ORed with the test's number. Unlike the
 * ring test's DEADBEEFh and the CAFEDEADh written before each, so a stale
 * value never reads as an answer. */
#define V9X_GFX9_CP_CHECK_BASE      0xc0de0000ul
v9x_u32 v9x_gfx9_cp_scratch_append(v9x_u32 *ring, v9x_u32 wptr,
                                   v9x_u32 value);

#endif
