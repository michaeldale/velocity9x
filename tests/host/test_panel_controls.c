/*
 * Built-in panel controls (velocity9x\panel_controls.h): the profile
 * string, and the Haswell backend against a register array standing in
 * for GTTMMADR. The backend cases are sdz's from GitHub PR 51, a Dell
 * Precision M4800 layout: eDP on pipe B through panel fitter 2, a
 * 1920x1080 panel.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/intel_hsw_panel.h"
#include "velocity9x/panel_controls.h"

#define V9X_TEST_PANEL_REGISTER_BYTES 0xd0000ul
#define V9X_TEST_PANEL_DELL_M4800 0x05cc1028ul

static v9x_u32 v9x_test_panel_registers[V9X_TEST_PANEL_REGISTER_BYTES / 4ul];
static v9x_u32 v9x_test_panel_subsystem_id;
static int v9x_test_panel_writes;
static unsigned v9x_test_panel_failures;

#define REG(offset) v9x_test_panel_registers[(offset) / 4ul]
#define CHECK(expr)                                                       \
    do {                                                                  \
        if (!(expr)) {                                                    \
            ++v9x_test_panel_failures;                                    \
            printf("FAIL panel line %u: %s\n", (unsigned)__LINE__, #expr); \
        }                                                                 \
    } while (0)

v9x_u32 v9x_intel_hsw_panel_read(v9x_u32 offset)
{
    return REG(offset);
}

void v9x_intel_hsw_panel_write(v9x_u32 offset, v9x_u32 value)
{
    ++v9x_test_panel_writes;
    REG(offset) = value;
}

v9x_u32 v9x_intel_hsw_panel_subsystem(void)
{
    return v9x_test_panel_subsystem_id;
}

static void v9x_test_panel_profile(void)
{
    v9x_u8 values[V9X_PANEL_FIELD_COUNT];
    char text[V9X_PANEL_PROFILE_CHARS];

    CHECK(v9x_panel_profile_decode("2,6,9,7,5,1,1,10,5", values) == V9X_TRUE);
    CHECK(values[V9X_PANEL_FIELD_FILTER] == 2u && values[V9X_PANEL_FIELD_SIZE] == 6u &&
          values[V9X_PANEL_FIELD_LIGHT] == 9u && values[V9X_PANEL_FIELD_GREEN] == 10u &&
          values[V9X_PANEL_FIELD_BLUE] == 5u);
    CHECK(v9x_panel_profile_encode(values, text) == V9X_TRUE);
    CHECK(strcmp(text, "2,6,9,7,5,1,1,10,5") == 0);

    /* The widest profile fits the buffer. */
    CHECK(v9x_panel_profile_decode("3,6,19,13,16,5,11,11,11", values) == V9X_TRUE);
    CHECK(v9x_panel_profile_encode(values, text) == V9X_TRUE);
    CHECK(strcmp(text, "3,6,19,13,16,5,11,11,11") == 0);
    CHECK(strlen(text) < V9X_PANEL_PROFILE_CHARS);

    /* All zero is valid and empty. */
    CHECK(v9x_panel_profile_decode("0,0,0,0,0,0,0,0,0", values) == V9X_FALSE);
    CHECK(v9x_panel_profile_encode(values, text) == V9X_FALSE);
    CHECK(strcmp(text, "0,0,0,0,0,0,0,0,0") == 0);

    /* Out of range, short, long, trailing text, empty: everything 0. */
    CHECK(v9x_panel_profile_decode("2,6,9,7,17,1,1,10,5", values) == V9X_FALSE);
    CHECK(values[0] == 0u && values[4] == 0u && values[8] == 0u);
    CHECK(v9x_panel_profile_decode("2,6,9,7,5,1,1,10", values) == V9X_FALSE);
    CHECK(values[0] == 0u);
    CHECK(v9x_panel_profile_decode("2,6,9,7,5,1,1,10,5,1", values) == V9X_FALSE);
    CHECK(v9x_panel_profile_decode("2,6,9,7,5,1,1,10,5x", values) == V9X_FALSE);
    CHECK(v9x_panel_profile_decode("", values) == V9X_FALSE);
    CHECK(values[0] == 0u && values[8] == 0u);
    CHECK(v9x_panel_profile_decode("4,0,0,0,0,0,0,0,0", values) == V9X_FALSE);

    CHECK(v9x_panel_field_max(V9X_PANEL_FIELD_LIGHT) == 19u);
    CHECK(v9x_panel_field_max(V9X_PANEL_FIELD_COUNT) == 0u);
}

static void v9x_test_panel_hsw(void)
{
    const v9x_u32 fitter = 0x69080ul;
    const v9x_u32 plane = 0x71180ul;
    const v9x_u32 palette = 0x4a800ul;
    const v9x_u32 pwm = 0xc8254ul;
    const v9x_u16 all = V9X_PANEL_CAP_LCD | V9X_PANEL_CAP_FITTER | V9X_PANEL_CAP_CSC |
                        V9X_PANEL_CAP_LUT | V9X_PANEL_CAP_LIGHT;
    v9x_u8 profile[V9X_PANEL_FIELD_COUNT];
    V9X_PANEL_READINGS before;
    V9X_PANEL_READINGS reading;
    int previous_writes;

    memset(v9x_test_panel_registers, 0, sizeof(v9x_test_panel_registers));
    REG(0x6f400ul) = 0x80005000ul;
    REG(0x6101cul) = (319ul << 16) | 199ul;
    REG(0x6f000ul) = 1919ul;
    REG(0x6f00cul) = 1079ul;
    REG(fitter) = 0xa0000000ul;
    REG(fitter - 12ul) = (1920ul << 16) | 1080ul;
    REG(plane) = 0x98000000ul;
    REG(0xc8250ul) = 0xc0000000ul;
    REG(pwm) = (4000ul << 16) | 3000ul;
    v9x_test_panel_subsystem_id = V9X_TEST_PANEL_DELL_M4800;
    v9x_test_panel_writes = 0;

    /* A query reads everything and writes nothing. */
    CHECK(v9x_intel_hsw_panel_controls(0) == all && v9x_test_panel_writes == 0);
    v9x_intel_hsw_panel_readings(&before);
    CHECK(before.status == (V9X_PANEL_SIGNATURE | all) && v9x_test_panel_writes == 0);
    CHECK(before.steps[V9X_PANEL_FIELD_SIZE] == 3u && before.width == 1920u &&
          before.height == 1080u);
    CHECK(before.brightness_percent == 75u && before.steps[V9X_PANEL_FIELD_LIGHT] == 14u);
    CHECK(before.steps[V9X_PANEL_FIELD_FILTER] == 1u &&
          before.steps[V9X_PANEL_FIELD_GAMMA] == 3u);
    CHECK(before.steps[V9X_PANEL_FIELD_RED] == 11u &&
          before.steps[V9X_PANEL_FIELD_GREEN] == 11u &&
          before.steps[V9X_PANEL_FIELD_BLUE] == 11u &&
          before.steps[V9X_PANEL_FIELD_SATURATION] == 11u &&
          before.steps[V9X_PANEL_FIELD_CONTRAST] == 7u);

    /* Apply: integer 4:3 of 320x200 on a 1080-line panel is 1280x960. */
    (void)v9x_panel_profile_decode("2,6,9,7,5,1,1,10,5", profile);
    CHECK(v9x_intel_hsw_panel_controls(profile) == all);
    CHECK(REG(fitter - 12ul) == ((1280ul << 16) | 960ul) &&
          REG(fitter - 16ul) == ((320ul << 16) | 60ul));
    CHECK((REG(fitter) & 0x01800000ul) == 0x01000000ul && (REG(pwm) & 65535ul) == 2000ul);
    CHECK((REG(plane) & 0x41000000ul) == 0x41000000ul && REG(palette + 128ul * 4ul) != 0ul);
    /* Pipe A's plane and CSC are not the panel's. */
    CHECK(REG(0x70180ul) == 0ul && REG(0x49010ul) == 0ul);

    /* Readback sees through the override and writes nothing. */
    previous_writes = v9x_test_panel_writes;
    v9x_intel_hsw_panel_readings(&reading);
    CHECK(memcmp(&before, &reading, sizeof(reading)) == 0 &&
          previous_writes == v9x_test_panel_writes);

    /* Restore puts every register back. */
    v9x_intel_hsw_panel_restore();
    CHECK(REG(fitter - 12ul) == ((1920ul << 16) | 1080ul) && REG(fitter - 16ul) == 0ul);
    CHECK((REG(pwm) & 65535ul) == 3000ul && REG(plane) == 0x98000000ul &&
          REG(palette + 128ul * 4ul) == 0ul);
    CHECK(REG(0x49110ul) == 0ul && (REG(fitter) & 0x01800000ul) == 0ul);

    /* A cloned or disconnected panel never sees a write. */
    REG(0x61400ul) = 0x80000000ul;
    v9x_test_panel_writes = 0;
    CHECK(v9x_intel_hsw_panel_controls(profile) == 0u && v9x_test_panel_writes == 0);
    v9x_intel_hsw_panel_readings(&reading);
    CHECK(reading.status == 0u && reading.steps[V9X_PANEL_FIELD_GAMMA] == 0u &&
          v9x_test_panel_writes == 0);
    REG(0x61400ul) = 0ul;
    REG(0x6f400ul) = 0ul;
    CHECK(v9x_intel_hsw_panel_controls(profile) == 0u && v9x_test_panel_writes == 0);
    REG(0x6f400ul) = 0x80005000ul;

    /* An unlisted machine gets no backlight; indexed colour and an unknown
     * active matrix keep the colour controls off. */
    v9x_test_panel_subsystem_id = 0x12341028ul;
    REG(plane) = 0x85000000ul;
    REG(0x49110ul) = 0x12345678ul;
    CHECK((v9x_intel_hsw_panel_controls(0) &
           (V9X_PANEL_CAP_CSC | V9X_PANEL_CAP_LIGHT | V9X_PANEL_CAP_LUT)) == 0u);
    REG(plane) = 0xd8000000ul;
    REG(palette) = 0x123456ul;
    CHECK((v9x_intel_hsw_panel_controls(0) & V9X_PANEL_CAP_LUT) == 0u &&
          v9x_test_panel_writes == 0);

    /* A change made by someone else after the apply owns its register at
     * restore. */
    v9x_test_panel_subsystem_id = V9X_TEST_PANEL_DELL_M4800;
    (void)v9x_panel_profile_decode("0,0,9,0,0,0,0,0,0", profile);
    (void)v9x_intel_hsw_panel_controls(profile);
    REG(pwm) = (4000ul << 16) | 1000ul;
    previous_writes = v9x_test_panel_writes;
    v9x_intel_hsw_panel_readings(&reading);
    CHECK(reading.brightness_percent == 25u && reading.steps[V9X_PANEL_FIELD_LIGHT] == 4u &&
          reading.steps[V9X_PANEL_FIELD_GAMMA] == 0u &&
          v9x_test_panel_writes == previous_writes);
    v9x_intel_hsw_panel_restore();
    CHECK((REG(pwm) & 65535ul) == 1000ul);
}

unsigned v9x_run_panel_controls_tests(void)
{
    v9x_test_panel_failures = 0u;
    v9x_test_panel_profile();
    v9x_test_panel_hsw();
    return v9x_test_panel_failures;
}
