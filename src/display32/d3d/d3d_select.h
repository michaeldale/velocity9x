/*
 * Which Direct3D engine serves this chip: the one decision both
 * v9x_d3d_engine() (every call) and v9x_d3d_publish_engine() (DriverInit)
 * make, as a pure function so tests\host\test_d3d_select.c can hold it to
 * every engine type.
 *
 * Fail closed. An engine type with no implementation in this binary selects
 * nothing: no caps are published for it and every entry point declines. The
 * earlier publish-time default to the ViRGE is gone; it existed because
 * engine_type was unreadable at DriverInit, and dd16.c's
 * v9x_dd_stamp_engine_caps now stamps it before DriverInit for every chip
 * that has an engine descriptor.
 */
#ifndef VELOCITY9X_D3D_SELECT_H
#define VELOCITY9X_D3D_SELECT_H

#include "velocity9x/types.h"

#define V9X_D3D_SELECT_NONE     0ul
#define V9X_D3D_SELECT_SOFTWARE 1ul
#define V9X_D3D_SELECT_VIRGE    2ul
#define V9X_D3D_SELECT_GEN3     3ul
#define V9X_D3D_SELECT_MACH64   4ul
#define V9X_D3D_SELECT_RAGE2    5ul
#define V9X_D3D_SELECT_SIS6326  6ul
#define V9X_D3D_SELECT_MGA      7ul
#define V9X_D3D_SELECT_TDFX     8ul
#define V9X_D3D_SELECT_GEN75    9ul
/* The MGA engine with a 16-bit Z buffer only: the Mystique. */
#define V9X_D3D_SELECT_MGA16    10ul
/* The Gen3 engine type on a Gen4 part: the GM965. */
#define V9X_D3D_SELECT_GEN4     11ul
/* The Rage 128's 3D engine through the CCE. */
#define V9X_D3D_SELECT_R128     12ul
/* The Evergreen 3D engine through its command processor. */
#define V9X_D3D_SELECT_EVERGREEN 13ul
/* The Carrizo (GFX8) 3D engine through its command processor. */
#define V9X_D3D_SELECT_VI        14ul
/* The RIVA 128's D3D object (class 17h). */
#define V9X_D3D_SELECT_NV3       15ul
/* Ivy Bridge on the Gen7.5 engine: Haswell's draw code with one texture
 * stage per pass (docs\issues\2026-11-05-ivb-mobile-hang-in-3dmark2000-
 * game1.md). */
#define V9X_D3D_SELECT_GEN7      16ul
/* The RS690's R300-class 3D core, by register writes. */
#define V9X_D3D_SELECT_RS690     17ul
/* The HD 2600 XT's R6xx shader core, through the CP (d3d_r6.c). */
#define V9X_D3D_SELECT_R600      18ul
/* The GT218's Tesla 3D engine, on the 2D engine's channel (d3d_nv50.c). */
#define V9X_D3D_SELECT_NV50      19ul
/* The Radeon 9250's R200 3D engine, by register writes (d3d_rv280.c). */
#define V9X_D3D_SELECT_RV280     20ul
/* The Oland on the GCN engine: its two-stage limits (d3d_vi.c, step 4 of
 * docs\plans\ati-gcn-ps11.md), named by its identity bit. */
#define V9X_D3D_SELECT_VI_OLAND  21ul
/* Sandy Bridge on the Gen7.5 engine's entry points with the Gen6
 * builders, named by its identity bit (docs\plans\intel-sandybridge-
 * direct3d.md). */
#define V9X_D3D_SELECT_GEN6      22ul
/* The GeForce FX 5200's Rankine 3D engine, by push buffer (d3d_nv34.c,
 * Phase 4 of docs\plans\nvidia-nv34-3d.md). */
#define V9X_D3D_SELECT_NV34      23ul
/* The X600 on the RS690's engine: its limits add Z24S8 and the stencil
 * (d3d_rs690.c, docs\decisions\2026-12-09-rv380-x600-z24-stencil.md). */
#define V9X_D3D_SELECT_RS690_X600 24ul
/* VMware's SVGA3D, through the FIFO (d3d_svga.c). */
#define V9X_D3D_SELECT_SVGA3D    25ul
/* The Cezanne (GFX9) on the GCN engine: its own limits, the Oland's
 * DirectX 9 set less what GFX9 does not take yet (d3d_vi.c, Phase 5b of
 * docs\plans\ati-cezanne-gfx9-3d.md). */
#define V9X_D3D_SELECT_VI_GFX9   26ul
/* The Carrizo (GFX8) on the GCN engine: its own limits, the Oland's
 * DirectX 9 set as each piece passes on the t630 (d3d_vi.c, docs\plans\
 * ati-carrizo-dx9-3dmark03.md). Mullins has V9X_D3D_SELECT_VI. */
#define V9X_D3D_SELECT_VI_CARRIZO 27ul
/* Trinity on the Evergreen engine: its own limits, one texture stage
 * (d3d_eg.c, docs\plans\ati-terascale-ps11.md), named by its identity
 * bit. */
#define V9X_D3D_SELECT_EVERGREEN_TRINITY 28ul
/* The GeForce RTX 3080's Ampere 3D class on its graphics engine
 * (d3d_ga102.c, Step 5 of docs\plans\nvidia-ga102-3d.md). */
#define V9X_D3D_SELECT_GA102     29ul
/* The GeForce GT 630's Fermi 3D class on its graphics engine (d3d_gf108.c,
 * Phase 5 of docs\plans\nvidia-gf108-gt630.md). */
#define V9X_D3D_SELECT_GF108     30ul
/* The X1300 on the RS690's engine: its limits keep Z16 and one texture
 * stage, which is what has been measured on it (d3d_rs690.c). */
#define V9X_D3D_SELECT_RS690_X1300 31ul

/*
 * valid is non-zero when the descriptor carries V9X_DD_ENGINE_VALID. The
 * software rasterizer is chosen by capability, before validity, because it
 * serves chips whose descriptor names no engine at all. A hardware engine
 * needs a valid descriptor naming its type.
 */
v9x_u32 v9x_d3d_select_engine(int valid, v9x_u32 engine_type,
                              v9x_u32 engine_caps);

#endif
