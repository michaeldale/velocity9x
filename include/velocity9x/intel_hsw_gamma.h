#ifndef VELOCITY9X_INTEL_HSW_GAMMA_H
#define VELOCITY9X_INTEL_HSW_GAMMA_H

#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"

/* Whether this chip's gamma ramp is pipe A's legacy palette, written by the
 * next function (src\chipsets\intel\hsw\hsw_gamma.c). */
v9x_u16 V9X_LEAF_FAR v9x_intel_hsw_gamma_chip(v9x_u16 device_id);

/* TABLE is hw16.h load_gamma's: 256 red, 256 green, 256 blue. 1 when it is
 * the screen shows it (a straight one by going round the palette), 0 with
 * nothing written. */
v9x_u16 V9X_LEAF_FAR v9x_intel_hsw_load_gamma(v9x_u16 device_id,
                                              const v9x_u8 *table);

#endif
