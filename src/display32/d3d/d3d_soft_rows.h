/*
 * The software rasterizer's rows shared with VelocityCore workers.
 *
 * VelocityCore (velcore.h in its own repository) runs code on processor cores
 * or hyperthreads Windows 98 leaves idle. d3d_soft.c converts each triangle
 * once and hands it over here. With n workers each processor draws every
 * (n + 1)th row (v9x_d3d_raster_triangle_rows), this one included. The batch
 * ends when all are done, so every fence the core relies on stays as it was.
 *
 * Off unless [Velocity9x] VelocityCore=1 in SYSTEM.INI, and compiled in only
 * when the HAL is built with V9X_VELOCITYCORE. This is a trial.
 */
#ifndef VELOCITY9X_D3D_SOFT_ROWS_H
#define VELOCITY9X_D3D_SOFT_ROWS_H

#include "d3d_internal.h"
#include "d3d_raster.h"

typedef struct v9x_soft_rows V9X_SOFT_ROWS;

/* What one batch draws with: the rasterizer's arguments, null for absent. */
typedef struct v9x_soft_rows_state {
    const V9X_D3D_RASTER_TARGET *target;
    const V9X_D3D_RASTER_DEPTH *depth;
    const V9X_D3D_RASTER_TEXTURE *texture;
    const V9X_D3D_RASTER_TEXTURE *texture1;
    const V9X_D3D_RASTER_ALPHA *alpha;
    const V9X_D3D_RASTER_ALPHA_TEST *alpha_test;
    const V9X_D3D_RASTER_FOG *fog;
    v9x_u32 specular;
} V9X_SOFT_ROWS_STATE;

#ifdef V9X_VELOCITYCORE

/* A Direct3D context of the calling process on the software engine was made
 * or destroyed. The first opens VelocityCore, the last closes it. */
void v9x_soft_rows_context_open(void);
void v9x_soft_rows_context_close(void);
/* That process is gone, and its client with it; nothing of it is touched. */
void v9x_soft_rows_process_gone(DWORD pid);

/* Null: draw this batch alone (no worker, too small, or memory a worker
 * cannot reach). Otherwise every triangle goes through next and draw. */
V9X_SOFT_ROWS *v9x_soft_rows_begin(const V9X_SOFT_ROWS_STATE *state,
                                   const V9X_R3D_VERTEX *vertices,
                                   DWORD triangle_count);
/* Where to write the next triangle's three vertices. */
V9X_D3D_RASTER_VERTEX *v9x_soft_rows_next(V9X_SOFT_ROWS *rows);
/* Hands it over and draws this processor's rows. The rasterizer's answer. */
int v9x_soft_rows_draw(V9X_SOFT_ROWS *rows);
/* Waits until the workers have drawn everything. */
void v9x_soft_rows_end(V9X_SOFT_ROWS *rows);

#else

#define v9x_soft_rows_context_open() ((void)0)
#define v9x_soft_rows_context_close() ((void)0)
#define v9x_soft_rows_process_gone(pid) ((void)(pid))
#define v9x_soft_rows_begin(state, vertices, count) ((V9X_SOFT_ROWS *)0)
#define v9x_soft_rows_next(rows) ((V9X_D3D_RASTER_VERTEX *)0)
#define v9x_soft_rows_draw(rows) (0)
#define v9x_soft_rows_end(rows) ((void)0)

#endif

#endif
