#include <stdio.h>

#include "velocity9x/carrizo_sclk.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* M-XP7053's answers before Phase 2: features 5C8C08E4h (SclkDpmOn clear),
 * top level 7 (docs\decisions\2026-12-13-carrizo-sclk-dpm-phase1.md). */
#define CZ_FEATURES_OFF 0x5c8c08e4ul
/* The same after Phase 2's enable: 5CAC08E4h. */
#define CZ_FEATURES_ON  0x5cac08e4ul

static void test_first_open(void)
{
    struct v9x_ati_carrizo_sclk_plan plan;

    CHECK(v9x_ati_carrizo_sclk_plan(CZ_FEATURES_OFF, 7ul, &plan) ==
          V9X_STATUS_OK);
    CHECK(plan.enable == V9X_TRUE);
    CHECK(plan.level == V9X_ATI_CARRIZO_SCLK_TARGET_LEVEL);
    CHECK(plan.level == 4ul);
}

/* "renable will hang up SMU" (cz_dpm.c): never enable twice. */
static void test_already_on(void)
{
    struct v9x_ati_carrizo_sclk_plan plan;

    CHECK(v9x_ati_carrizo_sclk_plan(CZ_FEATURES_ON, 7ul, &plan) ==
          V9X_STATUS_OK);
    CHECK(plan.enable == V9X_FALSE);
    CHECK(plan.level == 4ul);
}

/* An SMU whose table stops below the target runs at its own top. */
static void test_short_table(void)
{
    struct v9x_ati_carrizo_sclk_plan plan;

    CHECK(v9x_ati_carrizo_sclk_plan(CZ_FEATURES_OFF, 2ul, &plan) ==
          V9X_STATUS_OK);
    CHECK(plan.level == 2ul);
    CHECK(v9x_ati_carrizo_sclk_plan(CZ_FEATURES_OFF, 0ul, &plan) ==
          V9X_STATUS_OK);
    CHECK(plan.level == 0ul);
}

/* A top level past the eight smu8 has is not an answer this understands:
 * nothing is sent. */
static void test_not_understood(void)
{
    struct v9x_ati_carrizo_sclk_plan plan;

    plan.enable = V9X_TRUE;
    plan.level = 3ul;
    CHECK(v9x_ati_carrizo_sclk_plan(CZ_FEATURES_OFF, 8ul, &plan) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(plan.enable == V9X_FALSE);
    CHECK(plan.level == 0ul);
    CHECK(v9x_ati_carrizo_sclk_plan(CZ_FEATURES_OFF, 0xfffffffful, &plan) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_ati_carrizo_sclk_plan(CZ_FEATURES_OFF, 7ul, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

unsigned int v9x_run_carrizo_sclk_tests(void)
{
    failures = 0u;
    test_first_open();
    test_already_on();
    test_short_table();
    test_not_understood();
    return failures;
}
