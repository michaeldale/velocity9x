#include <stdio.h>
#include <string.h>
#define V9X_PANEL_PARSE
#include "velocity9x/hsw_panel.h"

static v9x_u32 registers[0xd0000 / 4];
static int dell, writes;
static unsigned failures;
#define REG(address) registers[(address) / 4]
#define CHECK(expr)                                                                          \
    do {                                                                                     \
        if (!(expr)) {                                                                       \
            ++failures;                                                                      \
            printf("FAIL panel line %u: %s\n", (unsigned)__LINE__, #expr);                   \
        }                                                                                    \
    } while (0)

v9x_u32 v9x_hsw_panel_read(v9x_u32 address) { return REG(address); }
void v9x_hsw_panel_write(v9x_u32 address, v9x_u32 value)
{
    ++writes;
    REG(address) = value;
}
int v9x_hsw_panel_dell_pwm(void) { return dell; }

unsigned v9x_run_hsw_panel_controls_tests(void)
{
    /* eDP selects pipe B; panel fitter 2 belongs to B. Pipe A is left alone. */
    unsigned char p[PF_COUNT];
    V9X_PANEL_READINGS before, reading;
    int previous_writes;
    v9x_u32 f = 0x69080, plane = 0x71180, palette = 0x4a800, pwm = 0xc8254;
    unsigned all =
        V9X_PANEL_LCD | V9X_PANEL_FITTER | V9X_PANEL_CSC | V9X_PANEL_LUT | V9X_PANEL_LIGHT;
    memset(registers, 0, sizeof(registers));
    REG(0x6f400) = 0x80005000;
    REG(0x6101c) = (319ul << 16) | 199;
    REG(0x6f000) = 1919;
    REG(0x6f00c) = 1079;
    REG(f) = 0xa0000000;
    REG(f - 12) = (1920ul << 16) | 1080;
    REG(plane) = 0x98000000;
    REG(0xc8250) = 0xc0000000;
    REG(pwm) = (4000ul << 16) | 3000;
    dell = 1;
    writes = 0;
    CHECK(v9x_hsw_panel_controls(NULL) == all && writes == 0);
    v9x_hsw_panel_readings(&before);
    CHECK(before.status == (V9X_PANEL_SIGNATURE | all) && writes == 0);
    CHECK(before.steps[PF_SIZE] == 3 && before.width == 1920 && before.height == 1080);
    CHECK(before.brightness_percent == 75 && before.steps[PF_LIGHT] == 14);
    CHECK(before.steps[PF_FILTER] == 1 && before.steps[PF_GAMMA] == 3);
    CHECK(before.steps[PF_RED] == 11 && before.steps[PF_GREEN] == 11 &&
          before.steps[PF_BLUE] == 11 && before.steps[PF_SATURATION] == 11 &&
          before.steps[PF_CONTRAST] == 7);
    panel_decode("2,6,9,7,5,1,1,10,5", p);
    CHECK(v9x_hsw_panel_controls(p) == all);
    CHECK(REG(f - 12) == ((1280ul << 16) | 960) && REG(f - 16) == ((320ul << 16) | 60));
    CHECK((REG(f) & 0x01800000) == 0x01000000 && (REG(pwm) & 65535) == 2000);
    CHECK((REG(plane) & 0x41000000) == 0x41000000 && REG(palette + 128 * 4) != 0);
    CHECK(REG(0x70180) == 0 && REG(0x49010) == 0);
    previous_writes = writes;
    v9x_hsw_panel_readings(&reading);
    CHECK(memcmp(&before, &reading, sizeof(reading)) == 0 && previous_writes == writes);
    v9x_hsw_panel_restore();
    CHECK(REG(f - 12) == ((1920ul << 16) | 1080) && REG(f - 16) == 0);
    CHECK((REG(pwm) & 65535) == 3000 && REG(plane) == 0x98000000 &&
          REG(palette + 128 * 4) == 0);
    CHECK(REG(0x49110) == 0 && (REG(f) & 0x01800000) == 0);
    /* A cloned or disconnected panel may never trigger a write. */
    REG(0x61400) = 0x80000000;
    writes = 0;
    CHECK(v9x_hsw_panel_controls(p) == 0 && writes == 0);
    v9x_hsw_panel_readings(&reading);
    CHECK(!reading.status && !reading.steps[PF_GAMMA] && !writes);
    REG(0x61400) = 0;
    REG(0x6f400) = 0;
    CHECK(v9x_hsw_panel_controls(p) == 0 && writes == 0);
    REG(0x6f400) = 0x80005000;
    /* Other subsystems, indexed colour, unknown active transforms. */
    dell = 0;
    REG(plane) = 0x85000000;
    REG(0x49110) = 0x12345678;
    CHECK(
        !(v9x_hsw_panel_controls(NULL) & (V9X_PANEL_CSC | V9X_PANEL_LIGHT | V9X_PANEL_LUT)));
    REG(plane) = 0xd8000000;
    REG(palette) = 0x123456;
    CHECK(!(v9x_hsw_panel_controls(NULL) & V9X_PANEL_LUT) && writes == 0);
    /* A valid OS edit made after Apply owns its register at Restore. */
    dell = 1;
    panel_decode("0,0,9,0,0,0,0,0,0", p);
    v9x_hsw_panel_controls(p);
    REG(pwm) = (4000ul << 16) | 1000;
    previous_writes = writes;
    v9x_hsw_panel_readings(&reading);
    CHECK(reading.brightness_percent == 25 && reading.steps[PF_LIGHT] == 4 &&
          !reading.steps[PF_GAMMA] && writes == previous_writes);
    v9x_hsw_panel_restore();
    CHECK((REG(pwm) & 65535) == 1000);
    panel_decode("2,6,9,7,17,1,1,10,5", p);
    CHECK(p[0] == 0 && p[4] == 0 && p[8] == 0);
    return failures;
}
