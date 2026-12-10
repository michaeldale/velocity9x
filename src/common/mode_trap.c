/*
 * The 16-colour trap repair's decision (velocity9x\mode_trap.h).
 */
#include "velocity9x/mode_trap.h"

v9x_u16 v9x_mode_trap_decide(v9x_u16 settings_depth, v9x_u16 driver_enabled,
                             v9x_u16 repairs, v9x_u16 has_target)
{
    /* A working Enable ends any run of repairs, whatever the depth: a 4 bpp
     * left after it is a choice, not the trap. */
    if (driver_enabled != 0u) {
        return repairs != 0u ? V9X_MODE_TRAP_CLEAR : V9X_MODE_TRAP_NONE;
    }
    if (settings_depth != V9X_MODE_TRAP_VGA_DEPTH || has_target == 0u) {
        return V9X_MODE_TRAP_NONE;
    }
    if (repairs >= V9X_MODE_TRAP_REPAIR_LIMIT) {
        return V9X_MODE_TRAP_GIVE_UP;
    }
    return V9X_MODE_TRAP_REPAIR;
}
