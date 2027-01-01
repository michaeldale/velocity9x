/*
 * NVIDIA GF108 (GeForce GT 630) Direct3D: d3d_ga102.c compiled for
 * the Fermi 3D class (include\velocity9x\gf108_d3d.h), on the channel
 * eng_gf108.c keeps. What this chip's build has of its own is here: the
 * memory the tiled surfaces lie in, and what it offers. Phase 5 of docs\
 * plans\nvidia-gf108-gt630.md.
 *
 * DirectX 7's and 8's vertices are transformed on the chip, by gf108_vs.c's
 * programs; a DirectX 6 program does its own.
 *
 * DirectX 9 comes in steps (docs\plans\nvidia-gf108-directx9.md), so that a
 * fault on the card has one place to be. V9X_D3D_GF108_DX9 says which:
 *   0  none; the DirectX 7 and 8 table that boot 65 had
 *   1  pixel shaders 2.0, the processor transforming DirectX 9's vertices
 *   2  vertices on the chip, clip planes, float formats and queries too
 * The table not in use has the name v9x_d3d_engine_gf108_waiting; it and the
 * steps go when 2 has run.
 */
#ifndef V9X_D3D_GF108_DX9              /* tools\diag\gf108_draw9_test.c: 2 */
#define V9X_D3D_GF108_DX9            1
#endif

#include "velocity9x/gf108_d3d.h"
#include "velocity9x/gf108_fb.h"
#include "d3d_internal.h"

/* ddhal_internal.h's addresses are the RTX 3080's. */
#undef V9X_GA102_VM_WINDOW
#define V9X_GA102_VM_WINDOW          V9X_GF108_VM_WINDOW
#undef V9X_GA102_VM_POOL
#define V9X_GA102_VM_POOL            V9X_GF108_VM_POOL
#undef V9X_GA102_VM_POOL_BYTES
#define V9X_GA102_VM_POOL_BYTES      V9X_GF108_VM_POOL_BYTES
#undef V9X_GA102_VM_ZETA16
#define V9X_GA102_VM_ZETA16          V9X_GF108_VM_ZETA16
#undef V9X_GA102_VM_ZETA16_BYTES
#define V9X_GA102_VM_ZETA16_BYTES    V9X_GF108_VM_ZETA16_BYTES
#undef V9X_GA102_VM_COLOUR
#define V9X_GA102_VM_COLOUR          V9X_GF108_VM_COLOUR
#undef V9X_GA102_VM_ZETA
#define V9X_GA102_VM_ZETA            V9X_GF108_VM_ZETA
#undef V9X_GA102_VM_SLOT_BYTES
#define V9X_GA102_VM_SLOT_BYTES      V9X_GF108_VM_SLOT_BYTES
#undef V9X_GA102_VM_SLOTS
#define V9X_GA102_VM_SLOTS           V9X_GF108_VM_SLOTS
#undef V9X_GA102_3D_CODE_BYTES
#define V9X_GA102_3D_CODE_BYTES      V9X_GF108_CODE_BYTES

#define V9X_D3D_GA102_ENGINE_TYPE    V9X_DD_ENGINE_TYPE_GF100

#if V9X_D3D_GF108_DX9
#define V9X_D3D_GA102_TABLE          v9x_d3d_engine_gf108
#define V9X_D3D_GF108_TABLE8         v9x_d3d_engine_gf108_waiting
#else
#define V9X_D3D_GA102_TABLE          v9x_d3d_engine_gf108_waiting
#define V9X_D3D_GF108_TABLE8         v9x_d3d_engine_gf108
#endif
#define V9X_D3D_GA102_TABLE_LIMITS   v9x_d3d_gf108_limits9

#if V9X_D3D_GF108_DX9 == 1
/* Step 2's functions are compiled and not yet referred to. */
#pragma disable_message (202)
#define V9X_D3D_GA102_DRAW_VS9       0
#define V9X_D3D_GA102_QUERY_MARK     0
#define V9X_D3D_GA102_QUERY_READ     0
#define V9X_D3D_GF108_CLIP_PLANES    0ul
#define V9X_D3D_GF108_FLOATS         0ul
#else
#define V9X_D3D_GF108_CLIP_PLANES    V9X_D3D_DX9_CLIP_PLANES
#define V9X_D3D_GF108_FLOATS         1ul
#endif

/* The table that is not offered. */
extern const V9X_D3D_ENGINE_OPS v9x_d3d_engine_gf108_waiting;

/* The GeForce 210's (d3d_nv50.c), whose Direct3D is as old, with the
 * shared module's own target and doubled modulation. */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_ga102_limits = {
    16ul,           /* target_bits_per_pixel */
    32704ul,        /* target_pitch_max */
    32ul,           /* target_pitch_align: what the 2D class reads */
    2048ul,         /* target_dimension_max: what a slot holds */
    1ul,            /* texture_size_min */
    4096ul,         /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    256ul,          /* texture_align */
    0ul,            /* clip_in_core */
    1ul,            /* depth_pitch_own */
    0ul,            /* depth_fill_shift */
    1ul,            /* texture_units */
    1ul,            /* pixel_centre_half */
    1ul,            /* depth_tiled */
    65472ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits */
    1ul,            /* centre_in_engine: the vertex constants add it */
    2ul,            /* texture_stages */
    1ul,            /* guard_band_ddi6 */
    1ul,            /* dxt_textures */
    V9X_D3D_MODULATE2X_ONE | V9X_D3D_MODULATE2X_TWO, /* modulate2x */
    0ul,            /* bump_luminance */
    0ul,            /* batch_triangles */
    0ul,            /* indexed_pool_vertices */
    0ul,            /* indexed_two_units */
    8ul,            /* stencil_bits */
    0ul,            /* dx9_features */
    1ul,            /* alpha_targets */
    0ul,            /* luminance16 */
    0ul,            /* depth32_shift: the stencil is the top byte */
    1ul,            /* color_input */
    0ul,            /* specular_fog_program */
    0ul,            /* cube_textures_off */
    0ul,            /* pool_targets */
    1ul             /* flip_waits_itself: draws go to a tiled copy */
};

/* With DirectX 9, as the RTX 3080 has it. */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_gf108_limits9 = {
    16ul,           /* target_bits_per_pixel */
    32704ul,        /* target_pitch_max */
    32ul,           /* target_pitch_align */
    2048ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    4096ul,         /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    256ul,          /* texture_align */
    0ul,            /* clip_in_core */
    1ul,            /* depth_pitch_own */
    0ul,            /* depth_fill_shift */
    1ul,            /* texture_units */
    1ul,            /* pixel_centre_half */
    1ul,            /* depth_tiled */
    65472ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits */
    1ul,            /* centre_in_engine: the vertex constants add it */
    2ul,            /* texture_stages */
    1ul,            /* guard_band_ddi6 */
    1ul,            /* dxt_textures */
    V9X_D3D_MODULATE2X_ONE | V9X_D3D_MODULATE2X_TWO, /* modulate2x */
    0ul,            /* bump_luminance: none, as the RTX 3080 */
    0ul,            /* batch_triangles */
    0ul,            /* indexed_pool_vertices */
    0ul,            /* indexed_two_units */
    8ul,            /* stencil_bits */
    /* dx9_features: everything but pixel shaders 3.0. */
    (V9X_D3D_DX9_PS30_LIST & ~V9X_D3D_DX9_PS30) | V9X_D3D_GF108_CLIP_PLANES,
    1ul,            /* alpha_targets */
    1ul,            /* luminance16 */
    0ul,            /* depth32_shift: S8Z24, the stencil the top byte */
    1ul,            /* color_input */
    0ul,            /* specular_fog_program */
    0ul,            /* cube_textures_off */
    0ul,            /* pool_targets */
    1ul,            /* flip_waits_itself: draws go to a tiled copy */
    V9X_D3D_GF108_FLOATS,       /* float_textures */
    V9X_D3D_GF108_FLOATS,       /* float_targets */
    0ul,            /* float_four_channel */
    0ul,            /* max_anisotropy */
    0ul,            /* fog_per_pixel */
    1ul,            /* srgb */
    V9X_D3D_GREY_ALL /* grey_textures */
};

#include "d3d_ga102.c"

/* DirectX 7 and 8, as on the card since 2026-12-31. */
const V9X_D3D_ENGINE_OPS V9X_D3D_GF108_TABLE8 = {
    &v9x_d3d_ga102_limits,
    v9x_d3d_ga102_texture_format,
    v9x_d3d_ga102_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_ga102_ready,
    v9x_d3d_ga102_create_surface,
    v9x_d3d_ga102_destroy_surface,
    v9x_d3d_ga102_draw,
    v9x_d3d_ga102_accepts,
    0,                                  /* draw_indexed */
    0,                                  /* draw_tnl */
    v9x_d3d_ga102_ready,                /* tnl_available */
    v9x_d3d_ga102_lock_surface,         /* lock_surface: DXT levels */
    v9x_d3d_ga102_unlock_surface,
    v9x_d3d_ga102_draw_shader,
    v9x_d3d_ga102_surface_written,
    0ul,                                /* ddi9 */
    0,                                  /* draw_shader9 */
    0,                                  /* texture_level: DDI 9's */
    0,                                  /* texture_write_cells */
    0,                                  /* volume_slice */
    0,                                  /* cpu_access */
    0,                                  /* draw_shader9_fetch */
    0,                                  /* draw_shader9_vs */
    0,                                  /* buffers */
    0,                                  /* indexed_available */
    0,                                  /* surface_access */
    0,                                  /* draw_indexed_fvf */
    v9x_d3d_ga102_draw_tnl_fvf,
    v9x_d3d_ga102_draw_shader_tnl,
    0,                                  /* vertex_buffer */
    0,                                  /* vertex_resident */
    v9x_d3d_ga102_draw_vs11,
    1ul                                 /* ps11_extended */
};
