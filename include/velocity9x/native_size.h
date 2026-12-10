/*
 * The first logon after a fresh install: switch the desktop to the
 * display's own size (step 6 of docs\plans\display-native-modes.md,
 * decided by Michael 2026-12-09: automatically, no dialog).
 *
 * V9xSyncModes (tools\diag\settings_syncmodes.c) runs at every logon and
 * asks this module once per display instance. The size is V9XMODES.INI's
 * Display= line (modes16.c), and only a size a published row already
 * offers qualifies: outcome listed (a VBE row) or route-p (a panel row).
 * The switch is a live ChangeDisplaySettings, so a mode the driver
 * refuses leaves the desktop where it was. The answer is recorded on the
 * instance and never revisited, so the user's own later choice stands.
 *
 * Pure policy: no I/O, no OS.
 */
#ifndef VELOCITY9X_NATIVE_SIZE_H
#define VELOCITY9X_NATIVE_SIZE_H

#include "velocity9x/types.h"

/* Already decided on this instance: nothing to do. */
#define V9X_NATIVE_NONE            0u
/* The instance was in use before this build: leave its mode, mark it. */
#define V9X_NATIVE_MARK_EXISTING   1u
/* No published row has the display's size: mark it. */
#define V9X_NATIVE_MARK_UNOFFERED  2u
/* The desktop is at that size already: mark it. */
#define V9X_NATIVE_MARK_ALREADY    3u
/* Switch, then mark with the result. */
#define V9X_NATIVE_SWITCH          4u

/*
 * decided: the instance carries a recorded answer. fresh: the mode
 * synchroniser has never completed on this instance (no
 * V9xSyncGeneration), which is a new install. offered: Display= says
 * listed or route-p and a depth was found for it. same_size: the desktop
 * is at the display's size now.
 */
v9x_u16 v9x_native_size_decide(v9x_u16 decided, v9x_u16 fresh,
                               v9x_u16 offered, v9x_u16 same_size);

/*
 * The depth to switch at: the current one when a published row has the
 * display's size at it, else 16, else 32, else 8; 0 when none does.
 * has8/has16/has32: a published row of the display's size at that depth.
 */
v9x_u16 v9x_native_size_depth(v9x_u16 current_depth, v9x_u16 has8,
                              v9x_u16 has16, v9x_u16 has32);

#endif /* VELOCITY9X_NATIVE_SIZE_H */
