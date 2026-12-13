/*
 * Carrizo: the engine-clock level to ask the SMU for. Policy only; see
 * velocity9x\carrizo_sclk.h.
 */
#include "velocity9x/carrizo_sclk.h"

v9x_status v9x_ati_carrizo_sclk_plan(v9x_u32 feature_status,
                                     v9x_u32 max_level,
                                     struct v9x_ati_carrizo_sclk_plan *plan)
{
    if (plan == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    plan->enable = V9X_FALSE;
    plan->level = 0ul;

    /* GetMaxSclkLevel answers an index into smu8's eight levels; anything
     * past them means the message or the firmware is not what this was
     * measured against, so nothing is asked of it. */
    if (max_level >= V9X_ATI_CARRIZO_SCLK_LEVELS) {
        return V9X_STATUS_UNSUPPORTED;
    }

    plan->enable = (feature_status & V9X_ATI_CARRIZO_SCLK_DPM_ON) == 0ul ?
                       V9X_TRUE : V9X_FALSE;
    plan->level = max_level < V9X_ATI_CARRIZO_SCLK_TARGET_LEVEL ?
                      max_level : V9X_ATI_CARRIZO_SCLK_TARGET_LEVEL;
    return V9X_STATUS_OK;
}
