/*
 * Gen3 vertices from a buffer (docs\plans\gen3-vertex-buffers.md): the
 * packets that point the chip at one, the two draws that read it, the cull
 * the chip then does, and the one copy that fills it; and the arena the
 * buffers come from.
 *
 * The 32-bit HAL and the host tests only. The 16-bit driver links none of
 * it: I9XXCODE has no room (V9X_I9XX_TWO_UNITS, intel_gen3_3d.h).
 *
 * Intel published no Gen3 3D reference. The encodings are Mesa's gallium
 * i915 driver's (i915_reg.h, i915_prim_vbuf.c), and each was measured on
 * the netbook against the same picture drawn inline, no pixel different:
 * docs\decisions\2026-12-22-gen3-vertex-fetch-indices-and-cull-work.md.
 */
#ifndef VELOCITY9X_I9XX_VBUF_H
#define VELOCITY9X_I9XX_VBUF_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/intel_gen3_3d.h"

/* The most vertices or indices one primitive names: 512 triangles, the
 * longest measured. */
#define V9X_I9XX_VBUF_COUNT_MAX   ((v9x_u32)1536ul)
/* S0, S1 and their header. */
#define V9X_I9XX_VBUF_STATE_DWORDS ((v9x_u32)3ul)
/* A 16-bit index names this many vertices. */
#define V9X_I9XX_VBUF_VERTICES_MAX ((v9x_u32)65536ul)

/* src\chipsets\intel\i9xx_vbuf.c */

/*
 * S0 and S1: vertices of vertex_dwords each at address, a graphics offset
 * the chip's S0 field can hold. Bit 0 of S0 is left clear, which keeps the
 * chip's own invalidate of its vertex cache on.
 */
v9x_status v9x_i9xx_build_vertex_buffer(v9x_u32 address,
                                        v9x_u32 vertex_dwords,
                                        v9x_u32 *stream, v9x_u32 capacity,
                                        v9x_u32 *written);
/* Vertices first .. first + count - 1 as a triangle list. */
v9x_status v9x_i9xx_build_sequential(v9x_u32 first, v9x_u32 count,
                                     v9x_u32 *stream, v9x_u32 capacity,
                                     v9x_u32 *written);
/* What a draw's indices, or its vertices in order, make. */
#define V9X_I9XX_VBUF_LIST  ((v9x_u32)0ul)
#define V9X_I9XX_VBUF_STRIP ((v9x_u32)1ul)
#define V9X_I9XX_VBUF_FAN   ((v9x_u32)2ul)

/*
 * Triangles first_triangle on as an indexed triangle list, each index less
 * rebase. A strip or a fan is unrolled, a strip's odd triangles turned back
 * as the core's own unroll does. indices null: the vertices in order, 0 on.
 */
v9x_status v9x_i9xx_build_indexed(const v9x_u16 *indices,
                                  v9x_u32 first_triangle, v9x_u32 triangles,
                                  v9x_u32 form, v9x_u32 rebase,
                                  v9x_u32 *stream, v9x_u32 capacity,
                                  v9x_u32 *written);
/*
 * The cull into the S4 of a state block just built (`written` dwords, its
 * S2..S6 load last): V9X_I9XX_S4_CULLMODE_CW or _CCW. Anything else, BOTH
 * included, is refused; a block left alone culls nothing.
 */
v9x_status v9x_i9xx_cull_state(v9x_u32 *stream, v9x_u32 written,
                               v9x_u32 cull);

/* What the copy does to each vertex. */
struct v9x_i9xx_copy {
    struct v9x_i9xx_band band;  /* where x and y may be */
    float centre;               /* added to x and y; 0 leaves their bits */
    v9x_u32 specular;           /* nonzero: the secondary colour goes too */
    v9x_u32 specular_or;        /* ORed into it: FF000000h is no fog */
    v9x_u32 textured;           /* nonzero: the first coordinate pair */
    const v9x_u32 *pairs;       /* the second pair, per vertex, or null */
    /* Counted by the copy. */
    v9x_u32 z_edged;            /* depths a step outside, moved to the edge */
    v9x_u32 uv_zeroed;          /* coordinates not finite, sent as 0 */
};

/* Why the copy stopped. */
#define V9X_I9XX_COPY_OK   ((v9x_u16)0u)
#define V9X_I9XX_COPY_BAND ((v9x_u16)1u)  /* x or y past the band */
#define V9X_I9XX_COPY_Z    ((v9x_u16)2u)
#define V9X_I9XX_COPY_RHW  ((v9x_u16)3u)

/* Dwords a copied vertex takes. */
v9x_u32 v9x_i9xx_copy_dwords(const struct v9x_i9xx_copy *copy);
/*
 * count vertices of eight dwords (V9X_R3D_VERTEX: x y z rhw, colour,
 * specular, u v) into target in the chip's order, under the rules the run
 * builders apply to an inline vertex. The chip cannot be asked and nothing
 * reads target back, so this is the check of where a triangle may reach;
 * the drawing rectangle is the one behind it. Stops at the first vertex
 * that breaks a rule and says which.
 */
v9x_u16 v9x_i9xx_copy_vertices(struct v9x_i9xx_copy *copy,
                               const v9x_u32 *source, v9x_u32 count,
                               volatile v9x_u32 *target);

/*
 * The copy for a draw under a DirectX 9 pixel shader: vertices as the
 * runtime laid them out, described by the core's plan (d3d_vp.h,
 * V9X_VP_WIDE9_PLAN), into the one order Gen3 reads - x y z rhw, diffuse,
 * specular, then `sets` sets of four floats. What the plan does not load,
 * and the floats an element is short of, take the wide vertex's defaults
 * (v9x_d3d_ps9_wide_vertex).
 */
struct v9x_i9xx_shader_copy {
    struct v9x_i9xx_band band;  /* where x and y may be */
    float centre;               /* added to x and y */
    v9x_u32 loaded;             /* the plan's: bit q, quad q is there */
    const v9x_u32 *offset;      /* its bytes into a vertex */
    const v9x_u32 *type;        /* its D3DDECLTYPE */
    v9x_u32 stride;             /* bytes, a multiple of four */
    v9x_u32 sets;               /* coordinate sets out, 0 to 8 */
    v9x_u32 fog_set;            /* the set whose x is the fog factor, or
                                 * V9X_I9XX_COPY_NO_FOG */
    /*
     * Nonzero after d3d_cut.h has been over the draw, when a vertex the
     * chip may not have is written as a point at the origin, not stopped
     * at. v9x_i9xx_shader_list_sound says that no index names one.
     */
    v9x_u32 cut;
    /* Counted by the copy. */
    v9x_u32 z_edged;
    v9x_u32 uv_zeroed;
    v9x_u32 unnamed;            /* written as the point */
};
#define V9X_I9XX_COPY_NO_FOG ((v9x_u32)0xfffffffful)
/* Dwords of a vertex with that many sets. */
#define V9X_I9XX_COPY_SHADER_DWORDS(sets) (6ul + 4ul * (sets))

/* V9X_TRUE when the copy can read such a plan: the position four floats at
 * 0, each type one to four floats or, a colour's, D3DCOLOR. */
v9x_u16 v9x_i9xx_shader_copy_takes(const struct v9x_i9xx_shader_copy *copy);
/* count vertices, after shader_copy_takes. V9X_I9XX_COPY_*, as
 * v9x_i9xx_copy_vertices and under its rules. */
v9x_u16 v9x_i9xx_copy_shader_vertices(struct v9x_i9xx_shader_copy *copy,
                                      const v9x_u8 *source, v9x_u32 count,
                                      volatile v9x_u32 *target);
/*
 * V9X_TRUE when every index below count names a vertex of source the chip
 * may have. The runtime clips a draw itself where the driver does not claim
 * to: it leaves the vertices it cut away in the range, their depth outside
 * [0, 1], and names them no more. Indices from count up are the cut's own
 * vertices, which their own copy checks.
 */
v9x_u16 v9x_i9xx_shader_list_sound(const struct v9x_i9xx_shader_copy *copy,
                                   const v9x_u8 *source, v9x_u32 count,
                                   const v9x_u16 *indices,
                                   v9x_u32 index_count);

/* src\chipsets\intel\i9xx_arena.c */

/*
 * The arena: the last V9X_I9XX_ARENA_BYTES of a full-size texture pool,
 * which the 16-bit side leaves out of the size it publishes, as Haswell's
 * is (intel_hsw_fetch.h). A smaller pool is all textures and has none.
 * V9X_I9XX_POOL_HEAP_BYTES is the size to publish for a pool of `pool`.
 */
#define V9X_I9XX_ARENA_POOL_BYTES ((v9x_u32)0x02000000ul)
#define V9X_I9XX_ARENA_BYTES      ((v9x_u32)0x00100000ul)
#define V9X_I9XX_POOL_HEAP_BYTES(pool) \
    ((pool) == V9X_I9XX_ARENA_POOL_BYTES ? \
         (pool) - V9X_I9XX_ARENA_BYTES : (pool))
/* The framebuffer aperture the family maps: a pool cut short by it is not
 * one with an arena behind it. */
#define V9X_I9XX_ARENA_MAPPED_BYTES ((v9x_u32)0x04000000ul)
/* Left unused at the arena's end: what the chip fetches past the last
 * vertex is not documented, and past the pool is not ours. */
#define V9X_I9XX_ARENA_TAIL_BYTES ((v9x_u32)4096ul)
/* A region starts on a write-combining line of its own. */
#define V9X_I9XX_ARENA_ALIGN      ((v9x_u32)64ul)
/* Regions held at once. The ring takes about a hundred batches. */
#define V9X_I9XX_ARENA_REGIONS    128u

struct v9x_i9xx_arena_region {
    v9x_u32 start;              /* into the arena */
    v9x_u32 end;
    v9x_u32 sequence;           /* of the last batch that reads it */
};

/*
 * A ring of regions, oldest first, each held until the batch that last
 * reads it has stored its sequence.
 */
struct v9x_i9xx_arena {
    v9x_u32 offset;             /* graphics offset; bytes 0 means none */
    v9x_u32 bytes;
    v9x_u32 next;               /* where the newest region ended */
    v9x_u32 oldest;             /* its place in region[] */
    v9x_u32 held;
    v9x_u32 reserved_start;     /* the region asked for, not yet given a */
    v9x_u32 reserved_end;       /* sequence; both 0 when there is none */
    struct v9x_i9xx_arena_region region[V9X_I9XX_ARENA_REGIONS];
};

/* Where the arena is for a pool published as heap_bytes at pool_offset.
 * V9X_FALSE, both zero, when there is none. */
v9x_u16 v9x_i9xx_arena_place(v9x_u32 pool_offset, v9x_u32 heap_bytes,
                             v9x_u32 *offset, v9x_u32 *bytes);
/* Empty, over offset and bytes. */
void v9x_i9xx_arena_init(struct v9x_i9xx_arena *arena, v9x_u32 offset,
                         v9x_u32 bytes);
/*
 * Room for bytes. observed is the sequence the chip has stored. OK, with
 * *offset the region's graphics offset, until commit or the next reserve.
 * INSUFFICIENT_MEMORY with *wait_for the sequence that must be reached
 * before asking again can help, or 0 when it never will.
 */
v9x_status v9x_i9xx_arena_reserve(struct v9x_i9xx_arena *arena,
                                  v9x_u32 observed, v9x_u32 bytes,
                                  v9x_u32 *offset, v9x_u32 *wait_for);
/* The reserved region is read by batches up to sequence. */
void v9x_i9xx_arena_commit(struct v9x_i9xx_arena *arena, v9x_u32 sequence);

/*
 * How long the driver has waited for one sequence, over as many calls as it
 * takes, and whether the chip is still storing earlier ones. A frame can
 * hold more work than any limit fit for a stopped chip (3DMark03 on the GMA
 * 950, docs\issues\2026-12-23-gen3-drain-gives-up-on-a-busy-chip.md), so
 * the limit is on the polls since the stored sequence last moved. What is
 * in the ring is finite, so a wait still ends.
 */
struct v9x_i9xx_wait {
    v9x_u32 seen;               /* the sequence last read */
    v9x_u32 still;              /* polls since it last moved */
    v9x_u32 total;              /* polls for this wait */
};

/* A wait for another sequence. seen is kept: it is the chip's. */
void v9x_i9xx_wait_begin(struct v9x_i9xx_wait *wait);
/* polls more, observed read at their end. V9X_TRUE when the chip has stood
 * still for limit of them. */
v9x_u16 v9x_i9xx_wait_stopped(struct v9x_i9xx_wait *wait, v9x_u32 observed,
                              v9x_u32 polls, v9x_u32 limit);

#endif /* VELOCITY9X_I9XX_VBUF_H */
