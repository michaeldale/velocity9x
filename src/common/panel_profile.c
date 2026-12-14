/*
 * The panel-controls profile string (velocity9x\panel_controls.h): parse
 * and format, shared by the settings page and the 16-bit driver. OS-free;
 * tested in tests\host\test_panel_controls.c.
 */
#include "velocity9x/panel_controls.h"

#define V9X_PANEL_DECIMAL_BASE 10u

static const v9x_u8 v9x_panel_field_limits[V9X_PANEL_FIELD_COUNT] = {
    V9X_PANEL_FILTER_MAX,
    V9X_PANEL_SIZE_INTEGER_DOS_4_3,
    V9X_PANEL_LIGHT_MAX,
    V9X_PANEL_CONTRAST_MAX,
    V9X_PANEL_SATURATION_MAX,
    V9X_PANEL_GAMMA_MAX,
    V9X_PANEL_GAIN_FULL,
    V9X_PANEL_GAIN_FULL,
    V9X_PANEL_GAIN_FULL
};

v9x_u8 v9x_panel_field_max(v9x_u16 field)
{
    if (field >= V9X_PANEL_FIELD_COUNT) {
        return 0u;
    }
    return v9x_panel_field_limits[field];
}

static void v9x_panel_profile_clear(v9x_u8 *values)
{
    v9x_u16 field;

    for (field = 0u; field < V9X_PANEL_FIELD_COUNT; ++field) {
        values[field] = 0u;
    }
}

static v9x_u16 v9x_panel_profile_any(const v9x_u8 *values)
{
    v9x_u16 field;

    for (field = 0u; field < V9X_PANEL_FIELD_COUNT; ++field) {
        if (values[field] != 0u) {
            return V9X_TRUE;
        }
    }
    return V9X_FALSE;
}

v9x_u16 v9x_panel_profile_decode(const char *text, v9x_u8 *values)
{
    v9x_u16 field;
    v9x_u16 value;

    for (field = 0u; field < V9X_PANEL_FIELD_COUNT; ++field) {
        if (*text < '0' || *text > '9') {
            v9x_panel_profile_clear(values);
            return V9X_FALSE;
        }
        value = 0u;
        while (*text >= '0' && *text <= '9') {
            value = (v9x_u16)(value * V9X_PANEL_DECIMAL_BASE +
                              (v9x_u16)(*text - '0'));
            ++text;
            if (value > v9x_panel_field_limits[field]) {
                v9x_panel_profile_clear(values);
                return V9X_FALSE;
            }
        }
        values[field] = (v9x_u8)value;

        /* A comma after every field but the last; the last ends the text. */
        if (field + 1u == V9X_PANEL_FIELD_COUNT) {
            if (*text != '\0') {
                v9x_panel_profile_clear(values);
                return V9X_FALSE;
            }
        } else {
            if (*text != ',') {
                v9x_panel_profile_clear(values);
                return V9X_FALSE;
            }
            ++text;
        }
    }
    return v9x_panel_profile_any(values);
}

v9x_u16 v9x_panel_profile_encode(const v9x_u8 *values, char *text)
{
    v9x_u16 field;
    v9x_u8 value;

    for (field = 0u; field < V9X_PANEL_FIELD_COUNT; ++field) {
        if (field != 0u) {
            *text++ = ',';
        }
        value = values[field];
        if (value >= V9X_PANEL_DECIMAL_BASE) {
            *text++ = (char)('0' + value / V9X_PANEL_DECIMAL_BASE);
        }
        *text++ = (char)('0' + value % V9X_PANEL_DECIMAL_BASE);
    }
    *text = '\0';
    return v9x_panel_profile_any(values);
}
