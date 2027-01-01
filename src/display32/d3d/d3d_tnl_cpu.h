/*
 * Transform and lighting on the CPU, for the draws the T&L device's vertex
 * kernels do not take (2026-12-18): object-space vertices under a pixel
 * shader or the stages' own shader program (d3d_core.c,
 * v9x_d3d_ps_fixed_shader), which the HAL drew with pre-transformed
 * vertices only and so dropped. Pure, so the host tests hold it to the
 * reference evaluator and Direct3D's texture coordinate rules.
 *
 * A draw's vertices go through the reference evaluator (r3d_tnl_ref.c)
 * for position, colours and vertex fog, under the key and constants
 * v9x_d3d_tnl_key builds - the same equations the kernels are tested
 * against - and through the rules below for the coordinates of the first
 * V9X_D3D_TNL_CPU_SETS stages. Triangles are clipped to Direct3D's depth
 * planes, 0 <= z <= w, in clip space, then mapped to the viewport and
 * written as pre-transformed vertices of one fixed format, for the
 * draw path that takes the runtime's own (V9X_D3D_TNL_CPU_FVF): sx sy sz
 * rhw, diffuse, specular (alpha the fog factor under vertex fog), and per
 * stage s the coordinates stage s samples, in set s.
 *
 * Stage s's coordinates, Direct3D 7's rules: generated when its
 * TEXCOORDINDEX's high word says so (eye normal, eye position, reflection
 * vector, each with w 1), else the vertex's set named by the low word,
 * extended to four components with 1 after the last float and 0 past it;
 * through the stage's texture matrix as a row vector when its
 * TEXTURETRANSFORMFLAGS give a count. Not divided: a PROJECTED stage is
 * divided by the draw path, as it does for the runtime's vertices.
 */
#ifndef VELOCITY9X_D3D_TNL_CPU_H
#define VELOCITY9X_D3D_TNL_CPU_H

#include "d3d_tnl.h"
#include "velocity9x/r3d_vs11.h"

/* The stages whose coordinates are written: a pixel shader 1.x's four. */
#define V9X_D3D_TNL_CPU_SETS 4u

/* XYZRHW | PSIZE | DIFFUSE | SPECULAR | TEX4, each set four floats
 * (D3DFVF_TEXCOORDSIZE4, 2, at bits 16 + 2i): 92 bytes. The point size
 * is the runtime's own for a point it transforms: POINTSIZE or the
 * vertex's, scaled by distance under POINTSCALEENABLE. */
#define V9X_D3D_TNL_CPU_FVF    0x00aa04e4ul
#define V9X_D3D_TNL_CPU_STRIDE 92ul

/* Under a DirectX 9 pixel shader (2026-12-21): all eight stages, the same
 * format with TEX8 - 156 bytes. A setup starts with four sets; its caller
 * sets cpu->sets to eight before the first vertex. */
#define V9X_D3D_TNL_CPU_SETS9   8u
#define V9X_D3D_TNL_CPU_FVF9    0xaaaa08e4ul
#define V9X_D3D_TNL_CPU_STRIDE9 156ul

/* A triangle clipped by the three depth planes and six user planes has at
 * most twelve corners. */
#define V9X_D3D_TNL_CPU_CLIP_MAX 12u

/* One vertex in clip space: what clipping interpolates. */
typedef struct v9x_d3d_tnl_cpu_vertex {
    float clip[4];
    float color[2][4];
    float psize;
    float set[V9X_D3D_TNL_CPU_SETS9][4];    /* last: only cpu->sets kept */
} V9X_D3D_TNL_CPU_VERTEX;

/* A draw's setup: the key and constants, the stages' rules, the viewport. */
typedef struct v9x_d3d_tnl_cpu {
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS constants;
    V9X_D3D_TNL_LAYOUT layout;
    v9x_u32 sets;               /* written: four, or eight */
    v9x_u32 gen[V9X_D3D_TNL_CPU_SETS9];
    v9x_u32 set[V9X_D3D_TNL_CPU_SETS9];
    v9x_u32 count[V9X_D3D_TNL_CPU_SETS9];
    float matrix[V9X_D3D_TNL_CPU_SETS9][4][4];
    /* Vertex blending (v9x_d3d_tnl_weights): the weights read, and each
     * world matrix's world-view and normal rows. The constants' own
     * matrices are then the identity and the projection, and the vertex
     * reaches the evaluator in eye space. Blending by index
     * (v9x_d3d_tnl_indexed) reads the state's rows for the matrices the
     * vertex names instead. */
    v9x_u32 weights;
    int blending;
    int indexed;
    v9x_u32 indices;            /* v9x_d3d_tnl_indices */
    V9X_D3D_TNL_STATE *state;
    float blend_rows[4][4][4];
    float blend_normal[4][3][4];
    /* The enabled user clip planes in clip space: a clip-space position's
     * dot product with one is its world position's distance from the
     * plane Direct3D set (SETCLIPPLANE, world space). */
    v9x_u32 planes;
    float plane[V9X_D3D_TNL_CLIP_PLANES][4];
    /* Point sizes (V9X_D3D_TNL_CPU_FVF). */
    float point_size;
    float point_min;
    float point_max;
    float point_a;
    float point_b;
    float point_c;
    int point_scale;
    float view_height;
    int vertex_fog;
    int local_viewer;
    int normalize;
    float view_x;
    float view_y;
    float half_width;
    float half_height;
    float z_min;
    float z_range;
    /* A vertex shader's draw (v9x_d3d_tnl_cpu_setup_vs), null for fixed
     * function: the program, its constants, and each stream's base and
     * stride. A vertex's index is its distance from stream 0's base, the
     * memory the walker steps. */
    const V9X_VS11_PROGRAM *vs;
    const float (*vs_constants)[4];
    const v9x_u8 *vs_base[V9X_VS11_STREAMS];
    v9x_u32 vs_stride[V9X_VS11_STREAMS];
} V9X_D3D_TNL_CPU;

/*
 * The setup for drawing `layout` under `state`, into a viewport of x, y,
 * width and height (VIEWPORTINFO's, or the target's) and the state's depth
 * range. Vertex fog is computed only when the state fogs per vertex: table
 * fog is the draw path's, from the depth it is given.
 */
void v9x_d3d_tnl_cpu_setup(V9X_D3D_TNL_CPU *cpu, V9X_D3D_TNL_STATE *state,
                           const V9X_D3D_TNL_LAYOUT *layout, float x,
                           float y, float width, float height);

/*
 * The setup for a vertex shader's draw: the program run on each vertex
 * (v9x_vs11_run) with constants, its inputs fetched from the streams by
 * its declaration (an input it does not declare is (0, 0, 0, 1)). oPos is
 * the clip position; the colours are saturated, colour 1's alpha oFog
 * under vertex fog; stage s reads oT of its TEXCOORDINDEX's low bits; the
 * point size is oPts where written, else POINTSIZE; the user planes are
 * in clip space, as DirectX 8 gives them under a shader.
 */
/* The enabled user clip planes in clip space, and how many: a vertex
 * shader's (programmed) are given there, the fixed function's in the
 * world, and brought over by the view and projection's inverse. */
v9x_u32 v9x_d3d_tnl_clip_planes(const V9X_D3D_TNL_STATE *state,
                                int programmed,
                                float plane[V9X_D3D_TNL_CLIP_PLANES][4]);

void v9x_d3d_tnl_cpu_setup_vs(V9X_D3D_TNL_CPU *cpu,
                              const V9X_D3D_TNL_STATE *state,
                              const V9X_VS11_PROGRAM *program,
                              const float (*constants)[4],
                              const v9x_u8 *const *bases,
                              const v9x_u32 *strides, float x, float y,
                              float width, float height);

/* One source vertex of the setup's layout through the setup. */
void v9x_d3d_tnl_cpu_vertex(const V9X_D3D_TNL_CPU *cpu,
                            const v9x_u8 *source,
                            V9X_D3D_TNL_CPU_VERTEX *out);

/*
 * A triangle clipped to z >= 0, z <= w, w > 0 and the setup's user
 * planes: the corners of the
 * polygon left, in order, into out (0 when nothing is left, else 3 to
 * V9X_D3D_TNL_CPU_CLIP_MAX). Every attribute is interpolated in clip
 * space, which is right in perspective.
 */
v9x_u32 v9x_d3d_tnl_cpu_clip(const V9X_D3D_TNL_CPU *cpu,
                             const V9X_D3D_TNL_CPU_VERTEX *a,
                             const V9X_D3D_TNL_CPU_VERTEX *b,
                             const V9X_D3D_TNL_CPU_VERTEX *c,
                             V9X_D3D_TNL_CPU_VERTEX *out);

/* A segment clipped as v9x_d3d_tnl_cpu_clip clips a triangle: its two
 * ends into out, or 0 when nothing of it is left. */
int v9x_d3d_tnl_cpu_clip_line(const V9X_D3D_TNL_CPU *cpu,
                              const V9X_D3D_TNL_CPU_VERTEX *a,
                              const V9X_D3D_TNL_CPU_VERTEX *b,
                              V9X_D3D_TNL_CPU_VERTEX *out);

/* Whether a point lies inside the depth planes, to be drawn. */
int v9x_d3d_tnl_cpu_point_in(const V9X_D3D_TNL_CPU *cpu,
                             const V9X_D3D_TNL_CPU_VERTEX *v);

/* A clipped vertex as V9X_D3D_TNL_CPU_STRIDE bytes of
 * V9X_D3D_TNL_CPU_FVF, mapped to the setup's viewport. */
void v9x_d3d_tnl_cpu_emit(const V9X_D3D_TNL_CPU *cpu,
                          const V9X_D3D_TNL_CPU_VERTEX *vertex,
                          v9x_u8 *out);

#endif
