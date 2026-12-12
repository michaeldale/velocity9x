/* Operations carried by the private V9X_DDPANEL DCI command. */
#ifndef VELOCITY9X_PANEL_SETTINGS_H
#define VELOCITY9X_PANEL_SETTINGS_H

#define V9X_PANEL_QUERY 0x6a70
#define V9X_PANEL_APPLY 0x6a71
#define V9X_PANEL_READBACK 0x6a72
#define V9X_PANEL_SIGNATURE 0x5200
#define V9X_PANEL_LCD 1
#define V9X_PANEL_FITTER 2
#define V9X_PANEL_CSC 4
#define V9X_PANEL_LUT 8
#define V9X_PANEL_LIGHT 16
#define V9X_PANEL_SECTION "Velocity9x.Panel"
#define V9X_PANEL_KEY "Settings"
#define V9X_PANEL_FILE "SYSTEM.INI"

enum panel_field {
    PF_FILTER,
    PF_SIZE,
    PF_LIGHT,
    PF_CONTRAST,
    PF_SATURATION,
    PF_GAMMA,
    PF_RED,
    PF_GREEN,
    PF_BLUE,
    PF_COUNT
};

/* Shared Win16/Win32 DCI reply. Zero steps mean the hardware value is unknown.
 * Image dimensions describe the fitted result; several policies can produce it.
 * The brightness percentage preserves readings between selectable steps. */
typedef struct {
    unsigned short status, width, height;
    unsigned char steps[PF_COUNT], brightness_percent, native_size, reserved;
} V9X_PANEL_READINGS;
typedef char v9x_panel_readings_size[sizeof(V9X_PANEL_READINGS) == 18 ? 1 : -1];

/* Each field is a persisted option index, zero = inherit. A single profile write commits
 * the complete page. An absent, truncated or unknown profile inherits BIOS. */
#ifdef V9X_PANEL_PARSE
static const unsigned char panel_max[PF_COUNT] = {3, 6, 19, 13, 16, 5, 11, 11, 11};
static void panel_decode(const char *text, unsigned char *values)
{
    unsigned i, n;
    for (i = 0; i < PF_COUNT; i++) {
        n = 0;
        if (*text < '0' || *text > '9')
            break;
        do {
            n = n * 10 + (*text++ - '0');
            if (n > panel_max[i])
                goto invalid;
        } while (*text >= '0' && *text <= '9');
        values[i] = (unsigned char)n;
        if (i + 1 == PF_COUNT && !*text)
            return;
        if (*text++ != ',')
            break;
    }
invalid:
    for (i = 0; i < PF_COUNT; i++)
        values[i] = 0;
}
#endif
#endif
