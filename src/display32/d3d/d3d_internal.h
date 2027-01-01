/*
 * The Direct3D core/engine boundary.
 *
 * src\display32\d3d\d3d_core.c holds everything about this driver's Direct3D
 * that is not about a particular chip: the context pool, the texture handle
 * table, render-state bookkeeping, the software clipper, and the DDHAL entry
 * points DDRAW calls. src\display32\d3d\d3d_virge.c holds the ViRGE S3D
 * engine behind V9X_D3D_ENGINE_OPS below, and is the only file in the D3D
 * path that writes a hardware register.
 *
 * This split mirrors what src\display32\engines already does for 2D:
 * ddhal_core.c's v9x_engine32() picks a V9X_ENGINE32_OPS on
 * engine.engine_type, and v9x_d3d_engine() picks a V9X_D3D_ENGINE_OPS the
 * same way. One HAL binary carries every engine and every family links it, so
 * the selector is what keeps a non-D3D chip out of code written for a chip it
 * is not.
 *
 * docs\decisions\2026-08-29-d3d-core-engine-split.md records why the seam is
 * where it is, the two rules a second engine has to hold to, and the evidence
 * that the split changed no behaviour.
 */
#ifndef VELOCITY9X_D3D_INTERNAL_H
#define VELOCITY9X_D3D_INTERNAL_H

#include "ddhal_internal.h"
/* The neutral render core's vertex and draw description, which the ops
 * table's `draw` entry takes. */
#include "r3d/r3d.h"
#include "d3d_fog.h"
#include "d3d_ps.h"
#include "d3d_vp.h"

/* d3d_internal.h's draw_shader9_fetch takes one; defined after the ops. */
struct v9x_d3d_fetch9;
struct v9x_d3d_vs9;
#include "velocity9x/r3d_vs11.h"

#define V9X_D3D_CONTEXT_COUNT 16u
/* Live texture handles across every context. 256 was too few: 3DMark 99's
 * Game 2 holds more, TextureCreate then failed, the runtime bound handle 0,
 * and each lightmap pass multiplied the frame by black (Rage XL PCI,
 * 2026-10-04). 4096 was too few as well: from DDI 7 up a CreateSurfaceEx
 * handle keeps its record after its texture is released, until the handle
 * is used again or the context goes, so a game that streams textures
 * comes to hold one for every handle it ever drew from. GTA San Andreas
 * numbers past 5,449, and each texture after the 4,096th record was drawn
 * black (V9XD9 /textures:4 on the t630, 2026-12-28). As many as the
 * handles, then, which d3d_core.c checks: 16384 entries are 256 KiB. */
#define V9X_D3D_TEXTURE_COUNT 16384u

/*
 * The largest triangle count the core will accept in one RenderPrimitive
 * instruction. A core limit, not an engine one: it bounds what an execute
 * buffer can ask for before any engine is consulted.
 */
/*
 * The most triangles one RenderPrimitive instruction can carry: wCount is a
 * WORD, so this is the runtime's own ceiling and the core no longer tests it
 * - an empty instruction is the only count it refuses. The previous value,
 * 256, bounded nothing - the loop indexes the triangle records by bSize and
 * clips each on its own - and quietly dropped every instruction above it.
 * Final Reality's 3D scene on the emulated ViRGE lost its larger meshes whole
 * to that on 2026-09-03, drawn as the clear colour, with no reject in the
 * trace because none was pushed. Kept as documentation of the bound.
 */
#define V9X_D3D_MAX_BATCH_TRIANGLES 65535u

/*
 * The most triangles one clipped input triangle can fan into. The clipper
 * emits at most eight vertices against four edges, and a fan of n vertices is
 * n - 2 triangles, so six is the bound and the core's batch buffer is sized
 * to it.
 */
#define V9X_D3D_MAX_FAN_TRIANGLES 6u

/*
 * The most triangles the core hands an engine in one call.
 *
 * Every path that converts a primitive into a triangle list chunks at this:
 * the indexed path, DrawOnePrimitive's long lists, and the fan gather in
 * DrawPrimitives. A record-shaped list is bounded separately by
 * DrawPrimitives' own 192-vertex cap, which is the same 64 triangles.
 *
 * IT IS NOT A FREE PARAMETER. The Gen3 engine refuses a batch past
 * V9X_I9XX_RUNTIME_MAX_TRIANGLES, which is also 64, and its vertex arrays
 * hold 192. Raising this without raising those makes every Intel batch
 * refuse - and since 2026-09-20 a refused batch reports DD_OK, so it would
 * show up as geometry quietly missing from the picture rather than as an
 * error. d3d_i9xx.c asserts the relationship at compile time so that cannot
 * happen silently; this comment is here so the next person knows why the
 * assertion exists before they trip it.
 */
#define V9X_D3D_INDEXED_BATCH 64u

/*
 * The most triangles any engine may be handed at once: an engine whose
 * limits name batch_triangles (up to this) gets DrawPrimitives2 runs, list
 * staging and table-fog copies that long; every other engine keeps
 * V9X_D3D_INDEXED_BATCH. The GCN CP takes 512 (d3d_vi.c's chunk), and at 64
 * the Oland's 3DMark 2000 run went out in 2.65 M batches of about 50
 * triangles, each with its own state, cache syncs and fence (docs\
 * decisions\2026-11-18-gcn-batch-cost.md).
 */
#define V9X_D3D_BATCH_MAX 512u

/* Vertex declarations a DDI 9 context keeps: the runtime makes one per
 * FVF in use, so a handful; a full table refuses the next. */
#define V9X_D3D_DDI9_DECLS 16u

typedef struct v9x_d3d_context {
    DWORD active;
    DWORD pid;
    V9X_DD_SURFACE_LCL *target;
    V9X_DD_SURFACE_LCL *zbuffer;
    DWORD target_offset;
    DWORD pitch;
    DWORD width;
    DWORD height;
    /*
     * The last VIEWPORTINFO since the target was set (x, y, width, height
     * in pixels), or viewport_set zero for the whole target. Every draw the
     * core clips is cut to it: with a guard band claimed the runtime does
     * not, and 3DMark 2001 SE drew one view over another sharing a target
     * (docs\issues\2026-12-03-si-aps-water-red.md).
     */
    DWORD viewport_set;
    DWORD viewport_x;
    DWORD viewport_y;
    DWORD viewport_width;
    DWORD viewport_height;
    /* The last ZRANGE (MinZ, MaxZ float bits), or zrange_set zero for 0 to
     * 1: what a vertex shader draw's depth is mapped to (step 4's
     * wiring). Recorded for every context, as the viewport is. */
    DWORD zrange_set;
    DWORD zrange_min;
    DWORD zrange_max;
    /*
     * The render target's channel layout, as one of the two values below.
     *
     * Recorded rather than assumed because a 16 bpp desktop can be 5:6:5 or
     * 5:5:5, and on S3D silicon the difference decides whether hardware
     * Direct3D puts its colours in the right channels at all - the triangle
     * engine has no RGB565 destination format
     * (docs\decisions\2026-09-02-s3d-writes-1555-because-it-can-only-write-1555.md).
     * The software engine reads it; the ViRGE engine cannot act on it and does
     * not look.
     */
    DWORD target_format;
    /*
     * The depth surface, once validated. depth_offset and depth_pitch were
     * computed and thrown away before the Z path existed; the engine needs
     * both, and neither is recoverable from the surface pointer without
     * repeating the validation.
     *
     * z_enable and z_write start life from whether a Z surface was attached
     * at all, matching the DDK's SetRenderTarget32 (D3DCB2.C:57-66), and are
     * then owned by the render states.
     */
    DWORD depth_offset;
    DWORD depth_pitch;
    /* Bytes a depth cell occupies: 2, or 4 for a 32-bit depth buffer on an
     * engine with depth32_bits; 0 with none bound. */
    DWORD depth_bytes;
    /* Bits of stencil in the bound depth surface: the engine's
     * stencil_bits for a Z surface made with DDPF_STENCILBUFFER, 0 for any
     * other or none. Stencil render states draw only where this is set. */
    DWORD stencil_bits;
    DWORD z_enable;
    DWORD z_write;
    DWORD z_func;
    DWORD specular_enable;
    DWORD fog_enable;
    DWORD fog_color;
    /* FOGTABLEMODE, START, END and DENSITY; drawn per vertex (d3d_fog.h). */
    V9X_D3D_FOG_TABLE fog_table;
    DWORD alpha_blend_enable;
    DWORD src_blend;
    DWORD dest_blend;
    DWORD texture_handle;
    DWORD texture_min;
    DWORD texture_mag;
    DWORD texture_blend;
    /* Whether texture_blend, made from stage 0's states, wants the
     * vertex's alpha (v9x_d3d_state_stage0_alpha_diffuse); 0 once the
     * application sets TEXTUREMAPBLEND itself. */
    DWORD texture_alpha_diffuse;
    DWORD texture_wrap;
    /*
     * D3DTADDRESS_*, from D3DRENDERSTATE_TEXTUREADDRESS and its two per-axis
     * forms, and distinct from texture_wrap above - which carries
     * D3DRENDERSTATE_WRAPU/WRAPV, a different render state about how a
     * coordinate is interpolated rather than about what happens past its end.
     * One field for both axes: D3DPTADDRESSCAPS_INDEPENDENTUV is claimed by
     * neither engine, so the last of the two to be set wins, which is what a
     * driver without independent axes must do.
     */
    DWORD texture_address;
    DWORD texture_border;
    /*
     * D3DRENDERSTATE_WRAPU and WRAPV, one field each. texture_wrap above is
     * the ViRGE's "either is set" and stays as it was; an engine that can wrap
     * each axis on its own - the Intel S3 wrap-shortest bits - needs to know
     * which. Direct3D's default for both is FALSE.
     */
    DWORD wrap_u;
    DWORD wrap_v;
    /*
     * D3DRENDERSTATE_SHADEMODE. FLAT is honoured in the core, before any
     * engine sees the triangle, by copying the first vertex's colour and
     * specular to the other two - which is Direct3D's definition (the first
     * vertex provokes) and needs no engine to know a provoking-vertex
     * register. PHONG is drawn as GOURAUD, which is what every Direct3D
     * runtime did too.
     */
    DWORD shade_mode;
    /*
     * D3DRENDERSTATE_CULLMODE, one of the V9X_R3D_CULL values in r3d3d_cull.h.
     * Like FLAT it is honoured in the core, before any engine sees the
     * triangle - but only for an engine that advertises the matching
     * D3DPMISCCAPS bit (v9x_r3d_cull_honoured). Direct3D's default is CCW.
     */
    DWORD cull_mode;
    /*
     * D3DRENDERSTATE_COLORKEYENABLE. The key itself lives in the HAL's
     * per-surface table (v9x_d3d_color_key_find); this only says whether the
     * application wants it applied.
     */
    DWORD color_key_enable;
    /*
     * V9X_D3DRENDERSTATE_V9X_ALPHAFORCE: the instrument that puts all four
     * encodings of the command word's alpha field through one draw. Zero -
     * what every application leaves it at - means the engine chooses, which
     * is the shipping behaviour.
     */
    DWORD alpha_force;
    /*
     * D3DRENDERSTATE_ALPHATESTENABLE, ALPHAFUNC and ALPHAREF, recorded so
     * an engine can see them. The S3D unit has no alpha test and does not
     * draw one; it counts the triangles that asked. Direct3D's defaults:
     * off, ALWAYS, 0.
     */
    DWORD alpha_test_enable;
    DWORD alpha_func;
    DWORD alpha_ref;
    /*
     * Render states 52-59, raw (docs\plans\stencil-buffers.md, step 5).
     * Direct3D's defaults: off, ALWAYS, reference 0, every op KEEP, both
     * masks FFFFFFFFh. Drawn only where stencil_bits says the depth
     * surface has a stencil (v9x_d3d_state_fill).
     */
    DWORD stencil_enable;
    DWORD stencil_func;
    DWORD stencil_ref;
    DWORD stencil_fail;
    DWORD stencil_zfail;
    DWORD stencil_pass;
    DWORD stencil_mask;
    DWORD stencil_write_mask;
    /* Slice 5f4: D3DRS_TWOSIDEDSTENCILMODE and the CCW_STENCIL states
     * (185-189); defaults off, KEEP, ALWAYS. */
    DWORD stencil_two_sided;
    DWORD stencil_ccw_func;
    DWORD stencil_ccw_fail;
    DWORD stencil_ccw_zfail;
    DWORD stencil_ccw_pass;
    /* DirectX 9's blending, slice 5f1 (D3DRS_BLENDOP, BLENDFACTOR,
     * COLORWRITEENABLE as stated; defaults ADD, FFFFFFFFh, Fh). */
    DWORD blend_op;
    DWORD blend_factor;
    DWORD color_write;
    /* D3DRS_SRGBWRITEENABLE, 0 or 1; default 0. */
    DWORD srgb_write;
    /* Slice 5f2: D3DRS_DEPTHBIAS and SLOPESCALEDEPTHBIAS, and stages 0
     * and 1's D3DTSS_MIPMAPLODBIAS, floats as their bits; defaults 0. */
    DWORD depth_bias;
    DWORD slope_bias;
    /* DirectX 7's and 8's D3DRENDERSTATE_ZBIAS, 0-16 (2026-12-19): drawn
     * as a DEPTHBIAS of -zbias / 65536 when DEPTHBIAS is 0. */
    DWORD zbias;
    /* ZENABLE's D3DZB_USEW (2026-12-20): a pre-transformed vertex's depth
     * made from its rhw, 1 - rhw * w_near, where w_near is WINFO's
     * dvWNear (float bits; 1.0 until one comes). The ordering by w, and
     * planar in screen space, so the engine's interpolation is exact; sz
     * is not read, which a W-buffered program need not fill. */
    DWORD w_buffer;
    DWORD w_near;
    DWORD stage_lod_bias;
    DWORD stage1_lod_bias;
    /* Slice 5f3: stage 0's ADDRESSU and ADDRESSV apart (0 until stated:
     * the combined texture_address), stages 0 and 1's MAXANISOTROPY
     * (default 1), and stage 1's own BORDERCOLOR (stage 0's is
     * texture_border). */
    DWORD texture_address_u;
    DWORD texture_address_v;
    DWORD stage_max_aniso;
    DWORD stage1_max_aniso;
    DWORD stage1_border;
    /* Slice 5f6: D3DRS_CLIPPING (136; default on), POINTSIZE (154),
     * POINTSIZE_MIN (155) and POINTSIZE_MAX (166), floats as their bits
     * (defaults 1, 1 and V9X_D3D_CAPS9_MAX_POINT_SIZE), and
     * POINTSPRITEENABLE (156; default off). POINTSCALEENABLE (157;
     * default off): fixed function's distance scaling, which the GPU
     * fixed-function programs do not compute, so their points are not
     * drawn with it on. */
    DWORD clipping;
    DWORD point_size;
    DWORD point_size_min;
    DWORD point_size_max;
    DWORD point_sprite;
    DWORD point_scale;
    /*
     * Texture stage 0 as DrawPrimitives2 states it (D3DTSS_*), kept so the
     * stage can be re-expressed as the DX5 fields above whenever one of its
     * states changes: the texture handle, the colour and alpha combines and
     * their arguments, and the minification and mip filters, which DX5
     * folds into the one texture_min value. Only the DDI 6 path writes
     * these; ContextCreate sets Direct3D's stage-0 defaults.
     */
    DWORD stage_texture;
    DWORD stage_color_op;
    DWORD stage_color_arg1;
    DWORD stage_color_arg2;
    DWORD stage_alpha_op;
    DWORD stage_min;
    DWORD stage_mip;
    /* D3DTSS_TEXCOORDINDEX's low word: which of a flexible vertex's
     * coordinate sets stage 0 samples with (v9x_dp2_fvf_convert_set). */
    DWORD stage_texcoord;
    /*
     * Stage 0's alpha arguments, and stage 1 whole, for an engine that
     * draws two stages in one pass (limits->texture_stages): kept raw as
     * the runtime sends them, so v9x_d3d_state_stages can read the pair.
     * stage1_min and stage1_mip are folded as stage 0's are; stage1_mag is
     * already a DX5 filter. stage_two is that function's last answer for
     * the pair (V9X_D3D_STAGES_*). ContextCreate sets Direct3D's defaults:
     * stage 1 disabled, sampling coordinate set 1.
     */
    DWORD stage_alpha_arg1;
    DWORD stage_alpha_arg2;
    DWORD stage1_texture;
    DWORD stage1_color_op;
    DWORD stage1_color_arg1;
    DWORD stage1_color_arg2;
    DWORD stage1_alpha_op;
    DWORD stage1_alpha_arg1;
    DWORD stage1_alpha_arg2;
    DWORD stage1_min;
    DWORD stage1_mip;
    DWORD stage1_mag;
    DWORD stage1_address_u;
    DWORD stage1_address_v;
    DWORD stage1_texcoord;
    DWORD stage_two;
    /* D3DTSS_TEXTURETRANSFORMFLAGS of stages 0 and 1: a PROJECTED stage's
     * pair is divided by its last coordinate as each vertex is converted
     * (v9x_dp2_fvf_project). ContextCreate sets DISABLE, Direct3D's
     * default. */
    DWORD stage_ttff;
    DWORD stage1_ttff;
    /* Stage 2's combine, raw, on a two-stage engine: no unit draws it, but
     * v9x_d3d_state_stage2_fold moves a final multiply by the vertex colour
     * into stage 0 (v9x_d3d_stage_pair). ContextCreate sets DISABLE. */
    DWORD stage2_color_op;
    DWORD stage2_color_arg1;
    DWORD stage2_color_arg2;
    DWORD stage2_alpha_op;
    DWORD stage2_alpha_arg1;
    DWORD stage2_alpha_arg2;
    /* D3DTSS_COLORARG0 and ALPHAARG0 of the four stages, raw: read only by
     * the stages' pixel program, for MULTIPLYADD (v9x_d3d_ps_fixed).
     * ContextCreate sets CURRENT, Direct3D's default. */
    DWORD stage_arg0[4][2];
    /* Stage 3's, for the stages' own program only (DDI 8's fourth blend
     * stage, 2026-12-19); the units never draw it. ContextCreate sets
     * DISABLE. */
    DWORD stage3_color_op;
    DWORD stage3_color_arg1;
    DWORD stage3_color_arg2;
    DWORD stage3_alpha_op;
    DWORD stage3_alpha_arg1;
    DWORD stage3_alpha_arg2;
    /* DDI 7 (docs\plans\hardware-tnl.md step 5): set when the context was
     * made for a DDI 7 driver object, which names its surfaces by
     * CreateSurfaceEx handle within dd_local, the DirectDraw local object
     * ContextCreate named (d3d_handles.h). */
    DWORD ddi7;
    void *dd_local;
    /* Hardware T&L step 6: the T&L device's state and batch
     * (d3d_core.c's V9X_D3D_TNL_BLOCK), in the creating process's memory,
     * for a DDI 7 context on an engine that runs T&L; null otherwise. */
    void *tnl;
    /* DDI 7's state blocks (d3d_sblock.h's V9X_D3D_SB_STORE), in the
     * creating process's memory, for every DDI 7 context; null when the
     * allocation failed, and then STATESET goes back to the runtime as
     * before. */
    void *sblock;
    /* Hardware vertex processing step 2 (docs\plans\ati-gcn-hardware-
     * vertex-processing.md): the streams and declarations as the records
     * set them (d3d_vp.h's V9X_VP_STATE), in the creating process's
     * memory, for every DDI 8 and 9 context; null when the allocation
     * failed.
     * Kept beside the software path's own state, which it does not
     * replace; nothing draws from it yet. */
    void *vp;
    /* The process had loaded the Direct3D 8 or 9 runtime when it made the
     * context, at whatever DDI. That runtime owns ZENABLE and ZWRITEENABLE
     * across a target switch (v9x_d3d_ddi7_set_target). */
    DWORD runtime8;
    /* DDI 8 (docs\plans\haswell-ddi8-pixel-shaders.md): set, beside ddi7,
     * when the context was made for a DDI 8 driver object. Then the
     * vertex format is SETVERTEXSHADER's FVF code (0 before one), stream
     * 0 is a CreateSurfaceEx handle and stride, or the call's own
     * vertices when stream_user is set (SETSTREAMSOURCEUM), and the
     * indices are SETINDICES's handle and stride. Software vertex
     * processing only: one stream. */
    DWORD ddi8;
    DWORD ddi8_fvf;
    DWORD ddi8_stream;
    DWORD ddi8_stream_stride;
    DWORD ddi8_stream_user;
    DWORD ddi8_indices;
    DWORD ddi8_index_stride;
    /* DDI 8's pixel shader (SETPIXELSHADER; 0 for none), the texture
     * handles of stages 0 to 3 (D3DTSS_TEXTUREMAP), and the draws made
     * under a shader that were not drawn: on an engine without
     * draw_shader, a shader the table does not hold, or a draw the engine
     * refused (docs\plans\haswell-ddi8-pixel-shaders.md). */
    DWORD ddi8_ps;
    DWORD ddi8_stage_texture[4];
    DWORD ddi8_ps_dropped;
    /* Step 5b: SETPIXELSHADERCONST's c0-c7 and what each of stages 0-3
     * holds for a shader (d3d_ps.h), and the triangles drawn under one. */
    float ddi8_ps_const[8][4];
    V9X_D3D_PS_STAGE ddi8_ps_stage[4];
    DWORD ddi8_ps_triangles;
    /* DDI 7's stages drawn through their own ps.1.1 program (2026-12-19,
     * v9x_d3d_ddi7_fixed): a count of state changes, and the program as
     * last decided at count fixed_seen (null: the stages draw as they
     * are). */
    DWORD fixed_serial;
    DWORD fixed_seen;
    DWORD fixed_generation;
    const void *fixed_shader;
    /* DDI 9 (step 1 of docs\plans\directx9c-shader-model-3.md): set, beside
     * ddi8, when the context was made for an object whose runtime is
     * DirectX 9. Then SETSTREAMSOURCE2's byte offset into stream 0 (0 after
     * SETSTREAMSOURCE), and the CreateSurfaceEx handles of the target and
     * depth surface, which SETRENDERTARGET2 and SETDEPTHSTENCIL each
     * replace one of (0 when unknown, and for no depth). */
    DWORD ddi9;
    DWORD ddi9_stream_offset;
    DWORD ddi9_target;
    DWORD ddi9_depth;
    /* DDI 9's scissor test: D3DRS_SCISSORTESTENABLE, and SETSCISSORRECT's
     * rectangle (left, top, right, bottom in pixels, right and bottom
     * exclusive), which v9x_d3d_viewport_rect intersects with the
     * viewport while it is on. */
    DWORD ddi9_scissor_enable;
    DWORD ddi9_scissor[4];
    /* DDI 9's vertex declarations: each CREATEVERTEXSHADERDECL handle
     * and the FVF it describes (v9x_dp2_decl_fvf; 0 for one that
     * describes none), for SETVERTEXSHADERDECL. 0 handle: a free slot. */
    DWORD ddi9_decl_handle[V9X_D3D_DDI9_DECLS];
    DWORD ddi9_decl_fvf[V9X_D3D_DDI9_DECLS];
    /* D3DRENDERSTATE_TEXTUREFACTOR as set (D3DCOLOR; ContextCreate sets
     * Direct3D's opaque white): D3DTA_TFACTOR in a stage drawn through
     * v9x_d3d_ps_fixed. No fixed-function kernel reads it. */
    DWORD texture_factor;
} V9X_D3D_CONTEXT;

/*
 * The render-target layouts the core recognises.
 *
 * The core's vocabulary and not the software rasterizer's, because
 * d3d_raster.h is that engine's private leaf header and this file is shared
 * with an engine that has no rasterizer at all. The values are chosen equal to
 * V9X_D3D_RASTER_PIXFMT_*, so d3d_soft.c passes the field through untranslated
 * and asserts the equality at compile time - the same arrangement the filter,
 * blend and comparison constants already use.
 */
#define V9X_D3D_TARGET_FORMAT_RGB565   1ul
#define V9X_D3D_TARGET_FORMAT_XRGB1555 2ul
#define V9X_D3D_TARGET_FORMAT_XRGB8888 5ul
/* The float targets, V9X_R3D_FORMAT_R16F to _A32B32G32R32F (16-21), in
 * D3DFORMAT order (111-116). */
#define V9X_D3D_TARGET_FORMAT_R16F          16ul
#define V9X_D3D_TARGET_FORMAT_A32B32G32R32F 21ul
#define V9X_D3D_TARGET_IS_FLOAT(f) \
    ((f) >= V9X_D3D_TARGET_FORMAT_R16F && \
     (f) <= V9X_D3D_TARGET_FORMAT_A32B32G32R32F)

/*
 * A texture handle is the address of one of these, and it is valid for the
 * context that created it and no other.
 *
 * That pairing was suspected of losing every texture at a render-target
 * switch, because this runtime performs the switch by destroying the context.
 * It does not: the runtime destroys its texture handles along with the
 * context and re-creates them on the next GetHandle, so the pairing is
 * exactly right and an application that caches handle values across a switch
 * is holding values the runtime has retired
 * (docs\issues\2026-09-10-a-target-switch-loses-every-texture.md).
 */
typedef struct v9x_d3d_texture {
    DWORD active;
    DWORD context;
    void *surface;
    /*
     * The surface's LOCAL half, resolved ONCE when the texture is created.
     *
     * `surface` is the interface wrapper the runtime handed over, and until
     * 2026-09-17 the only way to get from it to the local object was to
     * dereference it - which every scan over this table did, long after the
     * surface it names may have been destroyed. intel55 measured that: two
     * pointer refusals, both from the teardown scan and from nowhere else,
     * on a machine where the guard had just been added to stop the HAL dying
     * on them.
     *
     * The consequence was worse than the fault. The comparison in
     * v9x_d3d_textures_forget_surface reads the wrapper to decide whether
     * this entry names the surface being destroyed; a wrapper that is gone
     * answers "no", so the entry is NEVER cleared and the stale pointer
     * stays in the table for the next scan to read again.
     *
     * Resolved at creation and compared as a value afterwards, so a scan
     * dereferences nothing. A stale value compares unequal, which is
     * harmless; a stale pointer dereferenced is not.
     */
    V9X_DD_SURFACE_LCL *lcl;
} V9X_D3D_TEXTURE;

/*
 * The engine's constraints, as data.
 *
 * Every one of these was a literal inside a core routine before the split,
 * and every one of them is a property of the S3D unit rather than of Direct3D
 * - the render target must be 16 bpp, its pitch is an 8-byte-aligned field
 * with a 0FF8h ceiling, coordinates go through a 12.20 fixed-point converter
 * that overflows outside the guard band, and the sampler takes only square
 * power-of-two textures in a bounded size range. A second engine changes
 * these numbers and nothing else, which is why they are a struct and not four
 * more function pointers.
 */
/* V9X_D3D_ENGINE_LIMITS modulate2x bits. */
/* limits->bump_luminance. */
#define V9X_D3D_BUMP_LUM_X8L8V8U8 1ul
#define V9X_D3D_BUMP_LUM_L6V5U5   2ul
#define V9X_D3D_MODULATE2X_ONE 1ul
#define V9X_D3D_MODULATE2X_TWO 2ul

typedef struct v9x_d3d_engine_limits {
    /* The 16 bpp framebuffer depth every engine renders to; a 32 bpp one
     * as well when target_pitch_max_xrgb8888 below is nonzero. */
    DWORD target_bits_per_pixel;
    /* Inclusive maximum render-target pitch in bytes, and its alignment. */
    DWORD target_pitch_max;
    DWORD target_pitch_align;
    /* Inclusive maximum render-target width and height in pixels. */
    DWORD target_dimension_max;
    /* Inclusive square-texture edge bounds in texels. */
    DWORD texture_size_min;
    DWORD texture_size_max;
    /*
     * The range of the engine's own fixed-point conversion, +/- this many
     * pixels: a vertex beyond it wraps. The clipper's output is always
     * inside it, so the clipper does not ask; an engine sent triangles
     * whole (clip_in_core zero) keeps to it itself, and the runtime is told
     * it as the guard band.
     */
    float coordinate_limit;
    /*
     * Bits per pixel in the depth buffer. The core sizes and bounds-checks
     * the Z surface, so it needs the number - and the number is the engine's.
     * It was a literal 2 in the core's footprint arithmetic, which is a ViRGE
     * fact in the chip-neutral file that check-tree cannot catch, because that
     * rule forbids chip *names* and this was a bare constant.
     */
    DWORD depth_bits_per_pixel;
    /*
     * What a texture surface's offset must be a multiple of, which the HAL
     * publishes to DirectDraw as vmiData.dwTextureAlign so that the surfaces
     * it hands back are ones this engine can bind.
     *
     * It was a flat 8 in ddhal_core.c - the ViRGE's requirement, stated once
     * for every chip because there was one chip that sampled. Gen3's
     * MAP_STATE address is page aligned, so an 8-aligned texture was refused
     * at bind time and its triangles drew untextured: a promise DirectDraw
     * had been told it could keep, and could not.
     *
     * Zero means the engine has no requirement of its own and the core's
     * default stands, which is what an engine that samples nothing wants.
     */
    DWORD texture_align;
    /*
     * Whether the core must clip a triangle to the render target before this
     * engine sees it, on every draw path and not only the execute-buffer one.
     *
     * Non-zero for an engine that cannot draw a vertex off the target: the
     * S3D unit's emitter declines the whole triangle, and the CPU rasterizer
     * clamps the vertex, which moves the edge. Zero for an engine with
     * a hardware guard band that has been measured drawing unclipped
     * geometry correctly, where clipping in the core would only cost time.
     */
    DWORD clip_in_core;
    /*
     * Non-zero for an engine that programs the depth surface's own lPitch
     * into the hardware, so the core may accept a pitch wider than the
     * packed row. Zero keeps the DDK's rule - the ViRGE programs its own
     * stride, (width * bytes + 7) & ~7, and a surface pitch that disagrees
     * would put the two sides' rows in different places. Appended
     * 2026-09-25 for Gen3, whose BUF_INFO carries the pitch and whose
     * CreateSurface pads a power-of-two Z pitch.
     */
    DWORD depth_pitch_own;
    /*
     * Bits the depth buffer drops from a DDBLT_DEPTHFILL value, whose scale
     * is the full format (FFFFh the far plane in 16 bits). Zero for every
     * engine but the SiS 6326, whose Z16 holds z x 2^15 and compares 15 bits
     * (A8U4I5, 2026-10-05). Appended 2026-10-05; an initialiser that stops
     * short leaves it zero.
     */
    DWORD depth_fill_shift;
    /*
     * Textures one render-interface draw may combine: 2 for an engine that
     * draws V9X_R3D_DRAW.texture1, and zero or 1 for one unit. Appended
     * 2026-10-05 (docs\plans\gen3-sgis-multitexture.md); an initialiser
     * that stops short leaves it zero.
     */
    DWORD texture_units;
    /*
     * 1 when the engine samples a pixel at x + 0.5, the render core's
     * contract (cpu-rasterizer-contract.md), so the core moves Direct3D's
     * vertices half a pixel onto it (d3d_core.c, v9x_d3d_centre); zero when
     * it samples at Direct3D's whole-coordinate centres, or is not
     * measured, and Direct3D's vertices pass unmoved as they always have.
     * Measured with V9XDDP's TexPhase, a 16x16 texture drawn 1:1:
     *  - 1: the GMA 950 (netbook boot 177) and the Voodoo4 (A8U4I5
     *    boots 438-445), whose OpenGL read exactly and Direct3D half a
     *    pixel off; and the software engine, which is the contract.
     *  - 0: the ViRGE, whose Direct3D coverage was Direct3D's (Hellbender
     *    86Box guest, 2026-10-13); the Millennium II, SiS 6326, Mach64 and
     *    Rage IIC, not measured.
     * Appended 2026-10-13; an initialiser that stops short leaves it zero.
     */
    DWORD pixel_centre_half;
    /*
     * Non-zero when the engine's depth buffers are tiled, so a linear fill
     * - the blitter's or the CPU's - writes the wrong bytes: the engine's
     * own fill is then the only one, and a depth fill it declines fails
     * rather than falling back (v9x_depthfill_body). Haswell's, whose depth
     * is always Y-tiled (Vol 2b 3DSTATE_DEPTH_BUFFER). Appended 2026-10-17;
     * an initialiser that stops short leaves it zero.
     */
    DWORD depth_tiled;
    /*
     * Nonzero when the engine also renders into an XRGB8888 target on a
     * 32 bpp desktop: the inclusive maximum pitch in bytes for one, which
     * target_pitch_max states for the 16 bpp layouts. Zero means 16 bpp
     * only, as every engine was. Alignment is target_pitch_align for both.
     * Appended 2026-10-18 (docs\plans\32bpp-acceleration-and-3d.md, Phase
     * 2); an initialiser that stops short leaves it zero.
     */
    DWORD target_pitch_max_xrgb8888;
    /*
     * Nonzero when the engine also takes a 32-bit depth buffer beside the
     * 16-bit one: how many of its bits hold depth (24 for Gen3's
     * D24X8), which is the scale a depth fill is masked to. Zero means
     * depth_bits_per_pixel only, as every engine was. Appended 2026-10-18
     * (docs\plans\32bpp-acceleration-and-3d.md, decision 1); an initialiser
     * that stops short leaves it zero.
     */
    DWORD depth32_bits;
    /*
     * Nonzero when the engine applies pixel_centre_half's move itself, to
     * each vertex as it copies it (V9X_R3D_DRAW.centre_offset), so the
     * Direct3D core hands over the application's vertices unmoved and
     * unstaged: the move cost a copy of every triangle into the list
     * staging, with the Rage 128 already copying each into its stream and
     * again into its ring (3DMark 2000 on A8U4I5, 2026-10-24,
     * docs\plans\d3d-core-throughput.md). Honoured only with clip_in_core
     * zero, since the move must come before a clip. Appended 2026-10-24;
     * an initialiser that stops short leaves it zero.
     */
    DWORD centre_in_engine;
    /*
     * Direct3D texture blend stages the engine draws in one pass: 2 for an
     * engine whose draw takes texture1 and texcoords1 from a Direct3D draw,
     * zero or 1 for one stage, which every engine reported until
     * 2026-10-24. A two-unit Direct3D run goes through
     * v9x_d3d_draw_two_units, not the list builder: it moves pixel centres,
     * cuts to the viewport, and since 2026-12-07 cuts to the target for an
     * engine with clip_in_core, both units' pairs with each vertex
     * (v9x_r3d_clip_triangle_rect run twice, as v9x_r3d_clip_triangle_uv1
     * does). So 2 is for any engine whose draw takes texture1 and
     * texcoords1: the Rage 128 first
     * (docs\plans\d3d-two-stage-multitexture.md), the FX 5200 the first
     * clipped by the core. Appended 2026-10-24; an initialiser that stops
     * short leaves it zero.
     */
    DWORD texture_stages;
    /*
     * Nonzero when an engine with clip_in_core zero has been measured
     * drawing a DrawPrimitives2 program's off-target vertices inside its
     * guard band, so DDI 6 programs are told of it (v9x_d3d_extended_caps7)
     * and the runtime stops clipping their triangles on the CPU. An engine
     * the core clips for is told of the band regardless. The Rage 128 is
     * not: told of it, 3DMark 2001 SE corrupted its data files or hung
     * A8U4I5 in four runs of four (2026-10-25,
     * docs\decisions\2026-10-25-haswell-guard-band.md and its successor).
     * Appended 2026-10-25; an initialiser that stops short leaves it zero.
     */
    DWORD guard_band_ddi6;
    /*
     * Nonzero when the engine places and samples DXT1, DXT3 and DXT5
     * textures, so DDI 8 publishes them (v9x_d3d_formats8). 3DMark 2001
     * SE's Nature draws its distant terrain and mountains with DXT and binds
     * nothing for them without it (the 4570, boot 154). Appended
     * 2026-10-30; an initialiser that stops short leaves it zero.
     */
    DWORD dxt_textures;
    /*
     * Where the engine draws D3DTOP_MODULATE2X of the texel and the input
     * exactly (V9X_R3D_COLOROP_MODULATE2X): V9X_D3D_MODULATE2X_ONE on a
     * one-stage draw, V9X_D3D_MODULATE2X_TWO on either unit of a two-unit
     * draw. Without TWO a doubled stage 1 is refused and stage 0 drawn
     * alone; without ONE a doubled stage 0 is drawn as MODULATE. Sending
     * that stage to the shader path instead cost UT2004 37 % of its frame
     * rate on the GMA 950 (the netbook, boots 329-330) and was removed.
     * UT2004 lights most of its world so (the 4570, boot 236). Appended
     * 2026-11-13; an initialiser that stops short leaves it zero.
     */
    DWORD modulate2x;
    /*
     * The bump formats with a luminance the engine's sampler has been
     * measured reading as du, dv, luminance (V9XD32 T19's FfBemL rows):
     * V9X_D3D_BUMP_LUM_X8L8V8U8, V9X_D3D_BUMP_LUM_L6V5U5, or both. DDI 8
     * publishes those, and BUMPENVMAPLUMINANCE with any
     * (v9x_d3d_formats8, v9x_d3d_caps8). Haswell reads L6V5U5 and gets
     * X8L8V8U8 wrong in every pixel (the 4570, boot 261); Gen3 reads
     * X8L8V8U8 exactly and L6V5U5 with one pixel in 984 off (the netbook,
     * boot 341). Appended 2026-11-14; an initialiser that stops short
     * leaves it zero.
     */
    DWORD bump_luminance;
    /*
     * The most triangles the engine takes in one draw, at most
     * V9X_D3D_BATCH_MAX; zero for V9X_D3D_INDEXED_BATCH. Appended
     * 2026-11-18; an initialiser that stops short leaves it zero.
     */
    DWORD batch_triangles;
    /*
     * For an engine with draw_indexed: the most vertices of a converted
     * pool the core hands it whole, up to V9X_D3D_DP2_POOL_MAX (zero for
     * the 192 the shared gather holds), and nonzero indexed_two_units when
     * a two-stage call goes whole too, its pairs per pool vertex in the
     * draw's texcoords1. Appended 2026-11-18; an initialiser that stops
     * short leaves both zero.
     */
    DWORD indexed_pool_vertices;
    DWORD indexed_two_units;
    /*
     * Bits of stencil in the engine's 32-bit depth cell beside depth32_bits
     * of depth: 8 for Gen3's D24S8, whose stencil is the cell's top byte
     * (docs\plans\stencil-buffers.md). Nonzero publishes the D24S8 Z format
     * (DDI 7 and 8) and dwStencilCaps; zero, every other engine, publishes
     * neither and refuses a Z surface that asks for stencil. Appended
     * 2026-11-29; an initialiser that stops short leaves it zero.
     */
    DWORD stencil_bits;
    /*
     * The DirectX 9 states the engine draws as V9X_R3D_DRAW states them,
     * V9X_D3D_DX9_* bits, each claimed in DDI 9's caps where set (step
     * 5f of docs\plans\directx9c-shader-model-3.md). Appended 2026-12-07;
     * an initialiser that stops short leaves it zero.
     */
    DWORD dx9_features;
    /*
     * Nonzero when the engine keeps the alpha it draws into a 32-bit
     * target and blends with it, so DDI 8 and 9 offer A8R8G8B8 as a
     * render target on the X8R8G8B8 desktop (framebuffer alpha), and a
     * clear writes the colour's alpha there. Appended 2026-12-07; an
     * initialiser that stops short leaves it zero.
     */
    DWORD alpha_targets;
    /*
     * Nonzero when the engine samples D3DFMT_L16 (one 16-bit luminance
     * channel, read into red, green and blue with alpha one), so DDI 8 and
     * 9 publish it as a texture and volume format: 3DMark03 creates 128^3
     * L16 volumes and stops without them. Appended 2026-12-07; an
     * initialiser that stops short leaves it zero.
     */
    DWORD luminance16;
    /*
     * Where a 32-bit depth cell's depth32_bits of depth sit: 0 for depth in
     * the low bits (Gen3's D24S8, its stencil the top byte), 8 for the FX
     * 5200's Z24S8, depth in bits 31..8 and the stencil the low byte
     * (nv30-40_3d.xml.h ZETA_FORMAT Z24S8; M-28DFMK phase 3). A depth fill
     * or clear value and the published 32-bit Z mask are moved up by it.
     * Appended 2026-12-07; an initialiser that stops short leaves it zero.
     */
    DWORD depth32_shift;
    /*
     * Nonzero when the engine draws stage 0 as a decal - the vertex's
     * colour as it is, the texture's alpha alone or times the vertex's -
     * stated as V9X_R3D_COLOROP_INPUT with the alpha op in alpha_op
     * (v9x_d3d_state_stage0_color_input). The DX5 blend has no such
     * combine, so without it such a stage binds no texture and its
     * cut-out is lost: Madagascar drew its footprints as white rectangles
     * (GitHub issue 50, M-KCC008's HD 2500). Appended 2026-12-14; an
     * initialiser that stops short leaves it zero.
     */
    DWORD color_input;
    /*
     * Nonzero when the engine's fixed function adds the specular colour with
     * no limit at one before it blends the fog in, so a lit pixel past one
     * comes out brighter than Direct3D's: VMware's host (V9XD32 T19
     * FfSpecFog, boots 45 and 46). DDI 8 then draws textured stages with
     * both on through their own program, whose sum is held to one, where
     * v9x_d3d_ps_fixed can write one. Appended 2026-12-16; an initialiser
     * that stops short leaves it zero.
     */
    DWORD specular_fog_program;
    /*
     * Nonzero when the engine runs pixel shaders but does not place or
     * sample cube maps, which an engine with draw_shader is otherwise
     * taken to do (v9x_d3d_cubes_claimed): the Cezanne, whose GFX9 cube
     * layout is not ported (d3d_vi_map.c refuses cubes on GFX9).
     * Appended 2026-12-19; an initialiser that stops short leaves it
     * zero. V9X_D3D_CUBES_WITH_DDI8 is off unless the chip claims DDI 8:
     * d3d_eg.c's chips share one table, and below DDI 8 a stage with a
     * cube has no program to draw it.
     */
#define V9X_D3D_CUBES_WITH_DDI8 2ul
    DWORD cube_textures_off;
    /*
     * Nonzero when the engine renders into the texture pool
     * (engine.pool_offset, pool_bytes) as into stolen memory: the core then
     * resolves and bounds a render target there as well
     * (v9x_d3d_target_offset, v9x_surface_range_fits). Gen3, whose pool Z
     * already showed the render cache writing pool pages
     * (docs\plans\gen3-render-targets-in-the-pool.md). Zero keeps targets
     * in stolen memory, and VMware's pool, below the frame buffer, out of
     * reach. Appended 2026-12-22; an initialiser that stops short leaves it
     * zero.
     */
    DWORD pool_targets;
    /*
     * Nonzero when the engine holds a draw off the page a pending flip is
     * taking off the screen by itself, so the core must not wait for it
     * first (v9x_d3d_flip_guard): the Rage 128, whose wait goes into its
     * command stream and costs the CPU nothing, and Gen3, which reads its
     * plane base again after a wait of its own. Appended 2026-12-26; an
     * initialiser that stops short leaves it zero, and the core waits.
     */
    DWORD flip_waits_itself;
    /*
     * Nonzero when the engine samples Direct3D 9's float textures, R16F,
     * G16R16F, A16B16G16R16F, R32F, G32R32F and A32B32G32R32F (111-116),
     * and they are published as textures. Channels a format lacks read 1,
     * as Direct3D 9 has them. Appended 2026-12-26; an initialiser that
     * stops short leaves it zero.
     */
    DWORD float_textures;
    /*
     * Nonzero when the engine draws into those six formats as offscreen
     * render targets (V9X_D3D_TARGET_FORMAT_R16F up), clears included,
     * and they are published as such (D3DFORMAT_OP_OFFSCREEN_RENDERTARGET).
     * Appended 2026-12-27.
     */
    DWORD float_targets;
    /*
     * Nonzero when float_textures and float_targets cover only the
     * four-channel formats, A16B16G16R16F and A32B32G32R32F: an engine
     * with no channel selects (Ivy Bridge) reads a missing channel as 0
     * where Direct3D 9 has 1. Appended 2026-12-28.
     */
    DWORD float_four_channel;
    /*
     * The most anisotropy the sampler has, for MaxAnisotropy, where
     * dx9_features has SAMPLER: Gen3's stops at 4. Zero is Direct3D's
     * usual 16 (V9X_D3D_CAPS9_MAX_ANISOTROPY). Appended 2026-12-29.
     */
    DWORD max_anisotropy;
    /*
     * Nonzero when the engine adds the specular and fogs each pixel from the
     * specular alpha, and RenderPrimitive must leave both to it
     * (v9x_d3d_state_fog_folds): the CPU's. The hardware engines that fog leave it zero, unmeasured on
     * that path (docs\issues\2026-12-29-execute-buffers-fold-fog-an-engine-
     * draws-again.md). Appended 2026-12-29; an initialiser that stops short
     * leaves it zero.
     */
    DWORD fog_per_pixel;
    /*
     * Nonzero when the engine reads 8-bit textures as sRGB and writes such
     * targets so (V9X_R3D_TEXTURE.srgb, V9X_R3D_DRAW.srgb_write): claims
     * D3DFORMAT_OP_SRGBREAD and SRGBWRITE. Told no, a program may still light
     * in linear space and come out far too bright: Portal at DirectX level 90
     * (docs\issues\2026-12-30-rtx3080-portal-directx-9-far-too-bright.md).
     * Appended 2026-12-30.
     */
    DWORD srgb;
    /*
     * The formats of a byte or two without a colour the engine samples,
     * V9X_D3D_GREY_ bits: published to DDI 8 and 9. Hitman: Blood Money
     * asks for an L8 texture first thing and ends without a word when there
     * is none (M-Y594FB, docs\issues\2027-01-01-blood-money-quits-no-
     * l8.md). Appended 2027-01-01.
     */
    DWORD grey_textures;
    /*
     * APPEND ONLY, and the reason is not style. The initialisers below are
     * positional - C89 has no designated form - and every member is an
     * arithmetic type, so inserting a field in the middle silently reassigns
     * every value after it and the compiler says nothing.
     *
     * That is not hypothetical: depth_bits_per_pixel was first added here
     * above coordinate_limit while its value was appended at the end of the
     * initialiser. coordinate_limit became 16.0f, the software clipper then
     * refused every vertex beyond sixteen pixels, and all Direct3D rendering
     * went black with every HRESULT still reporting success.
     */
} V9X_D3D_ENGINE_LIMITS;

/* L8: luminance in red, green and blue, alpha one. A8: alpha, its colours
 * 0. A8L8: luminance in the low byte and alpha in the high one. */
#define V9X_D3D_GREY_L8   1ul
#define V9X_D3D_GREY_A8   2ul
#define V9X_D3D_GREY_A8L8 4ul
#define V9X_D3D_GREY_ALL  7ul

/*
 * V9X_D3D_ENGINE_LIMITS.dx9_features. BLEND (5f1): blend_op,
 * blend_factor and its factors, color_write_off, the destination-alpha and
 * BOTH* factors; claims D3DPMISCCAPS_BLENDOP and COLORWRITEENABLE and the
 * PS 3.0 list's blend caps. BIAS (5f2): depth_bias, slope_bias and each
 * texture's lod_bias; claims D3DPRASTERCAPS_DEPTHBIAS,
 * SLOPESCALEDEPTHBIAS, MIPMAPLODBIAS and COLORPERSPECTIVE.
 */
#define V9X_D3D_DX9_BLEND 0x00000001ul
#define V9X_D3D_DX9_BIAS  0x00000002ul
/* SAMPLER (5f3): each texture's address_u, address_v (MIRRORONCE and
 * BORDER among them), anisotropy and own border colour; claims
 * D3DPRASTERCAPS_ANISOTROPY, MINFANISOTROPIC, MaxAnisotropy 16 and the
 * BORDER, INDEPENDENTUV and MIRRORONCE address caps. */
#define V9X_D3D_DX9_SAMPLER 0x00000004ul
/* SIZE (5f3b): texture coordinates to 8192 repeats, not scaled by the
 * texture's size, and projected coordinates (the core's divide for fixed
 * function, texldp for shaders); claims MaxTextureRepeat 8192 and
 * D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE and PROJECTED. 4096-texel
 * sides come from the limits' texture_size_max, as every size does. */
#define V9X_D3D_DX9_SIZE    0x00000008ul
/* STENCIL (5f4): the stencil's two_sided and ccw_ fields beside the
 * one-sided test that stencil_bits already publishes; claims
 * D3DSTENCILCAPS_TWOSIDED. */
#define V9X_D3D_DX9_STENCIL 0x00000010ul
/* VOLUME (5f5): volumes placed by create_surface with each level's
 * lSlicePitch set, sampled by a pixel shader; claims VOLUMEMAP,
 * MIPVOLUMEMAP and VOLUMEMAP_POW2, MaxVolumeExtent, the volume filter and
 * address caps, D3DFORMAT_OP_VOLUMETEXTURE on every uncompressed texture
 * format, and DDSCAPS2_VOLUME in video memory. */
#define V9X_D3D_DX9_VOLUME  0x00000020ul
/* POINT (5f6): points of a size and point sprites, drawn by the core as
 * quads on every path the engine draws (fixed function, PS 1.x, PS
 * 2.0-3.0), and pre-transformed triangles cut to 0 <= z <= 1 by the core
 * while D3DRS_CLIPPING is on; claims D3DFVFCAPS_PSIZE, MaxPointSize
 * V9X_D3D_CAPS9_MAX_POINT_SIZE and D3DPMISCCAPS_CLIPTLVERTS. */
#define V9X_D3D_DX9_POINT   0x00000040ul
/* PS30 (5f7): the engine's draw_shader9 lowers ps_3_0 (slices 5a-5e:
 * flow control, vPos and vFace, texldl and texldd, 224 constants, 32
 * temporaries, 512 slots). PixelShaderVersion 3.0 is claimed only with
 * every bit of V9X_D3D_DX9_PS30_LIST, the PS 3.0 list drawn. */
#define V9X_D3D_DX9_PS30    0x00000080ul
/* VOLUME_STAGES: draw_shader samples a volume too, so a fixed-function
 * stage on one is drawn by the stages' own program, as one on a cube is.
 * Set where the fixed-function draw reads a volume as a flat map. */
#define V9X_D3D_DX9_VOLUME_STAGES 0x00000100ul
/* CLIP_PLANES: draw_shader9_vs cuts to the planes of its V9X_D3D_VS9;
 * claims MaxUserClipPlanes 6. Told of none, Half-Life 2's engine cuts at
 * the water by bending the projection's depth instead, and its water
 * shader takes that depth for a distance: no reflections, no waves
 * (docs\issues\2027-01-01-episode-two-water-invisible.md). */
#define V9X_D3D_DX9_CLIP_PLANES 0x00000200ul
#define V9X_D3D_DX9_PS30_LIST \
    (V9X_D3D_DX9_BLEND | V9X_D3D_DX9_BIAS | V9X_D3D_DX9_SAMPLER | \
     V9X_D3D_DX9_SIZE | V9X_D3D_DX9_STENCIL | V9X_D3D_DX9_VOLUME | \
     V9X_D3D_DX9_POINT | V9X_D3D_DX9_PS30)

/*
 * One engine's implementation.
 *
 * draw_triangles is deliberately a batch entry point taking a triangle list,
 * never a single triangle and never anything at register level. The ViRGE is
 * an immediate-mode register engine and would be happy with either, but every
 * plausible next engine - 3dfx FIFO, ATI Rage setup, Intel ring/batch - is a
 * command-stream engine that needs to see a run of work to build one packet
 * from. Fixing the granularity here means that engine does not have to move
 * the seam.
 *
 * vertices holds triangle_count * 3 vertices, already colour-adjusted and
 * clipped by the core. The engine returns non-zero when every triangle was
 * emitted, zero on the first it could not; the core does not ask which.
 */
/*
 * Pre-transformed vertices in the application's own format, for
 * draw_indexed_fvf: vertex 0 at `vertices`, `stride` bytes apart, sx sy sz
 * rhw first; the diffuse and specular D3DCOLORs and the coordinates stage
 * 0 and stage 1 sample (one or two floats each) at byte offsets, or
 * V9X_D3D_FVF_NONE for the TL conversion's defaults.
 */
#define V9X_D3D_FVF_NONE 0xfffffffful

typedef struct v9x_d3d_fvf_source {
    const BYTE *vertices;
    DWORD stride;
    DWORD diffuse;
    DWORD specular;
    DWORD tex[2];
    DWORD tex_floats[2];
    /* The indices' smallest and largest, when the core knows them
     * (index_low V9X_D3D_FVF_NONE when it does not). */
    DWORD index_low;
    DWORD index_high;
    /* Object-space vertices only (draw_tnl_fvf): the normal's offset, or
     * V9X_D3D_FVF_NONE; and the T&L constants' serial, the same while the
     * key and constants are the same ones (0: never assume so). */
    DWORD normal;
    DWORD constants_serial;
    /* Pre-transformed vertices only (draw_indexed_fvf): for a stage whose
     * D3DTTFF_PROJECTED divides its coordinates, the byte offset of the
     * dividing component (the count's last) in the vertex, else
     * V9X_D3D_FVF_NONE. The engine divides u and v by it per vertex, as
     * v9x_dp2_fvf_project does, while it copies (APPENDED 2026-12-18). */
    DWORD project[2];
    /* Object-space vertices only (draw_tnl_fvf): null, or the vertices
     * the draw names in the order the indices count them, each the
     * index of one at `vertices` - index_high + 1 of them, index_low 0.
     * The engine copies them so, where the core copied them once more
     * into a staging area of its own (APPENDED 2026-12-18). */
    const v9x_u16 *gather;
    /* draw_shader_tnl only: sets 2 and 3, as tex and tex_floats are
     * (APPENDED 2026-12-18). */
    DWORD tex23[2];
    DWORD tex23_floats[2];
    /* A point list (draw_tnl_fvf, 2026-12-18): `points` 1, its indices
     * one a point; the vertex's size at `psize` (V9X_D3D_FVF_NONE: the
     * key's constant); `sprite` 1 under POINTSPRITEENABLE. 0 otherwise. */
    DWORD points;
    DWORD psize;
    DWORD sprite;
} V9X_D3D_FVF_SOURCE;

/*
 * A draw through a DirectX 8 vertex shader (draw_vs11): the program and
 * an id that changes whenever the program does (its table entry's age),
 * c0-c95, and what the fixed-function stages read - stage s the
 * program's oT(texture_from[s]), colour 1's alpha oFog under vertex fog.
 */
typedef struct v9x_d3d_vs11_draw {
    const V9X_VS11_PROGRAM *program;
    DWORD id;
    const float (*constants)[4];
    v9x_u8 texture_from[8];     /* 4-7: draw_vs11_shader9's alone */
    v9x_u8 fog;
    /* A point list (2026-12-20): each point the width oPts.x, or
     * point[0] where the program does not write it, clamped to point[1]
     * and point[2] (float bits, read only with points). */
    v9x_u8 points;
    /* User clip planes (2026-12-20): bit k plane k, its (a, b, c, d) in
     * clip space as float bits in plane[k]; 0 for none. */
    v9x_u8 clip;
    /* The indices are pairs, a line list (2026-12-22); 0 triangles. */
    v9x_u8 lines;
    /* One past the highest constant set or defined, for a program that
     * indexes them (v9x_hsw_vs11_options.reach); 0 unknown. */
    v9x_u16 reach;
    DWORD point[3];
    DWORD plane[6][4];
    /* Stream 1 where the declaration reads it (2026-12-20): its memory,
     * stride1 bytes a vertex, numbered as stream 0's, the draw's vertex
     * numbers all inside it; null otherwise. */
    const v9x_u8 *stream1;
    DWORD stride1;
} V9X_D3D_VS11_DRAW;

typedef struct v9x_d3d_engine_ops {
    const V9X_D3D_ENGINE_LIMITS *limits;

    /*
     * Whether this engine can sample the surface, and as which of its own
     * formats. The value written to format_out is opaque to the core: it is
     * carried back to draw_triangles through the context and means whatever
     * the engine's command register means by it.
     */
    int (*texture_format)(const V9X_DD_SURFACE_LCL *surface,
                          DWORD *format_out);

    /*
     * Fill the D3D device description and the texture-format list this engine
     * publishes. The core owns the callback tables around it, because those
     * are its own entry points.
     */
    void (*describe_caps)(V9X_DD_SHARED *shared);

    int (*draw_triangles)(V9X_D3D_CONTEXT *context,
                          const V9X_D3DTLVERTEX *vertices,
                          DWORD triangle_count);

    /*
     * Is this engine in a state to draw, right now?
     *
     * APPENDED, and for the same reason V9X_D3D_ENGINE_LIMITS is append-only:
     * the initialisers below are positional, so a member inserted above this
     * one silently reassigns every function pointer after it and the compiler
     * says nothing. A mis-set function pointer here is a jump to the wrong
     * code, not a wrong number.
     *
     * This exists because the three draw entry points in d3d_core.c used to
     * ask v9x_engine_status_validated() instead - a ViRGE 2D-engine question,
     * asked in the chip-neutral file, which resolves through a literal
     * engine_type == S3_VIRGE_DX test plus a mapped MMIO aperture. A Trio64
     * failed it even though its descriptor is valid, and a software engine
     * fails it by construction: no MMIO window, no FIFO, no status register.
     * The result would have been an engine that resolved, published caps,
     * accepted every call and drew nothing, with every HRESULT reporting
     * success.
     *
     * The ViRGE's implementation validates its engine and answers that same
     * question. The software engine answers yes.
     */
    int (*ready)(void);

    /*
     * Surface placement, APPENDED 2026-09-25 under the same rule as `ready`.
     * Null for an engine that leaves every surface to DirectDraw's heap,
     * which the positional initialisers get by omission.
     *
     * An engine whose sampler derives a mip chain's levels from one address
     * cannot use chains DirectDraw placed level by level; Gen3 is that
     * engine. create_surface returns V9X_DDHAL_DRIVER_HANDLED only when it
     * has given EVERY surface of the list its memory and pitch, and
     * V9X_DDHAL_DRIVER_NOTHANDLED, touching nothing, otherwise.
     * destroy_surface releases what create_surface placed, and must ignore a
     * surface it did not.
     */
    DWORD (*create_surface)(V9X_DDHAL_CREATESURFACEDATA *data);
    void (*destroy_surface)(V9X_DDHAL_DESTROYSURFACEDATA *data);

    /*
     * The neutral draw entry, APPENDED 2026-09-26 under the same rule as
     * `ready` (docs\plans\opengl-1.1-icd.md, Phase 1b). Null for an engine
     * still on draw_triangles, which the positional initialisers get by
     * omission; the core calls draw when it is set and draw_triangles
     * otherwise. The description carries what the engine used to read from
     * V9X_D3D_CONTEXT - the surfaces resolved by the core, the render state
     * through d3d_state.c - so an engine on this entry reads no context and
     * can serve a front end that has none. Engines move one at a time
     * (Phase 1d) and draw_triangles is retired when the last has.
     */
    int (*draw)(const V9X_R3D_DRAW *draw,
                const V9X_R3D_VERTEX *vertices,
                DWORD triangle_count);

    /*
     * Capability decision, APPENDED 2026-09-26. It is passive: no counters,
     * allocation, validation latch or command emission. A zero answer is
     * made before clipping by the shared render interface and selects its
     * CPU fallback; Direct3D keeps its established skip-and-count behavior
     * and therefore does not consume this entry yet.
     */
    int (*accepts)(const V9X_R3D_DRAW *draw);

    /*
     * A whole indexed call, APPENDED 2026-10-24 (docs\plans\d3d-core-
     * throughput.md). Null for an engine without it, which the positional
     * initialisers get by omission. The vertex pool as the application
     * gave it, its 16-bit indices, a list (strip 0) or a strip, and the
     * cull mode the core's list path would apply (V9X_R3D_CULL_*, already
     * gated on the published caps). The engine culls in hardware and draws
     * the indices against its own copy of the vertices, so the core does
     * not expand a triangle at a time.
     *
     * Anything the engine cannot draw exactly as the list path would - an
     * index past the pool, a referenced vertex the list path would clip, a
     * call too large for it - is declined with -1 and nothing submitted,
     * and the core draws the call through the list path as before. 1 when
     * drawn, 0 when a submission failed part-way.
     */
    int (*draw_indexed)(const V9X_R3D_DRAW *draw,
                        const V9X_R3D_VERTEX *pool,
                        DWORD vertex_count,
                        const v9x_u16 *indices,
                        DWORD index_count,
                        int strip,
                        DWORD cull_mode);

    /*
     * Hardware T&L, APPENDED 2026-10-26 under the same rule (docs\plans\
     * hardware-tnl.md, step 3). Null for an engine without a vertex stage,
     * which the positional initialisers get by omission.
     *
     * draw_tnl: triangle_count * 3 untransformed vertices in the TL layout
     * (x y z w where sx sy sz rhw are), transformed, clipped, culled and set
     * up by the engine under the key, constants and viewport in tnl. -1
     * declines with nothing submitted - a key or state this engine does not
     * run yet - and the caller draws the batch another way; 1 when drawn; 0
     * when a submission failed part-way.
     *
     * tnl_available: whether draw_tnl may be offered anything on the chip
     * this HAL drives now (the Haswell engine also drives Ivy Bridge, which
     * the plan leaves for later). The render interface's describe asks it.
     */
    int (*draw_tnl)(const V9X_R3D_DRAW *draw,
                    const V9X_R3D_VERTEX *vertices,
                    DWORD triangle_count,
                    const V9X_R3D_TNL *tnl);
    int (*tnl_available)(void);

    /*
     * A CPU Lock of a surface the engine keeps in a layout of its own,
     * APPENDED 2026-10-29 under the same rule. Null for an engine whose
     * surfaces are linear, which the positional initialisers get by
     * omission. lock_surface runs once the engine's work is drained and
     * before DirectDraw hands out the pointer, so the CPU sees the linear
     * layout it assumes; unlock_surface runs before the write-combining
     * drain, putting the engine's layout back. An engine ignores surfaces
     * it does not convert. Carrizo's Z16 is the first: the DB writes no
     * linear depth (docs\decisions\2026-10-29-carrizo-ddp-zero-rows.md).
     */
    void (*lock_surface)(const V9X_DD_SURFACE_LCL *surface);
    void (*unlock_surface)(const V9X_DD_SURFACE_LCL *surface);

    /*
     * A list of triangles under a DirectX 8 pixel shader, APPENDED
     * 2026-10-30 under the same rule (docs\plans\haswell-ddi8-pixel-
     * shaders.md, step 5b): the draw's state, the shader record and
     * triangle_count * 3 wide vertices (r3d.h's V9X_R3D_SHADER). Null for
     * an engine that runs no pixel shaders, which the core then does not
     * claim them for. Non-zero when every triangle was submitted; zero
     * when the shader's kernel could not be built or a submission failed.
     */
    int (*draw_shader)(const V9X_R3D_DRAW *draw,
                       const V9X_R3D_SHADER *shader, const float *vertices,
                       DWORD triangle_count);

    /*
     * A surface's pixels changed outside the engine, APPENDED 2026-11-03
     * under the same rule: an Unlock, or the destination of a Blt (called
     * as the Blt starts, for the engine's next draw to see). Null for an
     * engine that samples surfaces as they are, which the positional
     * initialisers get by omission. The RIVA 128 is the first: it samples
     * swizzled square copies of its textures, rebuilt from the linear
     * surface when it changed (d3d_nv3.c).
     */
    void (*surface_written)(const V9X_DD_SURFACE_LCL *surface);

    /*
     * Whether a DirectX 9 runtime is answered at DDI 9, APPENDED
     * 2026-12-06 under the same rule (step 1 of docs\plans\directx9c-
     * shader-model-3.md; docs\specifications\ddi9-on-win9x.md). Zero for
     * every engine but the ones that set it, which the positional
     * initialisers get by omission. Read only where the engine already
     * serves DDI 8. A field here and not an engine cap bit: every
     * engine_caps bit is taken, and the ati image's 16-bit _TEXT had 3
     * bytes left for the code that would stamp a second word
     * (docs\decisions\2026-12-02-hd5450-hdmi-audio-from-the-driver.md).
     */
    DWORD ddi9;

    /*
     * A list of triangles under a DirectX 9 pixel shader 2.0, APPENDED
     * 2026-12-06 under the same rule (step 4b of docs\plans\directx9c-
     * shader-model-3.md): the draw's state, the shader record and
     * triangle_count * 3 wide vertices (r3d.h's V9X_R3D_SHADER9). Null
     * for an engine that runs no PS 2.0, which the positional
     * initialisers get by omission; draws under a 2.0 shader are then
     * counted and not drawn. Non-zero when every triangle was submitted.
     */
    int (*draw_shader9)(const V9X_R3D_DRAW *draw,
                        const V9X_R3D_SHADER9 *shader,
                        const float *vertices, DWORD triangle_count);

    /*
     * A level below the top of a DirectX 9 lightweight mip chain, APPENDED
     * 2026-12-07 under the same rule (docs\decisions\2026-12-07-ddi9-
     * lightweight-mipmaps.md). At DDI 9 the runtime creates a full chain
     * as its top alone (V9X_DDSCAPS3_LIGHTWEIGHTMIPMAP); the engine placed
     * the levels and is the only one who knows where. For TEXBLT, which
     * fills them: level `level` (1 up) of the chain whose top is surface,
     * as its linear address, pitch in bytes and edges. Zero when surface
     * is not such a top or the level is past it. Null for an engine that
     * does not serve DDI 9, which the positional initialisers get by
     * omission.
     */
    int (*texture_level)(const V9X_DD_SURFACE_LCL *surface, DWORD level,
                         DWORD *memory, LONG *pitch, DWORD *width,
                         DWORD *height);

    /*
     * TEXBLT's copy into a level the engine does not keep in rows,
     * APPENDED 2026-12-08 under the same rule (docs\issues\2026-12-08-r7-
     * 250-3dmark03-gt1-garbled-textures.md): across x down cells of
     * cell_bytes (texels, or DXT blocks), handed over as rows from `from`
     * a row every from_pitch bytes, written with their top-left at cell
     * (x, y) of destination, already clipped to it. Nonzero when the
     * engine wrote them; zero leaves the core's row copy. The Oland keeps
     * DXT in 1D-thin tiles, which a row copy scrambles. Null for an engine
     * whose textures are rows, which the positional initialisers get by
     * omission.
     */
    int (*texture_write_cells)(const V9X_DD_SURFACE_LCL *destination,
                               DWORD x, DWORD y, const BYTE *from,
                               LONG from_pitch, DWORD cell_bytes,
                               DWORD across, DWORD down);

    /*
     * VOLUMEBLT's place for a slice the engine does not keep at a slice
     * pitch, APPENDED 2026-12-11 under the same rule (H5f5 of docs\plans\
     * haswell-ps20-ps30-pixel-shaders.md): the linear address of slice z's
     * first row in the volume level `level` (one of the chain's surfaces),
     * its rows lPitch apart. Nonzero when the engine placed the volume;
     * zero leaves the core's slice pitch. Haswell packs level L's slices
     * 2^L to a row, which no single pitch describes. Null for an engine
     * whose slices are evenly spaced, which the positional initialisers
     * get by omission.
     */
    int (*volume_slice)(const V9X_DD_SURFACE_LCL *level, DWORD z,
                        DWORD *memory);

    /*
     * The CPU is about to read or write this surface in video memory,
     * APPENDED 2026-12-16 under the same rule (docs\decisions\2026-12-16-
     * vm-3dmark2001-half-frames.md): a Lock, after its drain; either side
     * of a Blt or TEXBLT the CPU makes; the surface a flip shows. For an
     * engine that draws somewhere else and writes a surface back only when
     * it is wanted: VMware's SVGA3D. Unlike lock_surface it has no pair.
     * Null for an engine that draws in video memory, which the positional
     * initialisers get by omission.
     */
    void (*cpu_access)(const V9X_DD_SURFACE_LCL *surface);

    /*
     * A PS 2.0/3.0 draw whose vertices the runtime has transformed, read
     * in place, APPENDED 2026-12-21 under the same rule (step 3 of
     * docs\plans\ati-gcn-hardware-vertex-processing.md): the engine copies
     * fetch->vertices as they are and a fetch VS reads them as the plan
     * says, instead of the core converting each vertex to the wide
     * vertex. The core asks only for a triangle list, strip or fan its CPU
     * path would draw unchanged: no table fog, no point or line, no
     * viewport smaller than the target (fetch9's z_clip says whether z is
     * cut to [0, 1]). A negative value declines with nothing submitted,
     * and the core draws the call its own way, counting the value (-1 to
     * -V9X_D3D_FETCH_ENGINE_WHYS, each a reason the engine names); 1
     * drawn; 0 a submission failed. Null for an engine without one.
     */
    int (*draw_shader9_fetch)(const V9X_R3D_DRAW *draw,
                              const V9X_R3D_SHADER9 *shader,
                              const struct v9x_d3d_fetch9 *fetch);
    /*
     * A draw under a vertex shader (hardware vertex processing, step 4
     * of docs\plans\ati-gcn-hardware-vertex-processing.md), APPENDED
     * 2026-12-21: the engine runs vs's program on its untransformed
     * vertices and shader's pixel shader on the result. Answers as
     * draw_shader9_fetch: negative declined with nothing submitted, 1
     * drawn, 0 a submission failed. Null for an engine without one.
     */
    int (*draw_shader9_vs)(const V9X_R3D_DRAW *draw,
                           const V9X_R3D_SHADER9 *shader,
                           const struct v9x_d3d_vs9 *vs);
    /*
     * APPENDED 2026-12-22: resident vertex and index buffers (steps 3 and
     * 4 of docs\plans\ati-gcn-resident-vertex-buffers.md), which
     * draw_shader9_vs then reads in place (V9X_D3D_VS9's resident
     * fields). Null for an engine without them: its buffers stay in
     * system memory and nothing claims otherwise.
     */
    const struct v9x_d3d_buffer_ops *buffers;
    /*
     * APPENDED 2026-12-22: whether draw_indexed can take a call at all on
     * this machine, asked before the core converts and compacts a pool for
     * it. Gen3's draws from an arena only a full-size texture pool has
     * (velocity9x\i9xx_vbuf.h). Null for an engine whose draw_indexed
     * always can.
     */
    int (*indexed_available)(void);
    /*
     * A surface about to be reached by something other than the engine's
     * draws - a Blt, a flip, a CPU clear - APPENDED 2026-12-17 under the
     * same rule: an engine that draws a target into a copy of its own
     * layout (Haswell's tiled targets) puts the surface's pixels back in
     * it first, and with `write` forgets its copy, which the access is
     * about to make stale. A null surface is every surface, with every copy
     * dropped: GDI is about to own the screen. Null for an engine that
     * draws targets where they are, which the positional initialisers get
     * by omission.
     */
    void (*surface_access)(const V9X_DD_SURFACE_LCL *surface, int write);

    /*
     * An indexed triangle list of pre-transformed vertices fetched as they
     * lie, in the application's format, APPENDED 2026-12-18 under the same
     * rule: no conversion to the TL vertex and no compaction. index_count
     * 16-bit indices into `source`, which the core has checked lie inside
     * the call's vertices; the draw as draw_indexed's, with texcoords1
     * non-null (and never read) for two stages. -1 when the engine
     * declines, having drawn nothing: the core then converts as before.
     * Null for an engine without it, which the positional initialisers get
     * by omission.
     */
    int (*draw_indexed_fvf)(const V9X_R3D_DRAW *draw,
                            const V9X_D3D_FVF_SOURCE *source,
                            const v9x_u16 *indices, DWORD index_count,
                            DWORD cull_mode);

    /*
     * An indexed list of object-space vertices the engine transforms and
     * lights, fetched as they lie in the application's format, APPENDED
     * 2026-12-18 under the same rule: draw_tnl's draw and T&L request
     * (tnl->indices and index_count; vertex_count and normals unused),
     * the vertices in `source`. -1 when the engine declines, having drawn
     * nothing: the core then gathers the triangles as before. Null for an
     * engine without it.
     */
    int (*draw_tnl_fvf)(const V9X_R3D_DRAW *draw, const V9X_R3D_TNL *tnl,
                        const V9X_D3D_FVF_SOURCE *source);

    /*
     * An indexed list of object-space vertices under a PS 1.x shader,
     * APPENDED 2026-12-18: the vertex stage transforms and lights them
     * under tnl's key - which carries V9X_R3D_TNL_WIDE, sets 2 and 3 from
     * source->tex23 as they lie - and the shader's kernel draws them, as
     * draw_shader draws pre-transformed ones. 1 drawn; -1 declined, nothing
     * drawn; 0 failed after the engine was written. Null for an engine
     * without it: the core transforms such draws on the CPU.
     */
    int (*draw_shader_tnl)(const V9X_R3D_DRAW *draw,
                           const V9X_R3D_SHADER *shader,
                           const V9X_R3D_TNL *tnl,
                           const V9X_D3D_FVF_SOURCE *source);
    /*
     * A static vertex buffer's life (2026-12-18), from the execute-buffer
     * callbacks: V9X_D3D_VB_LOCK when the application locks it (its
     * memory, DirectDraw's, at `base` for `bytes`; lpDD its object), and
     * V9X_D3D_VB_DESTROY when it goes. An engine that keeps buffers it
     * reads in place copies one after each lock instead of every draw.
     * Null for an engine without.
     */
    void (*vertex_buffer)(DWORD event, DWORD base, DWORD bytes, DWORD lpDD,
                          DWORD flags);
    /*
     * Whether [start, start + bytes) lies in a vertex buffer the engine
     * holds on the GPU, brought up to date now: 1 with that buffer's
     * memory (base, size), so the core gathers a batch from that buffer
     * alone, as wide as its indices reach, nothing copied. 0 otherwise.
     */
    int (*vertex_resident)(DWORD start, DWORD bytes, DWORD *base,
                           DWORD *size);
    /*
     * An indexed triangle list of stream 0's vertices through a DirectX 8
     * vertex shader (2026-12-19): the program's kernel on the vertex
     * stage, its inputs fetched by its declaration, the fixed-function
     * stages drawing what it writes - or, with shader, that PS 1.x
     * program as draw_shader_tnl draws. tnl gives the viewport, depth range,
     * cull and indices (key and constants unused); source stream 0. 1
     * drawn; -1 declined, nothing drawn (the core runs the shader on the
     * CPU); 0 failed after the engine was written. Null for an engine
     * without.
     */
    int (*draw_vs11)(const V9X_R3D_DRAW *draw, const V9X_R3D_TNL *tnl,
                     const V9X_D3D_FVF_SOURCE *source,
                     const struct v9x_d3d_vs11_draw *vs,
                     const V9X_R3D_SHADER *shader);
    /*
     * Nonzero when the engine's PS 1.x kernels run the instructions a
     * program marks `extended` (velocity9x/ps11.h: texreg2ar, texreg2gb,
     * texm3x2pad and tex, and 1.2's and 1.3's dp4, cmp, texreg2rgb,
     * texdp3, texdp3tex and texm3x3), APPENDED 2026-12-20: such a program
     * is kept only then, and DirectX 8 is told PixelShaderVersion 1.3.
     * Zero for an engine without, which the positional initialisers get by
     * omission.
     */
    DWORD ps11_extended;
    /*
     * draw_vs11 under a DirectX 9 pixel shader (draw_shader9's record: PS
     * 1.2-1.4 and 2.0), APPENDED 2026-12-21: triangles only, colour 1's
     * alpha the program's own and the fog factor apart. As draw_vs11
     * answers: 1 drawn, -1 declined with nothing drawn, 0 failed. Null for
     * an engine without; the core then runs the program on the CPU.
     */
    int (*draw_vs11_shader9)(const V9X_R3D_DRAW *draw, const V9X_R3D_TNL *tnl,
                             const V9X_D3D_FVF_SOURCE *source,
                             const struct v9x_d3d_vs11_draw *vs,
                             const V9X_R3D_SHADER9 *shader);
    /*
     * Direct3D 9's queries (d3d_query.h), APPENDED 2027-01-01. query_mark
     * has the engine write its count of pixels that passed every test to
     * slot's place, for the start of a query or its end, and gives the
     * number that says when it has, 0 for an engine that has stopped; last:
     * no other query is being counted after this end. query_read gives the
     * pixels between the two once number is done. Null for an engine
     * without, and Direct3D 9 is told there are no queries.
     */
    DWORD (*query_mark)(DWORD slot, int end, int last);
    int (*query_read)(v9x_u32 slot, v9x_u32 number, v9x_u32 *pixels);
} V9X_D3D_ENGINE_OPS;

/*
 * An engine's resident buffers. span: the CPU's address of the range
 * buffers are placed in and its size, 0 when there is none this boot.
 * stamp: one that covers every submission so far, asked after a draw.
 * completed: the newest
 * stamp passed. starts: changes when stamps begin again (every older one
 * is then void). wait: until stamp is passed, 0 when the engine gave up.
 * written: the CPU wrote buffers the GPU may have cached.
 */
typedef struct v9x_d3d_buffer_ops {
    int (*span)(DWORD *linear, DWORD *bytes);
    DWORD (*stamp)(void);
    DWORD (*completed)(void);
    DWORD (*starts)(void);
    int (*wait)(DWORD stamp);
    void (*written)(void);
} V9X_D3D_BUFFER_OPS;

/*
 * draw_shader9_vs's draw (step 4's wiring). program is the vertex
 * shader, owner and serial its identity (the context's VP state and the
 * serial it gave the function), inputs where each v_n comes from. Each
 * stream an input reads: stream_data its bytes from the draw's first
 * vertex, stream_bytes of them, stream_stride apart. vertex_count
 * vertices; with indices, index_count 16-bit indices rebased to the first,
 * in the draw's order; primitive the draw's own V9X_D3DPT_TRIANGLELIST,
 * _STRIP or _FAN. constants c0-c255 as float bits, constants_version
 * their version (d3d_vp.h). viewport x, y, width, height, MinZ, MaxZ;
 * vport_rect its pixels (left, top, right, bottom); cull Direct3D's
 * CULLMODE; z_clip D3DRS_CLIPPING.
 */
#define V9X_D3D_VS9_STREAMS 16u

typedef struct v9x_d3d_vs9 {
    const V9X_SM_PROGRAM *program;
    const void *owner;
    DWORD serial;
    V9X_VP_VS_INPUTS inputs;
    const v9x_u8 *stream_data[V9X_D3D_VS9_STREAMS];
    DWORD stream_bytes[V9X_D3D_VS9_STREAMS];
    DWORD stream_stride[V9X_D3D_VS9_STREAMS];
    DWORD vertex_count;
    const v9x_u16 *indices;
    DWORD index_count;
    DWORD primitive;
    const v9x_u32 (*constants)[4];
    DWORD constants_version;
    float viewport[6];
    DWORD vport_rect[4];
    DWORD cull;
    DWORD z_clip;
    /* APPENDED: a point list drawn as two triangles a point, each index
     * vertex * 8 + corner (d3d_vp.h's v9x_vp_fetch_points_lines), the
     * engine's VS placing the corner: V9X_D3D_VS9_POINTS, with
     * V9X_D3D_VS9_SPRITE for sprite coordinates; point_fig 1 / viewport
     * width, 1 / viewport height, size min, size max, size default. 0
     * for any other draw. */
    DWORD points;
    float point_fig[5];
    /*
     * APPENDED: resident buffers (d3d_vbres.c), nonzero resident for a
     * draw whose every stream, and indices if any, are read in place.
     * Each stream from stream_offset bytes into the engine's span (its
     * buffer's block, the stream offset and the first vertex added),
     * stream_records vertices readable there; stream_data and
     * stream_bytes are then unused. Indices, when index_count is nonzero,
     * from index_offset into the span, 32-bit when index_32, and not
     * rebased (vertex_count unused but nonzero); or, when indices is set
     * (a point list's corners, made by the core), 16-bit from there as
     * on the copy path.
     */
    DWORD resident;
    DWORD stream_offset[V9X_D3D_VS9_STREAMS];
    DWORD stream_records[V9X_D3D_VS9_STREAMS];
    DWORD index_offset;
    DWORD index_32;
    /* APPENDED: table fog, which replaces the program's own factor:
     * v9x_d3d_fog_table_program's mode and figures (d3d_fog.h), 0 for
     * none. */
    DWORD fog;
    float fog_fig[2];
    /* APPENDED: user clip planes, in clip space and enabled ones only, for
     * an engine with V9X_D3D_DX9_CLIP_PLANES; what gives less than 0
     * against one is cut. 0 on any other. */
    DWORD planes;
    float plane[6][4];
} V9X_D3D_VS9;

#define V9X_D3D_VS9_POINTS    1ul
#define V9X_D3D_VS9_SPRITE    2ul
/* cull's D3DCULL_NONE. */
#define V9X_D3D_VS9_CULL_NONE 1ul

/* The reasons an engine's draw_shader9_fetch may give, -1 to -this. */
#define V9X_D3D_FETCH_ENGINE_WHYS 9u
/* The reason that says only that the draw is too large for one go: the
 * core splits it and offers the pieces. */
#define V9X_D3D_FETCH_TOO_LARGE   (-9)

/*
 * draw_shader9_fetch's vertices (step 3). vertex_bytes from `vertices`,
 * vertex_count of them `stride` apart, the plan's offsets within each.
 * Vertex 0 is the draw's first. With indices, index_count 16-bit indices
 * already rebased to vertex 0, in the draw's order; without, vertex_count
 * vertices in order. primitive is the draw's own V9X_D3DPT_TRIANGLELIST,
 * _STRIP or _FAN, which the engine draws them as (v9x_vp_fetch_draw).
 */
typedef struct v9x_d3d_fetch9 {
    const v9x_u8 *vertices;
    DWORD vertex_bytes;
    DWORD vertex_count;
    const v9x_u16 *indices;
    DWORD index_count;
    V9X_VP_WIDE9_PLAN plan;
    DWORD primitive;
    /* Nonzero: z outside [0, 1] is cut (D3DRS_CLIPPING, the core's
     * v9x_d3d_depth_clipped), which the engine does: GCN on the GPU,
     * Haswell with d3d_cut.h, which says why. */
    DWORD z_clip;
    /*
     * APPENDED: resident buffers (d3d_vbres.c), as V9X_D3D_VS9's. Nonzero
     * resident: the vertices from vertex_offset in the engine's span,
     * records of them readable there; vertices and vertex_bytes unused.
     * With index_count, the indices from index_offset in the span, not
     * rebased, 32-bit when index_32; indices unused, vertex_count 1.
     */
    DWORD resident;
    DWORD vertex_offset;
    DWORD records;
    DWORD index_offset;
    DWORD index_32;
    /* APPENDED 2026-12-29: V9X_R3D_CULL_*, the engine's to apply. */
    DWORD cull;
} V9X_D3D_FETCH9;
/* Set by draw_vs11 and draw_vs11_shader9 as they decline (-1) or fail
 * (0), for V9XPS.LOG's vs-why (2026-12-22): draw_vs11_shader9's 1 the
 * declaration's elements, 2 the size, 3 the target or a texture, 4 the
 * vertex kernel, 5 the pixel kernel, 6 no slot, 50-53 its arguments and
 * 80 up its failures; and each return of d3d_hsw.c's draw_tnl_fvf (10
 * up, failures 60 up), draw_vs11 (30 up) and draw_shader_tnl (40 up), in
 * the order they stand. */
extern DWORD v9x_d3d_vs_decline;

#define V9X_D3D_VB_LOCK    1ul
#define V9X_D3D_VB_DESTROY 2ul

/* The engine for the chip this HAL was handed, or null when it has none. */
const V9X_D3D_ENGINE_OPS *v9x_d3d_engine(void);

/* Resident vertex and index buffers (d3d_vbres.c says what each does;
 * the callbacks' half is in ddhal_internal.h). */
int v9x_d3d_buffers_in_place(void);
DWORD v9x_d3d_vbres_id(const V9X_DD_SURFACE_LCL *surface);
void v9x_d3d_vbres_call(void);
const BYTE *v9x_d3d_vbres_memory(DWORD id, DWORD *offset, DWORD *bytes);
const BYTE *v9x_d3d_vbres_read(DWORD id, DWORD *bytes);
void v9x_d3d_vbres_cpu_read(DWORD id);
void v9x_d3d_vbres_shader_read(DWORD id);
void v9x_d3d_vbres_moves(DWORD *to_cached, DWORD *to_span, DWORD *made,
                         DWORD *failed);
DWORD v9x_d3d_vbres_stamp(void);
void v9x_d3d_vbres_used(DWORD id, DWORD stamp);
BYTE *v9x_d3d_vbres_write(DWORD id, DWORD *bytes);
void v9x_d3d_vbres_counts(DWORD *created, DWORD *refused, DWORD *renamed,
                          DWORD *waited, DWORD *locked);

/*
 * Bytes per depth-buffer pixel for this chip, or zero when it has no D3D
 * engine and therefore no depth buffers.
 *
 * For ddhal_core.c's DDBLT_DEPTHFILL, which has to know how wide a depth
 * pixel is to fill one and is a chip-neutral file. The number belongs to the
 * engine - depth_bits_per_pixel in the limits above - and this is how the 2D
 * side asks for it rather than writing a literal 2. That exact literal, in
 * that exact file, is what the comment on depth_bits_per_pixel is about: a
 * ViRGE fact in chip-neutral code that check-tree cannot catch, because the
 * rule it enforces forbids chip *names* and a bare constant has none.
 */
DWORD v9x_d3d_depth_bytes_per_pixel(const V9X_DD_SURFACE_LCL *surface);
/* The same question for a depth surface not yet made, from the pixel
 * format CanCreateSurface was given: 0 when the engine would refuse it. */
DWORD v9x_d3d_depth_format_bytes(const V9X_DDPIXELFORMAT *format);

/*
 * Engine-placed surfaces, in d3d_place.c, for an engine's create_surface and
 * destroy_surface. v9x_d3d_place_block gives every surface of the list its
 * memory from one DirectDraw heap block aligned to `align`, at `pitch`, and
 * returns zero or a reason below having placed nothing;
 * v9x_d3d_place_release frees such a block when its first surface goes and
 * ignores any other surface. The reason values are the ones Gen3 has always
 * counted in mip_tree_declined_last.
 */
#define V9X_D3D_PLACE_EXPORT 3ul    /* DDRAW.DLL lacks the exports */
#define V9X_D3D_PLACE_ALLOC  4ul    /* the heap had no room        */
#define V9X_D3D_PLACE_BOUNDS 5ul    /* the block is outside VRAM   */

/* Look DirectDraw's allocator entries up now, if they have not been: 1 when
 * they are known. */
int v9x_d3d_place_prepare(void);
DWORD v9x_d3d_place_block(V9X_DDHAL_CREATESURFACEDATA *data, DWORD align,
                          DWORD pitch, DWORD rows, const v9x_u32 *offsets,
                          DWORD *base_out);
/* As v9x_d3d_place_block, in the texture pool whatever the surface (Gen3's
 * Z buffer when stolen memory is full); V9X_D3D_PLACE_ALLOC with none. */
DWORD v9x_d3d_place_block_pool(V9X_DDHAL_CREATESURFACEDATA *data,
                               DWORD align, DWORD pitch, DWORD rows,
                               const v9x_u32 *offsets, DWORD *base_out);
/* Whether stolen memory (DirectDraw's heap 0) has room for a block, and the
 * largest one heap 0 or 1 (the pool) can still give, in bytes. */
int v9x_d3d_place_room(DWORD lpDD, DWORD row_bytes, DWORD rows);
DWORD v9x_d3d_place_largest(DWORD lpDD, int heap);
/* As v9x_d3d_place_block, for surfaces of different pitches in one block of
 * `bytes`: surface n at offsets[n] with pitch pitches[n]. */
DWORD v9x_d3d_place_chain(V9X_DDHAL_CREATESURFACEDATA *data, DWORD align,
                          DWORD bytes, const v9x_u32 *offsets,
                          const v9x_u32 *pitches, DWORD *base_out);
/* Each surface in a block of its own: surface n at pitch pitches[n] for
 * rows[n] rows, for an engine that addresses every level separately. */
DWORD v9x_d3d_place_each(V9X_DDHAL_CREATESURFACEDATA *data, DWORD align,
                         const v9x_u32 *pitches, const v9x_u32 *rows);
int v9x_d3d_place_release(V9X_DDHAL_DESTROYSURFACEDATA *data, DWORD align);
/*
 * A primary flip chain's back buffers, each in a block of its own aligned
 * to `align`, at the display pitch; the primary is left where DirectDraw
 * put it. For a display controller that drops the low bits of a flip
 * address. Zero, or a reason above having placed nothing (the heap then
 * places the chain as before). v9x_d3d_place_flip_release frees a block by
 * the surface's address, whichever surface of the chain holds it after
 * the flips; v9x_d3d_place_flip_forget (ddhal_internal.h) drops every
 * record when a mode change rebuilds DirectDraw's heap.
 */
DWORD v9x_d3d_place_flip_chain(V9X_DDHAL_CREATESURFACEDATA *data,
                               DWORD align);
int v9x_d3d_place_flip_release(V9X_DDHAL_DESTROYSURFACEDATA *data);

/* The ViRGE S3D engine, in d3d_virge.c. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_virge;

/* The CPU rasterizer, in d3d_soft.c. Selected by capability rather than by
 * chip: it serves whatever silicon it is given, including none. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_soft;

/*
 * The Intel Gen3 engine, in d3d_i9xx.c. Wired and NOT READY: it publishes no
 * caps and refuses every draw, because there is no 32-bit ring submission path
 * and because sustained 3D work is outside the errata authorisation. See that
 * file's header.
 */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_i9xx;

/* ATI Rage Mobility-M (Mach64LM), in d3d_mach64.c. Dormant until an ATI
 * engine descriptor stamps V9X_DD_ENGINE_TYPE_ATI_MACH64. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_mach64;
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_rage2;

/* SiS 6326, in d3d_sis6326.c. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_sis6326;

/* Matrox MGA-2164W, in d3d_mga.c, and the Mystique's Z16-only table. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_mga;
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_mga16;

/* AMD Evergreen (Cedar), in d3d_eg.c, through the CP (engines\eg_cp.c). */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_eg;
/* Trinity's: the same engine with one texture stage. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_eg_trinity;
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_vi;
/* The Oland's: the same engine with two texture stages. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_vi_oland;
/* The Carrizo's: the Oland's DirectX 9 set on GFX8, a piece at a time
 * (docs\plans\ati-carrizo-dx9-3dmark03.md). */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_vi_carrizo;
/* The Cezanne's: the Oland's DirectX 9 set on GFX9, less DXT, cubes,
 * volumes and indexed draws (Phase 5b of docs\plans\
 * ati-cezanne-gfx9-3d.md). */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_vi_gfx9;

/* 3dfx VSA-100, in d3d_tdfx.c. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_tdfx;

/* Intel Gen7.5 (Haswell), in d3d_hsw.c. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_hsw;
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_hsw_ivb;
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_hsw_snb;

/* Intel Gen4 (GM965), in d3d_g4.c. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_g4;

/* ATI Rage 128, through the CCE, in d3d_r128.c. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_r128;

/* NVIDIA RIVA 128, its D3D object, in d3d_nv3.c. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_nv3;

/* ATI Radeon X1200 IGP (RS690), by register writes, in d3d_rs690.c. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_rs690;
/* The same on the X600 (RV380), with its own surface alignment. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_rs690_x600;
/* The same on the X1300 (RV515), under limits of Z16 and one stage. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_rs690_x1300;
/* d3d/d3d_r6.c: the HD 2600 XT's (RV630) shader core through the CP. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_r6;
/* d3d/d3d_nv50.c: the GT218's Tesla 3D engine on its 2D channel. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_nv50;
/* d3d/d3d_ga102.c: the RTX 3080's Ampere 3D class on its own channel. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_ga102;
/* d3d/d3d_gf108.c: the same source for the GT 630's Fermi class. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_gf108;
/* d3d/d3d_rv280.c: the Radeon 9250's R200 3D engine, by register writes. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_rv280;
/* d3d/d3d_nv34.c: the FX 5200's Rankine 3D engine on its 2D channel. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_nv34;
/* d3d/d3d_svga.c: VMware's SVGA3D, on guest-backed copies. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_svga;


/*
 * The core services an engine may use.
 *
 * Exactly one, and it exists because the texture handle table is core state
 * while what makes a texture usable is an engine question: the engine asks
 * the core which surface the context has bound, then judges it.
 */
V9X_DD_SURFACE_LCL *v9x_d3d_context_texture_surface(
    const V9X_D3D_CONTEXT *context);

/* DrawPrimitives2 calls so far: the runtime's vertex buffers do not
 * change inside one (v9x_d3d_hsw_vcopy). */
extern DWORD v9x_d3d_dp2_serial;

#endif
