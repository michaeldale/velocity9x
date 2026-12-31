/*
 * The software rasterizer's rows shared with VelocityCore workers.
 *
 * VelocityCore (src\velocitycore) runs code on processor cores or hyperthreads
 * Windows 98 leaves idle. d3d_soft.c converts each triangle once and hands it
 * over here. With n workers each processor draws every (n + 1)th row
 * (v9x_d3d_raster_triangle_rows), this one included. The batch ends when all
 * are done, so every fence the core relies on stays as it was.
 *
 * n is what VelocityCore offers. Its driver is installed apart from this one;
 * with none, or no idle core, every batch is drawn alone.
 * [Velocity9x] VelocityCore=0 in SYSTEM.INI turns the sharing off.
 *
 * Direct3D's textures are surfaces, which the workers are given whole.
 * OpenGL's, Glide's and 3DCIF's are the DLLs' own memory: storage_alloc below
 * gives them some the workers can read.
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

/* A Direct3D context of the calling process on the software engine was made
 * or destroyed. The first opens VelocityCore, the last closes it. */
void v9x_soft_rows_context_open(void);
void v9x_soft_rows_context_close(void);
/* That process is gone, and its client with it; nothing of it is touched. */
void v9x_soft_rows_process_gone(DWORD pid);
/* The HAL enters the calling process. */
void v9x_soft_rows_loading(void);
/* The HAL leaves the calling process, which ends if `terminating`. */
void v9x_soft_rows_unloading(int terminating);

/* The render interface draws in the calling process: open until it ends, for
 * no context says when. Cheap when it is already. */
void v9x_soft_rows_hold(void);
/* Texture storage the workers can read, for the interface's callers. Null
 * when there are none, or it is used up: then the caller's own memory does,
 * drawn on this processor. free is 1 when the storage was from here. */
void *v9x_soft_rows_storage_alloc(DWORD bytes);
int v9x_soft_rows_storage_free(void *storage);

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

#endif
