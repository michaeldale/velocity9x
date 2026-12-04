/*
 * Gen7 and Gen7.5 (Ivy Bridge, Haswell) render workarounds: the register
 * writes Linux's i915 makes before it runs the render engine, which nothing
 * here made until 2026-12-04
 * (docs\issues\2026-12-04-ivb-3dmark99-fill-rate-hang.md).
 *
 * The HD 4000 in M-P2BQPT freezes in 3DMark 99's texture test after about
 * half a million batches: the render engine sits in a batch-ending
 * PIPE_CONTROL with INSTDONE's GAM bit busy, and the CPU's next read of a
 * GPU register never returns. Several of these workarounds are named for
 * that class of hang (WaDisableRHWOOptimizationForRenderHang,
 * WaDisable_RenderCache_OperationalFlush, WaForceL3Serialization).
 *
 * Pure: the lists and the value each write makes, host-tested; d3d_hsw.c
 * writes them before its initialising batch. Sources, Linux v6.6:
 * gt/intel_workarounds.c (gen7_ctx_workarounds_init,
 * ivb_gt_workarounds_init, hsw_gt_workarounds_init, rcs_engine_wa_init's
 * Ivy Bridge, Haswell and GRAPHICS_VER 7 parts) and intel_clock_gating.c
 * (ivb_init_clock_gating, hsw_init_clock_gating), register offsets and bits
 * from gt/intel_gt_regs.h, gt/intel_engine_regs.h and i915_reg.h. Display
 * and PCH clock gating, FBC and PSR entries are left out: this driver
 * runs none of those.
 */
#ifndef VELOCITY9X_INTEL_HSW_WA_H
#define VELOCITY9X_INTEL_HSW_WA_H

#include "velocity9x/types.h"

/* How an entry is written. MASKED: the register's high half is a write
 * mask for its low half, so the write is (mask << 16) | value and the
 * current value is not read. RMW: (current & ~clear) | set. WRITE: set. */
#define V9X_INTEL_HSW_WA_MASKED ((v9x_u16)0u)
#define V9X_INTEL_HSW_WA_RMW    ((v9x_u16)1u)
#define V9X_INTEL_HSW_WA_WRITE  ((v9x_u16)2u)

struct v9x_intel_hsw_wa {
    v9x_u32 offset;   /* MMIO byte offset */
    v9x_u16 kind;     /* V9X_INTEL_HSW_WA_* */
    v9x_u32 clear;    /* RMW: bits cleared; MASKED: the bits written */
    v9x_u32 set;      /* RMW, WRITE: bits set; MASKED: their new values */
};

/* Chips: velocity9x\intel_hsw_3d.h's V9X_HSW_3D_CHIP_* values. */
#define V9X_INTEL_HSW_WA_HASWELL   ((v9x_u8)0u)
#define V9X_INTEL_HSW_WA_IVYBRIDGE ((v9x_u8)1u)

#define V9X_INTEL_HSW_WA_MAX 32u

/* The entries for `chip` (GT1 when `gt1`), in i915's order, into `out`
 * (at most `max`). Returns the count; 0 for an unknown chip or too small
 * a list. */
v9x_u32 v9x_intel_hsw_workarounds(v9x_u8 chip, v9x_u16 gt1,
                                  struct v9x_intel_hsw_wa *out,
                                  v9x_u32 max);

/* The value an entry writes over `current`. */
v9x_u32 v9x_intel_hsw_wa_value(const struct v9x_intel_hsw_wa *wa,
                               v9x_u32 current);

/* Whether `read` shows the entry in effect: MASKED and RMW its bits, WRITE
 * the whole value. Some of these registers read back differently from
 * what was written; the caller only counts mismatches. */
v9x_u16 v9x_intel_hsw_wa_holds(const struct v9x_intel_hsw_wa *wa,
                               v9x_u32 read);

#endif
