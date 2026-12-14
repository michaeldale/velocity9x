/*
 * The "Velocity9x Panel" property-sheet page (settings_panel.c), for
 * settings_propsheet.c, which adds it after the Advanced page.
 */
#ifndef V9X_SETTINGS_PANEL_H
#define V9X_SETTINGS_PANEL_H

#include <windows.h>

/* Non-zero when the display driver reports an internal panel. */
int v9x_panel_present(void);

BOOL CALLBACK v9x_panel_dialog_proc(HWND dialog, UINT message, WPARAM wp,
                                    LPARAM lp);

#endif /* V9X_SETTINGS_PANEL_H */
