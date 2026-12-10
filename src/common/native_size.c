/*
 * The first-logon switch to the display's own size
 * (velocity9x\native_size.h).
 */
#include "velocity9x/native_size.h"

v9x_u16 v9x_native_size_decide(v9x_u16 decided, v9x_u16 fresh,
                               v9x_u16 offered, v9x_u16 same_size)
{
    if (decided != 0u) {
        return V9X_NATIVE_NONE;
    }
    /* Before "offered": an owner who set a mode on an older build keeps
     * it even where the display's size became available. */
    if (fresh == 0u) {
        return V9X_NATIVE_MARK_EXISTING;
    }
    if (offered == 0u) {
        return V9X_NATIVE_MARK_UNOFFERED;
    }
    if (same_size != 0u) {
        return V9X_NATIVE_MARK_ALREADY;
    }
    return V9X_NATIVE_SWITCH;
}

v9x_u16 v9x_native_size_depth(v9x_u16 current_depth, v9x_u16 has8,
                              v9x_u16 has16, v9x_u16 has32)
{
    if ((current_depth == 8u && has8 != 0u) ||
        (current_depth == 16u && has16 != 0u) ||
        (current_depth == 32u && has32 != 0u)) {
        return current_depth;
    }
    /* 16 first: half the memory of 32, which matters on the 4 MiB cards
     * at a large size. */
    if (has16 != 0u) {
        return 16u;
    }
    if (has32 != 0u) {
        return 32u;
    }
    if (has8 != 0u) {
        return 8u;
    }
    return 0u;
}
