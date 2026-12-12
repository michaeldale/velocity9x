#ifndef VELOCITY9X_HSW_PANEL_H
#define VELOCITY9X_HSW_PANEL_H
#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/panel_settings.h"

/* Hardware binding in the Intel display driver; host tests supply registers. */
v9x_u32 v9x_hsw_panel_read(v9x_u32 address);
void v9x_hsw_panel_write(v9x_u32 address, v9x_u32 value);
int v9x_hsw_panel_dell_pwm(void);

/* A null profile queries capabilities without changing hardware. */
v9x_u16 v9x_hsw_panel_controls(const v9x_u8 *profile);
void v9x_hsw_panel_restore(void);
void v9x_hsw_panel_readings(V9X_PANEL_READINGS *out);
#endif
