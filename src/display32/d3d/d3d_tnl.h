/*
 * The Direct3D 7 T&L device's front end (docs\plans\hardware-tnl.md, step
 * 6): a context's transform, light, material and lighting-state records, the
 * untransformed vertex formats, and the T&L key and constant block they
 * make (include\velocity9x\r3d_tnl.h). Pure, so the host tests hold it to
 * the DDK's layouts and Direct3D's equations; d3d_core.c feeds it the DP2
 * records and draws what it builds through the engine's draw_tnl.
 *
 * Direct3D's matrices are row-major for row vectors, v' = v M, and its
 * lights are in world space. The block wants rows for column vectors and
 * lights in eye space, so both are turned here and no engine sees either.
 * Lighting happens in eye (camera) space, where the viewer is at the origin
 * looking down +z.
 */
#ifndef VELOCITY9X_D3D_TNL_H
#define VELOCITY9X_D3D_TNL_H

#include "velocity9x/r3d_tnl.h"
#include "velocity9x/types.h"

/* Lights a context keeps. Direct3D's light index is any DWORD: each
 * index the application names gets a slot (light_id), its own number
 * when that is free, so a light past the slots is counted only when every
 * slot holds an enabled light. */
#define V9X_D3D_TNL_LIGHT_SLOTS 32u

/* Render states the T&L device reads (d3dtypes.h, D3DRENDERSTATETYPE). */
#define V9X_D3D_TNL_RS_CULLMODE         22ul
#define V9X_D3D_TNL_RS_FOGENABLE        28ul
#define V9X_D3D_TNL_RS_SPECULARENABLE   29ul
#define V9X_D3D_TNL_RS_FOGTABLEMODE     35ul
#define V9X_D3D_TNL_RS_FOGSTART         36ul
#define V9X_D3D_TNL_RS_FOGEND           37ul
#define V9X_D3D_TNL_RS_FOGDENSITY       38ul
#define V9X_D3D_TNL_RS_RANGEFOGENABLE   48ul
#define V9X_D3D_TNL_RS_LIGHTING         137ul
#define V9X_D3D_TNL_RS_AMBIENT          139ul
#define V9X_D3D_TNL_RS_FOGVERTEXMODE    140ul
#define V9X_D3D_TNL_RS_COLORVERTEX      141ul
#define V9X_D3D_TNL_RS_LOCALVIEWER      142ul
#define V9X_D3D_TNL_RS_NORMALIZENORMALS 143ul
#define V9X_D3D_TNL_RS_DIFFUSEMATERIALSOURCE  145ul
#define V9X_D3D_TNL_RS_SPECULARMATERIALSOURCE 146ul
#define V9X_D3D_TNL_RS_AMBIENTMATERIALSOURCE  147ul
#define V9X_D3D_TNL_RS_EMISSIVEMATERIALSOURCE 148ul
#define V9X_D3D_TNL_RS_VERTEXBLEND      151ul
#define V9X_D3D_TNL_RS_CLIPPLANEENABLE  152ul
#define V9X_D3D_TNL_RS_POINTSIZE        154ul
#define V9X_D3D_TNL_RS_POINTSIZE_MIN    155ul
#define V9X_D3D_TNL_RS_POINTSCALEENABLE 157ul
#define V9X_D3D_TNL_RS_POINTSCALE_A     158ul
#define V9X_D3D_TNL_RS_POINTSCALE_B     159ul
#define V9X_D3D_TNL_RS_POINTSCALE_C     160ul
#define V9X_D3D_TNL_RS_POINTSIZE_MAX    166ul
#define V9X_D3D_TNL_RS_INDEXEDVERTEXBLENDENABLE 167ul
/* VERTEXBLEND's DirectX 8 value for one matrix by index, weight 1. */
#define V9X_D3D_TNL_VBF_0WEIGHTS        256ul

/* User clip planes a context keeps (D3DCAPS's MaxUserClipPlanes). */
#define V9X_D3D_TNL_CLIP_PLANES 6u

/* SETTRANSFORM's types (D3DTRANSFORMSTATETYPE). DirectX 7 numbers the
 * world matrices 1 and 4 to 6; DirectX 8's runtime hands its own
 * D3DTS_WORLDMATRIX(n), 256 + n, to the driver as they are (3DMark 2001
 * SE on the M4800 set 256 to 511 and never 1, V9XTNL.LOG 2026-12-18). */
#define V9X_D3D_TNL_WORLD      1ul
#define V9X_D3D_TNL_VIEW       2ul
#define V9X_D3D_TNL_PROJECTION 3ul
#define V9X_D3D_TNL_WORLD1     4ul  /* to WORLD3, 6 */
#define V9X_D3D_TNL_TEXTURE0   16ul /* to TEXTURE7, 23 */
#define V9X_D3D_TNL_WORLDMATRIX(n) (256ul + (n))
/* The world matrices indexed blending names (D3DCAPS8's
 * MaxVertexBlendMatrixIndex + 1): 0 the world, 1 to 3 WORLD1 to 3. */
#define V9X_D3D_TNL_WORLD_MATRICES 256u

/* Texture stage states the T&L device reads (D3DTEXTURESTAGESTATETYPE),
 * and what they hold. */
#define V9X_D3D_TNL_TSS_TEXCOORDINDEX         11ul
#define V9X_D3D_TNL_TSS_TEXTURETRANSFORMFLAGS 24ul
#define V9X_D3D_TNL_TTFF_COUNT_MASK  0xfful
#define V9X_D3D_TNL_TTFF_PROJECTED   0x100ul
/* The stages whose coordinate state is kept: Direct3D's eight. A key
 * carries the first V9X_R3D_TNL_MAX_TEXTURES; the CPU path
 * (d3d_tnl_cpu.h) reads more. */
#define V9X_D3D_TNL_STAGES 8u

/* D3DLIGHT7, 104 bytes (d3dtypes.h). */
typedef struct v9x_d3d_light7 {
    v9x_u32 type;               /* 1 point, 2 spot, 3 directional */
    float diffuse[4];
    float specular[4];
    float ambient[4];
    float position[3];
    float direction[3];
    float range;
    float falloff;
    float attenuation[3];
    float theta;
    float phi;
} V9X_D3D_LIGHT7;

/* D3DMATERIAL7, 68 bytes: diffuse, ambient, specular, emissive, power. */
typedef struct v9x_d3d_material7 {
    float diffuse[4];
    float ambient[4];
    float specular[4];
    float emissive[4];
    float power;
} V9X_D3D_MATERIAL7;

typedef char v9x_d3d_tnl_assert_light7[
    sizeof(V9X_D3D_LIGHT7) == 104u ? 1 : -1];
typedef char v9x_d3d_tnl_assert_material7[
    sizeof(V9X_D3D_MATERIAL7) == 68u ? 1 : -1];

typedef struct v9x_d3d_tnl_state {
    float world[4][4];          /* D3D's layout: m[row][column] */
    float view[4][4];
    float projection[4][4];
    float world_blend[3][4][4]; /* WORLD1 to WORLD3 */
    /* Stage s's texture matrix, D3DTS_TEXTURE0 + s, and its coordinate
     * index and transform flags, as the runtime sends them. */
    float texture[V9X_D3D_TNL_STAGES][4][4];
    v9x_u32 texcoord_index[V9X_D3D_TNL_STAGES];
    v9x_u32 transform_flags[V9X_D3D_TNL_STAGES];
    V9X_D3D_LIGHT7 light[V9X_D3D_TNL_LIGHT_SLOTS];
    v9x_u32 light_enabled;      /* one bit a slot */
    v9x_u32 light_used;         /* one bit a slot that holds an index */
    v9x_u32 light_id[V9X_D3D_TNL_LIGHT_SLOTS];
    V9X_D3D_MATERIAL7 material;
    v9x_u32 lighting;
    v9x_u32 ambient;            /* D3DCOLOR */
    v9x_u32 specular_enable;
    v9x_u32 local_viewer;
    v9x_u32 normalize;
    v9x_u32 color_vertex;
    v9x_u32 source[4];          /* diffuse, specular, ambient, emissive */
    v9x_u32 fog_enable;
    v9x_u32 fog_table_mode;
    v9x_u32 fog_vertex_mode;
    v9x_u32 range_fog;
    float fog_start;
    float fog_end;
    float fog_density;
    v9x_u32 vertex_blend;
    /* SETCLIPPLANE's planes, in world space as Direct3D gives them, and
     * CLIPPLANEENABLE's bits. A draw with any enabled is the CPU path's
     * (d3d_tnl_cpu.h). */
    float clip_plane[V9X_D3D_TNL_CLIP_PLANES][4];
    v9x_u32 clip_enable;
    /* Point sizes: POINTSIZE, its bounds, and POINTSCALEENABLE's terms. */
    float point_size;
    float point_min;
    float point_max;
    float point_a;
    float point_b;
    float point_c;
    v9x_u32 point_scale;
    /* VIEWPORTINFO and ZRANGE; viewport_set zero until one arrives, when
     * the target's whole extent is the viewport. */
    v9x_u32 viewport_set;
    v9x_u32 viewport[4];        /* x, y, width, height */
    float min_z;
    float max_z;
    /* Records and states seen that the key cannot carry, for the
     * diagnostics: a light index past the slots, more than eight lights
     * enabled, vertex blending, table fog with a projection that is not
     * W-friendly; counted, and which of them as V9X_D3D_TNL_IGNORED_*. */
    v9x_u32 ignored;
    v9x_u32 ignored_reasons;
    v9x_u32 indexed_blend;      /* INDEXEDVERTEXBLENDENABLE */
    /* WORLDMATRIX(4) to WORLDMATRIX(255), for indexed blending. */
    float world_index[V9X_D3D_TNL_WORLD_MATRICES - 4u][4][4];
    /* World matrix i times the view as v9x_d3d_tnl_world_view gives it,
     * made when a blend first reads it (v9x_d3d_tnl_blend_ready); a
     * SETTRANSFORM clears blend_valid. */
    v9x_u32 blend_valid[V9X_D3D_TNL_WORLD_MATRICES / 32u];
    float blend_rows[V9X_D3D_TNL_WORLD_MATRICES][4][4];
    float blend_normal[V9X_D3D_TNL_WORLD_MATRICES][3][4];
} V9X_D3D_TNL_STATE;

#define V9X_D3D_TNL_IGNORED_SLOT      0x1ul
#define V9X_D3D_TNL_IGNORED_LIGHTS    0x2ul
#define V9X_D3D_TNL_IGNORED_BLEND     0x4ul
#define V9X_D3D_TNL_IGNORED_TABLE_FOG 0x8ul
#define V9X_D3D_TNL_IGNORED_TEXGEN    0x10ul

/* Direct3D 7's initial state: identity matrices, no lights, a black
 * material, LIGHTING, COLORVERTEX and LOCALVIEWER on, diffuse from colour 1
 * and specular from colour 2. */
void v9x_d3d_tnl_init(V9X_D3D_TNL_STATE *state);

/* A render state: non-zero when it is one the T&L device reads and its
 * value would change, so a batch gathered under the old one must be drawn
 * first. Set only when `apply`; the caller still applies it to the
 * rasterisation state as before. */
int v9x_d3d_tnl_render_state(V9X_D3D_TNL_STATE *state, v9x_u32 rs,
                             v9x_u32 value, int apply);

/* A texture stage state, as v9x_d3d_tnl_render_state: non-zero when it is
 * one the T&L device reads (stages 0 and 1's coordinate index and
 * transform flags) and its value would change. */
int v9x_d3d_tnl_stage_state(V9X_D3D_TNL_STATE *state, v9x_u32 stage,
                            v9x_u32 tss, v9x_u32 value, int apply);

/*
 * A DP2 record the T&L device keeps: SETTRANSFORM, SETLIGHT, CREATELIGHT,
 * SETMATERIAL, VIEWPORTINFO, ZRANGE; its length already checked by the
 * walker (d3d_dp2.c). Non-zero when the record was one of these.
 */
int v9x_d3d_tnl_record(V9X_D3D_TNL_STATE *state, v9x_u32 op, v9x_u32 count,
                       const v9x_u8 *payload, v9x_u32 bytes);

/*
 * An untransformed vertex format: D3DFVF_XYZ or XYZB1 to XYZB5, an
 * optional NORMAL, DIFFUSE, SPECULAR and up to eight coordinate sets.
 * XYZRHW is not taken (0). The betas (blend weights) follow the
 * position; with LASTBETA_UBYTE4 the last of them is four matrix indices,
 * a byte each (indices), and is not counted in betas.
 */
#define V9X_D3D_TNL_ABSENT 0xfffffffful

typedef struct v9x_d3d_tnl_layout {
    v9x_u32 stride;
    v9x_u32 betas;              /* weights after the position, 0 to 5 */
    v9x_u32 indices;            /* the packed indices, or ABSENT */
    v9x_u32 psize;              /* DirectX 8's point size, or ABSENT */
    v9x_u32 normal;             /* byte offsets, or V9X_D3D_TNL_ABSENT */
    v9x_u32 diffuse;
    v9x_u32 specular;
    v9x_u32 sets;
    v9x_u32 tex[8];
    v9x_u32 tex_floats[8];
} V9X_D3D_TNL_LAYOUT;

int v9x_d3d_tnl_layout(v9x_u32 fvf, V9X_D3D_TNL_LAYOUT *layout);

/*
 * One vertex as draw_tnl takes it: x y z 1 where sx sy sz rhw are, the
 * colours (opaque white and transparent black when absent, which the key
 * then does not read), set0's u and v; set1's in uv1 when uv1 is not null;
 * the normal (zero when absent) in normal. A set the vertex lacks reads set
 * 0; a vertex with no set reads 0, 0.
 */
void v9x_d3d_tnl_vertex(const V9X_D3D_TNL_LAYOUT *layout, v9x_u32 set0,
                        v9x_u32 set1, const v9x_u8 *source, v9x_u8 *vertex,
                        float *normal, float *uv1);

/* Whether a draw under `state` clips to a user plane. */
int v9x_d3d_tnl_clips(const V9X_D3D_TNL_STATE *state);

/*
 * The weights a draw of `layout` blends under `state` (D3DRS_VERTEXBLEND's
 * 1WEIGHTS to 3WEIGHTS, and no more than the vertex carries): 0 when it
 * does not blend. weights + 1 world matrices are blended, the last by one
 * less the others. Only the CPU path blends (d3d_tnl_cpu.h).
 */
v9x_u32 v9x_d3d_tnl_weights(const V9X_D3D_TNL_STATE *state,
                            const V9X_D3D_TNL_LAYOUT *layout);

/*
 * Where a vertex of `layout` keeps its four matrix indices under `state`,
 * or ABSENT: the format's LASTBETA_UBYTE4 beta, or - as DirectX 8's
 * runtime sends it, the bit taken off the FVF - its last beta while
 * INDEXEDVERTEXBLENDENABLE is on (V9XTNLP's IndexBlend, 2026-12-19).
 */
v9x_u32 v9x_d3d_tnl_indices(const V9X_D3D_TNL_STATE *state,
                            const V9X_D3D_TNL_LAYOUT *layout);

/*
 * Whether a draw of `layout` blends by index under `state`: the vertex
 * carries indices, INDEXEDVERTEXBLENDENABLE is on and VERTEXBLEND is
 * 1WEIGHTS to 3WEIGHTS or 0WEIGHTS. Weight s then weighs the world matrix
 * the vertex's index byte s names, and 0WEIGHTS takes byte 0's at 1.
 */
int v9x_d3d_tnl_indexed(const V9X_D3D_TNL_STATE *state,
                        const V9X_D3D_TNL_LAYOUT *layout);

/* Whether a draw of `layout` blends under `state` at all: weights, or by
 * index. Only the CPU path blends. */
int v9x_d3d_tnl_blends(const V9X_D3D_TNL_STATE *state,
                       const V9X_D3D_TNL_LAYOUT *layout);

/* World matrix i's (0 to 255) blend_rows and blend_normal made. */
void v9x_d3d_tnl_blend_ready(V9X_D3D_TNL_STATE *state, v9x_u32 i);

/*
 * World matrix i (0 the world, 1 to 3 WORLD1 to WORLD3, then
 * WORLDMATRIX(i) to 255) times the view,
 * as the constant block's rows for column vectors, and the rows of its
 * normal matrix (the inverse transpose of the upper 3x3).
 */
void v9x_d3d_tnl_world_view(const V9X_D3D_TNL_STATE *state, v9x_u32 i,
                            float rows[4][4], float normal[3][4]);

/*
 * A key (from v9x_d3d_tnl_key, under the same state) made wide for a
 * pixel-shader draw: sets 2 and 3 generated and put through their
 * matrices as the state says, the constants' texture23 holding those;
 * nothing divided. 0 for a generation mode the key has no name for.
 */
int v9x_d3d_tnl_wide(const V9X_D3D_TNL_STATE *state, V9X_R3D_TNL_KEY *key);

/*
 * The key and constant block for drawing a layout under a state. The
 * viewer, for a key without a local viewer, is (0, 0, -1): from a vertex in
 * front of the camera back toward it. Up to eight enabled lights, in slot
 * order; more are ignored and counted.
 */
void v9x_d3d_tnl_key(V9X_D3D_TNL_STATE *state,
                     const V9X_D3D_TNL_LAYOUT *layout,
                     V9X_R3D_TNL_KEY *key, V9X_R3D_TNL_CONSTANTS *constants);

#endif
