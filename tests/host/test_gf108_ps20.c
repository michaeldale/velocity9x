/* The GF108's pixel shader 2.0 and 1.x programs: the RTX 3080's cases, the
 * random ones included, against the same interpreter, through this chip's 63
 * registers, its encoder and its model. See src\chipsets\nvidia\gf108\
 * gf108_vs.c. Its lines say ga102_ps20 too, and come second. */
#include "velocity9x/gf108_d3d.h"
#include "gf108_sh_sim.h"
/* The word after the colour; the later chips leave one out. */
#define DEPTH_REG  4ul
#define v9x_ga102_check_ps20 v9x_gf108_check_ps20
#define v9x_run_ga102_ps20_tests v9x_run_gf108_ps20_tests
#include "test_ga102_ps20.c"
