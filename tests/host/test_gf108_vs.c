/* The GF108's vertex programs: the RTX 3080's cases, the thousand random ones
 * included, against the same interpreters, through this chip's registers and
 * encoder and its model. See src\chipsets\nvidia\gf108\gf108_vs.c. Its lines
 * say ga102_vs too, and come second. */
#include "velocity9x/gf108_d3d.h"
#include "gf108_sh_sim.h"
#define v9x_ga102_check_vs v9x_gf108_check_vs
#define v9x_ga102_check_vs11 v9x_gf108_check_vs11
#define v9x_ga102_check_fixed v9x_gf108_check_fixed
#define v9x_run_ga102_vs_tests v9x_run_gf108_vs_tests
#include "test_ga102_vs.c"
