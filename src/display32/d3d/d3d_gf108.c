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
 * DirectX 9 is here whole but for pixel shaders 3.0 (docs\plans\nvidia-
 * gf108-directx9.md): their programs need more registers than this chip has.
 */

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

#define V9X_D3D_GA102_TABLE          v9x_d3d_engine_gf108
#define V9X_D3D_GA102_TABLE_LIMITS   v9x_d3d_ga102_limits

/* As the RTX 3080 has it (d3d_ga102.c), less pixel shaders 3.0. */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_ga102_limits = {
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
    (V9X_D3D_DX9_PS30_LIST & ~V9X_D3D_DX9_PS30) | V9X_D3D_DX9_CLIP_PLANES,
    1ul,            /* alpha_targets */
    1ul,            /* luminance16 */
    0ul,            /* depth32_shift: S8Z24, the stencil the top byte */
    1ul,            /* color_input */
    0ul,            /* specular_fog_program */
    0ul,            /* cube_textures_off */
    0ul,            /* pool_targets */
    1ul,            /* flip_waits_itself: draws go to a tiled copy */
    1ul,            /* float_textures */
    1ul,            /* float_targets */
    0ul,            /* float_four_channel */
    0ul,            /* max_anisotropy */
    0ul,            /* fog_per_pixel */
    1ul,            /* srgb */
    V9X_D3D_GREY_ALL /* grey_textures */
};

#include "d3d_ga102.c"
