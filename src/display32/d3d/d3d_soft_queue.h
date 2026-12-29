/*
 * The software renderer's draws queued for several processors.
 *
 * d3d_soft_rows.h shares one batch and waits at its end, and every processor
 * sets up every triangle to draw a few of its rows. Both cost too much for
 * small triangles. Here draws with different state follow one another in one
 * queue without a wait, and a processor owns whole bands of rows, so it skips
 * a triangle that touches none of its bands before any set-up.
 *
 * Each processor takes the triangles in order and alone writes its rows, so
 * the picture does not depend on how many there are or how fast each is. What
 * can break that is one draw reading what another writes; admission below
 * finds those cases.
 *
 * Pure logic: no Windows, no VelocityCore, no waiting. `ready` and `drawn` are
 * raised by the caller, which must use a locked instruction when processors
 * really share the queue (d3d_soft_rows.c says why). Not in the HAL yet:
 * docs\plans\software-d3d-batch-queue.md.
 */
#ifndef VELOCITY9X_D3D_SOFT_QUEUE_H
#define VELOCITY9X_D3D_SOFT_QUEUE_H

#include "d3d_raster.h"

/* Rows in a band, as a shift. */
#define V9X_SOFT_QUEUE_BAND_SHIFT 4ul
#define V9X_SOFT_QUEUE_BAND_ROWS (1ul << V9X_SOFT_QUEUE_BAND_SHIFT)

#define V9X_SOFT_QUEUE_CORES 8ul
/* Both powers of two: the counters run on and wrap. */
#define V9X_SOFT_QUEUE_TRIANGLES 256ul
#define V9X_SOFT_QUEUE_STATES 32ul
/* Surfaces remembered since the queue was last empty. */
#define V9X_SOFT_QUEUE_WRITTEN 8ul
#define V9X_SOFT_QUEUE_READ 32ul

/* What admission answers. */
#define V9X_SOFT_QUEUE_ADMITTED 1ul
/* A state slot is still in use: let the oldest triangles finish, ask again. */
#define V9X_SOFT_QUEUE_FULL 2ul
/* It would read or write what a queued draw still needs: finish the whole
 * queue, ask again. */
#define V9X_SOFT_QUEUE_CONFLICT 3ul
/* It samples what it draws into: finish the queue and draw it on one
 * processor. */
#define V9X_SOFT_QUEUE_ALONE 4ul
/* The rasterizer would refuse it. */
#define V9X_SOFT_QUEUE_REFUSED 5ul

/* One draw's state. Null for absent, as the rasterizer has it. */
typedef struct v9x_soft_queue_draw {
    const V9X_D3D_RASTER_TARGET *target;
    const V9X_D3D_RASTER_DEPTH *depth;
    const V9X_D3D_RASTER_TEXTURE *texture;
    const V9X_D3D_RASTER_TEXTURE *texture1;
    const V9X_D3D_RASTER_ALPHA *alpha;
    const V9X_D3D_RASTER_ALPHA_TEST *alpha_test;
    const V9X_D3D_RASTER_FOG *fog;
} V9X_SOFT_QUEUE_DRAW;

/* The same kept in the queue: the caller's is gone when its call returns. */
typedef struct v9x_soft_queue_state {
    V9X_SOFT_QUEUE_DRAW use; /* points into the members below */
    v9x_u32 end;             /* `ready` after the last triangle using it */
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_TEXTURE texture1;
    V9X_D3D_RASTER_ALPHA alpha;
    V9X_D3D_RASTER_ALPHA_TEST alpha_test;
    V9X_D3D_RASTER_FOG fog;
    V9X_D3D_RASTER_LEVEL mips[V9X_D3D_RASTER_MIPS_MAX];
    V9X_D3D_RASTER_LEVEL mips1[V9X_D3D_RASTER_MIPS_MAX];
} V9X_SOFT_QUEUE_STATE;

typedef struct v9x_soft_queue_triangle {
    v9x_u32 state;
    V9X_D3D_RASTER_VERTEX vertex[3];
} V9X_SOFT_QUEUE_TRIANGLE;

/* Memory a queued draw uses: [start, end), rows `pitch` bytes apart. */
typedef struct v9x_soft_queue_range {
    const v9x_u8 *start;
    const v9x_u8 *end;
    v9x_u32 pitch;
} V9X_SOFT_QUEUE_RANGE;

/* One processor's count, alone on its cache line. */
typedef struct v9x_soft_queue_part {
    volatile v9x_u32 drawn;
    v9x_u32 rest[15];
} V9X_SOFT_QUEUE_PART;

typedef struct v9x_soft_queue {
    volatile v9x_u32 ready;  /* triangles handed over, ever */
    v9x_u32 rest[15];
    V9X_SOFT_QUEUE_PART part[V9X_SOFT_QUEUE_CORES];
    v9x_u32 cores;
    v9x_u32 states;          /* states admitted, ever */
    v9x_u32 written_count;
    v9x_u32 read_count;
    V9X_SOFT_QUEUE_RANGE written[V9X_SOFT_QUEUE_WRITTEN];
    V9X_SOFT_QUEUE_RANGE read[V9X_SOFT_QUEUE_READ];
    V9X_SOFT_QUEUE_STATE state[V9X_SOFT_QUEUE_STATES];
    V9X_SOFT_QUEUE_TRIANGLE triangle[V9X_SOFT_QUEUE_TRIANGLES];
} V9X_SOFT_QUEUE;

/* `cores` is 1 to V9X_SOFT_QUEUE_CORES. Zero when it is not. */
int v9x_soft_queue_init(V9X_SOFT_QUEUE *queue, v9x_u32 cores);

/* Every processor has drawn everything handed over. */
int v9x_soft_queue_empty(const V9X_SOFT_QUEUE *queue);

/* Makes this the state of the triangles that follow, if it may join what is
 * queued: V9X_SOFT_QUEUE_*. Nothing changes unless it is ADMITTED. */
v9x_u32 v9x_soft_queue_admit(V9X_SOFT_QUEUE *queue,
                             const V9X_SOFT_QUEUE_DRAW *draw);

/* Where to write the next triangle's three vertices, or null while the queue
 * is full. It is handed over when the caller raises `ready` by one. */
V9X_D3D_RASTER_VERTEX *v9x_soft_queue_next(V9X_SOFT_QUEUE *queue);

/* The processors, as bits, whose bands the triangle touches. */
v9x_u32 v9x_soft_queue_touched(const V9X_D3D_RASTER_TARGET *target,
                               const V9X_D3D_RASTER_VERTEX *vertices,
                               v9x_u32 cores);

/* Draws one processor's bands of a triangle. Bands of all processors together
 * write what v9x_d3d_raster_triangle2 writes. */
void v9x_soft_queue_draw_bands(const V9X_SOFT_QUEUE_DRAW *draw,
                               const V9X_D3D_RASTER_VERTEX *vertices,
                               v9x_u32 core, v9x_u32 cores);

/* Draws `core`'s part of its next triangle. The caller then raises that
 * part's `drawn` by one. Zero, having drawn nothing, when it has caught up. */
int v9x_soft_queue_draw_next(const V9X_SOFT_QUEUE *queue, v9x_u32 core);

#endif
