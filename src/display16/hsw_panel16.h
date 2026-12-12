#ifndef V9X_HSW_PANEL16_H
#define V9X_HSW_PANEL16_H
#include "velocity9x/leaf16.h"
#include "velocity9x/panel_settings.h"
extern unsigned long v9x_panel_mmio;
unsigned short V9X_LEAF_FAR v9x_panel_action(unsigned short operation);
void V9X_LEAF_FAR v9x_panel_release(void);
void V9X_LEAF_FAR v9x_panel_readings(V9X_PANEL_READINGS *out);
#endif
