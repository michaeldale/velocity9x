/* The GF108's pixel shader 1.x programs: the RTX 3080's cases against the
 * same interpreter, through this chip's encoder and its model. See
 * include\velocity9x\gf108_d3d.h and gf108_sh_sim.h. */
#include "velocity9x/gf108_d3d.h"
#include "gf108_sh_sim.h"
/* The word after the colour; the later chips leave one out. */
#define DEPTH_REG  4ul
#define v9x_run_ga102_ps11_tests v9x_run_gf108_ps11_tests
#include "test_ga102_ps11.c"
