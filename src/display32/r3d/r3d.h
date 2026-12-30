/*
 * The neutral render core: what every 3D front end - the DX5 Direct3D HAL in
 * src\display32\d3d today, the OpenGL ICD the plan adds - hands the engines,
 * and the screen-space work that is the same for all of them.
 *
 * This header names no API. Its vertex is the screen-space vertex every
 * engine consumes, its clipper cuts against a rectangle, and its list
 * builder knows nothing about where a batch goes: the front end supplies a
 * batch sink and a cull decision as callbacks. Nothing in src\display32\r3d
 * includes a DDHAL or OS header, so all of it compiles on the host and is
 * held to tests (docs\plans\opengl-1.1-icd.md, Phase 1).
 *
 * Phase 1a moved the clipper and list builder here out of d3d_core.c
 * unchanged in behaviour. The D3D core casts its V9X_D3DTLVERTEX to this
 * vertex: the two are declared field for field the same, the size is
 * asserted below and the offsets in tests\host\test_r3d_clip.c.
 */
#ifndef VELOCITY9X_R3D_H
#define VELOCITY9X_R3D_H

#include "velocity9x/types.h"
#include "velocity9x/ps11.h"
#include "velocity9x/shader9.h"
#include "velocity9x/r3d_tnl.h"

/*
 * A screen-space vertex: D3DTLVERTEX's layout, which is also what the
 * engines' converters read. sx/sy are pixels, sz is 0..1 depth, rhw is
 * 1/w, colour and specular are packed ARGB, tu/tv are texture coordinates.
 */
typedef struct v9x_r3d_vertex {
    float sx;
    float sy;
    float sz;
    float rhw;
    v9x_u32 color;
    v9x_u32 specular;
    float tu;
    float tv;
} V9X_R3D_VERTEX;

typedef char v9x_r3d_assert_vertex_32[sizeof(V9X_R3D_VERTEX) == 32 ? 1 : -1];

/*
 * A triangle clipped against four edges has at most seven vertices; eight is
 * the buffer both stages of the clipper use. A fan over eight vertices is
 * six triangles.
 */
#define V9X_R3D_CLIP_MAX_VERTICES 8u
#define V9X_R3D_MAX_FAN_TRIANGLES 6u

/*
 * How far off the target the clipper takes a vertex, in pixels either way.
 * The clipper's own bound and no engine's: an edge is cut in single
 * precision, 24 bits, so at 2^20 a cut lands within a sixteenth of a pixel
 * along the edge, and beyond it the error grows to whole pixels.
 */
#define V9X_R3D_CLIP_REACH 1048576.0f

/*
 * Clip one triangle to the rectangle [0, width) x [0, height), Sutherland-
 * Hodgman against the four edges in the order left, right, top, bottom,
 * with perspective-correct texture coordinates at each cut.
 *
 * A vertex whose sx or sy is not finite, or lies outside
 * +/- V9X_R3D_CLIP_REACH, refuses the whole triangle with -1. Otherwise the result holds the
 * clipped polygon and the count (0 when nothing is left) is returned.
 */
int v9x_r3d_clip_triangle(const V9X_R3D_VERTEX *triangle,
                          float width,
                          float height,
                          V9X_R3D_VERTEX *result);

/*
 * A clip rectangle in screen coordinates, edges included as the target's
 * are: a Direct3D viewport. v9x_r3d_clip_triangle is this with
 * { 0, 0, width, height }.
 */
typedef struct v9x_r3d_rect {
    float left;
    float top;
    float right;
    float bottom;
} V9X_R3D_RECT;

int v9x_r3d_clip_triangle_rect(const V9X_R3D_VERTEX *triangle,
                               const V9X_R3D_RECT *rect,
                               V9X_R3D_VERTEX *result);

/*
 * The same for a triangle that also carries a second unit's coordinates,
 * uv1 holding tu1 tv1 for each of its three vertices: result as
 * v9x_r3d_clip_triangle gives it, and result_uv1 each result vertex's tu1
 * tv1, perspective-correct at a cut as tu tv are. The cuts depend only on
 * the positions, so it is the one-unit clip run twice, the second time
 * with the second unit's coordinates in tu tv. scratch holds
 * V9X_R3D_CLIP_MAX_VERTICES + 3 vertices, the caller's: HAL callbacks run
 * on small stacks.
 */
int v9x_r3d_clip_triangle_uv1(const V9X_R3D_VERTEX *triangle,
                              const float *uv1, float width, float height,
                              V9X_R3D_VERTEX *scratch,
                              V9X_R3D_VERTEX *result, float *result_uv1);

/*
 * Non-zero when all three vertices lie on [0, width] x [0, height], edges
 * included, and every coordinate is finite. A NaN answers no so it reaches
 * the clipper, which refuses it with a count.
 */
int v9x_r3d_triangle_on_target(const V9X_R3D_VERTEX *triangle,
                               float width,
                               float height);

/* The same on rect. */
int v9x_r3d_triangle_on_rect(const V9X_R3D_VERTEX *triangle,
                             const V9X_R3D_RECT *rect);

/*
 * The vocabulary of a draw, numbered as Direct3D numbers the same concepts
 * (d3dtypes.h: D3DCMP_*, D3DBLEND_*, D3DFILTER_*, D3DTADDRESS_*,
 * D3DTBLEND_*), so the D3D front end passes its render state through
 * untranslated and src\display32\d3d\d3d_state.c asserts the equality at
 * compile time - the arrangement d3d_raster.h already uses. A front end with
 * another vocabulary maps to these. A concept Direct3D lacks takes a value
 * outside its range when one is added.
 */
#define V9X_R3D_CMP_NEVER          1ul
#define V9X_R3D_CMP_LESS           2ul
#define V9X_R3D_CMP_EQUAL          3ul
#define V9X_R3D_CMP_LESSEQUAL      4ul
#define V9X_R3D_CMP_GREATER        5ul
#define V9X_R3D_CMP_NOTEQUAL       6ul
#define V9X_R3D_CMP_GREATEREQUAL   7ul
#define V9X_R3D_CMP_ALWAYS         8ul

/* D3DSTENCILOP_*: the saturating INCRSAT and DECRSAT, then INVERT, then
 * the wrapping INCR and DECR. */
#define V9X_R3D_STENCILOP_KEEP     1ul
#define V9X_R3D_STENCILOP_ZERO     2ul
#define V9X_R3D_STENCILOP_REPLACE  3ul
#define V9X_R3D_STENCILOP_INCRSAT  4ul
#define V9X_R3D_STENCILOP_DECRSAT  5ul
#define V9X_R3D_STENCILOP_INVERT   6ul
#define V9X_R3D_STENCILOP_INCR     7ul
#define V9X_R3D_STENCILOP_DECR     8ul

/*
 * The stencil test of one draw: Direct3D's render states 52-59 as they
 * stand, func a V9X_R3D_CMP_*, the three ops V9X_R3D_STENCILOP_*, the
 * reference and masks DWORDs of which an 8-bit buffer uses the low byte.
 */
typedef struct v9x_r3d_stencil {
    v9x_u32 enable;
    v9x_u32 func;
    v9x_u32 ref;
    v9x_u32 fail;
    v9x_u32 zfail;
    v9x_u32 pass;
    v9x_u32 mask;
    v9x_u32 write_mask;
    /* DirectX 9's two-sided stencil (slice 5f4 of docs\plans\
     * directx9c-shader-model-3.md): with two_sided, a counter-clockwise
     * triangle takes ccw_func and the ccw ops, the reference and masks
     * shared. Zero from every caller but Direct3D's. */
    v9x_u32 two_sided;
    v9x_u32 ccw_func;
    v9x_u32 ccw_fail;
    v9x_u32 ccw_zfail;
    v9x_u32 ccw_pass;
} V9X_R3D_STENCIL;

#define V9X_R3D_BLEND_ZERO         1ul
#define V9X_R3D_BLEND_ONE          2ul
#define V9X_R3D_BLEND_SRCCOLOR     3ul
#define V9X_R3D_BLEND_INVSRCCOLOR  4ul
#define V9X_R3D_BLEND_SRCALPHA     5ul
#define V9X_R3D_BLEND_INVSRCALPHA  6ul
#define V9X_R3D_BLEND_DESTALPHA    7ul
#define V9X_R3D_BLEND_INVDESTALPHA 8ul
#define V9X_R3D_BLEND_DESTCOLOR    9ul
#define V9X_R3D_BLEND_INVDESTCOLOR 10ul
#define V9X_R3D_BLEND_SRCALPHASAT  11ul
/* DirectX 9's (d3d9types.h D3DBLEND 12-15), which only the Direct3D
 * front end states: BOTH* as a source sets both factors; BLENDFACTOR
 * takes the draw's blend_factor. An engine that does not know them
 * refuses the draw. */
#define V9X_R3D_BLEND_BOTHSRCALPHA    12ul
#define V9X_R3D_BLEND_BOTHINVSRCALPHA 13ul
#define V9X_R3D_BLEND_BLENDFACTOR     14ul
#define V9X_R3D_BLEND_INVBLENDFACTOR  15ul

/* D3DBLENDOP 1-5 (d3d9types.h): the source term less the destination
 * term, the reverse, and the per-channel minimum and maximum, which
 * Direct3D takes of the colours unscaled. A draw's blend_op of 0 adds,
 * as ADD does. */
#define V9X_R3D_BLENDOP_ADD         1ul
#define V9X_R3D_BLENDOP_SUBTRACT    2ul
#define V9X_R3D_BLENDOP_REVSUBTRACT 3ul
#define V9X_R3D_BLENDOP_MIN         4ul
#define V9X_R3D_BLENDOP_MAX         5ul

/* V9X_R3D_DRAW.color_write_off's channels, D3DRS_COLORWRITEENABLE's bits:
 * the alpha one is also the render interface's masked alpha (ABI 10). */
#define V9X_R3D_COLOR_WRITE_OFF_ALPHA 8ul

#define V9X_R3D_FILTER_NEAREST          1ul
#define V9X_R3D_FILTER_LINEAR           2ul
#define V9X_R3D_FILTER_MIPNEAREST       3ul
#define V9X_R3D_FILTER_MIPLINEAR        4ul
#define V9X_R3D_FILTER_LINEARMIPNEAREST 5ul
#define V9X_R3D_FILTER_LINEARMIPLINEAR  6ul

#define V9X_R3D_ADDRESS_WRAP   1ul
#define V9X_R3D_ADDRESS_MIRROR 2ul
#define V9X_R3D_ADDRESS_CLAMP  3ul
#define V9X_R3D_ADDRESS_BORDER 4ul
/* D3DTADDRESS_MIRRORONCE (d3d8types.h), only in a texture's address_u
 * and address_v: the combined `address` never carries it. */
#define V9X_R3D_ADDRESS_MIRRORONCE 5ul

/* How the texel combines with the fragment colour: D3DTBLEND_*'s numbers.
 * The split into a colour op and an alpha op that the plan describes comes
 * when the software rasterizer grows the ops (Phase 2); until then the
 * engines translate these themselves, as they always have. */
#define V9X_R3D_TEXOP_DECAL         1ul
#define V9X_R3D_TEXOP_MODULATE      2ul
#define V9X_R3D_TEXOP_DECALALPHA    3ul
#define V9X_R3D_TEXOP_MODULATEALPHA 4ul
#define V9X_R3D_TEXOP_DECALMASK     5ul
#define V9X_R3D_TEXOP_MODULATEMASK  6ul
#define V9X_R3D_TEXOP_COPY          7ul
#define V9X_R3D_TEXOP_ADD           8ul

#define V9X_R3D_SHADE_FLAT    1ul
#define V9X_R3D_SHADE_GOURAUD 2ul

/* Render-target layouts: the two 16 bpp ones the engines write and the
 * 32 bpp one, numbered as V9X_D3D_TARGET_FORMAT_* and
 * V9X_D3D_RASTER_PIXFMT_* already are. 3 and 4 are texture layouts in the
 * ABI's one numbering, so XRGB8888 is 5. */
#define V9X_R3D_FORMAT_RGB565   1ul
#define V9X_R3D_FORMAT_XRGB1555 2ul
#define V9X_R3D_FORMAT_XRGB8888 5ul
/* Direct3D 9's float targets, 16 + (D3DFORMAT - 111): R16F, G16R16F,
 * A16B16G16R16F, R32F, G32R32F, A32B32G32R32F. Drawn by an engine with
 * limits.float_targets only; the CPU paths refuse them. */
#define V9X_R3D_FORMAT_R16F          16ul
#define V9X_R3D_FORMAT_A32B32G32R32F 21ul

/* A draw's depth.format: zero is the engine's 16-bit depth, as every draw
 * had; Z24X8 a 32-bit cell with 24 bits of depth, which only an engine
 * with depth32_bits is given (d3d_core.c). */
#define V9X_R3D_DEPTH_Z16   0ul
#define V9X_R3D_DEPTH_Z24X8 1ul

/*
 * A surface as a draw names it: where it is in video memory, its shape, and
 * the front end's own object for it (the D3D core's surface LCL), which the
 * core carries but never reads. An engine that needs more than the offset
 * - the ViRGE's colour-key rewrite, Gen3's mip-tree layout - takes it from
 * the object through the front end's services.
 */
typedef struct v9x_r3d_surface {
    v9x_u32 offset;
    v9x_u32 pitch;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 format;
    void *object;
} V9X_R3D_SURFACE;

/*
 * The bound texture: its object, null when the draw is untextured, and the
 * sampling state. wrap_either is the ViRGE-shaped "either axis wraps" that
 * D3DRENDERSTATE_WRAPU/WRAPV were folded into before Gen3 needed each axis.
 */
typedef struct v9x_r3d_texture {
    void *object;
    v9x_u32 min_filter;
    v9x_u32 mag_filter;
    v9x_u32 op;
    v9x_u32 address;
    v9x_u32 border;
    v9x_u32 wrap_u;
    v9x_u32 wrap_v;
    v9x_u32 wrap_either;
    /*
     * A CPU-resident texture, for an explicit draw (below) whose front end
     * keeps its own sampler-ready levels - the OpenGL ICD's: `object` is
     * then null and `levels` names `level_count` of them, level 0 first,
     * each validated by the render interface before it gets here. The
     * format and the three combine fields take the render interface's
     * numbers (V9X_R3D_ABI_FORMAT_*, _MIP_*, _COLOROP_*, _ALPHAOP_*).
     */
    const struct v9x_r3d_level *levels;
    v9x_u32 level_count;
    v9x_u32 format;
    v9x_u32 mip;
    v9x_u32 color_op;
    v9x_u32 alpha_op;
    v9x_u32 env_color;
    /*
     * Direct3D only: 1 when `op`'s MODULATE or DECAL is to take the vertex's
     * alpha even from a texture that has its own - a DX6+ stage 0 whose
     * alpha selects DIFFUSE (v9x_d3d_state_stage0_alpha_diffuse). An engine
     * that does not read it draws the DX5 blend as before.
     */
    v9x_u32 alpha_diffuse;
    /*
     * Direct3D only: D3DTSS_MIPMAPLODBIAS's float, as its bits, added to
     * the sampler's level of detail (slice 5f2 of docs\plans\
     * directx9c-shader-model-3.md); 0 from every other caller, which is
     * no bias.
     */
    v9x_u32 lod_bias;
    /*
     * Direct3D only, slice 5f3: each axis's address apart (WRAP to
     * MIRRORONCE), 0 to take `address`; the anisotropic filter's ratio
     * (D3DTSS_MAXANISOTROPY) when the minification filter is
     * ANISOTROPIC, 0 otherwise. `border` is the stage's own colour. 0
     * from every other caller.
     */
    v9x_u32 address_u;
    v9x_u32 address_v;
    v9x_u32 anisotropy;
    /* DirectX 9 only: D3DSAMP_SRGBTEXTURE, the red, green and blue read as
     * sRGB and made linear. 0 from every other caller. */
    v9x_u32 srgb;
} V9X_R3D_TEXTURE;

/* A colour combine past the render interface's, which only the Direct3D
 * front end states: C = Cin + Ct (D3DTOP_ADD). The interface's validation
 * stops at V9X_R3D_ABI_COLOROP_BLEND, so no ICD draw carries it, and an
 * engine that does not know it refuses the draw. */
#define V9X_R3D_COLOROP_ADD 5ul
/* Likewise C = 2 Cin Ct, saturated (D3DTOP_MODULATE2X), stated only for an
 * engine whose limits say modulate2x. UT2004 lights 73 % of its draws so
 * and its lightmaps under it (the 4570, boot 236). */
#define V9X_R3D_COLOROP_MODULATE2X 6ul
/* Likewise C = Cin, the texel's colour unread, with alpha_op saying how
 * the texel's alpha is taken (a decal stage, d3d_state.h
 * v9x_d3d_state_stage0_color_input), stated only for an engine whose
 * limits say color_input. */
#define V9X_R3D_COLOROP_INPUT 7ul

/* One CPU texture level: storage the front end owns for the call. */
typedef struct v9x_r3d_level {
    const void *pixels;
    v9x_u32 pitch;
    v9x_u32 width;
    v9x_u32 height;
} V9X_R3D_LEVEL;

/*
 * One batch's whole description. Nothing initialises this positionally, so
 * a field may be inserted where it reads best; the append-only rule of the
 * ops table does not apply here.
 *
 * depth.object is null when no depth surface is bound; depth_enable is the
 * application's state on top of that. The three-part test the engines make
 * (enabled, bound, and a non-zero pitch) is v9x_d3d_state_depth_active.
 *
 * color_key_enable and alpha_force are the D3D front end's knobs: an engine
 * that serves them reads them, and every other front end leaves them zero.
 */
typedef struct v9x_r3d_draw {
    V9X_R3D_SURFACE target;
    V9X_R3D_SURFACE depth;
    v9x_u32 depth_enable;
    v9x_u32 depth_write;
    v9x_u32 depth_func;
    V9X_R3D_TEXTURE texture;
    v9x_u32 blend_enable;
    v9x_u32 src_blend;
    v9x_u32 dst_blend;
    /*
     * DirectX 9's blending (slice 5f1 of docs\plans\directx9c-shader-
     * model-3.md), from the Direct3D front end; every other caller leaves
     * them 0, which means what it meant before. blend_op: a
     * V9X_R3D_BLENDOP_*, 0 for ADD. blend_factor: D3DRS_BLENDFACTOR's
     * D3DCOLOR, read only under a BLENDFACTOR factor. color_write_off:
     * the channels D3DRS_COLORWRITEENABLE leaves alone (RED 1, GREEN 2,
     * BLUE 4, ALPHA 8), 0 when every channel is written.
     */
    v9x_u32 blend_op;
    v9x_u32 blend_factor;
    v9x_u32 color_write_off;    /* V9X_R3D_COLOR_WRITE_OFF_* */
    /* Slice 5f2: D3DRS_DEPTHBIAS and SLOPESCALEDEPTHBIAS, floats as their
     * bits, Direct3D's offset = slope_bias x the triangle's largest depth
     * slope + depth_bias, in depth units; 0 from every other caller. */
    v9x_u32 depth_bias;
    v9x_u32 slope_bias;
    v9x_u32 alpha_test_enable;
    v9x_u32 alpha_func;
    v9x_u32 alpha_ref;
    v9x_u32 shade_mode;
    v9x_u32 specular_enable;
    v9x_u32 fog_enable;
    v9x_u32 fog_color;
    v9x_u32 color_key_enable;
    v9x_u32 alpha_force;
    /*
     * Non-zero when the front end states everything below and the engine
     * must honour it exactly or refuse the draw in accepts(): the render
     * interface sets it; the Direct3D front end never does, so no Direct3D
     * draw changes meaning. An explicit draw is perspective-correct, takes
     * any factor pair and the alpha test, and carries a scissor in surface
     * rows (half-open, inside the target) and a write mask
     * (V9X_R3D_ABI_WRITE_*).
     */
    v9x_u32 explicit_state;
    v9x_u32 scissor_left;
    v9x_u32 scissor_top;
    v9x_u32 scissor_right;
    v9x_u32 scissor_bottom;
    v9x_u32 write_mask;
    /* Non-zero when the caller has seen every vertex of the draw with
     * alpha 255; zero when unknown. An engine's accepts() has no vertices,
     * so this is how one that must know (the Mach64's MODULATEALPHA) can. */
    v9x_u32 vertex_alpha_opaque;
    /*
     * What the engine adds to every vertex's sx and sy as it copies it:
     * half a pixel for a Direct3D draw on an engine whose limits say
     * centre_in_engine (d3d_core.c, v9x_d3d_centre), zero from every other
     * caller, whose vertices are already where they are drawn.
     */
    float centre_offset;
    /*
     * A second texture unit, from the render interface only: texcoords1 is
     * non-null exactly when there is one, and then holds two floats a
     * vertex - tu1, tv1 - in the order of the vertices ops->draw receives.
     * texture1 is described as `texture` is, and on such a draw both carry
     * their combine in color_op/alpha_op/env_color whatever their storage;
     * `op` is not set. Only an engine whose limits say two units is handed
     * one, and the core does not clip it (docs\plans\gen3-sgis-
     * multitexture.md). Direct3D leaves texcoords1 null.
     */
    V9X_R3D_TEXTURE texture1;
    const float *texcoords1;
    /* The stencil test (docs\plans\stencil-buffers.md); enable zero, and
     * every field with it, unless the depth surface has a stencil. */
    V9X_R3D_STENCIL stencil;
    /* Nonzero when the XRGB8888-layout target keeps an alpha (A8R8G8B8,
     * framebuffer alpha) on an engine with limits.alpha_targets: its alpha
     * is written and DESTALPHA reads it. Zero - every other target and
     * every caller that clears the draw - is Direct3D's alpha of one. */
    v9x_u32 target_alpha;
    /* DirectX 9 only: D3DRS_SRGBWRITEENABLE, what the draw writes is linear
     * and stored as sRGB. 0 from every other caller. */
    v9x_u32 srgb_write;
} V9X_R3D_DRAW;

/*
 * What a draw under a DirectX 8 pixel shader adds to V9X_R3D_DRAW (step 5b
 * of docs\plans\haswell-ddi8-pixel-shaders.md). The draw's own `texture`
 * and `texture1` are unused; its target, depth, blend, alpha test, fog and
 * scissor state apply as to any draw.
 *
 * program: the parsed shader (velocity9x/ps11.h); serial names it while it
 * lives, for an engine's kernel cache. env: the constants, each stage's
 * bump terms, and which stages are cube maps or projected. texture[N]:
 * stage N's texture as `texture` is described, object null for none.
 *
 * The vertices are V9X_R3D_SHADER_FLOATS floats each, three a triangle in
 * a list: sx sy sz rhw, diffuse r g b a, specular r g b a, then stage 0-3's
 * coordinates x y z w (d3d_ps.h's wide vertex).
 */
#define V9X_R3D_SHADER_STAGES 4u
#define V9X_R3D_SHADER_FLOATS 28u

/*
 * v9x_r3d_clip_triangle for three of those vertices: the same reach,
 * edges and answers, with every float after rhw - colours as well as
 * coordinates - perspective-correct at a cut, since a pixel shader's
 * inputs are interpolated so (intel_hsw_ps11.h), and a plain blend where
 * the two ends' rhw is equal. scratch holds 2 * V9X_R3D_CLIP_MAX_VERTICES
 * vertices and result V9X_R3D_CLIP_MAX_VERTICES, both the caller's: HAL
 * callbacks run on small stacks.
 */
int v9x_r3d_clip_wide(const float *triangle, float width, float height,
                      float *scratch, float *result);

/* The same cut to rect (v9x_r3d_clip_triangle_rect). */
int v9x_r3d_clip_wide_rect(const float *triangle, const V9X_R3D_RECT *rect,
                           float *scratch, float *result);

/* The same for vertices of floats floats each, 5 to
 * V9X_R3D_WIDE_MAX_FLOATS (PS 2.0's 45-float vertex, d3d_ps9.h); scratch
 * and result sized for that many. -1 for a width out of range. The two
 * above are this with V9X_R3D_SHADER_FLOATS. */
#define V9X_R3D_WIDE_MAX_FLOATS 48u

int v9x_r3d_clip_wide_floats(const float *triangle, v9x_u32 floats,
                             const V9X_R3D_RECT *rect, float *scratch,
                             float *result);

/*
 * Slice 5f6 of docs\plans\directx9c-shader-model-3.md: pre-transformed
 * vertices cut to Direct3D's depth range, 0 <= sz <= 1, for a device
 * that claims D3DPMISCCAPS_CLIPTLVERTS (the runtime then leaves the cut
 * to it; measured, docs\decisions\2026-12-07-ps30-caps-5f6-points.md).
 *
 * v9x_r3d_depth_inside: whether every sz of count vertices is in the
 * range, ends included, -0 too; decided from the bits, so a NaN is
 * outside (r3d_clip.c says why no float comparison can be trusted with
 * one). v9x_r3d_clip_depth: the triangle cut to the two planes, its
 * polygon into result (V9X_R3D_CLIP_MAX_VERTICES); the count, 0 when
 * nothing is left, -1 for a sz that is not finite. sz, rhw and the
 * position are linear in screen space, so the cut is where sz crosses
 * the plane along an edge; coordinates are perspective-correct there,
 * as at a screen edge (v9x_r3d_clip_triangle). A corner past a plane by no
 * more than rounding is put on it, not cut.
 */
int v9x_r3d_depth_inside(const V9X_R3D_VERTEX *vertices, v9x_u32 count);
int v9x_r3d_clip_depth(const V9X_R3D_VERTEX *triangle,
                       V9X_R3D_VERTEX *result);

/* The same for wide vertices of floats floats each (5 to
 * V9X_R3D_WIDE_MAX_FLOATS), every attribute after rhw perspective-
 * correct; scratch and result as for v9x_r3d_clip_wide_floats. -1 also
 * for a width out of range. */
int v9x_r3d_depth_inside_wide(const float *vertices, v9x_u32 count,
                              v9x_u32 floats);
int v9x_r3d_clip_depth_wide(const float *triangle, v9x_u32 floats,
                            float *scratch, float *result);

/*
 * D3DSHADE_FLAT for engines that interpolate: the first vertex's diffuse,
 * and its specular's red, green and blue, into the other two. The specular
 * alpha is the fog factor, which Direct3D interpolates under flat shading
 * too (the D3DSHADEMODE reference), so it stays each vertex's own. Before
 * any cut, so a cut triangle keeps its colour. The wide form is for
 * d3d_ps.h's and d3d_ps9.h's vertices, of floats floats: diffuse at 4,
 * specular at 8.
 */
void v9x_r3d_flat_triangle(V9X_R3D_VERTEX *triangle);
void v9x_r3d_flat_wide(float *triangle, v9x_u32 floats);

typedef struct v9x_r3d_shader {
    const V9X_PS11_PROGRAM *program;
    v9x_u32 serial;
    V9X_PS11_ENV env;
    V9X_R3D_TEXTURE texture[V9X_R3D_SHADER_STAGES];
} V9X_R3D_SHADER;

/*
 * What a draw under a DirectX 9 pixel shader 2.0 adds to V9X_R3D_DRAW
 * (step 4b of docs\plans\directx9c-shader-model-3.md); the draw's own
 * texture fields are unused, its target, depth, blend, alpha test, fog
 * and scissor state apply as to any draw.
 *
 * program: the parsed shader (velocity9x/shader9.h), its dcl naming each
 * sampler's type; serial names it while it lives, for an engine's kernel
 * cache. constants: c0-c223 as the application set them, before the
 * shader's def, which the engine applies. texture[N]: sampler N's texture
 * as `texture` is described, object null for none.
 *
 * The vertices are V9X_R3D_SHADER9_FLOATS floats each, three a triangle
 * in a list: sx sy sz rhw, v0 r g b a, v1 r g b a, t0-t7 x y z w, the
 * fog factor and three floats of padding (d3d_ps9.h's wide vertex);
 * v9x_r3d_clip_wide_floats clips them.
 */
#define V9X_R3D_SHADER9_SAMPLERS  16u
#define V9X_R3D_SHADER9_CONSTANTS 224u  /* ps_3_0's; 2.0 reads 32 */
#define V9X_R3D_SHADER9_FLOATS    48u
#define V9X_R3D_SHADER9_BUMP      8u

/* bump[N]: stage N's BUMPENVMAT00, 01, 10, 11, which a 1.x program's
 * bem or texbem reads (step 4e); luminance[N] its BUMPENVLSCALE and
 * LOFFSET (texbeml); projected bit N, D3DTTFF_PROJECTED on stage N (1.1-
 * 1.3's tex and texbem). A 1.x program samples stage N as sampler N and
 * declares nothing, so a stage is a cube when its texture is. */
typedef struct v9x_r3d_shader9 {
    const V9X_SM_PROGRAM *program;
    v9x_u32 serial;
    const float (*constants)[4];
    /* i0-i15 and b0-b15 as the application set them, before the
     * shader's defi and defb (pixel shader 3.0). */
    const v9x_s32 (*ints)[4];
    const v9x_u32 *bools;
    V9X_R3D_TEXTURE texture[V9X_R3D_SHADER9_SAMPLERS];
    float bump[V9X_R3D_SHADER9_BUMP][4];
    float luminance[V9X_R3D_SHADER9_BUMP][2];
    v9x_u32 projected;
    /* Changes whenever constants, ints or bools may have: the same
     * nonzero value means the same values, so an engine may keep what it
     * made of them. 0: unknown, made again each draw. */
    v9x_u32 constants_version;
} V9X_R3D_SHADER9;

/*
 * What a draw the engine transforms adds to V9X_R3D_DRAW (render interface
 * ABI 7, r3d_abi.h's V9X_R3D_ABI_TNL_DRAW, validated): the key and constant
 * block, the viewport in target pixels, the depth range, the cull as the
 * core numbers it (V9X_R3D_CULL_*, r3d_cull.h) and the provoking vertex.
 */
typedef struct v9x_r3d_tnl {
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
    /* Indexed (non-null): vertex_count vertices, index_count indices, a
     * list; the draw's triangle count means nothing then. */
    const v9x_u16 *indices;
    v9x_u32 index_count;
    v9x_u32 vertex_count;
    /* Segments (ABI 7, step 3b): each a described draw for its fragment
     * state, its constants and its index range, partitioning the indices
     * in order from 0. Null and 0 for one draw under `constants`. */
    const struct v9x_r3d_tnl_segment *segments;
    v9x_u32 segment_count;
    /* Step 4: the object-space normals, three floats a vertex in the
     * vertices' order, exactly when the key has V9X_R3D_TNL_IN_NORMAL. */
    const float *normals;
} V9X_R3D_TNL;

typedef struct v9x_r3d_tnl_segment {
    V9X_R3D_DRAW draw;
    const V9X_R3D_TNL_CONSTANTS *constants;
    v9x_u32 first_index;
    v9x_u32 index_count;
} V9X_R3D_TNL_SEGMENT;

/*
 * The batch sink and cull decision a list builder needs, supplied by the
 * front end. batch returns non-zero when every triangle was emitted; culled
 * returns non-zero for a triangle the application asked to remove.
 */
typedef int (*V9X_R3D_BATCH_FN)(void *user,
                                const V9X_R3D_VERTEX *vertices,
                                v9x_u32 triangle_count);
typedef int (*V9X_R3D_CULLED_FN)(void *user,
                                 const V9X_R3D_VERTEX *triangle);

typedef struct v9x_r3d_list_stats {
    v9x_u32 triangles_in;
    v9x_u32 triangles_culled;
    v9x_u32 triangles_clipped;
    v9x_u32 sink_batches;
    /* Triangles the clipper refused (a vertex not finite or past
     * V9X_R3D_CLIP_REACH), not drawn; the last of them as it arrived. refused is
     * written only when triangles_refused is non-zero. */
    v9x_u32 triangles_refused;
    V9X_R3D_VERTEX refused[3];
} V9X_R3D_LIST_STATS;

typedef struct v9x_r3d_list {
    float width;
    float height;
    /* Non-zero when a triangle off the target must be cut before the sink
     * sees it; zero for an engine with a measured hardware guard band. */
    v9x_u32 clip_in_core;
    V9X_R3D_BATCH_FN batch;
    V9X_R3D_CULLED_FN culled;
    void *user;
    /* Optional caller-owned storage. A zero capacity preserves the split-run
     * behaviour for callers that have not opted into in-call merging. */
    V9X_R3D_VERTEX *staging;
    v9x_u32 staging_triangles;
    /* Optional per-call accounting, overwritten by v9x_r3d_draw_list. */
    V9X_R3D_LIST_STATS *stats;
    /* Added to every vertex's sx and sy before the triangle is tested and
     * clipped, in a copy: Direct3D's pixel centres moved onto the core's
     * (d3d_core.c). Non-zero needs staging, which then carries every
     * triangle; the caller's array is never written. Culling sees the
     * caller's triangle, which a translation does not change. */
    float pixel_offset;
    /*
     * Non-null: every triangle is cut to this rectangle, whatever
     * clip_in_core says. A Direct3D viewport smaller than the target:
     * the runtime does not clip to it when the driver claims a guard band,
     * and no engine's guard band or target scissor honours it, so 3DMark
     * 2001 SE's refraction view, drawn beside its reflection in one
     * target, was drawn over it (docs\issues\2026-12-03-si-aps-water-red.md).
     * Null: the target, [0, width] x [0, height], as before.
     */
    const V9X_R3D_RECT *clip_rect;
    /* Nonzero: flat shading, each triangle under v9x_r3d_flat_triangle in
     * a copy before the clip. Needs staging, as pixel_offset does. */
    v9x_u32 flat;
} V9X_R3D_LIST;

/*
 * A triangle list, drawn through the sink in order. With caller-owned staging,
 * the first cull or clip moves the pending window into that storage and later
 * survivors and clipped fans share capacity-sized batches. An unbroken list
 * remains one window on the caller's array. With zero staging capacity, clips
 * and culls retain the historical split-run behaviour. Returns non-zero when
 * every triangle was drawn; a refused one (past the guard band, or declined
 * by the sink) makes it zero and the rest of the list is still drawn.
 */
int v9x_r3d_draw_list(const V9X_R3D_LIST *list,
                      const V9X_R3D_VERTEX *vertices,
                      v9x_u32 triangle_count);

/* Unit-width aliased point/line coverage. A line owns its first rasterized
 * pixel and excludes its final one, so consecutive strip segments neither
 * double-blend nor leave a gap. The sink receives the covered pixel centre
 * and attributes interpolated along the original segment. -1 is invalid or
 * declined; otherwise the return is the number of fragments delivered. */
typedef int (*V9X_R3D_FRAGMENT_FN)(void *user, v9x_s32 x, v9x_s32 y,
                                   const V9X_R3D_VERTEX *vertex);
int v9x_r3d_draw_point(const V9X_R3D_VERTEX *vertex,
                       v9x_u32 width, v9x_u32 height,
                       V9X_R3D_FRAGMENT_FN fragment, void *user);
int v9x_r3d_draw_line(const V9X_R3D_VERTEX *first,
                      const V9X_R3D_VERTEX *last,
                      v9x_u32 width, v9x_u32 height,
                      V9X_R3D_FRAGMENT_FN fragment, void *user);

typedef struct v9x_r3d_clear_rect {
    v9x_u32 left, top, right, bottom;
} V9X_R3D_CLEAR_RECT;

/* CPU clear description. Rectangles are the drawable/scissor intersection.
 * Everything is validated before the first write, preventing partial clears
 * from a malformed list. */
typedef struct v9x_r3d_clear {
    void *color;
    v9x_u32 color_pitch;
    void *depth;
    v9x_u32 depth_pitch;
    v9x_u32 width, height, format;
    v9x_u32 clear_color, clear_depth;
    v9x_u32 color_value; /* 0x00RRGGBB */
    v9x_u32 depth_value; /* low 16 bits; low 24 for a 32-bit cell */
    v9x_u32 write_red, write_green, write_blue, write_depth;
    const V9X_R3D_CLEAR_RECT *rects;
    v9x_u32 rect_count;
    /* 4 for a 32-bit depth cell, written whole; 0 or 2 for 16-bit. */
    v9x_u32 depth_bytes;
    /* Nonzero for an XRGB8888-layout target that keeps an alpha
     * (A8R8G8B8): color_value's top byte is written there, not zero. */
    v9x_u32 alpha;
    /* On such a target, whether that top byte is written at all: its own
     * channel, apart from red, green and blue, as GL's colour mask has it
     * (render ABI 10). Direct3D's clear writes all four, so sets it. Read
     * only with `alpha`. */
    v9x_u32 write_alpha;
} V9X_R3D_CLEAR;

int v9x_r3d_clear(const V9X_R3D_CLEAR *clear);

#endif
