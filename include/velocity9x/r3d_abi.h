/*
 * The private render interface V9XHAL.DLL exports to the OpenGL ICD
 * (docs\plans\opengl-1.1-icd.md, Phase 3), version 1.
 *
 * Stateless: every call carries its target, depth, texture and state, and
 * the HAL keeps no pointer from a call once it returns. The ICD owns every
 * DirectDraw surface it names and every buffer it passes; the HAL reads them
 * synchronously, under the Win16 mutex, and validates each before it
 * dereferences anything past the struct header.
 *
 * Shared by a 32-bit DLL built with Open Watcom, a 32-bit ICD and the host
 * tests, so it is held to what those agree on:
 *   - every field is 32 bits wide - v9x_u32, float or a pointer on the
 *     target - and every struct is a whole number of them, so no packing
 *     pragma is needed and none is used;
 *   - every entry point is __stdcall (V9X_R3D_CALL), the Win32 convention
 *     both compilers default to for exported interfaces;
 *   - no enum (CLAUDE.md), only #define'd values;
 *   - sizes are asserted where pointers are 32 bits, which is the target
 *     and the Watcom host build; a 64-bit host skips the asserts, not the
 *     tests.
 *
 * Negotiation: the ICD calls V9xRenderInterface(V9X_R3D_ABI_VERSION,
 * sizeof(V9X_R3D_INTERFACE)) and gets null for any version or size the HAL
 * does not implement exactly. Every request struct starts with struct_bytes,
 * which the HAL compares with its own sizeof before reading further; a
 * mismatch is V9X_R3D_RESULT_ABI and nothing is read.
 */
#ifndef VELOCITY9X_R3D_ABI_H
#define VELOCITY9X_R3D_ABI_H

#include "velocity9x/types.h"
#include "velocity9x/r3d_tnl.h"

/* 2: describe states the hardware sampler's texture limits (2026-09-26).
 * 3: and its smallest edge, and names the Mach64 (2026-09-29).
 * 4: a second texture unit - describe's texture_units, the draw's texture1
 *    and texcoords1 (2026-10-05, docs\plans\gen3-sgis-multitexture.md).
 * 5: a draw may name its target and depth by address - the draw's
 *    raw_target and raw_depth (2026-10-14, docs\plans\ati-3dcif-wrapper.md,
 *    Phase 3).
 * 6: describe's depth32_bits, and a clear's depth_value on the 24-bit full
 *    scale (2026-10-21, docs\plans\32bpp-acceleration-and-3d.md, Phase 4):
 *    the OpenGL ICD's 24-bit depth format.
 * 7: describe's tnl, and draw_tnl: untransformed vertices with a T&L key
 *    and constant block (2026-10-26, docs\plans\hardware-tnl.md, step 3).
 * 8: a T&L draw's normals, for lit keys (2026-10-27, step 4).
 * 9: stencil - the state's eight stencil fields, the clear's stencil and
 *    describe's stencil_bits (2026-11-29, docs\plans\stencil-buffers.md,
 *    step 8).
 * 10: destination alpha - describe's alpha_targets and write_mask's
 *    alpha bit (2026-12-11, docs\plans\opengl-doom3-arb-path.md, step 3).
 * 11: the shader draw - describe's shader_stages and draw_shader: stages
 *    stated as Direct3D's fixed-function ops, drawn as a pixel shader
 *    (2026-12-11, docs\decisions\2026-12-11-doom3-step2-shader-draw-
 *    design.md).
 * 12: storage_alloc and storage_free (2026-12-30, docs\decisions\2026-12-30-
 *    opengl-and-glide-on-velocitycore.md). */
#define V9X_R3D_ABI_VERSION 12ul

#if defined(__WATCOMC__) || defined(_MSC_VER)
#define V9X_R3D_CALL __stdcall
#else
#define V9X_R3D_CALL
#endif

/*
 * Results. Every entry returns one, and the three failure classes the plan
 * separates are kept apart so the ICD can act on them without guessing:
 *
 *   - a REFUSAL is decided before anything reaches the engine: INVALID
 *     (a malformed descriptor), ABI, STALE (a generation from before a mode
 *     change or a surface lost since), UNSUPPORTED (state this engine will
 *     not approximate) and NOT_READY (no initialised HAL or engine). The
 *     target is untouched; the ICD may rasterize the same batch itself.
 *   - PARTIAL: `submitted` triangles of the batch reached the engine and
 *     the rest did not, all of it known. The ICD must not redraw the
 *     submitted prefix - blended pixels would be applied twice.
 *   - INDETERMINATE and TIMEOUT: work may have executed and completion was
 *     not observed. The target's contents are unknown; nothing may be
 *     replayed, and the ICD stops that operation and reports a device
 *     failure rather than inventing a GL 1.1 context-loss error.
 *   - NO_MEMORY: an allocation the call needed failed before submission.
 */
#define V9X_R3D_RESULT_OK            0ul
#define V9X_R3D_RESULT_INVALID       1ul
#define V9X_R3D_RESULT_ABI           2ul
#define V9X_R3D_RESULT_STALE         3ul
#define V9X_R3D_RESULT_UNSUPPORTED   4ul
#define V9X_R3D_RESULT_NOT_READY     5ul
#define V9X_R3D_RESULT_NO_MEMORY     6ul
#define V9X_R3D_RESULT_PARTIAL       7ul
#define V9X_R3D_RESULT_INDETERMINATE 8ul
#define V9X_R3D_RESULT_TIMEOUT       9ul

/*
 * One batch is at most this many triangles after the ICD's own clipping and
 * primitive expansion: the D3D core's V9X_D3D_INDEXED_BATCH, which is what
 * every engine is sized for. A larger count is INVALID, never truncated.
 */
#define V9X_R3D_ABI_BATCH_MAX 64ul

/* Target and texture layouts, numbered as r3d.h numbers them. */
#define V9X_R3D_ABI_FORMAT_RGB565   1ul
#define V9X_R3D_ABI_FORMAT_XRGB1555 2ul
#define V9X_R3D_ABI_FORMAT_ARGB1555 3ul
#define V9X_R3D_ABI_FORMAT_ARGB4444 4ul
/* A 32 bpp desktop's target, X8R8G8B8 (docs\plans\32bpp-acceleration-and-
 * 3d.md, Phase 2). A new value of an existing field, published in
 * target_formats only by an engine that renders it; the version stays. */
#define V9X_R3D_ABI_FORMAT_XRGB8888 5ul

/*
 * A screen-space vertex, the neutral core's layout (D3DTLVERTEX's), with
 * the meanings the CPU rasterizer contract gives it
 * (docs\specifications\cpu-rasterizer-contract.md): sx/sy in pixels with
 * the origin at the target's top-left, sz 0..1 window depth, rhw the
 * texture divisor - 1/w, or q_tex/w for a projective texture - colour
 * packed ARGB, and specular's alpha the fog factor (255 unfogged). The ICD
 * has already lit, clipped and flipped y.
 */
typedef struct v9x_r3d_abi_vertex {
    float sx;
    float sy;
    float sz;
    float rhw;
    v9x_u32 color;
    v9x_u32 specular;
    float tu;
    float tv;
} V9X_R3D_ABI_VERTEX;

/*
 * A DirectDraw surface the ICD created in its own process, named by the
 * interface pointer the ICD holds - the IDirectDrawSurface, which is
 * DirectDraw's INT. That is what the DX5 callbacks hand the HAL as lpDDS,
 * so the HAL resolves it through the same guarded INT -> LCL -> GBL path
 * and the same engine rules as a Direct3D render target, and validates it
 * on every call; `surface` is never kept.
 */
typedef struct v9x_r3d_abi_surface {
    void *surface;
} V9X_R3D_ABI_SURFACE;

/*
 * A target or depth buffer named by its linear address in video memory,
 * for a caller that holds a pointer into a surface some other code created
 * and not the surface itself: ATI3DCIF.DLL, whose applications create
 * their own DirectDraw chain and hand it SURF_DRAW_PTR and SURF_Z_PTR
 * (docs\decisions\2026-10-14-3dcif-demo-census.md). The HAL takes the
 * address as an offset into its frame-buffer mapping and checks the extent
 * against video memory and the engine's limits, as it does a surface's.
 * address null: not used. format: the target's V9X_R3D_ABI_FORMAT_RGB565
 * or _XRGB1555; 0 for a depth buffer.
 */
typedef struct v9x_r3d_abi_raw {
    void *address;
    v9x_u32 pitch;              /* bytes */
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 format;
} V9X_R3D_ABI_RAW;

/*
 * One texture level in the ICD's memory, the sampler-ready 16-bit copy the
 * plan keeps beside the logical image. `bytes` is the storage the ICD owns
 * at `pixels`, checked against pitch * (height - 1) + width * 2 before a
 * texel is read.
 */
typedef struct v9x_r3d_abi_level {
    void *pixels;
    v9x_u32 bytes;
    v9x_u32 pitch;
    v9x_u32 width;
    v9x_u32 height;
} V9X_R3D_ABI_LEVEL;

#define V9X_R3D_ABI_LEVELS_MAX 10ul

#define V9X_R3D_ABI_TEXTURE_NONE 0ul
#define V9X_R3D_ABI_TEXTURE_CPU  1ul
#define V9X_R3D_ABI_TEXTURE_HW   2ul

/* Filters, level selection, addressing: D3D's numbers, as r3d.h's. */
#define V9X_R3D_ABI_FILTER_NEAREST 1ul
#define V9X_R3D_ABI_FILTER_LINEAR  2ul
#define V9X_R3D_ABI_MIP_NONE       1ul
#define V9X_R3D_ABI_MIP_POINT      2ul
#define V9X_R3D_ABI_MIP_LINEAR     3ul
#define V9X_R3D_ABI_ADDRESS_WRAP   1ul
#define V9X_R3D_ABI_ADDRESS_CLAMP  3ul

/* The two halves of the texture combine the contract separates. */
#define V9X_R3D_ABI_COLOROP_REPLACE    1ul
#define V9X_R3D_ABI_COLOROP_MODULATE   2ul
#define V9X_R3D_ABI_COLOROP_DECALALPHA 3ul
#define V9X_R3D_ABI_COLOROP_BLEND      4ul
#define V9X_R3D_ABI_ALPHAOP_FRAGMENT   0ul
#define V9X_R3D_ABI_ALPHAOP_REPLACE    1ul
#define V9X_R3D_ABI_ALPHAOP_MODULATE   2ul

typedef struct v9x_r3d_abi_texture {
    v9x_u32 storage;
    v9x_u32 format;
    /* HW: the top level's surface; its attached chain supplies the rest. */
    V9X_R3D_ABI_SURFACE surface;
    /* CPU: level 0 first, `level_count` of them. */
    const V9X_R3D_ABI_LEVEL *levels;
    v9x_u32 level_count;
    v9x_u32 min_filter;
    v9x_u32 mag_filter;
    v9x_u32 mip;
    v9x_u32 address;
    v9x_u32 color_op;
    v9x_u32 alpha_op;
    v9x_u32 env_color;
} V9X_R3D_ABI_TEXTURE;

/*
 * Fragment state. Compare functions and blend factors take r3d.h's (D3D's)
 * numbers; the alpha reference is a byte; the scissor is half-open and
 * inside the target, with 0,0,width,height meaning none; write_mask's low
 * three bits are red, green and blue. ABI 10: the fourth is alpha, read
 * only on a target that keeps it (describe's alpha_targets, a surface made
 * A8R8G8B8); every other target's alpha is not kept whatever it says.
 */
#define V9X_R3D_ABI_WRITE_RED   1ul
#define V9X_R3D_ABI_WRITE_GREEN 2ul
#define V9X_R3D_ABI_WRITE_BLUE  4ul
#define V9X_R3D_ABI_WRITE_RGB   7ul
#define V9X_R3D_ABI_WRITE_ALPHA 8ul

typedef struct v9x_r3d_abi_state {
    v9x_u32 depth_enable;
    v9x_u32 depth_write;
    v9x_u32 depth_func;
    v9x_u32 blend_enable;
    v9x_u32 src_blend;
    v9x_u32 dst_blend;
    v9x_u32 alpha_test_enable;
    v9x_u32 alpha_func;
    v9x_u32 alpha_ref;
    v9x_u32 fog_enable;
    v9x_u32 fog_color;
    v9x_u32 write_mask;
    v9x_u32 scissor_left;
    v9x_u32 scissor_top;
    v9x_u32 scissor_right;
    v9x_u32 scissor_bottom;
    /*
     * ABI 9: the stencil test, drawn only into a depth buffer with a
     * stencil (describe's stencil_bits) and ignored otherwise. The function
     * a V9X_R3D_CMP_* and the three ops V9X_R3D_ABI_STENCILOP_*, read only
     * under the enable; the reference and masks are bytes.
     */
    v9x_u32 stencil_enable;
    v9x_u32 stencil_func;
    v9x_u32 stencil_ref;
    v9x_u32 stencil_fail;
    v9x_u32 stencil_zfail;
    v9x_u32 stencil_pass;
    v9x_u32 stencil_mask;
    v9x_u32 stencil_write_mask;
} V9X_R3D_ABI_STATE;

/* Stencil operations: Direct3D's D3DSTENCILOP numbers, as r3d.h's. */
#define V9X_R3D_ABI_STENCILOP_KEEP    1ul
#define V9X_R3D_ABI_STENCILOP_ZERO    2ul
#define V9X_R3D_ABI_STENCILOP_REPLACE 3ul
#define V9X_R3D_ABI_STENCILOP_INCRSAT 4ul
#define V9X_R3D_ABI_STENCILOP_DECRSAT 5ul
#define V9X_R3D_ABI_STENCILOP_INVERT  6ul
#define V9X_R3D_ABI_STENCILOP_INCR    7ul
#define V9X_R3D_ABI_STENCILOP_DECR    8ul

/*
 * The HAL's answer to describe. `generation` changes whenever DriverInit
 * runs again - a mode change - and every later request must carry the
 * current one or be STALE.
 */
#define V9X_R3D_ABI_ENGINE_SOFTWARE 1ul
#define V9X_R3D_ABI_ENGINE_VIRGE    2ul
#define V9X_R3D_ABI_ENGINE_GEN3     3ul
#define V9X_R3D_ABI_ENGINE_MACH64   4ul
#define V9X_R3D_ABI_ENGINE_RAGE2    5ul
#define V9X_R3D_ABI_ENGINE_SIS6326  6ul
#define V9X_R3D_ABI_ENGINE_MGA      7ul
#define V9X_R3D_ABI_ENGINE_TDFX     8ul
/* Haswell's render engine (d3d_hsw.c), 2026-10-18. A new value of an
 * existing field, so the ABI version stays; front ends only log it. */
#define V9X_R3D_ABI_ENGINE_GEN75    9ul
/* The GM965's Gen4 engine (d3d_g4.c), 2026-10-21, on the same terms. */
#define V9X_R3D_ABI_ENGINE_GEN4     10ul
/* The Rage 128's CCE engine (d3d_r128.c), 2026-10-23, on the same terms. */
#define V9X_R3D_ABI_ENGINE_R128     11ul
/* The Evergreen CP engine (d3d_eg.c), 2026-10-27, on the same terms. */
#define V9X_R3D_ABI_ENGINE_EVERGREEN 12ul
/* The Carrizo CP engine (d3d_vi.c), 2026-10-28, on the same terms. */
#define V9X_R3D_ABI_ENGINE_VI       13ul
/* The RS690's R300-class engine (d3d_rs690.c), 2026-11-06, on the same
 * terms; it described as 0 until then. */
#define V9X_R3D_ABI_ENGINE_RS690    14ul
/* The RIVA 128's NV3 engine (d3d_nv3.c), 2026-11-07, on the same terms;
 * it described as 0 until then. */
#define V9X_R3D_ABI_ENGINE_NV3      15ul
/* The R6xx CP engine (d3d_r6.c, the HD 2600 XT), 2026-11-13, on the same
 * terms; it described as 0 until then. */
#define V9X_R3D_ABI_ENGINE_R600     16ul
/* The Radeon 9250's R200 engine (d3d_rv280.c), 2026-11-15, on the same
 * terms. */
#define V9X_R3D_ABI_ENGINE_RV280    17ul
/* The GeForce 210's Tesla engine (d3d_nv50.c), 2026-11-16, on the same
 * terms; it described as 0 until then, and OpenGL drew black on it
 * (Quake 3 and Quake II on M-BXMFA8). */
#define V9X_R3D_ABI_ENGINE_NV50     18ul
/* The GeForce FX 5200's Rankine engine (d3d_nv34.c), 2026-12-07, on the
 * same terms. */
#define V9X_R3D_ABI_ENGINE_NV34     19ul
/* VMware's SVGA3D (d3d_svga.c), 2026-12-15, on the same terms. */
#define V9X_R3D_ABI_ENGINE_SVGA3D   20ul
/* The GeForce RTX 3080's Ampere engine (d3d_ga102.c), 2026-12-28. The render
 * interface is refused on it so far (v9x_r3d_engine). */
#define V9X_R3D_ABI_ENGINE_GA102    21ul
/* The GeForce GT 630's Fermi engine (d3d_gf108.c), 2026-12-31. */
#define V9X_R3D_ABI_ENGINE_GF108    22ul

typedef struct v9x_r3d_abi_describe {
    v9x_u32 struct_bytes;
    v9x_u32 abi_version;
    v9x_u32 generation;
    v9x_u32 engine;
    v9x_u32 target_formats;     /* 1 << V9X_R3D_ABI_FORMAT_* */
    v9x_u32 texture_formats;
    v9x_u32 texture_size_max;
    v9x_u32 batch_max;
    char renderer[32];          /* NUL-terminated, for GL_RENDERER */
    /* What a V9X_R3D_ABI_TEXTURE_HW texture may be: the largest edge, zero
     * when the engine samples no surface textures for the interface, and
     * the shape rules below. A texture outside them is refused at draw. */
    v9x_u32 hw_texture_size_max;
    v9x_u32 hw_texture_shape;   /* V9X_R3D_ABI_HWTEX_* */
    v9x_u32 hw_texture_size_min; /* the smallest edge, 1 when any */
    /* Textures one draw may combine in one pass: 2 when the engine takes a
     * draw's texture1, 1 otherwise. */
    v9x_u32 texture_units;
    /*
     * Depth buffers: every engine with a target format takes a 16-bit one.
     * Non-zero when it also takes a 32-bit cell - a DirectDraw Z surface
     * made at dwZBufferBitDepth 32 - holding this many bits of depth: 24
     * on the Intel engines (D24X8), 32 on the MGA-2164W. Zero otherwise,
     * and with no target format.
     */
    v9x_u32 depth32_bits;
    /* ABI 7: non-zero when draw_tnl may be offered draws - the engine runs
     * T&L keys on its own vertex stage. Zero everywhere but Haswell. Each
     * draw_tnl may still be UNSUPPORTED for a key the engine cannot run
     * yet, and the ICD then draws that batch through draw. */
    v9x_u32 tnl;
    /* ABI 9: bits of stencil beside depth32_bits in the 32-bit cell, 8 on
     * Gen3 (D24S8); zero where the engine draws no stencil, and the ICD
     * then offers no pixel format with one. */
    v9x_u32 stencil_bits;
    /* ABI 10: non-zero when a target surface made A8R8G8B8 on the 32 bpp
     * desktop keeps the alpha drawn and cleared into it, DESTALPHA and
     * INVDESTALPHA read it, and write_mask's alpha bit is honoured; the
     * ICD then offers a pixel format with eight alpha bits. Zero
     * elsewhere. */
    v9x_u32 alpha_targets;
    /* ABI 11: how many stages draw_shader takes, 1 to
     * V9X_R3D_ABI_SHADER_STAGES, where the engine draws a pixel shader
     * built from fixed-function stages; zero elsewhere, and draw_shader is
     * then UNSUPPORTED. */
    v9x_u32 shader_stages;
} V9X_R3D_ABI_DESCRIBE;

#define V9X_R3D_ABI_HWTEX_SQUARE     1ul    /* width equal to height */
#define V9X_R3D_ABI_HWTEX_POW2       2ul    /* power-of-two edges */

typedef struct v9x_r3d_abi_draw {
    v9x_u32 struct_bytes;
    v9x_u32 generation;
    V9X_R3D_ABI_SURFACE target;
    V9X_R3D_ABI_SURFACE depth;  /* surface null: no depth buffer */
    V9X_R3D_ABI_TEXTURE texture;
    V9X_R3D_ABI_STATE state;
    const V9X_R3D_ABI_VERTEX *vertices;  /* 3 * triangle_count, a list */
    v9x_u32 triangle_count;
    /*
     * The second texture unit, storage NONE for a one-unit draw. Its colour
     * and alpha ops combine its texel with what unit 0 produced, as GL 1.1's
     * table 3.18 does for one unit with the fragment. A draw names unit 1
     * only with unit 0, and only to an engine whose describe said two units.
     *
     * texcoords1 holds unit 1's coordinates, two floats a vertex - tu1, tv1
     * - in the order of `vertices`, prepared as tu/tv are; null exactly when
     * texture1 is NONE. They are interpolated with the vertex's rhw, which
     * is exact when unit 0's coordinate has q = 1. The vertex keeps its 32
     * bytes, so a draw with a second unit is not clipped by the HAL: its
     * triangles arrive clipped to the drawable, as the ICD sends every one.
     */
    V9X_R3D_ABI_TEXTURE texture1;
    const float *texcoords1;
    /*
     * The target and depth by address (ABI 5), for a caller without the
     * surfaces. A draw names its target one way: either target.surface or
     * raw_target.address, never both. A raw target takes a raw depth
     * buffer or none, and a surface target a surface depth buffer or none.
     */
    V9X_R3D_ABI_RAW raw_target;
    V9X_R3D_ABI_RAW raw_depth;
} V9X_R3D_ABI_DRAW;

/*
 * ABI 7: a draw the engine transforms (docs\plans\hardware-tnl.md).
 *
 * `draw` is an ordinary draw - target, depth, textures, fragment state,
 * triangle_count, texcoords1 - whose vertices are untransformed: each
 * vertex's sx sy sz rhw hold the object position x y z w, colour and
 * specular are the vertex's colours 0 and 1 as packed ARGB, and tu tv (and
 * texcoords1) its texture coordinates. Nothing is clipped, culled or
 * flipped by the caller; the engine's clipper and setup do all three.
 *
 * key and constants: include\velocity9x\r3d_tnl.h. The viewport maps
 * normalised device coordinates to the target, origin top-left, +y in NDC
 * up the target: x = viewport_x + (ndc_x + 1) * viewport_width / 2,
 * y = viewport_y + (1 - ndc_y) * viewport_height / 2, and depth
 * depth_near + ndc_z * (depth_far - depth_near) with ndc_z in [0, 1] - the
 * caller folds OpenGL's [-1, 1] into the projection. The state's scissor is
 * applied on top of the viewport. cull: the winding, on the target, that is
 * discarded (V9X_R3D_ABI_CULL_*). provoking: the vertex of each triangle
 * whose colour a flat-shaded triangle takes, 0 or 2.
 *
 * Indexed (indices non-null): draw->vertices holds vertex_count vertices,
 * each sent once, and the triangles are a list of index_count 16-bit
 * indices into them - a multiple of 3, every index below vertex_count.
 * draw->triangle_count is then 1 and means nothing; texcoords1, when
 * present, holds two floats per vertex in the vertices' order. This is
 * the form the ICD sends: a strip or fan shares its vertices, and on a
 * chip whose aperture is uncached each vertex copied once instead of up
 * to three times is most of what a T&L draw costs the CPU. Without
 * indices the draw is a list of 3 * triangle_count vertices, as draw's.
 */
#define V9X_R3D_ABI_CULL_NONE 0ul
#define V9X_R3D_ABI_CULL_CW   1ul
#define V9X_R3D_ABI_CULL_CCW  2ul
/* 480 vertices of 32 bytes and 1536 indices fill what Haswell's slot
 * vertex area has left beside 16 segments' state and their batch
 * (d3d_hsw.c). */
#define V9X_R3D_ABI_TNL_VERTICES_MAX 480ul
#define V9X_R3D_ABI_TNL_INDICES_MAX  1536ul

/*
 * Segments (indexed draws only): several draws in one request, so the
 * engine can put them in one batch (docs\plans\hardware-tnl.md, step 3b).
 * They partition the index list in order - the first from index 0, each
 * after the one before, the last ending at index_count - and each draws
 * its range with its own draw's textures and fragment state and its own
 * constants. Every segment's draw names the request's target and depth
 * buffer and the same scissor; its vertices and triangle count are not
 * read. The request's own draw then supplies the target, depth and
 * vertices, and its texture, state and constants are not used.
 */
#define V9X_R3D_ABI_TNL_SEGMENTS_MAX 16ul

typedef struct v9x_r3d_abi_tnl_segment {
    const struct v9x_r3d_abi_draw *draw;
    const V9X_R3D_TNL_CONSTANTS *constants;
    v9x_u32 first_index;
    v9x_u32 index_count;
} V9X_R3D_ABI_TNL_SEGMENT;

typedef struct v9x_r3d_abi_tnl_draw {
    v9x_u32 struct_bytes;
    const V9X_R3D_ABI_DRAW *draw;
    const V9X_R3D_TNL_KEY *key;
    const V9X_R3D_TNL_CONSTANTS *constants;
    float viewport_x;
    float viewport_y;
    float viewport_width;
    float viewport_height;
    float depth_near;
    float depth_far;
    v9x_u32 cull;
    v9x_u32 provoking;
    const v9x_u16 *indices;
    v9x_u32 index_count;
    v9x_u32 vertex_count;
    const V9X_R3D_ABI_TNL_SEGMENT *segments;   /* null: one draw */
    v9x_u32 segment_count;
    /*
     * ABI 8: object-space normals, three floats a vertex in the order of
     * draw->vertices (vertex_count of them when indexed, three a triangle
     * otherwise). Non-null exactly when the key has V9X_R3D_TNL_IN_NORMAL.
     */
    const float *normals;
} V9X_R3D_ABI_TNL_DRAW;

/* Triangles that reached the engine, meaningful for OK and PARTIAL. */
typedef struct v9x_r3d_abi_outcome {
    v9x_u32 result;
    v9x_u32 submitted;
} V9X_R3D_ABI_OUTCOME;

typedef struct v9x_r3d_abi_rect {
    v9x_u32 left;
    v9x_u32 top;
    v9x_u32 right;
    v9x_u32 bottom;
} V9X_R3D_ABI_RECT;

typedef struct v9x_r3d_abi_clear {
    v9x_u32 struct_bytes;
    v9x_u32 generation;
    V9X_R3D_ABI_SURFACE target;
    V9X_R3D_ABI_SURFACE depth;
    v9x_u32 clear_color;
    v9x_u32 clear_depth;
    /* 0xAARRGGBB since ABI 10; the alpha byte reaches only a target that
     * keeps alpha (describe's alpha_targets), under write_mask's alpha. */
    v9x_u32 color_value;
    /* 0..0xFFFFFF, the 24-bit full scale whatever the buffer holds: the HAL
     * narrows it for a 16-bit buffer and widens it for 32 bits of depth, as
     * Direct3D's Clear2 does with its float. */
    v9x_u32 depth_value;
    v9x_u32 write_mask;         /* V9X_R3D_ABI_WRITE_* */
    v9x_u32 write_depth;
    const V9X_R3D_ABI_RECT *rects;  /* drawable and scissor, intersected */
    v9x_u32 rect_count;
    /* ABI 9: the depth surface's stencil to stencil_value, only the bits
     * of stencil_write_mask written (glStencilMask); both bytes. Ignored
     * for a depth buffer without a stencil. */
    v9x_u32 clear_stencil;
    v9x_u32 stencil_value;
    v9x_u32 stencil_write_mask;
} V9X_R3D_ABI_CLEAR;

/*
 * ABI 11: a draw whose texture stages are Direct3D's fixed-function ones,
 * drawn as the ps.1.1 program they make (v9x_d3d_ps_fixed). Each stage
 * states D3DTSS_COLOROP, COLORARG1/2, ALPHAOP, ALPHAARG1/2 as Direct3D
 * numbers them, raw, and its texture: NONE, or a HW surface (a cube map is
 * sampled as one when its surface was made as one); CPU levels are not
 * taken. The cascade ends at the first stage whose colour op is
 * D3DTOP_DISABLE (1). texture_factor is D3DRS_TEXTUREFACTOR (D3DCOLOR);
 * specular non-zero adds the specular colour after the stages.
 *
 * Vertices: V9X_R3D_ABI_SHADER_FLOATS floats each, three a triangle in a
 * list, already clipped as a draw's are: sx sy sz rhw; diffuse r g b a;
 * specular r g b and the fog factor (1 unfogged) in its a; then stage 0,
 * 1, 2 and 3's coordinates s t r q, which the engine divides by q per
 * pixel. Colours are 0 to 1. Target, depth and state are a draw's.
 */
#define V9X_R3D_ABI_SHADER_STAGES 3ul
#define V9X_R3D_ABI_SHADER_FLOATS 28ul
#define V9X_R3D_ABI_D3DTOP_DISABLE 1ul

typedef struct v9x_r3d_abi_shader_stage {
    V9X_R3D_ABI_TEXTURE texture;
    v9x_u32 color_op;
    v9x_u32 color_arg1;
    v9x_u32 color_arg2;
    v9x_u32 alpha_op;
    v9x_u32 alpha_arg1;
    v9x_u32 alpha_arg2;
} V9X_R3D_ABI_SHADER_STAGE;

typedef struct v9x_r3d_abi_shader_draw {
    v9x_u32 struct_bytes;
    v9x_u32 generation;
    V9X_R3D_ABI_SURFACE target;
    V9X_R3D_ABI_SURFACE depth;
    V9X_R3D_ABI_STATE state;
    v9x_u32 stage_count;
    V9X_R3D_ABI_SHADER_STAGE stages[V9X_R3D_ABI_SHADER_STAGES];
    v9x_u32 texture_factor;
    v9x_u32 specular;
    const float *vertices;
    v9x_u32 triangle_count;
} V9X_R3D_ABI_SHADER_DRAW;

typedef v9x_u32 (V9X_R3D_CALL *V9X_R3D_DESCRIBE_FN)(
    V9X_R3D_ABI_DESCRIBE *out);
typedef v9x_u32 (V9X_R3D_CALL *V9X_R3D_DRAW_FN)(
    const V9X_R3D_ABI_DRAW *draw, V9X_R3D_ABI_OUTCOME *outcome);
typedef v9x_u32 (V9X_R3D_CALL *V9X_R3D_CLEAR_FN)(
    const V9X_R3D_ABI_CLEAR *clear);
/* Submit pending work for progress; no completion is implied. */
typedef v9x_u32 (V9X_R3D_CALL *V9X_R3D_FLUSH_FN)(v9x_u32 generation);
/* Completion and CPU visibility of everything submitted before it: OK only
 * when observed, TIMEOUT or INDETERMINATE otherwise. */
typedef v9x_u32 (V9X_R3D_CALL *V9X_R3D_FINISH_FN)(v9x_u32 generation);
/* ABI 7. UNSUPPORTED means nothing was emitted: the caller may draw the
 * same triangles through draw, transformed itself. */
typedef v9x_u32 (V9X_R3D_CALL *V9X_R3D_DRAW_TNL_FN)(
    const V9X_R3D_ABI_TNL_DRAW *draw, V9X_R3D_ABI_OUTCOME *outcome);
/* ABI 11. UNSUPPORTED means nothing was emitted: the stages do not make a
 * program the engine draws, or it has none; the caller draws otherwise. */
typedef v9x_u32 (V9X_R3D_CALL *V9X_R3D_DRAW_SHADER_FN)(
    const V9X_R3D_ABI_SHADER_DRAW *draw, V9X_R3D_ABI_OUTCOME *outcome);

/*
 * ABI 12: memory for a texture's CPU levels that the CPU engine's helpers on
 * other processors can read (V9X_R3D_ABI_LEVEL.pixels). Levels in any other
 * memory draw the same, on one processor. Null when the engine is not the
 * CPU's, nothing helps it or none is left: the caller's own memory then.
 * The storage is the process's until it is freed or the process ends, whatever
 * becomes of the caller's device. free answers 1 for what alloc gave and 0
 * for anything else, untouched; no draw may be under way.
 */
typedef void *(V9X_R3D_CALL *V9X_R3D_STORAGE_ALLOC_FN)(v9x_u32 bytes);
typedef v9x_u32 (V9X_R3D_CALL *V9X_R3D_STORAGE_FREE_FN)(void *storage);

typedef struct v9x_r3d_interface {
    v9x_u32 abi_version;
    v9x_u32 struct_bytes;
    V9X_R3D_DESCRIBE_FN describe;
    V9X_R3D_DRAW_FN draw;
    V9X_R3D_CLEAR_FN clear;
    V9X_R3D_FLUSH_FN flush;
    V9X_R3D_FINISH_FN finish;
    V9X_R3D_DRAW_TNL_FN draw_tnl;
    V9X_R3D_DRAW_SHADER_FN draw_shader;
    V9X_R3D_STORAGE_ALLOC_FN storage_alloc;
    V9X_R3D_STORAGE_FREE_FN storage_free;
} V9X_R3D_INTERFACE;

/* The export: null unless `abi_version` and `struct_bytes` are exactly
 * this header's. */
typedef const V9X_R3D_INTERFACE *(V9X_R3D_CALL *V9X_R3D_ENTRY_FN)(
    v9x_u32 abi_version, v9x_u32 struct_bytes);

/*
 * The layout, frozen. A change to any of these is a new ABI version, not
 * an edit. Checked only where pointers are 32 bits.
 */
#if defined(__WATCOMC__) || defined(_M_IX86) || defined(__i386__)
typedef char v9x_r3d_abi_assert_vertex[sizeof(V9X_R3D_ABI_VERTEX) == 32 ? 1 : -1];
typedef char v9x_r3d_abi_assert_level[sizeof(V9X_R3D_ABI_LEVEL) == 20 ? 1 : -1];
typedef char v9x_r3d_abi_assert_texture[sizeof(V9X_R3D_ABI_TEXTURE) == 48 ? 1 : -1];
typedef char v9x_r3d_abi_assert_state[sizeof(V9X_R3D_ABI_STATE) == 96 ? 1 : -1];
typedef char v9x_r3d_abi_assert_describe[sizeof(V9X_R3D_ABI_DESCRIBE) == 100 ? 1 : -1];
typedef char v9x_r3d_abi_assert_shader_stage[sizeof(V9X_R3D_ABI_SHADER_STAGE) == 72 ? 1 : -1];
typedef char v9x_r3d_abi_assert_shader_draw[sizeof(V9X_R3D_ABI_SHADER_DRAW) == 348 ? 1 : -1];
typedef char v9x_r3d_abi_assert_tnl_draw[sizeof(V9X_R3D_ABI_TNL_DRAW) == 72 ? 1 : -1];
typedef char v9x_r3d_abi_assert_tnl_segment[sizeof(V9X_R3D_ABI_TNL_SEGMENT) == 16 ? 1 : -1];
typedef char v9x_r3d_abi_assert_raw[sizeof(V9X_R3D_ABI_RAW) == 20 ? 1 : -1];
typedef char v9x_r3d_abi_assert_draw[sizeof(V9X_R3D_ABI_DRAW) == 260 ? 1 : -1];
typedef char v9x_r3d_abi_assert_clear[sizeof(V9X_R3D_ABI_CLEAR) == 60 ? 1 : -1];
/* The stencil ops restate r3d.h's, which restate Direct3D's. */
typedef char v9x_r3d_abi_assert_stencilop[
    (V9X_R3D_ABI_STENCILOP_KEEP == 1ul && V9X_R3D_ABI_STENCILOP_ZERO == 2ul &&
     V9X_R3D_ABI_STENCILOP_REPLACE == 3ul &&
     V9X_R3D_ABI_STENCILOP_INCRSAT == 4ul &&
     V9X_R3D_ABI_STENCILOP_DECRSAT == 5ul &&
     V9X_R3D_ABI_STENCILOP_INVERT == 6ul &&
     V9X_R3D_ABI_STENCILOP_INCR == 7ul && V9X_R3D_ABI_STENCILOP_DECR == 8ul)
        ? 1 : -1];
typedef char v9x_r3d_abi_assert_interface[sizeof(V9X_R3D_INTERFACE) == 44 ? 1 : -1];
#endif

#endif /* VELOCITY9X_R3D_ABI_H */
