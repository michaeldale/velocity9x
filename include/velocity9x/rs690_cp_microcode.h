#ifndef VELOCITY9X_RS690_CP_MICROCODE_H
#define VELOCITY9X_RS690_CP_MICROCODE_H

/*
 * The Radeon X1200's (RS690) command processor microcode, generated into
 * src\chipsets\ati\rs690\rs690_cp_microcode.c by
 * scripts\gen-rs690-microcode.ps1 from linux-firmware, under the MIT
 * licence (reproduced in that file). Pairs of dwords, the high one first:
 * CP_ME_RAM_DATAH, then CP_ME_RAM_DATAL (r100_cp_load_microcode).
 */
#include "velocity9x/types.h"

#define V9X_RS690_CP_MICROCODE_DWORDS 512u

extern const v9x_u32
    v9x_rs690_cp_microcode[V9X_RS690_CP_MICROCODE_DWORDS];

#endif
