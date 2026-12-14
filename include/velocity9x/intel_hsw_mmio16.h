#ifndef VELOCITY9X_INTEL_HSW_MMIO16_H
#define VELOCITY9X_INTEL_HSW_MMIO16_H

/*
 * Dword access to Haswell's GTTMMADR register window from the 16-bit
 * driver, for reads and writes that need no mini-VDD verb: the memory
 * clock for V9XHW.INI and the panel-controls backend. In
 * src\display16\intel_hsw_mmio16.c (LEAFCODE), so every declaration here
 * is far for the _TEXT callers in hsw_hw16.c and intel_hw16.c.
 */

#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"

/* GTTMMADR's linear address as HSW_ENGINE_OPEN mapped it, or 0 when the
 * engine closes or did not open. Nothing touches the window while 0. */
void V9X_LEAF_FAR v9x_intel_hsw_mmio16_bind(unsigned long linear);

/* MC_BIOS_REQ and MC_BIOS_DATA (velocity9x\intel_hsw.h); V9X_FALSE, both
 * 0, while the window is unbound. */
unsigned short V9X_LEAF_FAR v9x_intel_hsw_mmio16_mc_bios(unsigned long *request,
                                                         unsigned long *data);

/* The intel-gma family's panel_controls hook (hw16.h). */
unsigned short V9X_LEAF_FAR v9x_intel_panel_controls(
    const V9X_HW16_DEVICE *device, unsigned short operation,
    const unsigned char *profile, struct v9x_panel_readings *readings);

#endif /* VELOCITY9X_INTEL_HSW_MMIO16_H */
