/*
 * The 16-bit driver's half of the debug output switch (debug_switch.h): one
 * cached read of SYSTEM.INI, and a profile write that honours it.
 *
 * Only the write is withheld. The Intel captures read hardware as they go,
 * and what they read is kept in globals that later steps use, so each runs as
 * it always has and only its file is left out.
 *
 * LEAFCODE: called far from ddi.c, dd16.c and the Intel modules, each in a
 * segment of its own. It calls nothing but KERNEL, which is far.
 */
#define SetCursor V9xUserSetCursor
#include <windows.h>
#undef SetCursor

#include "velocity9x/debug_switch.h"
#include "debug16.h"

/* 0 until read, then V9X_DEBUG16_OFF or V9X_DEBUG16_ON. */
#define V9X_DEBUG16_OFF 1u
#define V9X_DEBUG16_ON  2u

static WORD v9x_debug16_state;

WORD V9X_LEAF_FAR v9x_debug16_on(void)
{
    if (v9x_debug16_state == 0u) {
        v9x_debug16_state =
            GetPrivateProfileInt(V9X_DEBUG_SECTION, V9X_DEBUG_KEY,
                                 V9X_DEBUG_DEFAULT, V9X_DEBUG_INI) != 0
                ? V9X_DEBUG16_ON
                : V9X_DEBUG16_OFF;
    }
    return v9x_debug16_state == V9X_DEBUG16_ON ? 1u : 0u;
}

void V9X_LEAF_FAR v9x_debug16_write(LPCSTR section, LPCSTR key, LPCSTR value,
                                    LPCSTR path)
{
    if (v9x_debug16_on() == 0u) {
        return;
    }
    (void)WritePrivateProfileString(section, key, value, path);
}
