#ifndef VELOCITY9X_INTEL_GM45_PANEL_H
#define VELOCITY9X_INTEL_GM45_PANEL_H

#include "velocity9x/panel_controls.h"

v9x_u16 v9x_gm45_panel(v9x_u16 operation, const v9x_u8 *profile,
                       V9X_PANEL_READINGS *out);

#endif
