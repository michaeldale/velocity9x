/*
 * Direct3D's depth cut, and the engine's guard band, for a draw that is
 * otherwise read in place (docs\plans\haswell-dx9-vertices-in-place.md):
 * triangles the engine can draw keep the runtime's vertices, those wholly
 * outside go, and only the ones that cross are cut on the CPU, into new
 * vertices of the same layout after the draw's own. Order is kept. Pure;
 * host tested in tests\host\test_d3d_cut.c.
 *
 * Why not the chip's clipper: Haswell's clips only what it has divided by w
 * itself (Vol 2b, 3DSTATE_CLIP, Perspective Divide Disable), so z would
 * come back rounded from z * w. Draws with nothing to cut, and every
 * fixed-function draw, keep z exactly, and a later pass that tests for
 * EQUAL would miss pixels of a mesh whose passes went different ways.
 *
 * Depth and band together because they come together: a triangle that
 * crosses the near plane is close to the eye, and what is left of it often
 * reaches far off the screen. The CPU path drops a triangle with a corner
 * past the band; this one draws the part inside.
 */
#ifndef VELOCITY9X_D3D_CUT_H
#define VELOCITY9X_D3D_CUT_H

#include "velocity9x/types.h"
#include "d3d_vp.h"

/* indices null: the vertices in order. primitive: V9X_D3DPT_TRIANGLELIST,
 * _TRIANGLESTRIP or _TRIANGLEFAN; plan's stride is the vertices'. centre:
 * what is added to a new vertex's x and y, as the copy of the others was.
 * z_clip: cut to 0 <= z <= 1. band: a triangle with x and y in +/-band that
 * spans less than band either way is drawn as it is; any other is cut to
 * +/-edge, which must hold the whole target and be no more than band. */
typedef struct v9x_d3d_cut {
    const v9x_u8 *vertices;
    v9x_u32 vertex_count;
    const v9x_u16 *indices;
    v9x_u32 index_count;
    v9x_u32 primitive;
    const V9X_VP_WIDE9_PLAN *plan;
    float centre;
    int z_clip;
    float band;
    float edge;
} V9X_D3D_CUT;

/* A triangle through six planes has nine corners at most: that many new
 * vertices, and a fan of seven triangles. */
#define V9X_D3D_CUT_VERTICES 9ul
#define V9X_D3D_CUT_INDICES  21ul

/*
 * How many triangles are drawn as they are and how many are cut. V9X_FALSE
 * when a position the draw uses is not finite, which the CPU path drops by
 * the triangle.
 */
v9x_u16 v9x_d3d_cut_measure(const V9X_D3D_CUT *cut, v9x_u32 *inside,
                            v9x_u32 *crossing);

/*
 * The draw as a triangle list: added receives the new vertices, numbered
 * from vertex_count, and indices the list. Room is the caller's:
 * V9X_D3D_CUT_VERTICES vertices and V9X_D3D_CUT_INDICES indices a crossing
 * triangle, three indices an inside one, with every number below 65536.
 * V9X_FALSE when a cut does not come out finite.
 */
v9x_u16 v9x_d3d_cut_build(const V9X_D3D_CUT *cut, v9x_u8 *added,
                          v9x_u16 *indices, v9x_u32 *added_count,
                          v9x_u32 *index_count);

#endif
