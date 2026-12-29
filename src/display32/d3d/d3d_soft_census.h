/*
 * The software renderer's batch counts in the HAL (velocity9x\soft_census.h).
 * Measurement only: without V9X_SOFT_CENSUS_BUILD every entry here is nothing.
 */
#ifndef VELOCITY9X_D3D_SOFT_CENSUS_H
#define VELOCITY9X_D3D_SOFT_CENSUS_H

#include "d3d_internal.h"

#ifdef V9X_SOFT_CENSUS_BUILD

/* Around each DrawPrimitives2 call. The end also writes the report, at most
 * every ten seconds. */
void v9x_d3d_soft_census_call_begin(void);
void v9x_d3d_soft_census_call_end(void);
/* One batch drawn: its cycles from entry to exit, and those of them spent
 * making vertices. */
void v9x_d3d_soft_census_batch(const V9X_R3D_DRAW *draw,
                               const V9X_R3D_VERTEX *vertices,
                               DWORD triangle_count, DWORD whole,
                               DWORD convert);

#else

#define v9x_d3d_soft_census_call_begin() ((void)0)
#define v9x_d3d_soft_census_call_end() ((void)0)

#endif

#endif
