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
#include "velocity9x/intel_hsw_gamma.h"
#include "velocity9x/intel_gm45_panel.h"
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
    if ((offset == 0x70000ul || offset == 0x71000ul) && REG(offset)) {
        REG(offset) = REG(offset) == 1ul ? 2ul : 1ul;
    }
    return REG(offset);
}

void v9x_intel_hsw_panel_write(v9x_u32 offset, v9x_u32 value)
{
    ++v9x_test_panel_writes;
    if (offset == 0x61204ul) {
        REG(0x61200) = (value & 1u) ? 0xc0000008ul : 0ul;
    }
    if ((offset == 0x70008ul || offset == 0x71008ul) && value == 0x80000000ul) {
        value |= 0x40000000ul;
    }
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

/* E4300, 1024x768 fitted to the internal 1280x800 display. */
static void v9x_test_panel_gm45(void)
{
    V9X_PANEL_READINGS reading;
    v9x_u8 profile[V9X_PANEL_FIELD_COUNT] = {2u, 2u, 9u};
    v9x_u16 status;

    memset(v9x_test_panel_registers, 0, sizeof(v9x_test_panel_registers));
    v9x_test_panel_subsystem_id = 0x024d1028ul;
    v9x_test_panel_writes = 0;
    REG(0x61180) = 0x82208300ul;
    REG(0x70008) = 0xc0000000ul;
    REG(0x71400) = 0x8224008eul;
    REG(0x61230) = 0x80000000ul;
    REG(0x61250) = 0xc0000000ul;
    REG(0x61254) = 0x00cb00cbul;
    REG(0x60000) = 0x058904fful;
    REG(0x6000c) = 0x0336031ful;
    REG(0x6001c) = 0x03ff02fful;
    status = v9x_gm45_panel(V9X_PANEL_OP_QUERY, profile, 0);
    CHECK((status & V9X_PANEL_CAP_LIGHT) != 0u);
    CHECK(v9x_test_panel_writes == 0);
    v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, 0);
    CHECK(REG(0x61230) == 0x89000000ul);
    CHECK(REG(0x61254) == 0x00cb0066ul);
    v9x_gm45_panel(V9X_PANEL_OP_READBACK, 0, &reading);
    CHECK(reading.brightness_percent == 100u);
    CHECK(reading.steps[V9X_PANEL_FIELD_FILTER] == 3u);
    CHECK(reading.steps[V9X_PANEL_FIELD_SIZE] == V9X_PANEL_SIZE_FILL);
    REG(0x70180) = 0x94000000ul;
    REG(0x6014) = 0x98046c00ul;
    REG(0x60004) = 0x058904fful;
    REG(0x60008) = 0x054f052ful;
    REG(0x60010) = 0x0336031ful;
    REG(0x60014) = 0x03280322ul;
    REG(0x70000) = 1u;
    REG(0x61200) = 0xc0000008ul;
    REG(0x61204) = 0xabcd0001ul;
    profile[1] = V9X_PANEL_SIZE_CENTRED;
    status = v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, 0);
    CHECK(status & V9X_PANEL_CAP_CENTER);
    CHECK(REG(0x61230) == 0u && REG(0x60000) == 0x058903fful);
    CHECK(REG(0x60004) == 0x0509047ful && REG(0x60008) == 0x04cf04aful);
    CHECK(REG(0x6000c) == 0x033602fful && REG(0x60010) == 0x0326030ful);
    CHECK(REG(0x60014) == 0x03180312ul);
    v9x_gm45_panel(V9X_PANEL_OP_READBACK, 0, &reading);
    CHECK(!reading.native_size && reading.steps[1] == V9X_PANEL_SIZE_FILL);
    v9x_gm45_panel(V9X_PANEL_OP_RELEASE, 0, 0);
    CHECK(REG(0x60000) == 0x058904fful && REG(0x60014) == 0x03280322ul);
    CHECK(REG(0x61230) == 0x80000000ul && REG(0x70008) == 0xc0000000ul);
    REG(0x61204) = 0u;
    v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, 0);
    CHECK(REG(0x60000) == 0x058904fful);
    REG(0x70000) = 0u;
    profile[1] = V9X_PANEL_SIZE_ASPECT;
    REG(0xa200) = 0x123456ul;
    profile[V9X_PANEL_FIELD_BLUE] = 1u;
    profile[V9X_PANEL_FIELD_GAMMA] = 5u;
    profile[V9X_PANEL_FIELD_CONTRAST] = 9u;
    v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, 0);
    CHECK(REG(0x70180) == 0x94000000ul && REG(0xa200) == 0x123456ul);
    REG(0x70000) = 1ul;
    status = v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, 0);
    CHECK((status & V9X_PANEL_CAP_RGB) && !(status & V9X_PANEL_CAP_CSC));
    CHECK(REG(0x70180) == 0xd4000000ul && REG(0xa3fc) == 0xffff80ul);
    CHECK((REG(0xa200) >> 16) > 128ul);
    REG(0x61254) = 0x00cb0044ul;
    v9x_gm45_panel(V9X_PANEL_OP_RELEASE, 0, 0);
    CHECK(REG(0x61230) == 0x80000000ul);
    CHECK(REG(0x61254) == 0x00cb0044ul);
    CHECK(REG(0x70180) == 0x94000000ul && REG(0xa200) == 0x123456ul);

    v9x_test_panel_writes = 0;
    REG(0x61100) = 0x80000000ul;
    CHECK(v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, 0) == 0u);
    REG(0x61100) = 0ul;
    REG(0x6001c) = 0x04ff031ful;
    v9x_test_panel_subsystem_id = 0ul;
    status = v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, &reading);
    CHECK(reading.native_size && !(status & V9X_PANEL_CAP_LIGHT));
    CHECK((status & V9X_PANEL_CAP_RGB) && REG(0x70180) == 0xd4000000ul);
    CHECK(REG(0x61254) == 0x00cb0044ul);
    v9x_gm45_panel(V9X_PANEL_OP_RELEASE, 0, 0);

    /* Non-Dell LVDS on B. Leave pipe A stopped, including its clock
     * and line counter, so using either by mistake fails this test. */
    REG(0x61180) = 0xc2208300ul;
    REG(0x70008) = REG(0x70180) = REG(0x6014) = REG(0x70000) = 0ul;
    REG(0x71008) = 0xc0000000ul;
    REG(0x71180) = 0x99000000ul;
    REG(0x6018) = 0x98046c00ul;
    REG(0x71000) = 1ul;
    REG(0x61000) = 0x058904fful;
    REG(0x6100c) = 0x0336031ful;
    REG(0x6101c) = 0x03ff02fful;
    REG(0x61230) = 0xa0000000ul;
    REG(0xaa00) = 0x112233ul;
    status = v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, &reading);
    CHECK((status & V9X_PANEL_CAP_RGB) && !(status & V9X_PANEL_CAP_LIGHT));
    CHECK(REG(0x71180) == 0xd9000000ul && REG(0xabfc) == 0xffff80ul);
    CHECK(REG(0x61230) == 0xa9000000ul && REG(0x61254) == 0x00cb0044ul);
    CHECK(REG(0x70180) == 0ul && REG(0xa200) == 0x123456ul);
    v9x_gm45_panel(V9X_PANEL_OP_RELEASE, 0, 0);
    CHECK(REG(0x71180) == 0x99000000ul && REG(0xaa00) == 0x112233ul);
    CHECK(REG(0x61230) == 0xa0000000ul);

    REG(0x61204) = 0xabcd0001ul;
    REG(0x61004) = REG(0x60004);
    REG(0x61008) = REG(0x60008);
    REG(0x61010) = REG(0x60010);
    REG(0x61014) = REG(0x60014);
    profile[1] = V9X_PANEL_SIZE_CENTRED;
    v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, 0);
    CHECK(REG(0x61000) == 0x058903fful && REG(0x61014) == 0x03180312ul);
    CHECK(REG(0x60000) == 0x058904fful && REG(0x70008) == 0ul);
    profile[1] = V9X_PANEL_SIZE_ASPECT;
    v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, 0);
    CHECK(REG(0x61000) == 0x058904fful && REG(0x61230) == 0xa9000000ul);
    v9x_gm45_panel(V9X_PANEL_OP_RELEASE, 0, 0);

    REG(0x700c0) = 0x04000000ul;
    CHECK(!(v9x_gm45_panel(V9X_PANEL_OP_QUERY, 0, 0) & V9X_PANEL_CAP_RGB));
    REG(0x700c0) = 0ul;
    REG(0x71180) = 0x89000000ul;
    CHECK(!(v9x_gm45_panel(V9X_PANEL_OP_QUERY, 0, 0) & V9X_PANEL_CAP_RGB));

    /* A matching curve on another pipe is still not ours to restore. */
    REG(0x71180) = 0x95000000ul;
    v9x_gm45_panel(V9X_PANEL_OP_APPLY, profile, 0);
    CHECK(REG(0x71180) == 0xd5000000ul);
    memcpy(&REG(0xa000), &REG(0xa800), 256u * sizeof(v9x_u32));
    REG(0x61180) = 0x82208300ul;
    REG(0x71180) = 0x01000000ul;
    REG(0x70180) = 0xd4000000ul;
    REG(0x70008) = 0xc0000000ul;
    REG(0x6014) = 0x98046c00ul;
    REG(0x70000) = 1ul;
    v9x_gm45_panel(V9X_PANEL_OP_RELEASE, 0, 0);
    CHECK(REG(0x70180) == 0xd4000000ul && REG(0xa3fc) == 0xffff80ul);
    REG(0x61180) = 0ul;
    CHECK(v9x_gm45_panel(V9X_PANEL_OP_QUERY, 0, 0) == 0u);
}

/*
 * The gamma ramp (hsw_gamma.c), from the registers IGLUT read on the
 * i5-4570 at 32 bpp: the plane outside the palette, a 256-colour one in it.
 */
static void v9x_test_hsw_gamma(void)
{
    static v9x_u8 table[768];
    unsigned index;

    for (index = 0u; index < 256u; ++index) {
        table[index] = (v9x_u8)index;
        table[256u + index] = (v9x_u8)(255u - index);
        table[512u + index] = 0x80u;
    }
    memset(v9x_test_panel_registers, 0, sizeof(v9x_test_panel_registers));
    REG(0x70008ul) = 0xc0000010ul;
    REG(0x70180ul) = 0x98000000ul;
    REG(0x7019cul) = 0x00300000ul;
    REG(0x4a000ul) = 0x007c9c3cul;
    v9x_test_panel_writes = 0;

    CHECK(v9x_intel_hsw_load_gamma(0x0412u, table) == 1u);
    CHECK(REG(0x4a000ul) == 0x0000ff80ul);
    CHECK(REG(0x4a200ul) == 0x00807f80ul);
    CHECK(REG(0x4a3fcul) == 0x00ff0080ul);
    CHECK(REG(0x4a400ul) == 0ul && REG(0x4a800ul) == 0ul);
    CHECK(REG(0x70180ul) == 0xd8000000ul);
    CHECK(REG(0x7019cul) == 0x00300000ul);
    CHECK(v9x_test_panel_writes == 258);

    /* The plane is through it already: the entries alone. */
    v9x_test_panel_writes = 0;
    CHECK(v9x_intel_hsw_load_gamma(0x0412u, table) == 1u);
    CHECK(v9x_test_panel_writes == 256);

    /* A straight ramp takes the plane out again, as the BIOS has it, and
     * leaves the entries. A second one finds nothing to do. */
    for (index = 0u; index < 768u; ++index) {
        table[index] = (v9x_u8)index;
    }
    v9x_test_panel_writes = 0;
    CHECK(v9x_intel_hsw_load_gamma(0x0412u, table) == 1u);
    CHECK(REG(0x70180ul) == 0x98000000ul);
    CHECK(REG(0x7019cul) == 0x00300000ul);
    CHECK(v9x_test_panel_writes == 2);
    CHECK(v9x_intel_hsw_load_gamma(0x0412u, table) == 1u);
    CHECK(v9x_test_panel_writes == 2);

    /* One entry off straight, and it is a ramp. */
    table[767] = 0xfeu;
    CHECK(v9x_intel_hsw_load_gamma(0x0412u, table) == 1u);
    CHECK(REG(0x70180ul) == 0xd8000000ul && REG(0x4a3fcul) == 0x00fffffeul);

    /* Nothing written: a plane or pipe that is off, a palette of ten bits
     * by either chip's register, IPS, no table, another chip. */
    v9x_test_panel_writes = 0;
    REG(0x70180ul) = 0x18000000ul;
    CHECK(v9x_intel_hsw_load_gamma(0x0412u, table) == 0u);
    REG(0x70180ul) = 0x98000000ul;
    REG(0x70008ul) = 0x80000010ul;
    CHECK(v9x_intel_hsw_load_gamma(0x0412u, table) == 0u);
    REG(0x70008ul) = 0xffffffffu;
    CHECK(v9x_intel_hsw_load_gamma(0x0162u, table) == 0u);
    REG(0x70008ul) = 0xc1000010ul;
    CHECK(v9x_intel_hsw_load_gamma(0x0162u, table) == 0u);
    REG(0x70008ul) = 0xc0000010ul;
    REG(0x4a480ul) = 1ul;
    CHECK(v9x_intel_hsw_load_gamma(0x0412u, table) == 0u);
    REG(0x4a480ul) = 0ul;
    REG(0x43408ul) = 0x80000000ul;
    CHECK(v9x_intel_hsw_load_gamma(0x0a0eu, table) == 0u);
    REG(0x43408ul) = 0ul;
    CHECK(v9x_intel_hsw_load_gamma(0x0412u, 0) == 0u);
    CHECK(v9x_intel_hsw_load_gamma(0x0416u, table) == 0u);
    CHECK(v9x_intel_hsw_load_gamma(0x27aeu, table) == 0u);
    CHECK(v9x_test_panel_writes == 0);

    CHECK(v9x_intel_hsw_load_gamma(0x0162u, table) == 1u);
    CHECK(v9x_intel_hsw_gamma_chip(0x0126u) != 0u);
    CHECK(v9x_intel_hsw_gamma_chip(0x0156u) != 0u);
    CHECK(v9x_intel_hsw_gamma_chip(0x0416u) == 0u);
    CHECK(v9x_intel_hsw_gamma_chip(0x2a42u) == 0u);
}

unsigned v9x_run_panel_controls_tests(void)
{
    v9x_test_panel_failures = 0u;
    v9x_test_panel_profile();
    v9x_test_panel_hsw();
    v9x_test_panel_gm45();
    v9x_test_hsw_gamma();
    return v9x_test_panel_failures;
}
