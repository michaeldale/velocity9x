/*
 * The 16-colour trap: what the boot-time repair does about it.
 *
 * When the display driver's Enable fails, Windows runs vga.drv for that
 * boot and stores BitsPerPixel=4 and Resolution=640,480 in
 * HKEY_CURRENT_CONFIG\Display\Settings. The INF's MODES\4\640,480 row
 * hands that depth to vga.drv, so every later boot is 16-colour VGA even
 * once the driver works, until someone changes the depth by hand
 * (docs\plans\display-native-modes.md, "The 16-colour trap").
 *
 * The repair runs in V9xSyncModes (tools\diag\settings_syncmodes.c), at
 * every logon. It puts back the mode the driver last enabled, which the
 * driver records as Active= in V9XMODES.INI after each successful Enable.
 * A repair written while vga.drv runs survives a normal restart and the
 * next boot comes up on the driver (86Box clone, 2026-12-10,
 * docs\decisions\2026-12-10-16-colour-trap-repair.md).
 *
 * Pure policy: no I/O, no OS.
 */
#ifndef VELOCITY9X_MODE_TRAP_H
#define VELOCITY9X_MODE_TRAP_H

#include "velocity9x/types.h"

/* Nothing to do. */
#define V9X_MODE_TRAP_NONE     0u
/* Put the last enabled mode back. */
#define V9X_MODE_TRAP_REPAIR   1u
/* Repaired this many times in a row with no Enable succeeding between:
 * the driver fails at that mode too, so stop and say so. */
#define V9X_MODE_TRAP_GIVE_UP  2u
/* The driver enabled: forget earlier repairs. */
#define V9X_MODE_TRAP_CLEAR    3u

/* One repair can be overwritten when Windows records the fallback at the
 * failing boot's shutdown rather than at the failure, which costs a second;
 * a third without the driver enabling between means the mode itself fails. */
#define V9X_MODE_TRAP_REPAIR_LIMIT 3u

/* The depth Windows stores for vga.drv. */
#define V9X_MODE_TRAP_VGA_DEPTH 4u

/*
 * settings_depth: BitsPerPixel from the current configuration, 0 when
 * absent or not a number. driver_enabled: the driver's last boot stage is
 * enable-ok (V9XBOOT.INI Stage=). repairs: repairs made since the driver
 * last enabled. has_target: the driver recorded a last enabled mode that
 * the current inventory still publishes.
 *
 * A 4 bpp setting with the driver's last Enable good is the user's own
 * choice, or another driver's business, and is left alone.
 */
v9x_u16 v9x_mode_trap_decide(v9x_u16 settings_depth, v9x_u16 driver_enabled,
                             v9x_u16 repairs, v9x_u16 has_target);

#endif /* VELOCITY9X_MODE_TRAP_H */
