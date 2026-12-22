#ifndef VELOCITY9X_INTEL_HSW_PANEL_H
#define VELOCITY9X_INTEL_HSW_PANEL_H

/*
 * Panel controls on Haswell: the first chip backend behind
 * velocity9x\panel_controls.h. src\chipsets\intel\hsw\hsw_panel.c holds the
 * register sequences and is OS-free; it reaches the chip only through the
 * three functions below, which the 16-bit driver supplies over the
 * engine's mapped register window (src\display16\intel_hsw_mmio16.c) and
 * the host test supplies over an array.
 */

#include "velocity9x/types.h"
#include "velocity9x/panel_controls.h"

/*
 * Shared by the Intel panel backends, which never run together (the driver
 * binds one adapter): the firmware's palette while a backend's own is
 * loaded, and the gamma presets' curves (1-5, 3 the identity). External
 * since GitHub PR 76, for the GM45 backend (gm45_panel.c); one copy each
 * keeps the 16-bit image's data within its budget.
 */
extern v9x_u32 v9x_intel_saved_palette[256];
v9x_u32 v9x_hsw_panel_gamma_entry(v9x_u16 preset, v9x_u16 index);

/* One dword at a GTTMMADR offset. */
v9x_u32 v9x_intel_hsw_panel_read(v9x_u32 offset);
void v9x_intel_hsw_panel_write(v9x_u32 offset, v9x_u32 value);
/* The graphics device's PCI subsystem id (vendor in 15:0), 0 unread. */
v9x_u32 v9x_intel_hsw_panel_subsystem(void);

/*
 * Discover the internal panel's route and, with a profile, apply it.
 * Returns the V9X_PANEL_CAP_* bits the route offers; a null profile only
 * reads. Every register the backend changes is remembered so that
 * restore can put back the firmware's value.
 */
v9x_u16 v9x_intel_hsw_panel_controls(const v9x_u8 *profile);

/* Put back every register the last apply changed and nothing has changed
 * since. Called before a BIOS mode set and before a new apply. */
void v9x_intel_hsw_panel_restore(void);

/* What each field shows now, reading through the backend's own override
 * to the firmware value it replaced. Writes nothing. */
void v9x_intel_hsw_panel_readings(V9X_PANEL_READINGS *out);

#endif /* VELOCITY9X_INTEL_HSW_PANEL_H */
