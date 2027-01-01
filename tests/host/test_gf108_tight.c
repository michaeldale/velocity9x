/* test_gf108_ps20.c's cases through gf108_tight.c. A program that does not
 * fit there is counted, not failed; what does must be as right. */
#include "velocity9x/gf108_d3d.h"
#include "gf108_tight.h"
#include "gf108_sh_sim.h"
#define DEPTH_REG  4ul
#define GF108_TIGHT
#define v9x_ga102_check_ps20 v9x_gf108_tight_check_ps20
#define v9x_run_ga102_ps20_tests v9x_run_gf108_tight_tests
#include "test_ga102_ps20.c"
