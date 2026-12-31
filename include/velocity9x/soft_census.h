/*
 * What the software renderer's batches look like and what they cost, for step
 * 2 of docs\plans\software-d3d-batch-queue.md. Measurement only: the HAL has
 * it when built with V9X_SOFT_CENSUS_BUILD (d3d_soft_census.c) and not otherwise.
 *
 * Counting and formatting, no clock and no file. Times are the caller's, in
 * processor cycles, kept as thousands with the rest carried on.
 */
#ifndef VELOCITY9X_SOFT_CENSUS_H
#define VELOCITY9X_SOFT_CENSUS_H

#include "velocity9x/types.h"

/* Batches by their average triangle: up to 8, 16, 32, 64, 128, 256 and 1024
 * pixels, and larger. */
#define V9X_SOFT_CENSUS_SIZES 8ul
/* Calls by the batches drawn in them: 0, 1, 2, up to 4, 8, 16, 64, more. */
#define V9X_SOFT_CENSUS_CALLS 8ul

/* The trial's bar for sharing a batch (d3d_soft_rows.c). */
#define V9X_SOFT_CENSUS_SHARE_PIXELS 1000ul
#define V9X_SOFT_CENSUS_SHARE_TRIANGLE 128ul

/* Room for v9x_soft_census_text at its longest. */
#define V9X_SOFT_CENSUS_TEXT 4096ul

typedef struct v9x_soft_census_time {
    v9x_u32 thousands;
    v9x_u32 rest;
} V9X_SOFT_CENSUS_TIME;

typedef struct v9x_soft_census_sum {
    v9x_u32 batches;
    v9x_u32 triangles;
    v9x_u32 pixels_k;       /* thousands, with pixels_rest below that */
    v9x_u32 pixels_rest;
    V9X_SOFT_CENSUS_TIME whole;   /* the engine's draw entry */
    V9X_SOFT_CENSUS_TIME convert; /* ... of it, making the vertices */
} V9X_SOFT_CENSUS_SUM;

typedef struct v9x_soft_census {
    V9X_SOFT_CENSUS_SUM size[V9X_SOFT_CENSUS_SIZES];
    V9X_SOFT_CENSUS_SUM alone;     /* under the trial's bar */
    V9X_SOFT_CENSUS_SUM unreached; /* a texture a worker cannot reach */
    V9X_SOFT_CENSUS_SUM outside;   /* not in a DrawPrimitives2 call */
    v9x_u32 calls[V9X_SOFT_CENSUS_CALLS];
    v9x_u32 call_batches;          /* in the call going on */
    v9x_u32 in_call;
} V9X_SOFT_CENSUS;

typedef struct v9x_soft_census_batch {
    v9x_u32 triangles;
    v9x_u32 pixels;
    v9x_u32 whole;    /* cycles */
    v9x_u32 convert;
    v9x_u32 reached;  /* zero: a worker cannot read its texture */
} V9X_SOFT_CENSUS_BATCH;

void v9x_soft_census_clear(V9X_SOFT_CENSUS *census);
void v9x_soft_census_call_begin(V9X_SOFT_CENSUS *census);
void v9x_soft_census_call_end(V9X_SOFT_CENSUS *census);
void v9x_soft_census_add(V9X_SOFT_CENSUS *census,
                         const V9X_SOFT_CENSUS_BATCH *batch);

/* One "Key=value" line. Gives the new length; a line that does not fit in
 * `room` is left out whole. */
v9x_u32 v9x_soft_census_line(char *text, v9x_u32 length, v9x_u32 room,
                             const char *key, v9x_u32 value);
/* Every count as such lines, after `length`. */
v9x_u32 v9x_soft_census_text(const V9X_SOFT_CENSUS *census, char *text,
                             v9x_u32 length, v9x_u32 room);

#endif
