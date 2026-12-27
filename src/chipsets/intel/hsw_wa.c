/*
 * Gen7 and Gen7.5 render workarounds (velocity9x\intel_hsw_wa.h). Each
 * entry names the i915 workaround or function it is from.
 */
#include "velocity9x/intel_hsw_wa.h"

/* Registers (i915 v6.6 names). */
#define V9X_WA_3D_CHICKEN3              0x00002090ul
#define V9X_WA_RCS_MI_MODE              0x0000209cul /* RING_MI_MODE(RCS) */
#define V9X_WA_FF_THREAD_MODE           0x000020a0ul
#define V9X_WA_INSTPM                   0x000020c0ul
#define V9X_WA_RCS_MODE_GEN7            0x0000229cul /* RING_MODE_GEN7(RCS) */
#define V9X_WA_GAM_ECOCHK               0x00004090ul
#define V9X_WA_IVB_CHICKEN3             0x0004200cul
#define V9X_WA_CACHE_MODE_0_GEN7        0x00007000ul
#define V9X_WA_CACHE_MODE_1             0x00007004ul
#define V9X_WA_GT_MODE                  0x00007008ul
#define V9X_WA_COMMON_SLICE_CHICKEN1    0x00007010ul
#define V9X_WA_MBCUNIT_SNPCR            0x0000900cul
#define V9X_WA_SQ_CHICKEN_MBCUNIT       0x00009030ul
#define V9X_WA_UCGCTL2                  0x00009404ul
#define V9X_WA_L3CNTLREG1               0x0000b01cul
#define V9X_WA_L3_CHICKEN_MODE          0x0000b030ul
#define V9X_WA_L3SQCREG4                0x0000b034ul
#define V9X_WA_HSW_SCRATCH1             0x0000b038ul
#define V9X_WA_HALF_SLICE_CHICKEN1      0x0000e100ul
#define V9X_WA_HALF_SLICE_CHICKEN1_GT2  0x0000f100ul
#define V9X_WA_HSW_HALF_SLICE_CHICKEN3  0x0000e184ul
#define V9X_WA_ROW_CHICKEN2             0x0000e4f4ul
#define V9X_WA_ROW_CHICKEN2_GT2         0x0000f4f4ul

/* Bits and values. */
#define V9X_WA_SF_DISABLE_OBJEND_CULL   0x00000400ul /* bit 10 */
#define V9X_WA_ASYNC_FLIP_PERF_DISABLE  0x00004000ul /* bit 14 */
#define V9X_WA_FF_SCHED_MASK            0x00077070ul
#define V9X_WA_FF_VS_REF_CNT_FFME       0x00008000ul /* bit 15 */
#define V9X_WA_INSTPM_FORCE_ORDERING    0x00000080ul /* bit 7 */
#define V9X_WA_TLB_INVALIDATE_EXPLICIT  0x00002000ul /* bit 13 */
#define V9X_WA_REPLAY_MODE              0x00000800ul /* bit 11 */
#define V9X_WA_ECOCHK_ARB_PRIO_SOL      0x00000040ul /* bit 6 */
#define V9X_WA_DGMG_REQ_OUT_FIX_DISABLE 0x00000020ul /* bit 5 */
#define V9X_WA_DGMG_DONE_FIX_DISABLE    0x00000004ul /* bit 2 */
#define V9X_WA_RC_OP_FLUSH_ENABLE       0x00000001ul /* bit 0 */
#define V9X_WA_HIZ_RAW_STALL_OPT_DISABLE 0x00000004ul /* bit 2 */
#define V9X_WA_SUBSPAN_COLLECT_DISABLE  0x00000040ul /* bit 6 */
#define V9X_WA_WIZ_HASHING_MASK         0x00000280ul /* bits 9 and 7 */
#define V9X_WA_WIZ_HASHING_16X4         0x00000200ul
#define V9X_WA_RHWO_OPT_DISABLE_IN_RCC  0x00000400ul /* bit 10 */
#define V9X_WA_SNPCR_MASK               0x00600000ul /* bits 22:21 */
#define V9X_WA_SNPCR_MED                0x00200000ul
#define V9X_WA_SQINTMOB                 0x00000800ul /* bit 11 */
#define V9X_WA_RCZUNIT_GATE_DISABLE     0x00002000ul /* bit 13 */
#define V9X_WA_L3_CONTROL               0x3c47ff8cul
#define V9X_WA_L3_CHICKEN_MODE_VALUE    0x20000000ul
#define V9X_WA_URB_READ_CAM_MATCH_DISABLE 0x08000000ul /* bit 27 */
#define V9X_WA_L3_DATA_ATOMICS_DISABLE  0x08000000ul /* bit 27 */
#define V9X_WA_PSD_SINGLE_PORT_DISPATCH 0x00000008ul /* bit 3 */
#define V9X_WA_SAMPLE_C_PERFORMANCE     0x00000200ul /* bit 9 */
#define V9X_WA_DOP_CLOCK_GATING_DISABLE 0x00000001ul /* bit 0 */

#define V9X_WA_MASK(offset, bits, values) \
    { (offset), V9X_INTEL_HSW_WA_MASKED, (bits), (values) }
#define V9X_WA_ENABLE(offset, bits)  V9X_WA_MASK((offset), (bits), (bits))
#define V9X_WA_DISABLE(offset, bits) V9X_WA_MASK((offset), (bits), 0ul)
#define V9X_WA_RMW(offset, clear, set) \
    { (offset), V9X_INTEL_HSW_WA_RMW, (clear), (set) }
#define V9X_WA_WRITE(offset, value) \
    { (offset), V9X_INTEL_HSW_WA_WRITE, 0ul, (value) }

/* GRAPHICS_VER 7, both chips: gen7_ctx_workarounds_init and
 * rcs_engine_wa_init's GRAPHICS_VER 7 and 6-7 parts. */
static const struct v9x_intel_hsw_wa v9x_wa_gen7[] = {
    /* gen7_ctx_workarounds_init */
    V9X_WA_ENABLE(V9X_WA_INSTPM, V9X_WA_INSTPM_FORCE_ORDERING),
    /* WaBCSVCSTlbInvalidationMode:ivb,vlv,hsw */
    V9X_WA_ENABLE(V9X_WA_RCS_MODE_GEN7,
                  V9X_WA_TLB_INVALIDATE_EXPLICIT | V9X_WA_REPLAY_MODE),
    /* WaDisable_RenderCache_OperationalFlush:ivb,vlv,hsw */
    V9X_WA_DISABLE(V9X_WA_CACHE_MODE_0_GEN7, V9X_WA_RC_OP_FLUSH_ENABLE),
    /* WaDisable4x2SubspanOptimization:ivb,hsw */
    V9X_WA_ENABLE(V9X_WA_CACHE_MODE_1, V9X_WA_SUBSPAN_COLLECT_DISABLE),
    /* GEN6_WIZ_HASHING_16x4 */
    V9X_WA_MASK(V9X_WA_GT_MODE, V9X_WA_WIZ_HASHING_MASK,
                V9X_WA_WIZ_HASHING_16X4),
    /* WaDisableAsyncFlipPerfMode:snb,ivb,hsw,vlv */
    V9X_WA_ENABLE(V9X_WA_RCS_MI_MODE, V9X_WA_ASYNC_FLIP_PERF_DISABLE)
};

/* Ivy Bridge: ivb_gt_workarounds_init, rcs_engine_wa_init's Ivy Bridge
 * part (GT1's PSD entry is v9x_wa_ivb_gt1), ivb_init_clock_gating. */
static const struct v9x_intel_hsw_wa v9x_wa_ivb[] = {
    /* WaDisableRHWOOptimizationForRenderHang:ivb, as v6.6 writes it: the
     * bit masked off. v4.4 wrote the bit with no mask half, which a masked
     * register ignores, so both leave it clear; v6.6's is followed as the
     * one Ivy Bridge has run on since. */
    V9X_WA_DISABLE(V9X_WA_COMMON_SLICE_CHICKEN1,
                   V9X_WA_RHWO_OPT_DISABLE_IN_RCC),
    /* WaApplyL3ControlAndL3ChickenMode:ivb */
    V9X_WA_WRITE(V9X_WA_L3CNTLREG1, V9X_WA_L3_CONTROL),
    V9X_WA_WRITE(V9X_WA_L3_CHICKEN_MODE, V9X_WA_L3_CHICKEN_MODE_VALUE),
    /* WaForceL3Serialization:ivb */
    V9X_WA_RMW(V9X_WA_L3SQCREG4, V9X_WA_URB_READ_CAM_MATCH_DISABLE, 0ul),
    /* WaDisableEarlyCull:ivb */
    V9X_WA_ENABLE(V9X_WA_3D_CHICKEN3, V9X_WA_SF_DISABLE_OBJEND_CULL),
    /* WaVSThreadDispatchOverride:ivb,vlv: every unit's dispatch to HW */
    V9X_WA_RMW(V9X_WA_FF_THREAD_MODE, V9X_WA_FF_SCHED_MASK, 0ul),
    /* WaDisableBackToBackFlipFix:ivb */
    V9X_WA_WRITE(V9X_WA_IVB_CHICKEN3, V9X_WA_DGMG_REQ_OUT_FIX_DISABLE |
                                          V9X_WA_DGMG_DONE_FIX_DISABLE),
    /* DOP clock gating off; GT2 writes both registers */
    V9X_WA_ENABLE(V9X_WA_ROW_CHICKEN2, V9X_WA_DOP_CLOCK_GATING_DISABLE),
    /* WaDisableRCZUnitClockGating:ivb */
    V9X_WA_WRITE(V9X_WA_UCGCTL2, V9X_WA_RCZUNIT_GATE_DISABLE),
    /* WaCatErrorRejectionIssue:ivb */
    V9X_WA_RMW(V9X_WA_SQ_CHICKEN_MBCUNIT, 0ul, V9X_WA_SQINTMOB),
    /* GEN6_MBC_SNPCR_MED */
    V9X_WA_RMW(V9X_WA_MBCUNIT_SNPCR, V9X_WA_SNPCR_MASK, V9X_WA_SNPCR_MED)
};

/* Ivy Bridge GT1: WaDisablePSDDualDispatchEnable:ivb. */
static const struct v9x_intel_hsw_wa v9x_wa_ivb_gt1[] = {
    V9X_WA_ENABLE(V9X_WA_HALF_SLICE_CHICKEN1, V9X_WA_PSD_SINGLE_PORT_DISPATCH)
};

/* Ivy Bridge GT2: DOP clock gating's second register. */
static const struct v9x_intel_hsw_wa v9x_wa_ivb_gt2[] = {
    V9X_WA_ENABLE(V9X_WA_ROW_CHICKEN2_GT2, V9X_WA_DOP_CLOCK_GATING_DISABLE)
};

/* Haswell: hsw_gt_workarounds_init (less HSW_ROW_CHICKEN3, which i915
 * itself doubts exists), rcs_engine_wa_init's Haswell part,
 * hsw_init_clock_gating's render entries; and Ivy Bridge GT1's
 * WaDisablePSDDualDispatchEnable, which i915 does not give Haswell. */
static const struct v9x_intel_hsw_wa v9x_wa_hsw[] = {
    /* L3 caching of data atomics disabled */
    V9X_WA_WRITE(V9X_WA_HSW_SCRATCH1, V9X_WA_L3_DATA_ATOMICS_DISABLE),
    /* WaVSRefCountFullforceMissDisable:hsw */
    V9X_WA_RMW(V9X_WA_FF_THREAD_MODE, V9X_WA_FF_VS_REF_CNT_FFME, 0ul),
    /* WaSampleCChickenBitEnable:hsw */
    V9X_WA_ENABLE(V9X_WA_HSW_HALF_SLICE_CHICKEN3,
                  V9X_WA_SAMPLE_C_PERFORMANCE),
    /* HiZ raw stall optimisation on */
    V9X_WA_DISABLE(V9X_WA_CACHE_MODE_0_GEN7, V9X_WA_HIZ_RAW_STALL_OPT_DISABLE),
    /* WaCatErrorRejectionIssue:hsw */
    V9X_WA_RMW(V9X_WA_SQ_CHICKEN_MBCUNIT, 0ul, V9X_WA_SQINTMOB),
    /* WaSwitchSolVfFArbitrationPriority:hsw */
    V9X_WA_RMW(V9X_WA_GAM_ECOCHK, 0ul, V9X_WA_ECOCHK_ARB_PRIO_SOL),
    /* The PSD's single port dispatch, in both half slices' registers
     * (2026-12-21). Dispatching on both ports, the M4800's HD 4600 drew
     * a paused UT2003 differently from frame to frame in 2x2 subspans:
     * its HUD's translucent layers, its trees' and ferns' alpha-tested
     * edges - a few pixels a frame at 102 PS threads, many at 204. With
     * it, 24 paused frames at 204 agreed on the HUD and the weapon;
     * 3DMark 2001 SE about 1 % lower (28502 against 28802-28990). */
    V9X_WA_ENABLE(V9X_WA_HALF_SLICE_CHICKEN1,
                  V9X_WA_PSD_SINGLE_PORT_DISPATCH),
    V9X_WA_ENABLE(V9X_WA_HALF_SLICE_CHICKEN1_GT2,
                  V9X_WA_PSD_SINGLE_PORT_DISPATCH)
};

#define V9X_WA_COUNT(list) ((v9x_u32)(sizeof(list) / sizeof((list)[0])))

static v9x_u32 v9x_wa_append(struct v9x_intel_hsw_wa *out, v9x_u32 used,
                             v9x_u32 max,
                             const struct v9x_intel_hsw_wa *list,
                             v9x_u32 count)
{
    v9x_u32 index;

    if (used == 0xfffffffful || count > max - used) {
        return 0xfffffffful;
    }
    for (index = 0ul; index < count; ++index) {
        out[used + index] = list[index];
    }
    return used + count;
}

v9x_u32 v9x_intel_hsw_workarounds(v9x_u8 chip, v9x_u16 gt1,
                                  struct v9x_intel_hsw_wa *out,
                                  v9x_u32 max)
{
    v9x_u32 used = 0ul;

    if (out == 0) {
        return 0ul;
    }
    if (chip != V9X_INTEL_HSW_WA_HASWELL &&
        chip != V9X_INTEL_HSW_WA_IVYBRIDGE) {
        return 0ul;
    }
    used = v9x_wa_append(out, used, max, v9x_wa_gen7,
                         V9X_WA_COUNT(v9x_wa_gen7));
    if (chip == V9X_INTEL_HSW_WA_IVYBRIDGE) {
        used = v9x_wa_append(out, used, max, v9x_wa_ivb,
                             V9X_WA_COUNT(v9x_wa_ivb));
        if (gt1) {
            used = v9x_wa_append(out, used, max, v9x_wa_ivb_gt1,
                                 V9X_WA_COUNT(v9x_wa_ivb_gt1));
        } else {
            used = v9x_wa_append(out, used, max, v9x_wa_ivb_gt2,
                                 V9X_WA_COUNT(v9x_wa_ivb_gt2));
        }
    } else {
        used = v9x_wa_append(out, used, max, v9x_wa_hsw,
                             V9X_WA_COUNT(v9x_wa_hsw));
    }
    return used == 0xfffffffful ? 0ul : used;
}

v9x_u32 v9x_intel_hsw_wa_value(const struct v9x_intel_hsw_wa *wa,
                               v9x_u32 current)
{
    if (wa->kind == V9X_INTEL_HSW_WA_MASKED) {
        return ((wa->clear & 0xfffful) << 16) | (wa->set & wa->clear);
    }
    if (wa->kind == V9X_INTEL_HSW_WA_RMW) {
        return (current & ~wa->clear) | wa->set;
    }
    return wa->set;
}

v9x_u16 v9x_intel_hsw_wa_holds(const struct v9x_intel_hsw_wa *wa,
                               v9x_u32 read)
{
    if (wa->kind == V9X_INTEL_HSW_WA_MASKED) {
        return (read & wa->clear) == (wa->set & wa->clear) ? V9X_TRUE :
                                                             V9X_FALSE;
    }
    if (wa->kind == V9X_INTEL_HSW_WA_RMW) {
        return (read & (wa->clear | wa->set)) == wa->set ? V9X_TRUE :
                                                           V9X_FALSE;
    }
    return read == wa->set ? V9X_TRUE : V9X_FALSE;
}
