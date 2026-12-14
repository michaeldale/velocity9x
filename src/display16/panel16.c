/*
 * Built-in panel controls in the display driver (src\display16\panel16.h):
 * the half every chip shares. It reads the profile the settings page saved
 * in SYSTEM.INI, answers the V9X_DDPANEL DCI command for dd16.c, and gives
 * the panel back to the firmware around every BIOS mode set, calling the
 * family's panel_controls hook (hw16.h) for the chip's own registers. It
 * touches no register itself.
 *
 * An OS boundary (scripts\check-tree.ps1) for GetPrivateProfileString; the
 * profile format is OS-free in src\common\panel_profile.c.
 * docs\plans\panel-controls.md has the design and what a new chip adds.
 */
#include <windows.h>

#include "panel16.h"

static unsigned short v9x_panel16_call(const V9X_HW16_DEVICE *device,
                                       unsigned short operation,
                                       const v9x_u8 *profile,
                                       V9X_PANEL_READINGS *readings)
{
    if (device == 0 || v9x_hw16.panel_controls == 0) {
        return 0u;
    }
    return v9x_hw16.panel_controls(device, operation, profile, readings);
}

/* The saved profile; every field 0 when there is none or it is damaged.
 * Returns V9X_TRUE when any field is set. */
static v9x_u16 v9x_panel16_profile(v9x_u8 *profile)
{
    char text[V9X_PANEL_PROFILE_CHARS];

    GetPrivateProfileString(V9X_PANEL_SECTION, V9X_PANEL_KEY, "", text,
                            sizeof(text), V9X_PANEL_FILE);
    return v9x_panel_profile_decode(text, profile);
}

unsigned short V9X_LEAF_FAR v9x_panel16_query(const V9X_HW16_DEVICE *device)
{
    return v9x_panel16_call(device, V9X_PANEL_OP_QUERY, 0, 0);
}

/* An empty profile still goes to the backend: applying nothing after
 * putting back the last apply is how "use firmware settings" takes
 * effect without a mode set. */
unsigned short V9X_LEAF_FAR v9x_panel16_apply(const V9X_HW16_DEVICE *device)
{
    v9x_u8 profile[V9X_PANEL_FIELD_COUNT];

    (void)v9x_panel16_profile(profile);
    return v9x_panel16_call(device, V9X_PANEL_OP_APPLY, profile, 0);
}

unsigned short V9X_LEAF_FAR v9x_panel16_readback(const V9X_HW16_DEVICE *device,
                                                 V9X_PANEL_READINGS *readings)
{
    v9x_u16 field;

    readings->status = 0u;
    readings->width = 0u;
    readings->height = 0u;
    for (field = 0u; field < V9X_PANEL_FIELD_COUNT; ++field) {
        readings->steps[field] = 0u;
    }
    readings->brightness_percent = 0u;
    readings->native_size = 0u;
    readings->reserved = 0u;
    return v9x_panel16_call(device, V9X_PANEL_OP_READBACK, 0, readings);
}

void V9X_LEAF_FAR v9x_panel16_release(const V9X_HW16_DEVICE *device)
{
    (void)v9x_panel16_call(device, V9X_PANEL_OP_RELEASE, 0, 0);
}

/* Nothing saved, nothing to reapply: the release before the mode set has
 * already put the firmware's state back, and no register is read. */
void V9X_LEAF_FAR v9x_panel16_reapply(const V9X_HW16_DEVICE *device)
{
    v9x_u8 profile[V9X_PANEL_FIELD_COUNT];

    if (!v9x_panel16_profile(profile)) {
        return;
    }
    (void)v9x_panel16_call(device, V9X_PANEL_OP_APPLY, profile, 0);
}
