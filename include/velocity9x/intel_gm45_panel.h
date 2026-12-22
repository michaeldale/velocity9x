#ifndef VELOCITY9X_INTEL_GM45_PANEL_H
#define VELOCITY9X_INTEL_GM45_PANEL_H

#include "velocity9x/panel_controls.h"

/*
 * Panel controls on the GM45 (src\chipsets\intel\gm45_panel.c): one
 * V9X_PANEL_OP_* with the profile for APPLY and the readings for READBACK
 * (either may be null), through the register window the Haswell backend's
 * accessors reach. Returns the answer word, signature and capability bits,
 * or 0 when no internal panel is live on a route the backend owns.
 */
v9x_u16 v9x_gm45_panel(v9x_u16 operation, const v9x_u8 *profile,
                       V9X_PANEL_READINGS *out);

#endif
