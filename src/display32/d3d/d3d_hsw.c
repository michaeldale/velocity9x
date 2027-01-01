/*
 * Intel Gen7.5 (Haswell) Direct3D engine.
 *
 * Phase F2a of docs\plans\intel-haswell-direct3d.md. Every command and state
 * word comes from the host-tested builders in src\chipsets\intel\hsw_3d.c
 * and every pixel shader from the generator in hsw_eu.c; the batches are
 * the ones Phases C to F1a drew pixel-exact on the i5-4570
 * (docs\decisions\2026-10-17-haswell-phase-*). This file resolves surfaces,
 * maps the neutral draw onto that state, and submits.
 *
 * The render ring was opened by the mini-VDD at reserve + 2000h beside the
 * blitter's, under the forcewake it holds (HSW_ENGINE_OPEN). The first
 * process to find the status page without the render-initialised mark runs
 * the initialising batch Phase C measured.
 *
 * Pipelined (docs\plans\intel-haswell-pipelined-submission.md, Phase 3):
 * the reserve's per-draw state, batch and vertex areas are two slots, and
 * the next sequence's low bit picks one (hsw_pipe.c). A draw waits until
 * the batch that last used its slot is stored back - at most one batch is
 * left running - fills the slot, submits, and returns without waiting for
 * its own store, so the CPU builds the next draw while the GPU runs this
 * one. Before 2026-10-20 every draw waited for its store, and the 4570 spent
 * 75 us of each 158 us batch doing so
 * (docs\decisions\2026-10-20-haswell-pipelined-phase0-wait-split.md).
 *
 * What used to rely on the RCS being idle now waits for it instead: the
 * blitter's idle test covers both rings (eng_hsw.c), and Flip, Lock, Blt
 * and every drain go through it. Three things stay synchronous: a draw made
 * while GDI may be drawing on the screen (the 16-bit driver writes GDI and
 * the cursor with no hook this DLL sees; ddhal_core.c tracks exclusive mode
 * and FlipToGDISurface), the depth fill, and the initialising batch.
 *
 * No state lives in this DLL across draws: it is mapped into every Direct3D
 * process, and every batch carries all of its state. The sequence, and so
 * the slot, is the status page's, shared by every process; HAL callbacks
 * run under the Win16 lock, one at a time.
 *
 * Depth is F2b's: D16_UNORM Z buffers, which Gen7 always reads Y-tiled, so
 * this file places them in whole tiles and fills them by drawing - a
 * depth-only quad with colour writes masked, the shape the 4570 measured
 * (docs\decisions\2026-10-17-haswell-phase-f2b-depth.md). A Lock of a Z
 * buffer returns the tiled bytes; detiling is not done.
 */
#include "d3d_internal.h"
#include "d3d_hsw_map.h"
#include "d3d_state.h"
#include "d3d_caps9.h"
#include "d3d_cut.h"
#include "velocity9x/intel_hsw.h"
#include "velocity9x/intel_hsw_3d.h"
#include "velocity9x/intel_hsw_eu.h"
#include "velocity9x/intel_hsw_fetch.h"
#include "velocity9x/intel_hsw_pipe.h"
#include "velocity9x/intel_hsw_ps11.h"
#include "velocity9x/intel_hsw_ps20.h"
#include "velocity9x/intel_hsw_vs.h"
#include "velocity9x/intel_hsw_vs11.h"
#include "velocity9x/intel_hsw_wa.h"
#include "velocity9x/intel_snb_3d.h"
#include "velocity9x/intel_gma.h"
#include "r3d/r3d_cull.h"

/* Graphics addresses inside the reserve (velocity9x\intel_hsw.h), which the
 * 16-bit side places once a boot and publishes in the engine block. */
#define V9X_D3D_HSW_GFX(offset) (v9x_hal->engine.reserve_offset + (offset))
#define V9X_D3D_HSW_RCS_RING    V9X_D3D_HSW_GFX(V9X_INTEL_HSW_RCS_RING_OFF)
#define V9X_D3D_HSW_STATUS_GFX  V9X_D3D_HSW_GFX(V9X_INTEL_HSW_RING_BYTES)
/* The batch's own PIPE_CONTROL breadcrumb, a qword after the sequences. */
#define V9X_D3D_HSW_CRUMB_GFX   (V9X_D3D_HSW_STATUS_GFX + 0x30ul)

/* Each draw writes its surfaces, sampler, blend and CC state at E's
 * offsets (intel_hsw_3d.h); the border colour E's sampler names is the
 * zeroed run after the CC state. */
#define V9X_D3D_HSW_BORDER_BYTES 0x40ul
#define V9X_D3D_HSW_TEXTURE_OFF  V9X_HSW_SHADE_TEX_SURFACE(0)

/* Each draw's DEPTH_STENCIL_STATE, in the slot E's layout gave the first. */
#define V9X_D3D_HSW_DS_OFF V9X_HSW_SHADE_DS_ALWAYS

/* A Y tile is 128 bytes by 32 rows in 4 KB (Vol 1c), and the depth buffer
 * is always Y-tiled on Gen7 (Vol 2b 3DSTATE_DEPTH_BUFFER Tiled Surface):
 * a Z buffer's pitch, rows and base are whole tiles. */
#define V9X_D3D_HSW_TILE_PITCH 128ul
#define V9X_D3D_HSW_TILE_ROWS  32ul
#define V9X_D3D_HSW_TILE_BYTES 4096ul

/* A depth fill is two triangles. */
#define V9X_D3D_HSW_FILL_VERTICES 6ul

/* A slot's vertex area holds this many triangles of 96 bytes (682). */
#define V9X_D3D_HSW_MAX_TRIANGLES \
    (V9X_HSW_PIPE_VERTEX_BYTES / (3ul * V9X_HSW_TL_VERTEX_BYTES))
/* And this many of 120, with unit 1's coordinates after each vertex (546). */
#define V9X_D3D_HSW_MAX_TRIANGLES2 \
    (V9X_HSW_PIPE_VERTEX_BYTES / (3ul * V9X_HSW_TL2_VERTEX_BYTES))
/*
 * The core's batch bound (batch_triangles): one slot's piece of
 * one-unit triangles, which stops while a whole fan still fits (677),
 * held to the core's V9X_D3D_BATCH_MAX (512): past it the core falls back
 * to its default of 64. With that default, a batch's fixed cost - a full
 * state write, its flushes and the slot wait - came at least every 64
 * triangles. A two-unit draw of this many still goes as two
 * pieces, as any draw past a slot always has.
 */
#define V9X_D3D_HSW_SLOT_TRIANGLES \
    (V9X_D3D_HSW_MAX_TRIANGLES - V9X_R3D_MAX_FAN_TRIANGLES + 1ul)
#define V9X_D3D_HSW_BATCH_TRIANGLES \
    (V9X_D3D_HSW_SLOT_TRIANGLES > (DWORD)V9X_D3D_BATCH_MAX ? \
         (DWORD)V9X_D3D_BATCH_MAX : V9X_D3D_HSW_SLOT_TRIANGLES)

/* Ring submission: MI_BATCH_BUFFER_START and the sequence store. */
#define V9X_D3D_HSW_SUBMIT_DWORDS 6ul

/* Status reads at about a microsecond, as the blitter's (eng_hsw.c). */
#define V9X_D3D_HSW_SPINS 0x00400000ul

/* The framebuffer is at aperture offset 0, as eng_hsw.c has it. */
#define V9X_D3D_HSW_APERTURE_MASK 0x0ffffffful

/* Fault-trace tag: "HSW3". */
#define V9X_D3D_HSW_FAULT_TAG 0x48535733ul

/* Refusal reasons, in the shared policy counters (V9XTRACE M64PolicyNN). */
#define V9X_D3D_HSW_REFUSE_NONE      0ul
#define V9X_D3D_HSW_REFUSE_TARGET    1ul
#define V9X_D3D_HSW_REFUSE_DEPTH     2ul
#define V9X_D3D_HSW_REFUSE_TEXTURE   3ul
#define V9X_D3D_HSW_REFUSE_TEXOP     4ul
#define V9X_D3D_HSW_REFUSE_BLEND     5ul
#define V9X_D3D_HSW_REFUSE_ADDRESS   6ul
#define V9X_D3D_HSW_REFUSE_KEY       7ul
#define V9X_D3D_HSW_REFUSE_ALPHA     8ul
/* After the mapping (9 and 10 are d3d_hsw_map.h's): the draw was expressible
 * but did not reach the engine. Counted in the same table so a capture names
 * the site; a tester's 3DMark 2001 SE run refused 4,863 batches with every
 * mapping reason at 0 (docs\issues\2026-10-20-haswell-3dmark2001se-
 * artifacts-field.md). */
#define V9X_D3D_HSW_REFUSE_NOT_READY 11ul  /* engine not ready or quarantined */
#define V9X_D3D_HSW_REFUSE_IDLE      12ul  /* blitter or render wait before
                                              the state write              */
#define V9X_D3D_HSW_REFUSE_STATE     13ul  /* a state block would not encode */
#define V9X_D3D_HSW_REFUSE_PIECE     14ul  /* render wait between pieces    */
#define V9X_D3D_HSW_REFUSE_WORKLOAD  15ul  /* the batch would not build     */
#define V9X_D3D_HSW_REFUSE_SUBMIT    16ul  /* the ring submission failed    */
/* Reason 13 split by the block that would not encode, after 3DMark 2001 SE
 * on the 4570 refused 5,203 batches as 13 (2026-10-20); 13 is now the
 * kernel alone. The last texture refused is recorded in the Matrox texture
 * fields, which this engine otherwise leaves at zero (V9XTRACE
 * MgaTexRefusedLast*): Bits the surface format, Size width << 16 | height,
 * Pitch, VidMem the graphics address, Flags unit << 12 | step << 8 |
 * levels with step 1 the surface, 2 the mips, 3 the sampler, and Alpha
 * mip << 16 | mag << 8 | min filter. */
#define V9X_D3D_HSW_REFUSE_TARGET_STATE  17ul  /* target RENDER_SURFACE_STATE */
#define V9X_D3D_HSW_REFUSE_TEXTURE_STATE 18ul  /* a texture's surface, mips or
                                                  sampler state          */
#define V9X_D3D_HSW_REFUSE_COLOUR_STATE  19ul  /* blend, CC or depth state  */

/* SAMPLER_STATE DW3 CLAMP for all three axes (Vol 2a/2d), a cube's; every
 * other texture's DW3 is v9x_d3d_hsw_sampler_dw3's (d3d_hsw_map.c). */
#define V9X_D3D_HSW_TC_CLAMP  ((2ul << 6) | (2ul << 3) | 2ul)

static const V9X_D3D_ENGINE_LIMITS v9x_d3d_hsw_limits = {
    16ul,           /* target_bits_per_pixel */
    16384ul,        /* target_pitch_max */
    4ul,            /* target_pitch_align */
    4096ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    /* 4096 a side, 13 levels (H5f3b); Ivy Bridge and Sandy Bridge keep
     * 2048 (v9x_d3d_hsw_texture_side_max). */
    4096ul,         /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel: D16_UNORM */
    16ul,           /* texture_align */
    /* The CLIP stage is off, and the core does not clip either: the
     * engine draws inside its guard band and clips only what Vol 7's 8K
     * span rule requires (v9x_d3d_hsw_guard). */
    0ul,            /* clip_in_core */
    /* 3DSTATE_DEPTH_BUFFER carries the Z buffer's own pitch, whole tiles
     * wider than its row. */
    1ul,            /* depth_pitch_own */
    0ul,            /* depth_fill_shift */
    2ul,            /* texture_units: step 4, render interface only */
    /* 3DSTATE_MULTISAMPLE Pixel Location is the pixel centre (Vol 2b), and
     * Phase D's coverage matched a reference sampling at x + 0.5. */
    1ul,            /* pixel_centre_half */
    1ul,            /* depth_tiled: Y tiles */
    /* XRGB8888 on a 32 bpp desktop as B8G8R8A8 with alpha writes off
     * (v9x_d3d_hsw_target); the pitch bound is the 16 bpp one. */
    16384ul,        /* target_pitch_max_xrgb8888 */
    /* A 32-bit Z buffer as D24_UNORM_X8_UINT, Y-tiled like D16
     * (v9x_d3d_hsw_depth_format). */
    24ul,           /* depth32_bits */
    /* The draw applies the half-pixel move as it copies each vertex
     * (draw->centre_offset), so the core does not stage every triangle to
     * make it; possible since the core stopped clipping for this engine. */
    1ul,            /* centre_in_engine */
    /* Two Direct3D texture stages in one pass, on the two samplers the
     * render interface already drew with: every pairing the core makes of
     * stages 0 and 1 (d3d_state.c) as a kernel (v9x_d3d_hsw_two_unit_stages),
     * a kernel that will not fit declined by accepts. */
    2ul,            /* texture_stages */
    /* DDI 6 programs are told of the guard band: V9XD32 T10, 3DMark 2000
     * and Half-Life ran on the 4570 with it (boots 81-82). */
    1ul,            /* guard_band_ddi6 */
    /* DXT1/3/5 as BC1-3, placed in block trees (v9x_d3d_hsw_tree). */
    1ul,            /* dxt_textures */
    /* 2 C Ct, a general combine (V9X_HSW_PS_OP_MODULATE2X). */
    V9X_D3D_MODULATE2X_ONE | V9X_D3D_MODULATE2X_TWO, /* modulate2x */
    /* R5G5_SNORM_B6_UNORM reads as du, dv, luminance (the 4570, boot
     * 261, FfBemL6); X8B8_UNORM_G8R8_SNORM came back wrong in every
     * pixel there and is not published. Ivy Bridge, below, has run
     * neither and publishes neither. */
    V9X_D3D_BUMP_LUM_L6V5U5,    /* bump_luminance */
    V9X_D3D_HSW_BATCH_TRIANGLES, /* batch_triangles: a slot's piece */
    /* DrawPrimitives2 indexed lists whole, in pieces past a slot
     * (v9x_d3d_hsw_draw_indexed), two units with their pairs. */
    8192ul,                     /* indexed_pool_vertices: V9X_D3D_HSW_POOL_MAX */
    1ul,                        /* indexed_two_units */
    /* D24S8 as a Z24X8 with its own W-tiled plane (H5f4,
     * v9x_d3d_hsw_stencil_offset); Ivy Bridge too since 2026-12-27; Sandy
     * Bridge stops short of this field and keeps none. */
    8ul,                        /* stencil_bits */
    /* H5f of docs\plans\haswell-ps20-ps30-pixel-shaders.md, as each part
     * is drawn and its V9XD9 row passes on the 4570: blending (H5f1),
     * depth and LOD bias (H5f2), addressing, border and anisotropy
     * (H5f3), 4096 sides, 8192 repeats and projection (H5f3b), sized
     * points, sprites and the TL depth cut, which the core draws (H5f6),
     * volumes (H5f5), two-sided stencil (H5f4); with every one drawn,
     * ps_3_0 (H5a-H5e3) and so PixelShaderVersion 3.0 (H5f7). */
    V9X_D3D_DX9_PS30_LIST,      /* dx9_features */
    /* An A8R8G8B8 target keeps its alpha writes and DESTALPHA reads them
     * (v9x_d3d_hsw_target, v9x_d3d_hsw_blend): framebuffer alpha, without
     * which 3DMark03 runs no game test. */
    1ul,                        /* alpha_targets */
    /* L16 as L16_UNORM (v9x_d3d_hsw_luminance_format), 3DMark03's volume
     * format. */
    1ul,                        /* luminance16 */
    0ul,                        /* depth32_shift: depth in the low bits */
    /* A decal stage as the general combine INPUT x its alpha op
     * (V9X_HSW_PS_OP_INPUT). */
    1ul,                        /* color_input */
    0ul,                        /* specular_fog_program */
    0ul,                        /* cube_textures_off */
    0ul,                        /* pool_targets: targets in stolen memory */
    0ul,                        /* flip_waits_itself */
    /* The six float formats (v9x_d3d_hsw_float_format), each channel a
     * format lacks read 1 through the channel selects (surface_2d). */
    1ul,                        /* float_textures */
    /* And as targets (v9x_d3d_hsw_target), drawn in their own rows: the
     * X-tiled shadow is for 16- and 32-bit targets. */
    1ul                         /* float_targets */
};

/*
 * Ivy Bridge: Haswell's limits without modulate2x and the bump luminance.
 * It had one texture stage from 2026-11-06: with two, 3DMark 2000's Game 1
 * stopped the HD 4000 mobile within a minute, twice (W9QI75E0, boots 5
 * and 9-12: docs\issues\2026-11-05-ivb-mobile-hang-in-3dmark2000-
 * game1.md), cause not found. Two again from 2026-12-05, with DDI 8: DDI 8
 * tells an application four blend stages wherever shaders run, and with
 * one the core dropped stage 1 (V9XD32 T19's FfBem, FfBem3, FfSpec2 and
 * FfTwo on the HD 2500, M-KCC008 boot 65; Sandy Bridge's boot 67 before
 * it). Gen7's render workarounds went in since the hang (b08bc3bd), which
 * may or may not have been its cause. The draw code reads
 * v9x_d3d_hsw_limits for the rest, which this table must keep equal to it.
 */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_ivb_limits = {
    16ul,           /* target_bits_per_pixel */
    16384ul,        /* target_pitch_max */
    4ul,            /* target_pitch_align */
    4096ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    4096ul,         /* texture_size_max: Haswell's, for ps_3_0 */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel: D16_UNORM */
    16ul,           /* texture_align */
    0ul,            /* clip_in_core */
    1ul,            /* depth_pitch_own */
    0ul,            /* depth_fill_shift */
    2ul,            /* texture_units: step 4, render interface only */
    1ul,            /* pixel_centre_half */
    1ul,            /* depth_tiled: Y tiles */
    16384ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits */
    1ul,            /* centre_in_engine */
    2ul,            /* texture_stages: one 2026-11-06 to 2026-12-05 */
    1ul,            /* guard_band_ddi6: measured on W9QI75E0, boot 12 */
    1ul,            /* dxt_textures */
    /*
     * modulate2x: none. Haswell's kernels have the op, but no Ivy Bridge
     * has run it - both HD 4000 machines were offline for the 0.50.0
     * checks - and Gen7 has hung on a stage pairing nobody has found
     * (docs\issues\2026-11-05-ivb-mobile-hang-in-3dmark2000-game1.md).
     * So a doubled stage is drawn as in 0.49.0 until one has.
     */
    0ul,
    0ul,                        /* bump_luminance: none, as above */
    /* The same draw code and slots as Haswell's; no Ivy Bridge has run
     * these three. With two stages it may ask for indexed_two_units. */
    V9X_D3D_HSW_BATCH_TRIANGLES, /* batch_triangles */
    8192ul,                     /* indexed_pool_vertices */
    1ul,                        /* indexed_two_units */
    /* D24S8 with its W-tiled plane as Haswell's (2026-12-27), the stencil
     * buffer packet without Haswell's enable bit (hsw_3d.c). */
    8ul,                        /* stencil_bits */
    /* Haswell's DirectX 9 since 2026-12-27: the same kernels, texkill
     * through the write's header (v9x_intel_hsw_ps20_set_ivb). */
    V9X_D3D_DX9_PS30_LIST,      /* dx9_features */
    /*
     * Haswell's A8R8G8B8 target, which this draw code keeps the alpha of
     * (v9x_d3d_hsw_target, v9x_d3d_hsw_blend). Without it DirectX 8 and
     * 9 refuse every A8R8G8B8 render target and render-target texture on
     * the 32-bit desktop: Madagascar's 512x512 camera texture failed to
     * create and the game dereferenced the null raster (GitHub issue 50,
     * M-KCC008's HD 2500, D3D8FMT 2026-12-14).
     */
    1ul,                        /* alpha_targets */
    1ul,                        /* luminance16: L16_UNORM, as Haswell */
    0ul,                        /* depth32_shift */
    /* Haswell's decal stage, the same kernels: Madagascar's footprints
     * are drawn so on the HD 2500 (GitHub issue 50). */
    1ul,                        /* color_input */
    0ul,                        /* specular_fog_program */
    0ul,                        /* cube_textures_off */
    0ul,                        /* pool_targets */
    0ul,                        /* flip_waits_itself: Haswell's */
    /* Haswell's float textures and targets (2026-12-28), the four-channel
     * ones alone: Gen7 has no channel selects (hsw_3d.c's surface_2d), so
     * R16F's green would read 0, not Direct3D 9's 1. */
    1ul,                        /* float_textures */
    1ul,                        /* float_targets */
    1ul                         /* float_four_channel */
};

/*
 * Sandy Bridge: Ivy Bridge's limits with the Gen6 builders behind the
 * same draw code (docs\plans\intel-sandybridge-direct3d.md), DXT, which
 * DDI 8 offers (Gen6's BC trees pad to an even block row,
 * v9x_intel_snb_miptree_bc), and two texture stages. DDI 8 comes with
 * CAP_D3D_DDI8, which hsw_hw16.c stamps on Sandy Bridge for its pixel
 * shaders, and DDI 8 tells an application four blend stages wherever
 * shaders run: with one stage here the core dropped stage 1, and V9XD32
 * T19's two-stage rows (FfSpec2, FfTwo, FfBem, FfBem3) drew stage 0 alone
 * while ValidateDevice passed them (boot 67). Ivy Bridge had one then because
 * two stopped an HD 4000 in 3DMark 2000 (Gen7, cause not found); the
 * Gen6 kernels had drawn two units through the ICD in Quake 3 first.
 */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_snb_limits = {
    16ul,           /* target_bits_per_pixel */
    16384ul,        /* target_pitch_max */
    4ul,            /* target_pitch_align */
    4096ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    2048ul,         /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel: D16_UNORM */
    16ul,           /* texture_align */
    0ul,            /* clip_in_core */
    1ul,            /* depth_pitch_own */
    0ul,            /* depth_fill_shift */
    2ul,            /* texture_units */
    1ul,            /* pixel_centre_half */
    1ul,            /* depth_tiled: Y tiles */
    16384ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits */
    1ul,            /* centre_in_engine */
    2ul,            /* texture_stages: the difference from Ivy Bridge */
    1ul,            /* guard_band_ddi6 */
    1ul,            /* dxt_textures */
    0ul,            /* modulate2x */
    0ul,            /* bump_luminance */
    V9X_D3D_HSW_BATCH_TRIANGLES, /* batch_triangles */
    8192ul,                     /* indexed_pool_vertices */
    1ul                         /* indexed_two_units */
};

/* One texture unit as the sampler reads it. */
typedef struct v9x_d3d_hsw_texture {
    struct v9x_hsw_sampler sampler;
    v9x_u16 format;
    v9x_u32 address;
    v9x_u16 width;
    v9x_u16 height;
    v9x_u32 pitch;
    /* Mip levels the sampler may read: 1, or a chain create_surface laid
     * out (v9x_d3d_hsw_mip_levels), or a cube's. */
    v9x_u8 levels;
    /* A cube create_surface placed (v9x_d3d_hsw_cube_at), which only a
     * pixel shader samples; width is its side. */
    v9x_u8 cube;
    /* D3DTSS_BORDERCOLOR, a D3DCOLOR (H5f3): written where the sampler's
     * border pointer names on Haswell and Ivy Bridge. */
    v9x_u32 border;
    /* A volume create_surface placed (v9x_d3d_hsw_volume_at), which only
     * a 2.0-3.0 shader samples, and its slices (H5f5). */
    v9x_u8 volume;
    v9x_u16 depth;
} V9X_D3D_HSW_TEXTURE;

/* What the mapping makes of a draw. */
typedef struct v9x_d3d_hsw_state {
    struct v9x_hsw_ps_desc desc;
    struct v9x_hsw_blend blend;
    /* D3DRS_BLENDFACTOR as COLOR_CALC_STATE's constant, float bits R G B A
     * (v9x_d3d_hsw_blend). */
    v9x_u32 blend_constant[4];
    v9x_u16 target_format;
    V9X_D3D_HSW_TEXTURE texture[2];
    v9x_u8 alpha_ref;
    /* Texture units sampled: 0, 1, or 2 for a render-interface draw with
     * texcoords1 (step 4). */
    int textured;
    int depth;
    v9x_u32 depth_address;
    v9x_u32 depth_pitch;
    v9x_u8 depth_function;
    v9x_u8 depth_write;
    /* D16_UNORM, or D24_UNORM_X8 for a 32-bit Z buffer
     * (v9x_d3d_hsw_depth_format). */
    v9x_u8 depth_format;
    /* D3DRS_DEPTHBIAS and SLOPESCALEDEPTHBIAS as 3DSTATE_SF's offset, float
     * bits, 0 and 0 for none (v9x_d3d_hsw_depth_offset). */
    v9x_u32 depth_offset_constant;
    v9x_u32 depth_offset_scale;
    /* H5f4: the stencil test (v9x_d3d_hsw_stencil), its reference, and a
     * D24S8's plane, graphics address and pitch; 0 for none. */
    struct v9x_hsw_stencil stencil;
    v9x_u8 stencil_ref;
    v9x_u32 stencil_address;
    v9x_u32 stencil_pitch;
    /* Render interface step 2: the drawing rectangle, inclusive, and
     * whether any pixel of the target is inside it. */
    v9x_u32 scissor[4];
    int scissor_empty;
} V9X_D3D_HSW_STATE;

/* Once per process: the ring was found where the mini-VDD put it. */
static int v9x_d3d_hsw_ring_checked = 0;
/* Set on a timeout; nothing is submitted again in this process. */
static int v9x_d3d_hsw_quarantined = 0;
/* Sandy Bridge (CAP_GEN6_SNB): the Gen6 builders (intel_snb_3d.h). Read
 * from the engine descriptor at each use rather than kept, because
 * accepts() can build a kernel before ready() has run. */
static int v9x_d3d_hsw_on_gen6(void)
{
    return v9x_hal != 0 &&
           (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN6_SNB) != 0ul;
}

/* The longest texture side this generation takes: Haswell's 4096 (H5f3b
 * of docs\plans\haswell-ps20-ps30-pixel-shaders.md, 13 levels), Ivy
 * Bridge's too since 2026-12-27 (the DirectX 9 runtime offers no HAL that
 * claims ps_3_0 under 4096), Sandy Bridge's 2048 as before, which no
 * machine of its has run past. Their limits tables hold it; the rest of
 * the draw code reads Haswell's. */
static DWORD v9x_d3d_hsw_texture_side_max(void)
{
    if (v9x_hal != 0 &&
        (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN6_SNB) != 0ul) {
        return v9x_d3d_snb_limits.texture_size_max;
    }
    if (v9x_hal != 0 &&
        (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN7_IVB) != 0ul) {
        return v9x_d3d_ivb_limits.texture_size_max;
    }
    return v9x_d3d_hsw_limits.texture_size_max;
}

/*
 * The builders that differ by generation, chosen here once so every call
 * site below stays as it was: a render or texture surface (6 dwords on
 * Gen6, 8 on Gen7, either fitting Gen7's slots), its mip count, a sampler
 * (Gen6's 12-dword border colour sits in the 64 bytes zeroed at
 * V9X_HSW_SHADE_BORDER_COLOR), the pixel kernel, and a draw batch, whose
 * Gen6 post-sync writes go to the Ivy Bridge workaround qword.
 */
static v9x_status v9x_d3d_hsw_surface(v9x_u32 *out, v9x_u16 format,
                                      v9x_u32 base, v9x_u16 width,
                                      v9x_u16 height, v9x_u32 pitch)
{
    if (v9x_d3d_hsw_on_gen6()) {
        return v9x_intel_snb_surface_2d(out, format, base, width, height,
                                        pitch);
    }
    return v9x_intel_hsw_surface_2d(out, format, base, width, height, pitch);
}

/* Haswell itself: not Sandy Bridge's or Ivy Bridge's rows of the engine. */
static int v9x_d3d_hsw_on_haswell(void)
{
    return v9x_hal != 0 && !v9x_d3d_hsw_on_gen6() &&
           (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN7_IVB) == 0ul;
}

/* Gen7 or Gen7.5: Haswell or Ivy Bridge, whose 3D pipelines take the
 * same builders (hsw_3d.c picks Ivy Bridge's fields and workarounds). */
static int v9x_d3d_hsw_on_gen7(void)
{
    return v9x_hal != 0 && !v9x_d3d_hsw_on_gen6();
}

static v9x_status v9x_d3d_hsw_surface(v9x_u32 *out, v9x_u16 format,
                                      v9x_u32 base, v9x_u16 width,
                                      v9x_u16 height, v9x_u32 pitch);
static DWORD v9x_d3d_hsw_vram(DWORD offset);
static int v9x_d3d_hsw_shadow_target(const V9X_R3D_DRAW *draw, DWORD *base,
                                     DWORD *pitch);

/*
 * State built in the DLL's own memory and copied to the slot whole: the
 * slot is write-combining memory, and the builders that set bits in a
 * state already written read it back, uncached - the target's surface
 * state alone four dwords a draw (2026-12-17).
 */
static void v9x_d3d_hsw_put_words(v9x_u32 *to, const v9x_u32 *from,
                                  DWORD count)
{
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        to[index] = from[index];
    }
}

/* A surface state's dwords: Sandy Bridge's six, the others' eight. */
static int v9x_d3d_hsw_on_gen6(void);
#define V9X_D3D_HSW_SURFACE_DWORDS (v9x_d3d_hsw_on_gen6() ? 6ul : 8ul)

static v9x_status v9x_d3d_hsw_target_surface_built(v9x_u32 *out,
                                                   const V9X_R3D_DRAW *draw,
                                                   v9x_u16 format);

/* The draw's render target: its tiled shadow where it has one (DW0 14
 * Tiled Surface, 13 Tile Walk 0 for X), else its own rows; and on
 * Haswell and Ivy Bridge the target's MOCS (0 unless measuring). */
static v9x_status v9x_d3d_hsw_target_surface(v9x_u32 *out,
                                             const V9X_R3D_DRAW *draw,
                                             v9x_u16 format)
{
    v9x_u32 built[8];
    v9x_status status = v9x_d3d_hsw_target_surface_built(built, draw,
                                                         format);

    if (status == V9X_STATUS_OK) {
        v9x_d3d_hsw_put_words(out, built, V9X_D3D_HSW_SURFACE_DWORDS);
    }
    return status;
}

static v9x_status v9x_d3d_hsw_target_surface_built(v9x_u32 *out,
                                                   const V9X_R3D_DRAW *draw,
                                                   v9x_u16 format)
{
    DWORD base = 0ul;
    DWORD pitch = 0ul;
    int tiled = v9x_d3d_hsw_shadow_target(draw, &base, &pitch);
    v9x_status status;

    status = v9x_d3d_hsw_surface(out, format,
                                 v9x_d3d_hsw_vram(tiled ? base :
                                                  draw->target.offset),
                                 (v9x_u16)draw->target.width,
                                 (v9x_u16)draw->target.height,
                                 tiled ? pitch : draw->target.pitch);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    if (!v9x_d3d_hsw_on_gen6()) {
        v9x_intel_hsw_surface_rt_mocs(out);
    }
    if (tiled) {
        out[0] |= (v9x_u32)0x00004000ul;
        /* The shadow write-back in the LLC (MOCS LLC/eLLC 2:1 = 2): only
         * the render engine and the blitter reach it, never the display or
         * the CPU, and the blitter's copies out of it, after a drain, read
         * what the render engine left there (2026-12-17, 3DMark 2001 SE
         * frames grabbed from the copy target whole). A target the display
         * or the CPU may read keeps its PTE's uncached. */
        out[5] |= (v9x_u32)0x4ul << 16;
        /* Measuring only, scrambles the picture: the shadow walked as Y
         * tiles, which the blitter's copies do not read as such. */
        if ((v9x_hal->hsw_flush_omit & V9X_HSW_RT_TILE_Y) != 0ul) {
            out[0] |= (v9x_u32)0x00002000ul;
        }
    }
    return V9X_STATUS_OK;
}

static v9x_status v9x_d3d_hsw_surface_levels(v9x_u32 *out, v9x_u8 levels)
{
    if (v9x_d3d_hsw_on_gen6()) {
        return v9x_intel_snb_surface_mips(out, levels);
    }
    return v9x_intel_hsw_surface_mips(out, levels);
}

static v9x_status v9x_d3d_hsw_sampler_state(
    v9x_u32 *out, const struct v9x_hsw_sampler *sampler)
{
    if (v9x_d3d_hsw_on_gen6()) {
        return v9x_intel_snb_sampler(out, sampler);
    }
    return v9x_intel_hsw_sampler(out, sampler);
}

static v9x_status v9x_d3d_hsw_kernel_build(v9x_u32 *out, v9x_u32 capacity,
                                           const struct v9x_hsw_ps_desc *desc,
                                           v9x_u32 *used)
{
    if (v9x_d3d_hsw_on_gen6()) {
        return v9x_intel_snb_ps_kernel_build(out, capacity, desc, used);
    }
    return v9x_intel_hsw_ps_kernel_build(out, capacity, desc, used);
}

#define V9X_D3D_HSW_SNB_SCRATCH_GFX \
    (V9X_D3D_HSW_STATUS_GFX + V9X_INTEL_HSW_STATUS_IVB_WA * 4ul)

static v9x_status v9x_d3d_hsw_workload(struct v9x_hsw_batch *batch,
                                       v9x_u32 state_base,
                                       v9x_u32 state_bytes,
                                       const struct v9x_hsw_draw *draw,
                                       v9x_u32 done_address,
                                       v9x_u32 done_value)
{
    if (v9x_d3d_hsw_on_gen6()) {
        return v9x_intel_snb_draw_workload(batch, state_base, state_bytes,
                                           draw,
                                           V9X_D3D_HSW_SNB_SCRATCH_GFX,
                                           done_address, done_value);
    }
    return v9x_intel_hsw_draw_workload(batch, state_base, state_bytes, draw,
                                       done_address, done_value);
}

/* The PS 1.1 builders. ps->constants is the push block's graphics
 * address; Gen6's CONSTANT_PS takes it as an offset from the dynamic
 * state base, which is state_base (intel_snb_3d.h). */
static v9x_status v9x_d3d_hsw_workload_ps11(struct v9x_hsw_batch *batch,
                                            v9x_u32 state_base,
                                            v9x_u32 state_bytes,
                                            const struct v9x_hsw_draw *draw,
                                            const struct v9x_hsw_ps11_draw *ps,
                                            v9x_u32 done_address,
                                            v9x_u32 done_value)
{
    struct v9x_hsw_ps11_draw relative;

    if (v9x_d3d_hsw_on_gen6()) {
        relative = *ps;
        relative.constants = ps->constants - state_base;
        return v9x_intel_snb_draw_workload_ps11(batch, state_base,
                                                state_bytes, draw, &relative,
                                                V9X_D3D_HSW_SNB_SCRATCH_GFX,
                                                done_address, done_value);
    }
    return v9x_intel_hsw_draw_workload_ps11(batch, state_base, state_bytes,
                                            draw, ps, done_address,
                                            done_value);
}

static v9x_status v9x_d3d_hsw_ps11_build(v9x_u32 *out, v9x_u32 capacity,
                                         const V9X_PS11_PROGRAM *program,
                                         const struct v9x_hsw_ps11_desc *desc,
                                         v9x_u32 *used)
{
    if (v9x_d3d_hsw_on_gen6()) {
        return v9x_intel_snb_ps11_build(out, capacity, program, desc, used);
    }
    /* Ivy Bridge (GEN7_IVB without GEN6_SNB): texkill by the header. */
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN7_IVB) != 0ul) {
        return v9x_intel_ivb_ps11_build(out, capacity, program, desc, used);
    }
    return v9x_intel_hsw_ps11_build(out, capacity, program, desc, used);
}

/* A cube's layout and surface: Gen6 spaces faces by 11 j, pads, and has no
 * LOD0 spacing (intel_snb_3d.h). bc: format is BC1-3, bytes a block's. */
static v9x_status v9x_d3d_hsw_cubetree(int bc, v9x_u16 side, v9x_u8 levels,
                                       v9x_u8 bytes,
                                       struct v9x_hsw_cubetree *tree)
{
    if (v9x_d3d_hsw_on_gen6()) {
        return bc ? v9x_intel_snb_cubetree_bc(side, levels, bytes, tree) :
                    v9x_intel_snb_cubetree(side, levels, bytes, tree);
    }
    return bc ? v9x_intel_hsw_cubetree_bc(side, levels, bytes, tree) :
                v9x_intel_hsw_cubetree(side, levels, bytes, tree);
}

static v9x_status v9x_d3d_hsw_surface_cube(v9x_u32 *out, v9x_u16 format,
                                           v9x_u32 base, v9x_u16 side,
                                           v9x_u32 pitch, v9x_u8 levels)
{
    if (v9x_d3d_hsw_on_gen6()) {
        return v9x_intel_snb_surface_cube(out, format, base, side, pitch,
                                          levels);
    }
    return v9x_intel_hsw_surface_cube_mips(out, format, base, side, pitch,
                                           levels);
}

static DWORD v9x_d3d_hsw_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_d3d_hsw_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

static v9x_u32 *v9x_d3d_hsw_reserve(DWORD offset)
{
    return (v9x_u32 *)(v9x_hal->engine.ring_linear_base + offset);
}

static volatile DWORD *v9x_d3d_hsw_status(void)
{
    return (volatile DWORD *)v9x_d3d_hsw_reserve(V9X_INTEL_HSW_RING_BYTES);
}

static DWORD v9x_d3d_hsw_vram(DWORD offset)
{
    return (v9x_hal->fb.physical_base & V9X_D3D_HSW_APERTURE_MASK) + offset;
}

/*
 * Tiled render targets: a Haswell render target in linear rows draws at a
 * fraction of an X-tiled one's rate. Described as X tiled over its own
 * linear memory, 3DMark 2001 SE on the M4800's HD 4600 went from 4473 to
 * 5829 and its fill rate from 230 to 606 MTexels/s, the picture scrambled
 * (docs\decisions\2026-12-17-hd4600m-tiled-render-targets.md).
 *
 * So a target is drawn into a shadow: an X-tiled copy of it in DirectDraw's
 * heap, which only the render engine and the blitter reach. The surface's
 * own rows stay linear for everything else - the CPU through Lock, Blt,
 * the display, GDI - and are brought up to date from the shadow before any
 * of them reaches the surface (surface_access, lock_surface, a flip); a
 * shadow whose surface something else wrote is reloaded before the next
 * draw. The frame's Direct3D clear is filled into the shadow
 * (v9x_d3d_hsw_shadow_fill), so a game that clears, draws and flips costs
 * one copy a frame, at the flip.
 *
 * Only while GDI cannot draw on the screen (v9x_present_gdi_may_draw), only
 * on Haswell, only a target that is not also a texture, and only while the
 * heap has room: anything else draws its rows as before. Any copy that
 * fails gives the shadow up, with its rows brought up to date where they
 * can be. V9XHAL's statics are shared by every process, as DirectDraw's
 * heap is.
 */
#define V9X_D3D_HSW_SHADOWS        8ul
#define V9X_D3D_HSW_SHADOW_FREE    0ul
/* The surface's rows are newer: the shadow is reloaded before a draw. */
#define V9X_D3D_HSW_SHADOW_LINEAR  1ul
/* Both hold the same pixels. */
#define V9X_D3D_HSW_SHADOW_BOTH    2ul
/* The shadow is newer: the rows are brought up before anything reads them. */
#define V9X_D3D_HSW_SHADOW_TILED   3ul
/* An X tile is 512 bytes by 8 rows; the rows are kept to 32, a Y tile's. */
#define V9X_D3D_HSW_TILE_X_BYTES   512ul
#define V9X_D3D_HSW_TILE_X_ROWS    32ul

typedef struct v9x_d3d_hsw_shadow {
    DWORD state;
    DWORD offset;        /* the surface's own rows, from fb.linear_base */
    DWORD pitch;
    DWORD width;
    DWORD height;
    DWORD bytes_per_pixel;
    DWORD dd;            /* the DirectDraw object the block came from */
    DWORD block;
    DWORD shadow;        /* the tiled copy, from fb.linear_base */
    DWORD shadow_pitch;
    DWORD process;       /* the process whose draw made it */
} V9X_D3D_HSW_SHADOW;

static V9X_D3D_HSW_SHADOW v9x_d3d_hsw_shadows[V9X_D3D_HSW_SHADOWS];

static V9X_D3D_HSW_SHADOW *v9x_d3d_hsw_shadow_at(DWORD offset)
{
    DWORD index;

    for (index = 0ul; index < V9X_D3D_HSW_SHADOWS; ++index) {
        if (v9x_d3d_hsw_shadows[index].state != V9X_D3D_HSW_SHADOW_FREE &&
            v9x_d3d_hsw_shadows[index].offset == offset) {
            return &v9x_d3d_hsw_shadows[index];
        }
    }
    return 0;
}

static void v9x_d3d_hsw_shadow_drop(V9X_D3D_HSW_SHADOW *shadow)
{
    if (shadow->block != 0ul) {
        v9x_d3d_place_raw_free(shadow->dd, shadow->block);
    }
    shadow->state = V9X_D3D_HSW_SHADOW_FREE;
    shadow->block = 0ul;
}

/* The shadow's pixels into the surface's rows; on a refused copy the
 * shadow is given up, the rows as they are. */
static void v9x_d3d_hsw_shadow_resolve(V9X_D3D_HSW_SHADOW *shadow)
{
    if (shadow->state != V9X_D3D_HSW_SHADOW_TILED) {
        return;
    }
    if (v9x_hsw_tiled_copy(shadow->shadow, shadow->shadow_pitch, 1,
                           shadow->offset, shadow->pitch, 0, shadow->width,
                           shadow->height, shadow->bytes_per_pixel, 1)) {
        shadow->state = V9X_D3D_HSW_SHADOW_BOTH;
        ++v9x_hal->d3d_diagnostics.m64_shape_refused_last_size;
        return;
    }
    v9x_d3d_hsw_shadow_drop(shadow);
}

static int v9x_d3d_hsw_shadow_load(V9X_D3D_HSW_SHADOW *shadow)
{
    if (shadow->state != V9X_D3D_HSW_SHADOW_LINEAR) {
        return 1;
    }
    if (v9x_hsw_tiled_copy(shadow->offset, shadow->pitch, 0, shadow->shadow,
                           shadow->shadow_pitch, 1, shadow->width,
                           shadow->height, shadow->bytes_per_pixel, 1)) {
        shadow->state = V9X_D3D_HSW_SHADOW_BOTH;
        ++v9x_hal->d3d_diagnostics.m64_address_refused_last_size;
        return 1;
    }
    v9x_d3d_hsw_shadow_drop(shadow);
    return 0;
}

static int v9x_d3d_hsw_on_haswell(void);

/*
 * Where the draw's target is drawn: its shadow, X tiled (1), or its own
 * rows (0). A target with a shadow drawn in its rows has the shadow's
 * pixels put back first and the shadow marked stale.
 */
static int v9x_d3d_hsw_shadow_target(const V9X_R3D_DRAW *draw, DWORD *base,
                                     DWORD *pitch)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)draw->target.object;
    V9X_D3D_HSW_SHADOW *shadow = v9x_d3d_hsw_shadow_at(draw->target.offset);
    DWORD bytes = draw->target.format == V9X_D3D_TARGET_FORMAT_XRGB8888 ? 4ul
                                                                        : 2ul;
    /* A float target is drawn in its own rows: the shadow's resolve is the
     * blitter's, which copies 1, 2 or 4 bytes a pixel. */
    int float_target = V9X_D3D_TARGET_IS_FLOAT(draw->target.format);
    DWORD index;
    DWORD dd;
    DWORD rows;
    DWORD shadow_pitch;

    if (!v9x_d3d_hsw_on_gen7() || v9x_present_gdi_may_draw() ||
        (v9x_hal->hsw_flush_omit & V9X_HSW_NO_SHADOWS) != 0ul ||
        float_target || surface == 0 ||
        (surface->ddsCaps & (V9X_DDSCAPS_TEXTURE | V9X_DDSCAPS_ZBUFFER |
                             V9X_DDSCAPS_SYSTEMMEMORY)) != 0ul ||
        (draw->target.offset & 0xffful) != 0ul ||
        draw->target.width * bytes > draw->target.pitch) {
        if (shadow != 0) {
            v9x_d3d_hsw_shadow_resolve(shadow);
            if (shadow->state != V9X_D3D_HSW_SHADOW_FREE) {
                shadow->state = V9X_D3D_HSW_SHADOW_LINEAR;
            }
        }
        return 0;
    }
    if (shadow != 0 &&
        (shadow->pitch != draw->target.pitch ||
         shadow->width != draw->target.width ||
         shadow->height != draw->target.height ||
         shadow->bytes_per_pixel != bytes)) {
        /* The offset holds another surface now. */
        v9x_d3d_hsw_shadow_drop(shadow);
        shadow = 0;
    }
    if (shadow == 0) {
        /* The heap is the target's own DirectDraw object's, read from its
         * DDRAWI_DDRAWSURFACE_MORE (lpDD_lcl at 8) and that local object
         * (lpGbl at 4); and only once that object has flipped, so a pointer
         * a process that has gone left in the shared flip record is never
         * used on its own. */
        dd = 0ul;
        if (surface->lpSurfMore != 0ul &&
            !IsBadReadPtr((const void *)surface->lpSurfMore, 12ul)) {
            DWORD local = *(const DWORD *)(surface->lpSurfMore + 8ul);

            if (local != 0ul && !IsBadReadPtr((const void *)local, 8ul)) {
                dd = *(const DWORD *)(local + 4ul);
            }
        }
        if (dd == 0ul || dd != v9x_hsw_scanout_dd()) {
            return 0;
        }
        for (index = 0ul; index < V9X_D3D_HSW_SHADOWS; ++index) {
            if (v9x_d3d_hsw_shadows[index].state ==
                V9X_D3D_HSW_SHADOW_FREE) {
                shadow = &v9x_d3d_hsw_shadows[index];
                break;
            }
        }
        if (shadow == 0) {
            return 0;
        }
        shadow_pitch = (draw->target.pitch + V9X_D3D_HSW_TILE_X_BYTES - 1ul) &
                       ~(V9X_D3D_HSW_TILE_X_BYTES - 1ul);
        rows = (draw->target.height + V9X_D3D_HSW_TILE_X_ROWS - 1ul) &
               ~(V9X_D3D_HSW_TILE_X_ROWS - 1ul);
        if (!v9x_d3d_place_raw(dd, shadow_pitch, rows, 0x1000ul,
                               &shadow->block, &shadow->shadow)) {
            shadow->block = 0ul;
            return 0;
        }
        shadow->dd = dd;
        shadow->offset = draw->target.offset;
        shadow->pitch = draw->target.pitch;
        shadow->width = draw->target.width;
        shadow->height = draw->target.height;
        shadow->bytes_per_pixel = bytes;
        shadow->shadow_pitch = shadow_pitch;
        shadow->process = GetCurrentProcessId();
        shadow->state = V9X_D3D_HSW_SHADOW_LINEAR;
    }
    if (!v9x_d3d_hsw_shadow_load(shadow)) {
        return 0;
    }
    shadow->state = V9X_D3D_HSW_SHADOW_TILED;
    *base = shadow->shadow;
    *pitch = shadow->shadow_pitch;
    return 1;
}

/* eng_hsw.c's fill asks: a fill at `offset` goes to the shadow when the
 * shadow holds the surface's pixels. */
int v9x_d3d_hsw_shadow_fill(DWORD offset,
                            const V9X_DD_SURFACE_LCL *surface,
                            DWORD *shadow_offset, DWORD *shadow_pitch)
{
    V9X_D3D_HSW_SHADOW *shadow = v9x_d3d_hsw_shadow_at(offset);

    if (shadow == 0 || shadow->state == V9X_D3D_HSW_SHADOW_LINEAR) {
        return 0;
    }
    if (surface == 0 || surface->lpGbl == 0 ||
        (DWORD)surface->lpGbl->wWidth != shadow->width ||
        (DWORD)surface->lpGbl->wHeight != shadow->height ||
        (DWORD)surface->lpGbl->lPitch != shadow->pitch) {
        v9x_d3d_hsw_shadow_drop(shadow);
        return 0;
    }
    *shadow_offset = shadow->shadow;
    *shadow_pitch = shadow->shadow_pitch;
    return 1;
}

void v9x_d3d_hsw_shadow_filled(DWORD offset)
{
    V9X_D3D_HSW_SHADOW *shadow = v9x_d3d_hsw_shadow_at(offset);

    if (shadow != 0) {
        shadow->state = V9X_D3D_HSW_SHADOW_TILED;
    }
}

/* surface_access (d3d_internal.h). */
static void v9x_d3d_hsw_surface_access(const V9X_DD_SURFACE_LCL *surface,
                                       int write)
{
    V9X_D3D_HSW_SHADOW *shadow;
    DWORD index;

    if (v9x_hal == 0) {
        return;
    }
    if (surface == 0) {
        for (index = 0ul; index < V9X_D3D_HSW_SHADOWS; ++index) {
            shadow = &v9x_d3d_hsw_shadows[index];
            if (shadow->state != V9X_D3D_HSW_SHADOW_FREE) {
                v9x_d3d_hsw_shadow_resolve(shadow);
                v9x_d3d_hsw_shadow_drop(shadow);
            }
        }
        return;
    }
    shadow = v9x_d3d_hsw_shadow_at(v9x_surface_offset(surface));
    if (shadow == 0) {
        return;
    }
    /* A shadow of another surface's shape is not this one's. */
    if (surface->lpGbl == 0 ||
        (DWORD)surface->lpGbl->wWidth != shadow->width ||
        (DWORD)surface->lpGbl->wHeight != shadow->height ||
        (DWORD)surface->lpGbl->lPitch != shadow->pitch) {
        v9x_d3d_hsw_shadow_drop(shadow);
        return;
    }
    v9x_d3d_hsw_shadow_resolve(shadow);
    if (write && shadow->state != V9X_D3D_HSW_SHADOW_FREE) {
        shadow->state = V9X_D3D_HSW_SHADOW_LINEAR;
    }
}

/* hsw_scanout.c: the page at `offset` is about to be scanned as its rows. */
void v9x_d3d_hsw_shadow_present(DWORD offset)
{
    V9X_D3D_HSW_SHADOW *shadow = v9x_d3d_hsw_shadow_at(offset);

    if (v9x_hal != 0 && shadow != 0) {
        v9x_d3d_hsw_shadow_resolve(shadow);
    }
}

/* hsw_scanout.c's copy-present: the page at `offset` may be copied from its
 * shadow, which holds its pixels and has the display's shape. The rows are
 * left as they are; anything that reads them later still brings them up. */
int v9x_d3d_hsw_shadow_source(DWORD offset, DWORD *shadow_offset,
                              DWORD *shadow_pitch)
{
    V9X_D3D_HSW_SHADOW *shadow = v9x_d3d_hsw_shadow_at(offset);

    if (v9x_hal == 0 || shadow == 0 ||
        shadow->state == V9X_D3D_HSW_SHADOW_LINEAR ||
        shadow->width != v9x_hal->fb.width ||
        shadow->height != v9x_hal->fb.height ||
        shadow->bytes_per_pixel * 8ul != v9x_hal->fb.bits_per_pixel) {
        return 0;
    }
    *shadow_offset = shadow->shadow;
    *shadow_pitch = shadow->shadow_pitch;
    return 1;
}

/* surface_written: something other than a draw is about to write it. */
static void v9x_d3d_hsw_surface_written(const V9X_DD_SURFACE_LCL *surface)
{
    if (surface != 0) {
        v9x_d3d_hsw_surface_access(surface, 1);
    }
}

/*
 * Shadows forgotten, unread: every one when a new primary chain is made or
 * the mode changes, a process's own when its DirectDraw object goes
 * (process non-zero). A surface DirectDraw tears down without a
 * DestroySurface the HAL sees - a flip chain's primary, which holds
 * whichever page was last flipped to - would leave its page's shadow in the
 * table, for the next program's Lock of a page at that offset to copy old
 * pixels over its own. The block is not given back: DirectDraw rebuilds its
 * heap for a mode, and a block freed into the next mode's heap corrupts it,
 * as the copy target would (hsw_scanout.c); it is back at the next mode.
 */
static void v9x_d3d_hsw_shadow_forget_owned(DWORD process)
{
    DWORD index;

    if (v9x_hal == 0) {
        return;
    }
    v9x_d3d_hsw_close_open();
    for (index = 0ul; index < V9X_D3D_HSW_SHADOWS; ++index) {
        if (process == 0ul ||
            v9x_d3d_hsw_shadows[index].process == process) {
            v9x_d3d_hsw_shadows[index].state = V9X_D3D_HSW_SHADOW_FREE;
            v9x_d3d_hsw_shadows[index].block = 0ul;
        }
    }
}

void v9x_d3d_hsw_shadow_forget_all(void)
{
    v9x_d3d_hsw_shadow_forget_owned(0ul);
}

void v9x_d3d_hsw_shadow_forget_process(void)
{
    v9x_d3d_hsw_shadow_forget_owned(GetCurrentProcessId());
}

/* A destroyed surface's shadow goes back to the heap, unread. */
static void v9x_d3d_hsw_shadow_forget(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_HSW_SHADOW *shadow;

    if (v9x_hal == 0 || surface == 0) {
        return;
    }
    shadow = v9x_d3d_hsw_shadow_at(v9x_surface_offset(surface));
    if (shadow != 0) {
        v9x_d3d_hsw_shadow_drop(shadow);
    }
}

static void v9x_d3d_hsw_quarantine(void)
{
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_trace_flush_fault(V9X_D3D_HSW_FAULT_TAG,
                              v9x_d3d_hsw_read32(V9X_INTEL_HSW_RCS_HEAD));
        v9x_hsw_trace_hang();
    }
    v9x_d3d_hsw_quarantined = 1;
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
}

static DWORD v9x_d3d_hsw_sent(volatile DWORD *status);
/* The render ring's completed sequence as last read: a lower bound. */
static DWORD v9x_d3d_hsw_rcs_done_seen;

/* Every submitted render sequence has been stored back. `polls`, when not
 * null, receives how many status reads found it not yet stored. */
static int v9x_d3d_hsw_wait_rcs_polled(DWORD *polls)
{
    volatile DWORD *status = v9x_d3d_hsw_status();
    DWORD spins;
    DWORD started = V9X_TIME_BEGIN();

    /* Every submitted sequence: a shared batch still open is one. */
    v9x_d3d_hsw_close_open();
    /* Timed as the render drain: the GPU's share of a synchronous draw. */
    for (spins = 0ul; spins < V9X_D3D_HSW_SPINS; ++spins) {
        if (status[V9X_INTEL_HSW_STATUS_RCS_DONE] ==
            v9x_d3d_hsw_sent(status)) {
            V9X_TIME_END(V9X_TIME_RENDER_DRAIN, started);
            if (polls != 0) {
                *polls = spins;
            }
            return 1;
        }
        V9X_POLL_BACKOFF();
    }
    V9X_TIME_END(V9X_TIME_RENDER_DRAIN, started);
    if (polls != 0) {
        *polls = spins;
    }
    v9x_d3d_hsw_quarantine();
    return 0;
}

/* Full drains by cause (the T&L census reads them): 0 a synchronous
 * submission, 1 a fixed-function kernel slot, 2 the VS arena, 3 a PS 1.x
 * kernel, 4 a PS 2.0 kernel, 5 a slot still in use. */
DWORD v9x_d3d_hsw_drains[8];
/* Measurement only (v9x_d3d_hsw_bench). */
#define V9X_D3D_HSW_COPY_BENCH 0

static int v9x_d3d_hsw_wait_rcs_why(DWORD why)
{
    ++v9x_d3d_hsw_drains[why & 7ul];
    return v9x_d3d_hsw_wait_rcs_polled(0);
}

#define v9x_d3d_hsw_wait_rcs() v9x_d3d_hsw_wait_rcs_why(0ul)

/*
 * The slot the next sequence submits from, once the batch that last used
 * it has been stored back (v9x_intel_hsw_pipe_may_write: at most one batch
 * outstanding). Phase 0's counters keep their meaning: RenderDrainWaits
 * these waits, RenderDrainStalls those that found the slot still in use,
 * BreadcrumbLagPollsTotal and -Max the status reads those stalls took. A
 * timeout is the render engine's quarantine, before anything is written.
 */
/* The render sequence that ends everything submitted so far, the open
 * shared batch closed first; and whether the engine has stored it back
 * (hsw_scanout.c's queued present). */
DWORD v9x_d3d_hsw_render_mark(void)
{
    v9x_d3d_hsw_close_open();
    return v9x_d3d_hsw_sent(v9x_d3d_hsw_status());
}

int v9x_d3d_hsw_render_reached(DWORD sequence)
{
    v9x_d3d_hsw_rcs_done_seen =
        v9x_d3d_hsw_status()[V9X_INTEL_HSW_STATUS_RCS_DONE];
    return (LONG)(v9x_d3d_hsw_rcs_done_seen - sequence) >= 0l;
}

#if V9X_D3D_HSW_COPY_BENCH
/* Measurement only: cycles for 256 KB stored into the reserve against into
 * cached memory, once, into v9x_d3d_hsw_drains[6] and [7]. */
static DWORD v9x_d3d_hsw_rdtsc(void);
#pragma aux v9x_d3d_hsw_rdtsc = ".586" "rdtsc" value [eax] modify [edx];
static v9x_u32 v9x_d3d_hsw_bench_src[16384];
static v9x_u32 v9x_d3d_hsw_bench_dst[16384];
static int v9x_d3d_hsw_bench_done;
static void v9x_d3d_hsw_bench_movsd(void *dst, const void *src, DWORD dwords);
#pragma aux v9x_d3d_hsw_bench_movsd = "cld" "rep movsd" parm [edi] [esi] [ecx] modify exact [edi esi ecx];

static void v9x_d3d_hsw_bench(const struct v9x_hsw_pipe_slot *slot)
{
    DWORD t0;
    DWORD t1;
    DWORD t2;
    DWORD i;

    v9x_d3d_hsw_bench_done = 1;
    for (i = 0ul; i < 16384ul; ++i) {
        v9x_d3d_hsw_bench_src[i] = i;
    }
    t0 = v9x_d3d_hsw_rdtsc();
    for (i = 0ul; i < 4ul; ++i) {
        v9x_d3d_hsw_bench_movsd(v9x_d3d_hsw_reserve(slot->vertex_off),
                          v9x_d3d_hsw_bench_src, 16384ul);
    }
    t1 = v9x_d3d_hsw_rdtsc();
    for (i = 0ul; i < 4ul; ++i) {
        v9x_d3d_hsw_bench_movsd(v9x_d3d_hsw_bench_dst, v9x_d3d_hsw_bench_src,
                          16384ul);
    }
    t2 = v9x_d3d_hsw_rdtsc();
    v9x_d3d_hsw_drains[6] = t1 - t0;
    v9x_d3d_hsw_drains[7] = t2 - t1;
}
#endif

static int v9x_d3d_hsw_wait_slot(struct v9x_hsw_pipe_slot *slot)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;
    volatile DWORD *status = v9x_d3d_hsw_status();
    DWORD spins;
    DWORD sent = 0ul;
    DWORD started = V9X_TIME_BEGIN();

    /* A shared batch still open holds the next sequence's slot. */
    v9x_d3d_hsw_close_open();
    /* A queued present whose frame is drawn goes to the blitter now. */
    v9x_hsw_present_poll();
    /* The batch about to be built here takes the measurement-only omit
     * mask V9X_DDFLUSHVARIANT last set (zero: the shipped batch). */
    v9x_intel_hsw_set_omit(v9x_hal->hsw_flush_omit |
                           (v9x_d3d_hsw_on_gen7() ? V9X_HSW_TUNED_HASWELL
                                                  : 0ul));
    ++diagnostics->render_drain_waits;
    for (spins = 0ul; spins < V9X_D3D_HSW_SPINS; ++spins) {
        sent = v9x_d3d_hsw_sent(status);
        /* The completion last read first: it only grows, so a slot free
         * by it is free (v9x_d3d_hsw_rcs_done_seen). */
        if (v9x_intel_hsw_pipe_may_write(sent, v9x_d3d_hsw_rcs_done_seen) ==
                V9X_TRUE) {
            break;
        }
        v9x_d3d_hsw_rcs_done_seen = status[V9X_INTEL_HSW_STATUS_RCS_DONE];
        if (v9x_intel_hsw_pipe_may_write(sent, v9x_d3d_hsw_rcs_done_seen) ==
                V9X_TRUE) {
            break;
        }
        V9X_POLL_BACKOFF();
    }
    V9X_TIME_END(V9X_TIME_RENDER_DRAIN, started);
    if (spins != 0ul) {
        ++v9x_d3d_hsw_drains[5];
        ++diagnostics->render_drain_stalls;
        diagnostics->breadcrumb_lag_polls_total += spins;
        if (spins > diagnostics->breadcrumb_lag_polls_max) {
            diagnostics->breadcrumb_lag_polls_max = spins;
        }
    }
    if (spins == V9X_D3D_HSW_SPINS) {
        v9x_d3d_hsw_quarantine();
        return 0;
    }
#if V9X_D3D_HSW_COPY_BENCH
    if (!v9x_d3d_hsw_bench_done &&
        v9x_intel_hsw_pipe_slot(sent + 1ul, slot) == V9X_STATUS_OK) {
        v9x_d3d_hsw_bench(slot);
    }
#endif
    return v9x_intel_hsw_pipe_slot(sent + 1ul, slot) == V9X_STATUS_OK;
}

/*
 * Room in the render ring for one submission, planned against a fresh HEAD
 * by Gen3's planner (i9xx_ring.c), whose rules this ring shares: the tail
 * qword-aligned, an eight-byte guard before the head, a dword head while
 * the parser is busy. At most one six-dword submission is unread, so a 4 KB
 * ring never waits in practice; it is still planned, because Gen3's first
 * asynchronous build corrupted its output by planning against a stale head
 * (docs\decisions\2026-10-01-intel-async-corruption-was-the-dword-head.md).
 * Nothing has been published when this fails, so the draw is refused.
 */
/* The render ring's HEAD as last read (v9x_d3d_hsw_ring_room). */
static DWORD v9x_d3d_hsw_head_seen;

/*
 * What this DLL last wrote where only it writes - the render ring's TAIL,
 * the status page's sent sequence and kernel-slot signatures - kept in its
 * own memory, so a draw does not read them back: the page is read through
 * the aperture, uncached, and TAIL is an uncached register, at about
 * twelve such reads a draw (2026-12-17). A ring open zeroes the page and
 * TAIL, which v9x_d3d_hsw_initialise sees by the missing mark, and it
 * forgets these then; a copy not yet known is read once.
 */
static DWORD v9x_d3d_hsw_tail_copy;
static DWORD v9x_d3d_hsw_sent_copy;
static int v9x_d3d_hsw_tail_known;
static int v9x_d3d_hsw_sent_known;
static v9x_u32 v9x_d3d_hsw_sig_copy[V9X_INTEL_HSW_KERNEL_SLOTS]
                                   [V9X_HSW_PIPE_SIG_DWORDS];
static BYTE v9x_d3d_hsw_sig_known[V9X_INTEL_HSW_KERNEL_SLOTS];

static DWORD v9x_d3d_hsw_kernel_used[V9X_INTEL_HSW_KERNEL_SLOTS];

static void v9x_d3d_hsw_copies_forget(void)
{
    DWORD index;

    v9x_d3d_hsw_tail_known = 0;
    v9x_d3d_hsw_sent_known = 0;
    v9x_d3d_hsw_rcs_done_seen = 0ul;
    for (index = 0ul; index < V9X_INTEL_HSW_KERNEL_SLOTS; ++index) {
        v9x_d3d_hsw_sig_known[index] = 0u;
        v9x_d3d_hsw_kernel_used[index] = 0ul;
    }
}

static DWORD v9x_d3d_hsw_sent(volatile DWORD *status)
{
    if (!v9x_d3d_hsw_sent_known) {
        v9x_d3d_hsw_sent_copy = status[V9X_INTEL_HSW_STATUS_RCS_SENT];
        v9x_d3d_hsw_sent_known = 1;
    }
    return v9x_d3d_hsw_sent_copy;
}

/* The signature a kernel slot holds, into held. */
static void v9x_d3d_hsw_sig_held(volatile DWORD *status, DWORD kernel_slot,
                                 v9x_u32 *held)
{
    volatile DWORD *stored = status + V9X_HSW_PIPE_SIG_STATUS_DWORD +
                             kernel_slot * V9X_HSW_PIPE_SIG_DWORDS;
    DWORD index;

    if (!v9x_d3d_hsw_sig_known[kernel_slot]) {
        for (index = 0ul; index < V9X_HSW_PIPE_SIG_DWORDS; ++index) {
            v9x_d3d_hsw_sig_copy[kernel_slot][index] = stored[index];
        }
        v9x_d3d_hsw_sig_known[kernel_slot] = 1u;
    }
    for (index = 0ul; index < V9X_HSW_PIPE_SIG_DWORDS; ++index) {
        held[index] = v9x_d3d_hsw_sig_copy[kernel_slot][index];
    }
}

static int v9x_d3d_hsw_ring_room(DWORD tail, struct v9x_i9xx_ring_plan *plan)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;
    DWORD head;
    DWORD spins;
    v9x_status status;

    /* The head last read first: the engine only moves it forward, so a
     * plan against it is a plan against less room than there is, and the
     * ring, seven short submissions in 4 KB at the most, nearly always
     * has it. HEAD is read, as before, only when that plan does not fit:
     * an uncached register read a submission saved (2026-12-17). The
     * initialising batch forgets it, since a ring open starts at 0. */
    status = v9x_i9xx_ring_plan(v9x_d3d_hsw_head_seen, tail,
                                V9X_INTEL_HSW_RING_BYTES,
                                V9X_D3D_HSW_SUBMIT_DWORDS, plan);
    if (status == V9X_STATUS_OK) {
        return 1;
    }
    for (spins = 0ul; spins < V9X_D3D_HSW_SPINS; ++spins) {
        head = v9x_d3d_hsw_read32(V9X_INTEL_HSW_RCS_HEAD) &
               V9X_INTEL_HSW_HEAD_MASK;
        v9x_d3d_hsw_head_seen = head;
        status = v9x_i9xx_ring_plan(head, tail, V9X_INTEL_HSW_RING_BYTES,
                                    V9X_D3D_HSW_SUBMIT_DWORDS, plan);
        if (status == V9X_STATUS_OK) {
            if (spins != 0ul) {
                ++diagnostics->ring_space_waits;
                diagnostics->ring_space_polls_total += spins;
                if (spins > diagnostics->ring_space_polls_max) {
                    diagnostics->ring_space_polls_max = spins;
                }
            }
            return 1;
        }
        if (status != V9X_STATUS_INSUFFICIENT_MEMORY) {
            return 0;
        }
    }
    ++diagnostics->ring_space_timeouts;
    return 0;
}

/* Batches sent, by the call that sent them (2026-12-21; V9XPS.LOG's
 * hsw-sends at a context's end): in the order the calls stand in this
 * file. */
DWORD v9x_d3d_hsw_sends[24];
#define V9X_D3D_HSW_SUBMIT(n, s, w) \
    (++v9x_d3d_hsw_sends[n], v9x_d3d_hsw_submit((s), (w)))
static int v9x_d3d_hsw_submit(const struct v9x_hsw_pipe_slot *slot, int wait);

/*
 * The slot's batch, then the sequence store, at the ring's tail. `wait`
 * waits for the store before returning, as every submission did before
 * Phase 3; otherwise the batch is the GPU's once TAIL moves, and a later
 * wait finds out how it ended. A failure after TAIL moved is never a
 * refused draw (the plan's Gen3 invariant 8): the timeout is the
 * quarantine at whichever wait sees it.
 */
static int v9x_d3d_hsw_submit(const struct v9x_hsw_pipe_slot *slot, int wait)
{
    volatile DWORD *ring =
        (volatile DWORD *)v9x_d3d_hsw_reserve(V9X_INTEL_HSW_RCS_RING_OFF);
    volatile DWORD *status = v9x_d3d_hsw_status();
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;
    struct v9x_i9xx_ring_plan plan;
    v9x_u32 dw[V9X_D3D_HSW_SUBMIT_DWORDS];
    struct v9x_hsw_batch batch;
    DWORD sequence;
    DWORD tail;
    DWORD index;

    sequence = v9x_d3d_hsw_sent(status) + 1ul;
    v9x_intel_hsw_batch_init(&batch, dw, V9X_D3D_HSW_SUBMIT_DWORDS);
    v9x_intel_hsw_mi_batch_buffer_start(
        &batch, V9X_D3D_HSW_GFX(slot->batch_off));
    v9x_intel_hsw_mi_store_data_imm(
        &batch, V9X_D3D_HSW_STATUS_GFX + V9X_INTEL_HSW_STATUS_RCS_DONE * 4ul,
        sequence);
    if (batch.overflow != 0u) {
        return 0;
    }

    if (!v9x_d3d_hsw_tail_known) {
        v9x_d3d_hsw_tail_copy = v9x_d3d_hsw_read32(V9X_INTEL_HSW_RCS_TAIL) &
                                V9X_INTEL_HSW_TAIL_MASK;
        v9x_d3d_hsw_tail_known = 1;
    }
    tail = v9x_d3d_hsw_tail_copy;
    if (!v9x_d3d_hsw_ring_room(tail, &plan)) {
        return 0;
    }
    /* Ring memory first, every word of it, then the one TAIL write. */
    for (index = 0ul; index < plan.pad_dwords; ++index) {
        ring[tail / 4ul + index] = 0ul;
    }
    for (index = 0ul; index < V9X_D3D_HSW_SUBMIT_DWORDS; ++index) {
        ring[plan.command_tail / 4ul + index] = dw[index];
    }
    status[V9X_INTEL_HSW_STATUS_RCS_SENT] = sequence;
    v9x_d3d_hsw_sent_copy = sequence;
    diagnostics->breadcrumb_issued_last = sequence;
    /* Ring, batch, vertices and state out of any write-combining buffers
     * before TAIL tells the render engine to read them (d3d_i9xx.c). */
    v9x_wc_drain();
    /* An uncached MMIO write: the engine sees it in order, so the read
     * back that posted it is left out (2026-12-17). */
    v9x_d3d_hsw_write32(V9X_INTEL_HSW_RCS_TAIL, plan.next_tail);
    v9x_d3d_hsw_tail_copy = plan.next_tail;
    if (wait) {
        ++diagnostics->sync_submits;
        return v9x_d3d_hsw_wait_rcs();
    }
    ++diagnostics->async_submits;
    diagnostics->async_enabled = 1ul;
    return 1;
}

/*
 * i915's Gen7 render workarounds (velocity9x\intel_hsw_wa.h), written once
 * per ring open before the initialising batch, while the render engine has
 * run nothing: the HD 4000 in M-P2BQPT froze in 3DMark 99's texture test
 * with the render engine in a batch-ending flush and the GAM busy, and
 * none of these, several named for render hangs, had ever been written.
 * No contexts are used and forcewake is held for the session, so the
 * values stay. Sandy Bridge's list is i915's Gen6 one and is not here.
 */
static void v9x_d3d_hsw_workarounds(void)
{
    struct v9x_intel_hsw_wa list[V9X_INTEL_HSW_WA_MAX];
    v9x_u32 count;
    v9x_u32 index;
    v9x_u8 chip = V9X_INTEL_HSW_WA_HASWELL;
    v9x_u16 gt1 = 0u;

    if (v9x_d3d_hsw_on_gen6()) {
        return;
    }
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN7_IVB) != 0ul) {
        chip = V9X_INTEL_HSW_WA_IVYBRIDGE;
        gt1 = v9x_hal->engine.pci_device == (DWORD)V9X_PCI_DEVICE_HD2500_IVB ?
              1u : 0u;
    }
    count = v9x_intel_hsw_workarounds(chip, gt1, list, V9X_INTEL_HSW_WA_MAX);
    for (index = 0ul; index < count; ++index) {
        v9x_d3d_hsw_write32(list[index].offset,
                            v9x_intel_hsw_wa_value(
                                &list[index],
                                v9x_d3d_hsw_read32(list[index].offset)));
    }
}

/*
 * The initialising batch (Phase C), once per ring open: the reserve is
 * zeroed at open, which removes the mark. Draw batches read the
 * initialising state too - the viewports, the scissor and the default
 * depth-stencil state at V9X_HSW_INIT_* from their state base - so it is
 * written into both slots' blocks; it is fixed, so both copies are the
 * same words.
 */
/*
 * When the mark was last found (TSC, low dword), and whether it was: a draw
 * read it, uncached, at every call. A ring opens with a mode set, which
 * takes far longer than the millisecond the answer is kept, and every mode
 * set is followed by DriverInit's scanout reset, which forgets it
 * (v9x_d3d_hsw_mark_forget).
 */
#define V9X_D3D_HSW_MARK_KEPT 2700000ul
static DWORD v9x_d3d_hsw_mark_seen_at;
static int v9x_d3d_hsw_mark_seen;

void v9x_d3d_hsw_mark_forget(void)
{
    v9x_d3d_hsw_mark_seen = 0;
}

static int v9x_d3d_hsw_initialise(void)
{
    volatile DWORD *status = v9x_d3d_hsw_status();
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    DWORD index;
    DWORD now = v9x_rdtsc_low();

    v9x_status built;

    if (v9x_d3d_hsw_mark_seen &&
        now - v9x_d3d_hsw_mark_seen_at < V9X_D3D_HSW_MARK_KEPT) {
        return 1;
    }
    if (status[V9X_INTEL_HSW_STATUS_RCS_INIT] ==
        V9X_INTEL_HSW_RCS_INIT_MARK) {
        v9x_d3d_hsw_mark_seen = 1;
        v9x_d3d_hsw_mark_seen_at = now;
        return 1;
    }
    v9x_d3d_hsw_mark_seen = 0;
    v9x_d3d_hsw_workarounds();
    v9x_d3d_hsw_head_seen = 0ul;
    v9x_d3d_hsw_copies_forget();
    for (index = 0ul; index < V9X_HSW_PIPE_SLOTS; ++index) {
        if (v9x_intel_hsw_pipe_slot(index, &slot) != V9X_STATUS_OK) {
            return 0;
        }
        built = v9x_d3d_hsw_on_gen6() ?
            v9x_intel_snb_init_state(v9x_d3d_hsw_reserve(slot.state_off),
                                     V9X_SNB_INIT_STATE_BYTES / 4ul) :
            v9x_intel_hsw_init_state(v9x_d3d_hsw_reserve(slot.state_off),
                                     V9X_HSW_INIT_STATE_BYTES / 4ul);
        if (built != V9X_STATUS_OK) {
            return 0;
        }
        /* The viewport a draw in its own vertex format is moved by half a
         * pixel with (struct v9x_hsw_fvf): identity, +0.5 in x and y. Built
         * here and copied, as the state is (the aperture is uncached). */
        if (!v9x_d3d_hsw_on_gen6()) {
            v9x_u32 viewport[16];
            v9x_u32 *at = v9x_d3d_hsw_reserve(slot.state_off +
                                              V9X_HSW_INIT_SF_CLIP_VIEWPORT);
            DWORD word;

            if (v9x_intel_hsw_sf_clip_viewport(
                    viewport, 0x3f800000ul, 0x3f800000ul, 0x3f800000ul,
                    0x3f000000ul, 0x3f000000ul, 0ul, 0x3f800000ul,
                    0x3f800000ul) != V9X_STATUS_OK) {
                return 0;
            }
            for (word = 0ul; word < 16ul; ++word) {
                at[word] = viewport[word];
            }
        }
    }
    if (!v9x_d3d_hsw_wait_slot(&slot)) {
        return 0;
    }
    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                             slot.batch_bytes / 4ul);
    /* Gen6's post-sync non-zero writes go to the Ivy Bridge workaround
     * qword, which nothing reads. */
    built = v9x_d3d_hsw_on_gen6() ?
        v9x_intel_snb_init_workload(&batch, V9X_D3D_HSW_GFX(slot.state_off),
                                    slot.state_span,
                                    V9X_D3D_HSW_STATUS_GFX +
                                        V9X_INTEL_HSW_STATUS_IVB_WA * 4ul,
                                    V9X_D3D_HSW_CRUMB_GFX, 1ul) :
        v9x_intel_hsw_init_workload(&batch, V9X_D3D_HSW_GFX(slot.state_off),
                                    slot.state_span,
                                    V9X_D3D_HSW_CRUMB_GFX, 1ul);
    if (built != V9X_STATUS_OK || !V9X_D3D_HSW_SUBMIT(0, &slot, 1)) {
        return 0;
    }
    status[V9X_INTEL_HSW_STATUS_RCS_INIT] = V9X_INTEL_HSW_RCS_INIT_MARK;
    return 1;
}

/* The blitter's own pair agrees: no blit is queued that could still be
 * writing a draw's texture or target. Read here rather than through the
 * engine's wait_idle, which since Phase 2 also waits for the render ring
 * and would bring back the wait this file has just removed. */
static DWORD v9x_d3d_hsw_bcs_done_seen;

static int v9x_d3d_hsw_blitter_idle(void)
{
    volatile DWORD *status;
    DWORD sent;

    /* Nothing this DLL sent still running, or only a queued present's
     * copy, and the 16-bit driver's blits are done when it returns: no
     * read (2026-12-19; every draw read the page here). */
    if (v9x_hsw_blitter_quiet()) {
        return 1;
    }
    status = v9x_d3d_hsw_status();
    sent = status[1];
    /* Completion only follows submission: a sent sequence already seen
     * completed needs no second read. */
    if (sent == v9x_d3d_hsw_bcs_done_seen) {
        v9x_hsw_blitter_caught_up(sent);
        return 1;
    }
    /* A queued present's copy writes the copy target only. */
    if (v9x_hsw_blitter_presenting(sent)) {
        return 1;
    }
    v9x_d3d_hsw_bcs_done_seen = status[0];
    if (v9x_d3d_hsw_bcs_done_seen == sent) {
        v9x_hsw_blitter_caught_up(sent);
        return 1;
    }
    return 0;
}

/*
 * A draw's wait for a blit still queued: the blitter's own pair only. The
 * engine's wait_idle waits for the render ring too, which drained every
 * queued batch after each frame's clear and present (2026-12-17): the draw
 * that follows is queued on the render ring behind the draws before it,
 * which is the order it needs. A blitter that never catches up is given up
 * as the engine's wait gives it up.
 */
static int v9x_d3d_hsw_wait_blitter(void)
{
    DWORD spins;

    for (spins = 0ul; spins < V9X_D3D_HSW_SPINS; ++spins) {
        if (v9x_d3d_hsw_blitter_idle()) {
            return 1;
        }
        V9X_POLL_BACKOFF();
    }
    return v9x_engine32_hsw.wait_idle(1);
}

/*
 * A draw runs synchronously when it targets the GDI primary while GDI may
 * be drawing on the screen: the 16-bit driver writes GDI and the software
 * cursor into that buffer with no hook this DLL sees (plan decision 3,
 * narrowed 2026-10-20 and 2026-10-23). While this process holds exclusive
 * mode with its own buffers shown, GDI is not drawing, and every draw is
 * left running. Outside exclusive mode a target past the primary - an
 * OpenGL back buffer - is reached by the CPU only through paths that
 * drain, so it runs on too: before, every GL draw waited, and Quake 3 at
 * 1024x768 spent 70 % of its time there (HD 4600, 2026-10-23). The first
 * form of the rule, "offset 0 or the last flip's buffer", matched a stale
 * shared flip offset and kept Half-Life synchronous; the primary's extent
 * does not move with flips.
 */
static int v9x_d3d_hsw_draw_waits(const V9X_R3D_DRAW *draw)
{
    return v9x_intel_hsw_pipe_draw_waits(
               v9x_present_gdi_may_draw() ? V9X_TRUE : V9X_FALSE,
               draw->target.offset, draw->target.pitch, draw->target.height,
               v9x_hal->fb.visible_bytes) != V9X_FALSE;
}

/* The blitter's conditions, the render ring the mini-VDD opened (CAP_D3D),
 * still on where it was put, and initialised. */
static int v9x_d3d_hsw_ready(void)
{
    if (v9x_hal == 0 || v9x_d3d_hsw_quarantined ||
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) == 0ul ||
        v9x_hal->engine.engine_type != V9X_DD_ENGINE_TYPE_INTEL_GEN75 ||
        (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul ||
        v9x_hal->engine.control_linear_base == 0ul ||
        v9x_hal->engine.ring_linear_base == 0ul) {
        return 0;
    }
    if (!v9x_d3d_hsw_ring_checked) {
        if ((v9x_d3d_hsw_read32(V9X_INTEL_HSW_RCS_CTL) &
             V9X_INTEL_HSW_CTL_ENABLE) == 0ul ||
            v9x_d3d_hsw_read32(V9X_INTEL_HSW_RCS_START) !=
                V9X_D3D_HSW_RCS_RING) {
            return 0;
        }
        v9x_d3d_hsw_ring_checked = 1;
    }
    /* The words the builders write follow the chip: Ivy Bridge's surface,
     * PS and PIPE_CONTROL rules, its workaround writes going to a status
     * dword nothing reads (intel_hsw_3d.h). Before the initialising batch,
     * which is the first one built. */
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN7_IVB) != 0ul) {
        if (v9x_intel_hsw_3d_set_chip(
                V9X_HSW_3D_CHIP_IVYBRIDGE,
                V9X_D3D_HSW_STATUS_GFX +
                    V9X_INTEL_HSW_STATUS_IVB_WA * 4ul) != V9X_STATUS_OK) {
            return 0;
        }
        /* GT1's thread limits, by the part (ABI 2026112001). */
        v9x_intel_hsw_3d_set_gt1(v9x_hal->engine.pci_device ==
                                 (DWORD)V9X_PCI_DEVICE_HD2500_IVB);
        v9x_intel_hsw_vs11_set_pull_relative(1);
        v9x_intel_hsw_ps20_set_ivb(1);
    } else {
        (void)v9x_intel_hsw_3d_set_chip(V9X_HSW_3D_CHIP_HASWELL, 0ul);
        v9x_intel_hsw_3d_set_gt1(v9x_hal->engine.pci_device ==
                                 (DWORD)V9X_PCI_DEVICE_HD_HSW_ULT_GT1 ||
                                 v9x_hal->engine.pci_device ==
                                 (DWORD)V9X_PCI_DEVICE_HD_HSW_DESKTOP_GT1);
        v9x_intel_hsw_vs11_set_pull_relative(0);
        v9x_intel_hsw_ps20_set_ivb(0);
    }
    /* Kernels are reserve offsets (intel_hsw_pipe.h, kernel_base): every
     * batch's instruction base is the reserve's start, its bound the end. */
    v9x_intel_hsw_set_instruction_base(
        V9X_D3D_HSW_GFX(0ul), V9X_D3D_HSW_GFX(V9X_INTEL_HSW_RESERVE_BYTES));
    return v9x_d3d_hsw_initialise();
}

/* The 16-bit formats the sampler takes, by mask, as the 3dfx engine reads
 * them; the texture's alpha decides MODULATE's alpha. */
/* The surface's own layout, or the display's when it carries none, through
 * v9x_d3d_hsw_texel_format (d3d_hsw_map.c, host-tested). bytes may be
 * null. */
static int v9x_d3d_hsw_texture_format_of(const V9X_DD_SURFACE_LCL *surface,
                                         v9x_u16 *format, int *has_alpha,
                                         v9x_u32 *bytes)
{
    const V9X_DDPIXELFORMAT *pf;
    v9x_u32 texel_bytes;

    if (surface == 0 || surface->lpGbl == 0) {
        return 0;
    }
    if ((surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul) {
        pf = &surface->lpGbl->ddpfSurface;
    } else {
        pf = &v9x_hal->info.vmiData.ddpfDisplay;
    }
    /* RGB, or a signed (bump) format a pixel shader reads (step 5d). */
    if ((pf->dwFlags & V9X_DDPF_RGB) != 0ul) {
        if (!v9x_d3d_hsw_texel_format(
                pf->dwRGBBitCount, (pf->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul,
                pf->dwRBitMask, pf->dwGBitMask, pf->dwBBitMask,
                pf->dwRGBAlphaBitMask, format, has_alpha, &texel_bytes)) {
            return 0;
        }
    } else if (!v9x_d3d_hsw_signed_format(pf->dwFlags, pf->dwFourCC,
                                          pf->dwRGBBitCount, pf->dwRBitMask,
                                          pf->dwGBitMask, pf->dwBBitMask,
                                          format, has_alpha, &texel_bytes) &&
               !v9x_d3d_hsw_bc_format(pf->dwFlags, pf->dwFourCC, format,
                                      has_alpha, &texel_bytes) &&
               !v9x_d3d_hsw_luminance_format(pf->dwFlags, pf->dwFourCC,
                                             pf->dwRGBBitCount,
                                             pf->dwRBitMask, format,
                                             has_alpha, &texel_bytes) &&
               !(v9x_d3d_hsw_limits.float_textures != 0ul &&
                 (v9x_d3d_hsw_on_haswell() ||
                  /* Ivy Bridge: four channels, no selects to fill. */
                  (v9x_d3d_hsw_on_gen7() &&
                   (pf->dwFourCC == 113ul /* A16B16G16R16F */ ||
                    pf->dwFourCC == 116ul /* A32B32G32R32F */))) &&
                 v9x_d3d_hsw_float_format(pf->dwFlags, pf->dwFourCC, format,
                                          has_alpha, &texel_bytes))) {
        return 0;
    }
    if (bytes != 0) {
        *bytes = texel_bytes;
    }
    return 1;
}

/* A BC1-3 (DXT) format, whose `bytes` from texture_format_of are a 4 x 4
 * block's, not a texel's. */
static int v9x_d3d_hsw_is_bc(v9x_u16 format)
{
    return format == V9X_HSW_FMT_BC1_UNORM ||
           format == V9X_HSW_FMT_BC2_UNORM ||
           format == V9X_HSW_FMT_BC3_UNORM;
}

/* The tree a texture of this format is placed and sampled in: in texels,
 * or in blocks for BC1-3 (v9x_intel_hsw_miptree_bc). */
static v9x_status v9x_d3d_hsw_tree(v9x_u16 format, DWORD width, DWORD height,
                                   DWORD levels, DWORD bytes,
                                   struct v9x_hsw_miptree *tree)
{
    if (v9x_d3d_hsw_is_bc(format)) {
        /* Gen6 pads to an even row of blocks (intel_snb_3d.h). */
        if (v9x_d3d_hsw_on_gen6()) {
            return v9x_intel_snb_miptree_bc((v9x_u16)width, (v9x_u16)height,
                                            (v9x_u8)levels, (v9x_u8)bytes,
                                            tree);
        }
        return v9x_intel_hsw_miptree_bc((v9x_u16)width, (v9x_u16)height,
                                        (v9x_u8)levels, (v9x_u8)bytes, tree);
    }
    return v9x_intel_hsw_miptree((v9x_u16)width, (v9x_u16)height,
                                 (v9x_u8)levels, (v9x_u8)bytes, tree);
}

static int v9x_d3d_hsw_texture_format(const V9X_DD_SURFACE_LCL *surface,
                                      DWORD *format_out)
{
    v9x_u16 format = 0u;
    int has_alpha = 0;

    if (format_out == 0) {
        return 0;
    }
    *format_out = 0ul;
    if (v9x_hal == 0 ||
        !v9x_d3d_hsw_texture_format_of(surface, &format, &has_alpha, 0)) {
        return 0;
    }
    *format_out = format;
    return 1;
}

/*
 * A Z buffer this file placed: video memory, a pitch of whole tiles, on a
 * tile boundary, and carrying the placement's signature (v9x_d3d_place_block
 * leaves lpVidMemHeap null and the block in dwReserved1). One DirectDraw's
 * heap placed has none of the padding rows the last row of tiles reaches
 * into, so the engine would write past it; it is refused.
 */
static int v9x_d3d_hsw_depth_surface(const V9X_DD_SURFACE_LCL *surface,
                                     DWORD *offset)
{
    const V9X_DD_SURFACE_GBL *global;

    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        return 0;
    }
    global = surface->lpGbl;
    if (global->lPitch <= 0l ||
        ((DWORD)global->lPitch & (V9X_D3D_HSW_TILE_PITCH - 1ul)) != 0ul ||
        global->dwBlockSizeX != 0ul || global->dwReserved1 == 0ul ||
        global->wWidth == 0u || global->wHeight == 0u ||
        (DWORD)global->wWidth > v9x_d3d_hsw_limits.target_dimension_max ||
        (DWORD)global->wHeight > v9x_d3d_hsw_limits.target_dimension_max) {
        return 0;
    }
    *offset = v9x_surface_offset(surface);
    return *offset != 0xfffffffful &&
           (*offset & (V9X_D3D_HSW_TILE_BYTES - 1ul)) == 0ul;
}

/* Direct3D's comparisons 1-8 against Gen's (Vol 2a 3D_Compare_Function):
 * NEVER..GEQUAL keep their numbers, ALWAYS is 0. */
static v9x_u8 v9x_d3d_hsw_compare(v9x_u32 function)
{
    if (function == V9X_R3D_CMP_ALWAYS) {
        return 0u;
    }
    return (v9x_u8)(function & 7ul);
}

/* MAPFILTER_LINEAR for the filters whose texels blend within a level; the
 * part between levels is v9x_d3d_hsw_mip_filter's. The DirectX 5 names
 * read as d3d_i9xx.c's v9x_d3d_i9xx_filter settles them: LINEAR after
 * MIP is within a level, before it between levels. */
/* SAMPLER_STATE MAPFILTER (Vol 2d): NEAREST 0, LINEAR 1, ANISOTROPIC 2. */
#define V9X_D3D_HSW_MAPFILTER_LINEAR      1u
#define V9X_D3D_HSW_MAPFILTER_ANISOTROPIC 2u

static v9x_u8 v9x_d3d_hsw_filter(v9x_u32 filter)
{
    return filter == V9X_R3D_FILTER_LINEAR ||
                   filter == V9X_R3D_FILTER_MIPLINEAR ||
                   filter == V9X_R3D_FILTER_LINEARMIPLINEAR
               ? 1u : 0u;
}

/* SAMPLER_STATE DW0 21:20, Mip Mode Filter (Vol 2d): MIPFILTER_NONE 0,
 * _NEAREST 1, _LINEAR 3. */
#define V9X_D3D_HSW_MIPFILTER_NONE    0u
#define V9X_D3D_HSW_MIPFILTER_NEAREST 1u
#define V9X_D3D_HSW_MIPFILTER_LINEAR  3u

static v9x_u8 v9x_d3d_hsw_mip_filter(v9x_u32 filter)
{
    if (filter == V9X_R3D_FILTER_MIPNEAREST ||
        filter == V9X_R3D_FILTER_MIPLINEAR) {
        return V9X_D3D_HSW_MIPFILTER_NEAREST;
    }
    if (filter == V9X_R3D_FILTER_LINEARMIPNEAREST ||
        filter == V9X_R3D_FILTER_LINEARMIPLINEAR) {
        return V9X_D3D_HSW_MIPFILTER_LINEAR;
    }
    return V9X_D3D_HSW_MIPFILTER_NONE;
}

/*
 * DirectX 9 lightweight mip chains (V9X_DDSCAPS3_LIGHTWEIGHTMIPMAP), step
 * H1 of docs\plans\haswell-ps20-ps30-pixel-shaders.md, kept as Gen3 keeps
 * them (d3d_i9xx.c, docs\decisions\2026-12-07-gen3-ddi9.md): at DDI 9 the
 * runtime creates a whole chain as its top alone, with no level count on
 * Windows 98. create_miptree places the whole tree for such a top, and it
 * is remembered here by the top's offset with its level count, since no
 * level has a surface the attachment walk in v9x_d3d_hsw_mip_levels could
 * find. The core's TEXBLT fills the levels through
 * v9x_d3d_hsw_texture_level. Hashed by offset (page-aligned) into a
 * window of slots; a chain with no free slot samples its top alone. HAL
 * statics are shared by every process, as video memory is.
 */
#define V9X_D3D_HSW_CHAINS       512ul
#define V9X_D3D_HSW_CHAIN_WINDOW 8ul

typedef struct v9x_d3d_hsw_chain {
    DWORD base;                 /* the top's offset; 0 for a free slot */
    DWORD levels;
} V9X_D3D_HSW_CHAIN;

static V9X_D3D_HSW_CHAIN v9x_d3d_hsw_chains[V9X_D3D_HSW_CHAINS];

static V9X_D3D_HSW_CHAIN *v9x_d3d_hsw_chain_slot(DWORD offset, DWORD probe)
{
    return &v9x_d3d_hsw_chains[((offset >> 12) + probe) &
                               (V9X_D3D_HSW_CHAINS - 1ul)];
}

/* The lightweight chain whose top is at offset, or null. */
static V9X_D3D_HSW_CHAIN *v9x_d3d_hsw_chain_at(DWORD offset)
{
    DWORD probe;

    for (probe = 0ul; offset != 0ul && probe < V9X_D3D_HSW_CHAIN_WINDOW;
         ++probe) {
        V9X_D3D_HSW_CHAIN *chain = v9x_d3d_hsw_chain_slot(offset, probe);

        if (chain->base == offset) {
            return chain;
        }
    }
    return 0;
}

/* A free slot in offset's window, or null. */
static V9X_D3D_HSW_CHAIN *v9x_d3d_hsw_chain_free(DWORD offset)
{
    DWORD probe;

    for (probe = 0ul; probe < V9X_D3D_HSW_CHAIN_WINDOW; ++probe) {
        V9X_D3D_HSW_CHAIN *chain = v9x_d3d_hsw_chain_slot(offset, probe);

        if (chain->base == 0ul) {
            return chain;
        }
    }
    return 0;
}

/*
 * The levels of a lightweight chain whose top is surface: every level its
 * edges allow (d3d9.dll makes a texture lightweight only when its levels
 * are the whole chain), or a smaller nonzero dwMipMapCount where a runtime
 * sends one; 0 for any other surface. d3d_vi.c's
 * v9x_d3d_vi_lightweight_levels, at this engine's tree limit.
 */
static DWORD v9x_d3d_hsw_lightweight_levels(const V9X_DD_SURFACE_LCL *surface)
{
    const BYTE *more;
    DWORD width = (DWORD)surface->lpGbl->wWidth;
    DWORD height = (DWORD)surface->lpGbl->wHeight;
    DWORD longest = width > height ? width : height;
    DWORD possible = 1ul;
    DWORD count;

    if (surface->lpSurfMore == 0ul) {
        return 0ul;
    }
    more = (const BYTE *)surface->lpSurfMore;
    if (IsBadReadPtr(more, V9X_DD_SURFACE_MORE_CAPS3 + 4ul) ||
        (*(const DWORD *)(more + V9X_DD_SURFACE_MORE_CAPS3) &
         V9X_DDSCAPS3_LIGHTWEIGHTMIPMAP) == 0ul) {
        return 0ul;
    }
    while (longest > 1ul && possible < V9X_HSW_MIP_LEVELS_MAX) {
        longest >>= 1;
        ++possible;
    }
    count = *(const DWORD *)(more + V9X_DD_SURFACE_MORE_MIPMAPCOUNT);
    return count != 0ul && count < possible ? count : possible;
}
/*
 * How many levels of a texture's chain the sampler may read: one when there
 * is no chain or its levels are not where v9x_intel_hsw_miptree puts them,
 * and each level that is, in order, otherwise.
 *
 * RENDER_SURFACE_STATE has one base and one pitch for every level, so only
 * a chain create_surface placed as one tree can be sampled past level 0.
 * One the heap placed - because create_surface declined it, or an
 * application attached the levels itself - is sampled at level 0 with no
 * mip filter, as every texture was before, and is counted in the mip_gap
 * counters so a capture tells the two apart. Gen3's v9x_d3d_i9xx_mip_levels
 * makes the same walk for its own layout.
 */
static v9x_u8 v9x_d3d_hsw_mip_walk(const V9X_DD_SURFACE_LCL *top);


/*
 * The walk's answer kept per top surface (2026-12-19): every texture of
 * every draw walked its chain and laid its tree out again, about 1 % of
 * 3DMark 2001 SE's game tests. An answer holds while no surface has been
 * created, destroyed or attached (v9x_surface_generation) and the top is
 * where, how and what it was. Direct-mapped by the top's address.
 */
#define V9X_D3D_HSW_MIP_CACHE 256ul

typedef struct v9x_d3d_hsw_mip_entry {
    const V9X_DD_SURFACE_LCL *top;
    DWORD generation;
    DWORD memory;
    LONG pitch;
    DWORD attached;
    DWORD caps;
    DWORD size;
    v9x_u8 levels;
} V9X_D3D_HSW_MIP_ENTRY;

static V9X_D3D_HSW_MIP_ENTRY v9x_d3d_hsw_mip_cache[V9X_D3D_HSW_MIP_CACHE];

static v9x_u8 v9x_d3d_hsw_mip_levels(const V9X_DD_SURFACE_LCL *top)
{
    V9X_D3D_HSW_MIP_ENTRY *e = &v9x_d3d_hsw_mip_cache[
        ((DWORD)top >> 4) & (V9X_D3D_HSW_MIP_CACHE - 1ul)];
    DWORD size = ((DWORD)top->lpGbl->wWidth << 16) |
                 (DWORD)top->lpGbl->wHeight;

    if (e->top == top && e->generation == v9x_surface_generation &&
        e->memory == top->lpGbl->fpVidMem &&
        e->pitch == top->lpGbl->lPitch &&
        e->attached == (DWORD)top->lpAttachList &&
        e->caps == top->ddsCaps && e->size == size) {
        return e->levels;
    }
    e->levels = v9x_d3d_hsw_mip_walk(top);
    e->top = top;
    e->generation = v9x_surface_generation;
    e->memory = top->lpGbl->fpVidMem;
    e->pitch = top->lpGbl->lPitch;
    e->attached = (DWORD)top->lpAttachList;
    e->caps = top->ddsCaps;
    e->size = size;
    return e->levels;
}

static v9x_u8 v9x_d3d_hsw_mip_walk(const V9X_DD_SURFACE_LCL *top)
{
    const V9X_DD_SURFACE_LCL *chain[V9X_HSW_MIP_LEVELS_MAX];
    const V9X_DD_SURFACE_LCL *level = top;
    struct v9x_hsw_miptree tree;
    DWORD width = (DWORD)top->lpGbl->wWidth;
    DWORD height = (DWORD)top->lpGbl->wHeight;
    DWORD count = 1ul;
    DWORD verified;
    v9x_u16 format;
    int has_alpha;
    v9x_u32 bytes;

    /* A lightweight chain create_miptree placed: its levels are where the
     * tree puts them by construction, and have no surfaces to walk. */
    {
        const V9X_D3D_HSW_CHAIN *lightweight =
            v9x_d3d_hsw_chain_at(v9x_surface_sample_offset(top));

        if (lightweight != 0 &&
            v9x_d3d_hsw_texture_format_of(top, &format, &has_alpha,
                                          &bytes) &&
            v9x_d3d_hsw_tree(format, width, height, lightweight->levels,
                             bytes, &tree) == V9X_STATUS_OK &&
            (DWORD)top->lpGbl->lPitch == tree.pitch) {
            return (v9x_u8)lightweight->levels;
        }
    }
    if ((top->ddsCaps & V9X_DDSCAPS_MIPMAP) == 0ul) {
        return 1u;
    }
    ++v9x_hal->d3d_diagnostics.mip_chain_checks;
    chain[0] = top;

    /* Down the attachments: the next level is the attached surface that is
     * itself a mip level, each edge half the one before. */
    while (count < V9X_HSW_MIP_LEVELS_MAX) {
        const V9X_DD_ATTACH_NODE *node =
            (const V9X_DD_ATTACH_NODE *)level->lpAttachList;
        const V9X_DD_SURFACE_LCL *next = 0;
        DWORD next_width = width >> count;
        DWORD next_height = height >> count;

        while (node != 0) {
            if (node->object != 0 && node->object != level &&
                (node->object->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
                next = node->object;
                break;
            }
            node = node->next;
        }
        if (next == 0) {
            break;
        }
        if (next_width == 0ul) {
            next_width = 1ul;
        }
        if (next_height == 0ul) {
            next_height = 1ul;
        }
        if (next->lpGbl == 0 ||
            (DWORD)next->lpGbl->wWidth != next_width ||
            (DWORD)next->lpGbl->wHeight != next_height) {
            ++v9x_hal->d3d_diagnostics.mip_gap_shape;
            break;
        }
        chain[count++] = next;
        level = next;
    }
    if (count == 1ul) {
        return 1u;
    }
    /* The tree is laid out in the texel size create_miptree placed it at. */
    if (!v9x_d3d_hsw_texture_format_of(top, &format, &has_alpha, &bytes) ||
        v9x_d3d_hsw_tree(format, width, height, count, bytes, &tree) !=
            V9X_STATUS_OK) {
        ++v9x_hal->d3d_diagnostics.mip_gap_shape;
        ++v9x_hal->d3d_diagnostics.mip_chain_gaps;
        return 1u;
    }

    /* Every level at the tree's pitch and exactly at its place; the first
     * that is not ends the usable chain. A shorter chain's levels sit where
     * the longer tree put them, because each level's place depends only on
     * the levels above it. */
    verified = 1ul;
    if ((DWORD)top->lpGbl->lPitch == tree.pitch) {
        while (verified < count &&
               (DWORD)chain[verified]->lpGbl->lPitch == tree.pitch &&
               chain[verified]->lpGbl->fpVidMem ==
                   top->lpGbl->fpVidMem + tree.level_offset[verified]) {
            ++verified;
        }
    }
    if (verified < count) {
        ++v9x_hal->d3d_diagnostics.mip_chain_gaps;
        ++v9x_hal->d3d_diagnostics.mip_gap_offset;
        v9x_hal->d3d_diagnostics.mip_gap_expected =
            top->lpGbl->fpVidMem + tree.level_offset[verified];
        v9x_hal->d3d_diagnostics.mip_gap_actual =
            chain[verified]->lpGbl->fpVidMem;
    }
    v9x_hal->d3d_diagnostics.mip_chain_levels = verified - 1ul;
    if (verified - 1ul > v9x_hal->d3d_diagnostics.mip_levels_max) {
        v9x_hal->d3d_diagnostics.mip_levels_max = verified - 1ul;
    }
    return (v9x_u8)verified;
}

static v9x_u32 v9x_d3d_hsw_float(v9x_u32 byte)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;

    convert.value = (float)byte / 255.0f;
    return convert.bits;
}

/* The cubes create_surface placed (v9x_d3d_hsw_create_cube), each by the
 * frame-buffer offset of its +X top; base 0 is a free entry. */
#define V9X_D3D_HSW_CUBES 64u

typedef struct v9x_d3d_hsw_cube {
    DWORD base;
    v9x_u16 side;
    v9x_u8 levels;
} V9X_D3D_HSW_CUBE;

static V9X_D3D_HSW_CUBE v9x_d3d_hsw_cubes[V9X_D3D_HSW_CUBES];
/* One past the highest entry ever taken: a lookup, made for every texture
 * of every draw, stops there - usually at once (2026-12-18). The volumes'
 * likewise. */
static DWORD v9x_d3d_hsw_cubes_top;

/* The placed cube whose +X top is at offset, or null. */
static const V9X_D3D_HSW_CUBE *v9x_d3d_hsw_cube_at(DWORD offset)
{
    DWORD n;

    for (n = 0ul; offset != 0ul && n < v9x_d3d_hsw_cubes_top; ++n) {
        if (v9x_d3d_hsw_cubes[n].base == offset) {
            return &v9x_d3d_hsw_cubes[n];
        }
    }
    return 0;
}

/* The volumes create_surface placed (v9x_d3d_hsw_create_volume, H5f5),
 * each by the frame-buffer offset of its level 0; base 0 is a free entry.
 * The tree is recomputed from the edges when a slice's place is wanted. */
#define V9X_D3D_HSW_VOLUMES 64u
/* MaxVolumeExtent, which the core publishes for VOLUME (d3d_core.c). */
#define V9X_D3D_HSW_VOLUME_EXTENT 256ul

typedef struct v9x_d3d_hsw_volume {
    DWORD base;
    v9x_u16 width;
    v9x_u16 height;
    v9x_u16 depth;
    v9x_u8 levels;
    v9x_u8 bytes;
} V9X_D3D_HSW_VOLUME;

static V9X_D3D_HSW_VOLUME v9x_d3d_hsw_volumes[V9X_D3D_HSW_VOLUMES];
static DWORD v9x_d3d_hsw_volumes_top;

/* The placed volume whose level 0 is at offset, or null. */
static V9X_D3D_HSW_VOLUME *v9x_d3d_hsw_volume_at(DWORD offset)
{
    DWORD n;

    for (n = 0ul; offset != 0ul && n < v9x_d3d_hsw_volumes_top; ++n) {
        if (v9x_d3d_hsw_volumes[n].base == offset) {
            return &v9x_d3d_hsw_volumes[n];
        }
    }
    return 0;
}


/* A texture surface as this engine samples it, or the reason it cannot be.
 * has_alpha: whether its format carries alpha. A cube create_surface
 * placed is its side square with its levels, every coordinate clamped
 * (TEXCOORDMODE_CLAMP, as V9XHSWMM /ps11:1 and :3 sampled it): Direct3D's
 * address modes do not apply to cubes. */
/* Whether a bound texture carries a source colour key; DirectDraw keeps it
 * on the chain's top level, as d3d_eg.c reads it. */
static int v9x_d3d_hsw_texture_keyed(const V9X_R3D_TEXTURE *texture)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)texture->object;

    if (surface == 0) {
        return 0;
    }
    return (surface->dwFlags & V9X_DDRAWISURF_HASCKEYSRCBLT) != 0ul;
}

/* Unit 0's key as its kernel tests it, or 0: keying off, no key on the
 * surface, or a format the test has no answer for. */
static v9x_u32 v9x_d3d_hsw_unit_key(const V9X_R3D_DRAW *draw,
                                    const V9X_D3D_HSW_TEXTURE *unit)
{
    if (draw->color_key_enable == 0ul ||
        !v9x_d3d_hsw_texture_keyed(&draw->texture)) {
        return 0ul;
    }
    return v9x_d3d_hsw_color_key(
        unit->format,
        ((const V9X_DD_SURFACE_LCL *)draw->texture.object)
            ->ddckCKSrcBltLow);
}

static DWORD v9x_d3d_hsw_texture_unit(const V9X_R3D_TEXTURE *texture,
                                      V9X_D3D_HSW_TEXTURE *unit,
                                      int *has_alpha)
{
    V9X_DD_SURFACE_LCL *surface = (V9X_DD_SURFACE_LCL *)texture->object;
    const V9X_D3D_HSW_CUBE *cube;
    const V9X_D3D_HSW_VOLUME *volume;
    DWORD offset;

    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        surface->lpGbl->lPitch <= 0l ||
        !v9x_d3d_hsw_texture_format_of(surface, &unit->format, has_alpha,
                                       0)) {
        return V9X_D3D_HSW_REFUSE_TEXTURE;
    }
    /* Stolen memory or the texture pool (docs\plans\intel-haswell-system-
     * memory-textures.md): the sampler reads either through the GTT.
     * Targets and Z stay v9x_surface_offset's, stolen memory only. */
    offset = v9x_surface_sample_offset(surface);
    if (offset == 0xfffffffful) {
        return V9X_D3D_HSW_REFUSE_TEXTURE;
    }
    if (texture->wrap_u != 0ul || texture->wrap_v != 0ul) {
        return V9X_D3D_HSW_REFUSE_ADDRESS;
    }
    /* MIN's choice between levels is the mip filter only when the chain
     * has levels; MAX LOD, U4.8, stops at the last (Vol 2d). MAG's has no
     * meaning, magnification being level 0. */
    unit->levels = v9x_d3d_hsw_mip_levels(surface);
    unit->sampler.mip_filter = V9X_D3D_HSW_MIPFILTER_NONE;
    unit->sampler.mag_filter = v9x_d3d_hsw_filter(texture->mag_filter);
    unit->sampler.min_filter = v9x_d3d_hsw_filter(texture->min_filter);
    unit->sampler.min_lod = 0u;
    unit->sampler.max_lod = 0u;
    if (unit->levels > 1u) {
        unit->sampler.mip_filter = v9x_d3d_hsw_mip_filter(texture->min_filter);
        unit->sampler.max_lod = (v9x_u16)((unit->levels - 1u) << 8);
    }
    unit->sampler.border_color_pointer = V9X_HSW_SHADE_BORDER_COLOR;
    /* D3DTSS_MIPMAPLODBIAS (H5f2); the Gen6 builder does not write it. */
    unit->sampler.lod_bias = v9x_d3d_hsw_lod_bias(texture->lod_bias);
    /* Each axis's address, BORDER and MIRRORONCE among them, and the
     * anisotropy (H5f3, d3d_hsw_map.c). */
    if (!v9x_d3d_hsw_sampler_dw3(texture, &unit->sampler.dw3)) {
        return V9X_D3D_HSW_REFUSE_ADDRESS;
    }
    /* Anisotropic minification where linear was asked, as Mesa's i965
     * does for GL's; the core states a ratio only for ANISOTROPIC. */
    if (texture->anisotropy >= 2ul &&
        unit->sampler.min_filter == V9X_D3D_HSW_MAPFILTER_LINEAR) {
        unit->sampler.min_filter = V9X_D3D_HSW_MAPFILTER_ANISOTROPIC;
    }
    unit->border = texture->border;
    unit->address = v9x_d3d_hsw_vram(offset);
    unit->width = surface->lpGbl->wWidth;
    unit->height = surface->lpGbl->wHeight;
    unit->pitch = (v9x_u32)surface->lpGbl->lPitch;
    unit->cube = 0u;
    cube = v9x_d3d_hsw_cube_at(offset);
    if (cube != 0) {
        unit->cube = 1u;
        unit->levels = cube->levels;
        unit->sampler.mip_filter = V9X_D3D_HSW_MIPFILTER_NONE;
        unit->sampler.max_lod = 0u;
        if (unit->levels > 1u) {
            unit->sampler.mip_filter =
                v9x_d3d_hsw_mip_filter(texture->min_filter);
            unit->sampler.max_lod = (v9x_u16)((unit->levels - 1u) << 8);
        }
        unit->sampler.dw3 = V9X_D3D_HSW_TC_CLAMP;
    }
    /* A volume (H5f5): its slices and levels from the placement; Z's
     * address is the combined one, as v9x_d3d_hsw_sampler_dw3 set it. */
    unit->volume = 0u;
    unit->depth = 1u;
    volume = v9x_d3d_hsw_volume_at(offset);
    if (volume != 0) {
        unit->volume = 1u;
        unit->depth = volume->depth;
        unit->levels = volume->levels;
        unit->sampler.mip_filter = V9X_D3D_HSW_MIPFILTER_NONE;
        unit->sampler.max_lod = 0u;
        if (unit->levels > 1u) {
            unit->sampler.mip_filter =
                v9x_d3d_hsw_mip_filter(texture->min_filter);
            unit->sampler.max_lod = (v9x_u16)((unit->levels - 1u) << 8);
        }
    }
    if (unit->width == 0u || unit->height == 0u ||
        unit->width > v9x_d3d_hsw_texture_side_max() ||
        unit->height > v9x_d3d_hsw_texture_side_max()) {
        return V9X_D3D_HSW_REFUSE_TEXTURE;
    }
    /* A DXT texture DirectDraw placed (its heap is named: the engine's
     * leave lpVidMemHeap, dwBlockSizeX, null) is laid out linearly, not in
     * a block tree, and its lPitch is a linear size. */
    if (v9x_d3d_hsw_is_bc(unit->format) &&
        surface->lpGbl->dwBlockSizeX != 0ul) {
        return V9X_D3D_HSW_REFUSE_TEXTURE;
    }
    return V9X_D3D_HSW_REFUSE_NONE;
}

/*
 * DXT levels and the CPU. DirectDraw keeps a DXT surface's lPitch as its
 * linear size, and whatever writes one - the Direct3D 8 runtime uploading
 * a managed texture, or DirectDraw's own Blt - writes its rows of blocks
 * back to back from the address Lock hands out. The engine keeps the
 * level in a block tree at the tree's pitch (v9x_d3d_hsw_tree), so on the
 * 4570 an 8 x 8 DXT1 written so had its second row of blocks inside the
 * first row's padding: V9XD32 T19 Dxt1 black on a quarter of its pixels
 * (boot 156). So Lock points the level, for the lock's length, at a linear
 * copy in the locking process's memory, filled from the tree; Unlock
 * writes it back into the tree at the tree's pitch and points the level
 * at the tree again. Locks come and go under the Win16 lock, a few at a
 * time.
 */
#define V9X_D3D_HSW_BC_LOCKS 8u

typedef struct v9x_d3d_hsw_bc_lock {
    const V9X_DD_SURFACE_LCL *surface;
    DWORD process;
    DWORD tree;
    LONG pitch;         /* the tree's, while lPitch is the linear size */
    BYTE *linear;
} V9X_D3D_HSW_BC_LOCK;

static V9X_D3D_HSW_BC_LOCK v9x_d3d_hsw_bc_locks[V9X_D3D_HSW_BC_LOCKS];

/* An engine-placed DXT level: its rows of blocks and their bytes; 0 for
 * any other surface. */
static int v9x_d3d_hsw_bc_level(const V9X_DD_SURFACE_LCL *surface,
                                DWORD *rows, DWORD *row_bytes)
{
    v9x_u16 format = 0u;
    int has_alpha = 0;
    v9x_u32 block = 0ul;

    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        surface->lpGbl->fpVidMem == 0ul ||
        surface->lpGbl->dwBlockSizeX != 0ul ||
        surface->lpGbl->lPitch <= 0l ||
        !v9x_d3d_hsw_texture_format_of(surface, &format, &has_alpha,
                                       &block) ||
        !v9x_d3d_hsw_is_bc(format)) {
        return 0;
    }
    *rows = ((DWORD)surface->lpGbl->wHeight + 3ul) / 4ul;
    *row_bytes = ((DWORD)surface->lpGbl->wWidth + 3ul) / 4ul * block;
    return *rows != 0ul && *row_bytes <= (DWORD)surface->lpGbl->lPitch;
}

/*
 * rows rows of row_bytes from one pitch to another. The tree is in the
 * aperture, which the BIOS's MTRR makes uncached: each read there is a bus
 * transaction of its own whatever its width, so a byte at a time took
 * about 2.7 ms for an average level, and the Direct3D 8 runtime uploading
 * a test's managed DXT textures through Lock held 3DMark 2001 SE's first
 * frames for 0.4 to 1.3 seconds (the M4800, 2026-12-18). A dword at a
 * time took Car Chase's first held frame from 943 ms of copying to 223;
 * eight bytes at a time, through the x87's 64-bit integer load and store
 * (exact for every bit pattern), halve the transactions again. The
 * caller's x87 state is saved around it. Each width only where both sides,
 * both pitches and the row allow it, as they do for every level the
 * engine places.
 */
#ifdef __WATCOMC__
static void v9x_d3d_hsw_copy_qword(void *to, const void *from);
#pragma aux v9x_d3d_hsw_copy_qword = \
    "fild qword ptr [esi]" \
    "fistp qword ptr [edi]" \
    parm [edi] [esi] modify exact [];
#else
static void v9x_d3d_hsw_copy_qword(void *to, const void *from)
{
    ((DWORD *)to)[0] = ((const DWORD *)from)[0];
    ((DWORD *)to)[1] = ((const DWORD *)from)[1];
}
#endif

static void v9x_d3d_hsw_copy_rows(BYTE *to, DWORD to_pitch, const BYTE *from,
                                  DWORD from_pitch, DWORD rows,
                                  DWORD row_bytes)
{
    DWORD row;
    DWORD i;

    if ((((DWORD)to | (DWORD)from | to_pitch | from_pitch | row_bytes) &
         7ul) == 0ul) {
        V9X_FPU_AREA fpu;

        v9x_fpu_save(&fpu);
        for (row = 0ul; row < rows; ++row) {
            BYTE *out = to + row * to_pitch;
            const BYTE *in = from + row * from_pitch;

            for (i = 0ul; i < row_bytes; i += 8ul) {
                v9x_d3d_hsw_copy_qword(out + i, in + i);
            }
        }
        v9x_fpu_restore(&fpu);
        return;
    }
    if ((((DWORD)to | (DWORD)from | to_pitch | from_pitch | row_bytes) &
         3ul) == 0ul) {
        for (row = 0ul; row < rows; ++row) {
            DWORD *out = (DWORD *)(to + row * to_pitch);
            const DWORD *in = (const DWORD *)(from + row * from_pitch);

            for (i = 0ul; i < row_bytes / 4ul; ++i) {
                out[i] = in[i];
            }
        }
        return;
    }
    for (row = 0ul; row < rows; ++row) {
        for (i = 0ul; i < row_bytes; ++i) {
            to[row * to_pitch + i] = from[row * from_pitch + i];
        }
    }
}

static void v9x_d3d_hsw_lock_surface(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_HSW_BC_LOCK *slot = 0;
    const BYTE *from;
    DWORD rows;
    DWORD row_bytes;
    DWORD pitch;
    DWORD n;

    /* A target drawn in its tiled shadow: its rows brought up for the
     * CPU (the shadow module above). */
    v9x_d3d_hsw_surface_access(surface, 0);
    if (!v9x_d3d_hsw_bc_level(surface, &rows, &row_bytes)) {
        return;
    }
    for (n = 0ul; n < V9X_D3D_HSW_BC_LOCKS; ++n) {
        if (v9x_d3d_hsw_bc_locks[n].surface == surface) {
            return;     /* already pointed at its linear copy */
        }
        if (slot == 0 && v9x_d3d_hsw_bc_locks[n].surface == 0) {
            slot = &v9x_d3d_hsw_bc_locks[n];
        }
    }
    if (slot == 0) {
        return;
    }
    slot->linear = (BYTE *)VirtualAlloc(0, rows * row_bytes,
                                        MEM_COMMIT | MEM_RESERVE,
                                        PAGE_READWRITE);
    if (slot->linear == 0) {
        return;
    }
    pitch = (DWORD)surface->lpGbl->lPitch;
    from = (const BYTE *)surface->lpGbl->fpVidMem;
    v9x_d3d_hsw_copy_rows(slot->linear, row_bytes, from, pitch, rows,
                          row_bytes);
    slot->surface = surface;
    slot->process = GetCurrentProcessId();
    slot->tree = surface->lpGbl->fpVidMem;
    slot->pitch = surface->lpGbl->lPitch;
    surface->lpGbl->fpVidMem = (DWORD)slot->linear;
    /* What the lock hands out is the level's blocks back to back, so its
     * lPitch is their size: DirectX 7's dwLinearSize, which a program
     * reads under DDSD_LINEARSIZE. Left as the tree's pitch, a 64 x 64
     * DXT1 said 128 bytes of its 2048 (V9XD32 T16, 2026-12-19). The
     * Direct3D 8 runtime works out its own pitch (T19Dxt1Pitch 0x10). */
    surface->lpGbl->lPitch = (LONG)(rows * row_bytes);
}

static void v9x_d3d_hsw_unlock_surface(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_HSW_BC_LOCK *slot = 0;
    BYTE *to;
    DWORD rows;
    DWORD row_bytes;
    DWORD pitch;
    DWORD n;

    /* The CPU may have written the rows: the shadow is stale. */
    v9x_d3d_hsw_surface_access(surface, 1);
    for (n = 0ul; n < V9X_D3D_HSW_BC_LOCKS; ++n) {
        if (surface != 0 && v9x_d3d_hsw_bc_locks[n].surface == surface) {
            slot = &v9x_d3d_hsw_bc_locks[n];
            break;
        }
    }
    if (slot == 0) {
        return;
    }
    surface->lpGbl->fpVidMem = slot->tree;
    surface->lpGbl->lPitch = slot->pitch;
    /* The copy lives in the process that locked; from another one only
     * the address can be put back. */
    if (slot->process == GetCurrentProcessId() &&
        v9x_d3d_hsw_bc_level(surface, &rows, &row_bytes)) {
        pitch = (DWORD)surface->lpGbl->lPitch;
        to = (BYTE *)slot->tree;
        v9x_d3d_hsw_copy_rows(to, pitch, slot->linear, row_bytes, rows,
                              row_bytes);
        (void)VirtualFree(slot->linear, 0ul, MEM_RELEASE);
    }
    slot->surface = 0;
    slot->linear = 0;
}

/* Whether the fixed-function kernels can sample a unit: not a cube, and
 * not a signed format, which only a pixel shader reads. */
static int v9x_d3d_hsw_fixed_texture(const V9X_D3D_HSW_TEXTURE *unit)
{
    return !unit->cube && !unit->volume &&
           unit->format != V9X_HSW_FMT_R8G8B8A8_SNORM &&
           unit->format != V9X_HSW_FMT_R8G8_SNORM &&
           unit->format != V9X_HSW_FMT_R5G5_SNORM_B6_UNORM &&
           unit->format != V9X_HSW_FMT_X8B8_UNORM_G8R8_SNORM;
}

/* A D24S8's stencil plane (H5f4), defined beside create_depth. */
static int v9x_d3d_hsw_has_stencil(const V9X_DD_SURFACE_LCL *surface);
static DWORD v9x_d3d_hsw_stencil_pitch(const V9X_DD_SURFACE_LCL *surface);
static DWORD v9x_d3d_hsw_stencil_offset(const V9X_DD_SURFACE_LCL *surface);

/* The draw as this engine's state, or the reason it cannot be. */
static DWORD v9x_d3d_hsw_map(const V9X_R3D_DRAW *draw,
                             V9X_D3D_HSW_STATE *state)
{
    V9X_DD_SURFACE_LCL *surface;
    DWORD offset;
    DWORD reason;
    int has_alpha = 0;
    int has_alpha1 = 0;
    v9x_u32 op;
    v9x_u8 target_disable = 0u;
    int depth_on;

    /* What the render interface states and this engine cannot draw exactly
     * (d3d_hsw_map.c): CPU levels. */
    reason = v9x_d3d_hsw_explicit_refusal(draw);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        return reason;
    }

    state->desc.stage0 = V9X_HSW_PS_DIFFUSE;
    state->desc.stage1 = V9X_HSW_PS_STAGE1_NONE;
    state->desc.fog = 0u;
    state->desc.fog_rgb[0] = 0ul;
    state->desc.fog_rgb[1] = 0ul;
    state->desc.fog_rgb[2] = 0ul;
    state->desc.specular = 0u;
    state->desc.color_key = 0ul;
    /* Ivy Bridge draws a predicated EOT write whole (hsw_ps11.c). */
    state->desc.kill_by_mask =
        (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN7_IVB) != 0ul
            ? 1u : 0u;
    state->textured = 0;
    state->depth = 0;
    state->depth_format = 0u;
    state->depth_address = 0ul;
    state->depth_pitch = 0ul;
    state->depth_function = 0u;
    state->depth_write = 0u;
    state->depth_offset_constant = 0ul;
    state->depth_offset_scale = 0ul;
    state->stencil_address = 0ul;
    state->stencil_pitch = 0ul;
    (void)v9x_d3d_hsw_stencil(&draw->stencil, 0, &state->stencil,
                              &state->stencil_ref);
    state->stencil.enable = 0u;

    /* 565, 1555, or XRGB8888 with its alpha writes off unless it is an
     * A8R8G8B8 target (target_disable, ORed into the blend state below). */
    if (!v9x_d3d_hsw_target(draw->target.format, draw->target_alpha,
                            &state->target_format, &target_disable)) {
        return V9X_D3D_HSW_REFUSE_TARGET;
    }
    if (draw->target.pitch == 0ul || draw->target.width == 0ul ||
        draw->target.height == 0ul ||
        draw->target.width > v9x_d3d_hsw_limits.target_dimension_max ||
        draw->target.height > v9x_d3d_hsw_limits.target_dimension_max) {
        return V9X_D3D_HSW_REFUSE_TARGET;
    }
    depth_on = v9x_d3d_state_depth_active(draw->depth_enable,
                                          draw->depth.object != 0,
                                          draw->depth.pitch) != 0ul;
    /* H5f4: stencil with depth off keeps the buffer bound, the depth test
     * ALWAYS with no writes, as Gen3's and the Oland's do. */
    if (depth_on || (draw->stencil.enable != 0ul &&
                     draw->depth.object != 0 && draw->depth.pitch != 0ul)) {
        surface = (V9X_DD_SURFACE_LCL *)draw->depth.object;
        /* The depth buffer is addressed at the target's extent (DW3), so
         * it must cover the target. */
        if (!v9x_d3d_hsw_depth_surface(surface, &offset) ||
            (DWORD)surface->lpGbl->wWidth < draw->target.width ||
            (DWORD)surface->lpGbl->wHeight < draw->target.height ||
            draw->depth_func < V9X_R3D_CMP_NEVER ||
            draw->depth_func > V9X_R3D_CMP_ALWAYS ||
            !v9x_d3d_hsw_depth_format(
                draw->depth.format == V9X_R3D_DEPTH_Z24X8 ? 4ul : 2ul,
                &state->depth_format)) {
            return V9X_D3D_HSW_REFUSE_DEPTH;
        }
        state->depth = 1;
        state->depth_address = v9x_d3d_hsw_vram(offset);
        state->depth_pitch = (v9x_u32)surface->lpGbl->lPitch;
        state->depth_function = v9x_d3d_hsw_compare(draw->depth_func);
        state->depth_write = draw->depth_write != 0ul ? 1u : 0u;
        if (!depth_on) {
            state->depth_function = v9x_d3d_hsw_compare(V9X_R3D_CMP_ALWAYS);
            state->depth_write = 0u;
        }
        /* H5f2: the bias, in steps of the bound buffer's format. */
        (void)v9x_d3d_hsw_depth_offset(
            draw->depth_bias, draw->slope_bias,
            draw->depth.format == V9X_R3D_DEPTH_Z24X8 ? 4ul : 2ul,
            &state->depth_offset_constant, &state->depth_offset_scale);
        /* H5f4: a D24S8's plane, and the test when the draw states one;
         * the hardware's front face is clockwise for every draw
         * (v9x_intel_hsw_sf_screen_cull). */
        if (v9x_d3d_hsw_has_stencil(surface)) {
            state->stencil_address = state->depth_address +
                                     v9x_d3d_hsw_stencil_offset(surface);
            state->stencil_pitch = v9x_d3d_hsw_stencil_pitch(surface);
            if (!v9x_d3d_hsw_stencil(&draw->stencil, 0, &state->stencil,
                                     &state->stencil_ref)) {
                return V9X_D3D_HSW_REFUSE_DEPTH;
            }
        } else if (draw->stencil.enable != 0ul) {
            return V9X_D3D_HSW_REFUSE_DEPTH;
        }
    }

    if (draw->texcoords1 != 0) {
        /* Two units (render interface step 4): each unit's combine is in
         * its color_op and alpha_op, `op` is not set (r3d.h). */
        reason = v9x_d3d_hsw_texture_unit(&draw->texture, &state->texture[0],
                                          &has_alpha);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            return reason;
        }
        reason = v9x_d3d_hsw_texture_unit(&draw->texture1,
                                          &state->texture[1], &has_alpha1);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            return reason;
        }
        /* The fixed-function kernels sample colours in two dimensions:
         * neither a cube nor a signed format. */
        if (!v9x_d3d_hsw_fixed_texture(&state->texture[0]) ||
            !v9x_d3d_hsw_fixed_texture(&state->texture[1])) {
            return V9X_D3D_HSW_REFUSE_TEXTURE;
        }
        state->desc.color_key = v9x_d3d_hsw_unit_key(draw,
                                                     &state->texture[0]);
        if (v9x_d3d_hsw_key_refused(
                draw->color_key_enable,
                v9x_d3d_hsw_texture_keyed(&draw->texture) &&
                    state->desc.color_key == 0ul,
                v9x_d3d_hsw_texture_keyed(&draw->texture1))) {
            return V9X_D3D_HSW_REFUSE_KEY;
        }
        reason = v9x_d3d_hsw_two_unit_stages(
            draw->texture.color_op, draw->texture.alpha_op, has_alpha,
            draw->texture1.color_op, draw->texture1.alpha_op, has_alpha1,
            &state->desc.stage0, &state->desc.stage1);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            return reason;
        }
        state->textured = 2;
    } else if (draw->texture.object != 0) {
        reason = v9x_d3d_hsw_texture_unit(&draw->texture, &state->texture[0],
                                          &has_alpha);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            return reason;
        }
        if (!v9x_d3d_hsw_fixed_texture(&state->texture[0])) {
            return V9X_D3D_HSW_REFUSE_TEXTURE;
        }
        state->desc.color_key = v9x_d3d_hsw_unit_key(draw,
                                                     &state->texture[0]);
        if (v9x_d3d_hsw_key_refused(
                draw->color_key_enable,
                v9x_d3d_hsw_texture_keyed(&draw->texture) &&
                    state->desc.color_key == 0ul,
                0)) {
            return V9X_D3D_HSW_REFUSE_KEY;
        }
        op = draw->texture.op;
        if (draw->texture.color_op == V9X_R3D_COLOROP_MODULATE2X &&
            v9x_d3d_hsw_modulate2x_stage(op, has_alpha,
                                         &state->desc.stage0)) {
            /* A doubled stage 0 the core stated (modulate2x). */
        } else if (draw->texture.color_op == V9X_R3D_COLOROP_INPUT) {
            /* A decal stage the core stated (color_input): the vertex's
             * colour, the texel's alpha alone or times the vertex's. A
             * texture without alpha samples At = 1. */
            state->desc.stage0 = V9X_HSW_PS_STAGE0_OPS(
                V9X_HSW_PS_OP_INPUT,
                draw->texture.alpha_op == V9X_R3D_ABI_ALPHAOP_MODULATE
                    ? V9X_HSW_PS_AOP_MODULATE
                    : V9X_HSW_PS_AOP_REPLACE);
        } else if (op == V9X_R3D_TEXOP_DECAL || op == V9X_R3D_TEXOP_COPY) {
            state->desc.stage0 = V9X_HSW_PS_TEXTURE;
        } else if (op == V9X_R3D_TEXOP_MODULATE) {
            /* D3D's rule: the texture's alpha when it has one. */
            state->desc.stage0 = has_alpha ? V9X_HSW_PS_MODULATE_TEXALPHA
                                           : V9X_HSW_PS_MODULATE;
        } else if (op == V9X_R3D_TEXOP_MODULATEALPHA) {
            state->desc.stage0 = V9X_HSW_PS_MODULATE;
        } else if (op == V9X_R3D_TEXOP_ADD && !has_alpha) {
            state->desc.stage0 = V9X_HSW_PS_ADD;
        } else {
            return V9X_D3D_HSW_REFUSE_TEXOP;
        }
        state->textured = 1;
    }

    state->desc.specular = draw->specular_enable != 0ul ? 1u : 0u;
    if (draw->fog_enable != 0ul) {
        state->desc.fog = 1u;
        state->desc.fog_rgb[0] =
            v9x_d3d_hsw_float((draw->fog_color >> 16) & 0xfful);
        state->desc.fog_rgb[1] =
            v9x_d3d_hsw_float((draw->fog_color >> 8) & 0xfful);
        state->desc.fog_rgb[2] = v9x_d3d_hsw_float(draw->fog_color & 0xfful);
    }

    state->blend.enable = 0u;
    state->blend.color_function = 0u;
    state->blend.src_factor = 0u;
    state->blend.dst_factor = 0u;
    state->blend.independent_alpha = 0u;
    state->blend.alpha_function = 0u;
    state->blend.src_alpha_factor = 0u;
    state->blend.dst_alpha_factor = 0u;
    state->blend.write_disable = 0u;
    state->blend.alpha_test = 0u;
    state->blend.alpha_function_test = 0u;
    /* An explicit draw's mask, as BLEND_STATE's write disables (the depth
     * fill measured all four, F2b); Direct3D's draws state no mask. */
    if (draw->explicit_state != 0ul) {
        state->blend.write_disable =
            v9x_d3d_hsw_write_disable(draw->write_mask);
    }
    state->blend.write_disable |= target_disable;
    state->scissor_empty = !v9x_d3d_hsw_scissor(draw, state->scissor);
    /* The factors, DirectX 9's op, factor constant and colour-write mask
     * (H5f1, d3d_hsw_map.c). */
    if (!v9x_d3d_hsw_blend(draw, &state->blend, state->blend_constant)) {
        return V9X_D3D_HSW_REFUSE_BLEND;
    }
    state->alpha_ref = 0u;
    if (draw->alpha_test_enable != 0ul) {
        if (draw->alpha_func < V9X_R3D_CMP_NEVER ||
            draw->alpha_func > V9X_R3D_CMP_ALWAYS) {
            return V9X_D3D_HSW_REFUSE_ALPHA;
        }
        state->blend.alpha_test = 1u;
        state->blend.alpha_function_test =
            v9x_d3d_hsw_compare(draw->alpha_func);
        state->alpha_ref = (v9x_u8)(draw->alpha_ref & 0xfful);
    }
    return V9X_D3D_HSW_REFUSE_NONE;
}

static void v9x_d3d_hsw_count_refusal(DWORD reason)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;

    diagnostics->m64_policy_last = reason;
    if (reason < 20ul) {
        ++diagnostics->m64_policy_counts[reason];
    }
}

/* A kernel's slot is a fixed function of its description
 * (v9x_intel_hsw_pipe_kernel_slot), so every process writes the same words
 * to the same place; the last 128 bytes of a slot stay clear for the EU's
 * prefetch past a kernel's end (V9X_HSW_PIPE_KERNEL_DWORDS). */
#define V9X_D3D_HSW_KERNEL_DWORDS V9X_HSW_PIPE_KERNEL_DWORDS

/*
 * Where a kernel is assembled before it goes to its slot: ordinary cached
 * memory. The EU encoder ORs each instruction's fields into its output
 * (hsw_eu.c), and built in place that is an uncached read and write of the
 * aperture per field - the aperture is UC by the BIOS's MTRR over
 * E0000000-FFFFFFFF (V9XBOOT.INI, boot 20). Measured on the 4570 (boot 21):
 * 16.1 us a batch in place, about 210 ns per dword produced, against 48 ns
 * per dword for the plain vertex copy. Per process, as the DLL's data is;
 * HAL callbacks run under the Win16 lock, so one draw at a time.
 */
static v9x_u32 v9x_d3d_hsw_kernel_words[V9X_D3D_HSW_KERNEL_DWORDS];

/*
 * Fixed-function kernels in any slot (2026-12-18). A description's slot
 * was a fixed function of it, and two descriptions on one slot - stage 1's
 * combines and the fog colour are not in the index - took turns in it,
 * each turn a full drain of the render engine: 34,000 drains in a 3DMark
 * 2001 SE run, a fifth of Car Chase's time. Now a kernel is looked for in
 * its home slot, then where it was last found, then in every slot; a miss
 * goes to the home slot if no batch still to run uses it, else to any slot
 * none does, and drains only when every slot is in use. A slot's use is
 * the sequence that may run it: the one after the next, the furthest a
 * draw deciding now can land in.
 */
static v9x_u8 v9x_d3d_hsw_kernel_hint[64];
static DWORD v9x_d3d_hsw_kernel_victim;

static void v9x_d3d_hsw_kernel_wanted(const struct v9x_hsw_ps_desc *desc,
                                      v9x_u32 *wanted)
{
    v9x_intel_hsw_pipe_kernel_sig(desc, wanted);
    /* A SIMD16 kernel is not a SIMD8 one (hsw_eu.c). */
    if (v9x_intel_hsw_ps_simd16_on()) {
        wanted[0] |= (v9x_u32)0x40000000ul;
    }
}

static DWORD v9x_d3d_hsw_kernel_hash(const v9x_u32 *wanted)
{
    DWORD h = wanted[0] ^ (wanted[0] >> 7) ^ (wanted[1] * 3ul) ^
              (wanted[2] * 5ul) ^ (wanted[3] * 7ul);

    return (h ^ (h >> 13) ^ (h >> 19)) & 63ul;
}

static int v9x_d3d_hsw_kernel_holds(volatile DWORD *status, DWORD kernel_slot,
                                    const v9x_u32 *wanted)
{
    v9x_u32 held[V9X_HSW_PIPE_SIG_DWORDS];

    v9x_d3d_hsw_sig_held(status, kernel_slot, held);
    return v9x_intel_hsw_pipe_kernel_sig_equal(wanted, held) == V9X_TRUE;
}

/* The slot holding these words, marked used; V9X_INTEL_HSW_KERNEL_SLOTS
 * none. */
static DWORD v9x_d3d_hsw_kernel_find(const struct v9x_hsw_ps_desc *desc,
                                     const v9x_u32 *wanted)
{
    volatile DWORD *status = v9x_d3d_hsw_status();
    DWORD hash = v9x_d3d_hsw_kernel_hash(wanted);
    DWORD found = v9x_intel_hsw_pipe_kernel_slot(desc);
    DWORD index;

    if (!v9x_d3d_hsw_kernel_holds(status, found, wanted)) {
        found = (DWORD)v9x_d3d_hsw_kernel_hint[hash];
        if (found == 0ul ||
            !v9x_d3d_hsw_kernel_holds(status, found - 1ul, wanted)) {
            found = V9X_INTEL_HSW_KERNEL_SLOTS;
            for (index = 0ul; index < V9X_INTEL_HSW_KERNEL_SLOTS; ++index) {
                if (v9x_d3d_hsw_kernel_holds(status, index, wanted)) {
                    found = index;
                    break;
                }
            }
            if (found == V9X_INTEL_HSW_KERNEL_SLOTS) {
                return found;
            }
        } else {
            found -= 1ul;
        }
    }
    v9x_d3d_hsw_kernel_hint[hash] = (v9x_u8)(found + 1ul);
    v9x_d3d_hsw_kernel_used[found] = v9x_d3d_hsw_sent(status) + 2ul;
    return found;
}

/* Whether no batch still to run may use a slot, the completion read
 * afresh once. */
static int v9x_d3d_hsw_kernel_free(DWORD kernel_slot, int *fresh)
{
    if ((LONG)(v9x_d3d_hsw_rcs_done_seen -
               v9x_d3d_hsw_kernel_used[kernel_slot]) >= 0l) {
        return 1;
    }
    if (!*fresh) {
        *fresh = 1;
        v9x_d3d_hsw_rcs_done_seen =
            v9x_d3d_hsw_status()[V9X_INTEL_HSW_STATUS_RCS_DONE];
        return (LONG)(v9x_d3d_hsw_rcs_done_seen -
                      v9x_d3d_hsw_kernel_used[kernel_slot]) >= 0l;
    }
    return 0;
}

/*
 * The kernel for a description, in its kernel slot; its offset from the
 * draw slot's state base.
 *
 * Each kernel slot's signature sits in the status page
 * (v9x_intel_hsw_pipe_kernel_sig). A slot that already holds this
 * description's words is used as it is, with no build and no copy. One that
 * holds something else - the slot index does not see the fog colour - may
 * be executing in the batch still running, so the render engine is drained
 * before the slot is rewritten.
 */
static int v9x_d3d_hsw_write_kernel(const struct v9x_hsw_ps_desc *desc,
                                    const struct v9x_hsw_pipe_slot *slot,
                                    DWORD *kernel)
{
    volatile DWORD *status = v9x_d3d_hsw_status();
    volatile DWORD *stored;
    v9x_u32 wanted[V9X_HSW_PIPE_SIG_DWORDS];
    v9x_u32 *slot_words;
    DWORD kernel_slot;
    DWORD index;
    v9x_u32 used = 0ul;
    DWORD started = V9X_TIME_BEGIN();
    int built;

    v9x_d3d_hsw_kernel_wanted(desc, wanted);
    kernel_slot = v9x_d3d_hsw_kernel_find(desc, wanted);
    if (kernel_slot < V9X_INTEL_HSW_KERNEL_SLOTS) {
        *kernel = slot->kernel_base +
                  kernel_slot * V9X_INTEL_HSW_KERNEL_SLOT;
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 1;
    }
    {
        int fresh = 0;
        DWORD index;

        kernel_slot = v9x_intel_hsw_pipe_kernel_slot(desc);
        if (!v9x_d3d_hsw_kernel_free(kernel_slot, &fresh)) {
            for (index = 0ul; index < V9X_INTEL_HSW_KERNEL_SLOTS; ++index) {
                DWORD k = (v9x_d3d_hsw_kernel_victim + index) %
                          V9X_INTEL_HSW_KERNEL_SLOTS;

                if (v9x_d3d_hsw_kernel_free(k, &fresh)) {
                    break;
                }
            }
            if (index < V9X_INTEL_HSW_KERNEL_SLOTS) {
                kernel_slot = (v9x_d3d_hsw_kernel_victim + index) %
                              V9X_INTEL_HSW_KERNEL_SLOTS;
                v9x_d3d_hsw_kernel_victim = kernel_slot + 1ul;
            } else {
                /* Every slot may still run: drained as before. A shared
                 * batch still open may run the words about to change. */
                v9x_d3d_hsw_close_open();
                if (v9x_intel_hsw_pipe_idle(
                        v9x_d3d_hsw_sent(status),
                        status[V9X_INTEL_HSW_STATUS_RCS_DONE]) != V9X_TRUE &&
                    !v9x_d3d_hsw_wait_rcs_why(1ul)) {
                    V9X_TIME_END(V9X_TIME_DECODE, started);
                    return 0;
                }
            }
        }
    }
    *kernel = slot->kernel_base + kernel_slot * V9X_INTEL_HSW_KERNEL_SLOT;
    stored = status + V9X_HSW_PIPE_SIG_STATUS_DWORD +
             kernel_slot * V9X_HSW_PIPE_SIG_DWORDS;
    v9x_d3d_hsw_kernel_used[kernel_slot] = v9x_d3d_hsw_sent(status) + 2ul;
    v9x_d3d_hsw_kernel_hint[v9x_d3d_hsw_kernel_hash(wanted)] =
        (v9x_u8)(kernel_slot + 1ul);
    built = v9x_d3d_hsw_kernel_build(v9x_d3d_hsw_kernel_words,
                                     V9X_D3D_HSW_KERNEL_DWORDS, desc,
                                     &used) == V9X_STATUS_OK;
    /* Only the words the builder produced, as building in place wrote; the
     * signature after them, so a slot is never marked for words it does not
     * yet hold. */
    if (built) {
        slot_words = v9x_d3d_hsw_reserve(
            V9X_INTEL_HSW_STATE_OFF + V9X_INTEL_HSW_KERNEL_OFF +
            kernel_slot * V9X_INTEL_HSW_KERNEL_SLOT);
        for (index = 0ul; index < used; ++index) {
            slot_words[index] = v9x_d3d_hsw_kernel_words[index];
        }
        for (index = 0ul; index < V9X_HSW_PIPE_SIG_DWORDS; ++index) {
            stored[index] = wanted[index];
            v9x_d3d_hsw_sig_copy[kernel_slot][index] = wanted[index];
        }
        v9x_d3d_hsw_sig_known[kernel_slot] = 1u;
    }
    /* Haswell times the kernel build in the Gen3 decode bucket (TimeDecode
     * in V9XTRACE): the per-batch cost split of 2026-10-18. */
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return built;
}

/* The draw's state in its slot: the target and texture surfaces, the
 * binding table, the sampler, blend, CC and depth-stencil state, the zeroed
 * border colour, and the kernel. */
/* The texture a state write refused, and at which step (see the reason
 * definitions above). */
static void v9x_d3d_hsw_note_texture(const V9X_D3D_HSW_TEXTURE *texture,
                                     DWORD unit, DWORD step)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;

    diagnostics->mga_texture_refused_last_bits = (DWORD)texture->format;
    diagnostics->mga_texture_refused_last_size =
        ((DWORD)texture->width << 16) | (DWORD)texture->height;
    diagnostics->mga_texture_refused_last_pitch = texture->pitch;
    diagnostics->mga_texture_refused_last_vidmem = texture->address;
    diagnostics->mga_texture_refused_last_flags =
        (unit << 12) | (step << 8) | (DWORD)texture->levels;
    diagnostics->mga_texture_refused_last_alpha =
        ((DWORD)texture->sampler.mip_filter << 16) |
        ((DWORD)texture->sampler.mag_filter << 8) |
        (DWORD)texture->sampler.min_filter;
}

/* Zero, or the V9X_D3D_HSW_REFUSE_* reason for the block that would not
 * encode. */
/*
 * Where a draw's fragment state goes, as offsets from the slot's state
 * base. Every draw but a T&L batch's later segments uses the fixed layout
 * E's offsets give (v9x_d3d_hsw_layout_shade); those segments get their
 * own (v9x_d3d_hsw_segment_layout, step 3b).
 */
typedef struct v9x_d3d_hsw_layout {
    DWORD binding_table;
    DWORD tex_surface[2];
    DWORD sampler;
    DWORD blend;
    DWORD cc;
    DWORD ds;
    /* The samplers' border colours, 32 bytes each (H5f3). */
    DWORD border;
} V9X_D3D_HSW_LAYOUT;

static const V9X_D3D_HSW_LAYOUT v9x_d3d_hsw_layout_shade = {
    V9X_HSW_SHADE_BINDING_TABLE(0),
    { V9X_HSW_SHADE_TEX_SURFACE(0), V9X_HSW_SHADE_TEX_SURFACE(1) },
    V9X_HSW_SHADE_SAMPLER,
    V9X_HSW_SHADE_BLEND_ALPHA_TEST,
    V9X_HSW_SHADE_CC,
    V9X_D3D_HSW_DS_OFF,
    V9X_HSW_SHADE_BORDER_COLOR
};

static DWORD v9x_d3d_hsw_write_state_at(const V9X_R3D_DRAW *draw,
                                        const V9X_D3D_HSW_STATE *state,
                                        const struct v9x_hsw_pipe_slot *slot,
                                        const V9X_D3D_HSW_LAYOUT *layout,
                                        DWORD *kernel);

static DWORD v9x_d3d_hsw_write_state(const V9X_R3D_DRAW *draw,
                                     const V9X_D3D_HSW_STATE *state,
                                     const struct v9x_hsw_pipe_slot *slot,
                                     DWORD *kernel)
{
    return v9x_d3d_hsw_write_state_at(draw, state, slot,
                                      &v9x_d3d_hsw_layout_shade, kernel);
}

/*
 * H5f3: sampler n's border colour, 32 bytes at base + 32 n (Gen7's four
 * floats, red first, 32-byte aligned, as Mesa's i965 writes a non-integer
 * format's on Ivy Bridge and Haswell), and the pointer its SAMPLER_STATE
 * takes. Gen6's colour is 12 dwords: there every sampler keeps the one
 * transparent black at V9X_HSW_SHADE_BORDER_COLOR, the caller having
 * zeroed it, as before H5f3.
 */
#define V9X_D3D_HSW_BORDER_SLOT 32ul

static v9x_u32 v9x_d3d_hsw_write_border(v9x_u32 *image, v9x_u32 base,
                                        DWORD index, v9x_u32 colour)
{
    v9x_u32 at = base + index * V9X_D3D_HSW_BORDER_SLOT;
    v9x_u32 floats[4];
    DWORD word;

    if (v9x_d3d_hsw_on_gen6()) {
        return V9X_HSW_SHADE_BORDER_COLOR;
    }
    v9x_d3d_hsw_border_floats(colour, floats);
    for (word = 0ul; word < 4ul; ++word) {
        image[at / 4ul + word] = floats[word];
        image[at / 4ul + 4ul + word] = 0ul;
    }
    return at;
}

/* DEPTH_STENCIL_STATE at ds and the stencil reference into the
 * COLOR_CALC_STATE already written at cc (H5f4); 1 when both took. */
static int v9x_d3d_hsw_write_ds(v9x_u32 *image, v9x_u32 ds, v9x_u32 cc,
                                const V9X_D3D_HSW_STATE *state)
{
    v9x_u32 built_ds[3];
    v9x_u32 built_cc[6];

    /* Both built here and copied (v9x_d3d_hsw_put_words): the stencil
     * reference was set in the COLOR_CALC_STATE already in the slot, a
     * read back of write-combining memory. The CC state is the one its
     * caller wrote, from the same fields. */
    if (v9x_intel_hsw_depth_stencil(built_ds, 1u, state->depth_function,
                                    state->depth_write) != V9X_STATUS_OK ||
        v9x_intel_hsw_depth_stencil_ops(built_ds, &state->stencil) !=
            V9X_STATUS_OK ||
        v9x_intel_hsw_cc_state(built_cc, state->alpha_ref,
                               state->blend_constant) != V9X_STATUS_OK ||
        v9x_intel_hsw_cc_stencil_ref(built_cc, state->stencil_ref) !=
            V9X_STATUS_OK) {
        return 0;
    }
    v9x_d3d_hsw_put_words(image + ds / 4ul, built_ds, 3ul);
    v9x_d3d_hsw_put_words(image + cc / 4ul, built_cc, 6ul);
    return 1;
}

static DWORD v9x_d3d_hsw_write_state_at(const V9X_R3D_DRAW *draw,
                                        const V9X_D3D_HSW_STATE *state,
                                        const struct v9x_hsw_pipe_slot *slot,
                                        const V9X_D3D_HSW_LAYOUT *layout,
                                        DWORD *kernel)
{
    v9x_u32 *image = v9x_d3d_hsw_reserve(slot->state_off);
    v9x_u32 *table;
    const V9X_D3D_HSW_TEXTURE *texture;
    struct v9x_hsw_sampler sampler;
    v9x_u32 built[8];
    v9x_u32 cc[6];
    v9x_u32 ds[3];
    DWORD index;

    if (v9x_d3d_hsw_target_surface(image + V9X_HSW_DRAW_RT_SURFACE(0) / 4ul,
                                   draw, state->target_format) !=
        V9X_STATUS_OK) {
        return V9X_D3D_HSW_REFUSE_TARGET_STATE;
    }
    table = image + layout->binding_table / 4ul;
    table[0] = V9X_HSW_DRAW_RT_SURFACE(0);
    table[1] = layout->tex_surface[0];
    table[2] = layout->tex_surface[0];
    for (index = 0ul; index < V9X_D3D_HSW_BORDER_BYTES / 4ul; ++index) {
        image[layout->border / 4ul + index] = 0ul;
    }
    /* Unit n's surface at E's texture n, its sampler n after the first
     * (the kernel's TEX1 reads binding 2, sampler 1: hsw_eu.c), its border
     * colour the nth in the 64 bytes (H5f3). */
    for (index = 0ul; index < (DWORD)state->textured; ++index) {
        texture = &state->texture[index];
        sampler = texture->sampler;
        sampler.border_color_pointer = v9x_d3d_hsw_write_border(
            image, layout->border, index, texture->border);
        if (v9x_d3d_hsw_surface(
                built, texture->format, texture->address, texture->width,
                texture->height, texture->pitch) != V9X_STATUS_OK) {
            v9x_d3d_hsw_note_texture(texture, index, 1ul);
            return V9X_D3D_HSW_REFUSE_TEXTURE_STATE;
        }
        if (texture->levels > 1u &&
            v9x_d3d_hsw_surface_levels(built, texture->levels) !=
                V9X_STATUS_OK) {
            v9x_d3d_hsw_note_texture(texture, index, 2ul);
            return V9X_D3D_HSW_REFUSE_TEXTURE_STATE;
        }
        v9x_d3d_hsw_put_words(image + layout->tex_surface[index] / 4ul,
                              built, V9X_D3D_HSW_SURFACE_DWORDS);
        if (v9x_d3d_hsw_sampler_state(
                image + (layout->sampler +
                         index * V9X_HSW_SAMPLER_BYTES) / 4ul,
                &sampler) != V9X_STATUS_OK) {
            v9x_d3d_hsw_note_texture(texture, index, 3ul);
            return V9X_D3D_HSW_REFUSE_TEXTURE_STATE;
        }
    }
    if (state->textured == 2) {
        table[2] = layout->tex_surface[1];
    }
    if (!state->textured) {
        /* An untextured kernel samples nothing, but the binding table still
         * names a surface: the target's. */
        table[1] = V9X_HSW_DRAW_RT_SURFACE(0);
        table[2] = V9X_HSW_DRAW_RT_SURFACE(0);
    }
    if (v9x_intel_hsw_blend(image + layout->blend / 4ul,
                            &state->blend) != V9X_STATUS_OK ||
        v9x_intel_hsw_cc_state(cc, state->alpha_ref,
                               state->blend_constant) != V9X_STATUS_OK) {
        return V9X_D3D_HSW_REFUSE_COLOUR_STATE;
    }
    if (state->depth) {
        if (v9x_intel_hsw_depth_stencil(ds, 1u, state->depth_function,
                                        state->depth_write) !=
                V9X_STATUS_OK ||
            v9x_intel_hsw_depth_stencil_ops(ds, &state->stencil) !=
                V9X_STATUS_OK ||
            v9x_intel_hsw_cc_stencil_ref(cc, state->stencil_ref) !=
                V9X_STATUS_OK) {
            return V9X_D3D_HSW_REFUSE_COLOUR_STATE;
        }
        v9x_d3d_hsw_put_words(image + layout->ds / 4ul, ds, 3ul);
    }
    if (state->desc.color_key != 0ul) {
        ++v9x_hal->d3d_diagnostics.color_key_draws;
    }
    v9x_d3d_hsw_put_words(image + layout->cc / 4ul, cc, 6ul);
    if (!v9x_d3d_hsw_write_kernel(&state->desc, slot, kernel)) {
        return V9X_D3D_HSW_REFUSE_STATE;
    }
    return V9X_D3D_HSW_REFUSE_NONE;
}

/*
 * Whether a description's kernel fits a kernel slot. A two-stage
 * DECALALPHA beside fog or specular does not (test_intel_hsw_pipe.c), and
 * is better declined by accepts - the core then draws stage 0 alone and
 * counts it - than refused by the draw it was accepted for. Built once per
 * signature change into the same cached scratch write_state assembles in;
 * the Win16 lock serialises both.
 */
static int v9x_d3d_hsw_kernel_fits(const struct v9x_hsw_ps_desc *desc)
{
    static v9x_u32 checked[V9X_HSW_PIPE_SIG_DWORDS];
    static int checked_valid;
    static int checked_fits;
    v9x_u32 wanted[V9X_HSW_PIPE_SIG_DWORDS];
    v9x_u32 used = 0ul;
    DWORD index;

    v9x_intel_hsw_pipe_kernel_sig(desc, wanted);
    /* A SIMD16 kernel is not a SIMD8 one (hsw_eu.c). */
    if (v9x_intel_hsw_ps_simd16_on()) {
        wanted[0] |= (v9x_u32)0x40000000ul;
    }
    if (checked_valid &&
        v9x_intel_hsw_pipe_kernel_sig_equal(wanted, checked) == V9X_TRUE) {
        return checked_fits;
    }
    checked_fits = v9x_d3d_hsw_kernel_build(v9x_d3d_hsw_kernel_words,
                                            V9X_D3D_HSW_KERNEL_DWORDS,
                                            desc, &used) ==
                   V9X_STATUS_OK;
    for (index = 0ul; index < V9X_HSW_PIPE_SIG_DWORDS; ++index) {
        checked[index] = wanted[index];
    }
    checked_valid = 1;
    return checked_fits;
}

static int v9x_d3d_hsw_accepts(const V9X_R3D_DRAW *draw)
{
    V9X_D3D_HSW_STATE state;

    if (draw == 0 || v9x_hal == 0 ||
        v9x_d3d_hsw_map(draw, &state) != V9X_D3D_HSW_REFUSE_NONE) {
        return 0;
    }
    return state.textured != 2 || v9x_d3d_hsw_kernel_fits(&state.desc);
}

/* The batch's description of a mapped Direct3D draw of TL triangles:
 * sequential, unculled; the indexed path fills in its own fields. */
static void v9x_d3d_hsw_draw_desc(const V9X_R3D_DRAW *draw,
                                  const V9X_D3D_HSW_STATE *state,
                                  struct v9x_hsw_draw *d)
{
    d->binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    d->width = (v9x_u16)draw->target.width;
    d->height = (v9x_u16)draw->target.height;
    d->attributes = V9X_HSW_SHADE_ATTRIBUTES;
    d->blend = V9X_HSW_SHADE_BLEND_ALPHA_TEST;
    d->cc = V9X_HSW_SHADE_CC;
    d->sampler = V9X_HSW_SHADE_SAMPLER;
    /* With a depth buffer, the batch emits it after Vol 2b's stall, flush
     * and stall, and the whole draw runs under the depth-stencil state;
     * without one the buffer is NULL. */
    d->depth_buffer = state->depth ? state->depth_address : 0ul;
    d->depth_clear = 0ul;
    d->depth_test = state->depth ? V9X_D3D_HSW_DS_OFF : 0ul;
    d->depth_key = state->depth
                       ? 1ul | ((v9x_u32)state->depth_function << 1) |
                             ((v9x_u32)state->depth_write << 4) |
                             ((v9x_u32)state->stencil.enable << 5) |
                             ((v9x_u32)state->stencil_ref << 8)
                       : 0ul;
    d->tl_vertices = 1u;
    d->flat = 0u;   /* the core copies the first vertex's colours */
    d->depth_format = state->depth ? state->depth_format : (v9x_u8)0u;
    d->depth_pitch = state->depth_pitch;
    d->depth_only = 0u;
    d->scissor = 1u;
    d->scissor_x0 = (v9x_u16)state->scissor[0];
    d->scissor_y0 = (v9x_u16)state->scissor[1];
    d->scissor_x1 = (v9x_u16)state->scissor[2];
    d->scissor_y1 = (v9x_u16)state->scissor[3];
    d->tl_uv1 = state->textured == 2 ? 1u : 0u;
    d->indices = 0ul;
    d->index_count = 0ul;
    d->strip = 0u;
    d->cull = V9X_HSW_DRAW_CULL_NONE;
    d->alpha_test = state->blend.alpha_test != 0u ||
                            state->desc.color_key != 0ul
                        ? 1u : 0u;
    d->depth_offset_constant = state->depth_offset_constant;
    d->depth_offset_scale = state->depth_offset_scale;
    /* H5f4: a D24S8's plane bound while the depth is; written when the
     * test is on with a write mask. */
    d->stencil_buffer = state->depth ? state->stencil_address : 0ul;
    d->stencil_pitch = state->stencil_pitch;
    d->stencil_write = state->stencil.enable != 0u &&
                               state->stencil.write_mask != 0u
                           ? 1u : 0u;
}

/*
 * The guard band (HSW PRM Vol 7, "Vertex XY Clamping and Quantization"):
 * screen-space vertices are clamped to [-32K, 32K-1], and an object whose
 * bounding box exceeds 8K in x or y is not rendered as intended, so
 * software must clip it. Pixels outside the drawing rectangle, which is
 * the target or the explicit scissor, are not drawn ("Drawing Rectangle
 * Clipping"). So a triangle inside +/- coordinate_limit (8192, well inside
 * the clamp) whose span is under 8K is drawn as it is; one whose span
 * reaches 8K is clipped; one past the band is refused, though the core's
 * clipper could cut it (docs\issues\2026-12-23-gen3-dx8-drops-triangles-
 * past-the-limit.md).
 */
#define V9X_D3D_HSW_SPAN_LIMIT 8192.0f
#define V9X_D3D_HSW_GUARD_DRAW 0
#define V9X_D3D_HSW_GUARD_CLIP 1
#define V9X_D3D_HSW_GUARD_DROP 2

/* Finite, from the bits: Open Watcom's x87 compares do not see NaN
 * (docs\decisions\2026-09-25-nan-detection-in-the-z-conversion.md). */
#define V9X_D3D_HSW_EXPONENT_MASK 0x7f800000ul

static int v9x_d3d_hsw_finite(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;

    convert.value = value;
    return (convert.bits & V9X_D3D_HSW_EXPONENT_MASK) !=
           V9X_D3D_HSW_EXPONENT_MASK;
}

static int v9x_d3d_hsw_guard(const V9X_R3D_VERTEX *triangle)
{
    float limit = v9x_d3d_hsw_limits.coordinate_limit;
    float left = triangle[0].sx;
    float right = triangle[0].sx;
    float top = triangle[0].sy;
    float bottom = triangle[0].sy;
    DWORD index;

    for (index = 0ul; index < 3ul; ++index) {
        float x = triangle[index].sx;
        float y = triangle[index].sy;

        if (!v9x_d3d_hsw_finite(x) || !v9x_d3d_hsw_finite(y) ||
            !(x >= -limit && x < limit && y >= -limit && y < limit)) {
            return V9X_D3D_HSW_GUARD_DROP;
        }
        if (x < left) {
            left = x;
        }
        if (x > right) {
            right = x;
        }
        if (y < top) {
            top = y;
        }
        if (y > bottom) {
            bottom = y;
        }
    }
    if (right - left < V9X_D3D_HSW_SPAN_LIMIT &&
        bottom - top < V9X_D3D_HSW_SPAN_LIMIT) {
        return V9X_D3D_HSW_GUARD_DRAW;
    }
    return V9X_D3D_HSW_GUARD_CLIP;
}

/* One 32-byte TL vertex into the vertex area. */
static v9x_u32 *v9x_d3d_hsw_put_vertex(v9x_u32 *target,
                                       const V9X_R3D_VERTEX *vertex)
{
    const v9x_u32 *words = (const v9x_u32 *)vertex;
    DWORD index;

    for (index = 0ul; index < V9X_HSW_TL_VERTEX_BYTES / 4ul; ++index) {
        *target++ = words[index];
    }
    return target;
}

/*
 * Draws sharing one batch (2026-12-17). Every draw was a batch of its own:
 * the whole pipeline set up, then drained by the end's CS stall, at about
 * 5.5 M batches a 3DMark 2001 SE run. A fixed-function draw on Haswell that
 * need not wait for itself now goes into the batch still open in its slot
 * when that batch draws to the same target, depth buffer and rectangle: its
 * state in a block of its own after the slot's first draw's, its vertices
 * after the batch's, and only the commands a draw changes
 * (v9x_intel_hsw_draw_append). The batch is submitted when the render
 * engine has under two batches left to run, so it is never starved; when
 * its slot is full; and before anything else takes a slot or waits for the
 * engine (v9x_d3d_hsw_close_open, which eng_hsw.c's idle wait calls too).
 * V9XHAL's statics are shared by every process, as the slots are.
 */
#define V9X_D3D_HSW_SUB_FIRST      0x2000ul
#define V9X_D3D_HSW_SUB_BYTES      0x200ul
/* A T&L draw's viewports after its fragment state in the same block, and
 * the room for the push constants of a batch's T&L draws (the slot's T&L
 * area after the normals). */
#define V9X_D3D_HSW_SUB_SF_CLIP      0x180ul
#define V9X_D3D_HSW_SUB_CC_VIEWPORT  0x1c0ul
#define V9X_D3D_HSW_VS_CONSTANT_ROOM 0x6800ul
#define V9X_D3D_HSW_OPEN_DRAWS_MAX 32ul
/*
 * A batch of T&L draws under PS 1.x kernels (v9x_d3d_hsw_draw_shader_tnl,
 * 2026-12-19): its kind for v9x_d3d_hsw_join (0 pre-transformed, 1 T&L),
 * and a joining draw's block - binding table, four surfaces and
 * samplers, blend, CC, depth-stencil, viewports and the kernel's push
 * constants (V9X_HSW_PS11_CONST_DWORDS).
 */
#define V9X_D3D_HSW_JOIN_PS11       2
/*
 * And under a DirectX 9 pixel shader's kernel (draw_vs11_shader9,
 * 2026-12-21): a joining draw's block holds sixteen samplers' surfaces,
 * states and border colours, the eighteen-entry binding table, blend, CC,
 * depth-stencil, viewports and the 2.0 kernel's push constants.
 */
#define V9X_D3D_HSW_JOIN_PS20       3
#define V9X_D3D_HSW_P9SUB_BYTES     0xa00ul
#define V9X_D3D_HSW_P9SUB_TABLE     0x000ul
#define V9X_D3D_HSW_P9SUB_SURFACE   0x060ul
#define V9X_D3D_HSW_P9SUB_SAMPLER   0x260ul
#define V9X_D3D_HSW_P9SUB_BORDER    0x360ul
#define V9X_D3D_HSW_P9SUB_BLEND     0x580ul
#define V9X_D3D_HSW_P9SUB_CC        0x5c0ul
#define V9X_D3D_HSW_P9SUB_DS        0x600ul
#define V9X_D3D_HSW_P9SUB_SF_CLIP   0x640ul
#define V9X_D3D_HSW_P9SUB_CC_VP     0x680ul
#define V9X_D3D_HSW_P9SUB_CONSTANTS 0x6a0ul
#define V9X_D3D_HSW_PSUB_BYTES      0x400ul
#define V9X_D3D_HSW_PSUB_TABLE      0x000ul
#define V9X_D3D_HSW_PSUB_SURFACE    0x020ul
#define V9X_D3D_HSW_PSUB_SAMPLER    0x0a0ul
#define V9X_D3D_HSW_PSUB_BLEND      0x100ul
#define V9X_D3D_HSW_PSUB_CC         0x140ul
#define V9X_D3D_HSW_PSUB_DS         0x180ul
#define V9X_D3D_HSW_PSUB_SF_CLIP    0x1c0ul
#define V9X_D3D_HSW_PSUB_CC_VP      0x200ul
#define V9X_D3D_HSW_PSUB_CONSTANTS  0x240ul
typedef char v9x_d3d_hsw_assert_psub[
    V9X_D3D_HSW_PSUB_CONSTANTS + V9X_HSW_PS11_CONST_DWORDS * 4ul <=
        V9X_D3D_HSW_PSUB_BYTES &&
    (V9X_D3D_HSW_PSUB_BYTES % V9X_D3D_HSW_SUB_BYTES) == 0ul ? 1 : -1];
typedef char v9x_d3d_hsw_assert_p9sub[
    V9X_D3D_HSW_P9SUB_TABLE + 4ul * (V9X_HSW_PS20_PULL_ENTRY + 1ul) <=
        V9X_D3D_HSW_P9SUB_SURFACE &&
    V9X_D3D_HSW_P9SUB_SURFACE + 16ul * 0x20ul <= V9X_D3D_HSW_P9SUB_SAMPLER &&
    V9X_D3D_HSW_P9SUB_SAMPLER + 16ul * V9X_HSW_SAMPLER_BYTES <=
        V9X_D3D_HSW_P9SUB_BORDER &&
    V9X_D3D_HSW_P9SUB_BORDER + 16ul * 32ul <= V9X_D3D_HSW_P9SUB_BLEND &&
    V9X_D3D_HSW_P9SUB_CONSTANTS + V9X_HSW_PS20_CONST_DWORDS * 4ul <=
        V9X_D3D_HSW_P9SUB_BYTES &&
    (V9X_D3D_HSW_P9SUB_BYTES % V9X_D3D_HSW_SUB_BYTES) == 0ul ? 1 : -1];
/* Dwords a draw's commands and the batch's end may take, with margin. */
#define V9X_D3D_HSW_APPEND_DWORDS  200ul

typedef struct v9x_d3d_hsw_open {
    int open;
    /* Which batch this is: a T&L draw's vertices copied into it are
     * reused by a later draw of it (v9x_d3d_hsw_vcopy). */
    DWORD gen;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    DWORD state_next;
    DWORD vertex_next;
    DWORD draws;
    DWORD cc;
    v9x_u32 rt[8];
    struct v9x_hsw_draw key;
    /* A batch of T&L draws (draw_tnl_fvf), and where in the slot's T&L
     * area the next draw's push constants go. */
    int vs;
    DWORD tnl_next;
    /* The last T&L draw's push constants: their serial (the core's, 0
     * none), graphics address and size, reused by a draw with the same. */
    DWORD constants_serial;
    DWORD constants_gfx;
    v9x_u8 constants_grfs;
    /*
     * The last T&L draw's fragment state and viewport, and where its block
     * put them (2026-12-19): a draw with the same bytes takes the same
     * block. Every joining draw wrote a block of its own, and a batch
     * closed when its slot's state area was full - 228,000 of 3DMark 2001
     * SE's 2 million batches (the census's jn5) - while the draws in it
     * mostly changed only their vertices and constants.
     */
    int same_valid;
    V9X_D3D_HSW_STATE same_state;
    v9x_u32 same_vp[7];
    DWORD same_kernel;
    DWORD same_binding;
    DWORD same_sampler;
    DWORD same_blend;
    DWORD same_cc;
    DWORD same_ds;
    DWORD same_sf;
    DWORD same_ccvp;
} V9X_D3D_HSW_OPEN;

static V9X_D3D_HSW_OPEN v9x_d3d_hsw_open;

/* What a draw about to join one: 0 none, 1 opens it, 2 joins it. */
#define V9X_D3D_HSW_JOIN_NONE   0
#define V9X_D3D_HSW_JOIN_OPEN   1
#define V9X_D3D_HSW_JOIN_APPEND 2

static int v9x_d3d_hsw_submit(const struct v9x_hsw_pipe_slot *slot, int wait);
static int v9x_d3d_hsw_wait_slot(struct v9x_hsw_pipe_slot *slot);
static DWORD v9x_d3d_hsw_write_state(const V9X_R3D_DRAW *draw,
                                     const V9X_D3D_HSW_STATE *state,
                                     const struct v9x_hsw_pipe_slot *slot,
                                     DWORD *kernel);

/* The open batch's end and submission. Its draws are lost if the end does
 * not fit or the ring refuses, which room checked on every join prevents;
 * counted as a refused submission. */
void v9x_d3d_hsw_close_open(void)
{
    V9X_D3D_HSW_OPEN *o = &v9x_d3d_hsw_open;

    if (!o->open) {
        return;
    }
    o->open = 0;
    if (v9x_intel_hsw_draw_close(&o->batch, o->cc, V9X_D3D_HSW_CRUMB_GFX,
                                 o->draws) != V9X_STATUS_OK ||
        !V9X_D3D_HSW_SUBMIT(1, &o->slot, 0)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
    }
}

/* Whether a kernel's slot already holds its words: a draw whose kernel
 * would have to be rewritten drains the engine, so it never joins. */
static int v9x_d3d_hsw_kernel_current(const struct v9x_hsw_ps_desc *desc)
{
    v9x_u32 wanted[V9X_HSW_PIPE_SIG_DWORDS];

    v9x_d3d_hsw_kernel_wanted(desc, wanted);
    return v9x_d3d_hsw_kernel_find(desc, wanted) <
           V9X_INTEL_HSW_KERNEL_SLOTS;
}

static int v9x_d3d_hsw_same_batch(const struct v9x_hsw_draw *a,
                                  const struct v9x_hsw_draw *b)
{
    return a->width == b->width && a->height == b->height &&
           a->attributes == b->attributes &&
           a->tl_vertices == b->tl_vertices &&
           a->depth_buffer == b->depth_buffer &&
           a->depth_format == b->depth_format &&
           a->depth_pitch == b->depth_pitch &&
           a->stencil_buffer == b->stencil_buffer &&
           a->stencil_pitch == b->stencil_pitch &&
           a->stencil_write == b->stencil_write &&
           a->scissor == b->scissor && a->scissor_x0 == b->scissor_x0 &&
           a->scissor_y0 == b->scissor_y0 && a->scissor_x1 == b->scissor_x1 &&
           a->scissor_y1 == b->scissor_y1 && a->flat == b->flat &&
           a->depth_only == b->depth_only && a->depth_clear == b->depth_clear;
}

/*
 * Whether this draw goes into a shared batch, and where its vertices go
 * (a reserve offset, with `room` bytes there). JOIN_OPEN has taken the
 * next sequence's slot. A batch it cannot join is closed first.
 */
/* Join outcomes for the T&L census: 0 a draw that waits after, 1 its
 * kernel not held, 2 T&L against not, 3 another target or key, 4 draws,
 * 5 state room, 6 batch room, 7 vertex room, 8 joined, 9 opened; 10 the
 * open batch closed by join_hold (engine short of work), 11 by anything
 * else. */
DWORD v9x_d3d_hsw_joins[12];

static int v9x_d3d_hsw_join(const V9X_R3D_DRAW *draw,
                            const V9X_D3D_HSW_STATE *state,
                            const struct v9x_hsw_draw *d, int wait_after,
                            DWORD *vertex_at, DWORD *room, int vs)
{
    V9X_D3D_HSW_OPEN *o = &v9x_d3d_hsw_open;
    v9x_u32 rt[8];
    DWORD index;
    /* A PS 1.x draw (vs 2) has no fixed-function kernel to hold, and
     * takes a larger block (V9X_D3D_HSW_PSUB_BYTES). */
    int fixed = vs != V9X_D3D_HSW_JOIN_PS11 && vs != V9X_D3D_HSW_JOIN_PS20;
    DWORD sub = vs == V9X_D3D_HSW_JOIN_PS20 ? V9X_D3D_HSW_P9SUB_BYTES
              : fixed ? V9X_D3D_HSW_SUB_BYTES : V9X_D3D_HSW_PSUB_BYTES;

    if (wait_after) {
        ++v9x_d3d_hsw_joins[0];
    } else if (fixed && !v9x_d3d_hsw_kernel_current(&state->desc)) {
        ++v9x_d3d_hsw_joins[1];
    }
    if (wait_after || !v9x_d3d_hsw_on_gen7() ||
        (v9x_hal->hsw_flush_omit & V9X_HSW_NO_SHARED_BATCHES) != 0ul ||
        (fixed && !v9x_d3d_hsw_kernel_current(&state->desc))) {
        v9x_d3d_hsw_close_open();
        return V9X_D3D_HSW_JOIN_NONE;
    }
    /* The target as this draw would describe it; finding its shadow may
     * copy, which closes the open batch. */
    if (v9x_d3d_hsw_target_surface(rt, draw, state->target_format) !=
        V9X_STATUS_OK) {
        v9x_d3d_hsw_close_open();
        return V9X_D3D_HSW_JOIN_NONE;
    }
    if (o->open) {
        int same = o->vs == vs && v9x_d3d_hsw_same_batch(&o->key, d);

        for (index = 0ul; index < 8ul && same; ++index) {
            same = o->rt[index] == rt[index];
        }
        if (same && o->draws < V9X_D3D_HSW_OPEN_DRAWS_MAX &&
            o->state_next + sub <= o->slot.state_area &&
            o->batch.capacity - o->batch.used >= V9X_D3D_HSW_APPEND_DWORDS &&
            o->vertex_next < o->slot.vertex_area) {
            *vertex_at = o->slot.vertex_off + o->vertex_next;
            *room = o->slot.vertex_area - o->vertex_next;
            ++v9x_d3d_hsw_joins[8];
            return V9X_D3D_HSW_JOIN_APPEND;
        }
        ++v9x_d3d_hsw_joins[!same ? (o->vs != vs ? 2 : 3)
                            : o->draws >= V9X_D3D_HSW_OPEN_DRAWS_MAX ? 4
                            : o->state_next + sub > o->slot.state_area
                                ? 5
                            : o->vertex_next >= o->slot.vertex_area ? 7 : 6];
        v9x_d3d_hsw_close_open();
    }
    if (!v9x_d3d_hsw_wait_slot(&o->slot)) {
        return V9X_D3D_HSW_JOIN_NONE;
    }
    ++v9x_d3d_hsw_joins[9];
    o->same_valid = 0;
    for (index = 0ul; index < 8ul; ++index) {
        o->rt[index] = rt[index];
    }
    *vertex_at = o->slot.vertex_off;
    *room = o->slot.vertex_bytes;
    return V9X_D3D_HSW_JOIN_OPEN;
}

/* The open batch is held only while the engine has two batches or more
 * to run, and while it has room for draws. */
/* The completion is an uncached read: one taken every other draw while
 * the last one read says the engine is busy (a stale completion only
 * overstates the work left, 2026-12-18). */
static DWORD v9x_d3d_hsw_hold_reads;

static void v9x_d3d_hsw_join_hold(void)
{
    V9X_D3D_HSW_OPEN *o = &v9x_d3d_hsw_open;
    volatile DWORD *status = v9x_d3d_hsw_status();
    DWORD limit = (v9x_hal->hsw_flush_omit & V9X_HSW_HOLD_4) != 0ul ? 4ul :
                  (v9x_hal->hsw_flush_omit & V9X_HSW_HOLD_1) != 0ul ? 1ul : 2ul;
    DWORD sent = v9x_d3d_hsw_sent(status);

    if ((DWORD)(sent - v9x_d3d_hsw_rcs_done_seen) >= limit &&
        (++v9x_d3d_hsw_hold_reads & 1ul) != 0ul) {
        v9x_d3d_hsw_rcs_done_seen = status[V9X_INTEL_HSW_STATUS_RCS_DONE];
    }
    if ((DWORD)(sent - v9x_d3d_hsw_rcs_done_seen) < limit ||
        o->draws >= V9X_D3D_HSW_OPEN_DRAWS_MAX) {
        ++v9x_d3d_hsw_joins[10];
        v9x_d3d_hsw_close_open();
    }
}

/*
 * The draw's state and commands into the batch `mode` said, its vertices
 * (`used` bytes, and d's vertex and index addresses) already written. 1 when
 * the draw is in; 0 refused, nothing of it in the batch.
 */
static int v9x_d3d_hsw_join_draw(const V9X_R3D_DRAW *draw,
                                 const V9X_D3D_HSW_STATE *state,
                                 struct v9x_hsw_draw *d, int mode,
                                 DWORD used)
{
    V9X_D3D_HSW_OPEN *o = &v9x_d3d_hsw_open;
    V9X_D3D_HSW_LAYOUT layout;
    DWORD kernel = 0ul;
    DWORD base;
    DWORD reason;

    if (mode == V9X_D3D_HSW_JOIN_OPEN) {
        reason = v9x_d3d_hsw_write_state(draw, state, &o->slot, &kernel);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return 0;
        }
        d->kernel = kernel;
        v9x_intel_hsw_batch_init(&o->batch,
                                 v9x_d3d_hsw_reserve(o->slot.batch_off),
                                 o->slot.batch_bytes / 4ul);
        if (v9x_intel_hsw_draw_workload_open(
                &o->batch, V9X_D3D_HSW_GFX(o->slot.state_off),
                o->slot.state_span, d) != V9X_STATUS_OK) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
            return 0;
        }
        o->key = *d;
        o->state_next = V9X_D3D_HSW_SUB_FIRST;
        o->vertex_next = 0ul;
        o->draws = 0ul;
        o->vs = 0;
        o->tnl_next = 0ul;
        o->open = 1;
        ++o->gen;
    } else {
        base = o->state_next;
        layout.binding_table = base;
        layout.tex_surface[0] = base + 0x20ul;
        layout.tex_surface[1] = base + 0x40ul;
        layout.sampler = base + 0x60ul;
        layout.border = base + 0x80ul;
        layout.blend = base + 0xc0ul;
        layout.cc = base + 0x100ul;
        layout.ds = base + 0x140ul;
        reason = v9x_d3d_hsw_write_state_at(draw, state, &o->slot, &layout,
                                            &kernel);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return 0;
        }
        d->kernel = kernel;
        d->binding_table = layout.binding_table;
        d->sampler = layout.sampler;
        d->blend = layout.blend;
        d->cc = layout.cc;
        if (d->depth_buffer != 0ul) {
            d->depth_test = layout.ds;
        }
        if (v9x_intel_hsw_draw_append(&o->batch, d) != V9X_STATUS_OK) {
            /* Room was checked; a batch past it is lost, not sent. */
            o->open = 0;
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
            return 0;
        }
        o->state_next += V9X_D3D_HSW_SUB_BYTES;
    }
    o->vertex_next += (used + 0x3ful) & ~0x3ful;
    ++o->draws;
    o->cc = d->cc;
    ++v9x_hal->d3d_diagnostics.m64_draws;
    v9x_d3d_hsw_join_hold();
    return 1;
}

/* A two-unit cut's working storage (v9x_r3d_clip_triangle_uv1): static
 * as the shader path's is, since HAL callbacks run on small stacks. */
static V9X_R3D_VERTEX v9x_d3d_hsw_uv1_scratch[V9X_R3D_CLIP_MAX_VERTICES + 3u];
static float v9x_d3d_hsw_uv1_clipped[2u * V9X_R3D_CLIP_MAX_VERTICES];

/*
 * The triangles from *done, as the core hands them over unclipped, at
 * target: each one inside the guard band and under the 8K span goes as it
 * is; one whose span reaches 8K is cut to the target by the core's own
 * clipper and goes as its fan; one with a vertex past the band or not
 * finite is dropped, as the core's clipper refuses it (v9x_d3d_hsw_guard).
 * Stops while a whole fan still fits limit triangles. The triangles
 * written are added to *count; returns where the next would go.
 */
static v9x_u32 *v9x_d3d_hsw_put_triangles(const V9X_R3D_DRAW *draw,
                                          const V9X_R3D_VERTEX *vertices,
                                          DWORD triangle_count, DWORD limit,
                                          int uv1_on, v9x_u32 *target,
                                          DWORD *done_io, DWORD *count_io)
{
    V9X_R3D_VERTEX clipped[V9X_R3D_CLIP_MAX_VERTICES];
    V9X_R3D_VERTEX moved[3];
    const v9x_u32 *source;
    const v9x_u32 *uv1;
    float width = (float)draw->target.width;
    float height = (float)draw->target.height;
    float centre = draw->centre_offset;
    DWORD done = *done_io;
    DWORD count = *count_io;
    DWORD vertex;
    DWORD index;
    while (done < triangle_count &&
           count + V9X_R3D_MAX_FAN_TRIANGLES <= limit) {
        const V9X_R3D_VERTEX *triangle = vertices + done * 3ul;
        int kind;

        /* The pixel-centre move the core leaves to this engine
         * (centre_in_engine): half a pixel on x and y, before the
         * guard band and any cut, as the core made it. */
        if (centre != 0.0f) {
            for (vertex = 0ul; vertex < 3ul; ++vertex) {
                moved[vertex] = triangle[vertex];
                moved[vertex].sx += centre;
                moved[vertex].sy += centre;
            }
            triangle = moved;
        }
        kind = v9x_d3d_hsw_guard(triangle);

        if (kind == V9X_D3D_HSW_GUARD_DRAW) {
            source = (const v9x_u32 *)triangle;
            if (uv1_on) {
                /* Each 32-byte vertex, then its tu1 tv1: the TL2
                 * vertex. */
                uv1 = (const v9x_u32 *)(draw->texcoords1 +
                                        done * 3ul * 2ul);
                for (vertex = 0ul; vertex < 3ul; ++vertex) {
                    for (index = 0ul;
                         index < V9X_HSW_TL_VERTEX_BYTES / 4ul; ++index) {
                        *target++ = *source++;
                    }
                    *target++ = *uv1++;
                    *target++ = *uv1++;
                }
            } else {
                for (index = 0ul;
                     index < 3ul * V9X_HSW_TL_VERTEX_BYTES / 4ul;
                     ++index) {
                    *target++ = source[index];
                }
            }
            ++count;
        } else if (kind == V9X_D3D_HSW_GUARD_CLIP && !uv1_on) {
            int corners = v9x_r3d_clip_triangle(triangle, width, height,
                                                clipped);
            int fan;

            for (fan = 1; fan + 1 < corners; ++fan) {
                target = v9x_d3d_hsw_put_vertex(target, &clipped[0]);
                target = v9x_d3d_hsw_put_vertex(target, &clipped[fan]);
                target = v9x_d3d_hsw_put_vertex(target,
                                                &clipped[fan + 1]);
                ++count;
            }
        } else if (kind == V9X_D3D_HSW_GUARD_CLIP) {
            /* Two units: the second unit's coordinates cut with the
             * first's. Direct3D's two-stage draws reach here whole -
             * UT2004's lightmapped floors since MODULATE2X (the 4570,
             * boot 241), whose near triangles span 8K - and were
             * dropped, leaving holes in the floor. */
            const float *pair = draw->texcoords1 + done * 3ul * 2ul;
            int corners = v9x_r3d_clip_triangle_uv1(
                triangle, pair, width, height, v9x_d3d_hsw_uv1_scratch,
                clipped, v9x_d3d_hsw_uv1_clipped);
            int fan;
            int pick;
            DWORD corner;

            for (fan = 1; fan + 1 < corners; ++fan) {
                for (pick = 0; pick < 3; ++pick) {
                    corner = pick == 0 ? 0ul : (DWORD)(fan + pick - 1);
                    target = v9x_d3d_hsw_put_vertex(target,
                                                    &clipped[corner]);
                    uv1 = (const v9x_u32 *)(v9x_d3d_hsw_uv1_clipped +
                                            corner * 2ul);
                    *target++ = uv1[0];
                    *target++ = uv1[1];
                }
                ++count;
            }
        }
        ++done;
    }
    *done_io = done;
    *count_io = count;
    return target;
}

static int v9x_d3d_hsw_draw_batch(const V9X_R3D_DRAW *draw,
                                  const V9X_R3D_VERTEX *vertices,
                                  DWORD triangle_count)
{
    V9X_D3D_HSW_STATE state;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    DWORD reason;
    DWORD kernel = 0ul;
    DWORD done = 0ul;
    DWORD count;
    DWORD limit;
    DWORD timed;
    int wait_after;
    v9x_u32 *target;

    if (draw == 0 || vertices == 0 || triangle_count == 0ul) {
        return 0;
    }
    if (!v9x_d3d_hsw_ready()) {
        if (v9x_hal != 0) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_NOT_READY);
        }
        return 0;
    }
    reason = v9x_d3d_hsw_map(draw, &state);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        return 0;
    }
    /* A scissor with no pixel of the target in it: every triangle is drawn,
     * as nothing. */
    if (state.scissor_empty) {
        return 1;
    }
    if ((state.textured >= 1 && state.texture[0].levels > 1u) ||
        (state.textured == 2 && state.texture[1].levels > 1u)) {
        ++v9x_hal->d3d_diagnostics.mip_draws;
    }

    /* A blit still queued may be writing this draw's texture or target: wait
     * for it, through the engine's own wait, only when one is. */
    if (!v9x_d3d_hsw_wait_blitter()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        return 0;
    }
    /*
     * A flip still pending means the panel is still fetching the buffer
     * Flip just released, which is where Direct3D draws next: Flip returns
     * once DSPASURF is written, the plane takes it at the next blank, and
     * Direct3D does not ask GetFlipStatus before drawing. Without this wait
     * 3DMark 2001 SE's Lobby showed half-built frames, without its overlay,
     * every few frames on the i5-4570 (OBS capture, 2026-10-20), with
     * DrawsFlipWaited at 0. Gen3 has waited here since intel78, and the
     * rule is Gen3's: a wait that runs out is a dead scanout, and the batch
     * is drawn anyway.
     */
    {
        int waited = v9x_flip_wait_done();

        if (waited != V9X_FLIP_WAIT_NONE) {
            ++v9x_hal->d3d_diagnostics.draws_flip_waited;
            if (waited == V9X_FLIP_WAIT_TIMEOUT) {
                ++v9x_hal->d3d_diagnostics.draws_flip_wait_timeouts;
            }
        }
    }
    wait_after = v9x_d3d_hsw_draw_waits(draw);

    v9x_d3d_hsw_draw_desc(draw, &state, &d);
    limit = d.tl_uv1 ? V9X_D3D_HSW_MAX_TRIANGLES2 : V9X_D3D_HSW_MAX_TRIANGLES;

    /* A draw whose triangles fit where the shared batch has room joins it
     * (v9x_d3d_hsw_join); one that does not fit goes on its own. */
    {
        DWORD at = 0ul;
        DWORD room = 0ul;
        DWORD bytes = 3ul * (d.tl_uv1 ? V9X_HSW_TL2_VERTEX_BYTES :
                                        V9X_HSW_TL_VERTEX_BYTES);
        int mode = v9x_d3d_hsw_join(draw, &state, &d, wait_after, &at, &room, 0);

        if (mode != V9X_D3D_HSW_JOIN_NONE) {
            count = 0ul;
            (void)v9x_d3d_hsw_put_triangles(
                draw, vertices, triangle_count,
                room / bytes < limit ? room / bytes : limit, d.tl_uv1,
                v9x_d3d_hsw_reserve(at), &done, &count);
            if (done == triangle_count) {
                if (count == 0ul) {
                    if (mode == V9X_D3D_HSW_JOIN_OPEN) {
                        /* The slot was taken and nothing built in it. */
                        return 1;
                    }
                    return 1;
                }
                d.vertex_count = count * 3ul;
                d.vertices = V9X_D3D_HSW_GFX(at);
                if (!v9x_d3d_hsw_join_draw(draw, &state, &d, mode,
                                           count * bytes)) {
                    return 0;
                }
                v9x_present_note_submission();
                return 1;
            }
            /* Too many for the room: the shared batch goes as it is, and
             * this draw in pieces of its own. */
            v9x_d3d_hsw_close_open();
            done = 0ul;
        }
    }    while (done < triangle_count) {
        /* Each piece is one sequence, so it has a slot of its own and
         * writes its state there; the batch before it may still be reading
         * the other slot. */
        if (!v9x_d3d_hsw_wait_slot(&slot)) {
            v9x_d3d_hsw_count_refusal(done == 0ul ?
                                      V9X_D3D_HSW_REFUSE_IDLE :
                                      V9X_D3D_HSW_REFUSE_PIECE);
            return 0;
        }
        /* The per-batch cost split (2026-10-18), in Gen3 buckets V9XTRACE
         * names: the whole state write in RingSpaceWait (the kernel inside
         * it also in Decode), the vertex copy in RingWrite. */
        timed = V9X_TIME_BEGIN();
        reason = v9x_d3d_hsw_write_state(draw, &state, &slot, &kernel);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return 0;
        }
        V9X_TIME_END(V9X_TIME_RING_SPACE_WAIT, timed);
        d.kernel = kernel;
        d.vertices = V9X_D3D_HSW_GFX(slot.vertex_off);

        /*
         * The triangles, as the core hands them over unclipped: each one
         * inside the guard band and under the 8K span goes as it is; one
         * whose span reaches 8K is cut to the target by the core's own
         * clipper and goes as its fan; one with a vertex past the band or
         * not finite is dropped, as the core's clipper refuses it
         * (v9x_d3d_hsw_guard). A piece stops while a whole fan still fits.
         */
        target = v9x_d3d_hsw_reserve(slot.vertex_off);
        count = 0ul;
        timed = V9X_TIME_BEGIN();
        target = v9x_d3d_hsw_put_triangles(draw, vertices, triangle_count,
                                           limit, d.tl_uv1, target, &done,
                                           &count);
        V9X_TIME_END(V9X_TIME_RING_WRITE, timed);
        if (count == 0ul) {
            continue;
        }
        d.vertex_count = count * 3ul;
        v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                                 slot.batch_bytes / 4ul);
        if (v9x_d3d_hsw_workload(&batch,
                                 V9X_D3D_HSW_GFX(slot.state_off),
                                 slot.state_span, &d,
                                 V9X_D3D_HSW_CRUMB_GFX,
                                 done) != V9X_STATUS_OK) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
            return 0;
        }
        if (!V9X_D3D_HSW_SUBMIT(2, &slot, wait_after)) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
            return 0;
        }
    }
    v9x_present_note_submission();
    return 1;
}

/* The whole draw timed, as d3d_mga.c's is; its RCS waits are in the render
 * drain bucket as well. */
static int v9x_d3d_hsw_draw(const V9X_R3D_DRAW *draw,
                            const V9X_R3D_VERTEX *vertices,
                            DWORD triangle_count)
{
    DWORD started = V9X_TIME_BEGIN();
    int result = v9x_d3d_hsw_draw_batch(draw, vertices, triangle_count);

    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return result;
}

/*
 * Hardware T&L (docs\plans\hardware-tnl.md): the vertex stage on. Step 3
 * put the viewports in the slot's state block; step 4 moved the kernel to
 * the vertex-kernel cache and the push constants and normals to the slot's
 * T&L area (intel_hsw.h).
 */
typedef char v9x_d3d_hsw_assert_tnl_end[
    V9X_HSW_SHADE_VS_END <= V9X_HSW_PIPE_STATE_BLOCK_BYTES ? 1 : -1];
/* The normals of the most vertices a draw sends, and every segment's push
 * constants at the most a kernel reads, fit the slot's T&L area. */
typedef char v9x_d3d_hsw_assert_tnl_area[
    V9X_R3D_ABI_TNL_VERTICES_MAX * V9X_HSW_VS_NORMAL_BYTES <=
        V9X_HSW_PIPE_TNL_NORMAL_BYTES &&
    V9X_HSW_PIPE_TNL_NORMAL_BYTES +
        (V9X_HSW_VS_SEGMENTS_MAX + 1u) * V9X_HSW_VSK_CONSTANT_GRFS_MAX * 32u <=
        V9X_HSW_PIPE_TNL_BYTES ? 1 : -1];

/*
 * The vertex-kernel cache (2026-12-18): V9X_INTEL_HSW_VS_KERNEL_OFF's
 * 64 KB as an arena that kernels are built into one after another, 64-byte
 * aligned, each its own size - most keys build to 1-3 KB, the largest to
 * 7 KB - and a directory of up to V9X_D3D_HSW_VS_ENTRIES keys. A miss
 * writes where nothing in flight reads, so it neither closes the open
 * batch nor drains the engine; only a full arena or directory does, and
 * then starts both again. It was eight fixed 8 KB slots: 3DMark 2001 SE's
 * Lobby, with more keys than that, drained the render engine at every
 * miss (wait_rcs_polled 5.6 % of a T&L run's samples).
 *
 * Static, so shared by every process as the kernels themselves are
 * (v9xhal-statics-are-global), but not trusted on that alone: the
 * directory carries the arena's generation, and the status page holds
 * the generation the arena's words are, at V9X_D3D_HSW_VS_TAG_DWORD. A
 * ring open zeroes the page, so a reset reserve matches no generation.
 */
#define V9X_D3D_HSW_VS_TAG_DWORD     ((DWORD)0x1c0ul)
#define V9X_D3D_HSW_VS_COUNTER_DWORD ((DWORD)0x1c8ul)
#define V9X_D3D_HSW_VS_ENTRIES       48ul
#define V9X_D3D_HSW_VS_ARENA_BYTES \
    (V9X_INTEL_HSW_VS_KERNEL_SLOT * V9X_INTEL_HSW_VS_KERNEL_SLOTS)
/* The EU prefetches 128 bytes past a kernel's end: kept inside the arena. */
#define V9X_D3D_HSW_VS_PREFETCH      128ul

typedef char v9x_d3d_hsw_assert_vs_tags[
    V9X_D3D_HSW_VS_TAG_DWORD >= V9X_HSW_PIPE_SIG_STATUS_DWORD +
        V9X_INTEL_HSW_KERNEL_SLOTS * V9X_HSW_PIPE_SIG_DWORDS &&
    V9X_D3D_HSW_VS_COUNTER_DWORD > V9X_D3D_HSW_VS_TAG_DWORD &&
    (V9X_D3D_HSW_VS_COUNTER_DWORD + 1ul) * 4ul <= V9X_INTEL_HSW_RING_BYTES
        ? 1 : -1];

typedef struct v9x_d3d_hsw_vs_entry {
    V9X_R3D_TNL_KEY key;
    struct v9x_hsw_vs_program program;
    DWORD hash;
    DWORD offset;       /* from V9X_INTEL_HSW_VS_KERNEL_OFF */
} V9X_D3D_HSW_VS_ENTRY;

static V9X_D3D_HSW_VS_ENTRY v9x_d3d_hsw_vs_cache[V9X_D3D_HSW_VS_ENTRIES];
static DWORD v9x_d3d_hsw_vs_count;
static DWORD v9x_d3d_hsw_vs_next;
static DWORD v9x_d3d_hsw_vs_generation;
static DWORD v9x_d3d_hsw_vs_last;

/* Half the 8K span SF allows an object (Vol 7 p578, the rule
 * v9x_d3d_hsw_guard applies on the CPU): the guard band reaches this many
 * pixels either side of the viewport's centre, so nothing the clipper
 * passes untouched spans more. A viewport wider than the span is declined. */
#define V9X_D3D_HSW_GUARD_HALF 4096.0f
/* SF_CLIP_VIEWPORT's guard-band fields stop at +/- 16K (Vol 2d p292). */
#define V9X_D3D_HSW_GUARD_NDC_MAX 16000.0f

static v9x_u8 v9x_d3d_hsw_cull_of(DWORD cull_mode);

/* Haswell, and Ivy Bridge since 2026-12-27 (the same vertex stage, its
 * VS thread field and workaround flushes in hsw_3d.c); not Sandy Bridge. */
static int v9x_d3d_hsw_tnl_available(void)
{
    return v9x_hal != 0 &&
           v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75 &&
           (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN6_SNB) == 0ul;
}

/* What the generated kernels run here: any well-formed key but a two-sided
 * one, whose back colours need SBE's facing select, not yet programmed;
 * and a key that reads normals only with normals to read. */
static int v9x_d3d_hsw_tnl_key_runs(const V9X_R3D_TNL *tnl)
{
    const V9X_R3D_TNL_KEY *key = tnl->key;

    return v9x_r3d_tnl_key_check(key) == V9X_STATUS_OK &&
           (key->flags & V9X_R3D_TNL_TWO_SIDED) == 0ul &&
           ((key->inputs & V9X_R3D_TNL_IN_NORMAL) == 0ul ||
            tnl->normals != 0);
}

/* A key's 16 dwords folded, to pass over most entries without comparing. */
static DWORD v9x_d3d_hsw_vs_hash(const V9X_R3D_TNL_KEY *key)
{
    const DWORD *word = (const DWORD *)key;
    DWORD hash = 0ul;
    DWORD i;

    for (i = 0ul; i < (DWORD)(sizeof(*key) / 4u); ++i) {
        hash = (hash << 5) ^ (hash >> 27) ^ word[i];
    }
    return hash;
}

/*
 * The kernel for a key (the arena above), building it on a miss; its
 * offset from the draw slot's state base (the instruction base) in
 * *kernel. Null when the key's kernel cannot be built or does not fit an
 * empty arena.
 */
static const struct v9x_hsw_vs_program *v9x_d3d_hsw_vs_kernel(
    const V9X_R3D_TNL_KEY *key, const struct v9x_hsw_pipe_slot *slot,
    DWORD *kernel)
{
    volatile DWORD *status = v9x_d3d_hsw_status();
    V9X_D3D_HSW_VS_ENTRY *entry;
    struct v9x_hsw_vs_program program;
    DWORD started = V9X_TIME_BEGIN();
    DWORD hash = v9x_d3d_hsw_vs_hash(key);
    DWORD index;
    DWORD attempt;
    v9x_status built = V9X_STATUS_INVALID_ARGUMENT;
    const DWORD *a;
    const DWORD *b;
    DWORD word;

    (void)slot;
    if (v9x_d3d_hsw_vs_generation != 0ul &&
        status[V9X_D3D_HSW_VS_TAG_DWORD] == v9x_d3d_hsw_vs_generation) {
        /* The last key first: a run of draws mostly shares one. */
        for (index = 0ul; index < v9x_d3d_hsw_vs_count; ++index) {
            DWORD at = (v9x_d3d_hsw_vs_last + index) % v9x_d3d_hsw_vs_count;

            entry = &v9x_d3d_hsw_vs_cache[at];
            if (entry->hash != hash) {
                continue;
            }
            a = (const DWORD *)&entry->key;
            b = (const DWORD *)key;
            for (word = 0ul; word < (DWORD)(sizeof(*key) / 4u); ++word) {
                if (a[word] != b[word]) {
                    break;
                }
            }
            if (word == (DWORD)(sizeof(*key) / 4u)) {
                v9x_d3d_hsw_vs_last = at;
                *kernel = V9X_INTEL_HSW_VS_KERNEL_OFF + entry->offset;
                V9X_TIME_END(V9X_TIME_DECODE, started);
                return &entry->program;
            }
        }
    }

    /* A miss: built at the arena's end; a full arena or directory, or a
     * generation the status page no longer holds, starts both again once
     * nothing in flight can run the old words. */
    for (attempt = 0ul; attempt < 2ul; ++attempt) {
        int fresh = v9x_d3d_hsw_vs_generation == 0ul ||
                    status[V9X_D3D_HSW_VS_TAG_DWORD] !=
                        v9x_d3d_hsw_vs_generation;

        if (fresh || attempt != 0ul ||
            v9x_d3d_hsw_vs_count == V9X_D3D_HSW_VS_ENTRIES ||
            v9x_d3d_hsw_vs_next + V9X_D3D_HSW_VS_PREFETCH >=
                V9X_D3D_HSW_VS_ARENA_BYTES) {
            DWORD generation;

            v9x_d3d_hsw_close_open();
            if (v9x_intel_hsw_pipe_idle(
                    v9x_d3d_hsw_sent(status),
                    status[V9X_INTEL_HSW_STATUS_RCS_DONE]) != V9X_TRUE &&
                !v9x_d3d_hsw_wait_rcs_why(2ul)) {
                V9X_TIME_END(V9X_TIME_DECODE, started);
                return 0;
            }
            generation = status[V9X_D3D_HSW_VS_COUNTER_DWORD] + 1ul;
            if (generation == 0ul) {
                generation = 1ul;
            }
            status[V9X_D3D_HSW_VS_COUNTER_DWORD] = generation;
            status[V9X_D3D_HSW_VS_TAG_DWORD] = generation;
            v9x_d3d_hsw_vs_generation = generation;
            v9x_d3d_hsw_vs_count = 0ul;
            v9x_d3d_hsw_vs_next = 0ul;
            v9x_d3d_hsw_vs_last = 0ul;
        }
        built = v9x_intel_hsw_vs_kernel_build(
            key,
            v9x_d3d_hsw_reserve(V9X_INTEL_HSW_VS_KERNEL_OFF +
                                v9x_d3d_hsw_vs_next),
            (V9X_D3D_HSW_VS_ARENA_BYTES - V9X_D3D_HSW_VS_PREFETCH -
             v9x_d3d_hsw_vs_next) / 4ul,
            &program);
        if (built != V9X_STATUS_INSUFFICIENT_MEMORY) {
            break;
        }
    }
    if (built != V9X_STATUS_OK) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    index = v9x_d3d_hsw_vs_count++;
    entry = &v9x_d3d_hsw_vs_cache[index];
    entry->key = *key;
    entry->program = program;
    entry->hash = hash;
    entry->offset = v9x_d3d_hsw_vs_next;
    v9x_d3d_hsw_vs_next = (v9x_d3d_hsw_vs_next + program.dwords * 4ul +
                           63ul) & ~63ul;
    v9x_d3d_hsw_vs_last = index;
    *kernel = V9X_INTEL_HSW_VS_KERNEL_OFF + entry->offset;
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return &entry->program;
}

static v9x_u32 v9x_d3d_hsw_bits(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;

    convert.value = value;
    return convert.bits;
}

/*
 * Float to long through fistp, as d3d_fog.c converts: the HAL links no
 * runtime, and a cast would call Watcom's __CHP helper.
 */
#ifdef __WATCOMC__
static long v9x_d3d_hsw_to_long(float value);
#pragma aux v9x_d3d_hsw_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long v9x_d3d_hsw_to_long(float value)
{
    return (long)value;
}
#endif

/* The largest whole number not above value, whatever the conversion's
 * rounding: corrected by one when it rounded up. |value| is under 16K. */
static long v9x_d3d_hsw_floor(float value)
{
    long whole = v9x_d3d_hsw_to_long(value);

    return (float)whole > value ? whole - 1l : whole;
}

static float v9x_d3d_hsw_guard_ndc(float half_extent)
{
    float guard = V9X_D3D_HSW_GUARD_HALF / half_extent;

    if (guard < 1.0f) {
        return 1.0f;
    }
    return guard > V9X_D3D_HSW_GUARD_NDC_MAX ? V9X_D3D_HSW_GUARD_NDC_MAX
                                              : guard;
}

/* The VS state in the slot's block: both viewports. */
static int v9x_d3d_hsw_write_vs_viewports(
    const struct v9x_hsw_pipe_slot *slot, const V9X_R3D_TNL *tnl,
    float centre, DWORD sf_clip, DWORD cc);

static int v9x_d3d_hsw_write_vs_state(const struct v9x_hsw_pipe_slot *slot,
                                      const V9X_R3D_TNL *tnl, float centre)
{
    return v9x_d3d_hsw_write_vs_viewports(slot, tnl, centre,
                                          V9X_HSW_SHADE_VS_SF_CLIP_VIEWPORT,
                                          V9X_HSW_SHADE_VS_CC_VIEWPORT);
}

/* Both viewports at the given offsets from the slot's state base, built
 * here and copied (the aperture is uncached). `centre` is the draw's
 * pixel-centre move (draw->centre_offset): Direct3D's pixel centres are
 * at whole coordinates and this engine's half a pixel on, so the viewport
 * moves the picture by it, as a pre-transformed draw's vertices are moved
 * (v9x_d3d_hsw_draw_batch). Without it a T&L picture sat half a pixel
 * up and left of the runtime's own (V9XTNLP, 2026-12-18). */
static int v9x_d3d_hsw_write_vs_viewports(
    const struct v9x_hsw_pipe_slot *slot, const V9X_R3D_TNL *tnl,
    float centre, DWORD sf_clip, DWORD cc)
{
    v9x_u32 *image = v9x_d3d_hsw_reserve(slot->state_off);
    v9x_u32 built[16];
    DWORD word;
    float half_width = tnl->viewport_width * 0.5f;
    float half_height = tnl->viewport_height * 0.5f;
    float low = tnl->depth_near;
    float high = tnl->depth_far;

    if (v9x_intel_hsw_sf_clip_viewport(
            built,
            v9x_d3d_hsw_bits(half_width), v9x_d3d_hsw_bits(-half_height),
            v9x_d3d_hsw_bits(tnl->depth_far - tnl->depth_near),
            v9x_d3d_hsw_bits(tnl->viewport_x + half_width + centre),
            v9x_d3d_hsw_bits(tnl->viewport_y + half_height + centre),
            v9x_d3d_hsw_bits(tnl->depth_near),
            v9x_d3d_hsw_bits(v9x_d3d_hsw_guard_ndc(half_width)),
            v9x_d3d_hsw_bits(v9x_d3d_hsw_guard_ndc(half_height))) !=
        V9X_STATUS_OK) {
        return 0;
    }
    for (word = 0ul; word < 16ul; ++word) {
        image[sf_clip / 4ul + word] = built[word];
    }
    /* CC_VIEWPORT clamps depth to the range, either order (Vol 2d p64). */
    if (low > high) {
        low = tnl->depth_far;
        high = tnl->depth_near;
    }
    image[cc / 4ul] = v9x_d3d_hsw_bits(low);
    image[cc / 4ul + 1ul] = v9x_d3d_hsw_bits(high);
    return 1;
}

/*
 * Segment n's push constants - only the vec4s the kernel reads, packed as
 * its program maps them (hsw_vs.c) - in the slot's T&L area after the
 * normals; their graphics address. Every value is computed in cached
 * memory and stored with a plain write: the area is in the uncached
 * aperture.
 */
static DWORD v9x_d3d_hsw_write_constants(
    const struct v9x_hsw_pipe_slot *slot,
    const struct v9x_hsw_vs_program *program,
    const V9X_R3D_TNL_CONSTANTS *block, DWORD n)
{
    DWORD offset = slot->tnl_off + V9X_HSW_PIPE_TNL_NORMAL_BYTES +
                   n * (DWORD)program->constant_grfs * 32ul;

    v9x_intel_hsw_vs_constants(program, block, v9x_d3d_hsw_reserve(offset));
    return V9X_D3D_HSW_GFX(offset);
}

/* A draw's normals, three floats a vertex, at the start of the slot's T&L
 * area; their graphics address. */
static DWORD v9x_d3d_hsw_write_normals(const struct v9x_hsw_pipe_slot *slot,
                                       const float *normals, DWORD count)
{
    const v9x_u32 *source = (const v9x_u32 *)normals;
    v9x_u32 *target = v9x_d3d_hsw_reserve(slot->tnl_off);
    DWORD word;

    for (word = 0ul; word < count * 3ul; ++word) {
        target[word] = source[word];
    }
    return V9X_D3D_HSW_GFX(slot->tnl_off);
}

/* The index buffer's cache line (Vol 2b's Haswell index-buffer note),
 * defined again below for the TL indexed path. */
#define V9X_D3D_HSW_TNL_INDEX_LINE 64ul

/*
 * Where an indexed T&L draw keeps what does not fit its slot's state block
 * and batch area: the tail of the slot's vertex area, V9X_D3D_HSW_TNL_TAIL
 * bytes the draw's vertices and indices never reach.
 *
 * - The later segments' state (step 3b), 180h a segment: two texture
 *   surfaces, samplers, blend, CC and depth-stencil state. These are
 *   32-bit offsets, and the batch's state bounds are widened to reach
 *   them. The segment's push constants were at +140h until step 4, when a
 *   lit kernel's outgrew it; they are in the slot's T&L area now, and the
 *   last 40h of each stride is unused.
 * - Their binding tables stay in the state block, 20h each from 17A0h, in
 *   the space the full constant block was given:
 *   BINDING_TABLE_POINTERS_PS takes a 16-bit offset from the surface state
 *   base, and the vertex area of slot 1 is past that from its base.
 * - The batch itself, the last 4 KB. Sixteen segments do not fit the
 *   slot's 2 KB batch area: the draw's own commands are at most 212 dwords
 *   and a segment's 39 (test_vs_segments_fit), 797 for sixteen.
 */
#define V9X_D3D_HSW_TNL_TAIL       0x2800ul
#define V9X_D3D_HSW_TNL_BATCH      0x1000ul
#define V9X_D3D_HSW_SEGMENT_STRIDE 0x180ul
#define V9X_D3D_HSW_SEG_BT(n)      (0x17a0ul + 0x20ul * (n))

typedef char v9x_d3d_hsw_assert_seg_bt[
    V9X_D3D_HSW_SEG_BT(V9X_HSW_VS_SEGMENTS_MAX + 1u) <=
        V9X_HSW_SHADE_VS_KERNEL ? 1 : -1];
typedef char v9x_d3d_hsw_assert_seg_tail[
    V9X_D3D_HSW_SEGMENT_STRIDE * (V9X_HSW_VS_SEGMENTS_MAX + 1u) +
        V9X_D3D_HSW_TNL_BATCH <= V9X_D3D_HSW_TNL_TAIL ? 1 : -1];
/* The most vertices and indices the ABI allows fit beside the tail. */
typedef char v9x_d3d_hsw_assert_tnl_room[
    V9X_R3D_ABI_TNL_VERTICES_MAX * V9X_HSW_TL_VERTEX_BYTES +
        V9X_R3D_ABI_TNL_INDICES_MAX * 2ul <=
        V9X_HSW_PIPE_VERTEX_BYTES - V9X_D3D_HSW_TNL_TAIL ? 1 : -1];

/* The segments' mapped state and batch records; static, as the kernel
 * scratch is, since HAL calls run one at a time under the Win16 lock. */
static V9X_D3D_HSW_STATE v9x_d3d_hsw_seg_state[V9X_HSW_VS_SEGMENTS_MAX + 1u];
static struct v9x_hsw_vs_segment v9x_d3d_hsw_segs[V9X_HSW_VS_SEGMENTS_MAX];

/* Segment n's state in the tail, as offsets from the state base. */
static DWORD v9x_d3d_hsw_segment_base(const struct v9x_hsw_pipe_slot *slot,
                                      DWORD n)
{
    return slot->vertex_off + slot->vertex_bytes - V9X_D3D_HSW_TNL_TAIL -
           slot->state_off + n * V9X_D3D_HSW_SEGMENT_STRIDE;
}

static void v9x_d3d_hsw_segment_layout(const struct v9x_hsw_pipe_slot *slot,
                                       DWORD n, V9X_D3D_HSW_LAYOUT *layout)
{
    DWORD base = v9x_d3d_hsw_segment_base(slot, n);

    layout->binding_table = V9X_D3D_HSW_SEG_BT(n);
    layout->tex_surface[0] = base;
    layout->tex_surface[1] = base + 0x20ul;
    layout->sampler = base + 0x40ul;
    layout->blend = base + 0x80ul;
    layout->cc = base + 0xc0ul;
    layout->ds = base + 0x100ul;
    layout->border = V9X_HSW_SHADE_BORDER_COLOR;
}

/*
 * What every T&L batch writes for the vertex stage once its slot is held:
 * the kernel for the key (from the cache), the viewports, and the first
 * draw's push constants. A batch reaches the kernel cache and the T&L
 * area from its state base, so its state span runs to the reserve's end.
 * Null when the key's kernel is not to be had.
 */
static const struct v9x_hsw_vs_program *v9x_d3d_hsw_vs_prepare(
    const struct v9x_hsw_pipe_slot *slot, const V9X_R3D_TNL *tnl,
    float centre, const V9X_R3D_TNL_CONSTANTS *block,
    struct v9x_hsw_vs_draw *vs)
{
    const struct v9x_hsw_vs_program *program;
    DWORD kernel = 0ul;

    program = v9x_d3d_hsw_vs_kernel(tnl->key, slot, &kernel);
    if (program == 0 || !v9x_d3d_hsw_write_vs_state(slot, tnl, centre)) {
        return 0;
    }
    vs->kernel = kernel;
    vs->constant_grfs = program->constant_grfs;
    vs->constants = v9x_d3d_hsw_write_constants(slot, program, block, 0ul);
    vs->normals = 0ul;
    return program;
}

#define V9X_D3D_HSW_TNL_STATE_BYTES(slot) \
    (V9X_INTEL_HSW_RESERVE_BYTES - (slot).state_off)

/* Two kernels of one batch that would overwrite each other: the same slot
 * under different signatures (two colour keys, say). Nothing of the batch
 * has been submitted when the second is written, so the drain in
 * v9x_d3d_hsw_write_kernel does not protect the first. */
static int v9x_d3d_hsw_kernels_clash(const struct v9x_hsw_ps_desc *a,
                                     const struct v9x_hsw_ps_desc *b)
{
    v9x_u32 sig_a[V9X_HSW_PIPE_SIG_DWORDS];
    v9x_u32 sig_b[V9X_HSW_PIPE_SIG_DWORDS];

    if (v9x_intel_hsw_pipe_kernel_slot(a) !=
        v9x_intel_hsw_pipe_kernel_slot(b)) {
        return 0;
    }
    v9x_intel_hsw_pipe_kernel_sig(a, sig_a);
    v9x_intel_hsw_pipe_kernel_sig(b, sig_b);
    return v9x_intel_hsw_pipe_kernel_sig_equal(sig_a, sig_b) != V9X_TRUE;
}

/*
 * An indexed T&L draw, one piece: the vertices once, in their order (with
 * unit 1's coordinates after each, as the TL2 vertex has them), then the
 * indices from the next cache line, zero to the end of the line the last
 * one is in. An index past the vertices, or a draw too large for a slot's
 * vertex area, is declined before anything is written to the engine.
 */
static int v9x_d3d_hsw_draw_tnl_indexed(const V9X_R3D_DRAW *draw,
                                        const V9X_R3D_VERTEX *vertices,
                                        const V9X_R3D_TNL *tnl,
                                        const V9X_D3D_HSW_STATE *state,
                                        struct v9x_hsw_draw *d,
                                        struct v9x_hsw_vs_draw *vs,
                                        int wait_after)
{
    const struct v9x_hsw_vs_program *program;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    DWORD reason;
    DWORD kernel = 0ul;
    DWORD stride = d->tl_uv1 ? V9X_HSW_TL2_VERTEX_BYTES
                             : V9X_HSW_TL_VERTEX_BYTES;
    DWORD index_off;
    DWORD index_end;
    DWORD index;
    DWORD word;
    DWORD seg;
    const v9x_u32 *source;
    const v9x_u32 *uv1;
    v9x_u32 *target;
    DWORD timed;

    for (index = 0ul; index < tnl->index_count; ++index) {
        if ((DWORD)tnl->indices[index] >= tnl->vertex_count) {
            return -1;
        }
    }
    index_off = (tnl->vertex_count * stride + V9X_D3D_HSW_TNL_INDEX_LINE -
                 1ul) & ~(V9X_D3D_HSW_TNL_INDEX_LINE - 1ul);
    index_end = (index_off + tnl->index_count * 2ul +
                 V9X_D3D_HSW_TNL_INDEX_LINE - 1ul) &
                ~(V9X_D3D_HSW_TNL_INDEX_LINE - 1ul);
    if (index_end > V9X_HSW_PIPE_VERTEX_BYTES - V9X_D3D_HSW_TNL_TAIL ||
        (tnl->normals != 0 &&
         tnl->vertex_count * V9X_HSW_VS_NORMAL_BYTES >
             V9X_HSW_PIPE_TNL_NORMAL_BYTES)) {
        return -1;
    }
    /* Each later segment's fragment state, mapped as the first's was, and
     * drawable in the same batch: the same depth buffer and the same
     * scissor, since the batch has one of each. */
    for (seg = 1ul; seg < tnl->segment_count; ++seg) {
        V9X_D3D_HSW_STATE *other = &v9x_d3d_hsw_seg_state[seg];

        reason = v9x_d3d_hsw_map(&tnl->segments[seg].draw, other);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return -1;
        }
        if (other->depth != state->depth ||
            (state->depth &&
             (other->depth_address != state->depth_address ||
              other->depth_format != state->depth_format)) ||
            other->scissor_empty != state->scissor_empty ||
            other->scissor[0] != state->scissor[0] ||
            other->scissor[1] != state->scissor[1] ||
            other->scissor[2] != state->scissor[2] ||
            other->scissor[3] != state->scissor[3] ||
            other->textured == 2 || state->textured == 2 ||
            v9x_d3d_hsw_kernels_clash(&state->desc, &other->desc)) {
            return -1;
        }
        for (index = 1ul; index < seg; ++index) {
            if (v9x_d3d_hsw_kernels_clash(&v9x_d3d_hsw_seg_state[index].desc,
                                          &other->desc)) {
                return -1;
            }
        }
    }
    if (!v9x_d3d_hsw_wait_slot(&slot)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        return -1;
    }
    /* The state write in RingWait, as the TL path times it. */
    timed = V9X_TIME_BEGIN();
    reason = v9x_d3d_hsw_write_state(draw, state, &slot, &kernel);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        return -1;
    }
    program = v9x_d3d_hsw_vs_prepare(&slot, tnl, draw->centre_offset,
                                     tnl->segment_count != 0ul ?
                                         tnl->segments[0].constants :
                                         tnl->constants,
                                     vs);
    if (program == 0) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
        return -1;
    }
    if (tnl->normals != 0) {
        vs->normals = v9x_d3d_hsw_write_normals(&slot, tnl->normals,
                                                tnl->vertex_count);
    }
    for (seg = 1ul; seg < tnl->segment_count; ++seg) {
        V9X_D3D_HSW_LAYOUT layout;
        struct v9x_hsw_vs_segment *out = &v9x_d3d_hsw_segs[seg - 1ul];
        DWORD seg_kernel = 0ul;

        v9x_d3d_hsw_segment_layout(&slot, seg, &layout);
        reason = v9x_d3d_hsw_write_state_at(&tnl->segments[seg].draw,
                                            &v9x_d3d_hsw_seg_state[seg],
                                            &slot, &layout, &seg_kernel);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return -1;
        }
        out->kernel = seg_kernel;
        out->binding_table = layout.binding_table;
        out->sampler = layout.sampler;
        out->blend = layout.blend;
        out->cc = layout.cc;
        out->depth_test = layout.ds;
        out->constants = v9x_d3d_hsw_write_constants(
            &slot, program, tnl->segments[seg].constants, seg);
        out->first_index = tnl->segments[seg].first_index;
        out->index_count = tnl->segments[seg].index_count;
    }
    V9X_TIME_END(V9X_TIME_RING_SPACE_WAIT, timed);

    /* The copy into the uncached aperture is most of a T&L draw's CPU
     * time; timed as the TL path's vertex copy is (RingWrite). */
    timed = V9X_TIME_BEGIN();
    target = v9x_d3d_hsw_reserve(slot.vertex_off);
    source = (const v9x_u32 *)vertices;
    if (d->tl_uv1) {
        uv1 = (const v9x_u32 *)draw->texcoords1;
        for (index = 0ul; index < tnl->vertex_count; ++index) {
            for (word = 0ul; word < V9X_HSW_TL_VERTEX_BYTES / 4ul; ++word) {
                *target++ = *source++;
            }
            *target++ = *uv1++;
            *target++ = *uv1++;
        }
    } else {
        for (word = 0ul;
             word < tnl->vertex_count * V9X_HSW_TL_VERTEX_BYTES / 4ul;
             ++word) {
            *target++ = source[word];
        }
    }
    /* Two indices a dword, as Haswell reads 16-bit indices little-endian;
     * the last dword and the rest of its line zero. */
    target = v9x_d3d_hsw_reserve(slot.vertex_off + index_off);
    for (index = 0ul; index < (index_end - index_off) / 4ul; ++index) {
        DWORD low = index * 2ul;
        v9x_u32 value = 0ul;

        if (low < tnl->index_count) {
            value = (v9x_u32)tnl->indices[low];
        }
        if (low + 1ul < tnl->index_count) {
            value |= (v9x_u32)tnl->indices[low + 1ul] << 16;
        }
        target[index] = value;
    }
    V9X_TIME_END(V9X_TIME_RING_WRITE, timed);

    d->kernel = kernel;
    d->vertices = V9X_D3D_HSW_GFX(slot.vertex_off);
    d->vertex_count = tnl->vertex_count;
    d->indices = V9X_D3D_HSW_GFX(slot.vertex_off + index_off);
    d->index_count = tnl->segment_count != 0ul ?
                         tnl->segments[0].index_count : tnl->index_count;
    d->strip = 0u;
    vs->segments = v9x_d3d_hsw_segs;
    vs->segment_count = tnl->segment_count > 1ul ?
                            (v9x_u8)(tnl->segment_count - 1ul) : (v9x_u8)0u;
    /* The batch's one 3DSTATE_WM serves every segment, while each points
     * at its own blend state and kernel: Kill Pixel if any of them
     * alpha-tests or keys. */
    for (seg = 1ul; seg < tnl->segment_count; ++seg) {
        if (v9x_d3d_hsw_seg_state[seg].blend.alpha_test != 0u ||
            v9x_d3d_hsw_seg_state[seg].desc.color_key != 0ul) {
            d->alpha_test = 1u;
        }
    }
    /* The batch in the vertex area's last 4 KB, which the submission
     * starts from in place of the slot's batch area (the tail's layout
     * above). */
    slot.batch_off = slot.vertex_off + slot.vertex_bytes -
                     V9X_D3D_HSW_TNL_BATCH;
    slot.batch_bytes = V9X_D3D_HSW_TNL_BATCH;
    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                             slot.batch_bytes / 4ul);
    /* The state span reaches the end of the slot's vertex area, where the
     * later segments' state is (v9x_d3d_hsw_segment_layout), and past it
     * to the vertex-kernel cache. */
    if (v9x_intel_hsw_draw_workload_vs(&batch,
                                       V9X_D3D_HSW_GFX(slot.state_off),
                                       V9X_D3D_HSW_TNL_STATE_BYTES(slot),
                                       d, vs, V9X_D3D_HSW_CRUMB_GFX,
                                       tnl->index_count / 3ul) !=
        V9X_STATUS_OK) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
        return -1;
    }
    if (!V9X_D3D_HSW_SUBMIT(3, &slot, wait_after)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

static int v9x_d3d_hsw_draw_tnl_body(const V9X_R3D_DRAW *draw,
                                     const V9X_R3D_VERTEX *vertices,
                                     DWORD triangle_count,
                                     const V9X_R3D_TNL *tnl);

/* The whole T&L draw timed as the TL draw is (EngineDraw), so V9XTRACE's
 * per-batch split covers both paths. */
static int v9x_d3d_hsw_draw_tnl(const V9X_R3D_DRAW *draw,
                                const V9X_R3D_VERTEX *vertices,
                                DWORD triangle_count,
                                const V9X_R3D_TNL *tnl)
{
    DWORD started = V9X_TIME_BEGIN();
    int result = v9x_d3d_hsw_draw_tnl_body(draw, vertices, triangle_count,
                                           tnl);

    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return result;
}

static int v9x_d3d_hsw_draw_tnl_body(const V9X_R3D_DRAW *draw,
                                     const V9X_R3D_VERTEX *vertices,
                                     DWORD triangle_count,
                                     const V9X_R3D_TNL *tnl)
{
    V9X_D3D_HSW_STATE state;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    struct v9x_hsw_vs_draw vs;
    DWORD reason;
    DWORD kernel = 0ul;
    DWORD done = 0ul;
    DWORD count;
    DWORD limit;
    DWORD index;
    DWORD vertex;
    long x0;
    long y0;
    long x1;
    long y1;
    int wait_after;
    const v9x_u32 *source;
    const v9x_u32 *uv1;
    v9x_u32 *target;

    if (draw == 0 || vertices == 0 || tnl == 0 || triangle_count == 0ul ||
        !v9x_d3d_hsw_tnl_available() ||
        !v9x_d3d_hsw_tnl_key_runs(tnl) ||
        tnl->viewport_width > 2.0f * V9X_D3D_HSW_GUARD_HALF ||
        tnl->viewport_height > 2.0f * V9X_D3D_HSW_GUARD_HALF ||
        tnl->segment_count > V9X_HSW_VS_SEGMENTS_MAX + 1ul ||
        (tnl->segment_count != 0ul &&
         (tnl->indices == 0 || tnl->segments[0].first_index != 0ul))) {
        return -1;
    }
    if (!v9x_d3d_hsw_ready()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_NOT_READY);
        return -1;
    }
    /* Segmented (step 3b): the first segment is the batch's own draw, and
     * the request's draw supplied only what every segment shares. */
    if (tnl->segment_count != 0ul) {
        draw = &tnl->segments[0].draw;
    }
    reason = v9x_d3d_hsw_map(draw, &state);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        return -1;
    }

    /* The pixels the triangles may reach: the state's scissor and the
     * viewport, both inclusive here. Triangles the guard band passes
     * untouched reach past the viewport, and OpenGL and Direct3D both clip
     * to it. */
    x0 = v9x_d3d_hsw_floor(tnl->viewport_x);
    y0 = v9x_d3d_hsw_floor(tnl->viewport_y);
    x1 = v9x_d3d_hsw_floor(tnl->viewport_x + tnl->viewport_width) - 1l;
    y1 = v9x_d3d_hsw_floor(tnl->viewport_y + tnl->viewport_height) - 1l;
    if (state.scissor_empty || x1 < (long)state.scissor[0] ||
        y1 < (long)state.scissor[1] || x0 > (long)state.scissor[2] ||
        y0 > (long)state.scissor[3]) {
        return 1;
    }
    if (x0 < (long)state.scissor[0]) {
        x0 = (long)state.scissor[0];
    }
    if (y0 < (long)state.scissor[1]) {
        y0 = (long)state.scissor[1];
    }
    if (x1 > (long)state.scissor[2]) {
        x1 = (long)state.scissor[2];
    }
    if (y1 > (long)state.scissor[3]) {
        y1 = (long)state.scissor[3];
    }

    if (!v9x_d3d_hsw_wait_blitter()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        return -1;
    }
    (void)v9x_flip_wait_done();
    wait_after = v9x_d3d_hsw_draw_waits(draw);

    v9x_d3d_hsw_draw_desc(draw, &state, &d);
    d.scissor = 1u;
    d.scissor_x0 = (v9x_u16)x0;
    d.scissor_y0 = (v9x_u16)y0;
    d.scissor_x1 = (v9x_u16)x1;
    d.scissor_y1 = (v9x_u16)y1;
    d.cull = v9x_d3d_hsw_cull_of(tnl->cull);
    /* The VS makes these colours, so the core cannot copy them: the chip
     * takes the provoking vertex's. The fog factor is the specular alpha
     * and stays interpolated, so a fogged draw's specular does too. */
    if (draw->shade_mode == V9X_R3D_SHADE_FLAT) {
        d.flat = V9X_HSW_DRAW_FLAT_DIFFUSE;
        if (draw->fog_enable == 0ul) {
            d.flat |= V9X_HSW_DRAW_FLAT_SPECULAR;
        }
    }
    vs.sf_clip_viewport = V9X_HSW_SHADE_VS_SF_CLIP_VIEWPORT;
    vs.cc_viewport = V9X_HSW_SHADE_VS_CC_VIEWPORT;
    vs.provoking = (v9x_u8)tnl->provoking;
    vs.segments = 0;
    vs.segment_count = 0u;
    vs.normals = 0ul;
    vs.binding_table = 0ul;
    limit = d.tl_uv1 ? V9X_D3D_HSW_MAX_TRIANGLES2 : V9X_D3D_HSW_MAX_TRIANGLES;
    /* A piece's normals fit the slot's T&L area too. */
    if (tnl->normals != 0 &&
        limit > V9X_HSW_PIPE_TNL_NORMAL_BYTES /
                    (3ul * V9X_HSW_VS_NORMAL_BYTES)) {
        limit = V9X_HSW_PIPE_TNL_NORMAL_BYTES /
                (3ul * V9X_HSW_VS_NORMAL_BYTES);
    }
    if (tnl->indices != 0) {
        return v9x_d3d_hsw_draw_tnl_indexed(draw, vertices, tnl, &state, &d,
                                            &vs, wait_after);
    }

    while (done < triangle_count) {
        if (!v9x_d3d_hsw_wait_slot(&slot)) {
            v9x_d3d_hsw_count_refusal(done == 0ul ? V9X_D3D_HSW_REFUSE_IDLE :
                                                    V9X_D3D_HSW_REFUSE_PIECE);
            return done == 0ul ? -1 : 0;
        }
        reason = v9x_d3d_hsw_write_state(draw, &state, &slot, &kernel);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return done == 0ul ? -1 : 0;
        }
        if (v9x_d3d_hsw_vs_prepare(&slot, tnl, draw->centre_offset,
                                   tnl->constants, &vs) == 0) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
            return done == 0ul ? -1 : 0;
        }
        d.kernel = kernel;
        d.vertices = V9X_D3D_HSW_GFX(slot.vertex_off);

        /* The vertices as they came: object space, nothing to guard or
         * cut on the CPU - the clipper does both. */
        target = v9x_d3d_hsw_reserve(slot.vertex_off);
        count = triangle_count - done;
        if (count > limit) {
            count = limit;
        }
        source = (const v9x_u32 *)(vertices + done * 3ul);
        if (d.tl_uv1) {
            uv1 = (const v9x_u32 *)(draw->texcoords1 + done * 3ul * 2ul);
            for (vertex = 0ul; vertex < count * 3ul; ++vertex) {
                for (index = 0ul; index < V9X_HSW_TL_VERTEX_BYTES / 4ul;
                     ++index) {
                    *target++ = *source++;
                }
                *target++ = *uv1++;
                *target++ = *uv1++;
            }
        } else {
            for (index = 0ul;
                 index < count * 3ul * V9X_HSW_TL_VERTEX_BYTES / 4ul;
                 ++index) {
                *target++ = source[index];
            }
        }
        if (tnl->normals != 0) {
            vs.normals = v9x_d3d_hsw_write_normals(
                &slot, tnl->normals + done * 3ul * 3ul, count * 3ul);
        }
        done += count;
        d.vertex_count = count * 3ul;
        v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                                 slot.batch_bytes / 4ul);
        if (v9x_intel_hsw_draw_workload_vs(&batch,
                                           V9X_D3D_HSW_GFX(slot.state_off),
                                           V9X_D3D_HSW_TNL_STATE_BYTES(slot),
                                           &d, &vs, V9X_D3D_HSW_CRUMB_GFX,
                                           done) != V9X_STATUS_OK) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
            return done == count ? -1 : 0;
        }
        if (!V9X_D3D_HSW_SUBMIT(4, &slot, wait_after)) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
            return 0;
        }
    }
    v9x_present_note_submission();
    return 1;
}

/* A declined indexed call, counted by why (win9x_ddraw_abi.h). */
static int v9x_d3d_hsw_decline(DWORD reason, DWORD started)
{
    if (reason < V9X_D3D_INDEXED_DECLINE_REASONS) {
        ++v9x_hal->d3d_diagnostics.indexed_decline[reason];
    }
    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return -1;
}

/* 3DSTATE_SF's cull for the core's honoured cull mode (r3d_cull.h). */
static v9x_u8 v9x_d3d_hsw_cull_of(DWORD cull_mode)
{
    if (cull_mode == V9X_R3D_CULL_CW) {
        return V9X_HSW_DRAW_CULL_CW;
    }
    if (cull_mode == V9X_R3D_CULL_CCW) {
        return V9X_HSW_DRAW_CULL_CCW;
    }
    return V9X_HSW_DRAW_CULL_NONE;
}

/* The index buffer's cache line (Vol 2b's Haswell index-buffer note). */
#define V9X_D3D_HSW_INDEX_LINE 64ul

/*
 * A DrawOneIndexedPrimitive call, or a DrawPrimitives2 indexed list, whole
 * (d3d_internal.h, draw_indexed): the vertices it names copied once into
 * the slot's vertex area with the pixel centre the list path applies, the
 * indices rebased after them, one RANDOM 3DPRIMITIVE, and the back face
 * culled by 3DSTATE_SF rather than by the core.
 *
 * A second unit's coordinates come one pair per pool vertex
 * (indexed_two_units), after each vertex as the list path's TL2 vertex.
 *
 * Declined (-1, nothing submitted) for anything the list path would treat
 * differently: flat shading (the list path copies the provoking vertex's
 * colours into the other two, which a shared vertex cannot take), an index
 * past the pool, a vertex of the range that is not finite, and one past
 * half the guard band after the move: inside +/- 4096 no triangle of the
 * call can span 8K, so none needs the clip the list path would give it
 * (v9x_d3d_hsw_guard).
 *
 * A call whose range and indices do not fit one slot's vertex area goes in
 * pieces (v9x_d3d_hsw_piece), as the list path splits a long draw: each
 * piece's vertices are only the ones its triangles name, renumbered, and a
 * strip is unrolled into a list with the odd triangles turned back. Only a
 * range past V9X_D3D_HSW_POOL_MAX is declined for its size. 3DMark 2001 SE
 * on the 4570 declined 507 K calls for their size (boot 274), and their
 * 269 M triangles went through the list path's per-triangle copy.
 */
#define V9X_D3D_HSW_INDEXED_LIMIT (V9X_D3D_HSW_SPAN_LIMIT / 2.0f)

/* The largest pool a call may go in pieces from: the core's
 * (indexed_pool_vertices). */
#define V9X_D3D_HSW_POOL_MAX 8192ul
/* What a piece can hold: vertices of the smallest stride a piece takes
 * (16 bytes, draw_indexed_fvf's least), and indices, each alone. It was
 * the 32-byte TL vertex's count: an own-format list of 24- or 28-byte
 * vertices placed more, past the order into the indices after it, and
 * 3DMark 2001 SE's Nature drew bands to the corner from the fisherman
 * (2026-12-19, bisected to da735be4). */
#define V9X_D3D_HSW_PIECE_MIN_STRIDE 16ul
#define V9X_D3D_HSW_PIECE_VERTICES \
    (V9X_HSW_PIPE_VERTEX_BYTES / V9X_D3D_HSW_PIECE_MIN_STRIDE)
#define V9X_D3D_HSW_PIECE_INDICES (V9X_HSW_PIPE_VERTEX_BYTES / 2ul)

/* Which piece last named each pool vertex, and its number in that piece:
 * a piece is a new generation, so nothing is cleared between pieces. */
static DWORD v9x_d3d_hsw_piece_named[V9X_D3D_HSW_POOL_MAX];
static v9x_u16 v9x_d3d_hsw_piece_place[V9X_D3D_HSW_POOL_MAX];
static DWORD v9x_d3d_hsw_piece_generation;
/* The piece's vertices, as pool numbers in piece order, and its indices. */
static v9x_u16 v9x_d3d_hsw_piece_order[V9X_D3D_HSW_PIECE_VERTICES];
static v9x_u16 v9x_d3d_hsw_piece_indices[V9X_D3D_HSW_PIECE_INDICES];

/* Bytes rounded up to the index buffer's cache line. */
static DWORD v9x_d3d_hsw_index_lines(DWORD bytes)
{
    return (bytes + V9X_D3D_HSW_INDEX_LINE - 1ul) &
           ~(V9X_D3D_HSW_INDEX_LINE - 1ul);
}

/*
 * The next piece of a call, from triangle *next: as many whole triangles
 * as fit one slot with their vertices of vertex_bytes each and the indices
 * after them. Fills v9x_d3d_hsw_piece_order with *used pool vertices and
 * v9x_d3d_hsw_piece_indices with the piece's list; returns its index
 * count and moves *next past it. A triangle's new vertices are counted
 * before they are known to be distinct, so a degenerate one may end a
 * piece early; never wrongly late.
 */
static DWORD v9x_d3d_hsw_piece(const v9x_u16 *indices, DWORD triangles,
                               int strip, DWORD vertex_bytes, DWORD base,
                               DWORD *next, DWORD *used)
{
    DWORD count = 0ul;
    DWORD placed = 0ul;
    DWORD t;
    DWORD k;
    DWORD corner[3];

    if (++v9x_d3d_hsw_piece_generation == 0ul) {
        for (k = 0ul; k < V9X_D3D_HSW_POOL_MAX; ++k) {
            v9x_d3d_hsw_piece_named[k] = 0ul;
        }
        v9x_d3d_hsw_piece_generation = 1ul;
    }
    for (t = *next; t < triangles; ++t) {
        DWORD fresh = 0ul;

        if (strip) {
            /* An odd strip triangle winds the other way: its last two
             * corners swap, as the core's strip unroll does. */
            corner[0] = (DWORD)indices[t] - base;
            corner[1] = (DWORD)indices[t + ((t & 1ul) ? 2ul : 1ul)] - base;
            corner[2] = (DWORD)indices[t + ((t & 1ul) ? 1ul : 2ul)] - base;
        } else {
            corner[0] = (DWORD)indices[t * 3ul] - base;
            corner[1] = (DWORD)indices[t * 3ul + 1ul] - base;
            corner[2] = (DWORD)indices[t * 3ul + 2ul] - base;
        }
        for (k = 0ul; k < 3ul; ++k) {
            if (v9x_d3d_hsw_piece_named[corner[k]] !=
                v9x_d3d_hsw_piece_generation) {
                ++fresh;
            }
        }
        if (v9x_d3d_hsw_index_lines((placed + fresh) * vertex_bytes) +
            v9x_d3d_hsw_index_lines((count + 3ul) * 2ul) >
            V9X_HSW_PIPE_VERTEX_BYTES ||
            placed + fresh > V9X_D3D_HSW_PIECE_VERTICES ||
            count + 3ul > V9X_D3D_HSW_PIECE_INDICES) {
            break;
        }
        for (k = 0ul; k < 3ul; ++k) {
            if (v9x_d3d_hsw_piece_named[corner[k]] !=
                v9x_d3d_hsw_piece_generation) {
                v9x_d3d_hsw_piece_named[corner[k]] =
                    v9x_d3d_hsw_piece_generation;
                v9x_d3d_hsw_piece_place[corner[k]] = (v9x_u16)placed;
                v9x_d3d_hsw_piece_order[placed] = (v9x_u16)corner[k];
                ++placed;
            }
            v9x_d3d_hsw_piece_indices[count++] =
                v9x_d3d_hsw_piece_place[corner[k]];
        }
    }
    *next = t;
    *used = placed;
    return count;
}

/* One pool vertex into a slot: x and y moved by the pixel centre, the rest
 * as given, then unit 1's pair when the draw has one (the TL2 vertex). */
static v9x_u32 *v9x_d3d_hsw_put_pool_vertex(v9x_u32 *target,
                                            const V9X_R3D_DRAW *draw,
                                            const V9X_R3D_VERTEX *pool,
                                            DWORD index)
{
    const v9x_u32 *words = (const v9x_u32 *)&pool[index];
    const v9x_u32 *pair;
    DWORD word;
    union {
        float value;
        v9x_u32 bits;
    } moved;

    moved.value = pool[index].sx + draw->centre_offset;
    *target++ = moved.bits;
    moved.value = pool[index].sy + draw->centre_offset;
    *target++ = moved.bits;
    for (word = 2ul; word < V9X_HSW_TL_VERTEX_BYTES / 4ul; ++word) {
        *target++ = words[word];
    }
    if (draw->texcoords1 != 0) {
        pair = (const v9x_u32 *)(draw->texcoords1 + index * 2ul);
        *target++ = pair[0];
        *target++ = pair[1];
    }
    return target;
}

/* Pool vertices first..last into a slot, as v9x_d3d_hsw_put_pool_vertex
 * puts each: one call a draw, not one a vertex. */
static v9x_u32 *v9x_d3d_hsw_put_pool_range(v9x_u32 *target,
                                           const V9X_R3D_DRAW *draw,
                                           const V9X_R3D_VERTEX *pool,
                                           DWORD first, DWORD last)
{
    float centre = draw->centre_offset;
    DWORD index;
    union {
        float value;
        v9x_u32 bits;
    } moved;

    if (draw->texcoords1 != 0) {
        for (index = first; index <= last; ++index) {
            target = v9x_d3d_hsw_put_pool_vertex(target, draw, pool, index);
        }
        return target;
    }
    for (index = first; index <= last; ++index) {
        const v9x_u32 *words = (const v9x_u32 *)&pool[index];

        moved.value = pool[index].sx + centre;
        target[0] = moved.bits;
        moved.value = pool[index].sy + centre;
        target[1] = moved.bits;
        target[2] = words[2];
        target[3] = words[3];
        target[4] = words[4];
        target[5] = words[5];
        target[6] = words[6];
        target[7] = words[7];
        target += V9X_HSW_TL_VERTEX_BYTES / 4ul;
    }
    return target;
}

/*
 * An indexed call too large for one slot, in pieces (v9x_d3d_hsw_piece),
 * each a batch of its own with its state written to its slot, as the list
 * path's pieces are (v9x_d3d_hsw_draw_batch). Every piece is a list, so a
 * strip's winding is the piece builder's. 1 when every piece went; 0 when
 * one was refused, possibly after others went, as the list path's.
 */
static int v9x_d3d_hsw_draw_pieces(const V9X_R3D_DRAW *draw,
                                   const V9X_D3D_HSW_STATE *state,
                                   const V9X_R3D_VERTEX *pool,
                                   const v9x_u16 *indices, DWORD index_count,
                                   int strip, DWORD cull_mode, int wait_after)
{
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    DWORD vertex_size = draw->texcoords1 != 0 ? V9X_HSW_TL2_VERTEX_BYTES
                                              : V9X_HSW_TL_VERTEX_BYTES;
    DWORD triangles = strip ? index_count - 2ul : index_count / 3ul;
    DWORD next = 0ul;
    DWORD used;
    DWORD count;
    DWORD vertex_bytes;
    DWORD index_bytes;
    DWORD kernel = 0ul;
    DWORD reason;
    DWORD index;
    v9x_u32 *target;
    volatile v9x_u16 *index_at;

    while (next < triangles) {
        int first_piece = next == 0ul;

        count = v9x_d3d_hsw_piece(indices, triangles, strip, vertex_size, 0ul,
                                  &next, &used);
        if (count == 0ul) {
            /* One triangle always fits a slot; nothing to draw is a
             * builder fault, not a reason to spin. */
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
            return 0;
        }
        if (!v9x_d3d_hsw_wait_slot(&slot)) {
            v9x_d3d_hsw_count_refusal(first_piece ?
                                      V9X_D3D_HSW_REFUSE_IDLE :
                                      V9X_D3D_HSW_REFUSE_PIECE);
            return 0;
        }
        reason = v9x_d3d_hsw_write_state(draw, state, &slot, &kernel);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return 0;
        }

        /* The piece's vertices in its order, then its indices and the
         * rest of their cache line zeroed. TAIL's drain publishes both. */
        vertex_bytes = v9x_d3d_hsw_index_lines(used * vertex_size);
        index_bytes = v9x_d3d_hsw_index_lines(count * 2ul);
        target = v9x_d3d_hsw_reserve(slot.vertex_off);
        for (index = 0ul; index < used; ++index) {
            target = v9x_d3d_hsw_put_pool_vertex(
                target, draw, pool, (DWORD)v9x_d3d_hsw_piece_order[index]);
        }
        index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(slot.vertex_off +
                                                           vertex_bytes);
        for (index = 0ul; index < count; ++index) {
            index_at[index] = v9x_d3d_hsw_piece_indices[index];
        }
        for (index = count; index < index_bytes / 2ul; ++index) {
            index_at[index] = 0u;
        }

        v9x_d3d_hsw_draw_desc(draw, state, &d);
        d.kernel = kernel;
        d.vertices = V9X_D3D_HSW_GFX(slot.vertex_off);
        d.vertex_count = used;
        d.indices = V9X_D3D_HSW_GFX(slot.vertex_off + vertex_bytes);
        d.index_count = count;
        d.strip = 0u;
        d.cull = v9x_d3d_hsw_cull_of(cull_mode);
        v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                                 slot.batch_bytes / 4ul);
        if (v9x_d3d_hsw_workload(&batch,
                                 V9X_D3D_HSW_GFX(slot.state_off),
                                 slot.state_span, &d,
                                 V9X_D3D_HSW_CRUMB_GFX,
                                 next) != V9X_STATUS_OK) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
            return 0;
        }
        if (!V9X_D3D_HSW_SUBMIT(5, &slot, wait_after)) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
            return 0;
        }
    }
    return 1;
}

static int v9x_d3d_hsw_draw_indexed(const V9X_R3D_DRAW *draw,
                                    const V9X_R3D_VERTEX *pool,
                                    DWORD vertex_count,
                                    const v9x_u16 *indices,
                                    DWORD index_count,
                                    int strip,
                                    DWORD cull_mode)
{
    V9X_D3D_HSW_STATE state;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    DWORD started = V9X_TIME_BEGIN();
    DWORD first = 0xfffffffful;
    DWORD last = 0ul;
    DWORD count;
    DWORD vertex_bytes;
    DWORD index_bytes;
    DWORD reason;
    DWORD kernel = 0ul;
    DWORD index;
    DWORD vertex_size;
    int two;
    int pieces;
    int drawn;
    int wait_after;
    v9x_u32 *target;
    volatile v9x_u16 *index_at;

    if (draw == 0 || pool == 0 || indices == 0 || index_count < 3ul ||
        (!strip && index_count % 3ul != 0ul) || !v9x_d3d_hsw_ready()) {
        return v9x_d3d_hsw_decline(V9X_D3D_INDEXED_DECLINE_SHAPE, started);
    }
    two = draw->texcoords1 != 0 ? 1 : 0;
    vertex_size = two ? V9X_HSW_TL2_VERTEX_BYTES : V9X_HSW_TL_VERTEX_BYTES;
    if (draw->shade_mode == V9X_R3D_SHADE_FLAT) {
        return v9x_d3d_hsw_decline(V9X_D3D_INDEXED_DECLINE_STATE, started);
    }
    for (index = 0ul; index < index_count; ++index) {
        DWORD vertex = (DWORD)indices[index];

        if (vertex >= vertex_count) {
            return v9x_d3d_hsw_decline(V9X_D3D_INDEXED_DECLINE_INDEX,
                                       started);
        }
        if (vertex < first) {
            first = vertex;
        }
        if (vertex > last) {
            last = vertex;
        }
    }
    count = last - first + 1ul;
    vertex_bytes = v9x_d3d_hsw_index_lines(count * vertex_size);
    index_bytes = v9x_d3d_hsw_index_lines(index_count * 2ul);
    pieces = vertex_bytes + index_bytes > V9X_HSW_PIPE_VERTEX_BYTES ? 1 : 0;
    if (pieces && last >= V9X_D3D_HSW_POOL_MAX) {
        if (count > v9x_hal->d3d_diagnostics.indexed_decline_range_max) {
            v9x_hal->d3d_diagnostics.indexed_decline_range_max = count;
        }
        return v9x_d3d_hsw_decline(V9X_D3D_INDEXED_DECLINE_RANGE, started);
    }
    /* Every vertex of the range finite and inside +/- 4096 after the
     * move: by the floats' bits, the magnitude below 4096.0f's (45800000h),
     * which no infinity or NaN is - the x87's compares cost a vertex more
     * than its copy (2026-12-17). -4096 itself, which the compares let
     * through, is the next path's. */
    {
        float centre = draw->centre_offset;
        union {
            float value;
            v9x_u32 bits;
        } x, y;

        for (index = first; index <= last; ++index) {
            x.value = pool[index].sx + centre;
            y.value = pool[index].sy + centre;
            if ((x.bits & 0x7ffffffful) < 0x45800000ul &&
                (y.bits & 0x7ffffffful) < 0x45800000ul) {
                continue;
            }
            if ((x.bits & 0x7f800000ul) == 0x7f800000ul ||
                (y.bits & 0x7f800000ul) == 0x7f800000ul) {
                return v9x_d3d_hsw_decline(V9X_D3D_INDEXED_DECLINE_VERTEX,
                                           started);
            }
            return v9x_d3d_hsw_decline(V9X_D3D_INDEXED_DECLINE_GUARD,
                                       started);
        }
    }
    /* Two units only with the pairs to draw them, and the pairs only with
     * two units. */
    reason = v9x_d3d_hsw_map(draw, &state);
    if (reason != V9X_D3D_HSW_REFUSE_NONE ||
        (state.textured == 2 ? 1 : 0) != two) {
        return v9x_d3d_hsw_decline(V9X_D3D_INDEXED_DECLINE_STATE, started);
    }
    if (state.scissor_empty) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 1;
    }
    if (state.textured >= 1 && state.texture[0].levels > 1u) {
        ++v9x_hal->d3d_diagnostics.mip_draws;
    }
    /* The waits draw_batch makes, for the same reasons. */
    if (!v9x_d3d_hsw_wait_blitter()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 0;
    }
    {
        int waited = v9x_flip_wait_done();

        if (waited != V9X_FLIP_WAIT_NONE) {
            ++v9x_hal->d3d_diagnostics.draws_flip_waited;
            if (waited == V9X_FLIP_WAIT_TIMEOUT) {
                ++v9x_hal->d3d_diagnostics.draws_flip_wait_timeouts;
            }
        }
    }
    wait_after = v9x_d3d_hsw_draw_waits(draw);
    if (count > v9x_hal->d3d_diagnostics.indexed_drawn_range_max) {
        v9x_hal->d3d_diagnostics.indexed_drawn_range_max = count;
    }
    if (pieces) {
        drawn = v9x_d3d_hsw_draw_pieces(draw, &state, pool, indices,
                                        index_count, strip, cull_mode,
                                        wait_after);
        if (drawn) {
            v9x_present_note_submission();
        }
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return drawn;
    }
    /* A call whose vertices and indices fit where the shared batch has
     * room joins it (v9x_d3d_hsw_join). */
    {
        DWORD at = 0ul;
        DWORD room = 0ul;
        int mode;

        v9x_d3d_hsw_draw_desc(draw, &state, &d);
        d.vertex_count = count;
        d.index_count = index_count;
        d.strip = strip ? 1u : 0u;
        d.cull = v9x_d3d_hsw_cull_of(cull_mode);
        mode = v9x_d3d_hsw_join(draw, &state, &d, wait_after, &at, &room, 0);
        if (mode != V9X_D3D_HSW_JOIN_NONE) {
            if (vertex_bytes + index_bytes <= room) {
                target = v9x_d3d_hsw_put_pool_range(
                    v9x_d3d_hsw_reserve(at), draw, pool, first, last);
                index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(
                    at + vertex_bytes);
                for (index = 0ul; index < index_count; ++index) {
                    index_at[index] = (v9x_u16)((DWORD)indices[index] - first);
                }
                for (index = index_count; index < index_bytes / 2ul; ++index) {
                    index_at[index] = 0u;
                }
                d.vertices = V9X_D3D_HSW_GFX(at);
                d.indices = V9X_D3D_HSW_GFX(at + vertex_bytes);
                if (!v9x_d3d_hsw_join_draw(draw, &state, &d, mode,
                                           vertex_bytes + index_bytes)) {
                    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                    return 0;
                }
                v9x_present_note_submission();
                V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                return 1;
            }
            v9x_d3d_hsw_close_open();
        }
    }    if (!v9x_d3d_hsw_wait_slot(&slot)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 0;
    }
    reason = v9x_d3d_hsw_write_state(draw, &state, &slot, &kernel);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 0;
    }

    /* The range's vertices (v9x_d3d_hsw_put_pool_vertex); then the indices
     * rebased to the range and the rest of their cache line zeroed. TAIL's
     * drain publishes both. */
    target = v9x_d3d_hsw_put_pool_range(v9x_d3d_hsw_reserve(slot.vertex_off),
                                        draw, pool, first, last);
    index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(slot.vertex_off +
                                                       vertex_bytes);
    for (index = 0ul; index < index_count; ++index) {
        index_at[index] = (v9x_u16)((DWORD)indices[index] - first);
    }
    for (index = index_count; index < index_bytes / 2ul; ++index) {
        index_at[index] = 0u;
    }

    v9x_d3d_hsw_draw_desc(draw, &state, &d);
    d.kernel = kernel;
    d.vertices = V9X_D3D_HSW_GFX(slot.vertex_off);
    d.vertex_count = count;
    d.indices = V9X_D3D_HSW_GFX(slot.vertex_off + vertex_bytes);
    d.index_count = index_count;
    d.strip = strip ? 1u : 0u;
    d.cull = v9x_d3d_hsw_cull_of(cull_mode);
    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                             slot.batch_bytes / 4ul);
    if (v9x_d3d_hsw_workload(&batch, V9X_D3D_HSW_GFX(slot.state_off),
                             slot.state_span, &d,
                             V9X_D3D_HSW_CRUMB_GFX,
                             index_count) != V9X_STATUS_OK) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 0;
    }
    if (!V9X_D3D_HSW_SUBMIT(6, &slot, wait_after)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 0;
    }
    v9x_present_note_submission();
    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return 1;
}

/*
 * An indexed list in the application's own vertex format (draw_indexed_fvf,
 * 2026-12-18): the vertices the indices reach copied into the slot as they
 * lie, a dword at a time, and fetched by their own layout (struct
 * v9x_hsw_fvf); the half pixel is SF's viewport transform. Draw_indexed
 * converts each vertex to the TL layout in the core first, compacts the
 * pool, and copies the result again here - on the M4800 about a fifth of
 * the CPU-bound tests' samples. Haswell only (the shared batch's append
 * and the viewport live there). Declined, nothing drawn, for what the
 * converted path does differently: flat shading, a range past one slot,
 * a vertex outside the guard band's +/- 4095 or not finite.
 */
#define V9X_D3D_HSW_FVF_STRIDE_MAX 256ul

/*
 * An own-format list too large for one slot, in pieces as draw_pieces
 * builds them (v9x_d3d_hsw_piece, its indices taken from `first`): each
 * piece's vertices copied as they lie in piece order, its indices after
 * them, a batch of its own. 1 when every piece went; 0 when one was
 * refused, possibly after others went.
 */
/*
 * A projected stage's divide while a pre-transformed draw's vertices are
 * copied (V9X_D3D_FVF_SOURCE.project): per unit, the byte offsets of u and
 * of the dividing component, or V9X_D3D_FVF_NONE; set by draw_indexed_fvf
 * for its copies. u and v are divided as v9x_dp2_fvf_project divides them,
 * a component under 1e-20 in size dividing nothing.
 */
static DWORD v9x_d3d_hsw_project_u[2];
static DWORD v9x_d3d_hsw_project_q[2];
static int v9x_d3d_hsw_projecting;

static float v9x_d3d_hsw_float_of(v9x_u32 bits)
{
    union {
        v9x_u32 bits;
        float value;
    } convert;

    convert.bits = bits;
    return convert.value;
}

/* One vertex of `words` words from `from` to `to`; the address after it. */
static v9x_u32 *v9x_d3d_hsw_copy_vertex(v9x_u32 *to, const v9x_u32 *from,
                                        DWORD words)
{
    DWORD word;
    DWORD unit;

    for (word = 0ul; word < words; ++word) {
        to[word] = from[word];
    }
    for (unit = 0ul; v9x_d3d_hsw_projecting && unit < 2ul; ++unit) {
        DWORD u = v9x_d3d_hsw_project_u[unit] / 4ul;
        float q;

        if (v9x_d3d_hsw_project_q[unit] == V9X_D3D_FVF_NONE) {
            continue;
        }
        q = v9x_d3d_hsw_float_of(from[v9x_d3d_hsw_project_q[unit] / 4ul]);
        if (q < 1.0e-20f && q > -1.0e-20f) {
            continue;
        }
        to[u] = v9x_d3d_hsw_bits(v9x_d3d_hsw_float_of(from[u]) / q);
        to[u + 1ul] = v9x_d3d_hsw_bits(v9x_d3d_hsw_float_of(from[u + 1ul]) /
                                       q);
    }
    return to + words;
}

/* count vertices of `stride` bytes, consecutive, from `from` to `to`. */
static void v9x_d3d_hsw_copy_vertices(v9x_u32 *to, const v9x_u32 *from,
                                      DWORD count, DWORD stride)
{
    DWORD words = stride / 4ul;
    DWORD index;

    if (!v9x_d3d_hsw_projecting) {
        for (index = 0ul; index < count * words; ++index) {
            to[index] = from[index];
        }
        return;
    }
    for (index = 0ul; index < count; ++index) {
        to = v9x_d3d_hsw_copy_vertex(to, from, words);
        from += words;
    }
}

static int v9x_d3d_hsw_fvf_pieces(const V9X_R3D_DRAW *draw,
                                  const V9X_D3D_HSW_STATE *state,
                                  const struct v9x_hsw_fvf *fvf,
                                  const BYTE *vertices, DWORD first,
                                  const v9x_u16 *indices, DWORD index_count,
                                  DWORD cull_mode, int wait_after)
{
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    DWORD stride = (DWORD)fvf->stride;
    DWORD words = stride / 4ul;
    DWORD triangles = index_count / 3ul;
    DWORD next = 0ul;
    DWORD used;
    DWORD count;
    DWORD vertex_bytes;
    DWORD index_bytes;
    DWORD kernel = 0ul;
    DWORD reason;
    DWORD index;
    int failed;
    v9x_u32 *target;
    volatile v9x_u16 *index_at;

    v9x_d3d_hsw_close_open();
    while (next < triangles) {
        int first_piece = next == 0ul;

        count = v9x_d3d_hsw_piece(indices, triangles, 0, stride, first,
                                  &next, &used);
        if (count == 0ul) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
            return 0;
        }
        if (!v9x_d3d_hsw_wait_slot(&slot)) {
            v9x_d3d_hsw_count_refusal(first_piece ?
                                      V9X_D3D_HSW_REFUSE_IDLE :
                                      V9X_D3D_HSW_REFUSE_PIECE);
            return 0;
        }
        reason = v9x_d3d_hsw_write_state(draw, state, &slot, &kernel);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return 0;
        }
        vertex_bytes = v9x_d3d_hsw_index_lines(used * stride);
        index_bytes = v9x_d3d_hsw_index_lines(count * 2ul);
        target = v9x_d3d_hsw_reserve(slot.vertex_off);
        for (index = 0ul; index < used; ++index) {
            const v9x_u32 *from = (const v9x_u32 *)(
                vertices +
                (first + (DWORD)v9x_d3d_hsw_piece_order[index]) * stride);

            target = v9x_d3d_hsw_copy_vertex(target, from, words);
        }
        index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(slot.vertex_off +
                                                           vertex_bytes);
        for (index = 0ul; index < count; ++index) {
            index_at[index] = v9x_d3d_hsw_piece_indices[index];
        }
        for (index = count; index < index_bytes / 2ul; ++index) {
            index_at[index] = 0u;
        }
        v9x_d3d_hsw_draw_desc(draw, state, &d);
        d.kernel = kernel;
        d.vertices = V9X_D3D_HSW_GFX(slot.vertex_off);
        d.vertex_count = used;
        d.indices = V9X_D3D_HSW_GFX(slot.vertex_off + vertex_bytes);
        d.index_count = count;
        d.strip = 0u;
        d.cull = v9x_d3d_hsw_cull_of(cull_mode);
        v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                                 slot.batch_bytes / 4ul);
        v9x_intel_hsw_fvf_source(fvf);
        failed = v9x_d3d_hsw_workload(&batch,
                                      V9X_D3D_HSW_GFX(slot.state_off),
                                      slot.state_span, &d,
                                      V9X_D3D_HSW_CRUMB_GFX, next) !=
                 V9X_STATUS_OK;
        v9x_intel_hsw_fvf_source(0);
        if (failed) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
            return 0;
        }
        if (!V9X_D3D_HSW_SUBMIT(7, &slot, wait_after)) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
            return 0;
        }
    }
    return 1;
}
/* 4095.0f's bits: a magnitude below it, which no NaN or infinity has. */
#define V9X_D3D_HSW_FVF_GUARD_BITS 0x457ff000ul

static int v9x_d3d_hsw_draw_indexed_fvf(const V9X_R3D_DRAW *draw,
                                        const V9X_D3D_FVF_SOURCE *source,
                                        const v9x_u16 *indices,
                                        DWORD index_count, DWORD cull_mode)
{
    V9X_D3D_HSW_STATE state;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    struct v9x_hsw_fvf fvf;
    DWORD started = V9X_TIME_BEGIN();
    DWORD first = 0xfffffffful;
    DWORD last = 0ul;
    DWORD stride;
    DWORD count;
    DWORD words;
    DWORD vertex_bytes;
    DWORD index_bytes;
    DWORD reason;
    DWORD kernel = 0ul;
    DWORD index;
    DWORD unit;
    int two;
    int wait_after;
    int pieces;
    const v9x_u32 *from;
    v9x_u32 *target;
    volatile v9x_u16 *index_at;

    if (draw == 0 || source == 0 || indices == 0 || index_count < 3ul ||
        index_count % 3ul != 0ul || !v9x_d3d_hsw_on_gen7() ||
        !v9x_d3d_hsw_ready()) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return -1;
    }
    stride = source->stride;
    if (stride < 16ul || stride > V9X_D3D_HSW_FVF_STRIDE_MAX ||
        (stride & 3ul) != 0ul || ((DWORD)source->vertices & 3ul) != 0ul ||
        draw->shade_mode == V9X_R3D_SHADE_FLAT) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return -1;
    }
    two = draw->texcoords1 != 0 ? 1 : 0;
    if (source->index_low != V9X_D3D_FVF_NONE) {
        first = source->index_low;
        last = source->index_high;
    } else {
        for (index = 0ul; index < index_count; ++index) {
            DWORD vertex = (DWORD)indices[index];

            if (vertex < first) {
                first = vertex;
            }
            if (vertex > last) {
                last = vertex;
            }
        }
    }
    if (first > last) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return -1;
    }
    count = last - first + 1ul;
    vertex_bytes = v9x_d3d_hsw_index_lines(count * stride);
    index_bytes = v9x_d3d_hsw_index_lines(index_count * 2ul);
    /* Past one slot: in pieces, if the range fits the piece builder's
     * numbering. */
    pieces = vertex_bytes + index_bytes > V9X_HSW_PIPE_VERTEX_BYTES ? 1 : 0;
    if (pieces && count > V9X_D3D_HSW_POOL_MAX) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return -1;
    }
    /* sx and sy of every vertex in the range inside the guard band. */
    from = (const v9x_u32 *)(source->vertices + first * stride);
    for (index = 0ul; index < count; ++index) {
        const v9x_u32 *vertex =
            (const v9x_u32 *)((const BYTE *)from + index * stride);

        if ((vertex[0] & 0x7ffffffful) >= V9X_D3D_HSW_FVF_GUARD_BITS ||
            (vertex[1] & 0x7ffffffful) >= V9X_D3D_HSW_FVF_GUARD_BITS) {
            V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
            return -1;
        }
    }
    reason = v9x_d3d_hsw_map(draw, &state);
    if (reason != V9X_D3D_HSW_REFUSE_NONE ||
        (state.textured == 2 ? 1 : 0) != two) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return -1;
    }
    if (state.scissor_empty) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 1;
    }
    if (state.textured >= 1 && state.texture[0].levels > 1u) {
        ++v9x_hal->d3d_diagnostics.mip_draws;
    }
    if (!v9x_d3d_hsw_wait_blitter()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 0;
    }
    {
        int waited = v9x_flip_wait_done();

        if (waited != V9X_FLIP_WAIT_NONE) {
            ++v9x_hal->d3d_diagnostics.draws_flip_waited;
            if (waited == V9X_FLIP_WAIT_TIMEOUT) {
                ++v9x_hal->d3d_diagnostics.draws_flip_wait_timeouts;
            }
        }
    }
    wait_after = v9x_d3d_hsw_draw_waits(draw);
    if (count > v9x_hal->d3d_diagnostics.indexed_drawn_range_max) {
        v9x_hal->d3d_diagnostics.indexed_drawn_range_max = count;
    }

    fvf.stride = (v9x_u16)stride;
    fvf.elements = 0;
    fvf.element_count = 0u;
    fvf.object = 0u;
    fvf.wide = 0u;
    fvf.points = 0u;
    fvf.psize = V9X_HSW_FVF_ABSENT;
    fvf.sprite = 0u;
    fvf.normal = V9X_HSW_FVF_ABSENT;
    fvf.diffuse = source->diffuse != V9X_D3D_FVF_NONE
                      ? (v9x_u16)source->diffuse : V9X_HSW_FVF_ABSENT;
    fvf.specular = source->specular != V9X_D3D_FVF_NONE
                       ? (v9x_u16)source->specular : V9X_HSW_FVF_ABSENT;
    for (unit = 0ul; unit < 2ul; ++unit) {
        DWORD from_unit = unit == 1ul && two ? 1ul : 0ul;

        fvf.tex[unit] = source->tex[from_unit] != V9X_D3D_FVF_NONE
                            ? (v9x_u16)source->tex[from_unit]
                            : V9X_HSW_FVF_ABSENT;
        fvf.tex_floats[unit] = (v9x_u8)source->tex_floats[from_unit];
        /* A projected stage, divided as the vertices are copied; unit 1
         * only when it is a stage of its own. */
        v9x_d3d_hsw_project_q[unit] = V9X_D3D_FVF_NONE;
        if ((unit == 0ul || two) && fvf.tex[unit] != V9X_HSW_FVF_ABSENT &&
            fvf.tex_floats[unit] >= 2u &&
            source->project[from_unit] != V9X_D3D_FVF_NONE &&
            source->project[from_unit] + 4ul <= stride) {
            v9x_d3d_hsw_project_u[unit] = (DWORD)fvf.tex[unit];
            v9x_d3d_hsw_project_q[unit] = source->project[from_unit];
        }
    }
    v9x_d3d_hsw_projecting =
        v9x_d3d_hsw_project_q[0] != V9X_D3D_FVF_NONE ||
        v9x_d3d_hsw_project_q[1] != V9X_D3D_FVF_NONE;

    v9x_d3d_hsw_draw_desc(draw, &state, &d);
    d.vertex_count = count;
    d.index_count = index_count;
    d.strip = 0u;
    d.cull = v9x_d3d_hsw_cull_of(cull_mode);
    words = count * stride / 4ul;
    if (pieces) {
        int drawn = v9x_d3d_hsw_fvf_pieces(draw, &state, &fvf,
                                           source->vertices, first, indices,
                                           index_count, cull_mode,
                                           wait_after);

        if (drawn) {
            v9x_present_note_submission();
        }
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return drawn;
    }

    /* A call whose vertices and indices fit where the shared batch has
     * room joins it, as draw_indexed's do. */
    {
        DWORD at = 0ul;
        DWORD room = 0ul;
        int mode;

        mode = v9x_d3d_hsw_join(draw, &state, &d, wait_after, &at, &room, 0);
        if (mode != V9X_D3D_HSW_JOIN_NONE) {
            if (vertex_bytes + index_bytes <= room) {
                int joined;

                target = v9x_d3d_hsw_reserve(at);
                v9x_d3d_hsw_copy_vertices(target, from, count, stride);
                index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(
                    at + vertex_bytes);
                for (index = 0ul; index < index_count; ++index) {
                    index_at[index] = (v9x_u16)((DWORD)indices[index] - first);
                }
                for (index = index_count; index < index_bytes / 2ul; ++index) {
                    index_at[index] = 0u;
                }
                d.vertices = V9X_D3D_HSW_GFX(at);
                d.indices = V9X_D3D_HSW_GFX(at + vertex_bytes);
                v9x_intel_hsw_fvf_source(&fvf);
                joined = v9x_d3d_hsw_join_draw(draw, &state, &d, mode,
                                               vertex_bytes + index_bytes);
                v9x_intel_hsw_fvf_source(0);
                if (!joined) {
                    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                    return 0;
                }
                v9x_present_note_submission();
                V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                return 1;
            }
            v9x_d3d_hsw_close_open();
        }
    }
    if (!v9x_d3d_hsw_wait_slot(&slot)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 0;
    }
    reason = v9x_d3d_hsw_write_state(draw, &state, &slot, &kernel);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 0;
    }
    target = v9x_d3d_hsw_reserve(slot.vertex_off);
    v9x_d3d_hsw_copy_vertices(target, from, count, stride);
    index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(slot.vertex_off +
                                                       vertex_bytes);
    for (index = 0ul; index < index_count; ++index) {
        index_at[index] = (v9x_u16)((DWORD)indices[index] - first);
    }
    for (index = index_count; index < index_bytes / 2ul; ++index) {
        index_at[index] = 0u;
    }
    d.kernel = kernel;
    d.vertices = V9X_D3D_HSW_GFX(slot.vertex_off);
    d.indices = V9X_D3D_HSW_GFX(slot.vertex_off + vertex_bytes);
    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                             slot.batch_bytes / 4ul);
    v9x_intel_hsw_fvf_source(&fvf);
    reason = v9x_d3d_hsw_workload(&batch, V9X_D3D_HSW_GFX(slot.state_off),
                                  slot.state_span, &d, V9X_D3D_HSW_CRUMB_GFX,
                                  index_count) != V9X_STATUS_OK;
    v9x_intel_hsw_fvf_source(0);
    if (reason) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 0;
    }
    if (!V9X_D3D_HSW_SUBMIT(8, &slot, wait_after)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 0;
    }
    v9x_present_note_submission();
    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return 1;
}

/*
 * An indexed list of object-space vertices in the application's own format
 * (draw_tnl_fvf, 2026-12-18), for the vertex stage to transform and light:
 * the index range's vertices copied as they lie, the indices after them,
 * the key's kernel and constants as draw_tnl's indexed path writes them,
 * and VERTEX_ELEMENTS from the format (struct v9x_hsw_fvf, object). One
 * slot a draw. Declined, nothing drawn, for a range past the slot's vertex
 * area less the T&L tail.
 */
/* A T&L draw's vertices into the slot: count from `first`, or the ones
 * source->gather names in its order. */
/*
 * dwords words from src to dst by the CPU's string move: the slot is
 * write-combined, and rep movsd fills its lines whole where a loop of
 * single stores did not keep up (v9x_d3d_hsw_tnl_copy, 7.7 % of a T&L
 * 3DMark 2001 SE run's samples, 2026-12-18).
 */
#ifdef __WATCOMC__
static void v9x_d3d_hsw_movsd(void *dst, const void *src, DWORD dwords);
#pragma aux v9x_d3d_hsw_movsd = \
    "cld" \
    "rep movsd" \
    parm [edi] [esi] [ecx] modify exact [edi esi ecx];
#else
static void v9x_d3d_hsw_movsd(void *dst, const void *src, DWORD dwords)
{
    v9x_u32 *to = (v9x_u32 *)dst;
    const v9x_u32 *from = (const v9x_u32 *)src;

    while (dwords-- != 0ul) {
        *to++ = *from++;
    }
}
#endif

/* The census reads these whether or not the measurement is built. */
DWORD v9x_d3d_hsw_cbench[16][4];
DWORD v9x_d3d_hsw_cbench_n;
#if V9X_D3D_HSW_COPY_BENCH
static DWORD v9x_d3d_hsw_cb_rdtsc(void);
#pragma aux v9x_d3d_hsw_cb_rdtsc = ".586" "rdtsc" value [eax] modify [edx];
#endif

static void v9x_d3d_hsw_tnl_copy(v9x_u32 *target,
                                 const V9X_D3D_FVF_SOURCE *source,
                                 DWORD first, DWORD count, DWORD stride)
{
    DWORD words = stride / 4ul;
    DWORD index;

#if V9X_D3D_HSW_COPY_BENCH
    if (source->gather == 0 && count * stride >= 32768ul &&
        v9x_d3d_hsw_cbench_n < 16ul) {
        DWORD t0 = v9x_d3d_hsw_cb_rdtsc();
        DWORD t1;
        DWORD t2;

        v9x_d3d_hsw_movsd(target, source->vertices + first * stride,
                          count * words);
        t1 = v9x_d3d_hsw_cb_rdtsc();
        v9x_d3d_hsw_movsd(target, source->vertices + first * stride,
                          count * words);
        t2 = v9x_d3d_hsw_cb_rdtsc();
        v9x_d3d_hsw_cbench[v9x_d3d_hsw_cbench_n][0] = count * stride;
        v9x_d3d_hsw_cbench[v9x_d3d_hsw_cbench_n][1] = t1 - t0;
        v9x_d3d_hsw_cbench[v9x_d3d_hsw_cbench_n][2] = t2 - t1;
        v9x_d3d_hsw_cbench[v9x_d3d_hsw_cbench_n][3] =
            (DWORD)(source->vertices + first * stride);
        ++v9x_d3d_hsw_cbench_n;
        return;
    }
#endif
    if (source->gather == 0) {
        v9x_d3d_hsw_movsd(target, source->vertices + first * stride,
                          count * words);
        return;
    }
    /* A gathered vertex is a few dwords: stored one by one, a string
     * move's start-up cost more than its copy (2026-12-18). */
    if (words <= 16ul) {
        const v9x_u8 *base = source->vertices;
        const v9x_u16 *gather = source->gather;

        for (index = 0ul; index < count; ++index) {
            const v9x_u32 *from =
                (const v9x_u32 *)(base + (DWORD)gather[index] * stride);

            switch (words) {
            case 16ul: target[15] = from[15];
            case 15ul: target[14] = from[14];
            case 14ul: target[13] = from[13];
            case 13ul: target[12] = from[12];
            case 12ul: target[11] = from[11];
            case 11ul: target[10] = from[10];
            case 10ul: target[9] = from[9];
            case 9ul: target[8] = from[8];
            case 8ul: target[7] = from[7];
            case 7ul: target[6] = from[6];
            case 6ul: target[5] = from[5];
            case 5ul: target[4] = from[4];
            case 4ul: target[3] = from[3];
            case 3ul: target[2] = from[2];
            case 2ul: target[1] = from[1];
            case 1ul: target[0] = from[0];
            default: break;
            }
            target += words;
        }
        return;
    }
    for (index = 0ul; index < count; ++index) {
        v9x_d3d_hsw_movsd(target,
                          source->vertices +
                              (DWORD)source->gather[index] * stride,
                          words);
        target += words;
    }
}

/*
 * T&L vertices copied into the open batch, reused by a later draw of the
 * same batch that reads the same vertices in the same DrawPrimitives2 call
 * (2026-12-18): multipass geometry drew from one vertex buffer range again
 * and again, each pass copying it. Within one call the runtime's buffers
 * cannot change under the driver: it flushes the call before a lock of a
 * buffer the call uses, and NOOVERWRITE promises the ranges in use stay.
 * Gathered copies (compacted draws) are not kept.
 */
#define V9X_D3D_HSW_VCOPIES 4ul

typedef struct v9x_d3d_hsw_vcopy {
    DWORD dp2;
    DWORD gen;
    const v9x_u8 *vertices;
    DWORD stride;
    DWORD first;
    DWORD count;
    DWORD gfx;
} V9X_D3D_HSW_VCOPY;

static V9X_D3D_HSW_VCOPY v9x_d3d_hsw_vcopies[V9X_D3D_HSW_VCOPIES];
static DWORD v9x_d3d_hsw_vcopy_next;
DWORD v9x_d3d_hsw_vreuse[2];

/* The graphics address of these vertices already in the open batch; 0
 * none. */
static DWORD v9x_d3d_hsw_vcopy_find(const V9X_D3D_FVF_SOURCE *source,
                                    DWORD first, DWORD count, DWORD stride)
{
    DWORD index;

    if (source->gather != 0 || !v9x_d3d_hsw_open.open) {
        return 0ul;
    }
    for (index = 0ul; index < V9X_D3D_HSW_VCOPIES; ++index) {
        const V9X_D3D_HSW_VCOPY *c = &v9x_d3d_hsw_vcopies[index];

        if (c->gfx != 0ul && c->dp2 == v9x_d3d_dp2_serial &&
            c->gen == v9x_d3d_hsw_open.gen &&
            c->vertices == source->vertices && c->stride == stride &&
            first >= c->first && first + count <= c->first + c->count) {
            return c->gfx + (first - c->first) * stride;
        }
    }
    return 0ul;
}

static void v9x_d3d_hsw_vcopy_note(const V9X_D3D_FVF_SOURCE *source,
                                   DWORD first, DWORD count, DWORD stride,
                                   DWORD gfx)
{
    V9X_D3D_HSW_VCOPY *c;

    if (source->gather != 0) {
        return;
    }
    c = &v9x_d3d_hsw_vcopies[v9x_d3d_hsw_vcopy_next % V9X_D3D_HSW_VCOPIES];
    ++v9x_d3d_hsw_vcopy_next;
    c->dp2 = v9x_d3d_dp2_serial;
    c->gen = v9x_d3d_hsw_open.gen;
    c->vertices = source->vertices;
    c->stride = stride;
    c->first = first;
    c->count = count;
    c->gfx = gfx;
}

/*
 * A T&L draw's indices into the reserve, less `first`, two to a dword
 * store, then zero to `slots` (2026-12-18: a 16-bit store per index with
 * its bounds reloaded each time was 1 % of a 3DMark 2001 SE run). `at` is
 * dword aligned: the vertex bytes before it are whole dwords.
 */
static void v9x_d3d_hsw_put_indices(volatile v9x_u16 *at,
                                    const v9x_u16 *indices, DWORD n,
                                    DWORD slots, DWORD first)
{
    volatile v9x_u32 *to = (volatile v9x_u32 *)at;
    const v9x_u16 *end = indices + (n & ~1ul);
    DWORD done = n & ~1ul;

    while (indices != end) {
        DWORD a = ((DWORD)indices[0] - first) & 0xfffful;
        DWORD b = ((DWORD)indices[1] - first) & 0xfffful;

        *to++ = (v9x_u32)(a | (b << 16));
        indices += 2;
    }
    if ((n & 1ul) != 0ul) {
        *to++ = (v9x_u32)(((DWORD)indices[0] - first) & 0xfffful);
        done += 2ul;
    }
    for (; done + 1ul < slots; done += 2ul) {
        *to++ = 0ul;
    }
    if (done < slots) {
        at[done] = 0u;
    }
}

/*
 * Static vertex buffers on the GPU (2026-12-18). A T&L draw copied the
 * vertices it reads into its slot every time - the largest cost left in
 * 3DMark 2001 SE's game tests, nearly all of it reading the application's
 * buffers. A static buffer's lock reaches the execute-buffer callbacks
 * (ops->vertex_buffer), so the buffer is copied whole into a block of
 * DirectDraw's heap at the first draw after a lock, and drawn from there
 * until the next. Kept in base order for a binary search by address. A
 * buffer locked again and again is dynamic whatever its hint, and left to
 * the per-draw copy; one the heap has no room for likewise.
 */
#define V9X_D3D_HSW_VBS          512ul
#define V9X_D3D_HSW_VB_HEAP_MAX  (12ul << 20)
#define V9X_D3D_HSW_VB_VOLATILE  8ul

typedef struct v9x_d3d_hsw_vb {
    DWORD base;
    DWORD bytes;
    DWORD dd;
    DWORD block;     /* the heap block, 0 none */
    DWORD offset;    /* its offset from fb.linear_base */
    DWORD dirty;
    DWORD locks;
    DWORD last_use;  /* the sequence that may still read the block */
    DWORD pool;      /* the block is the texture pool's */
} V9X_D3D_HSW_VB;

static V9X_D3D_HSW_VB v9x_d3d_hsw_vbs[V9X_D3D_HSW_VBS];
static DWORD v9x_d3d_hsw_vb_count;
static DWORD v9x_d3d_hsw_vb_bytes;
DWORD v9x_d3d_hsw_vb_stats[4];   /* uploads, bytes, draws, refused */

/* The index of the first entry whose base is above `address`. */
static DWORD v9x_d3d_hsw_vb_upper(DWORD address)
{
    DWORD lo = 0ul;
    DWORD hi = v9x_d3d_hsw_vb_count;

    while (lo < hi) {
        DWORD mid = (lo + hi) / 2ul;

        if (v9x_d3d_hsw_vbs[mid].base <= address) {
            lo = mid + 1ul;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/* The block given back, once nothing still to run reads it. */
static void v9x_d3d_hsw_vb_release(V9X_D3D_HSW_VB *vb)
{
    if (vb->block == 0ul) {
        return;
    }
    v9x_d3d_hsw_close_open();
    if (!v9x_d3d_hsw_render_reached(vb->last_use) &&
        !v9x_intel_hsw_pipe_idle(v9x_d3d_hsw_sent(v9x_d3d_hsw_status()),
                                 v9x_d3d_hsw_status()[
                                     V9X_INTEL_HSW_STATUS_RCS_DONE])) {
        (void)v9x_d3d_hsw_wait_rcs_why(6ul);
    }
    if (vb->pool) {
        v9x_d3d_place_pool_raw_free(vb->dd, vb->block);
    } else {
        v9x_d3d_place_raw_free(vb->dd, vb->block);
        v9x_d3d_hsw_vb_bytes -= vb->bytes;
    }
    vb->block = 0ul;
}

static void v9x_d3d_hsw_vertex_buffer(DWORD event, DWORD base, DWORD bytes,
                                      DWORD lpDD, DWORD flags)
{
    DWORD at = v9x_d3d_hsw_vb_upper(base);
    V9X_D3D_HSW_VB *vb = at != 0ul && v9x_d3d_hsw_vbs[at - 1ul].base == base
                             ? &v9x_d3d_hsw_vbs[at - 1ul] : 0;
    DWORD index;

    (void)flags;
    if (event == V9X_D3D_VB_DESTROY) {
        if (vb == 0) {
            return;
        }
        v9x_d3d_hsw_vb_release(vb);
        for (index = at - 1ul; index + 1ul < v9x_d3d_hsw_vb_count; ++index) {
            v9x_d3d_hsw_vbs[index] = v9x_d3d_hsw_vbs[index + 1ul];
        }
        --v9x_d3d_hsw_vb_count;
        return;
    }
    if (vb != 0 && (vb->bytes != bytes || vb->dd != lpDD)) {
        v9x_d3d_hsw_vb_release(vb);
        vb->bytes = bytes;
        vb->dd = lpDD;
        vb->locks = 0ul;
    }
    if (vb == 0) {
        /* Another buffer may hold this range no longer: one overlapping
         * is dropped first (its memory went back to DirectDraw). */
        if (at != 0ul &&
            v9x_d3d_hsw_vbs[at - 1ul].base + v9x_d3d_hsw_vbs[at - 1ul].bytes >
                base) {
            v9x_d3d_hsw_vertex_buffer(V9X_D3D_VB_DESTROY,
                                      v9x_d3d_hsw_vbs[at - 1ul].base, 0ul,
                                      0ul, 0ul);
            at = v9x_d3d_hsw_vb_upper(base);
        }
        while (at < v9x_d3d_hsw_vb_count &&
               v9x_d3d_hsw_vbs[at].base < base + bytes) {
            v9x_d3d_hsw_vertex_buffer(V9X_D3D_VB_DESTROY,
                                      v9x_d3d_hsw_vbs[at].base, 0ul, 0ul,
                                      0ul);
        }
        if (v9x_d3d_hsw_vb_count == V9X_D3D_HSW_VBS) {
            return;
        }
        for (index = v9x_d3d_hsw_vb_count; index > at; --index) {
            v9x_d3d_hsw_vbs[index] = v9x_d3d_hsw_vbs[index - 1ul];
        }
        ++v9x_d3d_hsw_vb_count;
        vb = &v9x_d3d_hsw_vbs[at];
        vb->base = base;
        vb->bytes = bytes;
        vb->dd = lpDD;
        vb->block = 0ul;
        vb->offset = 0ul;
        vb->locks = 0ul;
        vb->last_use = 0ul;
    }
    vb->dirty = 1ul;
    if (++vb->locks >= V9X_D3D_HSW_VB_VOLATILE && vb->block != 0ul) {
        /* Dynamic in practice: back to the per-draw copy. */
        v9x_d3d_hsw_vb_release(vb);
    }
}

/*
 * The graphics address of `count` vertices from `first` of a draw's
 * source, when they lie in a static buffer kept on the GPU, brought up to
 * date first; 0 for the per-draw copy. Called before the draw opens or
 * joins a batch: an upload may wait for the engine.
 */
static V9X_D3D_HSW_VB *v9x_d3d_hsw_vb_ready(DWORD start, DWORD end);

static DWORD v9x_d3d_hsw_vb_gfx(const V9X_D3D_FVF_SOURCE *source,
                                DWORD first, DWORD count, DWORD stride)
{
    DWORD start;
    V9X_D3D_HSW_VB *vb;

    if (v9x_d3d_hsw_vb_count == 0ul || source->gather != 0) {
        return 0ul;
    }
    start = (DWORD)(source->vertices + first * stride);
    vb = v9x_d3d_hsw_vb_ready(start, start + count * stride);
    if (vb == 0) {
        return 0ul;
    }
    vb->last_use = v9x_d3d_hsw_sent(v9x_d3d_hsw_status()) + 2ul;
    ++v9x_d3d_hsw_vb_stats[2];
    return v9x_d3d_hsw_vram(vb->offset + (start - vb->base));
}

/* The graphics address of `count` indices at `indices` when they lie in
 * a static index buffer kept on the GPU (as the vertex buffers are),
 * brought up to date first; 0 for the per-draw copy. */
static DWORD v9x_d3d_hsw_ib_gfx(const v9x_u16 *indices, DWORD count)
{
    DWORD start = (DWORD)indices;
    V9X_D3D_HSW_VB *vb;

    if (v9x_d3d_hsw_vb_count == 0ul || indices == 0 || (start & 1ul) != 0ul ||
        count == 0ul) {
        return 0ul;
    }
    vb = v9x_d3d_hsw_vb_ready(start, start + count * 2ul);
    if (vb == 0) {
        return 0ul;
    }
    vb->last_use = v9x_d3d_hsw_sent(v9x_d3d_hsw_status()) + 2ul;
    ++v9x_d3d_hsw_vb_stats[2];
    return v9x_d3d_hsw_vram(vb->offset + (start - vb->base));
}

/* ops->vertex_resident. */
static int v9x_d3d_hsw_vertex_resident(DWORD start, DWORD bytes,
                                       DWORD *base, DWORD *size)
{
    V9X_D3D_HSW_VB *vb;

    if (v9x_d3d_hsw_vb_count == 0ul || !v9x_d3d_hsw_on_gen7()) {
        return 0;
    }
    vb = v9x_d3d_hsw_vb_ready(start, start + bytes);
    if (vb == 0) {
        return 0;
    }
    *base = vb->base;
    *size = vb->bytes;
    return 1;
}

/* The buffer holding [start, end), its block up to date; null for none. */
static V9X_D3D_HSW_VB *v9x_d3d_hsw_vb_ready(DWORD start, DWORD end)
{
    DWORD at;
    V9X_D3D_HSW_VB *vb;

    at = v9x_d3d_hsw_vb_upper(start);
    if (at == 0ul) {
        return 0ul;
    }
    vb = &v9x_d3d_hsw_vbs[at - 1ul];
    if (end > vb->base + vb->bytes || end < start ||
        vb->locks >= V9X_D3D_HSW_VB_VOLATILE) {
        return 0;
    }
    if (vb->block == 0ul) {
        vb->pool = 0ul;
        if (v9x_d3d_place_pool_raw(vb->dd, vb->bytes, &vb->block,
                                   &vb->offset)) {
            vb->pool = 1ul;
        } else if (v9x_d3d_hsw_vb_bytes + vb->bytes >
                       V9X_D3D_HSW_VB_HEAP_MAX ||
                   !v9x_d3d_place_raw(vb->dd, 0x1000ul,
                                      (vb->bytes + 0xffful) / 0x1000ul,
                                      0x40ul, &vb->block, &vb->offset)) {
            ++v9x_d3d_hsw_vb_stats[3];
            /* Not again until the next lock. */
            vb->locks = V9X_D3D_HSW_VB_VOLATILE;
            vb->block = 0ul;
            return 0;
        }
        if (!vb->pool) {
            v9x_d3d_hsw_vb_bytes += vb->bytes;
        }
        vb->dirty = 1ul;
    }
    if (vb->dirty != 0ul) {
        /* The block may still be read by draws queued before the lock. */
        if (vb->last_use != 0ul &&
            !v9x_d3d_hsw_render_reached(vb->last_use)) {
            v9x_d3d_hsw_close_open();
            if (!v9x_intel_hsw_pipe_idle(
                    v9x_d3d_hsw_sent(v9x_d3d_hsw_status()),
                    v9x_d3d_hsw_status()[V9X_INTEL_HSW_STATUS_RCS_DONE])) {
                (void)v9x_d3d_hsw_wait_rcs_why(6ul);
            }
        }
        v9x_d3d_hsw_movsd((void *)(v9x_hal->fb.linear_base + vb->offset),
                          (const void *)vb->base, vb->bytes / 4ul);
        {
            DWORD tail;

            for (tail = vb->bytes & ~3ul; tail < vb->bytes; ++tail) {
                ((volatile v9x_u8 *)(v9x_hal->fb.linear_base +
                                     vb->offset))[tail] =
                    ((const v9x_u8 *)vb->base)[tail];
            }
        }
        vb->dirty = 0ul;
        ++v9x_d3d_hsw_vb_stats[0];
        v9x_d3d_hsw_vb_stats[1] += vb->bytes;
    }
    return vb;
}

/* Whether a T&L draw's fragment state and viewports are the open batch's
 * last draw's, byte for byte (V9X_D3D_HSW_OPEN, same_state). */
static void v9x_d3d_hsw_same_vp(const V9X_R3D_TNL *tnl, float centre,
                                v9x_u32 vp[7])
{
    vp[0] = v9x_d3d_hsw_bits(tnl->viewport_x);
    vp[1] = v9x_d3d_hsw_bits(tnl->viewport_y);
    vp[2] = v9x_d3d_hsw_bits(tnl->viewport_width);
    vp[3] = v9x_d3d_hsw_bits(tnl->viewport_height);
    vp[4] = v9x_d3d_hsw_bits(tnl->depth_near);
    vp[5] = v9x_d3d_hsw_bits(tnl->depth_far);
    vp[6] = v9x_d3d_hsw_bits(centre);
}

typedef char v9x_d3d_hsw_assert_state_words[
    (sizeof(V9X_D3D_HSW_STATE) % 4u) == 0u ? 1 : -1];

static int v9x_d3d_hsw_same_as_last(const V9X_D3D_HSW_STATE *state,
                                    const V9X_R3D_TNL *tnl, float centre)
{
    const V9X_D3D_HSW_OPEN *o = &v9x_d3d_hsw_open;
    const DWORD *a = (const DWORD *)state;
    const DWORD *c = (const DWORD *)&o->same_state;
    v9x_u32 vp[7];
    DWORD i;

    if (!o->same_valid) {
        return 0;
    }
    v9x_d3d_hsw_same_vp(tnl, centre, vp);
    for (i = 0ul; i < 7ul; ++i) {
        if (vp[i] != o->same_vp[i]) {
            return 0;
        }
    }
    for (i = 0ul; i < (DWORD)sizeof(*state) / 4ul; ++i) {
        if (a[i] != c[i]) {
            return 0;
        }
    }
    return 1;
}

static void v9x_d3d_hsw_same_note(const V9X_D3D_HSW_STATE *state,
                                  const V9X_R3D_TNL *tnl, float centre,
                                  const struct v9x_hsw_draw *d,
                                  const struct v9x_hsw_vs_draw *vs)
{
    V9X_D3D_HSW_OPEN *o = &v9x_d3d_hsw_open;

    o->same_state = *state;
    v9x_d3d_hsw_same_vp(tnl, centre, o->same_vp);
    o->same_kernel = d->kernel;
    o->same_binding = d->binding_table;
    o->same_sampler = d->sampler;
    o->same_blend = d->blend;
    o->same_cc = d->cc;
    o->same_ds = d->depth_test;
    o->same_sf = vs->sf_clip_viewport;
    o->same_ccvp = vs->cc_viewport;
    o->same_valid = 1;
}

/* The vertex shader a fixed-function T&L draw runs in place of its key's
 * kernel (draw_vs11 without a shader); null otherwise. */
static const V9X_D3D_VS11_DRAW *v9x_d3d_hsw_vs11_ff;

/* A vertex shader draw's user clip planes into its kernel's options. */
static void v9x_d3d_hsw_vs11_planes(const V9X_D3D_VS11_DRAW *vs11,
                                    struct v9x_hsw_vs11_options *options)
{
    DWORD k;
    DWORD c;

    options->clip = vs11->clip;
    for (k = 0ul; k < 6ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            options->plane[k][c] = vs11->plane[k][c];
        }
    }
}

/* A vertex shader draw's stream 1 stride, 0 when it has none or one the
 * vertex fetch cannot take (2026-12-20). */
static DWORD v9x_d3d_hsw_vs11_stride1(const V9X_D3D_VS11_DRAW *vs11)
{
    if (vs11 == 0 || vs11->stream1 == 0 || vs11->stride1 == 0ul ||
        vs11->stride1 > V9X_D3D_HSW_FVF_STRIDE_MAX ||
        (vs11->stride1 & 3ul) != 0ul || ((DWORD)vs11->stream1 & 3ul) != 0ul) {
        return 0ul;
    }
    return vs11->stride1;
}

/* Stream 1's vertices first to first + count - 1 into the slot at
 * `offset`, for vertex buffer 1 (v9x_hsw_fvf.stream1). */
static void v9x_d3d_hsw_vs11_copy1(const V9X_D3D_VS11_DRAW *vs11,
                                   const V9X_D3D_FVF_SOURCE *source,
                                   DWORD first, DWORD count, DWORD offset,
                                   struct v9x_hsw_fvf *fvf);

static int v9x_d3d_hsw_vs11_elements(const V9X_VS11_PROGRAM *p,
                                     DWORD stride, DWORD stride1,
                                     struct v9x_hsw_vertex_element *elements,
                                     v9x_u8 *count);
static const struct v9x_hsw_vs11_kernel *v9x_d3d_hsw_vs11_kernel(
    const V9X_VS11_PROGRAM *p, DWORD id,
    const struct v9x_hsw_vs11_options *options, DWORD *kernel);
/* The last T&L draw refused for its stride or vertex address: stride,
 * address low bits, whether a shader's, and how many. */
DWORD v9x_d3d_hsw_stride_note[4];
/* The last vertex shader draw under a DirectX 9 pixel shader refused for
 * its state (decline 3): reason and texture flags, its format and size,
 * the count. */
DWORD v9x_d3d_hsw_state3_note[4];
static void v9x_d3d_hsw_vs11_constants(const struct v9x_hsw_vs11_kernel *k,
                                       const float (*c)[4], v9x_u32 *to);
static DWORD v9x_d3d_hsw_vs11_bytes(const struct v9x_hsw_vs11_kernel *k);
static int v9x_d3d_hsw_vs11_pull(const struct v9x_hsw_vs11_kernel *k,
                                 const float (*c)[4], DWORD constants_off,
                                 const struct v9x_hsw_pipe_slot *slot,
                                 struct v9x_hsw_vs_draw *vs);
static void v9x_d3d_hsw_vs_constants_any(
    const struct v9x_hsw_vs_program *program,
    const V9X_R3D_TNL_CONSTANTS *block,
    const struct v9x_hsw_vs11_kernel *k11, const V9X_D3D_VS11_DRAW *vs11,
    v9x_u32 *to);

static int v9x_d3d_hsw_draw_tnl_fvf(const V9X_R3D_DRAW *draw,
                                    const V9X_R3D_TNL *tnl,
                                    const V9X_D3D_FVF_SOURCE *source)
{
    V9X_D3D_HSW_STATE state;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    struct v9x_hsw_vs_draw vs;
    struct v9x_hsw_fvf fvf;
    const struct v9x_hsw_vs_program *program;
    DWORD started = V9X_TIME_BEGIN();
    DWORD first = 0xfffffffful;
    DWORD last = 0ul;
    DWORD stride;
    DWORD count;
    DWORD vertex_bytes;
    DWORD index_bytes;
    DWORD reason;
    DWORD kernel = 0ul;
    DWORD index;
    DWORD unit;
    long x0;
    long y0;
    long x1;
    long y1;
    int two;
    int wait_after;
    int failed;
    v9x_u32 *target;
    volatile v9x_u16 *index_at;
    DWORD vb_gfx;
    /* Under a vertex shader (v9x_d3d_hsw_vs11_ff, draw_vs11): its kernel
     * in place of the key's, its elements in place of the format's. */
    const V9X_D3D_VS11_DRAW *vs11 = v9x_d3d_hsw_vs11_ff;
    /* A vertex shader's line list (V9X_D3D_VS11_DRAW.lines). */
    int lines = vs11 != 0 && vs11->lines != 0u;
    const struct v9x_hsw_vs11_kernel *k11 = 0;
    struct v9x_hsw_vs_program k11_program;
    struct v9x_hsw_vs11_options k11_options;
    struct v9x_hsw_vertex_element elements[V9X_VS11_INPUTS];
    v9x_u8 element_count = 0u;
    DWORD ib_gfx = 0ul;
    DWORD stream1_bytes = 0ul;

    if (draw == 0 || tnl == 0 || source == 0 || tnl->indices == 0 ||
        (source->points == 0ul
             ? tnl->index_count < (lines ? 2ul : 3ul) ||
                   tnl->index_count % (lines ? 2ul : 3ul) != 0ul
             : tnl->index_count == 0ul) ||
        tnl->segment_count != 0ul || !v9x_d3d_hsw_on_gen7() ||
        !v9x_d3d_hsw_tnl_available() ||
        (vs11 != 0 && (source->points != 0ul) != (vs11->points != 0u)) ||
        (vs11 == 0 &&
         (v9x_r3d_tnl_key_check(tnl->key) != V9X_STATUS_OK ||
          (tnl->key->flags & V9X_R3D_TNL_TWO_SIDED) != 0ul ||
          ((tnl->key->inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul &&
           source->normal == V9X_D3D_FVF_NONE))) ||
        tnl->viewport_width > 2.0f * V9X_D3D_HSW_GUARD_HALF ||
        tnl->viewport_height > 2.0f * V9X_D3D_HSW_GUARD_HALF) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 10ul;
        return -1;
    }
    stride = source->stride;
    if (stride < (vs11 != 0 ? 4ul : 12ul) ||
        stride > V9X_D3D_HSW_FVF_STRIDE_MAX ||
        (stride & 3ul) != 0ul || ((DWORD)source->vertices & 3ul) != 0ul) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        /* What was refused (V9XPS.LOG's vs-stride). */
        v9x_d3d_hsw_stride_note[0] = stride;
        v9x_d3d_hsw_stride_note[1] = (DWORD)source->vertices & 0xfffful;
        v9x_d3d_hsw_stride_note[2] = vs11 != 0 ? 1ul : 0ul;
        ++v9x_d3d_hsw_stride_note[3];
        v9x_d3d_vs_decline = 11ul;
        return -1;
    }
    if (vs11 != 0) {
        if (!v9x_d3d_hsw_vs11_elements(vs11->program, stride,
                                       v9x_d3d_hsw_vs11_stride1(vs11),
                                       elements, &element_count)) {
            V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
            v9x_d3d_vs_decline = 12ul;
            return -1;
        }
        for (unit = 0ul; unit < 4ul; ++unit) {
            k11_options.texture_from[unit] = vs11->texture_from[unit];
        }
        k11_options.fog = vs11->fog;
        k11_options.wide = 0u;
        k11_options.reach = vs11->reach;
        k11_options.points = vs11->points;
        k11_options.point[0] = vs11->point[0];
        k11_options.point[1] = vs11->point[1];
        k11_options.point[2] = vs11->point[2];
        v9x_d3d_hsw_vs11_planes(vs11, &k11_options);
    }
    if (source->index_low != V9X_D3D_FVF_NONE) {
        first = source->index_low;
        last = source->index_high;
    } else {
        for (index = 0ul; index < tnl->index_count; ++index) {
            DWORD vertex = (DWORD)tnl->indices[index];

            if (vertex < first) {
                first = vertex;
            }
            if (vertex > last) {
                last = vertex;
            }
        }
    }
    if (first > last) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 13ul;
        return -1;
    }
    count = last - first + 1ul;
    /* Indices in a static index buffer the GPU holds, over vertices in a
     * static vertex buffer: both read in place, the indices as they are
     * against the vertex they count from (2026-12-20). */
    if (source->points == 0ul) {
        ib_gfx = v9x_d3d_hsw_ib_gfx(tnl->indices, tnl->index_count);
        if (ib_gfx != 0ul) {
            vb_gfx = v9x_d3d_hsw_vb_gfx(source, 0ul, last + 1ul, stride);
            if (vb_gfx != 0ul) {
                first = 0ul;
                count = last + 1ul;
            } else {
                ib_gfx = 0ul;
            }
        }
    }
    /* Vertices in a static buffer the GPU holds: read in place, the
     * slot's vertex area for the indices alone. */
    if (ib_gfx == 0ul) {
        vb_gfx = v9x_d3d_hsw_vb_gfx(source, first, count, stride);
    }
    vertex_bytes = vb_gfx != 0ul
                       ? 0ul : v9x_d3d_hsw_index_lines(count * stride);
    index_bytes = ib_gfx != 0ul
                      ? 0ul : v9x_d3d_hsw_index_lines(tnl->index_count * 2ul);
    /* A vertex shader's stream 1, copied after the indices. */
    stream1_bytes = v9x_d3d_hsw_vs11_stride1(vs11) != 0ul
        ? v9x_d3d_hsw_index_lines(count * vs11->stride1) : 0ul;
    if (vertex_bytes + index_bytes + stream1_bytes >
        V9X_HSW_PIPE_VERTEX_BYTES - V9X_D3D_HSW_TNL_TAIL) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 14ul;
        return -1;
    }
    if (!v9x_d3d_hsw_ready()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_NOT_READY);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 15ul;
        return -1;
    }
    two = draw->texcoords1 != 0 ? 1 : 0;
    /* Zeroed first, padding and unused units too, so equal state is equal
     * bytes (V9X_D3D_HSW_OPEN, same_state). */
    {
        BYTE *z = (BYTE *)&state;
        DWORD zi;

        for (zi = 0ul; zi < (DWORD)sizeof(state); ++zi) {
            z[zi] = 0u;
        }
    }
    reason = v9x_d3d_hsw_map(draw, &state);
    if (reason != V9X_D3D_HSW_REFUSE_NONE ||
        (state.textured == 2 ? 1 : 0) != two) {
        v9x_d3d_hsw_count_refusal(reason);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 16ul;
        return -1;
    }
    /* The pixels the triangles may reach, as draw_tnl's. */
    x0 = v9x_d3d_hsw_floor(tnl->viewport_x);
    y0 = v9x_d3d_hsw_floor(tnl->viewport_y);
    x1 = v9x_d3d_hsw_floor(tnl->viewport_x + tnl->viewport_width) - 1l;
    y1 = v9x_d3d_hsw_floor(tnl->viewport_y + tnl->viewport_height) - 1l;
    if (state.scissor_empty || x1 < (long)state.scissor[0] ||
        y1 < (long)state.scissor[1] || x0 > (long)state.scissor[2] ||
        y0 > (long)state.scissor[3]) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 1;
    }
    if (x0 < (long)state.scissor[0]) {
        x0 = (long)state.scissor[0];
    }
    if (y0 < (long)state.scissor[1]) {
        y0 = (long)state.scissor[1];
    }
    if (x1 > (long)state.scissor[2]) {
        x1 = (long)state.scissor[2];
    }
    if (y1 > (long)state.scissor[3]) {
        y1 = (long)state.scissor[3];
    }
    if (!v9x_d3d_hsw_wait_blitter()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 17ul;
        return -1;
    }
    (void)v9x_flip_wait_done();
    wait_after = v9x_d3d_hsw_draw_waits(draw);

    v9x_d3d_hsw_draw_desc(draw, &state, &d);
    d.scissor = 1u;
    d.scissor_x0 = (v9x_u16)x0;
    d.scissor_y0 = (v9x_u16)y0;
    d.scissor_x1 = (v9x_u16)x1;
    d.scissor_y1 = (v9x_u16)y1;
    d.cull = v9x_d3d_hsw_cull_of(tnl->cull);
    /* As v9x_d3d_hsw_draw_tnl_body's: the chip takes the provoking
     * vertex's colours, a fogged draw's specular staying interpolated. */
    if (draw->shade_mode == V9X_R3D_SHADE_FLAT) {
        d.flat = V9X_HSW_DRAW_FLAT_DIFFUSE;
        if (draw->fog_enable == 0ul) {
            d.flat |= V9X_HSW_DRAW_FLAT_SPECULAR;
        }
    }
    vs.sf_clip_viewport = V9X_HSW_SHADE_VS_SF_CLIP_VIEWPORT;
    vs.cc_viewport = V9X_HSW_SHADE_VS_CC_VIEWPORT;
    vs.provoking = (v9x_u8)tnl->provoking;
    vs.segments = 0;
    vs.segment_count = 0u;
    vs.normals = 0ul;
    vs.binding_table = 0ul;

    fvf.stride = (v9x_u16)stride;
    fvf.elements = vs11 != 0 ? elements : 0;
    fvf.element_count = element_count;
    fvf.stream1 = 0ul;
    fvf.stream1_pitch = 0u;
    fvf.clip = vs11 != 0 ? vs11->clip : (v9x_u8)0u;
    fvf.object = 1u;
    fvf.wide = 0u;
    fvf.points = (v9x_u8)(source->points != 0ul);
    fvf.psize = source->points != 0ul && source->psize != V9X_D3D_FVF_NONE
                    ? (v9x_u16)source->psize : V9X_HSW_FVF_ABSENT;
    /* The sprite's coordinates in both units' attributes (2 and 3). */
    fvf.sprite = (v9x_u8)(source->points != 0ul && source->sprite != 0ul
                              ? 0x0cu : 0u);
    fvf.normal = source->normal != V9X_D3D_FVF_NONE
                     ? (v9x_u16)source->normal : V9X_HSW_FVF_ABSENT;
    fvf.diffuse = source->diffuse != V9X_D3D_FVF_NONE
                      ? (v9x_u16)source->diffuse : V9X_HSW_FVF_ABSENT;
    fvf.specular = source->specular != V9X_D3D_FVF_NONE
                       ? (v9x_u16)source->specular : V9X_HSW_FVF_ABSENT;
    for (unit = 0ul; unit < 2ul; ++unit) {
        DWORD from_unit = unit == 1ul && two ? 1ul : 0ul;

        fvf.tex[unit] = source->tex[from_unit] != V9X_D3D_FVF_NONE
                            ? (v9x_u16)source->tex[from_unit]
                            : V9X_HSW_FVF_ABSENT;
        fvf.tex_floats[unit] = (v9x_u8)source->tex_floats[from_unit];
    }

    /* Into the open batch of T&L draws, or opening one (v9x_d3d_hsw_join):
     * the kernel looked up first, since a miss rewrites the kernel cache
     * and closes the open batch. Each draw's push constants go after the
     * last one's in the slot's T&L area; an appended draw's viewports in
     * its own state block, after its fragment state. */
    {
        V9X_D3D_HSW_OPEN *o = &v9x_d3d_hsw_open;
        const struct v9x_hsw_vs_program *shared;
        DWORD vs_kernel = 0ul;
        DWORD at = 0ul;
        DWORD room = 0ul;
        DWORD const_bytes;
        int mode;

        if (vs11 != 0) {
            k11 = v9x_d3d_hsw_vs11_kernel(vs11->program, vs11->id,
                                          &k11_options, &vs_kernel);
            shared = 0;
            if (k11 != 0 && k11->inputs == element_count) {
                k11_program.constant_grfs = k11->constant_grfs;
                shared = &k11_program;
            }
        } else {
            shared = v9x_d3d_hsw_vs_kernel(tnl->key, 0, &vs_kernel);
        }
        if (shared == 0) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
            V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
            v9x_d3d_vs_decline = 18ul;
            return -1;
        }
        const_bytes = k11 != 0 && vs11 != 0
                          ? v9x_d3d_hsw_vs11_bytes(k11)
                          : ((DWORD)shared->constant_grfs * 32ul + 63ul) &
                                ~63ul;
        d.vertex_count = count;
        d.index_count = tnl->index_count;
        d.strip = lines ? 2u : 0u;
        /* A point list is a batch of its own: the open batch's SBE and
         * topology are triangles'. So is a draw with a second stream,
         * whose copy the joined area does not make. */
        mode = source->points != 0ul || stream1_bytes != 0ul ||
                       fvf.clip != 0u
                   ? V9X_D3D_HSW_JOIN_NONE
                   : v9x_d3d_hsw_join(draw, &state, &d, wait_after, &at,
                                      &room, 1);
        if (mode != V9X_D3D_HSW_JOIN_NONE) {
            DWORD tnl_at = mode == V9X_D3D_HSW_JOIN_OPEN ? 0ul : o->tnl_next;
            /* The same constants as the batch's last draw: its words. */
            int reuse = mode == V9X_D3D_HSW_JOIN_APPEND &&
                        source->constants_serial != 0ul &&
                        source->constants_serial == o->constants_serial &&
                        o->constants_grfs == shared->constant_grfs &&
                        (k11 == 0 || vs11 == 0 || k11->pull == 0u);

            if (reuse) {
                const_bytes = 0ul;
            }
            if (vertex_bytes + index_bytes <= room &&
                tnl_at + const_bytes <= V9X_D3D_HSW_VS_CONSTANT_ROOM) {
                DWORD constants_off = o->slot.tnl_off +
                                      V9X_HSW_PIPE_TNL_NORMAL_BYTES + tnl_at;
                DWORD copied = vb_gfx != 0ul ? vb_gfx
                             : mode == V9X_D3D_HSW_JOIN_APPEND
                                   ? v9x_d3d_hsw_vcopy_find(source, first,
                                                            count, stride)
                                   : 0ul;
                DWORD vertex_room = vertex_bytes;

                ++v9x_d3d_hsw_vreuse[0];
                if (copied != 0ul) {
                    /* The indices where the vertices would have gone. */
                    ++v9x_d3d_hsw_vreuse[1];
                    vertex_room = 0ul;
                } else {
                    target = v9x_d3d_hsw_reserve(at);
                    v9x_d3d_hsw_tnl_copy(target, source, first, count,
                                         stride);
                }
                if (ib_gfx == 0ul) {
                    index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(
                        at + vertex_room);
                    v9x_d3d_hsw_put_indices(index_at, tnl->indices,
                                            tnl->index_count,
                                            index_bytes / 2ul, first);
                }
                vs.kernel = vs_kernel;
                vs.constant_grfs = shared->constant_grfs;
                if (reuse) {
                    vs.constants = o->constants_gfx;
                } else {
                    v9x_d3d_hsw_vs_constants_any(
                        shared, tnl->constants, k11, vs11,
                        v9x_d3d_hsw_reserve(constants_off));
                    vs.constants = V9X_D3D_HSW_GFX(constants_off);
                    if (k11 != 0 && vs11 != 0) {
                        (void)v9x_d3d_hsw_vs11_pull(k11, vs11->constants,
                                                    constants_off, &o->slot,
                                                    &vs);
                    }
                }
                d.vertices = copied != 0ul ? copied : V9X_D3D_HSW_GFX(at);
                d.indices = ib_gfx != 0ul ? ib_gfx
                                          : V9X_D3D_HSW_GFX(at + vertex_room);
                if (mode == V9X_D3D_HSW_JOIN_OPEN) {
                    reason = v9x_d3d_hsw_write_state(draw, &state, &o->slot,
                                                     &kernel);
                    if (reason != V9X_D3D_HSW_REFUSE_NONE ||
                        !v9x_d3d_hsw_write_vs_state(&o->slot, tnl,
                                                    draw->centre_offset)) {
                        v9x_d3d_hsw_count_refusal(
                            reason != V9X_D3D_HSW_REFUSE_NONE
                                ? reason : V9X_D3D_HSW_REFUSE_STATE);
                        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                        v9x_d3d_vs_decline = 60ul;
                        return 0;
                    }
                    vs.sf_clip_viewport = V9X_HSW_SHADE_VS_SF_CLIP_VIEWPORT;
                    vs.cc_viewport = V9X_HSW_SHADE_VS_CC_VIEWPORT;
                    d.kernel = kernel;
                    v9x_intel_hsw_batch_init(
                        &o->batch, v9x_d3d_hsw_reserve(o->slot.batch_off),
                        o->slot.batch_bytes / 4ul);
                    v9x_intel_hsw_fvf_source(&fvf);
                    failed = v9x_intel_hsw_draw_workload_vs_open(
                                 &o->batch, V9X_D3D_HSW_GFX(o->slot.state_off),
                                 V9X_D3D_HSW_TNL_STATE_BYTES(o->slot), &d,
                                 &vs) != V9X_STATUS_OK;
                    v9x_intel_hsw_fvf_source(0);
                    if (failed) {
                        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
                        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                        v9x_d3d_vs_decline = 61ul;
                        return 0;
                    }
                    o->key = d;
                    o->state_next = V9X_D3D_HSW_SUB_FIRST;
                    o->vertex_next = 0ul;
                    o->draws = 0ul;
                    o->vs = 1;
                    o->open = 1;
                    ++o->gen;
                    v9x_d3d_hsw_same_note(&state, tnl, draw->centre_offset,
                                          &d, &vs);
                } else if (v9x_d3d_hsw_same_as_last(&state, tnl,
                                                    draw->centre_offset)) {
                    /* The last draw's block: nothing written, no room. */
                    d.kernel = o->same_kernel;
                    d.binding_table = o->same_binding;
                    d.sampler = o->same_sampler;
                    d.blend = o->same_blend;
                    d.cc = o->same_cc;
                    if (d.depth_buffer != 0ul) {
                        d.depth_test = o->same_ds;
                    }
                    vs.sf_clip_viewport = o->same_sf;
                    vs.cc_viewport = o->same_ccvp;
                    v9x_intel_hsw_fvf_source(&fvf);
                    failed = v9x_intel_hsw_draw_append_vs(&o->batch, &d, &vs) !=
                             V9X_STATUS_OK;
                    v9x_intel_hsw_fvf_source(0);
                    if (failed) {
                        o->open = 0;
                        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
                        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                        v9x_d3d_vs_decline = 62ul;
                        return 0;
                    }
                } else {
                    V9X_D3D_HSW_LAYOUT layout;
                    DWORD base = o->state_next;

                    layout.binding_table = base;
                    layout.tex_surface[0] = base + 0x20ul;
                    layout.tex_surface[1] = base + 0x40ul;
                    layout.sampler = base + 0x60ul;
                    layout.border = base + 0x80ul;
                    layout.blend = base + 0xc0ul;
                    layout.cc = base + 0x100ul;
                    layout.ds = base + 0x140ul;
                    reason = v9x_d3d_hsw_write_state_at(draw, &state, &o->slot,
                                                        &layout, &kernel);
                    if (reason != V9X_D3D_HSW_REFUSE_NONE ||
                        !v9x_d3d_hsw_write_vs_viewports(
                            &o->slot, tnl, draw->centre_offset,
                            base + V9X_D3D_HSW_SUB_SF_CLIP,
                            base + V9X_D3D_HSW_SUB_CC_VIEWPORT)) {
                        v9x_d3d_hsw_count_refusal(
                            reason != V9X_D3D_HSW_REFUSE_NONE
                                ? reason : V9X_D3D_HSW_REFUSE_STATE);
                        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                        v9x_d3d_vs_decline = 63ul;
                        return 0;
                    }
                    vs.sf_clip_viewport = base + V9X_D3D_HSW_SUB_SF_CLIP;
                    vs.cc_viewport = base + V9X_D3D_HSW_SUB_CC_VIEWPORT;
                    d.kernel = kernel;
                    d.binding_table = layout.binding_table;
                    d.sampler = layout.sampler;
                    d.blend = layout.blend;
                    d.cc = layout.cc;
                    if (d.depth_buffer != 0ul) {
                        d.depth_test = layout.ds;
                    }
                    v9x_intel_hsw_fvf_source(&fvf);
                    failed = v9x_intel_hsw_draw_append_vs(&o->batch, &d, &vs) !=
                             V9X_STATUS_OK;
                    v9x_intel_hsw_fvf_source(0);
                    if (failed) {
                        /* Room was checked; a batch past it is lost. */
                        o->open = 0;
                        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
                        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                        v9x_d3d_vs_decline = 64ul;
                        return 0;
                    }
                    o->state_next += V9X_D3D_HSW_SUB_BYTES;
                    v9x_d3d_hsw_same_note(&state, tnl, draw->centre_offset,
                                          &d, &vs);
                }
                if (copied == 0ul) {
                    v9x_d3d_hsw_vcopy_note(source, first, count, stride,
                                           V9X_D3D_HSW_GFX(at));
                }

                o->tnl_next = tnl_at + const_bytes;
                o->constants_serial = source->constants_serial;
                o->constants_gfx = vs.constants;
                o->constants_grfs = shared->constant_grfs;
                o->vertex_next += (vertex_room + index_bytes + 0x3ful) &
                                  ~0x3ful;
                ++o->draws;
                o->cc = d.cc;
                ++v9x_hal->d3d_diagnostics.m64_draws;
                v9x_d3d_hsw_join_hold();
                v9x_present_note_submission();
                V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                return 1;
            }
            v9x_d3d_hsw_close_open();
        }
    }

    v9x_d3d_hsw_close_open();
    if (!v9x_d3d_hsw_wait_slot(&slot)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 19ul;
        return -1;
    }
    reason = v9x_d3d_hsw_write_state(draw, &state, &slot, &kernel);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 20ul;
        return -1;
    }
    if (vs11 != 0) {
        DWORD vk = 0ul;
        DWORD offset = slot.tnl_off + V9X_HSW_PIPE_TNL_NORMAL_BYTES;

        program = 0;
        k11 = v9x_d3d_hsw_vs11_kernel(vs11->program, vs11->id, &k11_options,
                                      &vk);
        if (k11 != 0 && k11->inputs == element_count &&
            v9x_d3d_hsw_write_vs_state(&slot, tnl, draw->centre_offset)) {
            k11_program.constant_grfs = k11->constant_grfs;
            program = &k11_program;
            vs.kernel = vk;
            vs.constant_grfs = k11->constant_grfs;
            v9x_d3d_hsw_vs11_constants(k11, vs11->constants,
                                       v9x_d3d_hsw_reserve(offset));
            vs.constants = V9X_D3D_HSW_GFX(offset);
            if (!v9x_d3d_hsw_vs11_pull(k11, vs11->constants, offset, &slot,
                                       &vs)) {
                program = 0;
            }
        }
    } else {
        program = v9x_d3d_hsw_vs_prepare(&slot, tnl, draw->centre_offset,
                                         tnl->constants, &vs);
    }
    if (program == 0) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 21ul;
        return -1;
    }
    vs.normals = 0ul;
    if (vb_gfx != 0ul) {
        /* Read in place: the slot's vertex area holds the indices. */
        vertex_bytes = 0ul;
    } else {
        target = v9x_d3d_hsw_reserve(slot.vertex_off);
        v9x_d3d_hsw_tnl_copy(target, source, first, count, stride);
    }
    if (ib_gfx == 0ul) {
        index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(
            slot.vertex_off + vertex_bytes);
        v9x_d3d_hsw_put_indices(index_at, tnl->indices, tnl->index_count,
                                index_bytes / 2ul, first);
    }
    if (stream1_bytes != 0ul) {
        v9x_d3d_hsw_vs11_copy1(vs11, source, first, count,
                               slot.vertex_off + vertex_bytes + index_bytes,
                               &fvf);
    }
    d.kernel = kernel;
    d.vertices = vb_gfx != 0ul ? vb_gfx : V9X_D3D_HSW_GFX(slot.vertex_off);
    d.vertex_count = count;
    d.indices = ib_gfx != 0ul ? ib_gfx
                              : V9X_D3D_HSW_GFX(slot.vertex_off + vertex_bytes);
    d.index_count = tnl->index_count;
    d.strip = lines ? 2u : 0u;
    slot.batch_off = slot.vertex_off + slot.vertex_bytes -
                     V9X_D3D_HSW_TNL_BATCH;
    slot.batch_bytes = V9X_D3D_HSW_TNL_BATCH;
    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                             slot.batch_bytes / 4ul);
    v9x_intel_hsw_fvf_source(&fvf);
    failed = v9x_intel_hsw_draw_workload_vs(&batch,
                                            V9X_D3D_HSW_GFX(slot.state_off),
                                            V9X_D3D_HSW_TNL_STATE_BYTES(slot),
                                            &d, &vs, V9X_D3D_HSW_CRUMB_GFX,
                                            tnl->index_count / 3ul) !=
             V9X_STATUS_OK;
    v9x_intel_hsw_fvf_source(0);
    if (failed) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 65ul;
        return 0;
    }
    if (!V9X_D3D_HSW_SUBMIT(9, &slot, wait_after)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 66ul;
        return 0;
    }
    v9x_present_note_submission();
    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return 1;
}

/*
 * Vertex shader kernels (hsw_vs11.c, 2026-12-19), in the T&L kernels'
 * arena: by program id and options, valid while the arena's generation
 * is the one they were built under (a reset by either cache drops both).
 */
#define V9X_D3D_HSW_VS11_ENTRIES 16ul
/* 1: every fixed-function vertex shader draw a batch of its own (the
 * path below), none joined through draw_tnl_fvf. For a comparison. */
#define V9X_D3D_HSW_VS11_ALONE 0

typedef struct v9x_d3d_hsw_vs11_entry {
    DWORD id;
    struct v9x_hsw_vs11_options options;
    struct v9x_hsw_vs11_kernel kernel;
    DWORD offset;
    DWORD generation;
} V9X_D3D_HSW_VS11_ENTRY;

static V9X_D3D_HSW_VS11_ENTRY v9x_d3d_hsw_vs11_cache[V9X_D3D_HSW_VS11_ENTRIES];
static DWORD v9x_d3d_hsw_vs11_next_entry;

static int v9x_d3d_hsw_vs11_same_planes(
    const struct v9x_hsw_vs11_options *a,
    const struct v9x_hsw_vs11_options *b)
{
    DWORD k;
    DWORD c;

    if (a->clip != b->clip) {
        return 0;
    }
    for (k = 0ul; k < 6ul; ++k) {
        if (((a->clip >> k) & 1u) == 0u) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            if (a->plane[k][c] != b->plane[k][c]) {
                return 0;
            }
        }
    }
    return 1;
}

static int v9x_d3d_hsw_vs11_same(const struct v9x_hsw_vs11_options *a,
                                 const struct v9x_hsw_vs11_options *b)
{
    return a->texture_from[0] == b->texture_from[0] &&
           a->texture_from[1] == b->texture_from[1] &&
           a->texture_from[2] == b->texture_from[2] &&
           a->texture_from[3] == b->texture_from[3] &&
           a->fog == b->fog && a->wide == b->wide &&
           a->reach == b->reach &&
           (a->wide != V9X_HSW_VS11_WIDE9 ||
            (a->texture_from[4] == b->texture_from[4] &&
             a->texture_from[5] == b->texture_from[5] &&
             a->texture_from[6] == b->texture_from[6] &&
             a->texture_from[7] == b->texture_from[7])) &&
           a->points == b->points &&
           (a->points == 0u ||
            (a->point[0] == b->point[0] && a->point[1] == b->point[1] &&
             a->point[2] == b->point[2])) &&
           v9x_d3d_hsw_vs11_same_planes(a, b);
}

DWORD v9x_d3d_hsw_vs11_failed[5];

static const struct v9x_hsw_vs11_kernel *v9x_d3d_hsw_vs11_kernel(
    const V9X_VS11_PROGRAM *p, DWORD id,
    const struct v9x_hsw_vs11_options *options, DWORD *kernel)
{
    volatile DWORD *status = v9x_d3d_hsw_status();
    V9X_D3D_HSW_VS11_ENTRY *entry;
    struct v9x_hsw_vs11_kernel built_kernel;
    v9x_status built = V9X_STATUS_INVALID_ARGUMENT;
    DWORD attempt;
    DWORD i;

    if (v9x_d3d_hsw_vs_generation != 0ul &&
        status[V9X_D3D_HSW_VS_TAG_DWORD] == v9x_d3d_hsw_vs_generation) {
        for (i = 0ul; i < V9X_D3D_HSW_VS11_ENTRIES; ++i) {
            entry = &v9x_d3d_hsw_vs11_cache[i];
            if (entry->generation == v9x_d3d_hsw_vs_generation &&
                entry->id == id &&
                v9x_d3d_hsw_vs11_same(&entry->options, options)) {
                *kernel = V9X_INTEL_HSW_VS_KERNEL_OFF + entry->offset;
                return &entry->kernel;
            }
        }
    }
    for (attempt = 0ul; attempt < 2ul; ++attempt) {
        int fresh = v9x_d3d_hsw_vs_generation == 0ul ||
                    status[V9X_D3D_HSW_VS_TAG_DWORD] !=
                        v9x_d3d_hsw_vs_generation;

        if (fresh || attempt != 0ul ||
            v9x_d3d_hsw_vs_next + V9X_D3D_HSW_VS_PREFETCH >=
                V9X_D3D_HSW_VS_ARENA_BYTES) {
            DWORD generation;

            v9x_d3d_hsw_close_open();
            if (v9x_intel_hsw_pipe_idle(
                    v9x_d3d_hsw_sent(status),
                    status[V9X_INTEL_HSW_STATUS_RCS_DONE]) != V9X_TRUE &&
                !v9x_d3d_hsw_wait_rcs_why(2ul)) {
                return 0;
            }
            generation = status[V9X_D3D_HSW_VS_COUNTER_DWORD] + 1ul;
            if (generation == 0ul) {
                generation = 1ul;
            }
            status[V9X_D3D_HSW_VS_COUNTER_DWORD] = generation;
            status[V9X_D3D_HSW_VS_TAG_DWORD] = generation;
            v9x_d3d_hsw_vs_generation = generation;
            v9x_d3d_hsw_vs_count = 0ul;
            v9x_d3d_hsw_vs_next = 0ul;
            v9x_d3d_hsw_vs_last = 0ul;
        }
        built = v9x_intel_hsw_vs11_build(
            p, options,
            v9x_d3d_hsw_reserve(V9X_INTEL_HSW_VS_KERNEL_OFF +
                                v9x_d3d_hsw_vs_next),
            (V9X_D3D_HSW_VS_ARENA_BYTES - V9X_D3D_HSW_VS_PREFETCH -
             v9x_d3d_hsw_vs_next) / 4ul,
            &built_kernel);
        if (built != V9X_STATUS_INSUFFICIENT_MEMORY) {
            break;
        }
    }
    if (built != V9X_STATUS_OK) {
        /* What the last refused build was (V9XPS.LOG's vs-kernel-fail). */
        v9x_d3d_hsw_vs11_failed[0] = (DWORD)built;
        v9x_d3d_hsw_vs11_failed[1] = (p->relative << 16) | p->constants;
        v9x_d3d_hsw_vs11_failed[2] = (p->const_limit << 16) | p->inputs_read;
        v9x_d3d_hsw_vs11_failed[3] = (p->count << 16) | options->wide |
                                     ((DWORD)options->reach << 4);
        ++v9x_d3d_hsw_vs11_failed[4];
        return 0;
    }
    entry = &v9x_d3d_hsw_vs11_cache[v9x_d3d_hsw_vs11_next_entry];
    v9x_d3d_hsw_vs11_next_entry = (v9x_d3d_hsw_vs11_next_entry + 1ul) %
                                  V9X_D3D_HSW_VS11_ENTRIES;
    entry->id = id;
    entry->options = *options;
    entry->kernel = built_kernel;
    entry->offset = v9x_d3d_hsw_vs_next;
    entry->generation = v9x_d3d_hsw_vs_generation;
    v9x_d3d_hsw_vs_next = (v9x_d3d_hsw_vs_next + built_kernel.dwords * 4ul +
                           63ul) & ~63ul;
    *kernel = V9X_INTEL_HSW_VS_KERNEL_OFF + entry->offset;
    return &entry->kernel;
}

/* The vertex fetch's format for a Direct3D 9 normalised or half type
 * (Haswell's surface formats, as Mesa's isl numbers them); 0 for one it
 * does not convert, which the CPU path fetches. */
#define V9X_D3D_HSW_FMT_R16G16B16A16_UNORM ((v9x_u16)0x080u)
#define V9X_D3D_HSW_FMT_R16G16B16A16_SNORM ((v9x_u16)0x081u)
#define V9X_D3D_HSW_FMT_R16G16B16A16_FLOAT ((v9x_u16)0x084u)
#define V9X_D3D_HSW_FMT_R16G16_UNORM       ((v9x_u16)0x0ccu)
#define V9X_D3D_HSW_FMT_R16G16_SNORM       ((v9x_u16)0x0cdu)
#define V9X_D3D_HSW_FMT_R16G16_FLOAT       ((v9x_u16)0x0d0u)

static v9x_u16 v9x_d3d_hsw_vs11_normal(DWORD type)
{
    switch (type) {
    case V9X_VS11_UBYTE4N:
        return V9X_HSW_FMT_R8G8B8A8_UNORM;
    case V9X_VS11_SHORT2N:
        return V9X_D3D_HSW_FMT_R16G16_SNORM;
    case V9X_VS11_SHORT4N:
        return V9X_D3D_HSW_FMT_R16G16B16A16_SNORM;
    case V9X_VS11_USHORT2N:
        return V9X_D3D_HSW_FMT_R16G16_UNORM;
    case V9X_VS11_USHORT4N:
        return V9X_D3D_HSW_FMT_R16G16B16A16_UNORM;
    case V9X_VS11_FLOAT16_2:
        return V9X_D3D_HSW_FMT_R16G16_FLOAT;
    case V9X_VS11_FLOAT16_4:
        return V9X_D3D_HSW_FMT_R16G16B16A16_FLOAT;
    default:
        return 0u;
    }
}

/*
 * A vertex shader's inputs as vertex elements: every v register the
 * kernel reads, in register order, one the declaration does not give
 * (0, 0, 0, 1). 0 for a declaration the vertex stage does not fetch here:
 * a stream past 0, a type past D3DCOLOR, an element past the stride.
 */
static int v9x_d3d_hsw_vs11_elements(const V9X_VS11_PROGRAM *p,
                                     DWORD stride, DWORD stride1,
                                     struct v9x_hsw_vertex_element *elements,
                                     v9x_u8 *count)
{
    DWORD inputs = 1ul;
    DWORD i;

    for (i = 0ul; i < V9X_VS11_INPUTS; ++i) {
        if ((p->inputs_read >> i) & 1ul) {
            inputs = i + 1ul;
        }
    }
    for (i = 0ul; i < inputs; ++i) {
        elements[i].buffer = 0u;
        elements[i].format = V9X_HSW_FMT_R32_FLOAT;
        elements[i].offset = 0u;
        elements[i].component[0] = V9X_HSW_VFCOMP_STORE_0;
        elements[i].component[1] = V9X_HSW_VFCOMP_STORE_0;
        elements[i].component[2] = V9X_HSW_VFCOMP_STORE_0;
        elements[i].component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
    }
    *count = (v9x_u8)inputs;
    for (i = 0ul; i < p->elements; ++i) {
        const V9X_VS11_ELEMENT *e = &p->element[i];
        struct v9x_hsw_vertex_element *el;
        DWORD c;

        if (e->reg >= inputs) {
            continue;
        }
        /* Stream 0, or 1 (vertex buffer 1) where the draw gives it. */
        if (e->stream > 1ul || (e->stream == 1ul && stride1 == 0ul) ||
            (e->type > V9X_VS11_D3DCOLOR &&
             v9x_d3d_hsw_vs11_normal(e->type) == 0u) ||
            e->offset + v9x_vs11_type_bytes(e->type) >
                (e->stream == 1ul ? stride1 : stride)) {
            return 0;
        }
        el = &elements[e->reg];
        el->buffer = (v9x_u8)e->stream;
        el->offset = (v9x_u16)e->offset;
        if (e->type > V9X_VS11_D3DCOLOR) {
            /* Direct3D 9's normalised and half types: the formats' own
             * conversion, (x, y, 0, 1) for two. */
            el->format = v9x_d3d_hsw_vs11_normal(e->type);
            for (c = 0ul; c < 4ul; ++c) {
                el->component[c] = V9X_HSW_VFCOMP_STORE_SRC;
            }
            if (e->type == V9X_VS11_SHORT2N || e->type == V9X_VS11_USHORT2N ||
                e->type == V9X_VS11_FLOAT16_2) {
                el->component[2] = V9X_HSW_VFCOMP_STORE_0;
                el->component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
            }
            continue;
        }
        if (e->type == V9X_VS11_D3DCOLOR) {
            el->format = V9X_HSW_FMT_B8G8R8A8_UNORM;
            for (c = 0ul; c < 4ul; ++c) {
                el->component[c] = V9X_HSW_VFCOMP_STORE_SRC;
            }
            continue;
        }
        el->format = e->type == V9X_VS11_FLOAT1 ? V9X_HSW_FMT_R32_FLOAT
                   : e->type == V9X_VS11_FLOAT2 ? V9X_HSW_FMT_R32G32_FLOAT
                   : e->type == V9X_VS11_FLOAT3 ? V9X_HSW_FMT_R32G32B32_FLOAT
                   : V9X_HSW_FMT_R32G32B32A32_FLOAT;
        for (c = 0ul; c <= e->type; ++c) {
            el->component[c] = V9X_HSW_VFCOMP_STORE_SRC;
        }
    }
    return 1;
}

static void v9x_d3d_hsw_vs11_copy1(const V9X_D3D_VS11_DRAW *vs11,
                                   const V9X_D3D_FVF_SOURCE *source,
                                   DWORD first, DWORD count, DWORD offset,
                                   struct v9x_hsw_fvf *fvf)
{
    V9X_D3D_FVF_SOURCE one = *source;

    one.vertices = vs11->stream1;
    one.stride = vs11->stride1;     /* gathered as stream 0 is */
    v9x_d3d_hsw_tnl_copy(v9x_d3d_hsw_reserve(offset), &one, first, count,
                         vs11->stride1);
    fvf->stream1 = V9X_D3D_HSW_GFX(offset);
    fvf->stream1_pitch = (v9x_u16)vs11->stride1;
}

/* c0 up into a kernel's push constants, two to a GRF, zero past them. */
static void v9x_d3d_hsw_vs11_constants(const struct v9x_hsw_vs11_kernel *k,
                                       const float (*c)[4], v9x_u32 *to)
{
    const v9x_u32 *from = (const v9x_u32 *)c;
    DWORD words = (DWORD)k->constant_grfs * 8ul;
    DWORD have = (DWORD)k->constants * 4ul;
    DWORD i;

    if (k->packed != 0u) {
        /* The constants the program names, one after another. */
        for (i = 0ul; i < words; ++i) {
            to[i] = i < have ? from[(DWORD)k->map[i / 4ul] * 4ul + i % 4ul]
                             : 0ul;
        }
        return;
    }
    for (i = 0ul; i < words; ++i) {
        to[i] = i < have ? from[i] : 0ul;
    }
}

/* The bytes a vertex kernel's constants take in the slot's T&L area: its
 * push GRFs, then the constants it pulls, each 64-byte aligned. */
static DWORD v9x_d3d_hsw_vs11_bytes(const struct v9x_hsw_vs11_kernel *k)
{
    DWORD push = ((DWORD)k->constant_grfs * 32ul + 63ul) & ~63ul;

    if (k->pull == 0u) {
        return push;
    }
    return push + (((DWORD)k->pull_constants * 16ul + 63ul) & ~63ul);
}

/*
 * A kernel that pulls constants (intel_hsw_vs11.h, 2026-12-22): c0 up
 * after its push GRFs at constants_off, and the base - their first
 * texel - in the push vec4 pull_slot; the slot's whole T&L area one row
 * of R32G32B32A32 texels, its surface state and the one-entry binding
 * table in the slot's state block (V9X_HSW_SHADE_VS_PULL_*), which vs
 * points the vertex stage at. Nothing for a kernel that pulls nothing.
 * 0 when the surface is refused.
 */
static int v9x_d3d_hsw_vs11_pull(const struct v9x_hsw_vs11_kernel *k,
                                 const float (*c)[4], DWORD constants_off,
                                 const struct v9x_hsw_pipe_slot *slot,
                                 struct v9x_hsw_vs_draw *vs)
{
    const v9x_u32 *from = (const v9x_u32 *)c;
    DWORD push = ((DWORD)k->constant_grfs * 32ul + 63ul) & ~63ul;
    DWORD pulled = constants_off + push;
    v9x_u32 surface[8];
    v9x_u32 *to;
    DWORD i;

    vs->binding_table = 0ul;
    if (k->pull == 0u) {
        return 1;
    }
    if (pulled < slot->tnl_off ||
        pulled + (DWORD)k->pull_constants * 16ul >
            slot->tnl_off + V9X_HSW_PIPE_TNL_BYTES ||
        v9x_d3d_hsw_surface(surface, V9X_HSW_FMT_R32G32B32A32_FLOAT,
                            V9X_D3D_HSW_GFX(slot->tnl_off),
                            (v9x_u16)(V9X_HSW_PIPE_TNL_BYTES / 16ul), 1u,
                            V9X_HSW_PIPE_TNL_BYTES) != V9X_STATUS_OK) {
        return 0;
    }
    to = v9x_d3d_hsw_reserve(pulled);
    for (i = 0ul; i < (DWORD)k->pull_constants * 4ul; ++i) {
        to[i] = from[i];
    }
    v9x_d3d_hsw_reserve(constants_off)[(DWORD)k->pull_slot * 4ul] =
        (pulled - slot->tnl_off) / 16ul;
    v9x_d3d_hsw_put_words(v9x_d3d_hsw_reserve(slot->state_off +
                                              V9X_HSW_SHADE_VS_PULL_SURFACE),
                          surface, V9X_D3D_HSW_SURFACE_DWORDS);
    v9x_d3d_hsw_reserve(slot->state_off + V9X_HSW_SHADE_VS_PULL_TABLE)[0] =
        V9X_HSW_SHADE_VS_PULL_SURFACE;
    vs->binding_table = V9X_HSW_SHADE_VS_PULL_TABLE;
    return 1;
}

/* A T&L program's push constants from its block, or a vertex shader's
 * c0 up when k11 is its kernel. */
static void v9x_d3d_hsw_vs_constants_any(
    const struct v9x_hsw_vs_program *program,
    const V9X_R3D_TNL_CONSTANTS *block,
    const struct v9x_hsw_vs11_kernel *k11, const V9X_D3D_VS11_DRAW *vs11,
    v9x_u32 *to)
{
    if (k11 != 0 && vs11 != 0) {
        v9x_d3d_hsw_vs11_constants(k11, vs11->constants, to);
        return;
    }
    v9x_intel_hsw_vs_constants(program, block, to);
}

/* The vertex shader a PS 1.x T&L draw runs in place of its key's kernel
 * (draw_vs11 with a shader); null otherwise. */
static const V9X_D3D_VS11_DRAW *v9x_d3d_hsw_vs11_ps;

static int v9x_d3d_hsw_draw_shader_tnl(const V9X_R3D_DRAW *draw,
                                       const V9X_R3D_SHADER *shader,
                                       const V9X_R3D_TNL *tnl,
                                       const V9X_D3D_FVF_SOURCE *source);

/*
 * An indexed triangle list through a vertex shader's kernel (ops->
 * draw_vs11): draw_tnl_fvf's one-batch path, the vertex elements the
 * declaration's (stream 0, FLOAT1-4 and D3DCOLOR; anything else is
 * declined to the CPU), c0 up as the push constants.
 */
static int v9x_d3d_hsw_draw_vs11(const V9X_R3D_DRAW *draw,
                                 const V9X_R3D_TNL *tnl,
                                 const V9X_D3D_FVF_SOURCE *source,
                                 const V9X_D3D_VS11_DRAW *vs11,
                                 const V9X_R3D_SHADER *shader)
{
    V9X_D3D_HSW_STATE state;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    struct v9x_hsw_vs_draw vs;
    struct v9x_hsw_fvf fvf;
    struct v9x_hsw_vs11_options options;
    struct v9x_hsw_vertex_element elements[V9X_VS11_INPUTS];
    const struct v9x_hsw_vs11_kernel *k;
    const V9X_VS11_PROGRAM *p;
    DWORD first = 0xfffffffful;
    DWORD last = 0ul;
    DWORD stride;
    DWORD count;
    DWORD vertex_bytes;
    DWORD index_bytes;
    DWORD reason;
    DWORD kernel = 0ul;
    DWORD vs_kernel = 0ul;
    DWORD index;
    DWORD i;
    long x0;
    long y0;
    long x1;
    long y1;
    int two;
    int wait_after;
    v9x_u32 *target;
    volatile v9x_u16 *index_at;
    DWORD vb_gfx;

    if (draw == 0 || tnl == 0 || source == 0 || vs11 == 0 ||
        vs11->program == 0 || tnl->indices == 0 ||
        (vs11->points != 0u) != (source->points != 0ul) ||
        (vs11->points != 0u && vs11->clip != 0u) ||
        (source->points != 0ul
             ? tnl->index_count == 0ul || shader != 0 ||
               V9X_D3D_HSW_VS11_ALONE
             : tnl->index_count < (vs11->lines ? 2ul : 3ul) ||
                   tnl->index_count % (vs11->lines ? 2ul : 3ul) != 0ul) ||
        !v9x_d3d_hsw_on_gen7() || !v9x_d3d_hsw_tnl_available() ||
        tnl->viewport_width > 2.0f * V9X_D3D_HSW_GUARD_HALF ||
        tnl->viewport_height > 2.0f * V9X_D3D_HSW_GUARD_HALF) {
        v9x_d3d_vs_decline = 30ul;
        return -1;
    }
    if (shader != 0) {
        int result;

        v9x_d3d_hsw_vs11_ps = vs11;
        result = v9x_d3d_hsw_draw_shader_tnl(draw, shader, tnl, source);
        v9x_d3d_hsw_vs11_ps = 0;
        return result;
    }

    if (!V9X_D3D_HSW_VS11_ALONE) {
        int result;

        v9x_d3d_hsw_vs11_ff = vs11;
        result = v9x_d3d_hsw_draw_tnl_fvf(draw, tnl, source);
        v9x_d3d_hsw_vs11_ff = 0;
        return result;
    }
    p = vs11->program;
    stride = source->stride;
    if (stride == 0ul || stride > V9X_D3D_HSW_FVF_STRIDE_MAX ||
        (stride & 3ul) != 0ul || ((DWORD)source->vertices & 3ul) != 0ul) {
        v9x_d3d_vs_decline = 31ul;
        return -1;
    }
    for (i = 0ul; i < 4ul; ++i) {
        options.texture_from[i] = vs11->texture_from[i];
    }
    options.fog = vs11->fog;
    options.wide = 0u;
    options.reach = vs11->reach;
    options.points = 0u;
    options.clip = 0u;
    k = 0;
    if (vs11->stream1 != 0 || vs11->clip != 0u ||
        !v9x_d3d_hsw_vs11_elements(p, stride, 0ul, elements,
                                   &fvf.element_count)) {
        v9x_d3d_vs_decline = 32ul;
        return -1;
    }

    if (source->index_low != V9X_D3D_FVF_NONE) {
        first = source->index_low;
        last = source->index_high;
    } else {
        for (index = 0ul; index < tnl->index_count; ++index) {
            DWORD vertex = (DWORD)tnl->indices[index];

            if (vertex < first) {
                first = vertex;
            }
            if (vertex > last) {
                last = vertex;
            }
        }
    }
    if (first > last) {
        v9x_d3d_vs_decline = 33ul;
        return -1;
    }
    count = last - first + 1ul;
    vb_gfx = v9x_d3d_hsw_vb_gfx(source, first, count, stride);
    vertex_bytes = vb_gfx != 0ul
                       ? 0ul : v9x_d3d_hsw_index_lines(count * stride);
    index_bytes = v9x_d3d_hsw_index_lines(tnl->index_count * 2ul);
    if (vertex_bytes + index_bytes >
        V9X_HSW_PIPE_VERTEX_BYTES - V9X_D3D_HSW_TNL_TAIL) {
        v9x_d3d_vs_decline = 34ul;
        return -1;
    }
    if (!v9x_d3d_hsw_ready()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_NOT_READY);
        v9x_d3d_vs_decline = 35ul;
        return -1;
    }
    two = draw->texcoords1 != 0 ? 1 : 0;
    {
        BYTE *z = (BYTE *)&state;
        DWORD zi;

        for (zi = 0ul; zi < (DWORD)sizeof(state); ++zi) {
            z[zi] = 0u;
        }
    }
    reason = v9x_d3d_hsw_map(draw, &state);
    if (reason != V9X_D3D_HSW_REFUSE_NONE ||
        (state.textured == 2 ? 1 : 0) != two) {
        v9x_d3d_hsw_count_refusal(reason);
        v9x_d3d_vs_decline = 36ul;
        return -1;
    }
    x0 = v9x_d3d_hsw_floor(tnl->viewport_x);
    y0 = v9x_d3d_hsw_floor(tnl->viewport_y);
    x1 = v9x_d3d_hsw_floor(tnl->viewport_x + tnl->viewport_width) - 1l;
    y1 = v9x_d3d_hsw_floor(tnl->viewport_y + tnl->viewport_height) - 1l;
    if (state.scissor_empty || x1 < (long)state.scissor[0] ||
        y1 < (long)state.scissor[1] || x0 > (long)state.scissor[2] ||
        y0 > (long)state.scissor[3]) {
        return 1;
    }
    if (x0 < (long)state.scissor[0]) {
        x0 = (long)state.scissor[0];
    }
    if (y0 < (long)state.scissor[1]) {
        y0 = (long)state.scissor[1];
    }
    if (x1 > (long)state.scissor[2]) {
        x1 = (long)state.scissor[2];
    }
    if (y1 > (long)state.scissor[3]) {
        y1 = (long)state.scissor[3];
    }
    /* The kernel before anything else: a miss may wait for the engine. */
    k = v9x_d3d_hsw_vs11_kernel(p, vs11->id, &options, &vs_kernel);
    if (k == 0 || k->inputs != fvf.element_count) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
        v9x_d3d_vs_decline = 37ul;
        return -1;
    }
    if (!v9x_d3d_hsw_wait_blitter()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        v9x_d3d_vs_decline = 38ul;
        return -1;
    }
    (void)v9x_flip_wait_done();
    wait_after = v9x_d3d_hsw_draw_waits(draw);

    v9x_d3d_hsw_draw_desc(draw, &state, &d);
    d.scissor = 1u;
    d.scissor_x0 = (v9x_u16)x0;
    d.scissor_y0 = (v9x_u16)y0;
    d.scissor_x1 = (v9x_u16)x1;
    d.scissor_y1 = (v9x_u16)y1;
    d.cull = v9x_d3d_hsw_cull_of(tnl->cull);
    /* As v9x_d3d_hsw_draw_tnl_body's: the chip takes the provoking
     * vertex's colours, a fogged draw's specular staying interpolated. */
    if (draw->shade_mode == V9X_R3D_SHADE_FLAT) {
        d.flat = V9X_HSW_DRAW_FLAT_DIFFUSE;
        if (draw->fog_enable == 0ul) {
            d.flat |= V9X_HSW_DRAW_FLAT_SPECULAR;
        }
    }
    vs.sf_clip_viewport = V9X_HSW_SHADE_VS_SF_CLIP_VIEWPORT;
    vs.cc_viewport = V9X_HSW_SHADE_VS_CC_VIEWPORT;
    vs.provoking = (v9x_u8)tnl->provoking;
    vs.segments = 0;
    vs.segment_count = 0u;
    vs.normals = 0ul;
    vs.binding_table = 0ul;

    v9x_d3d_hsw_close_open();
    if (!v9x_d3d_hsw_wait_slot(&slot)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        v9x_d3d_vs_decline = 39ul;
        return -1;
    }
    reason = v9x_d3d_hsw_write_state(draw, &state, &slot, &kernel);
    if (reason != V9X_D3D_HSW_REFUSE_NONE ||
        !v9x_d3d_hsw_write_vs_state(&slot, tnl, draw->centre_offset)) {
        v9x_d3d_hsw_count_refusal(reason != V9X_D3D_HSW_REFUSE_NONE
                                      ? reason : V9X_D3D_HSW_REFUSE_STATE);
        v9x_d3d_vs_decline = 40ul;
        return -1;
    }
    /* c0 up, two to a GRF. */
    {
        DWORD offset = slot.tnl_off + V9X_HSW_PIPE_TNL_NORMAL_BYTES;

        v9x_d3d_hsw_vs11_constants(k, vs11->constants,
                                   v9x_d3d_hsw_reserve(offset));
        vs.kernel = vs_kernel;
        vs.constant_grfs = k->constant_grfs;
        vs.constants = V9X_D3D_HSW_GFX(offset);
        if (!v9x_d3d_hsw_vs11_pull(k, vs11->constants, offset, &slot,
                                   &vs)) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
            v9x_d3d_vs_decline = 41ul;
            return -1;
        }
    }
    if (vb_gfx != 0ul) {
        vertex_bytes = 0ul;
    } else {
        target = v9x_d3d_hsw_reserve(slot.vertex_off);
        v9x_d3d_hsw_tnl_copy(target, source, first, count, stride);
    }
    index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(slot.vertex_off +
                                                       vertex_bytes);
    v9x_d3d_hsw_put_indices(index_at, tnl->indices, tnl->index_count,
                            index_bytes / 2ul, first);
    d.kernel = kernel;
    d.vertices = vb_gfx != 0ul ? vb_gfx : V9X_D3D_HSW_GFX(slot.vertex_off);
    d.vertex_count = count;
    d.indices = V9X_D3D_HSW_GFX(slot.vertex_off + vertex_bytes);
    d.index_count = tnl->index_count;
    d.strip = vs11->lines ? 2u : 0u;
    slot.batch_off = slot.vertex_off + slot.vertex_bytes -
                     V9X_D3D_HSW_TNL_BATCH;
    slot.batch_bytes = V9X_D3D_HSW_TNL_BATCH;
    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                             slot.batch_bytes / 4ul);
    {
        BYTE *z = (BYTE *)&fvf;
        v9x_u8 n = fvf.element_count;
        DWORD zi;

        for (zi = 0ul; zi < (DWORD)sizeof(fvf); ++zi) {
            z[zi] = 0u;
        }
        fvf.element_count = n;
    }
    fvf.stride = (v9x_u16)stride;
    fvf.object = 1u;
    fvf.normal = V9X_HSW_FVF_ABSENT;
    fvf.diffuse = V9X_HSW_FVF_ABSENT;
    fvf.specular = V9X_HSW_FVF_ABSENT;
    fvf.psize = V9X_HSW_FVF_ABSENT;
    fvf.elements = elements;
    v9x_intel_hsw_fvf_source(&fvf);
    i = v9x_intel_hsw_draw_workload_vs(&batch,
                                       V9X_D3D_HSW_GFX(slot.state_off),
                                       V9X_D3D_HSW_TNL_STATE_BYTES(slot),
                                       &d, &vs, V9X_D3D_HSW_CRUMB_GFX,
                                       tnl->index_count / 3ul) !=
        V9X_STATUS_OK;
    v9x_intel_hsw_fvf_source(0);
    if (i != 0ul) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
        return 0;
    }
    if (!V9X_D3D_HSW_SUBMIT(10, &slot, wait_after)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

/* One TL vertex (V9X_HSW_TL_VERTEX_BYTES): x, y, z, rhw 1.0, then a black
 * diffuse and specular and zero texture coordinates. */
static v9x_u32 *v9x_d3d_hsw_fill_vertex(v9x_u32 *at, float x, float y,
                                        float z)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;

    convert.value = x;
    at[0] = convert.bits;
    convert.value = y;
    at[1] = convert.bits;
    convert.value = z;
    at[2] = convert.bits;
    convert.value = 1.0f;
    at[3] = convert.bits;
    at[4] = 0ul;
    at[5] = 0ul;
    at[6] = 0ul;
    at[7] = 0ul;
    return at + V9X_HSW_TL_VERTEX_BYTES / 4u;
}

/*
 * A rectangle of a Z buffer at value / 65535: the depth-only draw the
 * /depth16 probe measured on the 4570 (Phase F2b, run 3). Two triangles
 * whose edges lie on the rectangle's, so with sampling at pixel centres
 * they cover exactly its pixels, under DEPTH_STENCIL ALWAYS with write; the
 * shader runs, and the blend state masks every colour channel. Its colour
 * target is the Z buffer's own memory, named as B5G6R5 at the same extent,
 * which nothing writes. Synchronous, after the blitter is idle.
 */
/* A D24S8 fill's value and mask as the core composes them
 * (v9x_d3d_zs_layout with depth32_shift 0): depth 23:0, stencil 31:24. */
#define V9X_D3D_HSW_FILL_DEPTH_BITS   0x00fffffful
#define V9X_D3D_HSW_FILL_STENCIL_BITS 0xff000000ul
#define V9X_D3D_HSW_FILL_STENCIL_AT   24u
/* 3D_Stencil_Operation REPLACE (v9x_d3d_hsw_stencil). */
#define V9X_D3D_HSW_STENCILOP_REPLACE 2u

int v9x_d3d_hsw_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                           DWORD value, DWORD mask, int wait)
{
    struct v9x_hsw_stencil stencil;
    int write_depth = mask == 0ul ||
                      (mask & V9X_D3D_HSW_FILL_DEPTH_BITS) != 0ul;
    int write_stencil = 0;
    struct v9x_hsw_ps_desc desc;
    struct v9x_hsw_blend blend;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    v9x_u32 *image;
    v9x_u32 *table;
    v9x_u32 *at;
    DWORD offset = 0ul;
    DWORD kernel = 0ul;
    DWORD width;
    DWORD height;
    DWORD pitch;
    float left;
    float top;
    float right;
    float bottom;
    float z;
    /* The surface's own cell (d3d_core.c): D16, or D24_UNORM_X8 for a
     * 32-bit Z buffer. */
    DWORD cell;
    v9x_u8 format = 0u;

    if (surface == 0 || rect == 0 || !v9x_d3d_hsw_ready() ||
        !v9x_d3d_hsw_depth_surface(surface, &offset)) {
        return V9X_BLT_DECLINED;
    }
    cell = v9x_d3d_depth_bytes_per_pixel(surface);
    if (!v9x_d3d_hsw_depth_format(cell, &format)) {
        return V9X_BLT_DECLINED;
    }
    /* H5f4: a D24S8's stencil, when asked for, by the stencil test: ALWAYS,
     * every op REPLACE with the value's top byte as the reference. A mask
     * with neither part is a fill this engine cannot place. */
    stencil.enable = 0u;
    stencil.two_sided = 0u;
    stencil.function = 0u;
    stencil.fail = V9X_D3D_HSW_STENCILOP_REPLACE;
    stencil.depth_fail = V9X_D3D_HSW_STENCILOP_REPLACE;
    stencil.pass = V9X_D3D_HSW_STENCILOP_REPLACE;
    stencil.back_function = 0u;
    stencil.back_fail = 0u;
    stencil.back_depth_fail = 0u;
    stencil.back_pass = 0u;
    stencil.test_mask = 0xffu;
    stencil.write_mask = 0xffu;
    if (v9x_d3d_hsw_has_stencil(surface) &&
        (mask == 0ul || (mask & V9X_D3D_HSW_FILL_STENCIL_BITS) != 0ul)) {
        write_stencil = 1;
        stencil.enable = 1u;
    }
    if (!write_depth && !write_stencil) {
        return V9X_BLT_DECLINED;
    }
    width = (DWORD)surface->lpGbl->wWidth;
    height = (DWORD)surface->lpGbl->wHeight;
    pitch = (DWORD)surface->lpGbl->lPitch;
    if (rect[0] < 0l || rect[1] < 0l || rect[2] <= rect[0] ||
        rect[3] <= rect[1] || (DWORD)rect[2] > width ||
        (DWORD)rect[3] > height) {
        return V9X_BLT_DECLINED;
    }
    /* A blit still queued may be writing the surface; the draws before the
     * fill are on this ring, which runs them first. Then the slot of this
     * fill's own sequence. The fill is queued as a draw is: it drained
     * both rings before and waited for itself after, at every Direct3D
     * depth clear (2026-12-17). */
    (void)wait;
    if (!v9x_d3d_hsw_wait_blitter()) {
        return V9X_BLT_BUSY;
    }
    if (!v9x_d3d_hsw_wait_slot(&slot)) {
        return V9X_BLT_DECLINED;
    }

    image = v9x_d3d_hsw_reserve(slot.state_off);
    if (v9x_d3d_hsw_surface(image + V9X_HSW_DRAW_RT_SURFACE(0) / 4ul,
                            V9X_HSW_FMT_B5G6R5_UNORM,
                            v9x_d3d_hsw_vram(offset), (v9x_u16)width,
                            (v9x_u16)height, pitch) != V9X_STATUS_OK) {
        return V9X_BLT_DECLINED;
    }
    table = image + V9X_HSW_SHADE_BINDING_TABLE(0) / 4ul;
    table[0] = V9X_HSW_DRAW_RT_SURFACE(0);
    table[1] = V9X_HSW_DRAW_RT_SURFACE(0);
    table[2] = V9X_HSW_DRAW_RT_SURFACE(0);

    blend.enable = 0u;
    blend.color_function = 0u;
    blend.src_factor = 0u;
    blend.dst_factor = 0u;
    blend.independent_alpha = 0u;
    blend.alpha_function = 0u;
    blend.src_alpha_factor = 0u;
    blend.dst_alpha_factor = 0u;
    blend.write_disable = 0xfu;
    blend.alpha_test = 0u;
    blend.alpha_function_test = 0u;
    desc.stage0 = V9X_HSW_PS_DIFFUSE;
    desc.stage1 = V9X_HSW_PS_STAGE1_NONE;
    desc.fog = 0u;
    desc.fog_rgb[0] = 0ul;
    desc.fog_rgb[1] = 0ul;
    desc.fog_rgb[2] = 0ul;
    desc.specular = 0u;
    desc.color_key = 0ul;
    desc.kill_by_mask = 0u;
    /* COMPAREFUNCTION_ALWAYS is 0 (Vol 2a). */
    if (v9x_intel_hsw_blend(image + V9X_HSW_SHADE_BLEND_NO_COLOUR / 4ul,
                            &blend) != V9X_STATUS_OK ||
        v9x_intel_hsw_cc_state(image + V9X_HSW_SHADE_CC / 4ul, 0u, 0) !=
            V9X_STATUS_OK ||
        v9x_intel_hsw_cc_stencil_ref(
            image + V9X_HSW_SHADE_CC / 4ul,
            (v9x_u8)((value & V9X_D3D_HSW_FILL_STENCIL_BITS) >>
                     V9X_D3D_HSW_FILL_STENCIL_AT)) != V9X_STATUS_OK ||
        v9x_intel_hsw_depth_stencil(image + V9X_D3D_HSW_DS_OFF / 4ul, 1u,
                                    0u, write_depth ? 1u : 0u) !=
            V9X_STATUS_OK ||
        v9x_intel_hsw_depth_stencil_ops(image + V9X_D3D_HSW_DS_OFF / 4ul,
                                        &stencil) != V9X_STATUS_OK ||
        !v9x_d3d_hsw_write_kernel(&desc, &slot, &kernel)) {
        return V9X_BLT_DECLINED;
    }

    /* D16_UNORM stores round(z x 65535), D24_UNORM_X8 round(z x
     * 16777215). */
    z = v9x_d3d_hsw_fill_z(value, cell);
    left = (float)rect[0];
    top = (float)rect[1];
    right = (float)rect[2];
    bottom = (float)rect[3];
    at = v9x_d3d_hsw_reserve(slot.vertex_off);
    at = v9x_d3d_hsw_fill_vertex(at, left, top, z);
    at = v9x_d3d_hsw_fill_vertex(at, right, top, z);
    at = v9x_d3d_hsw_fill_vertex(at, left, bottom, z);
    at = v9x_d3d_hsw_fill_vertex(at, right, top, z);
    at = v9x_d3d_hsw_fill_vertex(at, right, bottom, z);
    (void)v9x_d3d_hsw_fill_vertex(at, left, bottom, z);

    d.binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    d.kernel = kernel;
    d.vertices = V9X_D3D_HSW_GFX(slot.vertex_off);
    d.width = (v9x_u16)width;
    d.height = (v9x_u16)height;
    d.attributes = V9X_HSW_SHADE_ATTRIBUTES;
    d.blend = V9X_HSW_SHADE_BLEND_NO_COLOUR;
    d.cc = V9X_HSW_SHADE_CC;
    d.sampler = V9X_HSW_SHADE_SAMPLER;
    d.depth_buffer = v9x_d3d_hsw_vram(offset);
    d.depth_clear = 0ul;
    d.depth_test = V9X_D3D_HSW_DS_OFF;
    d.depth_key = 0ul;
    d.tl_vertices = 1u;
    d.vertex_count = V9X_D3D_HSW_FILL_VERTICES;
    d.flat = 0u;
    d.depth_format = format;
    d.depth_pitch = pitch;
    d.depth_only = 1u;
    d.scissor = 0u;
    d.tl_uv1 = 0u;
    d.indices = 0ul;
    d.index_count = 0ul;
    d.strip = 0u;
    d.cull = V9X_HSW_DRAW_CULL_NONE;
    d.alpha_test = 0u;
    d.depth_offset_constant = 0ul;
    d.depth_offset_scale = 0ul;
    d.stencil_buffer = 0ul;
    d.stencil_pitch = 0ul;
    d.stencil_write = 0u;
    if (write_stencil) {
        d.stencil_buffer = v9x_d3d_hsw_vram(offset) +
                           v9x_d3d_hsw_stencil_offset(surface);
        d.stencil_pitch = v9x_d3d_hsw_stencil_pitch(surface);
        d.stencil_write = 1u;
    }
    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                             slot.batch_bytes / 4ul);
    if (v9x_d3d_hsw_workload(&batch, V9X_D3D_HSW_GFX(slot.state_off),
                             slot.state_span, &d,
                             V9X_D3D_HSW_CRUMB_GFX, 1ul) !=
            V9X_STATUS_OK ||
        !V9X_D3D_HSW_SUBMIT(11, &slot, 0)) {
        return V9X_BLT_DECLINED;
    }
    return V9X_BLT_DONE;
}

/*
 * A Direct3D colour clear on the render engine (2026-12-17): the rectangle
 * drawn in the target's colour, behind the draws already queued, into the
 * target's tiled shadow when it has one (v9x_d3d_hsw_target_surface), as a
 * draw is. The blitter's fill, which Clear2 used, drained both rings first
 * at every frame's clear. Haswell's 32-bit, 565 and float targets; 1 when
 * queued, 0 for the blitter's fill. `color` is the clear's D3DCOLOR, alpha as the
 * fill would write it (d3d_core.c packs it the same way).
 */
int v9x_d3d_hsw_color_fill(const V9X_DD_SURFACE_LCL *surface, DWORD format,
                           LONG x1, LONG y1, LONG x2, LONG y2, DWORD color)
{
    V9X_R3D_DRAW target;
    struct v9x_hsw_ps_desc desc;
    struct v9x_hsw_blend blend;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    v9x_u32 *image;
    v9x_u32 *table;
    v9x_u32 *at;
    v9x_u16 hsw_format;
    DWORD kernel = 0ul;
    DWORD index;

    if (surface == 0 || surface->lpGbl == 0 || !v9x_d3d_hsw_on_gen7() ||
        !v9x_d3d_hsw_ready() || x1 < 0l || y1 < 0l || x2 <= x1 ||
        y2 <= y1 || (DWORD)x2 > (DWORD)surface->lpGbl->wWidth ||
        (DWORD)y2 > (DWORD)surface->lpGbl->wHeight) {
        return 0;
    }
    if (format == V9X_D3D_TARGET_FORMAT_XRGB8888) {
        hsw_format = V9X_HSW_FMT_B8G8R8A8_UNORM;
    } else if (format == V9X_D3D_TARGET_FORMAT_RGB565) {
        hsw_format = V9X_HSW_FMT_B5G6R5_UNORM;
    } else if (V9X_D3D_TARGET_IS_FLOAT(format)) {
        /* The float targets: the vertex colour's 0-1 written as floats. */
        v9x_u8 unused;

        if (!v9x_d3d_hsw_target(format, 1ul, &hsw_format, &unused)) {
            return 0;
        }
    } else {
        return 0;
    }
    for (index = 0ul; index < sizeof(target); ++index) {
        ((BYTE *)&target)[index] = 0u;
    }
    target.target.object = (void *)surface;
    target.target.offset = v9x_surface_offset(surface);
    target.target.format = format;
    target.target.width = (DWORD)surface->lpGbl->wWidth;
    target.target.height = (DWORD)surface->lpGbl->wHeight;
    target.target.pitch = (DWORD)surface->lpGbl->lPitch;
    if (!v9x_d3d_hsw_wait_blitter() || !v9x_d3d_hsw_wait_slot(&slot)) {
        return 0;
    }
    image = v9x_d3d_hsw_reserve(slot.state_off);
    if (v9x_d3d_hsw_target_surface(image + V9X_HSW_DRAW_RT_SURFACE(0) / 4ul,
                                   &target, hsw_format) != V9X_STATUS_OK) {
        return 0;
    }
    table = image + V9X_HSW_SHADE_BINDING_TABLE(0) / 4ul;
    table[0] = V9X_HSW_DRAW_RT_SURFACE(0);
    table[1] = V9X_HSW_DRAW_RT_SURFACE(0);
    table[2] = V9X_HSW_DRAW_RT_SURFACE(0);
    blend.enable = 0u;
    blend.color_function = 0u;
    blend.src_factor = 0u;
    blend.dst_factor = 0u;
    blend.independent_alpha = 0u;
    blend.alpha_function = 0u;
    blend.src_alpha_factor = 0u;
    blend.dst_alpha_factor = 0u;
    blend.write_disable = 0u;
    blend.alpha_test = 0u;
    blend.alpha_function_test = 0u;
    desc.stage0 = V9X_HSW_PS_DIFFUSE;
    desc.stage1 = V9X_HSW_PS_STAGE1_NONE;
    desc.fog = 0u;
    desc.fog_rgb[0] = 0ul;
    desc.fog_rgb[1] = 0ul;
    desc.fog_rgb[2] = 0ul;
    desc.specular = 0u;
    desc.color_key = 0ul;
    desc.kill_by_mask = 0u;
    /* The blend state in the slot's no-colour place: this batch's own. */
    if (v9x_intel_hsw_blend(image + V9X_HSW_SHADE_BLEND_NO_COLOUR / 4ul,
                            &blend) != V9X_STATUS_OK ||
        v9x_intel_hsw_cc_state(image + V9X_HSW_SHADE_CC / 4ul, 0u, 0) !=
            V9X_STATUS_OK ||
        v9x_intel_hsw_depth_stencil(image + V9X_D3D_HSW_DS_OFF / 4ul, 0u,
                                    0u, 0u) != V9X_STATUS_OK ||
        !v9x_d3d_hsw_write_kernel(&desc, &slot, &kernel)) {
        return 0;
    }
    at = v9x_d3d_hsw_reserve(slot.vertex_off);
    at = v9x_d3d_hsw_fill_vertex(at, (float)x1, (float)y1, 0.0f);
    at = v9x_d3d_hsw_fill_vertex(at, (float)x2, (float)y1, 0.0f);
    at = v9x_d3d_hsw_fill_vertex(at, (float)x1, (float)y2, 0.0f);
    at = v9x_d3d_hsw_fill_vertex(at, (float)x2, (float)y1, 0.0f);
    at = v9x_d3d_hsw_fill_vertex(at, (float)x2, (float)y2, 0.0f);
    (void)v9x_d3d_hsw_fill_vertex(at, (float)x1, (float)y2, 0.0f);
    at = v9x_d3d_hsw_reserve(slot.vertex_off);
    for (index = 0ul; index < V9X_D3D_HSW_FILL_VERTICES; ++index) {
        at[index * (V9X_HSW_TL_VERTEX_BYTES / 4ul) + 4ul] = color;
    }

    d.binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    d.kernel = kernel;
    d.vertices = V9X_D3D_HSW_GFX(slot.vertex_off);
    d.width = (v9x_u16)target.target.width;
    d.height = (v9x_u16)target.target.height;
    d.attributes = V9X_HSW_SHADE_ATTRIBUTES;
    d.blend = V9X_HSW_SHADE_BLEND_NO_COLOUR;
    d.cc = V9X_HSW_SHADE_CC;
    d.sampler = V9X_HSW_SHADE_SAMPLER;
    d.depth_buffer = 0ul;
    d.depth_clear = 0ul;
    d.depth_test = V9X_D3D_HSW_DS_OFF;
    d.depth_key = 0ul;
    d.tl_vertices = 1u;
    d.vertex_count = V9X_D3D_HSW_FILL_VERTICES;
    d.flat = 0u;
    d.depth_format = 0u;
    d.depth_pitch = 0ul;
    d.depth_only = 0u;
    d.scissor = 0u;
    d.tl_uv1 = 0u;
    d.indices = 0ul;
    d.index_count = 0ul;
    d.strip = 0u;
    d.cull = V9X_HSW_DRAW_CULL_NONE;
    d.alpha_test = 0u;
    d.depth_offset_constant = 0ul;
    d.depth_offset_scale = 0ul;
    d.stencil_buffer = 0ul;
    d.stencil_pitch = 0ul;
    d.stencil_write = 0u;
    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                             slot.batch_bytes / 4ul);
    if (v9x_d3d_hsw_workload(&batch, V9X_D3D_HSW_GFX(slot.state_off),
                             slot.state_span, &d,
                             V9X_D3D_HSW_CRUMB_GFX, 1ul) !=
            V9X_STATUS_OK ||
        !V9X_D3D_HSW_SUBMIT(12, &slot, 0)) {
        return 0;
    }
    return 1;
}

/*
 * A Z buffer in whole Y tiles: pitch width x 2 (x 4 for a 32-bit one)
 * rounded up to 128 bytes, rows rounded up to 32, on a 4 KB boundary, so
 * the last row of tiles the engine reaches is the surface's own.
 */
/*
 * H5f4: Gen7 keeps stencil in a buffer of its own, W-tiled, not in the
 * depth cell, so a D24S8 is a Z24X8 (D24_UNORM_X8) with an 8-bit plane
 * after it in the same block. The plane's pitch is the width in whole 64
 * bytes and its rows the height in whole 64, a W tile being 64 x 64 (Mesa
 * allocates its Gen7 stencil so); it starts where the depth's tile rows
 * end, which is on 4 KB, a Y tile being 128 x 32.
 */
#define V9X_D3D_HSW_STENCIL_ALIGN 64ul

static int v9x_d3d_hsw_has_stencil(const V9X_DD_SURFACE_LCL *surface)
{
    return (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul &&
           (surface->lpGbl->ddpfSurface.dwFlags & V9X_DDPF_STENCILBUFFER) !=
               0ul;
}

static DWORD v9x_d3d_hsw_stencil_pitch(const V9X_DD_SURFACE_LCL *surface)
{
    return ((DWORD)surface->lpGbl->wWidth + V9X_D3D_HSW_STENCIL_ALIGN - 1ul) &
           ~(V9X_D3D_HSW_STENCIL_ALIGN - 1ul);
}

/* The depth pitch's rows the plane takes, in whole tile rows. */
static DWORD v9x_d3d_hsw_stencil_rows(const V9X_DD_SURFACE_LCL *surface,
                                      DWORD depth_pitch)
{
    DWORD rows = ((DWORD)surface->lpGbl->wHeight + V9X_D3D_HSW_STENCIL_ALIGN -
                  1ul) & ~(V9X_D3D_HSW_STENCIL_ALIGN - 1ul);
    DWORD bytes = v9x_d3d_hsw_stencil_pitch(surface) * rows;
    DWORD depth_rows = (bytes + depth_pitch - 1ul) / depth_pitch;

    return (depth_rows + V9X_D3D_HSW_TILE_ROWS - 1ul) &
           ~(V9X_D3D_HSW_TILE_ROWS - 1ul);
}

/* Bytes from the depth's start to the plane's: the depth's tile rows. */
static DWORD v9x_d3d_hsw_stencil_offset(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD rows = ((DWORD)surface->lpGbl->wHeight + V9X_D3D_HSW_TILE_ROWS -
                  1ul) & ~(V9X_D3D_HSW_TILE_ROWS - 1ul);

    return (DWORD)surface->lpGbl->lPitch * rows;
}

/*
 * Room in stolen memory for a surface only it can hold: anything but a plain
 * texture, which the pool takes and whose refusal the runtime answers by
 * evicting others. The tiled target shadows are there for speed alone, so
 * when the heap has no room for the list they are given back, their pixels
 * put in their rows first; the next draws take them again if room is left.
 * Without this 3DMark 2001 SE at 1024x768x32 was refused a render target
 * while it loaded, with vsync off: beside the start-up logo's two pages and
 * the copy target, the shadows left 3.9 MiB for its 96 targets' 6
 * (docs\issues\2026-12-28-haswell-vsync-off-out-of-video-memory.md).
 */
static void v9x_d3d_hsw_make_room(const V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    const V9X_DD_SURFACE_LCL *surface = list[0];
    DWORD bytes = 0ul;
    DWORD block;
    DWORD offset;
    DWORD index;

    if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul &&
        (surface->ddsCaps & V9X_DDSCAPS_3DDEVICE) == 0ul) {
        return;
    }
    for (index = 0ul; index < V9X_D3D_HSW_SHADOWS; ++index) {
        if (v9x_d3d_hsw_shadows[index].state != V9X_D3D_HSW_SHADOW_FREE &&
            v9x_d3d_hsw_shadows[index].dd == data->lpDD) {
            break;
        }
    }
    if (index == V9X_D3D_HSW_SHADOWS) {
        return;
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        surface = list[index];
        if (surface == 0 || surface->lpGbl == 0) {
            return;
        }
        bytes += v9x_d3d_hsw_surface_room(
            (DWORD)surface->lpGbl->wWidth, (DWORD)surface->lpGbl->wHeight,
            (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul
                ? surface->lpGbl->ddpfSurface.dwRGBBitCount
                : v9x_hal->fb.bits_per_pixel,
            (surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul ||
                v9x_d3d_hsw_lightweight_levels(surface) > 1ul);
    }
    /* Asked of the heap itself, which may have the bytes but not in one
     * piece, with a page more for the placements that align. */
    if (v9x_d3d_place_raw(data->lpDD, 0x1000ul,
                          (bytes + 0xffful) / 0x1000ul + 1ul, 0x1000ul,
                          &block, &offset)) {
        v9x_d3d_place_raw_free(data->lpDD, block);
        return;
    }
    /* A queued vsync-off present may still read a shadow. */
    if (!v9x_engine32_hsw.wait_idle(1)) {
        return;
    }
    for (index = 0ul; index < V9X_D3D_HSW_SHADOWS; ++index) {
        V9X_D3D_HSW_SHADOW *shadow = &v9x_d3d_hsw_shadows[index];

        if (shadow->state != V9X_D3D_HSW_SHADOW_FREE &&
            shadow->dd == data->lpDD) {
            v9x_d3d_hsw_shadow_resolve(shadow);
            v9x_d3d_hsw_shadow_drop(shadow);
        }
    }
}

static DWORD v9x_d3d_hsw_create_depth(V9X_DDHAL_CREATESURFACEDATA *data,
                                      V9X_DD_SURFACE_LCL *surface)
{
    v9x_u32 offsets[1];
    DWORD pitch;
    DWORD rows;
    DWORD base;
    /* A 16-bit Z buffer, or a 32-bit one (D24_UNORM_X8). */
    DWORD bytes = 2ul;

    if ((surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul) {
        if (surface->lpGbl->ddpfSurface.dwRGBBitCount == 32ul) {
            bytes = 4ul;
        } else if (surface->lpGbl->ddpfSurface.dwRGBBitCount != 16ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
    }
    if (surface->lpGbl->wWidth == 0u || surface->lpGbl->wHeight == 0u ||
        (DWORD)surface->lpGbl->wWidth >
            v9x_d3d_hsw_limits.target_dimension_max ||
        (DWORD)surface->lpGbl->wHeight >
            v9x_d3d_hsw_limits.target_dimension_max) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    pitch = ((DWORD)surface->lpGbl->wWidth * bytes + V9X_D3D_HSW_TILE_PITCH -
             1ul) & ~(V9X_D3D_HSW_TILE_PITCH - 1ul);
    rows = ((DWORD)surface->lpGbl->wHeight + V9X_D3D_HSW_TILE_ROWS - 1ul) &
           ~(V9X_D3D_HSW_TILE_ROWS - 1ul);
    /* A D24S8 (H5f4): the stencil plane after the depth, more rows of the
     * same block (v9x_d3d_hsw_stencil_rows). */
    if (v9x_d3d_hsw_has_stencil(surface)) {
        if (bytes != 4ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        rows += v9x_d3d_hsw_stencil_rows(surface, pitch);
    }
    offsets[0] = 0ul;
    if (v9x_d3d_place_block(data, V9X_D3D_HSW_TILE_BYTES, pitch, rows,
                            offsets, &base) != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    ++v9x_hal->d3d_diagnostics.z_placed;
    v9x_hal->d3d_diagnostics.z_placed_pitch = pitch;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * Mip trees. RENDER_SURFACE_STATE has one base and one pitch for a whole
 * chain, and the sampler finds each level by the layout v9x_intel_hsw_miptree
 * computes. DirectDraw's heap places each level as a surface of its own,
 * which is never that layout, so a chain is placed here instead: one block
 * for the tree (d3d_place.c), on the 4 KB boundary the Z buffers use so
 * one release rule frees both, and each level's fpVidMem at its place in
 * it with the tree's pitch. Gen3's create_surface does the same for its
 * own layout. Declines are counted with Gen3's reasons.
 */
#define V9X_D3D_HSW_MIPTREE_SHAPE  1ul  /* not a halving chain */
#define V9X_D3D_HSW_MIPTREE_FORMAT 2ul  /* not a layout the sampler takes */

/* d3d_hsw_map.h keeps its own copy of "the heap had no room". */
typedef char v9x_d3d_hsw_assert_place_alloc[
    V9X_D3D_HSW_PLACE_ALLOC == V9X_D3D_PLACE_ALLOC ? 1 : -1];

static DWORD v9x_d3d_hsw_miptree_decline(DWORD reason)
{
    ++v9x_hal->d3d_diagnostics.mip_tree_declined;
    v9x_hal->d3d_diagnostics.mip_tree_declined_last = reason;
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

static DWORD v9x_d3d_hsw_create_miptree(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    V9X_DD_SURFACE_LCL *top = list[0];
    struct v9x_hsw_miptree tree;
    v9x_u16 format;
    int has_alpha;
    v9x_u32 bytes;
    DWORD width = (DWORD)top->lpGbl->wWidth;
    DWORD height = (DWORD)top->lpGbl->wHeight;
    DWORD index;
    DWORD edge_w;
    DWORD edge_h;
    DWORD base;
    DWORD reason;
    DWORD levels = data->dwSCnt;

    /* A DirectX 9 lightweight top comes alone and takes the whole tree
     * (the note above v9x_d3d_hsw_chains). */
    if (levels == 1ul) {
        DWORD lightweight = v9x_d3d_hsw_lightweight_levels(top);

        if (lightweight > 1ul) {
            levels = lightweight;
        }
    }

    /* The list is DirectDraw's, top first, each edge half the one before
     * down to 1; one in any other order is declined rather than sorted. */
    if (width == 0ul || height == 0ul ||
        width > v9x_d3d_hsw_texture_side_max() ||
        height > v9x_d3d_hsw_texture_side_max() ||
        data->dwSCnt > V9X_HSW_MIP_LEVELS_MAX) {
        return v9x_d3d_hsw_miptree_decline(V9X_D3D_HSW_MIPTREE_SHAPE);
    }
    for (index = 1ul; index < data->dwSCnt; ++index) {
        const V9X_DD_SURFACE_LCL *level = list[index];

        edge_w = width >> index;
        edge_h = height >> index;
        if (edge_w == 0ul) {
            edge_w = 1ul;
        }
        if (edge_h == 0ul) {
            edge_h = 1ul;
        }
        if (level == 0 || level->lpGbl == 0 ||
            (level->ddsCaps & V9X_DDSCAPS_MIPMAP) == 0ul ||
            (DWORD)level->lpGbl->wWidth != edge_w ||
            (DWORD)level->lpGbl->wHeight != edge_h) {
            return v9x_d3d_hsw_miptree_decline(V9X_D3D_HSW_MIPTREE_SHAPE);
        }
    }
    /* A layout the sampler takes (565, 1555, 4444, ARGB8888, XRGB8888, the
     * signed formats, BC1-3), and its texel or block size, which the
     * layout is computed in. No format of its own means the display's. */
    if (!v9x_d3d_hsw_texture_format_of(top, &format, &has_alpha, &bytes)) {
        return v9x_d3d_hsw_miptree_decline(V9X_D3D_HSW_MIPTREE_FORMAT);
    }
    if (v9x_d3d_hsw_tree(format, width, height, levels, bytes, &tree) !=
            V9X_STATUS_OK) {
        return v9x_d3d_hsw_miptree_decline(V9X_D3D_HSW_MIPTREE_SHAPE);
    }
    reason = v9x_d3d_place_block(data, V9X_D3D_HSW_TILE_BYTES, tree.pitch,
                                 tree.rows, tree.level_offset, &base);
    if (reason != 0ul) {
        /* A DXT or signed tree with no room is out of video memory, not
         * DirectDraw's to place: it has no bit count to size a surface by
         * (v9x_d3d_hsw_unplaced_out_of_memory). */
        if (v9x_d3d_hsw_unplaced_out_of_memory(
                reason,
                (top->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) == 0ul ||
                    (top->lpGbl->ddpfSurface.dwFlags & V9X_DDPF_RGB) != 0ul)) {
            (void)v9x_d3d_hsw_miptree_decline(reason);
            data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        return v9x_d3d_hsw_miptree_decline(reason);
    }
    {
        /* A record left at this offset is stale: this tree replaces
         * whatever was there. */
        DWORD offset = v9x_surface_sample_offset(top);
        V9X_D3D_HSW_CHAIN *slot = v9x_d3d_hsw_chain_at(offset);

        if (slot != 0) {
            slot->base = 0ul;
        }
        if (levels > data->dwSCnt) {
            slot = v9x_d3d_hsw_chain_free(offset);
            if (slot != 0) {
                slot->base = offset;
                slot->levels = levels;
            }
        }
    }
    ++v9x_hal->d3d_diagnostics.mip_tree_allocs;
    v9x_hal->d3d_diagnostics.mip_tree_last_offset = base;
    v9x_hal->d3d_diagnostics.mip_tree_last_shape =
        (tree.pitch << 16) | (tree.rows & 0xfffful);
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * Cubes, step 5c of docs\plans\haswell-ddi8-pixel-shaders.md. The Direct3D
 * 8 runtime hands a video-memory cube to CreateSurface whole: six faces in
 * D3DCUBEMAP_FACES order, each face's top and then its levels, every
 * surface naming its face in DDSCAPS2 (the 4570, boot 131, V9XPS.LOG).
 * The sampler reads a cube as one surface (V9XHSWMM /ps11:1 and :3), so
 * it is placed here as one block in v9x_intel_hsw_cubetree's layout, each
 * surface found by its face bit and its size rather than its place in the
 * list. The block starts with +X's top, the surface CreateSurfaceEx names
 * and a texture record carries, and the cube is remembered by that offset
 * in v9x_d3d_hsw_cubes: a texture there samples as a cube. HAL statics
 * are shared by every process, as video memory is.
 */

/* A surface's DDSCAPS2, from its DDRAWI_DDRAWSURFACE_MORE; the runtime's
 * own halves are live while CreateSurface runs. */
static DWORD v9x_d3d_hsw_caps2(const V9X_DD_SURFACE_LCL *surface)
{
    const BYTE *more;

    if (surface->lpSurfMore == 0ul) {
        return 0ul;
    }
    more = (const BYTE *)surface->lpSurfMore;
    if (IsBadReadPtr(more, V9X_DD_SURFACE_MORE_CAPS2 + 4ul)) {
        return 0ul;
    }
    return *(const DWORD *)(more + V9X_DD_SURFACE_MORE_CAPS2);
}

/* The face a surface's DDSCAPS2 names, 0-5 from +X, or 6 for none or
 * more than one. */
static DWORD v9x_d3d_hsw_cube_face(DWORD caps2)
{
    DWORD bits = caps2 & V9X_DDSCAPS2_CUBEMAP_ALLFACES;
    DWORD face;

    for (face = 0ul; face < V9X_HSW_CUBE_FACES; ++face) {
        if (bits == (0x400ul << face)) {
            return face;
        }
    }
    return V9X_HSW_CUBE_FACES;
}

static DWORD v9x_d3d_hsw_create_cube(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    v9x_u32 offsets[V9X_HSW_CUBE_FACES * V9X_HSW_MIP_LEVELS_MAX];
    DWORD seen[V9X_HSW_CUBE_FACES];
    struct v9x_hsw_cubetree tree;
    V9X_D3D_HSW_CUBE *slot = 0;
    v9x_u16 format;
    int has_alpha;
    v9x_u32 bytes;
    DWORD side = (DWORD)list[0]->lpGbl->wWidth;
    DWORD levels = data->dwSCnt / V9X_HSW_CUBE_FACES;
    DWORD index;
    DWORD face;
    DWORD level;
    DWORD base;
    DWORD reason;

    /* Six square faces of equal levels, and room to remember them. A DXT
     * cube's faces are block trees (UT2004's environment maps are DXT5,
     * the 4570, boot 234); `bytes` is then a block's. */
    if (data->dwSCnt % V9X_HSW_CUBE_FACES != 0ul || levels == 0ul ||
        levels > V9X_HSW_MIP_LEVELS_MAX ||
        side != (DWORD)list[0]->lpGbl->wHeight ||
        side > v9x_d3d_hsw_texture_side_max() ||
        !v9x_d3d_hsw_texture_format_of(list[0], &format, &has_alpha,
                                       &bytes) ||
        v9x_d3d_hsw_cubetree(v9x_d3d_hsw_is_bc(format), (v9x_u16)side,
                             (v9x_u8)levels, (v9x_u8)bytes, &tree) !=
            V9X_STATUS_OK) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (index = 0ul; index < V9X_D3D_HSW_CUBES; ++index) {
        if (v9x_d3d_hsw_cubes[index].base == 0ul) {
            slot = &v9x_d3d_hsw_cubes[index];
            if (index + 1ul > v9x_d3d_hsw_cubes_top) {
                v9x_d3d_hsw_cubes_top = index + 1ul;
            }
            break;
        }
    }
    if (slot == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }

    /* Each surface's face from its DDSCAPS2 and level from its edge, each
     * pair once; +X's top must lead the list, the block's first byte. */
    for (face = 0ul; face < V9X_HSW_CUBE_FACES; ++face) {
        seen[face] = 0ul;
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        const V9X_DD_SURFACE_LCL *surface = list[index];
        DWORD edge;

        if (surface == 0 || surface->lpGbl == 0) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        face = v9x_d3d_hsw_cube_face(v9x_d3d_hsw_caps2(surface));
        edge = (DWORD)surface->lpGbl->wWidth;
        for (level = 0ul; level < levels; ++level) {
            if (edge == ((side >> level) != 0ul ? side >> level : 1ul)) {
                break;
            }
        }
        if (face >= V9X_HSW_CUBE_FACES || level == levels ||
            (DWORD)surface->lpGbl->wHeight != edge ||
            (seen[face] & (1ul << level)) != 0ul ||
            (index == 0ul && (face != 0ul || level != 0ul))) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        seen[face] |= 1ul << level;
        offsets[index] = face * tree.qpitch * tree.pitch +
                         tree.level_offset[level];
    }
    reason = v9x_d3d_place_block(data, V9X_D3D_HSW_TILE_BYTES, tree.pitch,
                                 tree.rows, offsets, &base);
    if (reason != 0ul) {
        /* As for a tree: a DXT or signed cube with no room is out of video
         * memory, not DirectDraw's to place. */
        if (v9x_d3d_hsw_unplaced_out_of_memory(
                reason,
                (list[0]->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) == 0ul ||
                    (list[0]->lpGbl->ddpfSurface.dwFlags & V9X_DDPF_RGB) !=
                        0ul)) {
            data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    slot->base = base;
    slot->side = (v9x_u16)side;
    slot->levels = (v9x_u8)levels;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* A surface's volume depth, ddsCapsEx.dwCaps4 in its
 * DDRAWI_DDRAWSURFACE_MORE (the Oland's slice 5f5); 0 when unreadable. */
static DWORD v9x_d3d_hsw_volume_depth(const V9X_DD_SURFACE_LCL *surface)
{
    const BYTE *more;

    if (surface->lpSurfMore == 0ul) {
        return 0ul;
    }
    more = (const BYTE *)surface->lpSurfMore;
    if (IsBadReadPtr(more, V9X_DD_SURFACE_MORE_CAPS4 + 4ul)) {
        return 0ul;
    }
    return *(const DWORD *)(more + V9X_DD_SURFACE_MORE_CAPS4);
}

/*
 * A video-memory volume (H5f5), placed whole as v9x_intel_hsw_voltree lays
 * it out: the runtime hands the chain as one list, level 0 first, each
 * level its width and height with its depth in dwCaps4 (measured on the
 * 4570 under the Oland, 2026-12-07). Each level surface's address is its
 * slice 0; VOLUMEBLT asks v9x_d3d_hsw_volume_slice for the others, since
 * above level 0 they sit 2^L to a row. Remembered by level 0's offset.
 * Declined, for DirectDraw to place, when the format is DXT, an edge is
 * past MaxVolumeExtent, the levels do not halve, or no slot is free; such
 * a volume is not sampled as one.
 */
static DWORD v9x_d3d_hsw_create_volume(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    v9x_u32 offsets[V9X_HSW_MIP_LEVELS_MAX];
    struct v9x_hsw_voltree tree;
    V9X_D3D_HSW_VOLUME *slot = 0;
    v9x_u16 format;
    int has_alpha;
    v9x_u32 bytes;
    DWORD width = (DWORD)list[0]->lpGbl->wWidth;
    DWORD height = (DWORD)list[0]->lpGbl->wHeight;
    DWORD depth = v9x_d3d_hsw_volume_depth(list[0]);
    DWORD levels = data->dwSCnt;
    DWORD w = width;
    DWORD h = height;
    DWORD d = depth;
    DWORD level;
    DWORD base;

    if (levels > V9X_HSW_MIP_LEVELS_MAX || depth == 0ul ||
        width > V9X_D3D_HSW_VOLUME_EXTENT ||
        height > V9X_D3D_HSW_VOLUME_EXTENT ||
        depth > V9X_D3D_HSW_VOLUME_EXTENT ||
        !v9x_d3d_hsw_texture_format_of(list[0], &format, &has_alpha,
                                       &bytes) ||
        v9x_d3d_hsw_is_bc(format) ||
        v9x_intel_hsw_voltree((v9x_u16)width, (v9x_u16)height,
                              (v9x_u16)depth, (v9x_u8)levels, (v9x_u8)bytes,
                              &tree) != V9X_STATUS_OK) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (level = 0ul; level < levels; ++level) {
        const V9X_DD_SURFACE_LCL *member = list[level];

        if (member == 0 || member->lpGbl == 0 ||
            (DWORD)member->lpGbl->wWidth != w ||
            (DWORD)member->lpGbl->wHeight != h ||
            v9x_d3d_hsw_volume_depth(member) != d) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        offsets[level] = v9x_intel_hsw_voltree_slice(&tree, (v9x_u8)level,
                                                     0ul, (v9x_u8)bytes);
        w = w > 1ul ? w >> 1 : 1ul;
        h = h > 1ul ? h >> 1 : 1ul;
        d = d > 1ul ? d >> 1 : 1ul;
    }
    for (level = 0ul; level < V9X_D3D_HSW_VOLUMES; ++level) {
        if (v9x_d3d_hsw_volumes[level].base == 0ul) {
            slot = &v9x_d3d_hsw_volumes[level];
            if (level + 1ul > v9x_d3d_hsw_volumes_top) {
                v9x_d3d_hsw_volumes_top = level + 1ul;
            }
            break;
        }
    }
    if (slot == 0 ||
        v9x_d3d_place_block(data, V9X_D3D_HSW_TILE_BYTES, tree.pitch,
                            tree.rows, offsets, &base) != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    slot->base = base;
    slot->width = (v9x_u16)width;
    slot->height = (v9x_u16)height;
    slot->depth = (v9x_u16)depth;
    slot->levels = (v9x_u8)levels;
    slot->bytes = (v9x_u8)bytes;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * Where slice z of a placed volume's level surface starts, for the core's
 * VOLUMEBLT (V9X_D3D_ENGINE_OPS.volume_slice): the level found by its
 * offset among the volume's, then the tree's place for the slice, as a
 * linear address beside the level's own. 0 for a surface that is no
 * placed volume's level, or a slice past it.
 */
static int v9x_d3d_hsw_volume_slice(const V9X_DD_SURFACE_LCL *surface,
                                    DWORD z, DWORD *memory)
{
    struct v9x_hsw_voltree tree;
    DWORD offset;
    DWORD n;
    DWORD level;

    if (surface == 0 || surface->lpGbl == 0 || memory == 0) {
        return 0;
    }
    offset = v9x_surface_sample_offset(surface);
    for (n = 0ul; offset != 0xfffffffful && n < V9X_D3D_HSW_VOLUMES; ++n) {
        const V9X_D3D_HSW_VOLUME *volume = &v9x_d3d_hsw_volumes[n];
        DWORD d = volume->depth;

        if (volume->base == 0ul || offset < volume->base ||
            v9x_intel_hsw_voltree(volume->width, volume->height,
                                  volume->depth, volume->levels,
                                  volume->bytes, &tree) != V9X_STATUS_OK ||
            offset >= volume->base + tree.pitch * tree.rows) {
            continue;
        }
        for (level = 0ul; level < (DWORD)volume->levels; ++level) {
            DWORD first = v9x_intel_hsw_voltree_slice(&tree, (v9x_u8)level,
                                                      0ul, volume->bytes);

            if (volume->base + first == offset) {
                if (z >= d) {
                    return 0;
                }
                *memory = surface->lpGbl->fpVidMem +
                          v9x_intel_hsw_voltree_slice(&tree, (v9x_u8)level,
                                                      z, volume->bytes) -
                          first;
                return 1;
            }
            d = d > 1ul ? d >> 1 : 1ul;
        }
    }
    return 0;
}

/* A lone video-memory Z buffer, a video-memory cube, or a video-memory mip
 * chain; every other surface is DirectDraw's. */
static DWORD v9x_d3d_hsw_create_surface(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list;
    V9X_DD_SURFACE_LCL *surface;

    if (v9x_hal == 0 || data == 0 || data->dwSCnt == 0ul ||
        data->lplpSList == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    surface = list[0];
    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    /* A new primary chain: no page keeps an earlier program's shadow. */
    if ((surface->ddsCaps & V9X_DDSCAPS_PRIMARYSURFACE) != 0ul) {
        v9x_d3d_hsw_shadow_forget_all();
    }
    v9x_d3d_hsw_make_room(data);
    if (data->dwSCnt == 1ul &&
        (surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        return v9x_d3d_hsw_create_depth(data, surface);
    }
    if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul &&
        (v9x_d3d_hsw_caps2(surface) & V9X_DDSCAPS2_CUBEMAP) != 0ul) {
        return v9x_d3d_hsw_create_cube(data);
    }
    if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul &&
        (v9x_d3d_hsw_caps2(surface) & V9X_DDSCAPS2_VOLUME) != 0ul) {
        return v9x_d3d_hsw_create_volume(data);
    }
    /* A signed format comes as a FourCC with no bit count, so DirectDraw
     * cannot size it: T19 Normal read every channel as U from a texture
     * it placed (the 4570, boot 133). The engine places it, one level or
     * a chain, as a tree at its texel size; DXT likewise, in blocks. */
    if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul &&
        (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul &&
        (surface->lpGbl->ddpfSurface.dwFlags & V9X_DDPF_RGB) == 0ul) {
        return v9x_d3d_hsw_create_miptree(data);
    }
    if (data->dwSCnt >= 2ul &&
        (surface->ddsCaps & (V9X_DDSCAPS_TEXTURE | V9X_DDSCAPS_MIPMAP)) ==
            (V9X_DDSCAPS_TEXTURE | V9X_DDSCAPS_MIPMAP)) {
        return v9x_d3d_hsw_create_miptree(data);
    }
    /* A DirectX 9 lightweight top: one surface for the whole chain. Left
     * to DirectDraw it would be one level, and the sampler would read
     * nothing below the top (Gen3's Mip9, docs\decisions\2026-12-07-gen3-
     * ddi9.md). */
    if (data->dwSCnt == 1ul &&
        (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul &&
        v9x_d3d_hsw_lightweight_levels(surface) > 1ul) {
        return v9x_d3d_hsw_create_miptree(data);
    }
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

/* The top of a tree, a cube's +X top or a Z buffer placed above is
 * going: free the block (d3d_place.c ignores every other surface), and
 * forget a cube that started there. */
static void v9x_d3d_hsw_destroy_surface(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)data->lpDDSurface;
    DWORD offset = surface != 0 && surface->lpGbl != 0
                       ? v9x_surface_sample_offset(surface) : 0xfffffffful;
    DWORD n;

    /* Its memory may be another surface's next: nothing queued names it. */
    v9x_d3d_hsw_close_open();
    v9x_d3d_hsw_shadow_forget(surface);
    if (v9x_d3d_place_release(data, V9X_D3D_HSW_TILE_BYTES)) {
        ++v9x_hal->d3d_diagnostics.mip_tree_frees;
        for (n = 0ul; n < V9X_D3D_HSW_CUBES; ++n) {
            if (v9x_d3d_hsw_cubes[n].base == offset) {
                v9x_d3d_hsw_cubes[n].base = 0ul;
            }
        }
        {
            V9X_D3D_HSW_CHAIN *chain = v9x_d3d_hsw_chain_at(offset);
            V9X_D3D_HSW_VOLUME *volume = v9x_d3d_hsw_volume_at(offset);

            if (chain != 0) {
                chain->base = 0ul;
            }
            if (volume != 0) {
                volume->base = 0ul;
            }
        }
    }
}

/*
 * Level `level` of a lightweight chain create_miptree placed with surface
 * as its top (the note above v9x_d3d_hsw_chains), for the core's TEXBLT:
 * its address, the tree's pitch and its edges. Zero for any other
 * surface, level 0, or a level past the chain. A BC tree's pitch is a row
 * of blocks, the cell TEXBLT copies in.
 */
static int v9x_d3d_hsw_texture_level(const V9X_DD_SURFACE_LCL *surface,
                                     DWORD level, DWORD *memory, LONG *pitch,
                                     DWORD *width, DWORD *height)
{
    struct v9x_hsw_miptree tree;
    const V9X_D3D_HSW_CHAIN *chain;
    v9x_u16 format;
    int has_alpha;
    v9x_u32 bytes;
    DWORD w;
    DWORD h;

    if (surface == 0 || surface->lpGbl == 0 || level == 0ul ||
        surface->lpGbl->fpVidMem == 0ul) {
        return 0;
    }
    chain = v9x_d3d_hsw_chain_at(v9x_surface_sample_offset(surface));
    if (chain == 0 || level >= chain->levels ||
        !v9x_d3d_hsw_texture_format_of(surface, &format, &has_alpha,
                                       &bytes)) {
        return 0;
    }
    w = (DWORD)surface->lpGbl->wWidth;
    h = (DWORD)surface->lpGbl->wHeight;
    if (v9x_d3d_hsw_tree(format, w, h, chain->levels, bytes, &tree) !=
        V9X_STATUS_OK) {
        return 0;
    }
    *memory = surface->lpGbl->fpVidMem + tree.level_offset[level];
    *pitch = (LONG)tree.pitch;
    *width = (w >> level) != 0ul ? w >> level : 1ul;
    *height = (h >> level) != 0ul ? h >> level : 1ul;
    return 1;
}

/*
 * What the mapping takes: Gouraud and the core's flat; texture DECAL, COPY,
 * MODULATE (with Direct3D's alpha rule) and MODULATEALPHA, published, and
 * ADD and SRCALPHASAT, mapped but not published (the DDK headers this tree
 * carries define neither caps bit); specular;
 * vertex fog; every blend factor but the destination alpha ones (a 16-bit
 * target has no useful alpha); the alpha test with every function; WRAP,
 * MIRROR, CLAMP; a 16-bit Z buffer with every comparison (F2b). Mip
 * filters are published; a chain create_surface placed samples its levels,
 * any other texture level 0.
 */
static void v9x_d3d_hsw_describe_caps(V9X_DD_SHARED *shared)
{
    V9X_D3DPRIMCAPS *tri;
    DWORD index;

    if (shared == 0) {
        return;
    }
    shared->d3d_global.dwSize = sizeof(V9X_D3DHAL_GLOBALDRIVERDATA);
    shared->d3d_global.hwCaps.dwSize = sizeof(V9X_D3DDEVICEDESC_V1);
    shared->d3d_global.hwCaps.dwFlags =
        V9X_D3DDD_COLORMODEL | V9X_D3DDD_DEVCAPS |
        V9X_D3DDD_TRICAPS | V9X_D3DDD_DEVICERENDERBITDEPTH |
        V9X_D3DDD_DEVICEZBUFFERBITDEPTH;
    shared->d3d_global.hwCaps.dcmColorModel = V9X_D3DCOLOR_RGB;
    shared->d3d_global.hwCaps.dwDevCaps =
        V9X_D3DDEVCAPS_FLOATTLVERTEX |
        V9X_D3DDEVCAPS_EXECUTESYSTEMMEMORY |
        V9X_D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
        V9X_D3DDEVCAPS_TEXTUREVIDEOMEMORY |
        V9X_D3DDEVCAPS_DRAWPRIMTLVERTEX |
        V9X_D3DDEVCAPS_HWVERTEXBUFFER;
    shared->d3d_global.hwCaps.dtcTransformCaps.dwSize =
        sizeof(V9X_D3DTRANSFORMCAPS);
    shared->d3d_global.hwCaps.dlcLightingCaps.dwSize =
        sizeof(V9X_D3DLIGHTINGCAPS);
    shared->d3d_global.hwCaps.dpcLineCaps.dwSize = sizeof(V9X_D3DPRIMCAPS);

    tri = &shared->d3d_global.hwCaps.dpcTriCaps;
    tri->dwSize = sizeof(V9X_D3DPRIMCAPS);
    /* MASKZ: every draw takes ZWRITEENABLE as DEPTH_STENCIL_STATE's depth
     * write. The DirectX 9 runtime wants it of a PS 3.0 device: without it
     * GetDeviceCaps failed 8876086Ah under the measurement HAL (H5e). */
    tri->dwMiscCaps = V9X_D3DPMISCCAPS_CULLNONE | V9X_D3DPMISCCAPS_CULLCW |
                      V9X_D3DPMISCCAPS_CULLCCW | V9X_D3DPMISCCAPS_MASKZ;
    tri->dwRasterCaps = V9X_D3DPRASTERCAPS_SUBPIXEL |
                        V9X_D3DPRASTERCAPS_FOGVERTEX |
                        V9X_D3DPRASTERCAPS_FOGTABLE |
                        V9X_D3DPRASTERCAPS_ZTEST;
    tri->dwZCmpCaps =
        V9X_D3DPCMPCAPS_NEVER | V9X_D3DPCMPCAPS_LESS |
        V9X_D3DPCMPCAPS_EQUAL | V9X_D3DPCMPCAPS_LESSEQUAL |
        V9X_D3DPCMPCAPS_GREATER | V9X_D3DPCMPCAPS_NOTEQUAL |
        V9X_D3DPCMPCAPS_GREATEREQUAL | V9X_D3DPCMPCAPS_ALWAYS;
    tri->dwAlphaCmpCaps = tri->dwZCmpCaps;
    tri->dwSrcBlendCaps =
        V9X_D3DPBLENDCAPS_ZERO | V9X_D3DPBLENDCAPS_ONE |
        V9X_D3DPBLENDCAPS_SRCCOLOR | V9X_D3DPBLENDCAPS_INVSRCCOLOR |
        V9X_D3DPBLENDCAPS_SRCALPHA | V9X_D3DPBLENDCAPS_INVSRCALPHA |
        V9X_D3DPBLENDCAPS_DESTCOLOR | V9X_D3DPBLENDCAPS_INVDESTCOLOR;
    tri->dwDestBlendCaps = tri->dwSrcBlendCaps;
    tri->dwShadeCaps =
        V9X_D3DPSHADECAPS_COLORFLATRGB | V9X_D3DPSHADECAPS_COLORGOURAUDRGB |
        V9X_D3DPSHADECAPS_SPECULARFLATRGB |
        V9X_D3DPSHADECAPS_SPECULARGOURAUDRGB |
        V9X_D3DPSHADECAPS_ALPHAFLATBLEND |
        V9X_D3DPSHADECAPS_ALPHAGOURAUDBLEND |
        V9X_D3DPSHADECAPS_FOGFLAT | V9X_D3DPSHADECAPS_FOGGOURAUD;
    tri->dwTextureCaps = V9X_D3DPTEXTURECAPS_PERSPECTIVE |
                         V9X_D3DPTEXTURECAPS_ALPHA;
    /* TRANSPARENCY: source colour keys, tested in the pixel kernel
     * (hsw_eu.c). Claimed on Haswell, where V9XD32 T20 measured it; Ivy
     * Bridge and Sandy Bridge draw them too, but none has run one. */
    if (v9x_hal != 0 &&
        (v9x_hal->engine.engine_caps &
         (V9X_DD_ENGINE_CAP_GEN6_SNB | V9X_DD_ENGINE_CAP_GEN7_IVB)) == 0ul) {
        tri->dwTextureCaps |= V9X_D3DPTEXTURECAPS_TRANSPARENCY;
    }
    tri->dwTextureFilterCaps =
        V9X_D3DPTFILTERCAPS_NEAREST | V9X_D3DPTFILTERCAPS_LINEAR |
        V9X_D3DPTFILTERCAPS_MIPNEAREST | V9X_D3DPTFILTERCAPS_MIPLINEAR |
        V9X_D3DPTFILTERCAPS_LINEARMIPNEAREST |
        V9X_D3DPTFILTERCAPS_LINEARMIPLINEAR;
    tri->dwTextureBlendCaps =
        V9X_D3DPTBLENDCAPS_DECAL | V9X_D3DPTBLENDCAPS_MODULATE |
        V9X_D3DPTBLENDCAPS_MODULATEALPHA | V9X_D3DPTBLENDCAPS_COPY;
    tri->dwTextureAddressCaps = V9X_D3DPTADDRESSCAPS_WRAP |
                                V9X_D3DPTADDRESSCAPS_MIRROR |
                                V9X_D3DPTADDRESSCAPS_CLAMP;
    /*
     * Haswell (2026-12-19): what DirectX 9 programs were told and the
     * fixed-function draw already does, now told to DirectX 7 and 8 too
     * - anisotropic minification (a stage's MAXANISOTROPY), the mip LOD
     * bias, ZBIAS (as a depth bias, v9x_d3d_dp2_render_state), border and
     * mirror-once addressing each axis its own, range fog (the T&L key's
     * FOG_RANGE) and fog by w, and the blend factors the DX9 list adds
     * (v9x_d3d_hsw_blend). 3DMark2000 read "Anisotropic Filtering: No",
     * "Range Fog: No". The W-buffer since 2026-12-20: a pre-transformed
     * vertex's depth made from its rhw (v9x_d3d_w_depth in d3d_core.c).
     */
    if (v9x_d3d_hsw_on_gen7()) {
        tri->dwRasterCaps |= V9X_D3DPRASTERCAPS_WBUFFER |
                             V9X_D3DPRASTERCAPS_ANISOTROPY |
                             V9X_D3DPRASTERCAPS_MIPMAPLODBIAS |
                             V9X_D3DPRASTERCAPS_ZBIAS |
                             V9X_D3DPRASTERCAPS_FOGRANGE |
                             V9X_D3DPRASTERCAPS_WFOG;
        /* DirectX 6's per-filter bits with it, MAGFANISOTROPIC drawn as
         * linear (the stage's MAGFILTER above POINT): 3DMark2000 still
         * read "Anisotropic Filtering: No" with MINFANISOTROPIC alone. */
        tri->dwTextureFilterCaps |= V9X_D3DPTFILTERCAPS_MINFPOINT |
                                    V9X_D3DPTFILTERCAPS_MINFLINEAR |
                                    V9X_D3DPTFILTERCAPS_MINFANISOTROPIC |
                                    V9X_D3DPTFILTERCAPS_MIPFPOINT |
                                    V9X_D3DPTFILTERCAPS_MIPFLINEAR |
                                    V9X_D3DPTFILTERCAPS_MAGFPOINT |
                                    V9X_D3DPTFILTERCAPS_MAGFLINEAR |
                                    V9X_D3DPTFILTERCAPS_MAGFANISOTROPIC;
        tri->dwTextureAddressCaps |= V9X_D3DPTADDRESSCAPS_BORDER |
                                     V9X_D3DPTADDRESSCAPS_INDEPENDENTUV |
                                     V9X_D3DPTADDRESSCAPS_MIRRORONCE;
        tri->dwSrcBlendCaps |= V9X_D3DPBLENDCAPS_DESTALPHA |
                               V9X_D3DPBLENDCAPS_INVDESTALPHA |
                               V9X_D3DPBLENDCAPS_SRCALPHASAT |
                               V9X_D3DPBLENDCAPS_BOTHSRCALPHA |
                               V9X_D3DPBLENDCAPS_BOTHINVSRCALPHA;
        tri->dwDestBlendCaps |= V9X_D3DPBLENDCAPS_DESTALPHA |
                                V9X_D3DPBLENDCAPS_INVDESTALPHA;
    }

    shared->d3d_extended_caps.dwSize = sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS);
    shared->d3d_extended_caps.dwMinTextureWidth =
        v9x_d3d_hsw_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureWidth =
        v9x_d3d_hsw_texture_side_max();
    shared->d3d_extended_caps.dwMinTextureHeight =
        v9x_d3d_hsw_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureHeight =
        v9x_d3d_hsw_texture_side_max();
    shared->d3d_extended_caps.dwMinStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMaxStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMinStippleHeight = 0ul;
    shared->d3d_extended_caps.dwMaxStippleHeight = 0ul;
    /* 16 and 32 bpp targets (v9x_d3d_hsw_target); depth D16 or a 32-bit
     * D24_UNORM_X8 at both. */
    shared->d3d_global.hwCaps.dwDeviceRenderBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;
    shared->d3d_global.hwCaps.dwDeviceZBufferBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;

    /* RGB565, ARGB1555 and ARGB4444, then ARGB8888 and XRGB8888
     * (v9x_d3d_hsw_texel_format): the shared block's five slots. */
    for (index = 0ul; index < 5ul; ++index) {
        shared->texture_formats[index].dwSize = sizeof(V9X_DDSURFACEDESC);
        shared->texture_formats[index].dwFlags =
            V9X_DDSD_CAPS | V9X_DDSD_PIXELFORMAT;
        shared->texture_formats[index].ddpfPixelFormat.dwSize =
            sizeof(V9X_DDPIXELFORMAT);
        shared->texture_formats[index].ddpfPixelFormat.dwRGBBitCount = 16ul;
        shared->texture_formats[index].ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
    }
    shared->texture_formats[0].ddpfPixelFormat.dwFlags = V9X_DDPF_RGB;
    shared->texture_formats[0].ddpfPixelFormat.dwRBitMask = 0x0000f800ul;
    shared->texture_formats[0].ddpfPixelFormat.dwGBitMask = 0x000007e0ul;
    shared->texture_formats[0].ddpfPixelFormat.dwBBitMask = 0x0000001ful;
    shared->texture_formats[0].ddpfPixelFormat.dwRGBAlphaBitMask = 0ul;
    shared->texture_formats[1].ddpfPixelFormat.dwFlags =
        V9X_DDPF_RGB | V9X_DDPF_ALPHAPIXELS;
    shared->texture_formats[1].ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
    shared->texture_formats[1].ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
    shared->texture_formats[1].ddpfPixelFormat.dwBBitMask = 0x0000001ful;
    shared->texture_formats[1].ddpfPixelFormat.dwRGBAlphaBitMask =
        0x00008000ul;
    shared->texture_formats[2].ddpfPixelFormat.dwFlags =
        V9X_DDPF_RGB | V9X_DDPF_ALPHAPIXELS;
    shared->texture_formats[2].ddpfPixelFormat.dwRBitMask = 0x00000f00ul;
    shared->texture_formats[2].ddpfPixelFormat.dwGBitMask = 0x000000f0ul;
    shared->texture_formats[2].ddpfPixelFormat.dwBBitMask = 0x0000000ful;
    shared->texture_formats[2].ddpfPixelFormat.dwRGBAlphaBitMask =
        0x0000f000ul;
    shared->texture_formats[3].ddpfPixelFormat.dwFlags =
        V9X_DDPF_RGB | V9X_DDPF_ALPHAPIXELS;
    shared->texture_formats[3].ddpfPixelFormat.dwRGBBitCount = 32ul;
    shared->texture_formats[3].ddpfPixelFormat.dwRBitMask = 0x00ff0000ul;
    shared->texture_formats[3].ddpfPixelFormat.dwGBitMask = 0x0000ff00ul;
    shared->texture_formats[3].ddpfPixelFormat.dwBBitMask = 0x000000fful;
    shared->texture_formats[3].ddpfPixelFormat.dwRGBAlphaBitMask =
        0xff000000ul;
    shared->texture_formats[4].ddpfPixelFormat.dwFlags = V9X_DDPF_RGB;
    shared->texture_formats[4].ddpfPixelFormat.dwRGBBitCount = 32ul;
    shared->texture_formats[4].ddpfPixelFormat.dwRBitMask = 0x00ff0000ul;
    shared->texture_formats[4].ddpfPixelFormat.dwGBitMask = 0x0000ff00ul;
    shared->texture_formats[4].ddpfPixelFormat.dwBBitMask = 0x000000fful;
    shared->texture_formats[4].ddpfPixelFormat.dwRGBAlphaBitMask = 0ul;
    shared->d3d_global.lpTextureFormats = &shared->texture_formats[0];
    shared->d3d_global.dwNumTextureFormats = 5ul;
    shared->d3d_global.dwNumVertices = 0ul;
    shared->d3d_global.dwNumClipVertices = 0ul;
}

/*
 * Pixel shaders, step 5b of docs\plans\haswell-ddi8-pixel-shaders.md: draws
 * under a PS 1.1 program, as V9XHSWMM /ps11 measured them (docs\decisions\
 * 2026-10-30-haswell-ps11-step5a-probe.md).
 *
 * The kernel cache at V9X_INTEL_HSW_PS11_KERNEL_OFF holds one program's
 * kernel a slot, keyed by the core's serial and the stages that are cube
 * maps, projected or without a texture, and fog with its colour, which the
 * kernel holds as
 * immediates as the fixed-function ones do: the description the
 * translator is given. Its
 * directory is trusted as the vertex kernels' is: each entry's tag must
 * match the status page's from V9X_D3D_HSW_PS11_TAG_DWORD, so a reset
 * reserve, whose page a ring open zeroes, matches nothing.
 */
#define V9X_D3D_HSW_PS11_TAG_DWORD     ((DWORD)0x1d0ul)
#define V9X_D3D_HSW_PS11_COUNTER_DWORD ((DWORD)0x1e0ul)
#define V9X_D3D_HSW_PS11_KERNEL_DWORDS \
    ((V9X_INTEL_HSW_PS11_KERNEL_SLOT - 128ul) / 4ul)
/* Setup data after the push block (intel_hsw_ps11.h), from GRF 4. */
#define V9X_D3D_HSW_PS11_CONST_GRF     ((v9x_u8)4u)
/* A slot's vertex area holds this many triangles of wide vertices (85). */
#define V9X_D3D_HSW_PS11_TRIANGLES \
    (V9X_HSW_PIPE_VERTEX_BYTES / (3ul * V9X_HSW_WIDE_VERTEX_BYTES))

typedef char v9x_d3d_hsw_assert_ps11_tags[
    V9X_D3D_HSW_PS11_TAG_DWORD >= V9X_D3D_HSW_VS_COUNTER_DWORD + 1ul &&
    V9X_D3D_HSW_PS11_COUNTER_DWORD >= V9X_D3D_HSW_PS11_TAG_DWORD +
        V9X_INTEL_HSW_PS11_KERNEL_SLOTS &&
    (V9X_D3D_HSW_PS11_COUNTER_DWORD + 1ul) * 4ul <= V9X_HSW_GDI_ICON_OFFSET &&
    V9X_HSW_SHADE_PS11_END <= V9X_HSW_SHADE_VS_END &&
    V9X_HSW_PS11_CONST_DWORDS * 4ul <=
        V9X_HSW_SHADE_PS11_END - V9X_HSW_SHADE_PS11_CONSTANTS ? 1 : -1];

/*
 * PS 2.0 kernels (H4 of docs\plans\haswell-ps20-ps30-pixel-shaders.md)
 * share the cache: ps20 marks their entries, whose serials are the 2.0
 * table's, and a 2.0 kernel takes span consecutive slots from its own,
 * where a PS 1.1 kernel takes one. Inputs are interpolated where they are
 * read (hsw_ps20.c), so a ps_2_0 kernel outgrows 4 KB: the host's matrix
 * shader is 4,176 bytes. A slot a new kernel claims ends every entry that
 * overlapped it (v9x_d3d_hsw_ps_claim). The reserve, and with it the
 * mini-VDD's, stays the size it was.
 */
typedef struct v9x_d3d_hsw_ps11_entry {
    v9x_u32 serial;
    v9x_u32 cube;
    v9x_u32 unbound;
    v9x_u32 projected;
    v9x_u8 fog;
    v9x_u32 fog_rgb[3];
    DWORD tag;
    v9x_u8 ps20;
    v9x_u8 span;
    v9x_u8 kill;
    v9x_u8 depth;
    v9x_u8 pulled;          /* PS 3.0 (H5e2): it reads the pull entry */
} V9X_D3D_HSW_PS11_ENTRY;

static V9X_D3D_HSW_PS11_ENTRY
    v9x_d3d_hsw_ps11_cache[V9X_INTEL_HSW_PS11_KERNEL_SLOTS];
static DWORD v9x_d3d_hsw_ps11_victim;

/* Slots first to first + span - 1 are about to be written: every entry
 * whose slots overlap them is forgotten, its tag cleared in the status
 * page too. */
static void v9x_d3d_hsw_ps_claim(volatile DWORD *status, DWORD first,
                                 DWORD span)
{
    DWORD index;

    for (index = 0ul; index < V9X_INTEL_HSW_PS11_KERNEL_SLOTS; ++index) {
        V9X_D3D_HSW_PS11_ENTRY *entry = &v9x_d3d_hsw_ps11_cache[index];
        DWORD end = index + (entry->span != 0u ? (DWORD)entry->span : 1ul);

        if (index < first + span && first < end) {
            entry->tag = 0ul;
            entry->span = 0u;
            status[V9X_D3D_HSW_PS11_TAG_DWORD + index] = 0ul;
        }
    }
}

/* Whether a cached kernel was built for this shader, stages and fog; the
 * colour is zero without fog (v9x_d3d_hsw_map), so it compares either
 * way. cube is the stages whose texture is a placed cube, unbound the
 * sampled stages with no texture. */
static int v9x_d3d_hsw_ps11_matches(const V9X_D3D_HSW_PS11_ENTRY *entry,
                                    const V9X_R3D_SHADER *shader,
                                    v9x_u32 cube, v9x_u32 unbound,
                                    const struct v9x_hsw_ps_desc *fixed)
{
    return entry->ps20 == 0u &&
           entry->serial == shader->serial &&
           entry->cube == cube &&
           entry->unbound == unbound &&
           entry->projected == shader->env.projected &&
           entry->fog == fixed->fog &&
           entry->fog_rgb[0] == fixed->fog_rgb[0] &&
           entry->fog_rgb[1] == fixed->fog_rgb[1] &&
           entry->fog_rgb[2] == fixed->fog_rgb[2];
}

/* The kernel for the shader under the draw's fog, cube and unbound stages,
 * built on a miss; its offset from the draw slot's state base in *kernel.
 * 0 when it cannot be built or is larger than a slot. */
static int v9x_d3d_hsw_ps11_kernel(const V9X_R3D_SHADER *shader,
                                   v9x_u32 cube, v9x_u32 unbound,
                                   const struct v9x_hsw_ps_desc *fixed,
                                   const struct v9x_hsw_pipe_slot *slot,
                                   DWORD *kernel)
{
    volatile DWORD *status = v9x_d3d_hsw_status();
    V9X_D3D_HSW_PS11_ENTRY *entry;
    struct v9x_hsw_ps11_desc desc;
    DWORD started = V9X_TIME_BEGIN();
    DWORD index;
    DWORD index2;
    DWORD tag;
    v9x_u32 used = 0ul;

    (void)slot;
    for (index = 0ul; index < V9X_INTEL_HSW_PS11_KERNEL_SLOTS; ++index) {
        entry = &v9x_d3d_hsw_ps11_cache[index];
        if (entry->tag != 0ul && v9x_d3d_hsw_ps11_matches(entry, shader,
                                                          cube, unbound,
                                                          fixed) &&
            status[V9X_D3D_HSW_PS11_TAG_DWORD + index] == entry->tag) {
            *kernel = V9X_INTEL_HSW_PS11_KERNEL_OFF +
                      index * V9X_INTEL_HSW_PS11_KERNEL_SLOT;
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 1;
        }
    }

    /* A miss: the next slot round the cache, once nothing still running
     * can be executing it. */
    index = v9x_d3d_hsw_ps11_victim % V9X_INTEL_HSW_PS11_KERNEL_SLOTS;
    v9x_d3d_hsw_ps11_victim = index + 1ul;
    entry = &v9x_d3d_hsw_ps11_cache[index];
    /* A shared batch still open may run the words about to change. */
    v9x_d3d_hsw_close_open();
    if (v9x_intel_hsw_pipe_idle(v9x_d3d_hsw_sent(status),
                                status[V9X_INTEL_HSW_STATUS_RCS_DONE]) !=
            V9X_TRUE &&
        !v9x_d3d_hsw_wait_rcs_why(3ul)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    v9x_d3d_hsw_ps_claim(status, index, 1ul);
    desc.const_grf = V9X_D3D_HSW_PS11_CONST_GRF;
    desc.setup_grf = (v9x_u8)(V9X_D3D_HSW_PS11_CONST_GRF +
                              V9X_HSW_PS11_CONST_GRFS);
    desc.cube = cube;
    desc.unbound = unbound;
    desc.projected = shader->env.projected;
    desc.fog = fixed->fog;
    for (index2 = 0ul; index2 < 3ul; ++index2) {
        desc.fog_rgb[index2] = fixed->fog_rgb[index2];
    }
    if (v9x_d3d_hsw_ps11_build(
            v9x_d3d_hsw_reserve(V9X_INTEL_HSW_PS11_KERNEL_OFF +
                                index * V9X_INTEL_HSW_PS11_KERNEL_SLOT),
            V9X_D3D_HSW_PS11_KERNEL_DWORDS, shader->program, &desc,
            &used) != V9X_STATUS_OK) {
        ++v9x_hal->d3d_diagnostics.ps11_kernels_refused;
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    ++v9x_hal->d3d_diagnostics.ps11_kernels_built;
    tag = status[V9X_D3D_HSW_PS11_COUNTER_DWORD] + 1ul;
    if (tag == 0ul) {
        tag = 1ul;
    }
    status[V9X_D3D_HSW_PS11_COUNTER_DWORD] = tag;
    entry->serial = shader->serial;
    entry->cube = cube;
    entry->unbound = unbound;
    entry->projected = shader->env.projected;
    entry->fog = desc.fog;
    for (index2 = 0ul; index2 < 3ul; ++index2) {
        entry->fog_rgb[index2] = desc.fog_rgb[index2];
    }
    entry->ps20 = 0u;
    entry->span = 1u;
    entry->tag = tag;
    status[V9X_D3D_HSW_PS11_TAG_DWORD + index] = tag;
    *kernel = V9X_INTEL_HSW_PS11_KERNEL_OFF +
              index * V9X_INTEL_HSW_PS11_KERNEL_SLOT;
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return 1;
}

/*
 * A shader draw's state in its slot: the target's surface, the five-entry
 * binding table (entry 1 + N stage N's texture, the target's for a stage
 * the program does not sample), stages' surfaces and samplers, the zeroed
 * border colour, blend, CC and depth state at the fixed-function draw's
 * offsets, and the push block.
 */
/*
 * Where a PS 1.x draw's state goes in its slot's state block: a batch's
 * first draw at the fixed V9X_HSW_SHADE_PS11_* places, which also writes
 * the target's surface and zeroes the border colour; a draw joining the
 * batch (2026-12-19) in a block of its own after the first's, the target
 * and border the first draw's.
 */
typedef struct v9x_d3d_hsw_ps11_layout {
    DWORD binding_table;
    DWORD tex_surface;      /* stage s's at + 20h s */
    DWORD sampler;
    DWORD blend;
    DWORD cc;
    DWORD ds;
    DWORD constants;
    int first;
} V9X_D3D_HSW_PS11_LAYOUT;

static const V9X_D3D_HSW_PS11_LAYOUT v9x_d3d_hsw_ps11_fixed = {
    V9X_HSW_SHADE_PS11_BINDING_TABLE,
    V9X_HSW_SHADE_PS11_TEX_SURFACE(0),
    V9X_HSW_SHADE_PS11_SAMPLER,
    V9X_HSW_SHADE_BLEND_ALPHA_TEST,
    V9X_HSW_SHADE_CC,
    V9X_D3D_HSW_DS_OFF,
    V9X_HSW_SHADE_PS11_CONSTANTS,
    1
};

static DWORD v9x_d3d_hsw_ps11_state_at(const V9X_R3D_DRAW *draw,
                                       const V9X_D3D_HSW_STATE *state,
                                       const V9X_D3D_HSW_TEXTURE *units,
                                       v9x_u32 sampled,
                                       const V9X_PS11_ENV *env,
                                       const struct v9x_hsw_pipe_slot *slot,
                                       const V9X_D3D_HSW_PS11_LAYOUT *at);

static DWORD v9x_d3d_hsw_ps11_state(const V9X_R3D_DRAW *draw,
                                    const V9X_D3D_HSW_STATE *state,
                                    const V9X_D3D_HSW_TEXTURE *units,
                                    v9x_u32 sampled,
                                    const V9X_PS11_ENV *env,
                                    const struct v9x_hsw_pipe_slot *slot)
{
    return v9x_d3d_hsw_ps11_state_at(draw, state, units, sampled, env, slot,
                                     &v9x_d3d_hsw_ps11_fixed);
}

static DWORD v9x_d3d_hsw_ps11_state_at(const V9X_R3D_DRAW *draw,
                                       const V9X_D3D_HSW_STATE *state,
                                       const V9X_D3D_HSW_TEXTURE *units,
                                       v9x_u32 sampled,
                                       const V9X_PS11_ENV *env,
                                       const struct v9x_hsw_pipe_slot *slot,
                                       const V9X_D3D_HSW_PS11_LAYOUT *at)
{
    v9x_u32 *image = v9x_d3d_hsw_reserve(slot->state_off);
    v9x_u32 *table = image + at->binding_table / 4ul;
    v9x_u32 built[8];
    DWORD index;

    if (at->first &&
        v9x_d3d_hsw_target_surface(image + V9X_HSW_DRAW_RT_SURFACE(0) / 4ul,
                                   draw, state->target_format) !=
            V9X_STATUS_OK) {
        return V9X_D3D_HSW_REFUSE_TARGET_STATE;
    }
    table[0] = V9X_HSW_DRAW_RT_SURFACE(0);
    for (index = 0ul; index < V9X_R3D_SHADER_STAGES; ++index) {
        const V9X_D3D_HSW_TEXTURE *texture = &units[index];

        table[1ul + index] = V9X_HSW_DRAW_RT_SURFACE(0);
        if ((sampled & (1ul << index)) == 0ul) {
            continue;
        }
        /* Built here and copied: the levels and a cube's bits are set in
         * a surface state already written (v9x_d3d_hsw_put_words). */
        if ((texture->cube
                 ? v9x_d3d_hsw_surface_cube(
                       built, texture->format, texture->address,
                       texture->width, texture->pitch, texture->levels)
                 : v9x_d3d_hsw_surface(
                       built, texture->format, texture->address,
                       texture->width, texture->height, texture->pitch)) !=
                V9X_STATUS_OK ||
            (!texture->cube && texture->levels > 1u &&
             v9x_d3d_hsw_surface_levels(built, texture->levels) !=
                 V9X_STATUS_OK) ||
            (v9x_d3d_hsw_put_words(
                 image + (at->tex_surface + 0x20ul * index) / 4ul, built,
                 V9X_D3D_HSW_SURFACE_DWORDS), 0) ||
            v9x_d3d_hsw_sampler_state(
                image + (at->sampler +
                         index * V9X_HSW_SAMPLER_BYTES) / 4ul,
                &texture->sampler) != V9X_STATUS_OK) {
            v9x_d3d_hsw_note_texture(texture, index, 1ul);
            return V9X_D3D_HSW_REFUSE_TEXTURE_STATE;
        }
        table[1ul + index] = at->tex_surface + 0x20ul * index;
    }
    for (index = 0ul; at->first && index < V9X_D3D_HSW_BORDER_BYTES / 4ul;
         ++index) {
        image[V9X_HSW_SHADE_BORDER_COLOR / 4ul + index] = 0ul;
    }
    if (v9x_intel_hsw_blend(image + at->blend / 4ul,
                            &state->blend) != V9X_STATUS_OK ||
        v9x_intel_hsw_cc_state(image + at->cc / 4ul,
                               state->alpha_ref,
                               state->blend_constant) != V9X_STATUS_OK ||
        (state->depth &&
         !v9x_d3d_hsw_write_ds(image, at->ds, at->cc, state))) {
        return V9X_D3D_HSW_REFUSE_COLOUR_STATE;
    }
    v9x_intel_hsw_ps11_constants(env,
                                 image + at->constants / 4ul);
    return V9X_D3D_HSW_REFUSE_NONE;
}

/*
 * A shader triangle whose span reaches 8K (v9x_d3d_hsw_guard), cut to the
 * target by the wide clipper and written at *target as its fan, each
 * vertex's sx sy moved to the pixel centre first; the triangles written,
 * 0 when nothing is left or a vertex is past the band (counted dropped).
 * The fan is at most V9X_R3D_MAX_FAN_TRIANGLES. Scratch is static: HAL
 * callbacks run under the Win16 lock, one at a time, on small stacks.
 * 3DMark 2001 SE's Pixel Shader tests had 9,598 such triangles a run
 * dropped (the 4570, boot 145).
 */
static float v9x_d3d_hsw_ps11_moved[3u * V9X_R3D_SHADER_FLOATS];
static float v9x_d3d_hsw_ps11_scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                                      V9X_R3D_SHADER_FLOATS];
static float v9x_d3d_hsw_ps11_clipped[V9X_R3D_CLIP_MAX_VERTICES *
                                      V9X_R3D_SHADER_FLOATS];

static DWORD v9x_d3d_hsw_ps11_clip(const float *triangle, float centre,
                                   float width, float height,
                                   v9x_u32 **target)
{
    const v9x_u32 *source;
    DWORD index;
    int corners;
    int fan;
    int pick;

    for (index = 0ul; index < 3ul * V9X_R3D_SHADER_FLOATS; ++index) {
        v9x_d3d_hsw_ps11_moved[index] = triangle[index];
    }
    for (index = 0ul; index < 3ul; ++index) {
        v9x_d3d_hsw_ps11_moved[index * V9X_R3D_SHADER_FLOATS] += centre;
        v9x_d3d_hsw_ps11_moved[index * V9X_R3D_SHADER_FLOATS + 1ul] += centre;
    }
    corners = v9x_r3d_clip_wide(v9x_d3d_hsw_ps11_moved, width, height,
                                v9x_d3d_hsw_ps11_scratch,
                                v9x_d3d_hsw_ps11_clipped);
    if (corners < 0) {
        ++v9x_hal->d3d_diagnostics.ps11_triangles_dropped;
        return 0ul;
    }
    for (fan = 1; fan + 1 < corners; ++fan) {
        for (pick = 0; pick < 3; ++pick) {
            source = (const v9x_u32 *)(v9x_d3d_hsw_ps11_clipped +
                (DWORD)(pick == 0 ? 0 : fan + pick - 1) *
                    V9X_R3D_SHADER_FLOATS);
            for (index = 0ul; index < V9X_R3D_SHADER_FLOATS; ++index) {
                *(*target)++ = source[index];
            }
        }
    }
    return corners > 2 ? (DWORD)(corners - 2) : 0ul;
}

/*
 * The draw: its fixed-function state mapped as any draw's, with no texture
 * of its own; each stage the program samples as a texture unit; then
 * pieces of whole triangles a slot at a time. A triangle past the guard
 * band is dropped and counted; one spanning 8K is cut to the target
 * (v9x_d3d_hsw_ps11_clip). Fog is the kernel's, after the shader, in the
 * colour v9x_d3d_hsw_map gave the fixed-function description.
 */
static int v9x_d3d_hsw_draw_shader(const V9X_R3D_DRAW *draw,
                                   const V9X_R3D_SHADER *shader,
                                   const float *vertices,
                                   DWORD triangle_count)
{
    V9X_R3D_DRAW plain;
    V9X_D3D_HSW_STATE state;
    V9X_D3D_HSW_TEXTURE units[V9X_R3D_SHADER_STAGES];
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    struct v9x_hsw_ps11_draw ps;
    V9X_R3D_VERTEX corners[3];
    v9x_u32 sampled;
    v9x_u32 cube = 0ul;
    v9x_u32 unbound = 0ul;
    DWORD started = V9X_TIME_BEGIN();
    DWORD reason;
    DWORD kernel = 0ul;
    DWORD done = 0ul;
    DWORD count;
    DWORD index;
    DWORD vertex;
    float centre;
    int has_alpha;
    int wait_after;
    const v9x_u32 *source;
    v9x_u32 *target;

    if (draw == 0 || shader == 0 || shader->program == 0 || vertices == 0 ||
        triangle_count == 0ul) {
        return 0;
    }
    if (!v9x_d3d_hsw_ready()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_NOT_READY);
        return 0;
    }
    plain = *draw;
    plain.texture.object = 0;
    plain.texture1.object = 0;
    plain.texcoords1 = 0;
    reason = v9x_d3d_hsw_map(&plain, &state);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        return 0;
    }
    if (state.scissor_empty) {
        return 1;
    }
    /* A stage whose texture is a placed cube samples it as one: the
     * kernel looks up three coordinates there (Direct3D chooses by the
     * texture, not the instruction). A sampled stage with no texture at
     * all is not a refusal: the kernel reads (0, 0, 0, 1) there and the
     * stage gets no surface or sampler. 3DMark 2001 SE's Advanced Pixel
     * Shader test draws its reflection pass so, 176,000 batches a run that
     * were refused (the 4570, boot 144). */
    sampled = shader->program->samples;
    for (index = 0ul; index < V9X_R3D_SHADER_STAGES; ++index) {
        if ((sampled & (1ul << index)) == 0ul) {
            continue;
        }
        if (shader->texture[index].object == 0) {
            unbound |= 1ul << index;
            continue;
        }
        reason = v9x_d3d_hsw_texture_unit(&shader->texture[index],
                                          &units[index], &has_alpha);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return 0;
        }
        /* PS 1.1's lookups are a 2D or cube's: no volume (H5f5). */
        if (units[index].volume) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_TEXTURE_STATE);
            return 0;
        }
        if (units[index].cube) {
            cube |= 1ul << index;
        }
    }
    if (draw->fog_enable != 0ul) {
        ++v9x_hal->d3d_diagnostics.ps11_fogged;
    }

    if (!v9x_d3d_hsw_wait_blitter()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        return 0;
    }
    /* As v9x_d3d_hsw_draw_batch: the buffer Flip just released is still
     * being scanned out until the plane takes the new one. */
    {
        int waited = v9x_flip_wait_done();

        if (waited != V9X_FLIP_WAIT_NONE) {
            ++v9x_hal->d3d_diagnostics.draws_flip_waited;
            if (waited == V9X_FLIP_WAIT_TIMEOUT) {
                ++v9x_hal->d3d_diagnostics.draws_flip_wait_timeouts;
            }
        }
    }
    wait_after = v9x_d3d_hsw_draw_waits(draw);

    v9x_d3d_hsw_draw_desc(draw, &state, &d);
    d.binding_table = V9X_HSW_SHADE_PS11_BINDING_TABLE;
    d.sampler = V9X_HSW_SHADE_PS11_SAMPLER;
    d.attributes = V9X_HSW_WIDE_ATTRIBUTES;
    d.tl_vertices = 0u;
    d.tl_uv1 = 0u;
    ps.fetch = 0;
    ps.constant_grfs = V9X_HSW_PS11_CONST_GRFS;
    ps.stages = (v9x_u8)V9X_R3D_SHADER_STAGES;
    ps.kill = shader->program->has_kill != 0ul ? 1u : 0u;
    ps.wide9 = 0u;
    ps.depth = shader->program->depth != 0ul ? 1u : 0u;
    centre = draw->centre_offset;

    while (done < triangle_count) {
        if (!v9x_d3d_hsw_wait_slot(&slot)) {
            v9x_d3d_hsw_count_refusal(done == 0ul ?
                                      V9X_D3D_HSW_REFUSE_IDLE :
                                      V9X_D3D_HSW_REFUSE_PIECE);
            return 0;
        }
        reason = v9x_d3d_hsw_ps11_state(draw, &state, units,
                                        sampled & ~unbound, &shader->env,
                                        &slot);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return 0;
        }
        if (!v9x_d3d_hsw_ps11_kernel(shader, cube, unbound, &state.desc,
                                     &slot, &kernel)) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
            return 0;
        }
        d.kernel = kernel;
        d.vertices = V9X_D3D_HSW_GFX(slot.vertex_off);
        ps.constants = V9X_D3D_HSW_GFX(slot.state_off +
                                       V9X_HSW_SHADE_PS11_CONSTANTS);

        target = v9x_d3d_hsw_reserve(slot.vertex_off);
        count = 0ul;
        while (done < triangle_count &&
               count + V9X_R3D_MAX_FAN_TRIANGLES <=
                   V9X_D3D_HSW_PS11_TRIANGLES) {
            const float *triangle =
                vertices + done * 3ul * V9X_R3D_SHADER_FLOATS;
            int kind;

            for (vertex = 0ul; vertex < 3ul; ++vertex) {
                corners[vertex].sx =
                    triangle[vertex * V9X_R3D_SHADER_FLOATS] + centre;
                corners[vertex].sy =
                    triangle[vertex * V9X_R3D_SHADER_FLOATS + 1ul] + centre;
            }
            ++done;
            kind = v9x_d3d_hsw_guard(corners);
            if (kind == V9X_D3D_HSW_GUARD_CLIP) {
                count += v9x_d3d_hsw_ps11_clip(triangle, centre,
                                               (float)draw->target.width,
                                               (float)draw->target.height,
                                               &target);
                continue;
            }
            if (kind != V9X_D3D_HSW_GUARD_DRAW) {
                ++v9x_hal->d3d_diagnostics.ps11_triangles_dropped;
                continue;
            }
            source = (const v9x_u32 *)triangle;
            /* sx sy moved to the pixel centre as the core left to this
             * engine (centre_in_engine), the rest as they are. */
            for (vertex = 0ul; vertex < 3ul; ++vertex) {
                *target++ = *(const v9x_u32 *)&corners[vertex].sx;
                *target++ = *(const v9x_u32 *)&corners[vertex].sy;
                for (index = 2ul; index < V9X_R3D_SHADER_FLOATS; ++index) {
                    *target++ = source[vertex * V9X_R3D_SHADER_FLOATS + index];
                }
            }
            ++count;
        }
        if (count == 0ul) {
            continue;
        }
        d.vertex_count = count * 3ul;
        v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                                 slot.batch_bytes / 4ul);
        if (v9x_d3d_hsw_workload_ps11(
                &batch, V9X_D3D_HSW_GFX(slot.state_off),
                V9X_D3D_HSW_TNL_STATE_BYTES(slot), &d, &ps,
                V9X_D3D_HSW_CRUMB_GFX, done) != V9X_STATUS_OK) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
            return 0;
        }
        if (!V9X_D3D_HSW_SUBMIT(13, &slot, wait_after)) {
            v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
            return 0;
        }
    }
    v9x_present_note_submission();
    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return 1;
}

/*
 * Object-space vertices under a PS 1.x shader (draw_shader_tnl,
 * 2026-12-18): a wide vertex kernel (V9X_R3D_TNL_WIDE) writes the six
 * attributes the shader's kernel reads, where the core transformed every
 * such vertex on the CPU (Nature's water, the bump and pixel shader tests).
 * A slot of its own: the PS 1.1 state from draw_shader's, the vertex
 * stage's viewports after it at V9X_D3D_HSW_PSVS_SF_CLIP and _CC, its push
 * constants in the slot's T&L area, the vertices as draw_tnl_fvf copies
 * them and the indices after.
 */
#define V9X_D3D_HSW_PSVS_SF_CLIP 0x1700ul
#define V9X_D3D_HSW_PSVS_CC      0x1740ul

typedef char v9x_d3d_hsw_assert_psvs[
    V9X_HSW_SHADE_PS11_END <= V9X_D3D_HSW_PSVS_SF_CLIP &&
    V9X_D3D_HSW_PSVS_CC + 32ul <= V9X_HSW_SHADE_VS_END ? 1 : -1];

static int v9x_d3d_hsw_draw_shader_tnl(const V9X_R3D_DRAW *draw,
                                       const V9X_R3D_SHADER *shader,
                                       const V9X_R3D_TNL *tnl,
                                       const V9X_D3D_FVF_SOURCE *source)
{
    V9X_R3D_DRAW plain;
    V9X_D3D_HSW_STATE state;
    V9X_D3D_HSW_TEXTURE units[V9X_R3D_SHADER_STAGES];
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    struct v9x_hsw_ps11_draw ps;
    struct v9x_hsw_vs_draw vs;
    struct v9x_hsw_fvf fvf;
    const struct v9x_hsw_vs_program *program;
    DWORD started = V9X_TIME_BEGIN();
    v9x_u32 sampled;
    v9x_u32 cube = 0ul;
    v9x_u32 unbound = 0ul;
    DWORD first = 0xfffffffful;
    DWORD last = 0ul;
    DWORD stride;
    DWORD count;
    DWORD vertex_bytes;
    DWORD index_bytes;
    DWORD constants_off;
    DWORD reason;
    DWORD kernel = 0ul;
    DWORD vs_kernel = 0ul;
    DWORD index;
    DWORD unit;
    long x0;
    long y0;
    long x1;
    long y1;
    int has_alpha;
    int wait_after;
    int failed;
    volatile v9x_u16 *index_at;
    DWORD vb_gfx;
    /* Under a vertex shader (v9x_d3d_hsw_vs11_ps): its kernel, wide, and
     * the push-constant count a T&L program would give. */
    const V9X_D3D_VS11_DRAW *vs11 = v9x_d3d_hsw_vs11_ps;
    int lines = vs11 != 0 && vs11->lines != 0u;
    const struct v9x_hsw_vs11_kernel *k11 = 0;
    struct v9x_hsw_vs_program k11_program;
    struct v9x_hsw_vertex_element elements[V9X_VS11_INPUTS];
    v9x_u8 element_count = 0u;
    DWORD stream1_bytes = 0ul;

    if (draw == 0 || shader == 0 || shader->program == 0 || tnl == 0 ||
        source == 0 || tnl->indices == 0 ||
        tnl->index_count < (lines ? 2ul : 3ul) ||
        tnl->index_count % (lines ? 2ul : 3ul) != 0ul ||
        tnl->segment_count != 0ul ||
        !v9x_d3d_hsw_on_gen7() || !v9x_d3d_hsw_tnl_available() ||
        (vs11 == 0 &&
         (v9x_r3d_tnl_key_check(tnl->key) != V9X_STATUS_OK ||
          (tnl->key->flags & V9X_R3D_TNL_WIDE) == 0ul ||
          (tnl->key->flags & V9X_R3D_TNL_TWO_SIDED) != 0ul ||
          ((tnl->key->inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul &&
           source->normal == V9X_D3D_FVF_NONE))) ||
        tnl->viewport_width > 2.0f * V9X_D3D_HSW_GUARD_HALF ||
        tnl->viewport_height > 2.0f * V9X_D3D_HSW_GUARD_HALF) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 40ul;
        return -1;
    }
    stride = source->stride;
    if (stride < (vs11 != 0 ? 4ul : 12ul) ||
        stride > V9X_D3D_HSW_FVF_STRIDE_MAX ||
        (stride & 3ul) != 0ul || ((DWORD)source->vertices & 3ul) != 0ul) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 41ul;
        return -1;
    }
    if (vs11 != 0 &&
        !v9x_d3d_hsw_vs11_elements(vs11->program, stride,
                                   v9x_d3d_hsw_vs11_stride1(vs11), elements,
                                   &element_count)) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 42ul;
        return -1;
    }
    if (source->index_low != V9X_D3D_FVF_NONE) {
        first = source->index_low;
        last = source->index_high;
    } else {
        for (index = 0ul; index < tnl->index_count; ++index) {
            DWORD vertex = (DWORD)tnl->indices[index];

            if (vertex < first) {
                first = vertex;
            }
            if (vertex > last) {
                last = vertex;
            }
        }
    }
    if (first > last) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 43ul;
        return -1;
    }
    count = last - first + 1ul;
    /* Vertices in a static buffer the GPU holds: read in place. */
    vb_gfx = v9x_d3d_hsw_vb_gfx(source, first, count, stride);
    vertex_bytes = vb_gfx != 0ul
                       ? 0ul : v9x_d3d_hsw_index_lines(count * stride);
    index_bytes = v9x_d3d_hsw_index_lines(tnl->index_count * 2ul);
    stream1_bytes = v9x_d3d_hsw_vs11_stride1(vs11) != 0ul
        ? v9x_d3d_hsw_index_lines(count * vs11->stride1) : 0ul;
    if (vertex_bytes + index_bytes + stream1_bytes >
        V9X_HSW_PIPE_VERTEX_BYTES - V9X_D3D_HSW_TNL_TAIL) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 44ul;
        return -1;
    }
    if (!v9x_d3d_hsw_ready()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_NOT_READY);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 45ul;
        return -1;
    }
    plain = *draw;
    plain.texture.object = 0;
    plain.texture1.object = 0;
    plain.texcoords1 = 0;
    reason = v9x_d3d_hsw_map(&plain, &state);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 46ul;
        return -1;
    }
    sampled = shader->program->samples;
    for (index = 0ul; index < V9X_R3D_SHADER_STAGES; ++index) {
        if ((sampled & (1ul << index)) == 0ul) {
            continue;
        }
        if (shader->texture[index].object == 0) {
            unbound |= 1ul << index;
            continue;
        }
        reason = v9x_d3d_hsw_texture_unit(&shader->texture[index],
                                          &units[index], &has_alpha);
        if (reason != V9X_D3D_HSW_REFUSE_NONE || units[index].volume) {
            v9x_d3d_hsw_count_refusal(reason != V9X_D3D_HSW_REFUSE_NONE
                                          ? reason
                                          : V9X_D3D_HSW_REFUSE_TEXTURE_STATE);
            V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
            v9x_d3d_vs_decline = 47ul;
            return -1;
        }
        if (units[index].cube) {
            cube |= 1ul << index;
        }
    }
    /* The pixels the triangles may reach, as draw_tnl_fvf's. */
    x0 = v9x_d3d_hsw_floor(tnl->viewport_x);
    y0 = v9x_d3d_hsw_floor(tnl->viewport_y);
    x1 = v9x_d3d_hsw_floor(tnl->viewport_x + tnl->viewport_width) - 1l;
    y1 = v9x_d3d_hsw_floor(tnl->viewport_y + tnl->viewport_height) - 1l;
    if (state.scissor_empty || x1 < (long)state.scissor[0] ||
        y1 < (long)state.scissor[1] || x0 > (long)state.scissor[2] ||
        y0 > (long)state.scissor[3]) {
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        return 1;
    }
    if (x0 < (long)state.scissor[0]) {
        x0 = (long)state.scissor[0];
    }
    if (y0 < (long)state.scissor[1]) {
        y0 = (long)state.scissor[1];
    }
    if (x1 > (long)state.scissor[2]) {
        x1 = (long)state.scissor[2];
    }
    if (y1 > (long)state.scissor[3]) {
        y1 = (long)state.scissor[3];
    }
    if (draw->fog_enable != 0ul) {
        ++v9x_hal->d3d_diagnostics.ps11_fogged;
    }
    /* The kernel before the slot: a miss may close the open batch. */
    if (vs11 != 0) {
        struct v9x_hsw_vs11_options options;

        for (unit = 0ul; unit < 4ul; ++unit) {
            options.texture_from[unit] = vs11->texture_from[unit];
        }
        options.fog = vs11->fog;
        options.wide = 1u;
        options.reach = vs11->reach;
        options.points = 0u;
        v9x_d3d_hsw_vs11_planes(vs11, &options);
        k11 = v9x_d3d_hsw_vs11_kernel(vs11->program, vs11->id, &options,
                                      &vs_kernel);
        program = 0;
        if (k11 != 0 && k11->inputs == element_count) {
            k11_program.constant_grfs = k11->constant_grfs;
            program = &k11_program;
        } else if (k11 != 0) {
            v9x_d3d_hsw_vs11_failed[0] = 0xee01ul;
            v9x_d3d_hsw_vs11_failed[2] = ((DWORD)k11->inputs << 16) |
                                         element_count;
            ++v9x_d3d_hsw_vs11_failed[4];
        }
    } else {
        program = v9x_d3d_hsw_vs_kernel(tnl->key, 0, &vs_kernel);
    }
    if (program == 0) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 48ul;
        return -1;
    }
    if (!v9x_d3d_hsw_wait_blitter()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 49ul;
        return -1;
    }
    (void)v9x_flip_wait_done();
    wait_after = v9x_d3d_hsw_draw_waits(draw);
    /* The PS kernel before any slot too: a miss closes the open batch. */
    if (!v9x_d3d_hsw_ps11_kernel(shader, cube, unbound, &state.desc, &slot,
                                 &kernel)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 50ul;
        return 0;
    }

    v9x_d3d_hsw_draw_desc(draw, &state, &d);
    d.binding_table = V9X_HSW_SHADE_PS11_BINDING_TABLE;
    d.sampler = V9X_HSW_SHADE_PS11_SAMPLER;
    d.attributes = V9X_HSW_WIDE_ATTRIBUTES;
    d.tl_vertices = 0u;
    d.tl_uv1 = 0u;
    d.kernel = kernel;
    d.scissor = 1u;
    d.scissor_x0 = (v9x_u16)x0;
    d.scissor_y0 = (v9x_u16)y0;
    d.scissor_x1 = (v9x_u16)x1;
    d.scissor_y1 = (v9x_u16)y1;
    d.cull = v9x_d3d_hsw_cull_of(tnl->cull);
    d.vertex_count = count;
    d.index_count = tnl->index_count;
    d.strip = lines ? 2u : 0u;
    ps.constant_grfs = V9X_HSW_PS11_CONST_GRFS;
    ps.stages = (v9x_u8)V9X_R3D_SHADER_STAGES;
    ps.kill = shader->program->has_kill != 0ul ? 1u : 0u;
    ps.wide9 = 0u;
    ps.depth = shader->program->depth != 0ul ? 1u : 0u;
    ps.fetch = 0;
    vs.kernel = vs_kernel;
    vs.constant_grfs = program->constant_grfs;
    vs.provoking = (v9x_u8)tnl->provoking;
    vs.segments = 0;
    vs.segment_count = 0u;
    vs.normals = 0ul;
    vs.binding_table = 0ul;

    fvf.stride = (v9x_u16)stride;
    fvf.elements = vs11 != 0 ? elements : 0;
    fvf.element_count = element_count;
    fvf.stream1 = 0ul;
    fvf.stream1_pitch = 0u;
    fvf.clip = vs11 != 0 ? vs11->clip : (v9x_u8)0u;
    fvf.object = 1u;
    fvf.wide = 1u;
    fvf.points = 0u;
    fvf.psize = V9X_HSW_FVF_ABSENT;
    fvf.sprite = 0u;
    fvf.normal = source->normal != V9X_D3D_FVF_NONE
                     ? (v9x_u16)source->normal : V9X_HSW_FVF_ABSENT;
    fvf.diffuse = source->diffuse != V9X_D3D_FVF_NONE
                      ? (v9x_u16)source->diffuse : V9X_HSW_FVF_ABSENT;
    fvf.specular = source->specular != V9X_D3D_FVF_NONE
                       ? (v9x_u16)source->specular : V9X_HSW_FVF_ABSENT;
    for (unit = 0ul; unit < 4ul; ++unit) {
        DWORD at = unit < 2ul ? source->tex[unit] : source->tex23[unit - 2ul];
        DWORD floats = unit < 2ul ? source->tex_floats[unit]
                                  : source->tex23_floats[unit - 2ul];

        fvf.tex[unit] = at != V9X_D3D_FVF_NONE ? (v9x_u16)at
                                               : V9X_HSW_FVF_ABSENT;
        fvf.tex_floats[unit] = (v9x_u8)floats;
    }

    /*
     * Into the open batch of PS 1.x T&L draws, or opening one (2026-12-19).
     * Each such draw was a batch of its own - the whole pipeline set up,
     * then drained - and 3DMark 2001 SE's Dragothic High, whose third
     * texture now goes through the stages' own program, spent a tenth of
     * its time waiting for slots. As the fixed-function T&L draws join
     * theirs (v9x_d3d_hsw_draw_tnl_fvf): a joining draw's fragment state,
     * viewports and PS constants in a block of its own, its VS constants
     * after the last draw's unless they are the same, its vertices and
     * indices after the batch's.
     */
    {
        V9X_D3D_HSW_OPEN *o = &v9x_d3d_hsw_open;
        DWORD at = 0ul;
        DWORD room = 0ul;
        DWORD const_bytes =
            k11 != 0 && vs11 != 0
                ? v9x_d3d_hsw_vs11_bytes(k11)
                : ((DWORD)program->constant_grfs * 32ul + 63ul) & ~63ul;
        /* Each joined draw sets its own VS, read length and elements
         * (draw_append_vs_ps); every VS batch's URB entries take sixteen
         * inputs (v9x_hsw_workload). */
        int mode = stream1_bytes != 0ul || fvf.clip != 0u
                       ? V9X_D3D_HSW_JOIN_NONE
                       : v9x_d3d_hsw_join(draw, &state, &d, wait_after, &at,
                                          &room, V9X_D3D_HSW_JOIN_PS11);

        if (mode != V9X_D3D_HSW_JOIN_NONE) {
            DWORD tnl_at = mode == V9X_D3D_HSW_JOIN_OPEN ? 0ul : o->tnl_next;
            int reuse = mode == V9X_D3D_HSW_JOIN_APPEND &&
                        source->constants_serial != 0ul &&
                        source->constants_serial == o->constants_serial &&
                        o->constants_grfs == program->constant_grfs &&
                        (k11 == 0 || vs11 == 0 || k11->pull == 0u);

            if (reuse) {
                const_bytes = 0ul;
            }
            if (vertex_bytes + index_bytes <= room &&
                tnl_at + const_bytes <= V9X_D3D_HSW_VS_CONSTANT_ROOM) {
                DWORD vs_constants = o->slot.tnl_off +
                                     V9X_HSW_PIPE_TNL_NORMAL_BYTES + tnl_at;
                DWORD copied = vb_gfx != 0ul ? vb_gfx
                             : mode == V9X_D3D_HSW_JOIN_APPEND
                                   ? v9x_d3d_hsw_vcopy_find(source, first,
                                                            count, stride)
                                   : 0ul;
                DWORD vertex_room = vertex_bytes;
                V9X_D3D_HSW_PS11_LAYOUT layout;
                DWORD base = o->state_next;

                if (mode == V9X_D3D_HSW_JOIN_OPEN) {
                    layout = v9x_d3d_hsw_ps11_fixed;
                } else {
                    layout.binding_table = base + V9X_D3D_HSW_PSUB_TABLE;
                    layout.tex_surface = base + V9X_D3D_HSW_PSUB_SURFACE;
                    layout.sampler = base + V9X_D3D_HSW_PSUB_SAMPLER;
                    layout.blend = base + V9X_D3D_HSW_PSUB_BLEND;
                    layout.cc = base + V9X_D3D_HSW_PSUB_CC;
                    layout.ds = base + V9X_D3D_HSW_PSUB_DS;
                    layout.constants = base + V9X_D3D_HSW_PSUB_CONSTANTS;
                    layout.first = 0;
                }
                reason = v9x_d3d_hsw_ps11_state_at(draw, &state, units,
                                                   sampled & ~unbound,
                                                   &shader->env, &o->slot,
                                                   &layout);
                if (reason != V9X_D3D_HSW_REFUSE_NONE ||
                    !v9x_d3d_hsw_write_vs_viewports(
                        &o->slot, tnl, draw->centre_offset,
                        mode == V9X_D3D_HSW_JOIN_OPEN
                            ? V9X_D3D_HSW_PSVS_SF_CLIP
                            : base + V9X_D3D_HSW_PSUB_SF_CLIP,
                        mode == V9X_D3D_HSW_JOIN_OPEN
                            ? V9X_D3D_HSW_PSVS_CC
                            : base + V9X_D3D_HSW_PSUB_CC_VP)) {
                    /* Nothing of this draw is in the batch: what is there
                     * goes as it is. */
                    v9x_d3d_hsw_close_open();
                    v9x_d3d_hsw_count_refusal(
                        reason != V9X_D3D_HSW_REFUSE_NONE
                            ? reason : V9X_D3D_HSW_REFUSE_STATE);
                    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                    v9x_d3d_vs_decline = 51ul;
                    return 0;
                }
                if (copied != 0ul) {
                    vertex_room = 0ul;
                } else {
                    v9x_d3d_hsw_tnl_copy(v9x_d3d_hsw_reserve(at), source,
                                         first, count, stride);
                }
                index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(
                    at + vertex_room);
                v9x_d3d_hsw_put_indices(index_at, tnl->indices,
                                        tnl->index_count, index_bytes / 2ul,
                                        first);
                if (reuse) {
                    vs.constants = o->constants_gfx;
                } else {
                    v9x_d3d_hsw_vs_constants_any(program, tnl->constants, k11, vs11,
                        v9x_d3d_hsw_reserve(vs_constants));
                    vs.constants = V9X_D3D_HSW_GFX(vs_constants);
                    if (k11 != 0 && vs11 != 0) {
                        (void)v9x_d3d_hsw_vs11_pull(k11, vs11->constants,
                                                    vs_constants, &o->slot,
                                                    &vs);
                    }
                }
                d.vertices = copied != 0ul ? copied : V9X_D3D_HSW_GFX(at);
                d.indices = V9X_D3D_HSW_GFX(at + vertex_room);
                d.binding_table = layout.binding_table;
                d.sampler = layout.sampler;
                d.blend = layout.blend;
                d.cc = layout.cc;
                if (d.depth_test != 0ul) {
                    d.depth_test = layout.ds;
                }
                ps.constants = V9X_D3D_HSW_GFX(o->slot.state_off +
                                               layout.constants);
                if (mode == V9X_D3D_HSW_JOIN_OPEN) {
                    vs.sf_clip_viewport = V9X_D3D_HSW_PSVS_SF_CLIP;
                    vs.cc_viewport = V9X_D3D_HSW_PSVS_CC;
                    v9x_intel_hsw_batch_init(
                        &o->batch, v9x_d3d_hsw_reserve(o->slot.batch_off),
                        o->slot.batch_bytes / 4ul);
                    v9x_intel_hsw_fvf_source(&fvf);
                    failed = v9x_intel_hsw_draw_workload_vs_ps_open(
                                 &o->batch, V9X_D3D_HSW_GFX(o->slot.state_off),
                                 V9X_D3D_HSW_TNL_STATE_BYTES(o->slot), &d,
                                 &vs, &ps) != V9X_STATUS_OK;
                    v9x_intel_hsw_fvf_source(0);
                    if (failed) {
                        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
                        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                        v9x_d3d_vs_decline = 52ul;
                        return 0;
                    }
                    o->key = d;
                    o->state_next = V9X_D3D_HSW_SUB_FIRST;
                    o->vertex_next = 0ul;
                    o->draws = 0ul;
                    o->vs = V9X_D3D_HSW_JOIN_PS11;
                    o->open = 1;
                    ++o->gen;
                } else {
                    vs.sf_clip_viewport = base + V9X_D3D_HSW_PSUB_SF_CLIP;
                    vs.cc_viewport = base + V9X_D3D_HSW_PSUB_CC_VP;
                    v9x_intel_hsw_fvf_source(&fvf);
                    failed = v9x_intel_hsw_draw_append_vs_ps(&o->batch, &d,
                                                             &vs, &ps) !=
                             V9X_STATUS_OK;
                    v9x_intel_hsw_fvf_source(0);
                    if (failed) {
                        /* Room was checked; a batch past it is lost. */
                        o->open = 0;
                        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
                        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                        v9x_d3d_vs_decline = 53ul;
                        return 0;
                    }
                    o->state_next += V9X_D3D_HSW_PSUB_BYTES;
                }
                if (copied == 0ul) {
                    v9x_d3d_hsw_vcopy_note(source, first, count, stride,
                                           V9X_D3D_HSW_GFX(at));
                }
                o->tnl_next = tnl_at + const_bytes;
                o->constants_serial = source->constants_serial;
                o->constants_gfx = vs.constants;
                o->constants_grfs = program->constant_grfs;
                o->vertex_next += (vertex_room + index_bytes + 0x3ful) &
                                  ~0x3ful;
                ++o->draws;
                o->cc = d.cc;
                v9x_d3d_hsw_join_hold();
                v9x_present_note_submission();
                V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                return 1;
            }
            v9x_d3d_hsw_close_open();
        }
    }

    /* A batch of its own. */
    v9x_d3d_hsw_close_open();
    if (!v9x_d3d_hsw_wait_slot(&slot)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 54ul;
        return -1;
    }
    reason = v9x_d3d_hsw_ps11_state(draw, &state, units, sampled & ~unbound,
                                    &shader->env, &slot);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 55ul;
        return 0;
    }
    if (!v9x_d3d_hsw_write_vs_viewports(&slot, tnl, draw->centre_offset,
                                        V9X_D3D_HSW_PSVS_SF_CLIP,
                                        V9X_D3D_HSW_PSVS_CC)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 56ul;
        return 0;
    }
    constants_off = slot.tnl_off + V9X_HSW_PIPE_TNL_NORMAL_BYTES;
    v9x_d3d_hsw_vs_constants_any(program, tnl->constants, k11, vs11,
                        v9x_d3d_hsw_reserve(constants_off));
    if (k11 != 0 && vs11 != 0 &&
        !v9x_d3d_hsw_vs11_pull(k11, vs11->constants, constants_off, &slot,
                               &vs)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 57ul;
        return 0;
    }
    if (vb_gfx == 0ul) {
        v9x_d3d_hsw_tnl_copy(v9x_d3d_hsw_reserve(slot.vertex_off), source,
                             first, count, stride);
    }
    index_at = (volatile v9x_u16 *)v9x_d3d_hsw_reserve(slot.vertex_off +
                                                       vertex_bytes);
    v9x_d3d_hsw_put_indices(index_at, tnl->indices, tnl->index_count,
                            index_bytes / 2ul, first);
    if (stream1_bytes != 0ul) {
        v9x_d3d_hsw_vs11_copy1(vs11, source, first, count,
                               slot.vertex_off + vertex_bytes + index_bytes,
                               &fvf);
    }
    d.vertices = vb_gfx != 0ul ? vb_gfx : V9X_D3D_HSW_GFX(slot.vertex_off);
    d.indices = V9X_D3D_HSW_GFX(slot.vertex_off + vertex_bytes);
    ps.constants = V9X_D3D_HSW_GFX(slot.state_off +
                                   V9X_HSW_SHADE_PS11_CONSTANTS);
    vs.constants = V9X_D3D_HSW_GFX(constants_off);
    vs.sf_clip_viewport = V9X_D3D_HSW_PSVS_SF_CLIP;
    vs.cc_viewport = V9X_D3D_HSW_PSVS_CC;

    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                             slot.batch_bytes / 4ul);
    v9x_intel_hsw_fvf_source(&fvf);
    failed = v9x_intel_hsw_draw_workload_vs_ps(
                 &batch, V9X_D3D_HSW_GFX(slot.state_off),
                 V9X_D3D_HSW_TNL_STATE_BYTES(slot), &d, &vs, &ps,
                 V9X_D3D_HSW_CRUMB_GFX, 1ul) != V9X_STATUS_OK;
    v9x_intel_hsw_fvf_source(0);
    if (failed) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 57ul;
        return 0;
    }
    if (!V9X_D3D_HSW_SUBMIT(14, &slot, wait_after)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
        V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
        v9x_d3d_vs_decline = 58ul;
        return 0;
    }
    v9x_present_note_submission();
    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return 1;
}

/*
 * Pixel shaders 2.0 and 1.2-1.4, H4 of docs\plans\haswell-ps20-ps30-
 * pixel-shaders.md: the kernels of hsw_ps20.c (step H2-H3), drawn as the
 * PS 1.1 draws are, from the core's DirectX 9 wide vertex (48 floats: r3d.h's
 * V9X_R3D_SHADER9_FLOATS, the workload's wide9 form).
 *
 * Kernels go in the PS 1.1 cache's slots, span of them each (the note
 * above v9x_d3d_hsw_ps11_cache), built first into a scratch buffer so the
 * span is known. Their description: the serial, the samplers with no
 * texture, and for a 1.x program the cube and projected stages; fog and
 * its colour as PS 1.1's.
 */
#define V9X_D3D_HSW_PS20_TRIANGLES \
    (V9X_HSW_PIPE_VERTEX_BYTES / (3ul * V9X_HSW_WIDE9_VERTEX_BYTES))
/* A PS 3.0 kernel's pulled constants (H5e2): the last 4 KB of the slot's
 * vertex area, a V9X_HSW_PS20_PULL_WIDTH x 1 R32G32B32A32_FLOAT surface
 * of c0-c223 (a texel a constant), written each submission as its
 * vertices are; the batch invalidates the texture cache. A draw that
 * pulls takes fewer triangles. */
#define V9X_D3D_HSW_PS20_PULL_BYTES \
    ((v9x_u32)V9X_HSW_PS20_PULL_WIDTH * 16ul)
#define V9X_D3D_HSW_PS20_PULL_OFF \
    (V9X_HSW_PIPE_VERTEX_BYTES - V9X_D3D_HSW_PS20_PULL_BYTES)
#define V9X_D3D_HSW_PS20_PULL_TRIANGLES \
    (V9X_D3D_HSW_PS20_PULL_OFF / (3ul * V9X_HSW_WIDE9_VERTEX_BYTES))
#define V9X_D3D_HSW_PS20_MAX_DWORDS \
    ((V9X_INTEL_HSW_PS11_KERNEL_SLOTS * V9X_INTEL_HSW_PS11_KERNEL_SLOT - \
      128ul) / 4ul)

typedef char v9x_d3d_hsw_assert_ps20_state[
    V9X_HSW_SHADE_PS20_END <= V9X_HSW_SHADE_VS_END &&
    V9X_HSW_SHADE_PS20_CONSTANTS + V9X_HSW_PS20_CONST_DWORDS * 4ul <=
        V9X_HSW_SHADE_PS20_PULL_SURFACE &&
    V9X_HSW_SHADE_PS20_PULL_SURFACE + 32ul <= V9X_HSW_SHADE_PS20_BORDER &&
    V9X_HSW_SHADE_PS20_BORDER + 16ul * V9X_D3D_HSW_BORDER_SLOT <=
        V9X_HSW_SHADE_PS20_END &&
    V9X_HSW_SHADE_PS20_SAMPLER + 16ul * V9X_HSW_SAMPLER_BYTES <=
        V9X_HSW_SHADE_PS20_CONSTANTS &&
    V9X_D3D_HSW_PS20_TRIANGLES >= V9X_R3D_MAX_FAN_TRIANGLES &&
    V9X_D3D_HSW_PS20_PULL_TRIANGLES >= V9X_R3D_MAX_FAN_TRIANGLES &&
    V9X_HSW_SHADE_PS20_BINDING_TABLE +
            4ul * (V9X_HSW_PS20_PULL_ENTRY + 1ul) <=
        V9X_HSW_SHADE_PS20_TEX_SURFACE(0) &&
    V9X_HSW_PS20_PULL_DWORDS * 4ul <= V9X_D3D_HSW_PS20_PULL_BYTES ? 1 : -1];

static v9x_u32 v9x_d3d_hsw_ps20_words[V9X_D3D_HSW_PS20_MAX_DWORDS];

/* The i# and b# a ps_3_0 kernel was built for (H5b: its b# branches and
 * loop counts are decided at build), beside the cache entry of the same
 * index; zero for 2.0 and 1.x. */
static v9x_s32 v9x_d3d_hsw_ps20_ints[V9X_INTEL_HSW_PS11_KERNEL_SLOTS][16][4];
static v9x_u32 v9x_d3d_hsw_ps20_bools[V9X_INTEL_HSW_PS11_KERNEL_SLOTS];

static int v9x_d3d_hsw_ps20_consts_match(DWORD index,
                                         const struct v9x_hsw_ps20_desc *desc)
{
    DWORD i;
    DWORD k;

    if (v9x_d3d_hsw_ps20_bools[index] != desc->bools) {
        return 0;
    }
    for (i = 0ul; i < 16ul; ++i) {
        for (k = 0ul; k < 4ul; ++k) {
            if (v9x_d3d_hsw_ps20_ints[index][i][k] != desc->ints[i][k]) {
                return 0;
            }
        }
    }
    return 1;
}

static int v9x_d3d_hsw_ps20_matches(const V9X_D3D_HSW_PS11_ENTRY *entry,
                                    const V9X_R3D_SHADER9 *shader,
                                    const struct v9x_hsw_ps20_desc *desc)
{
    return entry->ps20 != 0u &&
           entry->serial == shader->serial &&
           entry->cube == desc->cube &&
           entry->unbound == desc->unbound &&
           entry->projected == desc->projected &&
           entry->fog == desc->fog &&
           entry->fog_rgb[0] == desc->fog_rgb[0] &&
           entry->fog_rgb[1] == desc->fog_rgb[1] &&
           entry->fog_rgb[2] == desc->fog_rgb[2] &&
           v9x_d3d_hsw_ps20_consts_match(
               (DWORD)(entry - v9x_d3d_hsw_ps11_cache), desc);
}

/* The kernel for the shader under desc, built on a miss; its offset from
 * the draw slot's state base in *kernel, and whether it kills and writes
 * depth, and whether it pulls constants (H5e2). 0 when it cannot be
 * built or is larger than the cache. */
static int v9x_d3d_hsw_ps20_kernel(const V9X_R3D_SHADER9 *shader,
                                   const struct v9x_hsw_ps20_desc *desc,
                                   const struct v9x_hsw_pipe_slot *slot,
                                   DWORD *kernel, v9x_u8 *kill,
                                   v9x_u8 *depth, v9x_u8 *pulled)
{
    volatile DWORD *status = v9x_d3d_hsw_status();
    V9X_D3D_HSW_PS11_ENTRY *entry;
    struct v9x_hsw_ps20_info info;
    DWORD started = V9X_TIME_BEGIN();
    DWORD index;
    DWORD span;
    DWORD tag;
    DWORD k;
    v9x_u32 used = 0ul;
    v9x_u32 *to;

    (void)slot;
    for (index = 0ul; index < V9X_INTEL_HSW_PS11_KERNEL_SLOTS; ++index) {
        entry = &v9x_d3d_hsw_ps11_cache[index];
        if (entry->tag != 0ul && v9x_d3d_hsw_ps20_matches(entry, shader,
                                                          desc) &&
            status[V9X_D3D_HSW_PS11_TAG_DWORD + index] == entry->tag) {
            *kernel = V9X_INTEL_HSW_PS11_KERNEL_OFF +
                      index * V9X_INTEL_HSW_PS11_KERNEL_SLOT;
            *kill = entry->kill;
            *depth = entry->depth;
            *pulled = entry->pulled;
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 1;
        }
    }

    /* A miss: built aside, so its slots are known, then copied into them
     * once nothing still running can be executing them. */
    if (v9x_intel_hsw_ps20_build(v9x_d3d_hsw_ps20_words,
                                 V9X_D3D_HSW_PS20_MAX_DWORDS, shader->program,
                                 desc, &used, &info) != V9X_STATUS_OK) {
        ++v9x_hal->d3d_diagnostics.ps11_kernels_refused;
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    span = (4ul * used + 128ul + V9X_INTEL_HSW_PS11_KERNEL_SLOT - 1ul) /
           V9X_INTEL_HSW_PS11_KERNEL_SLOT;
    index = v9x_d3d_hsw_ps11_victim % V9X_INTEL_HSW_PS11_KERNEL_SLOTS;
    if (index + span > V9X_INTEL_HSW_PS11_KERNEL_SLOTS) {
        index = 0ul;
    }
    v9x_d3d_hsw_ps11_victim = index + span;
    /* A shared batch still open may run the words about to change. */
    v9x_d3d_hsw_close_open();
    if (v9x_intel_hsw_pipe_idle(v9x_d3d_hsw_sent(status),
                                status[V9X_INTEL_HSW_STATUS_RCS_DONE]) !=
            V9X_TRUE &&
        !v9x_d3d_hsw_wait_rcs_why(4ul)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    v9x_d3d_hsw_ps_claim(status, index, span);
    to = v9x_d3d_hsw_reserve(V9X_INTEL_HSW_PS11_KERNEL_OFF +
                             index * V9X_INTEL_HSW_PS11_KERNEL_SLOT);
    for (k = 0ul; k < used; ++k) {
        to[k] = v9x_d3d_hsw_ps20_words[k];
    }
    ++v9x_hal->d3d_diagnostics.ps11_kernels_built;
    tag = status[V9X_D3D_HSW_PS11_COUNTER_DWORD] + 1ul;
    if (tag == 0ul) {
        tag = 1ul;
    }
    status[V9X_D3D_HSW_PS11_COUNTER_DWORD] = tag;
    entry = &v9x_d3d_hsw_ps11_cache[index];
    entry->serial = shader->serial;
    entry->cube = desc->cube;
    entry->unbound = desc->unbound;
    entry->projected = desc->projected;
    entry->fog = desc->fog;
    for (k = 0ul; k < 3ul; ++k) {
        entry->fog_rgb[k] = desc->fog_rgb[k];
    }
    entry->ps20 = 1u;
    entry->span = (v9x_u8)span;
    entry->kill = info.kill != 0ul ? 1u : 0u;
    entry->depth = info.depth != 0ul ? 1u : 0u;
    entry->pulled = info.pulled != 0ul ? 1u : 0u;
    v9x_d3d_hsw_ps20_bools[index] = desc->bools;
    for (k = 0ul; k < 16ul; ++k) {
        DWORD c;

        for (c = 0ul; c < 4ul; ++c) {
            v9x_d3d_hsw_ps20_ints[index][k][c] = desc->ints[k][c];
        }
    }
    entry->tag = tag;
    status[V9X_D3D_HSW_PS11_TAG_DWORD + index] = tag;
    *kernel = V9X_INTEL_HSW_PS11_KERNEL_OFF +
              index * V9X_INTEL_HSW_PS11_KERNEL_SLOT;
    *kill = entry->kill;
    *depth = entry->depth;
    *pulled = entry->pulled;
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return 1;
}

/*
 * A PS 2.0 draw's state in its slot: the target's surface, the
 * seventeen-entry binding table (entry 1 + s sampler s's texture, the
 * target's for one the program does not sample), the samplers' surfaces
 * and sampler states, the zeroed border colour, blend, CC and depth state
 * at the fixed-function draw's offsets, and the push block.
 */
typedef struct v9x_d3d_hsw_ps20_layout {
    DWORD table;
    DWORD surface;          /* sampler s's at + 0x20 s */
    DWORD sampler;
    DWORD border;
    DWORD blend;
    DWORD cc;
    DWORD ds;
    DWORD constants;
    int first;              /* the batch's first draw: the target too */
} V9X_D3D_HSW_PS20_LAYOUT;

static const V9X_D3D_HSW_PS20_LAYOUT v9x_d3d_hsw_ps20_fixed = {
    V9X_HSW_SHADE_PS20_BINDING_TABLE, V9X_HSW_SHADE_PS20_TEX_SURFACE(0),
    V9X_HSW_SHADE_PS20_SAMPLER, V9X_HSW_SHADE_PS20_BORDER,
    V9X_HSW_SHADE_BLEND_ALPHA_TEST, V9X_HSW_SHADE_CC, V9X_D3D_HSW_DS_OFF,
    V9X_HSW_SHADE_PS20_CONSTANTS, 1
};

/* The same at a joining draw's block (V9X_D3D_HSW_P9SUB_*). */
static void v9x_d3d_hsw_ps20_block(DWORD base, V9X_D3D_HSW_PS20_LAYOUT *at)
{
    at->table = base + V9X_D3D_HSW_P9SUB_TABLE;
    at->surface = base + V9X_D3D_HSW_P9SUB_SURFACE;
    at->sampler = base + V9X_D3D_HSW_P9SUB_SAMPLER;
    at->border = base + V9X_D3D_HSW_P9SUB_BORDER;
    at->blend = base + V9X_D3D_HSW_P9SUB_BLEND;
    at->cc = base + V9X_D3D_HSW_P9SUB_CC;
    at->ds = base + V9X_D3D_HSW_P9SUB_DS;
    at->constants = base + V9X_D3D_HSW_P9SUB_CONSTANTS;
    at->first = 0;
}

static DWORD v9x_d3d_hsw_ps20_state_at(const V9X_R3D_DRAW *draw,
                                       const V9X_D3D_HSW_STATE *state,
                                       const V9X_D3D_HSW_TEXTURE *units,
                                       v9x_u32 sampled,
                                       const V9X_R3D_SHADER9 *shader,
                                       const V9X_SM_STAGES *stages,
                                       const struct v9x_hsw_pipe_slot *slot,
                                       const V9X_D3D_HSW_PS20_LAYOUT *at)
{
    v9x_u32 *image = v9x_d3d_hsw_reserve(slot->state_off);
    v9x_u32 *table = image + at->table / 4ul;
    DWORD index;

    if (at->first &&
        v9x_d3d_hsw_target_surface(image + V9X_HSW_DRAW_RT_SURFACE(0) / 4ul,
                                   draw, state->target_format) !=
        V9X_STATUS_OK) {
        return V9X_D3D_HSW_REFUSE_TARGET_STATE;
    }
    table[0] = V9X_HSW_DRAW_RT_SURFACE(0);
    for (index = 0ul; at->first && index < V9X_D3D_HSW_BORDER_BYTES / 4ul;
         ++index) {
        image[V9X_HSW_SHADE_BORDER_COLOR / 4ul + index] = 0ul;
    }
    for (index = 0ul; index < V9X_HSW_PS20_SAMPLERS; ++index) {
        const V9X_D3D_HSW_TEXTURE *texture = &units[index];
        v9x_u32 *surface =
            image + (at->surface + 0x20ul * index) / 4ul;
        struct v9x_hsw_sampler sampler;

        table[1ul + index] = V9X_HSW_DRAW_RT_SURFACE(0);
        if ((sampled & (1ul << index)) == 0ul) {
            continue;
        }
        /* Sampler s's own border colour (H5f3). */
        sampler = texture->sampler;
        sampler.border_color_pointer = v9x_d3d_hsw_write_border(
            image, at->border, index, texture->border);
        if ((texture->volume
                 ? v9x_intel_hsw_surface_3d(surface, texture->format,
                                            texture->address, texture->width,
                                            texture->height, texture->depth,
                                            texture->pitch, texture->levels)
                 : texture->cube
                 ? v9x_d3d_hsw_surface_cube(surface, texture->format,
                                            texture->address, texture->width,
                                            texture->pitch, texture->levels)
                 : v9x_d3d_hsw_surface(surface, texture->format,
                                       texture->address, texture->width,
                                       texture->height, texture->pitch)) !=
                V9X_STATUS_OK ||
            (!texture->cube && !texture->volume && texture->levels > 1u &&
             v9x_d3d_hsw_surface_levels(surface, texture->levels) !=
                 V9X_STATUS_OK) ||
            v9x_d3d_hsw_sampler_state(
                image + (at->sampler + index * V9X_HSW_SAMPLER_BYTES) / 4ul,
                &sampler) != V9X_STATUS_OK) {
            v9x_d3d_hsw_note_texture(texture, index, 1ul);
            return V9X_D3D_HSW_REFUSE_TEXTURE_STATE;
        }
        table[1ul + index] = at->surface + 0x20ul * index;
    }
    if (v9x_intel_hsw_blend(image + at->blend / 4ul,
                            &state->blend) != V9X_STATUS_OK ||
        v9x_intel_hsw_cc_state(image + at->cc / 4ul,
                               state->alpha_ref,
                               state->blend_constant) != V9X_STATUS_OK ||
        (state->depth &&
         !v9x_d3d_hsw_write_ds(image, at->ds, at->cc, state))) {
        return V9X_D3D_HSW_REFUSE_COLOUR_STATE;
    }
    v9x_intel_hsw_ps20_constants(shader->program, shader->constants, stages,
                                 image + at->constants / 4ul);
    /* The pull entry reads nothing until a kernel that pulls binds it. */
    table[V9X_HSW_PS20_PULL_ENTRY] = V9X_HSW_DRAW_RT_SURFACE(0);
    return V9X_D3D_HSW_REFUSE_NONE;
}

static DWORD v9x_d3d_hsw_ps20_state(const V9X_R3D_DRAW *draw,
                                    const V9X_D3D_HSW_STATE *state,
                                    const V9X_D3D_HSW_TEXTURE *units,
                                    v9x_u32 sampled,
                                    const V9X_R3D_SHADER9 *shader,
                                    const V9X_SM_STAGES *stages,
                                    const struct v9x_hsw_pipe_slot *slot)
{
    return v9x_d3d_hsw_ps20_state_at(draw, state, units, sampled, shader,
                                     stages, slot, &v9x_d3d_hsw_ps20_fixed);
}

/* A kernel that pulls constants (H5e2): c0-c223 into the slot's pull
 * area and the pull entry bound to it. 0 when the surface is refused. */
static int v9x_d3d_hsw_ps20_pull(const V9X_R3D_SHADER9 *shader,
                                 const struct v9x_hsw_pipe_slot *slot)
{
    v9x_u32 *image = v9x_d3d_hsw_reserve(slot->state_off);

    if (v9x_d3d_hsw_surface(image + V9X_HSW_SHADE_PS20_PULL_SURFACE / 4ul,
                            V9X_HSW_FMT_R32G32B32A32_FLOAT,
                            V9X_D3D_HSW_GFX(slot->vertex_off +
                                            V9X_D3D_HSW_PS20_PULL_OFF),
                            (v9x_u16)V9X_HSW_PS20_PULL_WIDTH, 1u,
                            V9X_D3D_HSW_PS20_PULL_BYTES) != V9X_STATUS_OK) {
        return 0;
    }
    v9x_intel_hsw_ps20_pulled(shader->program, shader->constants,
                              v9x_d3d_hsw_reserve(slot->vertex_off +
                                                  V9X_D3D_HSW_PS20_PULL_OFF));
    image[V9X_HSW_SHADE_PS20_BINDING_TABLE / 4ul + V9X_HSW_PS20_PULL_ENTRY] =
        V9X_HSW_SHADE_PS20_PULL_SURFACE;
    return 1;
}

/* As v9x_d3d_hsw_ps11_clip, for the 48-float vertex. */
static float v9x_d3d_hsw_ps20_moved[3u * V9X_R3D_SHADER9_FLOATS];
static float v9x_d3d_hsw_ps20_scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                                      V9X_R3D_SHADER9_FLOATS];
static float v9x_d3d_hsw_ps20_clipped[V9X_R3D_CLIP_MAX_VERTICES *
                                      V9X_R3D_SHADER9_FLOATS];

static DWORD v9x_d3d_hsw_ps20_clip(const float *triangle, float centre,
                                   float width, float height,
                                   v9x_u32 **target)
{
    V9X_R3D_RECT rect;
    const v9x_u32 *source;
    DWORD index;
    int corners;
    int fan;
    int pick;

    for (index = 0ul; index < 3ul * V9X_R3D_SHADER9_FLOATS; ++index) {
        v9x_d3d_hsw_ps20_moved[index] = triangle[index];
    }
    for (index = 0ul; index < 3ul; ++index) {
        v9x_d3d_hsw_ps20_moved[index * V9X_R3D_SHADER9_FLOATS] += centre;
        v9x_d3d_hsw_ps20_moved[index * V9X_R3D_SHADER9_FLOATS + 1ul] +=
            centre;
    }
    rect.left = 0.0f;
    rect.top = 0.0f;
    rect.right = width;
    rect.bottom = height;
    corners = v9x_r3d_clip_wide_floats(v9x_d3d_hsw_ps20_moved,
                                       V9X_R3D_SHADER9_FLOATS, &rect,
                                       v9x_d3d_hsw_ps20_scratch,
                                       v9x_d3d_hsw_ps20_clipped);
    if (corners < 0) {
        ++v9x_hal->d3d_diagnostics.ps11_triangles_dropped;
        return 0ul;
    }
    for (fan = 1; fan + 1 < corners; ++fan) {
        for (pick = 0; pick < 3; ++pick) {
            source = (const v9x_u32 *)(v9x_d3d_hsw_ps20_clipped +
                (DWORD)(pick == 0 ? 0 : fan + pick - 1) *
                    V9X_R3D_SHADER9_FLOATS);
            for (index = 0ul; index < V9X_R3D_SHADER9_FLOATS; ++index) {
                *(*target)++ = source[index];
            }
        }
    }
    return corners > 2 ? (DWORD)(corners - 2) : 0ul;
}

/* Each sampler's texture, for the 2.0 draw; static, as the clip's
 * scratch is (HAL callbacks run on small stacks). */
static V9X_D3D_HSW_TEXTURE v9x_d3d_hsw_ps20_units[V9X_HSW_PS20_SAMPLERS];

/*
 * What a kernel for this shader is built from, and its samplers' textures
 * (2026-12-21: out of the draw below, which the vertex stage's shares):
 * the description, the 1.x stages' environment, and a bit a sampler the
 * program sends to. REFUSE_NONE, or why not.
 */
static DWORD v9x_d3d_hsw_ps20_describe(const V9X_R3D_SHADER9 *shader,
                                       const V9X_D3D_HSW_STATE *state,
                                       V9X_D3D_HSW_TEXTURE *units,
                                       struct v9x_hsw_ps20_desc *desc,
                                       V9X_SM_STAGES *stages,
                                       v9x_u32 *sampled_out)
{
    v9x_u32 sampled;
    DWORD reason;
    DWORD index;
    int has_alpha;

    /* The kernel's description: the samplers it sends to that have no
     * texture, the 1.x stages that are cubes, fog as PS 1.1's. */
    desc->const_grf = V9X_D3D_HSW_PS11_CONST_GRF;
    desc->setup_grf = (v9x_u8)(V9X_D3D_HSW_PS11_CONST_GRF +
                              V9X_HSW_PS20_CONST_GRFS);
    desc->unbound = 0ul;
    desc->cube = 0ul;
    desc->projected = shader->program->major == 1ul ? shader->projected : 0ul;
    desc->max1x = V9X_D3D_CAPS9_PS1X_MAX;
    /* ps_3_0's i# and b# (H5b): the kernel is built for them. The record
     * carries the application's, before the shader's defi and defb, which
     * the build applies; 2.0 and 1.x read none. */
    desc->bools = 0ul;
    for (index = 0ul; index < 16ul; ++index) {
        DWORD c;

        for (c = 0ul; c < 4ul; ++c) {
            desc->ints[index][c] = shader->program->major == 3ul &&
                                          shader->ints != 0
                                      ? shader->ints[index][c] : 0l;
        }
        if (shader->program->major == 3ul && shader->bools != 0 &&
            shader->bools[index] != 0ul) {
            desc->bools |= 1ul << index;
        }
    }
    desc->fog = state->desc.fog;
    for (index = 0ul; index < 3ul; ++index) {
        desc->fog_rgb[index] = state->desc.fog_rgb[index];
    }
    *sampled_out = sampled = v9x_intel_hsw_ps20_samplers(shader->program);
    for (index = 0ul; index < V9X_HSW_PS20_SAMPLERS; ++index) {
        if ((sampled & (1ul << index)) == 0ul) {
            continue;
        }
        if (shader->texture[index].object == 0) {
            desc->unbound |= 1ul << index;
            continue;
        }
        reason = v9x_d3d_hsw_texture_unit(&shader->texture[index],
                                          &units[index], &has_alpha);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            return reason;
        }
        if (units[index].cube) {
            desc->cube |= 1ul << index;
        }
        /* 1.x lookups are a 2D or cube's: no volume (H5f5, as on the
         * Oland). */
        if (units[index].volume && shader->program->major == 1ul) {
            return V9X_D3D_HSW_REFUSE_TEXTURE_STATE;
        }
    }
    /* A 2.0 program's dcl names each sampler's type; the bound texture
     * must be that type: a cube where it says cube, a volume where it says
     * volume (H5f5), 2D where it says 2D. */
    if (shader->program->major != 1ul) {
        for (index = 0ul; index < shader->program->count; ++index) {
            const V9X_SM_INST *inst = &shader->program->inst[index];
            DWORD s = inst->dst.index;

            if (inst->op != V9X_SM_OP_DCL ||
                inst->dst.file != V9X_SM_FILE_SAMPLER ||
                s >= V9X_HSW_PS20_SAMPLERS ||
                (sampled & ~desc->unbound & (1ul << s)) == 0ul) {
                continue;
            }
            if ((inst->imm[2] == 4ul) != (units[s].volume != 0u) ||
                (inst->imm[2] == 3ul) != (units[s].cube != 0u)) {
                /* For vs-state3: the sampler, its dcl type, and the bound
                 * texture's (cube 1, volume 2), as the texture flags. */
                v9x_hal->d3d_diagnostics.mga_texture_refused_last_flags =
                    0x80000ul | (s << 12) | (inst->imm[2] << 4) |
                    (units[s].cube ? 1ul : 0ul) |
                    (units[s].volume ? 2ul : 0ul);
                v9x_hal->d3d_diagnostics.mga_texture_refused_last_bits =
                    (DWORD)units[s].format;
                v9x_hal->d3d_diagnostics.mga_texture_refused_last_size =
                    ((DWORD)units[s].width << 16) | (DWORD)units[s].height;
                return V9X_D3D_HSW_REFUSE_TEXTURE_STATE;
            }
        }
        desc->cube = 0ul;
    }
    for (index = 0ul; index < 8ul; ++index) {
        DWORD c;

        for (c = 0ul; c < 4ul; ++c) {
            stages->bump[index][c] = shader->bump[index][c];
        }
        stages->luminance[index][0] = shader->luminance[index][0];
        stages->luminance[index][1] = shader->luminance[index][1];
    }
    stages->projected = desc->projected;
    stages->cube = desc->cube;
    return V9X_D3D_HSW_REFUSE_NONE;
}

/* A PS 2.0 table draw ready for a slot: what v9x_d3d_hsw_ps20_prepare
 * maps, _wait completes and _bind reads. */
typedef struct v9x_d3d_hsw_ps20_draw {
    V9X_D3D_HSW_STATE state;
    struct v9x_hsw_ps20_desc desc;
    V9X_SM_STAGES stages;
    v9x_u32 sampled;
    struct v9x_hsw_draw d;
    struct v9x_hsw_ps11_draw ps;
    int wait_after;
    /* The bound kernel pulls constants: the last 4 KB of the slot's vertex
     * area is theirs. */
    v9x_u8 pulled;
} V9X_D3D_HSW_PS20_DRAW;

/*
 * What a draw under a 2.0 table program needs whichever way its vertices
 * come, nothing written yet: the fixed-function state mapped with no
 * texture of its own; each sampler the kernel sends to as a texture unit, a
 * cube where its texture is one (a 2.0 program's dcl must agree; a 1.x
 * stage is a cube by its texture), one with no texture read as (0, 0, 0,
 * 1). A V9X_D3D_HSW_REFUSE_* reason, uncounted, or NONE; with
 * state.scissor_empty set there is nothing to draw and the rest is not
 * filled in.
 */
static DWORD v9x_d3d_hsw_ps20_prepare(const V9X_R3D_DRAW *draw,
                                      const V9X_R3D_SHADER9 *shader,
                                      V9X_D3D_HSW_PS20_DRAW *p)
{
    V9X_R3D_DRAW plain;
    V9X_D3D_HSW_TEXTURE *units = v9x_d3d_hsw_ps20_units;
    DWORD reason;

    if (!v9x_d3d_hsw_ready()) {
        return V9X_D3D_HSW_REFUSE_NOT_READY;
    }
    plain = *draw;
    plain.texture.object = 0;
    plain.texture1.object = 0;
    plain.texcoords1 = 0;
    reason = v9x_d3d_hsw_map(&plain, &p->state);
    if (reason != V9X_D3D_HSW_REFUSE_NONE || p->state.scissor_empty) {
        return reason;
    }

    /* The kernel's description and its samplers' textures, as the
     * vertex stage's draws take them too. */
    return v9x_d3d_hsw_ps20_describe(shader, &p->state, units, &p->desc,
                                     &p->stages, &p->sampled);
}

/* The blitter and the last flip waited for, and the packets' description
 * filled in but for the kernel, the vertices and the constants. 0 when the
 * blitter does not finish. */
static int v9x_d3d_hsw_ps20_wait(const V9X_R3D_DRAW *draw,
                                 V9X_D3D_HSW_PS20_DRAW *p)
{
    if (!v9x_d3d_hsw_wait_blitter()) {
        return 0;
    }
    {
        int waited = v9x_flip_wait_done();

        if (waited != V9X_FLIP_WAIT_NONE) {
            ++v9x_hal->d3d_diagnostics.draws_flip_waited;
            if (waited == V9X_FLIP_WAIT_TIMEOUT) {
                ++v9x_hal->d3d_diagnostics.draws_flip_wait_timeouts;
            }
        }
    }
    p->wait_after = v9x_d3d_hsw_draw_waits(draw);

    v9x_d3d_hsw_draw_desc(draw, &p->state, &p->d);
    p->d.binding_table = V9X_HSW_SHADE_PS20_BINDING_TABLE;
    p->d.sampler = V9X_HSW_SHADE_PS20_SAMPLER;
    p->d.attributes = V9X_HSW_WIDE9_ATTRIBUTES;
    p->d.tl_vertices = 0u;
    p->d.tl_uv1 = 0u;
    p->ps.fetch = 0;
    p->ps.constant_grfs = V9X_HSW_PS20_CONST_GRFS;
    p->ps.stages = (v9x_u8)V9X_HSW_PS20_SAMPLERS;
    p->ps.wide9 = 1u;
    return 1;
}

/* The draw's state, kernel and constants into a slot that is free, and
 * where they are into the packets' description. A kernel writing oDepth
 * (texdepth, texm3x2depth too) sets the WM's computed depth mode
 * (V9X_HSW_WM_COMPUTED_DEPTH). */
static DWORD v9x_d3d_hsw_ps20_bind(const V9X_R3D_DRAW *draw,
                                   const V9X_R3D_SHADER9 *shader,
                                   const struct v9x_hsw_pipe_slot *slot,
                                   V9X_D3D_HSW_PS20_DRAW *p)
{
    DWORD kernel = 0ul;
    DWORD reason = v9x_d3d_hsw_ps20_state(draw, &p->state,
                                          v9x_d3d_hsw_ps20_units,
                                          p->sampled & ~p->desc.unbound,
                                          shader, &p->stages, slot);

    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        return reason;
    }
    if (!v9x_d3d_hsw_ps20_kernel(shader, &p->desc, slot, &kernel,
                                 &p->ps.kill, &p->ps.depth, &p->pulled) ||
        (p->pulled && !v9x_d3d_hsw_ps20_pull(shader, slot))) {
        return V9X_D3D_HSW_REFUSE_STATE;
    }
    p->d.kernel = kernel;
    p->ps.constants = V9X_D3D_HSW_GFX(slot->state_off +
                                      V9X_HSW_SHADE_PS20_CONSTANTS);
    return V9X_D3D_HSW_REFUSE_NONE;
}

/* The slot's batch for the prepared draw, submitted; reports is the
 * breadcrumb's value. */
static DWORD v9x_d3d_hsw_ps20_submit(const struct v9x_hsw_pipe_slot *slot,
                                     const V9X_D3D_HSW_PS20_DRAW *p,
                                     DWORD reports)
{
    struct v9x_hsw_batch batch;

    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot->batch_off),
                             slot->batch_bytes / 4ul);
    if (v9x_d3d_hsw_workload_ps11(
            &batch, V9X_D3D_HSW_GFX(slot->state_off),
            V9X_D3D_HSW_TNL_STATE_BYTES(*slot), &p->d, &p->ps,
            V9X_D3D_HSW_CRUMB_GFX, reports) != V9X_STATUS_OK) {
        return V9X_D3D_HSW_REFUSE_WORKLOAD;
    }
    return v9x_d3d_hsw_submit(slot, p->wait_after)
               ? V9X_D3D_HSW_REFUSE_NONE : V9X_D3D_HSW_REFUSE_SUBMIT;
}

/*
 * The draw from the core's wide vertices, as v9x_d3d_hsw_draw_shader's:
 * pieces of whole triangles, a slot at a time.
 */
static int v9x_d3d_hsw_draw_shader9(const V9X_R3D_DRAW *draw,
                                    const V9X_R3D_SHADER9 *shader,
                                    const float *vertices,
                                    DWORD triangle_count)
{
    V9X_D3D_HSW_PS20_DRAW p;
    struct v9x_hsw_pipe_slot slot;
    V9X_R3D_VERTEX corners[3];
    DWORD started = V9X_TIME_BEGIN();
    DWORD reason;
    DWORD done = 0ul;
    DWORD count;
    DWORD index;
    DWORD vertex;
    float centre;
    const v9x_u32 *source;
    DWORD limit;
    v9x_u32 *target;

    if (draw == 0 || shader == 0 || shader->program == 0 ||
        shader->constants == 0 || vertices == 0 || triangle_count == 0ul) {
        return 0;
    }
    reason = v9x_d3d_hsw_ps20_prepare(draw, shader, &p);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        return 0;
    }
    if (p.state.scissor_empty) {
        return 1;
    }
    if (draw->fog_enable != 0ul) {
        ++v9x_hal->d3d_diagnostics.ps11_fogged;
    }
    if (!v9x_d3d_hsw_ps20_wait(draw, &p)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        return 0;
    }
    centre = draw->centre_offset;

    while (done < triangle_count) {
        if (!v9x_d3d_hsw_wait_slot(&slot)) {
            v9x_d3d_hsw_count_refusal(done == 0ul ?
                                      V9X_D3D_HSW_REFUSE_IDLE :
                                      V9X_D3D_HSW_REFUSE_PIECE);
            return 0;
        }
        reason = v9x_d3d_hsw_ps20_bind(draw, shader, &slot, &p);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return 0;
        }
        limit = p.pulled ? V9X_D3D_HSW_PS20_PULL_TRIANGLES
                         : V9X_D3D_HSW_PS20_TRIANGLES;
        p.d.vertices = V9X_D3D_HSW_GFX(slot.vertex_off);

        target = v9x_d3d_hsw_reserve(slot.vertex_off);
        count = 0ul;
        while (done < triangle_count &&
               count + V9X_R3D_MAX_FAN_TRIANGLES <= limit) {
            const float *triangle =
                vertices + done * 3ul * V9X_R3D_SHADER9_FLOATS;
            int kind;

            for (vertex = 0ul; vertex < 3ul; ++vertex) {
                corners[vertex].sx =
                    triangle[vertex * V9X_R3D_SHADER9_FLOATS] + centre;
                corners[vertex].sy =
                    triangle[vertex * V9X_R3D_SHADER9_FLOATS + 1ul] + centre;
            }
            ++done;
            kind = v9x_d3d_hsw_guard(corners);
            if (kind == V9X_D3D_HSW_GUARD_CLIP) {
                count += v9x_d3d_hsw_ps20_clip(triangle, centre,
                                               (float)draw->target.width,
                                               (float)draw->target.height,
                                               &target);
                continue;
            }
            if (kind != V9X_D3D_HSW_GUARD_DRAW) {
                ++v9x_hal->d3d_diagnostics.ps11_triangles_dropped;
                continue;
            }
            source = (const v9x_u32 *)triangle;
            for (vertex = 0ul; vertex < 3ul; ++vertex) {
                *target++ = *(const v9x_u32 *)&corners[vertex].sx;
                *target++ = *(const v9x_u32 *)&corners[vertex].sy;
                for (index = 2ul; index < V9X_R3D_SHADER9_FLOATS; ++index) {
                    *target++ =
                        source[vertex * V9X_R3D_SHADER9_FLOATS + index];
                }
            }
            ++count;
        }
        if (count == 0ul) {
            continue;
        }
        p.d.vertex_count = count * 3ul;
        reason = v9x_d3d_hsw_ps20_submit(&slot, &p, done);
        if (reason != V9X_D3D_HSW_REFUSE_NONE) {
            v9x_d3d_hsw_count_refusal(reason);
            return 0;
        }
    }
    v9x_present_note_submission();
    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return 1;
}

/* v9x_d3d_hsw_draw_shader9_fetch's refusals, which the core counts by
 * number (V9X_D3D_FETCH_ENGINE_WHYS; -9 is V9X_D3D_FETCH_TOO_LARGE). */
#define V9X_D3D_HSW_FETCH_ARGUMENT  (-1)
#define V9X_D3D_HSW_FETCH_STRIDE    (-2)
#define V9X_D3D_HSW_FETCH_PRIMITIVE (-3)
#define V9X_D3D_HSW_FETCH_LAYOUT    (-4)
#define V9X_D3D_HSW_FETCH_STATE     (-5)
#define V9X_D3D_HSW_FETCH_WAIT      (-6)
#define V9X_D3D_HSW_FETCH_CUT       (-7) /* a cut that came out wrong */
#define V9X_D3D_HSW_FETCH_FINITE    (-8) /* a position not finite     */

/*
 * The draw from the vertices as the runtime left them (docs\plans\
 * haswell-dx9-vertices-in-place.md): copied once, looked at on the way,
 * and read by the vertex fetch through elements that make the wide vertex
 * of them; one indexed 3DPRIMITIVE, a vertex shared by its triangles
 * fetched once. They go in the slot's half of the engine arena or, with no
 * arena, in the slot's own 28 KB less the pulled constants' 4 KB, where the
 * core halves a larger mesh until its pieces fit. Triangles that leave the
 * depth range or the guard band are cut into new vertices after the copy
 * (d3d_cut.h), the draw then a list. A negative reason, nothing submitted,
 * for what the CPU path must draw: a position not finite, say.
 */
static int v9x_d3d_hsw_draw_shader9_fetch(const V9X_R3D_DRAW *draw,
                                          const V9X_R3D_SHADER9 *shader,
                                          const V9X_D3D_FETCH9 *fetch)
{
    struct v9x_hsw_fetch layout;
    V9X_D3D_HSW_PS20_DRAW p;
    struct v9x_hsw_pipe_slot slot;
    V9X_D3D_CUT cut;
    DWORD started = V9X_TIME_BEGIN();
    DWORD vertex_count;
    DWORD index_count;
    DWORD inside;
    DWORD crossing;
    DWORD added;
    DWORD stride;
    DWORD corners;
    DWORD indices_at;
    DWORD needed;
    DWORD bytes;
    DWORD offset;
    DWORD reason;
    v9x_u32 *to;
    v9x_u32 gfx;
    v9x_u16 copied;
    int arena;

    if (draw == 0 || shader == 0 || shader->program == 0 ||
        shader->constants == 0 || fetch == 0 || fetch->resident != 0ul ||
        fetch->vertices == 0 || fetch->vertex_count == 0ul ||
        (fetch->index_count != 0ul && fetch->indices == 0) ||
        v9x_hal == 0) {
        return V9X_D3D_HSW_FETCH_ARGUMENT;
    }
    stride = fetch->plan.stride;
    if (stride < 16ul || stride > 0x7fful || (stride & 3ul) != 0ul) {
        return V9X_D3D_HSW_FETCH_STRIDE;
    }
    /* The setup removes clockwise triangles by calling the others the
     * front (v9x_d3d_hsw_cull_of), which vFace and a two-sided stencil
     * would then read the wrong way round: the core culls those. */
    if (fetch->cull == V9X_R3D_CULL_CW &&
        (shader->program->major == 3ul ||
         draw->stencil.two_sided != 0ul)) {
        return V9X_D3D_HSW_FETCH_STATE;
    }
    corners = fetch->index_count != 0ul ? fetch->index_count
                                        : fetch->vertex_count;
    if (corners < 3ul) {
        return V9X_D3D_HSW_FETCH_PRIMITIVE;
    }
    if (fetch->primitive == V9X_D3DPT_TRIANGLELIST) {
        if (corners % 3ul != 0ul) {
            return V9X_D3D_HSW_FETCH_PRIMITIVE;
        }
        layout.topology = V9X_HSW_PRIM_TRILIST;
    } else if (fetch->primitive == V9X_D3DPT_TRIANGLESTRIP) {
        layout.topology = V9X_HSW_PRIM_TRISTRIP;
    } else if (fetch->primitive == V9X_D3DPT_TRIANGLEFAN) {
        layout.topology = V9X_HSW_PRIM_TRIFAN;
    } else {
        return V9X_D3D_HSW_FETCH_PRIMITIVE;
    }
    layout.stride = (v9x_u16)stride;
    if (!v9x_intel_hsw_fetch_elements(fetch->plan.loaded, fetch->plan.offset,
                                      fetch->plan.type, layout.elements)) {
        return V9X_D3D_HSW_FETCH_LAYOUT;
    }

    /* The indices begin a cache line, and end in one. Asked of slot 0: the
     * slots' rooms are the same size. */
    indices_at = (fetch->vertex_count * stride + 63ul) & ~63ul;
    needed = indices_at + ((fetch->index_count * 2ul + 63ul) & ~63ul);
    arena = v9x_intel_hsw_arena_slot(v9x_hal->engine.pool_offset,
                                     v9x_hal->engine.pool_bytes, 0ul,
                                     &offset, &bytes);
    if (!arena) {
        bytes = V9X_D3D_HSW_PS20_PULL_OFF;
    }
    if (needed > bytes) {
        return V9X_D3D_FETCH_TOO_LARGE;
    }

    if (v9x_d3d_hsw_ps20_prepare(draw, shader, &p) !=
        V9X_D3D_HSW_REFUSE_NONE) {
        return V9X_D3D_HSW_FETCH_STATE;
    }
    if (p.state.scissor_empty) {
        return 1;
    }
    if (!v9x_d3d_hsw_ps20_wait(draw, &p) || !v9x_d3d_hsw_wait_slot(&slot)) {
        return V9X_D3D_HSW_FETCH_WAIT;
    }
    if (arena) {
        (void)v9x_intel_hsw_arena_slot(v9x_hal->engine.pool_offset,
                                       v9x_hal->engine.pool_bytes,
                                       slot.index, &offset, &bytes);
        to = (v9x_u32 *)(v9x_hal->fb.linear_base + offset);
        gfx = v9x_d3d_hsw_vram(offset);
    } else {
        to = v9x_d3d_hsw_reserve(slot.vertex_off);
        gfx = V9X_D3D_HSW_GFX(slot.vertex_off);
    }
    /* Before the state: a draw turned away here has cost only the copy. */
    copied = v9x_intel_hsw_fetch_copy(to, (const v9x_u32 *)fetch->vertices,
                                      fetch->vertex_count, stride,
                                      draw->centre_offset,
                                      fetch->z_clip != 0ul);
    vertex_count = fetch->vertex_count;
    index_count = fetch->index_count;
    if (copied == V9X_HSW_FETCH_CUT) {
        v9x_u16 *list;

        cut.vertices = fetch->vertices;
        cut.vertex_count = fetch->vertex_count;
        cut.indices = fetch->index_count != 0ul ? fetch->indices : 0;
        cut.index_count = fetch->index_count;
        cut.primitive = fetch->primitive;
        cut.plan = &fetch->plan;
        cut.centre = draw->centre_offset;
        cut.z_clip = fetch->z_clip != 0ul;
        cut.band = V9X_HSW_FETCH_BAND;
        cut.edge = V9X_HSW_FETCH_BAND * 0.5f;
        if (!v9x_d3d_cut_measure(&cut, &inside, &crossing)) {
            return V9X_D3D_HSW_FETCH_FINITE;
        }
        if (inside == 0ul && crossing == 0ul) {
            return 1;
        }
        /* Room for the most the cut can make. Too much of it, or numbers
         * past 16 bits, and the core offers the draw in halves. */
        added = crossing * V9X_D3D_CUT_VERTICES;
        index_count = 3ul * inside + crossing * V9X_D3D_CUT_INDICES;
        indices_at = ((vertex_count + added) * stride + 63ul) & ~63ul;
        if (vertex_count + added > 0x10000ul ||
            indices_at + ((index_count * 2ul + 63ul) & ~63ul) > bytes) {
            return V9X_D3D_FETCH_TOO_LARGE;
        }
        list = (v9x_u16 *)(to + indices_at / 4ul);
        if (!v9x_d3d_cut_build(&cut, (v9x_u8 *)to + vertex_count * stride,
                               list, &added, &index_count)) {
            return V9X_D3D_HSW_FETCH_CUT;
        }
        if (index_count == 0ul) {
            return 1;
        }
        vertex_count += added;
        layout.topology = V9X_HSW_PRIM_TRILIST;
        /* Zeros to the end of the last line, as the other indices have. */
        for (added = index_count; (added & 31ul) != 0ul; ++added) {
            list[added] = 0u;
        }
    } else if (index_count != 0ul) {
        v9x_intel_hsw_fetch_indices(to + indices_at / 4ul, fetch->indices,
                                    index_count);
    }

    if (v9x_d3d_hsw_ps20_bind(draw, shader, &slot, &p) !=
        V9X_D3D_HSW_REFUSE_NONE) {
        return V9X_D3D_HSW_FETCH_STATE;
    }
    p.ps.fetch = &layout;
    p.d.vertices = gfx;
    p.d.vertex_count = vertex_count;
    p.d.indices = index_count != 0ul ? gfx + indices_at : 0ul;
    p.d.index_count = index_count;
    p.d.cull = v9x_d3d_hsw_cull_of(fetch->cull);
    /* From here a failure is the draw's, not the CPU path's to repeat: the
     * submission may have been made. */
    reason = v9x_d3d_hsw_ps20_submit(&slot, &p, fetch->vertex_count);
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        return 0;
    }
    if (draw->fog_enable != 0ul) {
        ++v9x_hal->d3d_diagnostics.ps11_fogged;
    }
    v9x_present_note_submission();
    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return 1;
}

/*
 * An indexed triangle list through a vertex shader's kernel and a DirectX
 * 9 pixel shader's (ops->draw_vs11_shader9, 2026-12-21): the vertex kernel
 * writes the eleven attributes hsw_ps20.c's kernels read
 * (V9X_HSW_VS11_WIDE9), where the core ran the program on the CPU for the
 * wide vertices draw_shader9 takes. As v9x_d3d_hsw_draw_shader_tnl's batch
 * of its own, with draw_shader9's state; the vertex stage's viewports lie
 * after that. A kernel that pulls constants stays on the CPU: -1. A line
 * list too (vs->lines, 2026-12-22): one-pixel lines, the SF's width 0.
 */
#define V9X_D3D_HSW_PS9VS_SF_CLIP 0x1cc0ul
#define V9X_D3D_HSW_PS9VS_CC      0x1d00ul

typedef char v9x_d3d_hsw_assert_ps9vs[
    V9X_HSW_SHADE_PS20_END <= V9X_D3D_HSW_PS9VS_SF_CLIP &&
    V9X_D3D_HSW_PS9VS_CC + 32ul <= V9X_HSW_SHADE_VS_END ? 1 : -1];

static int v9x_d3d_hsw_draw_vs11_shader9(const V9X_R3D_DRAW *draw,
                                         const V9X_R3D_TNL *tnl,
                                         const V9X_D3D_FVF_SOURCE *source,
                                         const V9X_D3D_VS11_DRAW *vs11,
                                         const V9X_R3D_SHADER9 *shader)
{
    V9X_R3D_DRAW plain;
    V9X_D3D_HSW_STATE state;
    V9X_D3D_HSW_TEXTURE *units = v9x_d3d_hsw_ps20_units;
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    struct v9x_hsw_ps11_draw ps;
    struct v9x_hsw_ps20_desc desc;
    struct v9x_hsw_vs_draw vs;
    struct v9x_hsw_fvf fvf;
    struct v9x_hsw_vs11_options options;
    struct v9x_hsw_vertex_element elements[V9X_VS11_INPUTS];
    const struct v9x_hsw_vs11_kernel *k;
    V9X_SM_STAGES stages;
    DWORD started = V9X_TIME_BEGIN();
    v9x_u32 sampled = 0ul;
    DWORD first = 0xfffffffful;
    DWORD last = 0ul;
    DWORD stride;
    DWORD count;
    DWORD vertex_bytes;
    DWORD index_bytes;
    DWORD stream1_bytes;
    DWORD constants_off;
    DWORD reason;
    DWORD kernel = 0ul;
    DWORD vs_kernel = 0ul;
    DWORD vb_gfx;
    DWORD index;
    long x0;
    long y0;
    long x1;
    long y1;
    int wait_after;
    int failed;
    v9x_u8 element_count = 0u;
    v9x_u8 kill = 0u;
    v9x_u8 depth = 0u;
    v9x_u8 pulled = 0u;

    if (draw == 0 || shader == 0 || shader->program == 0 ||
        shader->constants == 0 || tnl == 0 || source == 0 || vs11 == 0 ||
        vs11->program == 0 || tnl->indices == 0) {
        v9x_d3d_vs_decline = 50ul;
        return -1;
    }
    if (vs11->points != 0u || source->points != 0ul ||
        tnl->index_count < (vs11->lines ? 2ul : 3ul) ||
        tnl->index_count % (vs11->lines ? 2ul : 3ul) != 0ul) {
        v9x_d3d_vs_decline = 51ul;
        return -1;
    }
    if (!v9x_d3d_hsw_on_gen7() || !v9x_d3d_hsw_tnl_available()) {
        v9x_d3d_vs_decline = 52ul;
        return -1;
    }
    if (tnl->viewport_width > 2.0f * V9X_D3D_HSW_GUARD_HALF ||
        tnl->viewport_height > 2.0f * V9X_D3D_HSW_GUARD_HALF) {
        v9x_d3d_vs_decline = 53ul;
        return -1;
    }
    stride = source->stride;
    if (stride < 4ul || stride > V9X_D3D_HSW_FVF_STRIDE_MAX ||
        (stride & 3ul) != 0ul || ((DWORD)source->vertices & 3ul) != 0ul ||
        !v9x_d3d_hsw_vs11_elements(vs11->program, stride,
                                   v9x_d3d_hsw_vs11_stride1(vs11), elements,
                                   &element_count)) {
        v9x_d3d_vs_decline = 1ul;
        return -1;
    }
    if (source->index_low != V9X_D3D_FVF_NONE) {
        first = source->index_low;
        last = source->index_high;
    }
    for (index = 0ul; source->index_low == V9X_D3D_FVF_NONE &&
                      index < tnl->index_count; ++index) {
        DWORD vertex = (DWORD)tnl->indices[index];

        if (vertex < first) {
            first = vertex;
        }
        if (vertex > last) {
            last = vertex;
        }
    }
    count = last - first + 1ul;
    vb_gfx = v9x_d3d_hsw_vb_gfx(source, first, count, stride);
    vertex_bytes = vb_gfx != 0ul
                       ? 0ul : v9x_d3d_hsw_index_lines(count * stride);
    index_bytes = v9x_d3d_hsw_index_lines(tnl->index_count * 2ul);
    stream1_bytes = v9x_d3d_hsw_vs11_stride1(vs11) != 0ul
        ? v9x_d3d_hsw_index_lines(count * vs11->stride1) : 0ul;
    if (vertex_bytes + index_bytes + stream1_bytes >
        V9X_HSW_PIPE_VERTEX_BYTES - V9X_D3D_HSW_TNL_TAIL) {
        v9x_d3d_vs_decline = 2ul;
        return -1;
    }
    if (!v9x_d3d_hsw_ready()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_NOT_READY);
        return -1;
    }
    plain = *draw;
    plain.texture.object = 0;
    plain.texture1.object = 0;
    plain.texcoords1 = 0;
    reason = v9x_d3d_hsw_map(&plain, &state);
    if (reason == V9X_D3D_HSW_REFUSE_NONE && !state.scissor_empty) {
        reason = v9x_d3d_hsw_ps20_describe(shader, &state, units, &desc,
                                           &stages, &sampled);
    }
    if (reason != V9X_D3D_HSW_REFUSE_NONE) {
        v9x_d3d_hsw_count_refusal(reason);
        /* Which state (V9XPS.LOG's vs-state3): the refusal and the last
         * refused texture's unit, step and levels; its format; its size. */
        v9x_d3d_hsw_state3_note[0] =
            reason | (v9x_hal->d3d_diagnostics.mga_texture_refused_last_flags
                      << 8);
        v9x_d3d_hsw_state3_note[1] =
            v9x_hal->d3d_diagnostics.mga_texture_refused_last_bits;
        v9x_d3d_hsw_state3_note[2] =
            v9x_hal->d3d_diagnostics.mga_texture_refused_last_size;
        ++v9x_d3d_hsw_state3_note[3];
        v9x_d3d_vs_decline = 3ul;
        return -1;
    }
    /* The pixels the triangles may reach, as draw_tnl_fvf's. */
    x0 = v9x_d3d_hsw_floor(tnl->viewport_x);
    y0 = v9x_d3d_hsw_floor(tnl->viewport_y);
    x1 = v9x_d3d_hsw_floor(tnl->viewport_x + tnl->viewport_width) - 1l;
    y1 = v9x_d3d_hsw_floor(tnl->viewport_y + tnl->viewport_height) - 1l;
    if (state.scissor_empty || x1 < (long)state.scissor[0] ||
        y1 < (long)state.scissor[1] || x0 > (long)state.scissor[2] ||
        y0 > (long)state.scissor[3]) {
        return 1;
    }
    if (x0 < (long)state.scissor[0]) {
        x0 = (long)state.scissor[0];
    }
    if (y0 < (long)state.scissor[1]) {
        y0 = (long)state.scissor[1];
    }
    if (x1 > (long)state.scissor[2]) {
        x1 = (long)state.scissor[2];
    }
    if (y1 > (long)state.scissor[3]) {
        y1 = (long)state.scissor[3];
    }
    for (index = 0ul; index < 8ul; ++index) {
        options.texture_from[index] = vs11->texture_from[index];
    }
    options.fog = vs11->fog;
    options.wide = V9X_HSW_VS11_WIDE9;
    options.reach = vs11->reach;
    options.points = 0u;
    v9x_d3d_hsw_vs11_planes(vs11, &options);
    k = v9x_d3d_hsw_vs11_kernel(vs11->program, vs11->id, &options,
                                &vs_kernel);
    if (k == 0 || k->inputs != element_count) {
        if (k != 0) {
            v9x_d3d_hsw_vs11_failed[0] = 0xee00ul;
            v9x_d3d_hsw_vs11_failed[2] = ((DWORD)k->inputs << 16) |
                                         element_count;
            ++v9x_d3d_hsw_vs11_failed[4];
        }
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
        v9x_d3d_vs_decline = 4ul;
        return -1;
    }
    if (!v9x_d3d_hsw_wait_blitter()) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        return -1;
    }
    (void)v9x_flip_wait_done();
    wait_after = v9x_d3d_hsw_draw_waits(draw);
    /* The PS kernel before the slot: a miss closes the open batch. */
    if (!v9x_d3d_hsw_ps20_kernel(shader, &desc, &slot, &kernel, &kill, &depth,
                                 &pulled) || pulled) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
        v9x_d3d_vs_decline = 5ul;
        return -1;
    }
    {
        BYTE *z = (BYTE *)&fvf;
        DWORD zi;

        for (zi = 0ul; zi < (DWORD)sizeof(fvf); ++zi) {
            z[zi] = 0u;
        }
    }
    fvf.stride = (v9x_u16)stride;
    fvf.elements = elements;
    fvf.element_count = element_count;
    fvf.object = 1u;
    fvf.wide = 1u;
    fvf.clip = vs11->clip;
    fvf.normal = V9X_HSW_FVF_ABSENT;
    fvf.diffuse = V9X_HSW_FVF_ABSENT;
    fvf.specular = V9X_HSW_FVF_ABSENT;
    fvf.psize = V9X_HSW_FVF_ABSENT;
    for (index = 0ul; index < 4ul; ++index) {
        fvf.tex[index] = V9X_HSW_FVF_ABSENT;
    }
    if (draw->fog_enable != 0ul) {
        ++v9x_hal->d3d_diagnostics.ps11_fogged;
    }

    v9x_d3d_hsw_draw_desc(draw, &state, &d);
    d.binding_table = V9X_HSW_SHADE_PS20_BINDING_TABLE;
    d.sampler = V9X_HSW_SHADE_PS20_SAMPLER;
    d.attributes = V9X_HSW_WIDE9_ATTRIBUTES;
    d.tl_vertices = 0u;
    d.tl_uv1 = 0u;
    d.kernel = kernel;
    d.scissor = 1u;
    d.scissor_x0 = (v9x_u16)x0;
    d.scissor_y0 = (v9x_u16)y0;
    d.scissor_x1 = (v9x_u16)x1;
    d.scissor_y1 = (v9x_u16)y1;
    d.cull = v9x_d3d_hsw_cull_of(tnl->cull);
    d.vertex_count = count;
    d.index_count = tnl->index_count;
    d.strip = vs11->lines ? 2u : 0u;     /* a line list */
    ps.constant_grfs = V9X_HSW_PS20_CONST_GRFS;
    ps.stages = (v9x_u8)V9X_HSW_PS20_SAMPLERS;
    ps.kill = kill;
    ps.wide9 = 1u;
    ps.depth = depth;
    ps.fetch = 0;
    vs.kernel = vs_kernel;
    vs.constant_grfs = k->constant_grfs;
    vs.provoking = (v9x_u8)tnl->provoking;
    vs.segments = 0;
    vs.segment_count = 0u;
    vs.normals = 0ul;
    vs.binding_table = 0ul;

    /*
     * Into the open batch of these draws, or opening one (2026-12-21), as
     * the PS 1.x T&L draws join theirs: each was a batch of its own, and a
     * 3DMark03 run sent 5.75 million batches, a fixed 29 us of the render
     * engine's time each. A joining draw's state in a block of its own
     * (V9X_D3D_HSW_P9SUB_*), its VS constants after the last draw's, its
     * vertices and indices after the batch's. Not with stream 1.
     */
    {
        V9X_D3D_HSW_OPEN *o = &v9x_d3d_hsw_open;
        DWORD at = 0ul;
        DWORD room = 0ul;
        DWORD const_bytes = v9x_d3d_hsw_vs11_bytes(k);
        /* The clipper's user planes are the batch's (CLIP state). */
        int mode = stream1_bytes != 0ul || fvf.clip != 0u
                       ? V9X_D3D_HSW_JOIN_NONE
                       : v9x_d3d_hsw_join(draw, &state, &d, wait_after, &at,
                                          &room, V9X_D3D_HSW_JOIN_PS20);

        if (mode != V9X_D3D_HSW_JOIN_NONE) {
            DWORD tnl_at = mode == V9X_D3D_HSW_JOIN_OPEN ? 0ul : o->tnl_next;

            if (vertex_bytes + index_bytes <= room &&
                tnl_at + const_bytes <= V9X_D3D_HSW_VS_CONSTANT_ROOM) {
                DWORD vs_constants = o->slot.tnl_off +
                                     V9X_HSW_PIPE_TNL_NORMAL_BYTES + tnl_at;
                V9X_D3D_HSW_PS20_LAYOUT layout;
                DWORD base = o->state_next;

                if (mode == V9X_D3D_HSW_JOIN_OPEN) {
                    layout = v9x_d3d_hsw_ps20_fixed;
                } else {
                    v9x_d3d_hsw_ps20_block(base, &layout);
                }
                reason = v9x_d3d_hsw_ps20_state_at(
                    draw, &state, units, sampled & ~desc.unbound, shader,
                    &stages, &o->slot, &layout);
                if (reason != V9X_D3D_HSW_REFUSE_NONE ||
                    !v9x_d3d_hsw_write_vs_viewports(
                        &o->slot, tnl, draw->centre_offset,
                        mode == V9X_D3D_HSW_JOIN_OPEN
                            ? V9X_D3D_HSW_PS9VS_SF_CLIP
                            : base + V9X_D3D_HSW_P9SUB_SF_CLIP,
                        mode == V9X_D3D_HSW_JOIN_OPEN
                            ? V9X_D3D_HSW_PS9VS_CC
                            : base + V9X_D3D_HSW_P9SUB_CC_VP)) {
                    /* Nothing of this draw is in the batch: what is there
                     * goes as it is. */
                    v9x_d3d_hsw_close_open();
                    v9x_d3d_hsw_count_refusal(
                        reason != V9X_D3D_HSW_REFUSE_NONE
                            ? reason : V9X_D3D_HSW_REFUSE_STATE);
                    v9x_d3d_vs_decline = 80ul;
                    return 0;
                }
                if (vb_gfx == 0ul) {
                    v9x_d3d_hsw_tnl_copy(v9x_d3d_hsw_reserve(at), source,
                                         first, count, stride);
                }
                v9x_d3d_hsw_put_indices(
                    (volatile v9x_u16 *)v9x_d3d_hsw_reserve(at + vertex_bytes),
                    tnl->indices, tnl->index_count, index_bytes / 2ul, first);
                v9x_d3d_hsw_vs11_constants(k, vs11->constants,
                                           v9x_d3d_hsw_reserve(vs_constants));
                vs.constants = V9X_D3D_HSW_GFX(vs_constants);
                (void)v9x_d3d_hsw_vs11_pull(k, vs11->constants, vs_constants,
                                            &o->slot, &vs);
                d.vertices = vb_gfx != 0ul ? vb_gfx : V9X_D3D_HSW_GFX(at);
                d.indices = V9X_D3D_HSW_GFX(at + vertex_bytes);
                d.binding_table = layout.table;
                d.sampler = layout.sampler;
                d.blend = layout.blend;
                d.cc = layout.cc;
                if (d.depth_test != 0ul) {
                    d.depth_test = layout.ds;
                }
                ps.constants = V9X_D3D_HSW_GFX(o->slot.state_off +
                                               layout.constants);
                v9x_intel_hsw_fvf_source(&fvf);
                if (mode == V9X_D3D_HSW_JOIN_OPEN) {
                    vs.sf_clip_viewport = V9X_D3D_HSW_PS9VS_SF_CLIP;
                    vs.cc_viewport = V9X_D3D_HSW_PS9VS_CC;
                    v9x_intel_hsw_batch_init(
                        &o->batch, v9x_d3d_hsw_reserve(o->slot.batch_off),
                        o->slot.batch_bytes / 4ul);
                    failed = v9x_intel_hsw_draw_workload_vs_ps_open(
                                 &o->batch, V9X_D3D_HSW_GFX(o->slot.state_off),
                                 V9X_D3D_HSW_TNL_STATE_BYTES(o->slot), &d,
                                 &vs, &ps) != V9X_STATUS_OK;
                    v9x_intel_hsw_fvf_source(0);
                    if (failed) {
                        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
                        v9x_d3d_vs_decline = 81ul;
                        return 0;
                    }
                    o->key = d;
                    o->state_next = V9X_D3D_HSW_SUB_FIRST;
                    o->vertex_next = 0ul;
                    o->draws = 0ul;
                    o->vs = V9X_D3D_HSW_JOIN_PS20;
                    o->open = 1;
                    ++o->gen;
                } else {
                    vs.sf_clip_viewport = base + V9X_D3D_HSW_P9SUB_SF_CLIP;
                    vs.cc_viewport = base + V9X_D3D_HSW_P9SUB_CC_VP;
                    failed = v9x_intel_hsw_draw_append_vs_ps(&o->batch, &d,
                                                             &vs, &ps) !=
                             V9X_STATUS_OK;
                    v9x_intel_hsw_fvf_source(0);
                    if (failed) {
                        /* Room was checked; a batch past it is lost. */
                        o->open = 0;
                        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
                        v9x_d3d_vs_decline = 82ul;
                        return 0;
                    }
                    o->state_next += V9X_D3D_HSW_P9SUB_BYTES;
                }
                o->tnl_next = tnl_at + const_bytes;
                o->constants_serial = 0ul;
                o->vertex_next += (vertex_bytes + index_bytes + 0x3ful) &
                                  ~0x3ful;
                ++o->draws;
                o->cc = d.cc;
                v9x_d3d_hsw_join_hold();
                v9x_present_note_submission();
                V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
                return 1;
            }
            v9x_d3d_hsw_close_open();
        }
    }

    /* A batch of its own. */
    v9x_d3d_hsw_close_open();
    if (!v9x_d3d_hsw_wait_slot(&slot)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_IDLE);
        v9x_d3d_vs_decline = 6ul;
        return -1;
    }
    reason = v9x_d3d_hsw_ps20_state(draw, &state, units,
                                    sampled & ~desc.unbound, shader, &stages,
                                    &slot);
    if (reason != V9X_D3D_HSW_REFUSE_NONE ||
        !v9x_d3d_hsw_write_vs_viewports(&slot, tnl, draw->centre_offset,
                                        V9X_D3D_HSW_PS9VS_SF_CLIP,
                                        V9X_D3D_HSW_PS9VS_CC)) {
        v9x_d3d_hsw_count_refusal(reason != V9X_D3D_HSW_REFUSE_NONE
                                      ? reason : V9X_D3D_HSW_REFUSE_STATE);
        return -1;
    }
    constants_off = slot.tnl_off + V9X_HSW_PIPE_TNL_NORMAL_BYTES;
    v9x_d3d_hsw_vs11_constants(k, vs11->constants,
                               v9x_d3d_hsw_reserve(constants_off));
    if (!v9x_d3d_hsw_vs11_pull(k, vs11->constants, constants_off, &slot,
                               &vs)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_STATE);
        v9x_d3d_vs_decline = 84ul;
        return -1;
    }
    if (vb_gfx == 0ul) {
        v9x_d3d_hsw_tnl_copy(v9x_d3d_hsw_reserve(slot.vertex_off), source,
                             first, count, stride);
    }
    v9x_d3d_hsw_put_indices(
        (volatile v9x_u16 *)v9x_d3d_hsw_reserve(slot.vertex_off +
                                                vertex_bytes),
        tnl->indices, tnl->index_count, index_bytes / 2ul, first);
    if (stream1_bytes != 0ul) {
        v9x_d3d_hsw_vs11_copy1(vs11, source, first, count,
                               slot.vertex_off + vertex_bytes + index_bytes,
                               &fvf);
    }
    d.vertices = vb_gfx != 0ul ? vb_gfx : V9X_D3D_HSW_GFX(slot.vertex_off);
    d.indices = V9X_D3D_HSW_GFX(slot.vertex_off + vertex_bytes);
    ps.constants = V9X_D3D_HSW_GFX(slot.state_off +
                                   V9X_HSW_SHADE_PS20_CONSTANTS);
    vs.constants = V9X_D3D_HSW_GFX(constants_off);
    vs.sf_clip_viewport = V9X_D3D_HSW_PS9VS_SF_CLIP;
    vs.cc_viewport = V9X_D3D_HSW_PS9VS_CC;
    v9x_intel_hsw_batch_init(&batch, v9x_d3d_hsw_reserve(slot.batch_off),
                             slot.batch_bytes / 4ul);
    v9x_intel_hsw_fvf_source(&fvf);
    failed = v9x_intel_hsw_draw_workload_vs_ps(
                 &batch, V9X_D3D_HSW_GFX(slot.state_off),
                 V9X_D3D_HSW_TNL_STATE_BYTES(slot), &d, &vs, &ps,
                 V9X_D3D_HSW_CRUMB_GFX, 1ul) != V9X_STATUS_OK;
    v9x_intel_hsw_fvf_source(0);
    if (failed) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_WORKLOAD);
        v9x_d3d_vs_decline = 83ul;
        return 0;
    }
    if (!V9X_D3D_HSW_SUBMIT(16, &slot, wait_after)) {
        v9x_d3d_hsw_count_refusal(V9X_D3D_HSW_REFUSE_SUBMIT);
        v9x_d3d_vs_decline = 84ul;
        return 0;
    }
    v9x_present_note_submission();
    V9X_TIME_END(V9X_TIME_ENGINE_DRAW, started);
    return 1;
}

/* Positional: V9X_D3D_ENGINE_OPS is append-only (d3d_internal.h). */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_hsw = {
    &v9x_d3d_hsw_limits,
    v9x_d3d_hsw_texture_format,
    v9x_d3d_hsw_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_hsw_ready,
    v9x_d3d_hsw_create_surface,         /* Z buffers in Y tiles */
    v9x_d3d_hsw_destroy_surface,
    v9x_d3d_hsw_draw,
    v9x_d3d_hsw_accepts,
    v9x_d3d_hsw_draw_indexed,
    v9x_d3d_hsw_draw_tnl,
    v9x_d3d_hsw_tnl_available,
    v9x_d3d_hsw_lock_surface,           /* lock_surface: DXT levels */
    v9x_d3d_hsw_unlock_surface,
    v9x_d3d_hsw_draw_shader,
    v9x_d3d_hsw_surface_written,        /* surface_written: shadows */
    /* DDI 9 for a DirectX 9 runtime, with PS 1.1 as at DDI 8 (step H1 of
     * docs\plans\haswell-ps20-ps30-pixel-shaders.md). Ivy Bridge's table
     * has it too since 2026-12-27; Sandy Bridge is untested at DDI 9. */
    1ul,                                /* ddi9 */
    v9x_d3d_hsw_draw_shader9,           /* draw_shader9: PS 2.0, H4 */
    v9x_d3d_hsw_texture_level,          /* texture_level: DDI 9's chains */
    0,                                  /* texture_write_cells: rows */
    v9x_d3d_hsw_volume_slice,           /* volume_slice: 2^L a row, H5f5 */
    0,                                  /* cpu_access */
    v9x_d3d_hsw_draw_shader9_fetch,     /* draw_shader9_fetch: in place */
    0,                                  /* draw_shader9_vs */
    0,                                  /* buffers */
    0,                                  /* indexed_available */
    v9x_d3d_hsw_surface_access,         /* surface_access: tiled targets */
    v9x_d3d_hsw_draw_indexed_fvf,       /* draw_indexed_fvf: as they lie */
    v9x_d3d_hsw_draw_tnl_fvf,           /* draw_tnl_fvf: the same, for T&L */
    v9x_d3d_hsw_draw_shader_tnl,        /* draw_shader_tnl: T&L, PS 1.x */
    v9x_d3d_hsw_vertex_buffer,          /* vertex_buffer: static VBs */
    v9x_d3d_hsw_vertex_resident,        /* vertex_resident: the same */
    v9x_d3d_hsw_draw_vs11,              /* draw_vs11: vertex shaders */
    /* hsw_ps11.c's kernels run 1.2 and 1.3 (2026-12-20). */
    1ul,                                /* ps11_extended */
    v9x_d3d_hsw_draw_vs11_shader9      /* vertex shaders, PS 1.2-2.0 */
};

/* Sandy Bridge:the same entry points with its limits (two stages,
 * DXT); ready() turns the builders to Gen6's by CAP_GEN6_SNB. */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_hsw_snb = {
    &v9x_d3d_snb_limits,
    v9x_d3d_hsw_texture_format,
    v9x_d3d_hsw_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_hsw_ready,
    v9x_d3d_hsw_create_surface,
    v9x_d3d_hsw_destroy_surface,
    v9x_d3d_hsw_draw,
    v9x_d3d_hsw_accepts,
    v9x_d3d_hsw_draw_indexed,
    v9x_d3d_hsw_draw_tnl,
    v9x_d3d_hsw_tnl_available,
    v9x_d3d_hsw_lock_surface,
    v9x_d3d_hsw_unlock_surface,
    v9x_d3d_hsw_draw_shader
};

/* Ivy Bridge: the same entry points with its own limits. Since
 * 2026-12-27 Haswell's past draw_shader as well, but DDI 9's: the tiled
 * shadows' surface_written and surface_access, the draws that fetch the
 * application's vertices, and the T&L and vertex shader draws, which
 * their own checks keep to the chips that run them. */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_hsw_ivb = {
    &v9x_d3d_ivb_limits,
    v9x_d3d_hsw_texture_format,
    v9x_d3d_hsw_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_hsw_ready,
    v9x_d3d_hsw_create_surface,
    v9x_d3d_hsw_destroy_surface,
    v9x_d3d_hsw_draw,
    v9x_d3d_hsw_accepts,
    v9x_d3d_hsw_draw_indexed,
    v9x_d3d_hsw_draw_tnl,
    v9x_d3d_hsw_tnl_available,
    v9x_d3d_hsw_lock_surface,
    v9x_d3d_hsw_unlock_surface,
    v9x_d3d_hsw_draw_shader,
    v9x_d3d_hsw_surface_written,        /* surface_written: shadows */
    1ul,                                /* ddi9: since 2026-12-27 */
    v9x_d3d_hsw_draw_shader9,           /* draw_shader9 */
    v9x_d3d_hsw_texture_level,          /* texture_level */
    0,                                  /* texture_write_cells */
    v9x_d3d_hsw_volume_slice,           /* volume_slice */
    0,                                  /* cpu_access */
    v9x_d3d_hsw_draw_shader9_fetch,     /* draw_shader9_fetch */
    0,                                  /* draw_shader9_vs */
    0,                                  /* buffers */
    0,                                  /* indexed_available */
    v9x_d3d_hsw_surface_access,         /* surface_access: tiled targets */
    v9x_d3d_hsw_draw_indexed_fvf,       /* draw_indexed_fvf: as they lie */
    v9x_d3d_hsw_draw_tnl_fvf,           /* draw_tnl_fvf */
    v9x_d3d_hsw_draw_shader_tnl,        /* draw_shader_tnl */
    v9x_d3d_hsw_vertex_buffer,          /* vertex_buffer: static VBs */
    v9x_d3d_hsw_vertex_resident,        /* vertex_resident */
    v9x_d3d_hsw_draw_vs11,              /* draw_vs11 */
    1ul,                                /* ps11_extended */
    v9x_d3d_hsw_draw_vs11_shader9      /* vertex shaders, PS 1.2-2.0 */
};
