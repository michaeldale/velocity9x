/*
 * The GCN fetch vertex shader (step 3 of docs\plans\ati-gcn-hardware-
 * vertex-processing.md): reads an already-transformed vertex in the
 * application's own layout with typed buffer loads and exports the PS 2.0
 * wide vertex, as si_shader.h's wide9 VS exports it from a CPU-built one:
 * quad 0 to POS0, quads 1-11 to PARAM0-10. The core's v9x_vp_wide9_plan
 * says which bytes fill which quad; quads not fetched take the CPU's
 * defaults (d3d_vp.h).
 *
 * Interface: v0 is the vertex index. User SGPRs s0:s1 hold the address
 * of a table of V#s, one 16-byte entry per quad at 16 * quad, which the
 * engine fills for the quads fetched: the copied stream's base less the
 * draw's first vertex times the stride, the stride, the records, and
 * vi_fetch.h's word 3 for the element's type. Quad q lands in v[1 + 4q],
 * as in the wide9 VS. GCN 3 words, which GFX9 runs as they are; GFX6
 * through v9x_si_shader_from_vi (cik_shader.h).
 */
#ifndef VELOCITY9X_VI_VSFETCH_H
#define VELOCITY9X_VI_VSFETCH_H

#include "velocity9x/types.h"

#define V9X_VI_VSFETCH_QUADS      12u
#define V9X_VI_VSFETCH_DIFFUSE    1u
#define V9X_VI_VSFETCH_SPECULAR   2u
#define V9X_VI_VSFETCH_FOG        11u
#define V9X_VI_VSFETCH_MAX        192u
#define V9X_VI_VSFETCH_VGPRS      49u
#define V9X_VI_VSFETCH_USER_SGPRS 2u
#define V9X_VI_VSFETCH_SGPRS      (4u + 4u * V9X_VI_VSFETCH_QUADS)

struct v9x_vi_vsfetch {
    v9x_u32 loaded;                         /* bit q: quad q fetched */
    v9x_u32 offset[V9X_VI_VSFETCH_QUADS];   /* byte offset, below 4096 */
};

/* The program's words into out (at least V9X_VI_VSFETCH_MAX); their
 * count, or 0 when the fetch has no position or an offset too large. */
v9x_u32 v9x_vi_shader_vsfetch(const struct v9x_vi_vsfetch *fetch,
                              v9x_u32 *out);

#endif
