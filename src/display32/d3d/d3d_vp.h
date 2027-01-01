/*
 * Hardware vertex processing's front end, the chip-neutral part (steps 1
 * and 2 of docs\plans\ati-gcn-hardware-vertex-processing.md): a DirectX 9
 * vertex declaration as the runtime sends it, and the bytes of each bound
 * stream a draw can read, which the engine copies into its arena once per
 * draw with no conversion (the bulk copy Michael chose on 2026-12-21, after
 * Phase 0 found no route for the runtime's buffers into driver memory:
 * docs\decisions\2026-12-21-gcn-hwvp-phase0-runtime.md).
 *
 * Pure, so the host tests hold it to the DDK's layouts
 * (tests\host\test_d3d_vp.c). Nothing here knows a chip; the engine turns
 * a declaration's types into its own fetch formats (vi_fetch.h on GCN).
 */
#ifndef VELOCITY9X_D3D_VP_H
#define VELOCITY9X_D3D_VP_H

#include "velocity9x/types.h"
#include "d3d_dp2.h"
#include "velocity9x/shader9.h"
#include "d3d_tnl.h"

/* Streams a draw may read: what MaxStreams claims (Phase 0 claimed 16 and
 * the runtime sent sixteen SETSTREAMSOURCE2 records for one binding). */
#define V9X_VP_STREAMS  16u

/* Elements a declaration may hold, D3DDECL_END not counted. MAXD3DDECL-
 * LENGTH is 64 (d3d9types.h); no title Phase 0 saw used more than two. */
#define V9X_VP_ELEMENTS 64u

/* D3DDECLTYPE (d3d9types.h). UNUSED ends a declaration. */
#define V9X_VP_TYPE_FLOAT1    0u
#define V9X_VP_TYPE_FLOAT2    1u
#define V9X_VP_TYPE_FLOAT3    2u
#define V9X_VP_TYPE_FLOAT4    3u
#define V9X_VP_TYPE_D3DCOLOR  4u
#define V9X_VP_TYPE_UBYTE4    5u
#define V9X_VP_TYPE_SHORT2    6u
#define V9X_VP_TYPE_SHORT4    7u
#define V9X_VP_TYPE_UBYTE4N   8u
#define V9X_VP_TYPE_SHORT2N   9u
#define V9X_VP_TYPE_SHORT4N   10u
#define V9X_VP_TYPE_USHORT2N  11u
#define V9X_VP_TYPE_USHORT4N  12u
#define V9X_VP_TYPE_UDEC3     13u
#define V9X_VP_TYPE_DEC3N     14u
#define V9X_VP_TYPE_FLOAT16_2 15u
#define V9X_VP_TYPE_FLOAT16_4 16u
#define V9X_VP_TYPE_UNUSED    17u

/* D3DDECLMETHOD_DEFAULT; the tessellator's methods are not claimed. */
#define V9X_VP_METHOD_DEFAULT 0u

/* D3DPRIMITIVETYPE. */
#define V9X_VP_PRIM_POINTLIST     1u
#define V9X_VP_PRIM_LINELIST      2u
#define V9X_VP_PRIM_LINESTRIP     3u
#define V9X_VP_PRIM_TRIANGLELIST  4u
#define V9X_VP_PRIM_TRIANGLESTRIP 5u
#define V9X_VP_PRIM_TRIANGLEFAN   6u

/* One D3DVERTEXELEMENT9. */
typedef struct v9x_vp_element {
    v9x_u16 stream;
    v9x_u16 offset;
    v9x_u8 type;
    v9x_u8 method;
    v9x_u8 usage;
    v9x_u8 usage_index;
} V9X_VP_ELEMENT;

typedef struct v9x_vp_decl {
    v9x_u32 count;
    V9X_VP_ELEMENT elements[V9X_VP_ELEMENTS];
    /* Per stream: whether an element reads it, and the end of the last
     * byte any element reads from a vertex's start (offset plus size). */
    v9x_u32 streams_used;
    v9x_u32 extent[V9X_VP_STREAMS];
} V9X_VP_DECL;

/* A stream as SETSTREAMSOURCE2 bound it: the buffer's size in bytes, the
 * byte offset into it, and the stride (0 is legal in DirectX 9: every
 * vertex reads the same bytes). */
typedef struct v9x_vp_stream {
    v9x_u32 bound;
    v9x_u32 buffer_bytes;
    v9x_u32 offset;
    v9x_u32 stride;
} V9X_VP_STREAM;

/* What a draw reads from one stream: `bytes` from `from` in the buffer.
 * The engine copies them to its arena and points the fetch at
 * copy - bias_vertices * stride, so that vertex index i reads its own
 * bytes, and bounds it at bias_vertices + vertices records. */
typedef struct v9x_vp_range {
    v9x_u32 used;
    v9x_u32 from;
    v9x_u32 bytes;
    v9x_u32 bias_vertices;
    v9x_u32 vertices;
} V9X_VP_RANGE;

/* Results. */
#define V9X_VP_OK        0u
#define V9X_VP_EMPTY     1u     /* nothing to draw */
#define V9X_VP_INVALID   2u     /* malformed: refuse the record */
#define V9X_VP_UNSUPPORTED 3u   /* well formed, not claimed here */
#define V9X_VP_UNBOUND   4u     /* an element reads a stream not bound */
#define V9X_VP_OUTSIDE   5u     /* the draw starts past a buffer's end */

/* Bytes one element of `type` takes; 0 for UNUSED or an unknown type. */
v9x_u32 v9x_vp_type_bytes(v9x_u32 type);

/* CREATEVERTEXSHADERDECL's payload after the handle: a DWORD element
 * count, then that many D3DVERTEXELEMENT9s (the count excludes
 * D3DDECL_END; Phase 0's log: count 2, then two elements). */
v9x_u32 v9x_vp_decl_parse(const v9x_u8 *payload, v9x_u32 bytes,
                          V9X_VP_DECL *out);

/*
 * A DirectX 8 declaration: the D3DVSD token stream CREATEVERTEXSHADER
 * carries before the shader's code (d3d8types.h's D3DVSD_* macros).
 * DirectX 8 names no usage: a STREAMDATA token loads input register vN.
 * So each element is given usage V9X_VP_USAGE_REGISTER and N as its
 * usage_index, and its offset is the running byte position in its stream
 * (SKIP and SKIPBYTES advance it). The constants a CONSTMEM token loads
 * are counted in *constants, not kept: step 4 needs their values. A
 * tessellator token is well formed and not claimed.
 */
#define V9X_VP_USAGE_REGISTER 0xFFu

v9x_u32 v9x_vp_decl_parse_dx8(const v9x_u8 *tokens, v9x_u32 bytes,
                              V9X_VP_DECL *out, v9x_u32 *constants);

/* Vertices `primitives` of `type` take; 0 for an unknown type. */
v9x_u32 v9x_vp_prim_vertices(v9x_u32 type, v9x_u32 primitives);

/* The bytes each stream the declaration reads must supply for the
 * vertices first .. first + vertices - 1. first is signed: an indexed
 * draw's BaseVertexIndex may be negative, with MinIndex making up for it
 * (first is their sum). A range past a buffer's end is cut to it: the
 * fetch's bound reads zeros beyond, where Direct3D leaves the result
 * undefined. */
v9x_u32 v9x_vp_draw_ranges(const V9X_VP_DECL *decl,
                           const V9X_VP_STREAM streams[V9X_VP_STREAMS],
                           v9x_s32 first, v9x_u32 vertices,
                           V9X_VP_RANGE ranges[V9X_VP_STREAMS]);

/* The bytes of an index buffer an indexed draw reads: indices from
 * start_index, index_bytes (2 or 4) each. */
v9x_u32 v9x_vp_index_range(v9x_u32 buffer_bytes, v9x_u32 index_bytes,
                           v9x_u32 start_index, v9x_u32 indices,
                           v9x_u32 *from, v9x_u32 *bytes);

/*
 * A DDI 9 context's streams and declarations as the records set them
 * (step 2): all sixteen streams, not only stream 0, and each declaration
 * as its elements, not the FVF the software path collapses it to. Kept in
 * the creating process's memory by d3d_core.c, beside the software path's
 * own state, which it does not replace.
 *
 * A stream's buffer is a CreateSurfaceEx handle; its size is the handle
 * table's, which the caller fills into streams[].buffer_bytes at draw
 * time. A stream SETSTREAMSOURCEUM bound reads the DP2 call's own vertices
 * (its bit in stream_user).
 */
/* Declarations kept: 3DMark03 holds at least 197 by game test 3 (31 kept
 * and 165 with no slot at 32) and more than 507 in game test 4 (255 kept
 * and 252 with no slot at 256), the t630, docs\decisions\2026-12-21-gcn-
 * hwvp-claim-first-3dmark03.md. A power of two: v9x_vp_decl_slot's home
 * slot is the handle's low bits. 1024 is about 600 KiB of the context's
 * VirtualAlloc. */
#define V9X_VP_DECLS 1024u
#define V9X_VP_NONE  0xFFFFFFFFul
/* Vertex shader functions kept, and the tokens of all of them together.
 * AquaMark 3 sets more than 256 (the t630, 2026-12-26), each about 150
 * tokens; Half-Life 2: Episode One makes at least 4,903 of about 220, and
 * lost 2,855 of them at 2048 (M-Y594FB, docs\issues\2027-01-01-episode-
 * one-black-models.md). Slots are looked up as declarations are, so a
 * power of two; the pool is 8 MiB of the context's VirtualAlloc, untouched
 * until it is used. */
#define V9X_VP_FUNCS        8192u
#define V9X_VP_FUNC_POOL    2097152u
#define V9X_VP_VS_CONSTANTS 256u
#define V9X_VP_VS_INTS      16u

typedef struct v9x_vp_state {
    v9x_u32 stream_handle[V9X_VP_STREAMS];
    V9X_VP_STREAM streams[V9X_VP_STREAMS];
    v9x_u32 stream_user;
    v9x_u32 index_handle;
    v9x_u32 index_bytes;
    v9x_u32 decl_handle[V9X_VP_DECLS];  /* 0: a free slot */
    v9x_u8 decl_parsed[V9X_VP_DECLS];   /* 1: decls[k] parsed */
    V9X_VP_DECL decls[V9X_VP_DECLS];
    v9x_u32 current;                    /* slot, or NONE for an FVF */
    v9x_u32 fvf;                        /* the FVF when current is NONE */
    /* The FVF's elements as a declaration (v9x_vp_fvf_decl), and the FVF
     * they were made for; 0 when none or the code was not taken. */
    V9X_VP_DECL fvf_decl;
    v9x_u32 fvf_decl_for;
    v9x_u32 refused;                    /* records not taken, counted */
    v9x_u32 full;                       /* declarations with no slot */
    v9x_u32 deleted;                    /* declarations deleted, counted */
    /* DX9 vertex shader functions (step 4's wiring): CREATEVERTEXSHADERFUNC
     * (74) keeps a copy of each one's tokens under its handle, with a
     * serial no other function in any state has had; DELETE (75) frees
     * the slot; SET (76) chooses one, handle 0 none (fixed function).
     * One there is no room for is not kept, and a draw under it has no
     * function to run (func_unkept; func_full counts them). The tokens
     * lie one after another in func_pool; a deleted one's room is had
     * back by closing the gaps when the end is reached. */
    v9x_u32 func_handle[V9X_VP_FUNCS];  /* 0: a free slot */
    v9x_u32 func_dwords[V9X_VP_FUNCS];
    v9x_u32 func_serial[V9X_VP_FUNCS];
    v9x_u32 func_at[V9X_VP_FUNCS];      /* its tokens' place in the pool */
    v9x_u32 func_pool[V9X_VP_FUNC_POOL];
    v9x_u32 func_used;                  /* the pool's end, dwords */
    v9x_u32 func_live;                  /* of those, not deleted */
    v9x_u32 func_kept;                  /* functions kept now */
    v9x_u32 func_full;                  /* and not kept, counted */
    v9x_u32 func_current;               /* slot, or NONE */
    v9x_u32 func_unkept;                /* 1: NONE, but one was set */
    /* SETVERTEXSHADERCONST (48): c0-c255 as float bits, and a version
     * that changes with every write, never 0 and in no other state. */
    v9x_u32 vs_const[V9X_VP_VS_CONSTANTS][4];
    v9x_u32 vs_const_version;
    /* SETVERTEXSHADERCONSTI (77) and ...CONSTB (83): i0-i15 and b0-b15,
     * which a vs_2_0's static flow control branches on; registers past
     * 15 are dropped. */
    v9x_s32 vs_int[V9X_VP_VS_INTS][4];
    v9x_u32 vs_bool[V9X_VP_VS_INTS];
    /* Fixed-function vertex work (step 6): the transform, light,
     * material, viewport and Z-range records as d3d_tnl.c keeps them for
     * the DDI 7 device, and its render states (v9x_vp_tnl_render_state);
     * a version that changes with every one that does, never 0 and in no
     * other state. */
    V9X_D3D_TNL_STATE tnl;
    v9x_u32 tnl_version;
} V9X_VP_STATE;

/* The current vertex shader function's tokens, their count and serial;
 * 0 when none is set (fixed function) or it was not kept. */
int v9x_vp_current_func(const V9X_VP_STATE *state, const v9x_u32 **tokens,
                        v9x_u32 *dwords, v9x_u32 *serial);

/* 1 when the function last set was one never kept: a draw is then not
 * fixed function, whatever v9x_vp_current_func says, and has nothing to
 * run. */
int v9x_vp_func_unkept(const V9X_VP_STATE *state);

void v9x_vp_state_init(V9X_VP_STATE *state);

/* One DP2 record run (op, count entries, bytes of payload) the state
 * cares about; any other op is ignored. V9X_VP_INVALID for a malformed
 * one, which the caller logs: the software path's handling is separate
 * and goes on. */
v9x_u32 v9x_vp_record(V9X_VP_STATE *state, v9x_u32 op, v9x_u32 count,
                      const v9x_u8 *payload, v9x_u32 bytes);

/* A render state, for the T&L state: tnl_version moves when it is one the
 * fixed-function work reads and its value changes. */
void v9x_vp_tnl_render_state(V9X_VP_STATE *state, v9x_u32 rs,
                             v9x_u32 value);

/* A texture stage state likewise: TEXCOORDINDEX and
 * TEXTURETRANSFORMFLAGS. Until 2026-12-30 these were looked for as records
 * of v9x_vp_record's, under LINESTRIP's number, and so never came: the
 * ground of the Far Cry demo, whose pattern is laid by the eye position,
 * was flat. */
void v9x_vp_tnl_stage_state(V9X_VP_STATE *state, v9x_u32 stage, v9x_u32 tss,
                            v9x_u32 value);

/*
 * Step 6: a fixed-function draw's T&L layout from its declaration, for
 * v9x_d3d_tnl_key: NORMAL0, COLOR0 (diffuse) and COLOR1 (specular) where
 * present, and the TEXCOORD sets 0, 1, ... up to the first missing, each
 * with its count of components.
 * V9X_VP_EMPTY when the declaration is not one for fixed-function vertex
 * work: no POSITION0, or a POSITIONT (vertices the runtime transformed,
 * the CPU path's). V9X_VP_UNSUPPORTED for one this does not draw yet:
 * blend weights or indices.
 */
v9x_u32 v9x_vp_ff_layout(const V9X_VP_STATE *state, const V9X_VP_DECL *decl,
                         V9X_D3D_TNL_LAYOUT *layout);

/* The declaration SETVERTEXSHADERDECL selected, its FVF code's elements
 * when it named one (3DMark03 draws shaders under SetFVF), or 0 when
 * there is none, the FVF was not taken or the declaration did not parse.
 */
const V9X_VP_DECL *v9x_vp_current_decl(const V9X_VP_STATE *state);

/* An FVF code's elements in stream 0, in the order and sizes the FVF lays
 * them out (d3d9types.h): XYZ / XYZW / XYZRHW (POSITIONT) / XYZB1-5 with
 * BLENDWEIGHT and, under LASTBETA_UBYTE4 or _D3DCOLOR, BLENDINDICES;
 * NORMAL, PSIZE, COLOR0, COLOR1, TEXCOORD0-7 by their sizes.
 * V9X_VP_UNSUPPORTED for a position the FVF does not define. */
v9x_u32 v9x_vp_fvf_decl(v9x_u32 fvf, V9X_VP_DECL *out);

/* How many declaration slots hold a parsed declaration, for the logs. */
v9x_u32 v9x_vp_decls_parsed(const V9X_VP_STATE *state);

/*
 * Step 3, for vertices the runtime has already transformed (software
 * vertex processing): which bytes of a vertex fill each of the twelve
 * quads of the PS 2.0 wide vertex (d3d_ps9.h; r3d.h's V9X_R3D_SHADER9_
 * FLOATS), so a fetch shader can read them in place instead of the CPU
 * converting each vertex (v9x_d3d_ps9_wide_vertex, whose meaning this
 * keeps). Quad 0 the position, 1 diffuse, 2 specular, 3-10 the eight
 * coordinate quads by the stages' sets, 11 fog. A quad not loaded takes
 * the CPU's default: diffuse (1,1,1,1), specular (0,0,0,1), coordinates
 * (0,0,0,1). The fog quad is (fog, 0, 0, 0): fog from a FOG element, or
 * else the specular's alpha. Table fog and depth clipping stay with the
 * CPU path; this plan is not asked for those draws.
 */
#define V9X_VP_WIDE9_QUADS    12u
#define V9X_VP_WIDE9_POSITION 0u
#define V9X_VP_WIDE9_DIFFUSE  1u
#define V9X_VP_WIDE9_SPECULAR 2u
#define V9X_VP_WIDE9_T0       3u
#define V9X_VP_WIDE9_FOG      11u
#define V9X_VP_WIDE9_SETS     8u

typedef struct v9x_vp_wide9_plan {
    v9x_u32 loaded;                         /* bit q: quad q fetched  */
    v9x_u32 offset[V9X_VP_WIDE9_QUADS];     /* byte offset in a vertex */
    v9x_u32 type[V9X_VP_WIDE9_QUADS];       /* D3DDECLTYPE            */
    v9x_u32 stride;
} V9X_VP_WIDE9_PLAN;

/*
 * A triangle draw as the fetch takes it: the vertices it reads, vertex
 * numbers first to first + vertices - 1 of the draw's pool; its own
 * primitive, which the GPU draws; and for an indexed draw index_count
 * 16-bit indices rebased to `first`, in the draw's order. A draw without
 * indices reads its vertices in order. The triangles the GPU makes from
 * them are the core walker's (v9x_dp2_draw: a strip's odd triangles with
 * their last two swapped, a fan's hub last), and its range checks
 * are the walker's. V9X_VP_UNSUPPORTED for points, lines, an index span
 * past 65536 vertices, or more indices than max_indices; V9X_VP_INVALID
 * for a draw the walker finds malformed.
 */
typedef struct v9x_vp_fetch_draw {
    v9x_u32 first;
    v9x_u32 vertices;
    v9x_u32 index_count;
    v9x_u32 triangles;
    /* V9X_D3DPT_TRIANGLELIST, _STRIP or _FAN: the draw's own, which the
     * GPU draws from the indices (or vertices) in their order. */
    v9x_u32 primitive;
    /* v9x_vp_fetch_points_lines: 1 when each index is vertex * 8 +
     * corner of a point drawn as two triangles; 0 otherwise. */
    v9x_u32 point_corners;
} V9X_VP_FETCH_DRAW;

v9x_u32 v9x_vp_fetch_draw(const V9X_DP2_DRAW *draw, v9x_u16 *indices,
                          v9x_u32 max_indices, V9X_VP_FETCH_DRAW *out);

/*
 * Points and lines under hardware vertex processing, which the GPU path
 * draws as triangles and lines (docs\decisions\2026-12-21-gcn-hwvp-
 * claim-first-3dmark03.md: 3DMark03's contrails). Lines as
 * v9x_vp_fetch_draw takes triangles: the draw's own primitive, indices
 * rebased. A point list becomes a triangle list, each point two
 * triangles whose six indices are vertex * V9X_VP_POINT_STEP + corner
 * (0 top left, 1 top right, 2 bottom left, 3 bottom right; corners 0 1 2
 * and 2 1 3), vertex rebased to `first` or counted from it; the vertex
 * shader (vi_vs.h's point mode) splits the two and places the corner.
 * point_corners is then 1. V9X_VP_UNSUPPORTED for another primitive, a
 * point span past V9X_VP_POINT_SPAN vertices (16-bit indices) or more
 * indices than max_indices: smaller pieces may fit.
 */
#define V9X_VP_POINT_STEP    8u
#define V9X_VP_POINT_INDICES 6u
#define V9X_VP_POINT_SPAN    (0x10000u / V9X_VP_POINT_STEP)

v9x_u32 v9x_vp_fetch_points_lines(const V9X_DP2_DRAW *draw,
                                  v9x_u16 *indices, v9x_u32 max_indices,
                                  V9X_VP_FETCH_DRAW *out);

/* How many of the left points of an unindexed point list go in one piece
 * that v9x_vp_fetch_points_lines takes with room for max_indices: at least
 * 1 while any are left, so a caller's loop ends; 0 when none are. */
v9x_u32 v9x_vp_point_piece(v9x_u32 left, v9x_u32 max_indices);

/*
 * A draw's vertices compacted: an indexed draw whose indices span more
 * vertex bytes than the engine copies in one go, though they name few of
 * them (3DMark03 under hardware vertex processing: halving the indices
 * did not narrow the span; docs\decisions\2026-12-21-gcn-hwvp-claim-
 * first-3dmark03.md). The count indices are renumbered in place to the
 * order their vertices first appear (vertex = index >> shift; the low
 * shift bits, a point's corner, kept), and order[k] is new vertex k's old
 * number; *unique how many. map is map_size words of the caller's,
 * *generation its stamp (start it at 0): entries of another generation
 * are stale, so the map is cleared only when the stamp wraps.
 * V9X_VP_UNSUPPORTED past max_unique vertices or an index past map_size;
 * the indices are then not to be used.
 */
v9x_u32 v9x_vp_compact(v9x_u16 *indices, v9x_u32 count, v9x_u32 shift,
                       v9x_u32 *map, v9x_u32 map_size,
                       v9x_u32 *generation, v9x_u16 *order,
                       v9x_u32 max_unique, v9x_u32 *unique);

/*
 * A vertex shader's inputs from a declaration (step 4's wiring): for each
 * v_n the program declares (dcl_usageN v_n), the element with that usage
 * and index, its stream, byte offset and D3DDECLTYPE. Matched on usage
 * and index as the runtime's software path matches them (vertex
 * declaration page). An input the declaration has no element for is
 * not fetched and reads (0, 0, 0, 1): its bit is in defaulted, not
 * inputs. The value is the fetch's own for missing components, a choice:
 * Direct3D 9 leaves such an input undefined, and what the runtime's
 * software path gives was not measured. 3DMark03 declares one
 * (dcl_texcoord6) in 8,574 draws (docs\decisions\2026-12-21-gcn-hwvp-
 * claim-first-3dmark03.md). V9X_VP_UNSUPPORTED when an element's method
 * is not the default, or the program is not a vertex shader of 1.x or
 * 2.x.
 */
#define V9X_VP_VS_INPUT_REGS 16u

typedef struct v9x_vp_vs_inputs {
    v9x_u32 inputs;                     /* bit n: v_n declared, fetched */
    v9x_u32 defaulted;                  /* bit n: declared, no element */
    v9x_u32 stream[V9X_VP_VS_INPUT_REGS];
    v9x_u32 offset[V9X_VP_VS_INPUT_REGS];
    v9x_u32 type[V9X_VP_VS_INPUT_REGS];
    /* On V9X_VP_UNSUPPORTED for an input: its usage << 8 | usage index,
     * and 0x10000 when an element matched but its method is not the
     * default; for the diagnostics. */
    v9x_u32 missing;
} V9X_VP_VS_INPUTS;

v9x_u32 v9x_vp_vs_inputs(const V9X_SM_PROGRAM *program,
                         const V9X_VP_DECL *decl, V9X_VP_VS_INPUTS *out);

/* V9X_VP_OK, or V9X_VP_UNSUPPORTED for a layout a fetch cannot read as
 * the CPU does (a coordinate set wider than four floats, a stride past
 * the fetch's 12-bit offsets). */
v9x_u32 v9x_vp_wide9_plan(const V9X_DP2_FVF *layout,
                          const v9x_u32 sets[V9X_VP_WIDE9_SETS],
                          V9X_VP_WIDE9_PLAN *plan);

#endif
