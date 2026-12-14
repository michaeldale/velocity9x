#ifndef V9X_PANEL16_H
#define V9X_PANEL16_H

/*
 * Built-in panel controls in the display driver, for every chip
 * (velocity9x\panel_controls.h). src\display16\panel16.c, in LEAFCODE:
 * every entry is far, and the callers in _TEXT pass the device the PCI
 * scan matched because LEAFCODE cannot call back for it. Each answers 0
 * when the family has no panel_controls hook or the device no backend.
 */

#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/panel_controls.h"

/* V9X_DDPANEL's QUERY and APPLY: signature and capability bits. */
unsigned short V9X_LEAF_FAR v9x_panel16_query(const V9X_HW16_DEVICE *device);
unsigned short V9X_LEAF_FAR v9x_panel16_apply(const V9X_HW16_DEVICE *device);

/* V9X_DDPANEL's READBACK; READINGS is zeroed first. */
unsigned short V9X_LEAF_FAR v9x_panel16_readback(const V9X_HW16_DEVICE *device,
                                                 V9X_PANEL_READINGS *readings);

/* Before a BIOS mode set or a Disable: hand the firmware its panel back. */
void V9X_LEAF_FAR v9x_panel16_release(const V9X_HW16_DEVICE *device);

/* After a mode set or an Enable: apply the saved profile again, if any. */
void V9X_LEAF_FAR v9x_panel16_reapply(const V9X_HW16_DEVICE *device);

#endif /* V9X_PANEL16_H */
