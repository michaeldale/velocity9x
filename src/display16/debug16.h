#ifndef V9X_DISPLAY16_DEBUG16_H
#define V9X_DISPLAY16_DEBUG16_H

/* The debug output switch in the 16-bit driver (velocity9x\debug_switch.h).
 * Included after <windows.h>. */
#include "velocity9x/leaf16.h"

/* Nonzero unless SYSTEM.INI says DebugOutput=0. Read once. */
WORD V9X_LEAF_FAR v9x_debug16_on(void);

/* WritePrivateProfileString for a file that is debug output only: nothing
 * with the switch off. Its result was never used by the callers. */
void V9X_LEAF_FAR v9x_debug16_write(LPCSTR section, LPCSTR key, LPCSTR value,
                                    LPCSTR path);

#endif
