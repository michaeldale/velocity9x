#ifndef VELOCITY9X_PANEL_CONTROLS_H
#define VELOCITY9X_PANEL_CONTROLS_H

/*
 * Built-in panel controls: the chip-neutral half.
 *
 * Image size, scaling filter, backlight, contrast, saturation, gamma and
 * white balance for a laptop's internal panel, set from the "Velocity9x
 * Panel" tab and kept in SYSTEM.INI as one profile string. Everything here
 * is shared by the settings page (Win32), the 16-bit driver and the host
 * tests, and names no chip:
 *
 *   - the settings page writes the profile and asks the driver, through
 *     the V9X_DDPANEL DCI command, to apply it or to read back what the
 *     hardware shows;
 *   - src\display16\panel16.c reads the profile and calls the family's
 *     panel_controls hook (hw16.h), giving it back the panel before every
 *     BIOS mode set and reapplying it after;
 *   - a chip backend answers which fields it can drive (the
 *     V9X_PANEL_CAP_* bits) and maps the option indices below onto its
 *     own registers. The mobile Haswell HD 4600 is the first
 *     (src\chipsets\intel\hsw\hsw_panel.c).
 *
 * A new chip adds a backend and points its family's hook at it; the
 * protocol, the profile and the page stay as they are. Contributed by sdz
 * for the Dell Precision M4800 (GitHub PR 51), reworked into this split
 * (docs\plans\panel-controls.md).
 *
 * No enum: this header is compiled into the 16-bit and 32-bit images.
 */

#include "velocity9x/types.h"

/* V9X_DDPANEL's dwParam1. QUERY and APPLY answer one DWORD, READBACK a
 * V9X_PANEL_READINGS. RELEASE is the driver's own and never crosses DCI. */
#define V9X_PANEL_OP_QUERY 0x6a70u
#define V9X_PANEL_OP_APPLY 0x6a71u
#define V9X_PANEL_OP_READBACK 0x6a72u
#define V9X_PANEL_OP_RELEASE 0x6a73u

/* Every answer carries this in bits 15:8, so the page can tell a driver
 * that understood the command from one that returned zero. */
#define V9X_PANEL_SIGNATURE 0x5200u
#define V9X_PANEL_SIGNATURE_MASK 0xff00u

/* Capability bits, in the low byte of an answer. LCD: an internal panel is
 * live on a route the backend owns; the others are its control groups. */
#define V9X_PANEL_CAP_LCD 0x01u
#define V9X_PANEL_CAP_FITTER 0x02u
#define V9X_PANEL_CAP_CSC 0x04u
#define V9X_PANEL_CAP_LUT 0x08u
#define V9X_PANEL_CAP_LIGHT 0x10u
/* AUTO_ONLY: the fitter takes only its automatic modes, so SIZE offers
 * fill and preserve-aspect, and centred only with CENTER. The page hides
 * the options a backend did not name, and saturation with no CSC. */
#define V9X_PANEL_CAP_AUTO_ONLY 0x20u
/* RGB: contrast and the red, green and blue gains through the palette,
 * without a CSC (so no saturation). GM45 (gm45_panel.c). */
#define V9X_PANEL_CAP_RGB 0x40u
/* CENTER: a centred 1:1 image, made by moving the pipe's blank and sync
 * with the panel briefly off (gm45_panel.c's v9x_gm45_panel_centre). */
#define V9X_PANEL_CAP_CENTER 0x80u

/*
 * Profile fields, in profile order. Each holds an option index; 0 means
 * "use what the firmware set". The meaning of each index is the page's and
 * every backend's contract:
 *
 *   FILTER      1 medium, 2 sharp, 3 soft
 *   SIZE        1 centred 1:1, 2 preserve aspect, 3 fill, 4 4:3 for DOS
 *               sizes, 5 centred integer, 6 integer 4:3 for DOS sizes
 *   LIGHT       1..19: 10% to 100% in 5% steps
 *   CONTRAST    1..13: 70% to 130% in 5% steps, 7 is 100%
 *   SATURATION  1..16: 0% to 150% in 10% steps, 11 is 100%
 *   GAMMA       1..5: 0.8 to 1.2 in 0.1 steps, 3 is 1.0
 *   RED/GREEN/BLUE 1..11: 50% to 100% in 5% steps
 */
#define V9X_PANEL_FIELD_FILTER 0u
#define V9X_PANEL_FIELD_SIZE 1u
#define V9X_PANEL_FIELD_LIGHT 2u
#define V9X_PANEL_FIELD_CONTRAST 3u
#define V9X_PANEL_FIELD_SATURATION 4u
#define V9X_PANEL_FIELD_GAMMA 5u
#define V9X_PANEL_FIELD_RED 6u
#define V9X_PANEL_FIELD_GREEN 7u
#define V9X_PANEL_FIELD_BLUE 8u
#define V9X_PANEL_FIELD_COUNT 9u

#define V9X_PANEL_FILTER_MEDIUM 1u
#define V9X_PANEL_FILTER_MAX 3u
#define V9X_PANEL_SIZE_CENTRED 1u
#define V9X_PANEL_SIZE_ASPECT 2u
#define V9X_PANEL_SIZE_FILL 3u
#define V9X_PANEL_SIZE_DOS_4_3 4u
#define V9X_PANEL_SIZE_INTEGER 5u
#define V9X_PANEL_SIZE_INTEGER_DOS_4_3 6u
#define V9X_PANEL_LIGHT_MAX 19u
#define V9X_PANEL_CONTRAST_NEUTRAL 7u
#define V9X_PANEL_CONTRAST_MAX 13u
#define V9X_PANEL_SATURATION_NEUTRAL 11u
#define V9X_PANEL_SATURATION_MAX 16u
#define V9X_PANEL_GAMMA_NEUTRAL 3u
#define V9X_PANEL_GAMMA_MAX 5u
#define V9X_PANEL_GAIN_FULL 11u

/* SYSTEM.INI [Velocity9x.Panel] Settings=f,s,l,c,s,g,r,g,b */
#define V9X_PANEL_SECTION "Velocity9x.Panel"
#define V9X_PANEL_KEY "Settings"
#define V9X_PANEL_FILE "SYSTEM.INI"
/* Nine fields of at most two digits and eight commas, and the NUL. */
#define V9X_PANEL_PROFILE_CHARS 32u

/*
 * READBACK's reply, the same bytes in both images. status is a QUERY
 * answer; steps hold the option index each field shows now (0 unknown).
 * width/height are the fitted image, since several SIZE options can give
 * the same window; brightness_percent keeps a reading that falls between
 * two LIGHT steps.
 */
typedef struct v9x_panel_readings {
    v9x_u16 status;
    v9x_u16 width;
    v9x_u16 height;
    v9x_u8 steps[V9X_PANEL_FIELD_COUNT];
    v9x_u8 brightness_percent;
    v9x_u8 native_size;
    v9x_u8 reserved;
} V9X_PANEL_READINGS;
typedef char v9x_assert_panel_readings_is_18[
    (sizeof(V9X_PANEL_READINGS) == 18u) ? 1 : -1];

/* The largest index FIELD accepts, or 0 for a field number out of range. */
v9x_u8 v9x_panel_field_max(v9x_u16 field);

/*
 * Parse a profile string into V9X_PANEL_FIELD_COUNT indices. Anything but
 * exactly nine comma-separated indices, each within its field's range,
 * leaves every field 0: a damaged profile inherits the firmware entirely
 * rather than applying half of itself. Returns V9X_TRUE when any field is
 * set.
 */
v9x_u16 v9x_panel_profile_decode(const char *text, v9x_u8 *values);

/* Format VALUES as a profile string into TEXT, which holds at least
 * V9X_PANEL_PROFILE_CHARS. Returns V9X_TRUE when any field is set. */
v9x_u16 v9x_panel_profile_encode(const v9x_u8 *values, char *text);

#endif /* VELOCITY9X_PANEL_CONTROLS_H */
