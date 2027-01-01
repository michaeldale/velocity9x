/*
 * AMD Carrizo (Radeon R7E, GCN 3) Direct3D engine, through the graphics
 * command processor.
 *
 * Phase 5 step 1 of docs\plans\ati-carrizo-gfx8-3d.md. The streams come
 * from src\chipsets\ati\vi\vi_3d.c and the shaders from vi_shader.c, the
 * translation from the neutral draw from d3d_vi_map.c, all host-tested;
 * V9XCZ3D drew the same streams right on M-XP7053's R7E: TL vertices with
 * D3DCOLORs, Z16 and an ARGB8888 texture copied and modulated
 * (docs\decisions\2026-10-28-carrizo-gouraud.md, -depth.md,
 * -texture-modulate.md). This file resolves DirectDraw surfaces, places
 * textures and Z buffers, copies the vertices into the CP's arena and
 * submits (engines\vi_cp.c).
 *
 * Every batch carries the whole state the TL draw sets, about 200 dwords of
 * ring, over the clear state the CP took once at its start. That spares
 * any tracking of what the CP holds; it is the first thing to trim once a
 * benchmark says the ring is the cost.
 *
 * Emission order is the refusal contract: the mapping and the state are
 * built first, and a batch the map refuses writes nothing.
 */
#include "d3d_internal.h"
#include "d3d_vi_map.h"
#include "r3d/r3d_cull.h"
#include "velocity9x/vi_3d.h"
#include "velocity9x/vi_shader.h"
#include "velocity9x/cik_shader.h"
#include "velocity9x/si_shader.h"
#include "velocity9x/vi_ps11.h"
#include "velocity9x/vi_ps20.h"
#include "velocity9x/gfx9_zorder.h"
#include "velocity9x/gfx9_standard.h"
#include "d3d_caps9.h"
#include "velocity9x/blt_mask.h"
#include "velocity9x/vi_fetch.h"
#include "velocity9x/vi_vsfetch.h"
#include "velocity9x/vi_vs.h"
#include "velocity9x/vi_sdma.h"

/* Triangles a batch takes from one call: the arena holds 2 MiB, this is
 * 48 KiB of vertices. */
#define V9X_D3D_VI_CHUNK_TRIANGLES 512ul
#define V9X_D3D_VI_VERTEX_DWORDS   (V9X_VI_TL_VERTEX_BYTES / 4ul)

/* A two-unit draw's VS parameters: colour, unit 0's (u, v), specular,
 * unit 1's (u, v) (si_shader.h's TL2 VS). */
#define V9X_D3D_VI_TWO_UNIT_PARAMS 4ul
#define V9X_D3D_VI_FLOAT_ONE       0x3f800000ul

/* A batch's stream: the TL draw (about 200 dwords), padding to 16. */
#define V9X_D3D_VI_STREAM_DWORDS 512ul

/* The DXT FourCCs a surface carries ('DXT1', 'DXT3', 'DXT5'). */
#define V9X_D3D_VI_FOURCC_DXT1 0x31545844ul
#define V9X_D3D_VI_FOURCC_DXT3 0x33545844ul
#define V9X_D3D_VI_FOURCC_DXT5 0x35545844ul

static v9x_u32 v9x_d3d_vi_stream[V9X_D3D_VI_STREAM_DWORDS];

/* The PS slot of each V9X_D3D_VI_PS_* (vi_cp.c). */
static const DWORD v9x_d3d_vi_ps_slot[V9X_D3D_VI_PS_COUNT] = {
    V9X_VI_CP_SLOT_PS_FIRST + V9X_VI_PS_COLOUR,
    V9X_VI_CP_SLOT_PS_FIRST + V9X_VI_PS_TEXTURE,
    V9X_VI_CP_SLOT_PS_FIRST + V9X_VI_PS_MODULATE,
    V9X_VI_CP_SLOT_PS_SPECULAR_FIRST + V9X_VI_PS_COLOUR,
    V9X_VI_CP_SLOT_PS_SPECULAR_FIRST + V9X_VI_PS_TEXTURE,
    V9X_VI_CP_SLOT_PS_SPECULAR_FIRST + V9X_VI_PS_MODULATE
};

/* 16 and 32 bpp targets, Z16 or Z24 1D-tiled, textures to 2048; pixel
 * centres at whole coordinates, which the PA is told (PIX_CENTER clear), so
 * the core moves nothing. Triangles go to the PA unclipped within +-8192, the
 * scissor keeping the target's pixels, and DDI 6 programs are told of
 * that band: V9XD32's T10 and three 3DMark 2000 runs drew with it on
 * M-XP7053 (boots 31 and 33). It was tried for 3DMark's lines along
 * triangle edges and did not change them; those were the sampler's level
 * of detail outside whole-quad mode (vi_shader.c).
 *
 * Mullins alone draws with this table. The two stages and the DirectX 9
 * features are the Carrizo's and the Oland's, given together on what
 * those two measured (docs\plans\ati-mullins-dx9.md). */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_vi_limits = {
    16ul,           /* target_bits_per_pixel */
    32752ul,        /* target_pitch_max */
    V9X_D3D_VI_ROW_ALIGN, /* target_pitch_align: linear-aligned rows */
    8192ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    V9X_D3D_VI_TEXTURE_SIDE_MAX, /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    V9X_D3D_VI_SURFACE_ALIGN, /* texture_align */
    0ul,            /* clip_in_core: the PA's guard band */
    1ul,            /* depth_pitch_own: DB_DEPTH_SIZE takes the pitch */
    0ul,            /* depth_fill_shift */
    1ul,            /* texture_units */
    0ul,            /* pixel_centre_half: the PA samples D3D's centres */
    1ul,            /* depth_tiled: Z16 and Z24 are 1D tiled */
    65504ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits: Z_24 in the low 24 bits */
    0ul,            /* centre_in_engine */
    2ul,            /* texture_stages: the TL2 VS in SI's words */
    1ul,            /* guard_band_ddi6 */
    /* dxt_textures: BC1-3 through V9X_VI_TILE_BC; GB_TILE_MODE13 is
     * 00400008h in Mullins' table, ARRAY_1D_TILED_THIN1 with thin
     * micro-tiling, as the Carrizo's (cik_gpu_init_tables.c) */
    1ul,
    0ul,            /* modulate2x */
    0ul,            /* bump_luminance */
    V9X_D3D_VI_CHUNK_TRIANGLES, /* batch_triangles: the CP's chunk */
    8192ul,         /* indexed_pool_vertices: v9x_d3d_vi_draw_indexed's */
    1ul,            /* indexed_two_units */
    8ul,            /* stencil_bits: D24S8's plane, as the Carrizo's */
    V9X_D3D_DX9_BLEND | V9X_D3D_DX9_BIAS | V9X_D3D_DX9_SAMPLER |
        V9X_D3D_DX9_SIZE | V9X_D3D_DX9_STENCIL | V9X_D3D_DX9_VOLUME |
        V9X_D3D_DX9_POINT | V9X_D3D_DX9_PS30 | V9X_D3D_DX9_CLIP_PLANES,
    1ul,            /* alpha_targets */
    1ul,            /* luminance16 */
    0ul,            /* depth32_shift */
    /* color_input: the built PS's V9X_VI_PS_INPUT, measured on the
     * Cezanne (V9XD9 TexAlpha9Decal, boot 227) and the same map and
     * shader here; GCN 2's rewrite takes it (test_cik_shader.c). */
    1ul
};

/*
 * The Carrizo's (GFX8): two texture stages over si_shader.h's GFX9 TL2
 * VS, whose words are GCN 3's (vi_cp.c), step 1 of docs\plans\
 * ati-carrizo-dx9-3dmark03.md; pixel shaders and the DirectX 9 blend,
 * bias, sampler, size and point features, step 2; alpha targets, step 3;
 * D24S8 stencil, one- and two-sided, step 4; DXT, step 5; cubes, volumes
 * and L16, step 6, which make the PS 3.0 list whole (d3d_core.c); indexed
 * draws, step 7.
 */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_vi_carrizo_limits = {
    16ul,           /* target_bits_per_pixel */
    32752ul,        /* target_pitch_max */
    V9X_D3D_VI_ROW_ALIGN, /* target_pitch_align: linear-aligned rows */
    8192ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    V9X_D3D_VI_TEXTURE_SIDE_MAX, /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    V9X_D3D_VI_SURFACE_ALIGN, /* texture_align */
    0ul,            /* clip_in_core: the PA's guard band */
    1ul,            /* depth_pitch_own: DB_DEPTH_SIZE takes the pitch */
    0ul,            /* depth_fill_shift */
    1ul,            /* texture_units */
    0ul,            /* pixel_centre_half: the PA samples D3D's centres */
    1ul,            /* depth_tiled: Z16 and Z24 are 1D tiled */
    65504ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits: Z_24 in the low 24 bits */
    0ul,            /* centre_in_engine */
    2ul,            /* texture_stages: the TL2 VS */
    1ul,            /* guard_band_ddi6 */
    /* dxt_textures: BC1-3 in the Oland's 1D-thin tiles through
     * V9X_VI_TILE_BC, which is GB_TILE_MODE13 in our Carrizo table too:
     * ARRAY_1D_TILED_THIN1, thin micro-tiling (vi_gpu_init_tables.c,
     * Linux's gfx_v8_0.c), step 5 */
    1ul,
    0ul,            /* modulate2x */
    0ul,            /* bump_luminance */
    V9X_D3D_VI_CHUNK_TRIANGLES, /* batch_triangles: the CP's chunk */
    8192ul,         /* indexed_pool_vertices: v9x_d3d_vi_draw_indexed's */
    1ul,            /* indexed_two_units: step 7 */
    /* stencil_bits: D24S8's plane beside the Z24, as the Oland's (step 4):
     * DB_STENCIL_INFO STENCIL_8 in the depth's GB_TILE_MODE5 (vi_3d.c) */
    8ul,
    /* dx9_features: the Oland's whole list, volumes in step 6, so PS 3.0
     * is claimed */
    V9X_D3D_DX9_BLEND | V9X_D3D_DX9_BIAS | V9X_D3D_DX9_SAMPLER |
        V9X_D3D_DX9_SIZE | V9X_D3D_DX9_STENCIL | V9X_D3D_DX9_VOLUME |
        V9X_D3D_DX9_POINT | V9X_D3D_DX9_PS30 | V9X_D3D_DX9_CLIP_PLANES,
    /* alpha_targets: an A8R8G8B8 target's alpha written and read by
     * DESTALPHA, as the Oland's (step 3) */
    1ul,
    1ul,            /* luminance16: 3DMark03's volume format, step 6 */
    0ul,            /* depth32_shift */
    /* color_input: the built PS's V9X_VI_PS_INPUT, as the Cezanne's;
     * without it V9XD9's TexAlpha9Decal read the vertex's green, FF00FC00
     * (t630, boot 8) */
    1ul,
    0ul,            /* specular_fog_program */
    /* cube_textures_off: cubes placed in the Oland's linear layout, eight
     * face slots a level once there are levels (v9x_vi_3d_cube_layout),
     * step 6 */
    0ul
};

/*
 * The Oland's: the same, with two texture stages in one pass, the
 * two-unit PS and si_shader.h's TL2 VS (step 4 of docs\plans\
 * ati-gcn-ps11.md). The core's two-stage conditions hold for all three:
 * clip_in_core 0, and no pixel-centre move to make (pixel_centre_half 0).
 */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_vi_oland_limits = {
    16ul,           /* target_bits_per_pixel */
    32752ul,        /* target_pitch_max */
    V9X_D3D_VI_ROW_ALIGN, /* target_pitch_align: linear-aligned rows */
    8192ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    V9X_D3D_VI_TEXTURE_SIDE_MAX, /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    V9X_D3D_VI_SURFACE_ALIGN, /* texture_align */
    0ul,            /* clip_in_core: the PA's guard band */
    1ul,            /* depth_pitch_own: DB_DEPTH_SIZE takes the pitch */
    0ul,            /* depth_fill_shift */
    1ul,            /* texture_units */
    0ul,            /* pixel_centre_half: the PA samples D3D's centres */
    1ul,            /* depth_tiled: Z16 and Z24 are 1D tiled */
    65504ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits: Z_24 in the low 24 bits */
    0ul,            /* centre_in_engine */
    2ul,            /* texture_stages */
    1ul,            /* guard_band_ddi6 */
    /* DXT1/3/5 as BC1-3 in 1D-thin tiles, which the sampler reads
     * (V9XSICP /ps11:6-8) and linear-aligned BC it does not (step 7 of
     * docs\plans\ati-gcn-ps11.md). */
    1ul,            /* dxt_textures */
    0ul,            /* modulate2x */
    0ul,            /* bump_luminance */
    V9X_D3D_VI_CHUNK_TRIANGLES, /* batch_triangles: the CP's chunk */
    8192ul,         /* indexed_pool_vertices: v9x_d3d_vi_draw_indexed's */
    1ul,            /* indexed_two_units */
    /* stencil_bits: D24S8's stencil plane beside the Z24 (slice 5f4,
     * V9X_D3D_VI_STENCIL_OFFSET) */
    8ul,
    /* dx9_features: slices 5f1, 5f2, 5f3, 5f3b, 5f4, 5f5, 5f6, and the
     * ps_3_0 lowering (5a-5e), so PS 3.0 (5f7) */
    V9X_D3D_DX9_BLEND | V9X_D3D_DX9_BIAS | V9X_D3D_DX9_SAMPLER |
        V9X_D3D_DX9_SIZE | V9X_D3D_DX9_STENCIL | V9X_D3D_DX9_VOLUME |
        V9X_D3D_DX9_POINT | V9X_D3D_DX9_PS30 | V9X_D3D_DX9_CLIP_PLANES,
    /* alpha_targets: an A8R8G8B8 target's alpha written (CB_TARGET_MASK
     * bit 3) and read by DESTALPHA (d3d_vi_map.c), framebuffer alpha for
     * 3DMark03 */
    1ul,
    /* luminance16: L16 as IMG_DATA_FORMAT_16 with an X, X, X, 1 swizzle
     * (v9x_d3d_vi_luminance_format), 3DMark03's volume format */
    1ul,
    0ul,            /* depth32_shift */
    /* color_input: the built PS's V9X_VI_PS_INPUT, measured on the
     * Cezanne (V9XD9 TexAlpha9Decal, boot 227); GCN 1's rewrite takes it
     * (test_cik_shader.c). Unmeasured here. */
    1ul
};

/*
 * The Cezanne's (GFX9, Phase 5b of docs\plans\ati-cezanne-gfx9-3d.md):
 * the Oland's, with the two stages, pixel shaders and DirectX 9 features
 * over si_shader.h's GFX9 MUBUF vertex shaders, in GFX9's layouts: DXT
 * in SW_4KB_S, each chain placed whole (gfx9_standard.h,
 * v9x_d3d_vi_gfx9_bc_chain), since addrlib takes no linear BC texture on
 * GFX9; cubes and volumes in addrlib's linear layers
 * (v9x_d3d_vi_gfx9_layout), a DXT cube or volume not taken; indexed
 * draws with the index type in VGT_INDEX_TYPE (vi_3d.c).
 */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_vi_gfx9_limits = {
    16ul,           /* target_bits_per_pixel */
    32752ul,        /* target_pitch_max */
    V9X_D3D_VI_ROW_ALIGN, /* target_pitch_align: placed at 256 on GFX9 */
    8192ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    V9X_D3D_VI_TEXTURE_SIDE_MAX, /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    V9X_D3D_VI_SURFACE_ALIGN, /* texture_align */
    0ul,            /* clip_in_core: the PA's guard band */
    1ul,            /* depth_pitch_own: DB_DEPTH_SIZE takes the pitch */
    0ul,            /* depth_fill_shift */
    1ul,            /* texture_units */
    0ul,            /* pixel_centre_half: the PA samples D3D's centres */
    1ul,            /* depth_tiled: SW_4KB_Z, converted at Lock */
    65504ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits: Z_24 in the low 24 bits */
    0ul,            /* centre_in_engine */
    2ul,            /* texture_stages: the GFX9 TL2 VS */
    1ul,            /* guard_band_ddi6 */
    1ul,            /* dxt_textures: SW_4KB_S, gfx9_standard.h */
    0ul,            /* modulate2x */
    0ul,            /* bump_luminance */
    V9X_D3D_VI_CHUNK_TRIANGLES, /* batch_triangles: the CP's chunk */
    8192ul,         /* indexed_pool_vertices: v9x_d3d_vi_draw_indexed's */
    1ul,            /* indexed_two_units */
    /* stencil_bits: D24S8's plane after the SW_4KB_Z depth (slice b,
     * v9x_gfx9_zorder_stencil) */
    8ul,
    V9X_D3D_DX9_BLEND | V9X_D3D_DX9_BIAS | V9X_D3D_DX9_SAMPLER |
        V9X_D3D_DX9_SIZE | V9X_D3D_DX9_STENCIL | V9X_D3D_DX9_VOLUME |
        V9X_D3D_DX9_POINT | V9X_D3D_DX9_PS30 | V9X_D3D_DX9_CLIP_PLANES,
    1ul,            /* alpha_targets */
    1ul,            /* luminance16 */
    0ul,            /* depth32_shift */
    1ul,            /* color_input: the built PS's V9X_VI_PS_INPUT */
    0ul,            /* specular_fog_program */
    0ul             /* cube_textures_off: placed as linear layers */
};

/* The T# data format of a texture format the sampler reads, or UNKNOWN. */
static DWORD v9x_d3d_vi_format_of(const V9X_DD_SURFACE_LCL *surface,
                                  DWORD *bytes_out, DWORD *has_alpha,
                                  DWORD *snorm)
{
    const V9X_DDPIXELFORMAT *format;
    v9x_u32 signed_format;
    v9x_u32 signed_bytes;

    *snorm = 0ul;
    if (surface == 0 || surface->lpGbl == 0) {
        return V9X_D3D_VI_TEXTURE_UNKNOWN;
    }
    if ((surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul) {
        format = &surface->lpGbl->ddpfSurface;
    } else {
        format = &v9x_hal->info.vmiData.ddpfDisplay;
    }
    /* DXT1, DXT3 and DXT5 as BC1-3 (step 7), bytes a 4 x 4 block's: the
     * core publishes them where the engine says it places and samples
     * them (dxt_textures). */
    if ((format->dwFlags & V9X_DDPF_FOURCC) != 0ul &&
        (format->dwFourCC == V9X_D3D_VI_FOURCC_DXT1 ||
         format->dwFourCC == V9X_D3D_VI_FOURCC_DXT3 ||
         format->dwFourCC == V9X_D3D_VI_FOURCC_DXT5)) {
        *bytes_out = format->dwFourCC == V9X_D3D_VI_FOURCC_DXT1 ? 8ul : 16ul;
        *has_alpha = 1ul;
        return format->dwFourCC == V9X_D3D_VI_FOURCC_DXT1
                   ? V9X_VI_IMG_FORMAT_BC1
                   : format->dwFourCC == V9X_D3D_VI_FOURCC_DXT3
                         ? V9X_VI_IMG_FORMAT_BC2 : V9X_VI_IMG_FORMAT_BC3;
    }
    /* L16, unsigned, alpha one (limits.luminance16). */
    if (v9x_d3d_vi_luminance_format(format->dwFlags, format->dwFourCC,
                                    format->dwRGBBitCount,
                                    format->dwRBitMask, &signed_format,
                                    &signed_bytes)) {
        *bytes_out = signed_bytes;
        *has_alpha = 0ul;
        return signed_format;
    }
    /* Q8W8V8U8 and V8U8, which the core publishes where pixel shaders run
     * and only a shader stage reads (step 6). */
    if ((format->dwFlags & V9X_DDPF_RGB) == 0ul) {
        if (!v9x_d3d_vi_signed_format(format->dwFlags, format->dwFourCC,
                                      format->dwRGBBitCount,
                                      format->dwRBitMask, format->dwGBitMask,
                                      format->dwBBitMask, &signed_format,
                                      &signed_bytes)) {
            return V9X_D3D_VI_TEXTURE_UNKNOWN;
        }
        *bytes_out = signed_bytes;
        *has_alpha = signed_bytes == 4ul ? 1ul : 0ul;
        *snorm = 1ul;
        return signed_format;
    }
    if (format->dwRGBBitCount == 16ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) == 0ul &&
        format->dwRBitMask == 0x0000f800ul &&
        format->dwGBitMask == 0x000007e0ul &&
        format->dwBBitMask == 0x0000001ful) {
        *bytes_out = 2ul;
        *has_alpha = 0ul;
        return V9X_VI_IMG_FORMAT_5_6_5;
    }
    /* ARGB1555 and ARGB4444, blue in the low bits like every format here:
     * the sampler's x is the low field (vi_3d.h). */
    if (format->dwRGBBitCount == 16ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul &&
        format->dwRBitMask == 0x00007c00ul &&
        format->dwGBitMask == 0x000003e0ul &&
        format->dwBBitMask == 0x0000001ful &&
        format->dwRGBAlphaBitMask == 0x00008000ul) {
        *bytes_out = 2ul;
        *has_alpha = 1ul;
        return V9X_VI_IMG_FORMAT_1_5_5_5;
    }
    if (format->dwRGBBitCount == 16ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul &&
        format->dwRBitMask == 0x00000f00ul &&
        format->dwGBitMask == 0x000000f0ul &&
        format->dwBBitMask == 0x0000000ful &&
        format->dwRGBAlphaBitMask == 0x0000f000ul) {
        *bytes_out = 2ul;
        *has_alpha = 1ul;
        return V9X_VI_IMG_FORMAT_4_4_4_4;
    }
    if (format->dwRGBBitCount == 32ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul &&
        format->dwRBitMask == 0x00ff0000ul &&
        format->dwGBitMask == 0x0000ff00ul &&
        format->dwBBitMask == 0x000000fful &&
        format->dwRGBAlphaBitMask == 0xff000000ul) {
        *bytes_out = 4ul;
        *has_alpha = 1ul;
        return V9X_VI_IMG_FORMAT_8_8_8_8;
    }
    /* XRGB8888: the same layout, its top byte not alpha, so the map has
     * the T# read W as 1 (vi_3d.h, texture_opaque). */
    if (format->dwRGBBitCount == 32ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) == 0ul &&
        format->dwRBitMask == 0x00ff0000ul &&
        format->dwGBitMask == 0x0000ff00ul &&
        format->dwBBitMask == 0x000000fful) {
        *bytes_out = 4ul;
        *has_alpha = 0ul;
        return V9X_VI_IMG_FORMAT_8_8_8_8;
    }
    return V9X_D3D_VI_TEXTURE_UNKNOWN;
}

static int v9x_d3d_vi_texture_format(const V9X_DD_SURFACE_LCL *surface,
                                     DWORD *format_out)
{
    DWORD bytes = 0ul;
    DWORD has_alpha = 0ul;
    DWORD snorm;

    if (format_out == 0) {
        return 0;
    }
    *format_out = v9x_d3d_vi_format_of(surface, &bytes, &has_alpha, &snorm);
    return *format_out != V9X_D3D_VI_TEXTURE_UNKNOWN;
}

/*
 * What d3d_vi_map.c accepts: Z and alpha tests with every function, the
 * blend factors without destination alpha, flat and Gouraud colour and
 * specular, vertex and table fog by the factor the core leaves in the
 * specular alpha, textures in RGB565, ARGB1555, ARGB4444, ARGB8888 and
 * XRGB8888 with point and bilinear filters, wrap, mirror and clamp, colour
 * keys, DECAL, DECALALPHA, COPY, MODULATE and MODULATEALPHA, and mip chains with every
 * Direct3D mip filter.
 */
static void v9x_d3d_vi_describe_caps(V9X_DD_SHARED *shared)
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
        V9X_D3DDEVCAPS_DRAWPRIMTLVERTEX;
    shared->d3d_global.hwCaps.dtcTransformCaps.dwSize =
        sizeof(V9X_D3DTRANSFORMCAPS);
    shared->d3d_global.hwCaps.dlcLightingCaps.dwSize =
        sizeof(V9X_D3DLIGHTINGCAPS);
    shared->d3d_global.hwCaps.dpcLineCaps.dwSize = sizeof(V9X_D3DPRIMCAPS);

    tri = &shared->d3d_global.hwCaps.dpcTriCaps;
    tri->dwSize = sizeof(V9X_D3DPRIMCAPS);
    tri->dwMiscCaps = V9X_D3DPMISCCAPS_CULLNONE | V9X_D3DPMISCCAPS_CULLCW |
                      V9X_D3DPMISCCAPS_CULLCCW | V9X_D3DPMISCCAPS_MASKZ;
    tri->dwRasterCaps = V9X_D3DPRASTERCAPS_ZTEST |
                        V9X_D3DPRASTERCAPS_SUBPIXEL |
                        V9X_D3DPRASTERCAPS_FOGVERTEX |
                        V9X_D3DPRASTERCAPS_FOGTABLE;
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
                         V9X_D3DPTEXTURECAPS_ALPHA |
                         V9X_D3DPTEXTURECAPS_TRANSPARENCY;
    tri->dwTextureFilterCaps = V9X_D3DPTFILTERCAPS_NEAREST |
                               V9X_D3DPTFILTERCAPS_LINEAR |
                               V9X_D3DPTFILTERCAPS_MIPNEAREST |
                               V9X_D3DPTFILTERCAPS_MIPLINEAR |
                               V9X_D3DPTFILTERCAPS_LINEARMIPNEAREST |
                               V9X_D3DPTFILTERCAPS_LINEARMIPLINEAR;
    tri->dwTextureBlendCaps = V9X_D3DPTBLENDCAPS_DECAL |
                              V9X_D3DPTBLENDCAPS_DECALALPHA |
                              V9X_D3DPTBLENDCAPS_MODULATE |
                              V9X_D3DPTBLENDCAPS_MODULATEALPHA |
                              V9X_D3DPTBLENDCAPS_COPY;
    tri->dwTextureAddressCaps = V9X_D3DPTADDRESSCAPS_WRAP |
                                V9X_D3DPTADDRESSCAPS_MIRROR |
                                V9X_D3DPTADDRESSCAPS_CLAMP;

    shared->d3d_extended_caps.dwSize = sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS);
    shared->d3d_extended_caps.dwMinTextureWidth =
        v9x_d3d_vi_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureWidth =
        v9x_d3d_vi_limits.texture_size_max;
    shared->d3d_extended_caps.dwMinTextureHeight =
        v9x_d3d_vi_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureHeight =
        v9x_d3d_vi_limits.texture_size_max;
    shared->d3d_extended_caps.dwMinStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMaxStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMinStippleHeight = 0ul;
    shared->d3d_extended_caps.dwMaxStippleHeight = 0ul;
    /* 16 and 32 bpp targets; depth Z16 or Z24 in a 32-bit cell at both
     * (depth32_bits). Without the 32-bit one, Direct3D 8 had no depth
     * format to match an X8R8G8B8 target, and UT2004 stopped at its
     * device setup on the Oland (docs\decisions\
     * 2026-11-20-gcn-z24-depth.md). */
    shared->d3d_global.hwCaps.dwDeviceRenderBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;
    shared->d3d_global.hwCaps.dwDeviceZBufferBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;

    /* RGB565, ARGB1555, ARGB4444, ARGB8888, as Cedar's list, and XRGB8888
     * as the Intel engines offer it. */
    for (index = 0ul; index < 5ul; ++index) {
        V9X_DDPIXELFORMAT *pf = &shared->texture_formats[index].ddpfPixelFormat;

        shared->texture_formats[index].dwSize = sizeof(V9X_DDSURFACEDESC);
        shared->texture_formats[index].dwFlags =
            V9X_DDSD_CAPS | V9X_DDSD_PIXELFORMAT;
        shared->texture_formats[index].ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
        pf->dwSize = sizeof(V9X_DDPIXELFORMAT);
        pf->dwFlags = V9X_DDPF_RGB | V9X_DDPF_ALPHAPIXELS;
        pf->dwRGBBitCount = 16ul;
    }
    shared->texture_formats[0].ddpfPixelFormat.dwFlags = V9X_DDPF_RGB;
    shared->texture_formats[0].ddpfPixelFormat.dwRBitMask = 0x0000f800ul;
    shared->texture_formats[0].ddpfPixelFormat.dwGBitMask = 0x000007e0ul;
    shared->texture_formats[0].ddpfPixelFormat.dwBBitMask = 0x0000001ful;
    shared->texture_formats[0].ddpfPixelFormat.dwRGBAlphaBitMask = 0ul;
    shared->texture_formats[1].ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
    shared->texture_formats[1].ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
    shared->texture_formats[1].ddpfPixelFormat.dwBBitMask = 0x0000001ful;
    shared->texture_formats[1].ddpfPixelFormat.dwRGBAlphaBitMask =
        0x00008000ul;
    shared->texture_formats[2].ddpfPixelFormat.dwRBitMask = 0x00000f00ul;
    shared->texture_formats[2].ddpfPixelFormat.dwGBitMask = 0x000000f0ul;
    shared->texture_formats[2].ddpfPixelFormat.dwBBitMask = 0x0000000ful;
    shared->texture_formats[2].ddpfPixelFormat.dwRGBAlphaBitMask =
        0x0000f000ul;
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

static int v9x_d3d_vi_ready(void)
{
    return v9x_vi_cp_ready();
}

/* Oland (GFX6): every stream in the builders' GFX6 mode, and the built
 * pixel shaders rewritten for SI (vi_3d.h, cik_shader.h). */
static int v9x_d3d_vi_gfx6(void)
{
    return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_VI_OLAND) != 0ul;
}

/* The Cezanne (GFX9): every stream in the builders' GFX9 mode (vi_3d.h),
 * and built pixel shaders read v#[aL] through GPR index mode
 * (vi_ps20.h). */
static int v9x_d3d_vi_gfx9(void)
{
    return v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_SOC15;
}

/* A map's result on the Cezanne: GFX9's texture and depth rules over it
 * (v9x_d3d_vi_map_gfx9); elsewhere, or once refused, as it was. */
static v9x_u32 v9x_d3d_vi_gfx9_pass(v9x_u32 reason,
                                    struct v9x_vi_tl_draw *out)
{
    if (reason != V9X_D3D_VI_REFUSE_NONE || !v9x_d3d_vi_gfx9()) {
        return reason;
    }
    return v9x_d3d_vi_map_gfx9(out);
}

/* The Carrizo (GFX8): the builders' default mode, GCN 3 words as built.
 * Mullins shares the engine type and is told by its identity bit. */
static int v9x_d3d_vi_gfx8(void)
{
    return v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_VI &&
           (v9x_hal->engine.engine_caps &
            (V9X_DD_ENGINE_CAP_VI_OLAND | V9X_DD_ENGINE_CAP_VI_MULLINS)) ==
               0ul;
}

/* Mullins (GFX7): GFX8's registers and packets, and GCN 2's shader words,
 * which are SI's for everything but FLAT (cik_shader.h). */
static int v9x_d3d_vi_gfx7(void)
{
    return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_VI_MULLINS) !=
           0ul;
}

/* Built GCN 3 words into the chip's: SI's on the Oland, GCN 2's on
 * Mullins, left as built elsewhere. Nonzero on success; on a refusal the
 * words must not be used. */
static int v9x_d3d_vi_chip_words(v9x_u32 *words, v9x_u32 count)
{
    if (v9x_d3d_vi_gfx6()) {
        return v9x_si_shader_from_vi(words, count, 0) == V9X_STATUS_OK;
    }
    if (v9x_d3d_vi_gfx7()) {
        return v9x_cik_shader_from_vi(words, count, 0) == V9X_STATUS_OK;
    }
    return 1;
}

/* A V# draw names it (vertex_resource, vi_3d.h) on GFX7, 8 and 9; GFX6
 * reads through one always. */
static v9x_u32 v9x_d3d_vi_vertex_resource(void)
{
    return v9x_d3d_vi_gfx6() ? 0ul : 1ul;
}

/* The vertex shaders that read through a V# (si_shader.h: TL2, wide,
 * wide9) exist for this chip: SI's words on the Oland and Mullins, GFX9's
 * on the Cezanne and the Carrizo, which runs them as GCN 3's (vi_cp.c).
 * Two units and pixel shaders need them. */
static int v9x_d3d_vi_mubuf(void)
{
    return v9x_d3d_vi_gfx6() || v9x_d3d_vi_gfx7() || v9x_d3d_vi_gfx8() ||
           v9x_d3d_vi_gfx9();
}

static void v9x_d3d_vi_stream_init(struct v9x_vi_pm4 *stream)
{
    v9x_vi_pm4_init(stream, v9x_d3d_vi_stream, V9X_D3D_VI_STREAM_DWORDS);
    stream->gfx6 = v9x_d3d_vi_gfx6() ? 1ul : 0ul;
    stream->gfx7 = v9x_d3d_vi_gfx7() ? 1ul : 0ul;
    stream->gfx9 = v9x_d3d_vi_gfx9() ? 1ul : 0ul;
    /* Every stream built here goes to v9x_vi_cp_submit_open, or is
     * dropped: register writes the GPU already holds are left out. */
    stream->shadow = v9x_vi_cp_shadow_attach();
}

/*
 * A chain's levels as the sampler finds them from the base, for a texture
 * of format (V9X_VI_IMG_FORMAT_*) and bytes (a texel's, or a BC block's):
 * v9x_vi_3d_mip_layout's linear-aligned levels, or for DXT
 * v9x_vi_3d_bc_layout's 1D-thin ones. Offsets and each level's lPitch in
 * bytes (a BC level's is its blocks across times the block's bytes);
 * nonzero on success.
 */
static int v9x_d3d_vi_chain_layout(DWORD format, DWORD bytes, DWORD width,
                                   DWORD height, DWORD levels,
                                   v9x_u32 *offsets, v9x_u32 *pitch_bytes,
                                   v9x_u32 *total)
{
    v9x_u32 sizes[V9X_VI_MIP_LEVELS_MAX];
    DWORD level;

    /* GFX9: addrlib's linear layout, pitches already in bytes; DXT in
     * SW_4KB_S, always its whole chain whatever `levels` asks for, so
     * every level's lPitch is the chain's pitch in blocks times a block's
     * bytes (v9x_d3d_vi_gfx9_bc_chain; the map and the resolve take the
     * same layout). */
    if (v9x_d3d_vi_gfx9() && V9X_VI_IMG_FORMAT_IS_BC(format)) {
        v9x_u32 full;
        v9x_u32 chain_pitch;
        v9x_u32 field;

        if (v9x_d3d_vi_gfx9_bc_chain(bytes, width, height, &full, offsets,
                                     &chain_pitch, &field, total) ==
                V9X_FALSE ||
            levels > full) {
            return 0;
        }
        for (level = 0ul; level < levels; ++level) {
            pitch_bytes[level] = chain_pitch * bytes;
        }
        return 1;
    }
    if (v9x_d3d_vi_gfx9()) {
        return v9x_d3d_vi_gfx9_linear_chain(bytes, width, height, levels,
                                            offsets, pitch_bytes, total) ==
               V9X_TRUE;
    }
    if (V9X_VI_IMG_FORMAT_IS_BC(format)) {
        if (!v9x_vi_3d_bc_layout(bytes, width, height, levels, offsets, sizes,
                                 pitch_bytes, total)) {
            return 0;
        }
    } else if (!v9x_vi_3d_mip_layout(bytes, width, height, levels, offsets,
                                     pitch_bytes, total)) {
        return 0;
    }
    for (level = 0ul; level < levels; ++level) {
        pitch_bytes[level] *= bytes;
    }
    return 1;
}

/* A level's pitch in texels from its lPitch: a BC level's lPitch is its
 * blocks across times the block's bytes. */
static DWORD v9x_d3d_vi_pitch_texels(DWORD format, DWORD bytes, LONG pitch)
{
    return V9X_VI_IMG_FORMAT_IS_BC(format) ? (DWORD)pitch / bytes * 4ul
                                           : (DWORD)pitch / bytes;
}

/*
 * A mip chain's levels, counted as far as each sits where
 * v9x_d3d_vi_chain_layout puts it - create_surface placed it there in one
 * block - with level 0's pitch the layout's, as Cedar's are. The first
 * attached level that is not ends the chain; a chain of one is no chain.
 */
static void v9x_d3d_vi_resolve_chain(const V9X_DD_SURFACE_LCL *surface,
                                     DWORD bytes, V9X_D3D_VI_TEXTURE *texture)
{
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 total;
    const V9X_DD_SURFACE_LCL *level = surface;
    DWORD longest = texture->width > texture->height ? texture->width
                                                     : texture->height;
    DWORD possible = 1ul;
    DWORD found = 1ul;

    ++v9x_hal->d3d_diagnostics.mip_chain_checks;
    while (longest > 1ul && possible < V9X_VI_MIP_LEVELS_MAX) {
        longest >>= 1;
        ++possible;
    }
    if (!v9x_d3d_vi_chain_layout(texture->format, bytes, texture->width,
                                 texture->height, possible, offsets, pitches,
                                 &total) ||
        texture->pitch_texels !=
            v9x_d3d_vi_pitch_texels(texture->format, bytes,
                                    (LONG)pitches[0])) {
        return;
    }
    while (found < possible) {
        const V9X_DD_ATTACH_NODE *node =
            (const V9X_DD_ATTACH_NODE *)level->lpAttachList;
        const V9X_DD_SURFACE_LCL *next = 0;

        while (node != 0) {
            if (node->object != 0 && node->object != level &&
                (node->object->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
                next = node->object;
                break;
            }
            node = node->next;
        }
        if (next == 0 || next->lpGbl == 0 ||
            v9x_surface_offset(next) != texture->offset + offsets[found] ||
            (DWORD)next->lpGbl->lPitch != pitches[found]) {
            /* Where the level was and where the layout wanted it, and its
             * pitch beside the layout's (MipGapExpected, MipGapActual,
             * D3dMipChainDelta in V9XTRACE). */
            if (next != 0) {
                ++v9x_hal->d3d_diagnostics.mip_gap_shape;
                v9x_hal->d3d_diagnostics.mip_gap_expected =
                    texture->offset + offsets[found];
                v9x_hal->d3d_diagnostics.mip_gap_actual =
                    next->lpGbl != 0 ? v9x_surface_offset(next) : 0ul;
                v9x_hal->d3d_diagnostics.mip_chain_delta =
                    (next->lpGbl != 0 ?
                     ((DWORD)next->lpGbl->lPitch << 16) : 0ul) |
                    (pitches[found] & 0xfffful);
            }
            break;
        }
        ++found;
        level = next;
    }
    v9x_hal->d3d_diagnostics.mip_chain_levels = found;
    texture->levels = found;
}

/*
 * Cubes, step 6 of docs\plans\ati-gcn-ps11.md, as the HD 4600's step 5c
 * (d3d_hsw.c). The Direct3D 8 runtime hands a video-memory cube to
 * CreateSurface whole: six faces in D3DCUBEMAP_FACES order, each face's
 * top and then its levels, each surface naming its face in DDSCAPS2 (the
 * 4570, boot 131). The sampler reads a cube as one surface of six array
 * slices, so create_surface places it as one block in
 * v9x_vi_3d_cube_layout's order, each surface found by its face bit and its
 * edge. The block starts with +X's top, which CreateSurfaceEx names and a
 * texture record carries; the cube is remembered by that offset, and a
 * texture there samples as a cube. HAL statics are shared by every
 * process, as video memory is.
 */
#define V9X_D3D_VI_CUBES 64ul

typedef struct v9x_d3d_vi_cube {
    DWORD base;                 /* +X top's offset; 0 for a free slot */
    DWORD side;
    DWORD levels;
} V9X_D3D_VI_CUBE;

static V9X_D3D_VI_CUBE v9x_d3d_vi_cubes[V9X_D3D_VI_CUBES];

/* The placed cube whose +X top is at offset, or null. */
static const V9X_D3D_VI_CUBE *v9x_d3d_vi_cube_at(DWORD offset)
{
    DWORD n;

    for (n = 0ul; offset != 0ul && n < V9X_D3D_VI_CUBES; ++n) {
        if (v9x_d3d_vi_cubes[n].base == offset) {
            return &v9x_d3d_vi_cubes[n];
        }
    }
    return 0;
}

/*
 * Volumes (slice 5f5), remembered as cubes are: level 0's offset, its
 * depth and the chain's levels, so a texture there samples as a volume.
 * MaxVolumeExtent's side, 256: the claim, well inside the T#'s 8192.
 */
#define V9X_D3D_VI_VOLUMES       64ul
#define V9X_D3D_VI_VOLUME_EXTENT 256ul

typedef struct v9x_d3d_vi_volume {
    DWORD base;                 /* level 0's offset; 0 for a free slot */
    DWORD depth;
    DWORD levels;
} V9X_D3D_VI_VOLUME;

static V9X_D3D_VI_VOLUME v9x_d3d_vi_volumes[V9X_D3D_VI_VOLUMES];

/* The placed volume whose level 0 is at offset, or null. */
static V9X_D3D_VI_VOLUME *v9x_d3d_vi_volume_at(DWORD offset)
{
    DWORD n;

    for (n = 0ul; offset != 0ul && n < V9X_D3D_VI_VOLUMES; ++n) {
        if (v9x_d3d_vi_volumes[n].base == offset) {
            return &v9x_d3d_vi_volumes[n];
        }
    }
    return 0;
}

/* A surface's DDSCAPS2, from its DDRAWI_DDRAWSURFACE_MORE; the runtime's
 * own halves are live while CreateSurface runs. */
static DWORD v9x_d3d_vi_caps2(const V9X_DD_SURFACE_LCL *surface)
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

/*
 * DirectX 9 lightweight mip chains (V9X_DDSCAPS3_LIGHTWEIGHTMIPMAP): a top
 * that create_surface placed with room for dwMipMapCount levels, in
 * v9x_d3d_vi_chain_layout's order, remembered by the top's offset with its
 * level count. The levels have no surfaces, so neither the attachment walk
 * nor DirectDraw can find them; the sampler finds them from this record,
 * and the core's TEXBLT fills them through v9x_d3d_vi_texture_level.
 * Hashed by offset (256-aligned) into a window of slots, so a draw's
 * lookup is a fixed few compares however many textures there are. A
 * chain with no free slot in its window is placed as its top alone, as
 * before this record. Shared by every process, as video memory is.
 */
#define V9X_D3D_VI_CHAINS        1024ul
#define V9X_D3D_VI_CHAIN_WINDOW  8ul

typedef struct v9x_d3d_vi_chain {
    DWORD base;                 /* the top's offset; 0 for a free slot */
    DWORD levels;
} V9X_D3D_VI_CHAIN;

static V9X_D3D_VI_CHAIN v9x_d3d_vi_chains[V9X_D3D_VI_CHAINS];

static DWORD v9x_d3d_vi_chain_slot(DWORD offset, DWORD probe)
{
    return ((offset >> 8) + probe) & (V9X_D3D_VI_CHAINS - 1ul);
}

/* The lightweight chain whose top is at offset, or null. */
static V9X_D3D_VI_CHAIN *v9x_d3d_vi_chain_at(DWORD offset)
{
    DWORD probe;

    for (probe = 0ul; offset != 0ul && probe < V9X_D3D_VI_CHAIN_WINDOW;
         ++probe) {
        V9X_D3D_VI_CHAIN *chain =
            &v9x_d3d_vi_chains[v9x_d3d_vi_chain_slot(offset, probe)];

        if (chain->base == offset) {
            return chain;
        }
    }
    return 0;
}

/* A free slot in offset's window, or null. */
static V9X_D3D_VI_CHAIN *v9x_d3d_vi_chain_free(DWORD offset)
{
    DWORD probe;

    for (probe = 0ul; probe < V9X_D3D_VI_CHAIN_WINDOW; ++probe) {
        V9X_D3D_VI_CHAIN *chain =
            &v9x_d3d_vi_chains[v9x_d3d_vi_chain_slot(offset, probe)];

        if (chain->base == 0ul) {
            return chain;
        }
    }
    return 0;
}

/*
 * The levels of a lightweight chain whose top is surface: every level its
 * edges allow, down to 1 x 1, when its DDRAWI_DDRAWSURFACE_MORE's DDSCAPS3
 * marks it lightweight; 0 for any other surface. Windows 98's DirectDraw
 * passes no count: dwMipMapCount there and in the surface description are
 * 0, DDSD_MIPMAPCOUNT clear (the 4570). It needs none, because d3d9.dll
 * makes a texture lightweight only when its levels are the whole chain
 * (004A0270, Levels equal to the edges' count). A nonzero dwMipMapCount
 * is taken when it is smaller, as a runtime that sends one means it.
 */
static DWORD v9x_d3d_vi_lightweight_levels(const V9X_DD_SURFACE_LCL *surface,
                                           DWORD width, DWORD height)
{
    const BYTE *more;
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
    while (longest > 1ul && possible < V9X_VI_MIP_LEVELS_MAX) {
        longest >>= 1;
        ++possible;
    }
    count = *(const DWORD *)(more + V9X_DD_SURFACE_MORE_MIPMAPCOUNT);
    return count != 0ul && count < possible ? count : possible;
}

/* The face a surface's DDSCAPS2 names, 0-5 from +X, or 6 for none or
 * more than one. */
static DWORD v9x_d3d_vi_cube_face(DWORD caps2)
{
    DWORD bits = caps2 & V9X_DDSCAPS2_CUBEMAP_ALLFACES;
    DWORD face;

    for (face = 0ul; face < V9X_VI_CUBE_FACES; ++face) {
        if (bits == (0x400ul << face)) {
            return face;
        }
    }
    return V9X_VI_CUBE_FACES;
}

/* The bound texture's level 0 as the map takes it. */
static void v9x_d3d_vi_resolve_texture(const V9X_R3D_TEXTURE *sampler,
                                       V9X_D3D_VI_TEXTURE *texture)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)sampler->object;
    const V9X_D3D_VI_CUBE *cube;
    const V9X_D3D_VI_CHAIN *chain;
    const V9X_D3D_VI_VOLUME *volume;
    DWORD bytes = 0ul;
    DWORD has_alpha = 0ul;
    DWORD snorm = 0ul;
    DWORD offset;

    texture->format = V9X_D3D_VI_TEXTURE_UNKNOWN;
    texture->has_key = 0ul;
    texture->key = 0ul;
    texture->cube = 0ul;
    texture->snorm = 0ul;
    texture->volume = 0ul;
    texture->depth = 0ul;
    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        surface->lpGbl->lPitch <= 0l) {
        return;
    }
    offset = v9x_surface_offset(surface);
    if (offset == 0xfffffffful) {
        return;
    }
    texture->format = v9x_d3d_vi_format_of(surface, &bytes, &has_alpha,
                                           &snorm);
    if (texture->format == V9X_D3D_VI_TEXTURE_UNKNOWN) {
        return;
    }
    /* A DXT surface DirectDraw placed (its heap named: the engine's
     * placements leave lpVidMemHeap, dwBlockSizeX, null) is linear, not in
     * the tiles the sampler reads, and its lPitch a linear size. */
    if (V9X_VI_IMG_FORMAT_IS_BC(texture->format) &&
        surface->lpGbl->dwBlockSizeX != 0ul) {
        texture->format = V9X_D3D_VI_TEXTURE_UNKNOWN;
        return;
    }
    texture->snorm = snorm;
    texture->has_alpha = has_alpha;
    texture->width = (DWORD)surface->lpGbl->wWidth;
    texture->height = (DWORD)surface->lpGbl->wHeight;
    texture->pitch_texels = v9x_d3d_vi_pitch_texels(texture->format, bytes,
                                                    surface->lpGbl->lPitch);
    texture->offset = offset;
    texture->levels = 1ul;
    /* GFX9 DXT: the T# names the chain's base, which is level 0's start
     * less its place in the chain (2 KiB into the block when the whole
     * chain sits in one block's mip tail; v9x_d3d_vi_gfx9_bc_chain). */
    if (v9x_d3d_vi_gfx9() && V9X_VI_IMG_FORMAT_IS_BC(texture->format)) {
        v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
        v9x_u32 full;
        v9x_u32 chain_pitch;
        v9x_u32 field;
        v9x_u32 slice;

        if (v9x_d3d_vi_gfx9_bc_chain(bytes, texture->width, texture->height,
                                     &full, offsets, &chain_pitch, &field,
                                     &slice) == V9X_FALSE ||
            offset < offsets[0]) {
            texture->format = V9X_D3D_VI_TEXTURE_UNKNOWN;
            return;
        }
        texture->offset = offset - offsets[0];
    }
    if ((surface->dwFlags & V9X_DDRAWISURF_HASCKEYSRCBLT) != 0ul) {
        texture->has_key = 1ul;
        texture->key = surface->ddckCKSrcBltLow;
    }
    /* A cube's other faces are attached to its +X top like levels, so its
     * levels come from the placement, not a walk of the attachments. */
    /* By the chain's base (texture->offset), which is +X top's offset
     * but for a GFX9 DXT chain in one block's mip tail. */
    cube = v9x_d3d_vi_cube_at(texture->offset);
    if (cube != 0) {
        texture->cube = 1ul;
        texture->levels = cube->levels;
        /* A GFX9 linear cube is sampled at level 0 alone: where the
         * sampler finds its level 1 is unmeasured
         * (v9x_d3d_vi_gfx9_cube_layout). */
        if (v9x_d3d_vi_gfx9() && !V9X_VI_IMG_FORMAT_IS_BC(texture->format)) {
            texture->levels = 1ul;
        }
        return;
    }
    /* A volume (slice 5f5): its depth and levels from the placement. */
    volume = v9x_d3d_vi_volume_at(offset);
    if (volume != 0) {
        texture->volume = 1ul;
        texture->depth = volume->depth;
        texture->levels = volume->levels;
        return;
    }
    chain = v9x_d3d_vi_chain_at(offset);
    if (chain != 0) {
        texture->levels = chain->levels;
        return;
    }
    if ((surface->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
        v9x_d3d_vi_resolve_chain(surface, bytes, texture);
    }
}

static DWORD v9x_d3d_vi_depth_bytes(const V9X_R3D_DRAW *draw)
{
    const V9X_DD_SURFACE_LCL *depth =
        (const V9X_DD_SURFACE_LCL *)draw->depth.object;

    if (depth == 0) {
        return 0ul;
    }
    return v9x_d3d_depth_bytes_per_pixel(depth);
}

/* A refused draw by reason, in the shared policy counters (V9XTRACE's
 * M64PolicyNN), as the other engines count their own. */
static void v9x_d3d_vi_count_refusal(const V9X_R3D_DRAW *draw, v9x_u32 reason)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;

    diagnostics->m64_policy_last = reason;
    if (reason < 20ul) {
        ++diagnostics->m64_policy_counts[reason];
    }
    if (reason == V9X_D3D_VI_REFUSE_TEXTURE_OP && draw->texture.op < 32ul) {
        diagnostics->m64_texop_refused_mask |= 1ul << draw->texture.op;
    }
    if (reason == V9X_D3D_VI_REFUSE_BLEND) {
        diagnostics->blend_last_pair =
            (draw->src_blend << 16) | (draw->dst_blend & 0xfffful);
    }
}

/* The draw's mapping. unit1 takes a two-unit draw's second unit on the
 * Oland, the one chip whose limits claim two stages; elsewhere it is not
 * passed and such a draw is refused. */
static v9x_u32 v9x_d3d_vi_map(const V9X_R3D_DRAW *draw,
                              struct v9x_vi_tl_draw *out,
                              struct v9x_vi_tl_draw *unit1, v9x_u32 *ps,
                              struct v9x_vi_d3d_ps *built)
{
    V9X_D3D_VI_TEXTURE texture;
    V9X_D3D_VI_TEXTURE texture1;
    DWORD high;
    DWORD heap_low;
    v9x_u32 reason;
    int two = v9x_d3d_vi_mubuf();

    /* Every address in the batch is the heap's or the window's: without
     * them located the batch would point at the wrong memory. */
    if (!v9x_vi_cp_addresses(&high, &heap_low)) {
        return V9X_D3D_VI_REFUSE_ADDRESS;
    }
    texture.format = V9X_D3D_VI_TEXTURE_UNKNOWN;
    texture.levels = 1ul;
    texture1.format = V9X_D3D_VI_TEXTURE_UNKNOWN;
    texture1.levels = 1ul;
    if (draw->texture.object != 0) {
        v9x_d3d_vi_resolve_texture(&draw->texture, &texture);
    }
    if (two && draw->texture1.object != 0) {
        v9x_d3d_vi_resolve_texture(&draw->texture1, &texture1);
    }
    reason = v9x_d3d_vi_gfx9_pass(
        v9x_d3d_vi_map_draw(draw, &texture, two ? &texture1 : 0, high,
                            heap_low, v9x_d3d_vi_depth_bytes(draw), out,
                            two ? unit1 : 0, ps, built),
        out);
    /* Unit 1's texture by the same GFX9 rules (its T# goes into the
     * two-unit table, v9x_vi_3d_texture_sharps). */
    if (reason == V9X_D3D_VI_REFUSE_NONE && two && unit1 != 0 &&
        unit1->texture_low != 0ul) {
        reason = v9x_d3d_vi_gfx9_pass(reason, unit1);
    }
    return reason;
}

static int v9x_d3d_vi_accepts(const V9X_R3D_DRAW *draw)
{
    struct v9x_vi_tl_draw out;
    struct v9x_vi_tl_draw unit1;
    struct v9x_vi_d3d_ps built;
    v9x_u32 ps;
    v9x_u32 reason;

    if (draw == 0 || v9x_hal == 0) {
        return 0;
    }
    reason = v9x_d3d_vi_map(draw, &out, &unit1, &ps, &built);
    if (reason != V9X_D3D_VI_REFUSE_NONE && reason < 20ul) {
        ++v9x_hal->d3d_diagnostics.m64_accept_policy[reason];
    }
    return reason == V9X_D3D_VI_REFUSE_NONE;
}

/* The built PS of the draw in hand (vi_shader.h). */
static v9x_u32 v9x_d3d_vi_built_ps[V9X_VI_D3D_PS_DWORDS_MAX];

/*
 * A run of triangles, in batches of at most V9X_D3D_VI_CHUNK_TRIANGLES:
 * each batch's vertices copied into the CP's arena as they are, then the
 * TL draw's state, the draw and its fence. A built PS goes into the arena
 * ahead of each batch's vertices, as Cedar's lit PS does: its constants
 * are in its code, and the arena is the only space not reused before the
 * GPU has read it.
 */
/*
 * A draw into the buffer the last flip is taking off the screen, while
 * that flip is pending, waits for it on the CPU: flips are queued behind
 * their frame (eg_scanout.c), so the panel may still be showing this
 * buffer while the frame after it is being built. A triple-buffered
 * application never draws there; a double-buffered one waits here as it
 * used to wait in Flip. A wait that runs out goes ahead, as elsewhere.
 */
static void v9x_d3d_vi_flip_guard(const V9X_R3D_DRAW *draw)
{
    int waited;

    if (draw->target.offset != v9x_present_retiring_offset() ||
        !v9x_flip_pending()) {
        return;
    }
    waited = v9x_flip_wait_done();
    ++v9x_hal->d3d_diagnostics.draws_flip_waited;
    if (waited == V9X_FLIP_WAIT_TIMEOUT) {
        ++v9x_hal->d3d_diagnostics.draws_flip_wait_timeouts;
    }
}

/* A draw's state once mapped (v9x_d3d_vi_prepare): the TL draw, unit 1's,
 * the two-unit table and the built PS's length (0: a slot's PS). */
typedef struct v9x_d3d_vi_prepared {
    struct v9x_vi_tl_draw state;
    struct v9x_vi_tl_draw unit1;
    DWORD table[V9X_VI_TWO_UNIT_TABLE_DWORDS];
    DWORD ps_dwords;
    int two_units;
} V9X_D3D_VI_PREPARED;

/* The draw mapped to the TL draw's state, its built PS made, the two-unit
 * table filled, and a texture drawn into since the group's last fence
 * flushed first (vi_cp.c). Zero when the draw is refused. */
static int v9x_d3d_vi_prepare(const V9X_R3D_DRAW *draw,
                              V9X_D3D_VI_PREPARED *p)
{
    struct v9x_vi_d3d_ps built;
    DWORD sampled0;
    v9x_u32 ps;
    v9x_u32 reason;

    p->ps_dwords = 0ul;
    p->two_units = 0;
    reason = v9x_d3d_vi_map(draw, &p->state, &p->unit1, &ps, &built);
    if (reason != V9X_D3D_VI_REFUSE_NONE) {
        v9x_d3d_vi_count_refusal(draw, reason);
        return 0;
    }
    p->state.vs_low = v9x_vi_cp_shader_low(V9X_VI_CP_SLOT_VS);
    if (ps == V9X_D3D_VI_PS_BUILT) {
        p->ps_dwords = v9x_vi_shader_d3d_ps_built(&built,
                                                  v9x_d3d_vi_built_ps);
        /* GCN 1 and 2: the built shader is rewritten in place, and one
         * the translation refuses goes to the software path. */
        if (!v9x_d3d_vi_chip_words(v9x_d3d_vi_built_ps, p->ps_dwords)) {
            return 0;
        }
    } else {
        p->state.ps_low = v9x_vi_cp_shader_low(v9x_d3d_vi_ps_slot[ps]);
    }
    sampled0 = p->state.texture_low;
    /* Two units (where v9x_d3d_vi_mubuf, v9x_d3d_vi_map): both units'
     * descriptors into the table the PS loads, which goes into the arena
     * with each batch; the TL2 VS, and unit 1's pairs as a second
     * stream. */
    if (ps == V9X_D3D_VI_PS_BUILT && built.two_units != 0ul) {
        p->two_units = 1;
        /* Unit 1's border is entry 1 (v9x_d3d_vi_put_program). */
        p->unit1.texture_border_ptr = 1ul;
        v9x_vi_3d_texture_sharps(&p->state, p->table + V9X_VI_TWO_UNIT_T0);
        v9x_vi_3d_texture_sharps(&p->unit1, p->table + V9X_VI_TWO_UNIT_T1);
        p->state.texture_low = 0ul;
        p->state.ps_sgprs = V9X_VI_TWO_UNIT_PS_SGPRS;
        p->state.params = V9X_D3D_VI_TWO_UNIT_PARAMS;
        p->state.vs_low = v9x_vi_cp_shader_low(V9X_VI_CP_SLOT_VS2);
        p->state.vs_vgprs = V9X_SI_TL2_VS_VGPRS;
        p->state.vertex1_stride = V9X_SI_TL2_STREAM_BYTES;
        p->state.vertex_resource = v9x_d3d_vi_vertex_resource();
    }
    p->state.shader_high = p->state.target_high;
    p->state.vertex_high = p->state.target_high;
    p->state.fence_high = p->state.target_high;
    p->state.no_fence = 1ul;
    return v9x_vi_cp_before_read(sampled0) &&
           (!p->two_units || v9x_vi_cp_before_read(p->unit1.texture_low));
}

/* count dwords into the arena, pad bytes after them left unwritten; its
 * GPU low half, or 0. */
static DWORD v9x_d3d_vi_arena_copy(const v9x_u32 *words, DWORD count,
                                   DWORD pad)
{
    volatile DWORD *linear;
    DWORD gpu_low;
    DWORD index;

    if (!v9x_vi_cp_vertex_space(count * 4ul + pad, &linear, &gpu_low)) {
        return 0ul;
    }
    for (index = 0ul; index < count; ++index) {
        linear[index] = words[index];
    }
    return gpu_low;
}

/*
 * Shader code and constant tables copied into the arena, kept for the
 * draws after: a pixel shader's code, its constants and the fetch VS were
 * copied with every draw, the largest part of a draw's 20-31 us on the
 * t630 (docs\decisions\2026-12-21-gcn-per-draw-cost.md), while a run of
 * draws sends the same ones. A copy is used again only under the arena
 * epoch it was made in (v9x_vi_cp_vertex_epoch says why).
 *
 * Shader code is known by where it is and the code generation: the
 * caches that build it (the 1.x and 2.0 entries, the fetch VS slots)
 * bump the generation before they write, so code at the same place under
 * the same generation is the same code. The constant table is rebuilt in
 * place every draw, so a host copy of its words is compared instead:
 * comparing cached memory is cheaper than writing the arena. Code and
 * tables over V9X_D3D_VI_REUSE_DWORDS are copied each time as before.
 */
#define V9X_D3D_VI_REUSE_TABLES 6ul
/* Code after the tables, apart from them: it is compared by pointer, so
 * many slots cost little to search. With six for both, AquaMark 3's 14
 * vertex programs a frame were each copied again at every change. */
#define V9X_D3D_VI_REUSE_CODE   64ul
#define V9X_D3D_VI_REUSE_SLOTS  (V9X_D3D_VI_REUSE_TABLES + \
                                 V9X_D3D_VI_REUSE_CODE)
/* Covers the 3.0 table, V9X_VI_PS20_TABLE30_DWORDS (1,212). */
#define V9X_D3D_VI_REUSE_DWORDS 1280ul

typedef struct v9x_d3d_vi_reuse {
    DWORD epoch;
    DWORD count;
    DWORD pad;
    DWORD gpu_low;
    /* Code: its source and generation; a table: 0, and its words. */
    const v9x_u32 *source;
    DWORD generation;
    v9x_u32 words[V9X_D3D_VI_REUSE_DWORDS];
} V9X_D3D_VI_REUSE;

static V9X_D3D_VI_REUSE v9x_d3d_vi_reuse[V9X_D3D_VI_REUSE_SLOTS];
static DWORD v9x_d3d_vi_reuse_next[2];     /* a table's, code's */
static DWORD v9x_d3d_vi_code_generation;

/* Whether slot holds words, count of them, copied under epoch with at
 * least pad bytes after: as code at words (code), else word for word. */
static int v9x_d3d_vi_reuse_matches(const V9X_D3D_VI_REUSE *slot,
                                    const v9x_u32 *words, DWORD count,
                                    DWORD pad, DWORD epoch, int code)
{
    DWORD index;

    if (slot->gpu_low == 0ul || slot->epoch != epoch ||
        slot->count != count || slot->pad < pad) {
        return 0;
    }
    if (code) {
        return slot->source == words &&
               slot->generation == v9x_d3d_vi_code_generation;
    }
    if (slot->source != 0) {
        return 0;
    }
    for (index = 0ul; index < count; ++index) {
        if (slot->words[index] != words[index]) {
            return 0;
        }
    }
    return 1;
}

/* v9x_d3d_vi_arena_copy, or the GPU low half of the same words copied
 * earlier under this epoch; code says words is cached shader code. */
static DWORD v9x_d3d_vi_arena_reuse(const v9x_u32 *words, DWORD count,
                                    DWORD pad, int code)
{
    V9X_D3D_VI_REUSE *slot;
    DWORD epoch = v9x_vi_cp_vertex_epoch();
    DWORD first = code ? V9X_D3D_VI_REUSE_TABLES : 0ul;
    DWORD slots = code ? V9X_D3D_VI_REUSE_CODE : V9X_D3D_VI_REUSE_TABLES;
    DWORD *next = &v9x_d3d_vi_reuse_next[code ? 1 : 0];
    DWORD gpu_low;
    DWORD at;

    if (count == 0ul || (!code && count > V9X_D3D_VI_REUSE_DWORDS)) {
        return v9x_d3d_vi_arena_copy(words, count, pad);
    }
    for (at = first; at < first + slots; ++at) {
        if (v9x_d3d_vi_reuse_matches(&v9x_d3d_vi_reuse[at], words, count,
                                     pad, epoch, code)) {
            return v9x_d3d_vi_reuse[at].gpu_low;
        }
    }

    gpu_low = v9x_d3d_vi_arena_copy(words, count, pad);
    /* A copy whose allocation moved the arena to another quarter may
     * start in the one it left: not kept. */
    if (gpu_low == 0ul || v9x_vi_cp_vertex_epoch() != epoch) {
        return gpu_low;
    }
    slot = &v9x_d3d_vi_reuse[first + *next];
    *next = (*next + 1ul) % slots;
    slot->source = code ? words : 0;
    slot->generation = v9x_d3d_vi_code_generation;
    if (!code) {
        for (at = 0ul; at < count; ++at) {
            slot->words[at] = words[at];
        }
    }
    slot->epoch = epoch;
    slot->count = count;
    slot->pad = pad;
    slot->gpu_low = gpu_low;
    return gpu_low;
}

/* bytes into the arena, read no further than the last: the runtime's
 * vertex and index buffers end where they end, and a dword copy of a
 * length not a multiple of four would read past one (step 3 of docs\
 * plans\ati-gcn-hardware-vertex-processing.md). Its GPU low half, or 0. */
static DWORD v9x_d3d_vi_arena_bytes(const v9x_u8 *from, DWORD bytes)
{
    volatile DWORD *linear;
    DWORD gpu_low;
    DWORD whole = bytes / 4ul;
    DWORD index;
    DWORD tail = 0ul;

    if (!v9x_vi_cp_vertex_space(bytes, &linear, &gpu_low)) {
        return 0ul;
    }
    /* Whole dwords as dwords: x86 reads them at any alignment, and this
     * is the copy the profile's per-vertex conversion becomes. */
    for (index = 0ul; index < whole; ++index) {
        linear[index] = ((const DWORD *)from)[index];
    }
    for (index = 0ul; index < (bytes & 3ul); ++index) {
        tail |= (DWORD)from[4ul * whole + index] << (8u * (unsigned)index);
    }
    if ((bytes & 3ul) != 0ul) {
        linear[whole] = tail;
    }
    return gpu_low;
}

/*
 * Slice 5f3's border colour table: one 16-byte entry (four floats) for
 * each unit, entry n for unit or sampler n, whose S# names it with
 * BORDER_COLOR_PTR n and BORDER_COLOR_TYPE REGISTER; the draw's
 * TA_BC_BASE_ADDR points at the table, which goes into the arena with
 * the batch (256-aligned, as every arena block is). The sampler returns
 * an entry as it is, past the T#'s swizzle, so an entry holds the
 * D3DCOLOR's channels in the order the unit's lookups give them: R G B A
 * for a shader's (texture_rgba), B G R A in memory order for the
 * fixed-function PS's. Measured on the 4570 (V9XD9 Sampler9, 2026-12-07):
 * memory order in both drew a shader's border with red and blue
 * exchanged. Static, as HAL stacks are small; built and copied within
 * one draw.
 */
#define V9X_D3D_VI_BORDER_ENTRIES 16ul

/* An 8-bit channel as the float on [0, 1] an entry holds, as its bits. */
static v9x_u32 v9x_d3d_vi_channel(DWORD value)
{
    union {
        float value;
        v9x_u32 bits;
    } converted;

    converted.value = (float)(long)value / 255.0f;
    return converted.bits;
}

static v9x_u32 v9x_d3d_vi_border_table[V9X_D3D_VI_BORDER_ENTRIES * 4ul];
static DWORD v9x_d3d_vi_border_entries;

static void v9x_d3d_vi_border_reset(void)
{
    v9x_d3d_vi_border_entries = 0ul;
}

/* Unit index's border: its pointer, and for a REGISTER colour its entry. */
static void v9x_d3d_vi_border_note(struct v9x_vi_tl_draw *unit,
                                   DWORD index)
{
    v9x_u32 *entry;
    DWORD colour;

    if (index >= V9X_D3D_VI_BORDER_ENTRIES) {
        return;
    }
    unit->texture_border_ptr = index;
    if (unit->texture_border_type != V9X_VI_BORDER_REGISTER) {
        return;
    }
    while (v9x_d3d_vi_border_entries <= index) {
        entry = v9x_d3d_vi_border_table + 4ul * v9x_d3d_vi_border_entries;
        entry[0] = entry[1] = entry[2] = entry[3] = 0ul;
        ++v9x_d3d_vi_border_entries;
    }
    colour = unit->texture_border_color;
    entry = v9x_d3d_vi_border_table + 4ul * index;
    entry[0] = v9x_d3d_vi_channel(unit->texture_rgba != 0ul
                                      ? (colour >> 16) & 0xfful
                                      : colour & 0xfful);
    entry[1] = v9x_d3d_vi_channel((colour >> 8) & 0xfful);
    entry[2] = v9x_d3d_vi_channel(unit->texture_rgba != 0ul
                                      ? colour & 0xfful
                                      : (colour >> 16) & 0xfful);
    entry[3] = v9x_d3d_vi_channel((colour >> 24) & 0xfful);
}

/* The noted entries into the arena and state's border_low; 1 when there
 * were none, or when they went. */
static int v9x_d3d_vi_border_put(struct v9x_vi_tl_draw *state)
{
    state->border_low = 0ul;
    if (v9x_d3d_vi_border_entries == 0ul) {
        return 1;
    }
    state->border_low = v9x_d3d_vi_arena_copy(
        v9x_d3d_vi_border_table, 4ul * v9x_d3d_vi_border_entries, 0ul);
    return state->border_low != 0ul;
}

/* A batch's built PS and two-unit table into the arena, ahead of its
 * vertices. A built PS is followed by the pad (V9X_VI_CP_SHADER_PAD), so
 * the batch may skip the shader-cache sync. The border table with them
 * (slice 5f3), from the colours the units kept. */
static int v9x_d3d_vi_put_program(V9X_D3D_VI_PREPARED *p)
{
    v9x_d3d_vi_border_reset();
    v9x_d3d_vi_border_note(&p->state, 0ul);
    if (p->two_units) {
        v9x_d3d_vi_border_note(&p->unit1, 1ul);
    }
    if (!v9x_d3d_vi_border_put(&p->state)) {
        return 0;
    }
    if (p->ps_dwords != 0ul) {
        p->state.ps_low = v9x_d3d_vi_arena_copy(v9x_d3d_vi_built_ps,
                                                p->ps_dwords,
                                                V9X_VI_CP_SHADER_PAD);
        if (p->state.ps_low == 0ul) {
            return 0;
        }
    }
    if (p->two_units) {
        p->state.ps_table_low = v9x_d3d_vi_arena_copy(
            p->table, V9X_VI_TWO_UNIT_TABLE_DWORDS, 0ul);
        if (p->state.ps_table_low == 0ul) {
            return 0;
        }
        p->state.ps_table_high = p->state.target_high;
    }
    return 1;
}

/* Unit 1's (tu1, tv1) for count vertices, as the TL2 VS reads them: 0
 * and 1 after each pair, sixteen bytes a vertex. */
static int v9x_d3d_vi_put_pairs(V9X_D3D_VI_PREPARED *p, const DWORD *pairs,
                                DWORD count)
{
    volatile DWORD *linear;
    DWORD gpu_low;
    DWORD index;

    if (!v9x_vi_cp_vertex_space(count * V9X_SI_TL2_STREAM_BYTES, &linear,
                                &gpu_low)) {
        return 0;
    }
    for (index = 0ul; index < count; ++index) {
        linear[4ul * index] = pairs[2ul * index];
        linear[4ul * index + 1ul] = pairs[2ul * index + 1ul];
        linear[4ul * index + 2ul] = 0ul;
        linear[4ul * index + 3ul] = V9X_D3D_VI_FLOAT_ONE;
    }
    p->state.vertex1_low = gpu_low;
    p->state.vertex1_high = p->state.target_high;
    return 1;
}

/* The TL draw's packets for the state as it stands, as an open batch
 * (vi_cp.c), the shader-cache sync first when it is due. Zero on a
 * refusal or a failed submission. */
static int v9x_d3d_vi_submit(const V9X_R3D_DRAW *draw,
                             V9X_D3D_VI_PREPARED *p)
{
    struct v9x_vi_pm4 stream;
    int synced;

    /* After the arena space is taken, which can make the sync due. */
    synced = v9x_vi_cp_sync_due();
    p->state.no_cache_sync = synced ? 0ul : 1ul;
    v9x_d3d_vi_stream_init(&stream);
    if (v9x_vi_3d_tl_draw(&stream, &p->state) != V9X_STATUS_OK) {
        /* The target the builder would not take, in the trace's
         * DrawsTargetLast, DrawsPitchLast and DrawsExtentLast. */
        v9x_hal->d3d_diagnostics.draws_target_last = p->state.target_low;
        v9x_hal->d3d_diagnostics.draws_pitch_last = p->state.pitch_pixels;
        v9x_hal->d3d_diagnostics.draws_extent_last =
            p->state.pitch_pixels | (p->state.height << 16);
        v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_STATE);
        return 0;
    }
    v9x_vi_pm4_pad(&stream);
    if (stream.overflow != 0ul) {
        v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_OVERFLOW);
        return 0;
    }
    if (!v9x_vi_cp_submit_open(stream.dwords, stream.count,
                               p->state.target_low, p->state.depth_low,
                               synced)) {
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

static int v9x_d3d_vi_draw(const V9X_R3D_DRAW *draw,
                           const V9X_R3D_VERTEX *vertices,
                           DWORD triangle_count)
{
    V9X_D3D_VI_PREPARED p;
    const DWORD *pairs;
    DWORD chunk;
    DWORD started;
    int ok = 1;

    if (draw == 0 || vertices == 0 || triangle_count == 0ul ||
        !v9x_d3d_vi_ready()) {
        return 0;
    }
    v9x_d3d_vi_flip_guard(draw);
    pairs = (const DWORD *)draw->texcoords1;
    started = V9X_TIME_BEGIN();
    if (!v9x_d3d_vi_prepare(draw, &p)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    while (ok && triangle_count != 0ul) {
        chunk = triangle_count > V9X_D3D_VI_CHUNK_TRIANGLES ?
                V9X_D3D_VI_CHUNK_TRIANGLES : triangle_count;
        p.state.vertex_low = 0ul;
        ok = v9x_d3d_vi_put_program(&p) &&
             (p.state.vertex_low = v9x_d3d_vi_arena_copy(
                  (const v9x_u32 *)vertices,
                  chunk * 3ul * V9X_D3D_VI_VERTEX_DWORDS, 0ul)) != 0ul &&
             (!p.two_units ||
              v9x_d3d_vi_put_pairs(&p, pairs, chunk * 3ul));
        if (!ok) {
            break;
        }
        p.state.vertex_count = chunk * 3ul;
        V9X_TIME_END(V9X_TIME_DECODE, started);
        ok = v9x_d3d_vi_submit(draw, &p);
        started = V9X_TIME_BEGIN();
        vertices += chunk * 3ul;
        if (pairs != 0) {
            pairs += chunk * 3ul * 2ul;
        }
        triangle_count -= chunk;
    }
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return ok;
}

/*
 * A whole indexed list or strip (d3d_internal.h, draw_indexed), on the
 * chips whose two-unit vertex shaders read through a V# (the index type
 * by INDEX_TYPE on GFX6-8, by VGT_INDEX_TYPE on the Cezanne, vi_3d.c).
 * The pool's vertices
 * into the arena once, the indices of the
 * triangles the list path would draw - a strip's odd triangles swapped
 * as the core's are, culled by the core's rule on the pool's screen
 * positions - into the arena as 16-bit indices, and one DRAW_INDEX_2.
 * The list path converted, copied and culled every corner of every
 * triangle, so a vertex shared by six triangles went through it six
 * times: 3DMark 2001 SE sent 463 M triangles this way in one run
 * (docs\decisions\2026-11-18-gcn-batch-cost.md). Declined, with nothing
 * submitted, for an index past the pool or a call past the arena's
 * share.
 */
#define V9X_D3D_VI_INDEXED_VERTICES 8192ul
#define V9X_D3D_VI_INDEXED_INDICES  49152ul
static v9x_u16 v9x_d3d_vi_index_scratch[V9X_D3D_VI_INDEXED_INDICES];

static int v9x_d3d_vi_draw_indexed(const V9X_R3D_DRAW *draw,
                                   const V9X_R3D_VERTEX *pool,
                                   DWORD vertex_count,
                                   const v9x_u16 *indices,
                                   DWORD index_count,
                                   int strip,
                                   DWORD cull_mode)
{
    V9X_D3D_VI_PREPARED p;
    const v9x_u16 *word;
    DWORD triangles;
    DWORD kept = 0ul;
    DWORD started;
    DWORD i;

    if (draw == 0 || pool == 0 || indices == 0 || !v9x_d3d_vi_ready() ||
        !v9x_d3d_vi_mubuf() || vertex_count == 0ul ||
        vertex_count > V9X_D3D_VI_INDEXED_VERTICES || index_count < 3ul ||
        (strip ? index_count - 2ul : index_count / 3ul) * 3ul >
            V9X_D3D_VI_INDEXED_INDICES) {
        return -1;
    }
    triangles = strip ? index_count - 2ul : index_count / 3ul;
    for (i = 0ul; i < triangles; ++i) {
        DWORD a;
        DWORD b;
        DWORD c;

        word = strip ? indices + i : indices + i * 3ul;
        a = word[0];
        b = word[1];
        c = word[2];
        if (strip && (i & 1ul) != 0ul) {
            DWORD t = a;

            a = b;
            b = t;
        }
        if (a >= vertex_count || b >= vertex_count || c >= vertex_count) {
            return -1;
        }
        if (cull_mode != V9X_R3D_CULL_NONE &&
            v9x_r3d_cull_triangle(cull_mode, pool[a].sx, pool[a].sy,
                                  pool[b].sx, pool[b].sy, pool[c].sx,
                                  pool[c].sy)) {
            continue;
        }
        v9x_d3d_vi_index_scratch[kept * 3ul] = (v9x_u16)a;
        v9x_d3d_vi_index_scratch[kept * 3ul + 1ul] = (v9x_u16)b;
        v9x_d3d_vi_index_scratch[kept * 3ul + 2ul] = (v9x_u16)c;
        ++kept;
    }
    if (kept == 0ul) {
        return 1;
    }

    v9x_d3d_vi_flip_guard(draw);
    started = V9X_TIME_BEGIN();
    if (!v9x_d3d_vi_prepare(draw, &p)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    /* Two units with no pairs from the core: the list path's to draw. */
    if (p.two_units && draw->texcoords1 == 0) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return -1;
    }
    if (!v9x_d3d_vi_put_program(&p)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    p.state.vertex_low = v9x_d3d_vi_arena_copy(
        (const v9x_u32 *)pool, vertex_count * V9X_D3D_VI_VERTEX_DWORDS, 0ul);
    /* Whole dwords of indices: an odd count's last one is padding. */
    p.state.index_low = p.state.vertex_low == 0ul ? 0ul :
        v9x_d3d_vi_arena_copy((const v9x_u32 *)v9x_d3d_vi_index_scratch,
                              (kept * 3ul + 1ul) / 2ul, 0ul);
    if (p.state.index_low == 0ul ||
        (p.two_units &&
         !v9x_d3d_vi_put_pairs(&p, (const DWORD *)draw->texcoords1,
                               vertex_count))) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    p.state.index_high = p.state.target_high;
    p.state.index_count = kept * 3ul;
    p.state.vertex_count = vertex_count;
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return v9x_d3d_vi_submit(draw, &p);
}

/*
 * PIXEL SHADERS, step 5 of docs\plans\ati-gcn-ps11.md, the Oland alone: a
 * list of triangles under a DirectX 8 pixel shader (d3d_internal.h,
 * draw_shader). The program is v9x_vi_ps11_build's, rewritten for SI, as
 * V9XSICP /ps11 drew it right on the card (2026-11-17). Translated
 * programs are kept by shader and what of the draw they depend on, CPU
 * side, and each batch's copy goes into the vertex arena with its table
 * and wide vertices, as the built fixed-function PS goes: nothing on the
 * GPU is rewritten while it may be read.
 *
 * The target, depth and blend are the fixed-function map's, and so are
 * the alpha test's function and reference and the fog colour, which the
 * program applies. Channels are in their PS 1.1 places: the T#s read red
 * into x (texture_rgba) and the CB swaps x back to red's byte (SWAP_ALT
 * for XRGB8888, SWAP_STD_REV for RGB565), the convention V9XSICP /ps11
 * measured. The wide vertices come unclipped and go to the PA's guard
 * band, as the TL vertices do. A stage whose texture is a cube
 * create_surface placed samples it as one (step 6), and so do texm3x3tex
 * and texm3x3spec there; the translator refuses them on a 2D stage. A
 * signed texture reads its channels in memory order (texture_signed).
 */
#define V9X_D3D_VI_PS_CODE_MAX   512ul
#define V9X_D3D_VI_PS_ENTRIES    8ul
#define V9X_D3D_VI_PS_CHUNK      256ul
#define V9X_D3D_VI_WIDE_DWORDS   (V9X_R3D_SHADER_FLOATS)

typedef struct v9x_d3d_vi_ps_entry {
    const V9X_PS11_PROGRAM *program;    /* null: an empty entry */
    DWORD serial;
    DWORD projected;
    DWORD unbound;
    DWORD cubes;
    DWORD fog;
    DWORD alpha_test;
    DWORD alpha_func;
    DWORD words;
    DWORD sgprs;
    DWORD kills;
    v9x_u32 code[V9X_D3D_VI_PS_CODE_MAX];
} V9X_D3D_VI_PS_ENTRY;

static V9X_D3D_VI_PS_ENTRY v9x_d3d_vi_ps_cache[V9X_D3D_VI_PS_ENTRIES];
static DWORD v9x_d3d_vi_ps_next = 0ul;
static v9x_u32 v9x_d3d_vi_ps_table[V9X_VI_PS11_TABLE_DWORDS];
/* The draw with its textures, specular and key taken off, for the map:
 * static, as HAL stacks are small. */
static V9X_R3D_DRAW v9x_d3d_vi_ps_plain;

/*
 * A shader draw exports R G B A through a component swap (ALT, or STD_REV
 * for RGB565), where the map's state is for the fixed-function PS's
 * memory-order export, B G R A. CB_TARGET_MASK and CB_BLEND_RED..ALPHA
 * name export channels (radeonsi writes GL's RGBA mask and colour to them
 * whatever the format's swap), so red and blue are exchanged in both.
 */
static void v9x_d3d_vi_export_rgba(struct v9x_vi_tl_draw *state)
{
    v9x_u32 mask = state->target_mask;
    v9x_u32 red = state->blend_red;

    state->target_mask = (mask & ~5ul) | ((mask & 1ul) << 2) |
                         ((mask >> 2) & 1ul);
    state->blend_red = state->blend_blue;
    state->blend_blue = red;
}

/* The entry for this shader and draw: found, or the next one taken and
 * its program translated for SI. Null when it does not translate. */
static V9X_D3D_VI_PS_ENTRY *v9x_d3d_vi_ps_entry(const V9X_R3D_SHADER *shader,
                                                DWORD unbound, DWORD cubes,
                                                DWORD fog,
                                                DWORD alpha_test,
                                                DWORD alpha_func)
{
    struct v9x_vi_ps11_desc desc;
    struct v9x_vi_ps11_info info;
    V9X_D3D_VI_PS_ENTRY *entry;
    DWORD n;

    for (n = 0ul; n < V9X_D3D_VI_PS_ENTRIES; ++n) {
        entry = &v9x_d3d_vi_ps_cache[n];
        if (entry->program == shader->program &&
            entry->serial == shader->serial &&
            entry->projected == shader->env.projected &&
            entry->unbound == unbound && entry->cubes == cubes &&
            entry->fog == fog &&
            entry->alpha_test == alpha_test &&
            entry->alpha_func == alpha_func) {
            return entry;
        }
    }
    n = v9x_d3d_vi_ps_next;
    v9x_d3d_vi_ps_next = (n + 1ul) % V9X_D3D_VI_PS_ENTRIES;
    entry = &v9x_d3d_vi_ps_cache[n];
    entry->program = 0;
    /* Its code is about to change: arena copies of the old are not it. */
    ++v9x_d3d_vi_code_generation;
    desc.cube = cubes;
    desc.projected = shader->env.projected;
    desc.unbound = unbound;
    desc.fog = fog;
    desc.alpha_test = alpha_test;
    desc.alpha_func = alpha_func;
    /* SI's or GCN 2's words where the chip needs them; GFX9 runs the
     * GCN 3 words as built (docs\decisions\2026-12-19-gfx9-shader-
     * words.md). Rewritten for SI on the Cezanne they hung its CP
     * (2026-12-19, boot 219). */
    if (v9x_vi_ps11_build(entry->code, V9X_D3D_VI_PS_CODE_MAX,
                          shader->program, &desc, &info) != V9X_STATUS_OK ||
        !v9x_d3d_vi_chip_words(entry->code, info.words)) {
        return 0;
    }
    entry->program = shader->program;
    entry->serial = shader->serial;
    entry->projected = shader->env.projected;
    entry->unbound = unbound;
    entry->cubes = cubes;
    entry->fog = fog;
    entry->alpha_test = alpha_test;
    entry->alpha_func = alpha_func;
    entry->words = info.words;
    entry->sgprs = info.sgprs;
    entry->kills = info.kills;
    return entry;
}

static int v9x_d3d_vi_draw_shader(const V9X_R3D_DRAW *draw,
                                  const V9X_R3D_SHADER *shader,
                                  const float *vertices,
                                  DWORD triangle_count)
{
    struct v9x_vi_tl_draw state;
    struct v9x_vi_tl_draw unit;
    struct v9x_vi_d3d_ps built;
    struct v9x_vi_pm4 stream;
    V9X_D3D_VI_TEXTURE none;
    V9X_D3D_VI_TEXTURE resolved;
    V9X_D3D_VI_PS_ENTRY *entry;
    v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];
    v9x_u32 ps;
    v9x_u32 reason;
    DWORD high;
    DWORD heap_low;
    DWORD sampled;
    DWORD bound = 0ul;
    DWORD cubes = 0ul;
    DWORD stage;
    DWORD index;
    DWORD chunk;
    DWORD started;
    DWORD ps_low;
    DWORD table_low;
    DWORD gpu_low;
    int synced;

    if (draw == 0 || shader == 0 || shader->program == 0 || vertices == 0 ||
        triangle_count == 0ul || !v9x_d3d_vi_ready() || !v9x_d3d_vi_mubuf() ||
        !v9x_vi_cp_addresses(&high, &heap_low)) {
        return 0;
    }
    v9x_d3d_vi_flip_guard(draw);
    started = V9X_TIME_BEGIN();

    /* The fixed-function map for target, depth, blend, and the alpha
     * test's and fog's terms: a draw with no texture, specular or key. */
    v9x_d3d_vi_ps_plain = *draw;
    v9x_d3d_vi_ps_plain.texture.object = 0;
    v9x_d3d_vi_ps_plain.texture.levels = 0;
    v9x_d3d_vi_ps_plain.texture1.object = 0;
    v9x_d3d_vi_ps_plain.texture1.levels = 0;
    v9x_d3d_vi_ps_plain.texcoords1 = 0;
    v9x_d3d_vi_ps_plain.specular_enable = 0ul;
    v9x_d3d_vi_ps_plain.color_key_enable = 0ul;
    none.format = V9X_D3D_VI_TEXTURE_UNKNOWN;
    none.levels = 1ul;
    none.cube = 0ul;
    none.snorm = 0ul;
    none.volume = 0ul;
    none.depth = 0ul;
    reason = v9x_d3d_vi_map_draw(&v9x_d3d_vi_ps_plain, &none, 0, high,
                                 heap_low, v9x_d3d_vi_depth_bytes(draw),
                                 &state, 0, &ps, &built);
    reason = v9x_d3d_vi_gfx9_pass(reason, &state);
    if (reason != V9X_D3D_VI_REFUSE_NONE) {
        v9x_d3d_vi_count_refusal(draw, reason);
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }

    /* Each sampled stage's T# and S#, or (0, 0, 0, 1) for none bound. */
    for (index = 0ul; index < V9X_VI_PS11_TABLE_DWORDS; ++index) {
        v9x_d3d_vi_ps_table[index] = 0ul;
    }
    sampled = shader->program->samples;
    v9x_d3d_vi_border_reset();
    for (stage = 0ul; stage < V9X_R3D_SHADER_STAGES; ++stage) {
        if ((sampled & (1ul << stage)) == 0ul ||
            shader->texture[stage].object == 0) {
            continue;
        }
        resolved.format = V9X_D3D_VI_TEXTURE_UNKNOWN;
        resolved.levels = 1ul;
        v9x_d3d_vi_resolve_texture(&shader->texture[stage], &resolved);
        reason = v9x_d3d_vi_map_shader_unit(&shader->texture[stage],
                                            &resolved, high, heap_low, &unit);
        reason = v9x_d3d_vi_gfx9_pass(reason, &unit);
        /* 1.1's lookups take two coordinates: no volume (slice 5f5). */
        if (reason == V9X_D3D_VI_REFUSE_NONE && resolved.volume != 0ul) {
            reason = V9X_D3D_VI_REFUSE_TEXTURE_SHAPE;
        }
        if (reason != V9X_D3D_VI_REFUSE_NONE) {
            v9x_d3d_vi_count_refusal(draw, reason);
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        /* Fenced as a group (vi_cp.c): a texture drawn into since the
         * group's last fence is flushed to memory first. */
        if (!v9x_vi_cp_before_read(unit.texture_low)) {
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        v9x_d3d_vi_border_note(&unit, stage);
        v9x_vi_3d_texture_sharps(&unit, sharps);
        for (index = 0ul; index < 8ul; ++index) {
            v9x_d3d_vi_ps_table[V9X_VI_PS11_T_SHARP + 8ul * stage + index] =
                sharps[index];
        }
        for (index = 0ul; index < 4ul; ++index) {
            v9x_d3d_vi_ps_table[V9X_VI_PS11_S_SHARP + 4ul * stage + index] =
                sharps[8ul + index];
        }
        bound |= 1ul << stage;
        /* The core marks no stage a cube (d3d_core.c): a stage is one
         * where its texture is a cube create_surface placed. */
        if (resolved.cube != 0ul) {
            cubes |= 1ul << stage;
        }
    }
    v9x_vi_ps11_constants(shader->program, &shader->env,
                          v9x_d3d_vi_ps_table);
    /* The map's fog colour is B, G, R in memory order; the table's R, G,
     * B. Its alpha reference is a float on [0, 1]. */
    v9x_d3d_vi_ps_table[V9X_VI_PS11_FOG] = built.fog_colour[2];
    v9x_d3d_vi_ps_table[V9X_VI_PS11_FOG + 1ul] = built.fog_colour[1];
    v9x_d3d_vi_ps_table[V9X_VI_PS11_FOG + 2ul] = built.fog_colour[0];
    v9x_d3d_vi_ps_table[V9X_VI_PS11_ALPHA_REF] = built.alpha_ref;

    entry = v9x_d3d_vi_ps_entry(shader, sampled & ~bound, cubes,
                                built.fog != 0ul ? 1ul : 0ul,
                                built.alpha_test != 0ul ? 1ul : 0ul,
                                built.alpha_test != 0ul ? built.alpha_func
                                                        : 0ul);
    if (entry == 0) {
        v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_STATE);
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }

    state.texture_low = 0ul;
    state.target_swap = draw->target.format == V9X_R3D_FORMAT_RGB565
                            ? V9X_VI_CB_SWAP_STD_REV : V9X_VI_CB_SWAP_ALT;
    v9x_d3d_vi_export_rgba(&state);
    state.vs_low = v9x_vi_cp_shader_low(V9X_VI_CP_SLOT_VS_WIDE);
    state.vs_vgprs = V9X_SI_WIDE_VS_VGPRS;
    state.vertex_stride = V9X_SI_WIDE_VERTEX_BYTES;
    state.vertex_resource = v9x_d3d_vi_vertex_resource();
    state.params = V9X_SI_WIDE_PARAMS;
    state.ps_vgprs = V9X_VI_PS11_VGPRS;
    state.ps_sgprs = entry->sgprs;
    state.ps_kill = entry->kills;
    state.shader_high = state.target_high;
    state.vertex_high = state.target_high;
    state.fence_high = state.target_high;
    state.ps_table_high = state.target_high;

    while (triangle_count != 0ul) {
        chunk = triangle_count > V9X_D3D_VI_PS_CHUNK ? V9X_D3D_VI_PS_CHUNK
                                                     : triangle_count;
        ps_low = v9x_d3d_vi_arena_reuse(entry->code, entry->words,
                                        V9X_VI_CP_SHADER_PAD, 1);
        table_low = ps_low != 0ul
                        ? v9x_d3d_vi_arena_reuse(v9x_d3d_vi_ps_table,
                                                 V9X_VI_PS11_TABLE_DWORDS, 0ul,
                                                 0)
                        : 0ul;
        gpu_low = table_low != 0ul
                      ? v9x_d3d_vi_arena_copy(
                            (const v9x_u32 *)vertices,
                            chunk * 3ul * V9X_D3D_VI_WIDE_DWORDS, 0ul)
                      : 0ul;
        if (gpu_low == 0ul) {
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        /* The border table with the chunk (slice 5f3). */
        if (!v9x_d3d_vi_border_put(&state)) {
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        state.ps_low = ps_low;
        state.ps_table_low = table_low;
        state.vertex_low = gpu_low;
        state.vertex_count = chunk * 3ul;
        state.no_fence = 1ul;
        synced = v9x_vi_cp_sync_due();
        state.no_cache_sync = synced ? 0ul : 1ul;

        v9x_d3d_vi_stream_init(&stream);
        if (v9x_vi_3d_tl_draw(&stream, &state) != V9X_STATUS_OK) {
            v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_STATE);
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        v9x_vi_pm4_pad(&stream);
        if (stream.overflow != 0ul) {
            v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_OVERFLOW);
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        V9X_TIME_END(V9X_TIME_DECODE, started);
        if (!v9x_vi_cp_submit_open(stream.dwords, stream.count,
                                   state.target_low, state.depth_low,
                                   synced)) {
            return 0;
        }
        v9x_present_note_submission();
        started = V9X_TIME_BEGIN();
        vertices += chunk * 3ul * V9X_D3D_VI_WIDE_DWORDS;
        triangle_count -= chunk;
    }
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return 1;
}

/*
 * PIXEL SHADER 2.0, step 4c of docs\plans\directx9c-shader-model-3.md,
 * the Oland alone: a list of triangles under a DirectX 9 ps_2_0 shader
 * (d3d_internal.h, draw_shader9), drawn as the 1.1 path above draws its
 * own. The program is v9x_vi_ps20_build's, rewritten for SI; its table
 * (vi_ps20.h) holds each declared sampler's T# and S#, the constants, the
 * fog colour and the alpha test's reference, and goes into the vertex
 * arena with the program and the vertices, so nothing on the GPU is
 * rewritten while it may be read. The VS is si_shader.h's wide9, over
 * d3d_ps9.h's 48-float vertex.
 *
 * Refused, counted, not drawn: a program vi_ps20.c refuses, and a
 * sampler whose dcl type is not its texture's (a cube declared, a 2D
 * bound, or the reverse). A declared sampler with no texture reads (0, 0,
 * 0, 1). A program that writes oDepth draws with the Z export enabled
 * (vi_3d.h's ps_z_export: Z_EXPORT_ENABLE, SPI_SHADER_32_R, late Z).
 *
 * ps_1_2 to ps_1_4 (step 4e) go the same way: they declare no samplers,
 * so stage N is sampler N for each lookup into rN (1.4) or tN (1.2,
 * 1.3), a cube when its texture is; the table adds the stages' bump
 * matrices and luminance terms, the kernel the projected stages, and
 * results are held to PixelShader1xMaxValue, as the caps answer it.
 */
#define V9X_D3D_VI_PS9_CODE_MAX  2048ul
/* Kernels kept. A miss translates the program again and, by the code
 * generation, drops every shader copy the arena holds; AquaMark 3 has 63
 * programs live, so 8 entries could miss on each change of material. */
#define V9X_D3D_VI_PS9_ENTRIES   64ul
#define V9X_D3D_VI_PS9_CHUNK     128ul
#define V9X_D3D_VI_PS9_DCL_CUBE  3ul
#define V9X_D3D_VI_PS9_DCL_VOLUME 4ul

typedef struct v9x_d3d_vi_ps9_entry {
    const V9X_SM_PROGRAM *program;      /* null: an empty entry */
    DWORD serial;
    DWORD unbound;
    DWORD fog;
    DWORD alpha_test;
    DWORD alpha_func;
    DWORD cube;             /* 1.x: the stages that are cubes */
    DWORD projected;        /* 1.x: the projected stages */
    DWORD flat;             /* flat shading, the VS on the chip */
    DWORD words;
    DWORD sgprs;
    DWORD vgprs;
    DWORD kills;
    DWORD depth;            /* it exports oDepth to MRTZ */
    DWORD position;         /* it reads vPos: POS_X/Y_FLOAT */
    DWORD face;             /* it reads vFace: FRONT_FACE */
    DWORD table_dwords;     /* the table it reads (c32 up: longer) */
    /* The kernel: code, or the one long buffer when it did not fit. */
    const v9x_u32 *at;
    v9x_u32 code[V9X_D3D_VI_PS9_CODE_MAX];
} V9X_D3D_VI_PS9_ENTRY;

static V9X_D3D_VI_PS9_ENTRY v9x_d3d_vi_ps9_cache[V9X_D3D_VI_PS9_ENTRIES];
static DWORD v9x_d3d_vi_ps9_next = 0ul;
/* One kernel too long for an entry's code (a ps_3_0 up to 512 slots,
 * vi_ps20.h's WORDS_MAX) lives here, for the entry long_owner names;
 * another long one takes it and that entry is emptied. */
#define V9X_D3D_VI_PS9_NO_OWNER  0xfffffffful
static v9x_u32 v9x_d3d_vi_ps9_long[V9X_VI_PS20_WORDS_MAX];
static DWORD v9x_d3d_vi_ps9_long_owner = V9X_D3D_VI_PS9_NO_OWNER;
static v9x_u32 v9x_d3d_vi_ps9_table[V9X_VI_PS20_TABLE30_DWORDS];
/* What the table's constants, ints and bools were last made from
 * (v9x_d3d_vi_ps9_prepare); a version of 0 matches no draw. */
static v9x_u32 v9x_d3d_vi_ps9_made_version;
static const V9X_SM_PROGRAM *v9x_d3d_vi_ps9_made_program;
static v9x_u32 v9x_d3d_vi_ps9_made_serial;

/* The entry for this shader and draw: found, or the next one taken and
 * its program translated for SI. Null when it does not translate. */
static V9X_D3D_VI_PS9_ENTRY *v9x_d3d_vi_ps9_entry(
    const V9X_R3D_SHADER9 *shader, DWORD unbound, DWORD fog,
    DWORD alpha_test, DWORD alpha_func, DWORD cube, DWORD projected,
    DWORD flat)
{
    union {
        float f;
        v9x_u32 bits;
    } max1x;
    struct v9x_vi_ps20_desc desc;
    struct v9x_vi_ps20_info info;
    V9X_D3D_VI_PS9_ENTRY *entry;
    DWORD n;
    v9x_status status;

    for (n = 0ul; n < V9X_D3D_VI_PS9_ENTRIES; ++n) {
        entry = &v9x_d3d_vi_ps9_cache[n];
        if (entry->program == shader->program &&
            entry->serial == shader->serial && entry->unbound == unbound &&
            entry->fog == fog && entry->alpha_test == alpha_test &&
            entry->alpha_func == alpha_func && entry->cube == cube &&
            entry->projected == projected && entry->flat == flat) {
            return entry;
        }
    }
    n = v9x_d3d_vi_ps9_next;
    v9x_d3d_vi_ps9_next = (n + 1ul) % V9X_D3D_VI_PS9_ENTRIES;
    entry = &v9x_d3d_vi_ps9_cache[n];
    entry->program = 0;
    /* Its code, or the long buffer's, is about to change. */
    ++v9x_d3d_vi_code_generation;
    desc.fog = fog;
    desc.unbound = unbound;
    desc.alpha_test = alpha_test;
    desc.alpha_func = alpha_func;
    desc.cube = cube;
    desc.projected = projected;
    desc.gfx9 = v9x_d3d_vi_gfx9() ? 1ul : 0ul;
    desc.flat = flat;
    max1x.f = V9X_D3D_CAPS9_PS1X_MAX;
    desc.max1x = max1x.bits;
    entry->at = entry->code;
    status = v9x_vi_ps20_build(entry->code, V9X_D3D_VI_PS9_CODE_MAX,
                               shader->program, &desc, &info);
    if (status == V9X_STATUS_INSUFFICIENT_MEMORY) {
        if (v9x_d3d_vi_ps9_long_owner != V9X_D3D_VI_PS9_NO_OWNER) {
            v9x_d3d_vi_ps9_cache[v9x_d3d_vi_ps9_long_owner].program = 0;
        }
        v9x_d3d_vi_ps9_long_owner = n;
        entry->at = v9x_d3d_vi_ps9_long;
        status = v9x_vi_ps20_build(v9x_d3d_vi_ps9_long,
                                   V9X_VI_PS20_WORDS_MAX, shader->program,
                                   &desc, &info);
    }
    /* The chip's words, as the 1.x entry's. */
    if (status != V9X_STATUS_OK ||
        !v9x_d3d_vi_chip_words((v9x_u32 *)entry->at, info.words)) {
        return 0;
    }
    entry->program = shader->program;
    entry->serial = shader->serial;
    entry->unbound = unbound;
    entry->fog = fog;
    entry->alpha_test = alpha_test;
    entry->alpha_func = alpha_func;
    entry->cube = cube;
    entry->projected = projected;
    entry->flat = flat;
    entry->words = info.words;
    entry->sgprs = info.sgprs;
    entry->vgprs = info.vgprs;
    entry->kills = info.kills;
    entry->depth = info.depth;
    entry->position = info.position;
    entry->face = info.face;
    entry->table_dwords = info.table_dwords;
    return entry;
}

/* Whether a 1.x instruction samples its destination's stage. */
static int v9x_d3d_vi_ps9_lookup1x(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXREG2RGB:
    case V9X_SM_OP_TEXM3X2TEX:
    case V9X_SM_OP_TEXM3X3TEX:
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
    case V9X_SM_OP_TEXDP3TEX:
        return 1;
    default:
        return 0;
    }
}

/* The samplers the program declares, and which of them as cubes and as
 * volumes (slice 5f5); for a 1.x program, the stages its lookups sample
 * (their destinations' numbers), their type left to the textures. */
static void v9x_d3d_vi_ps9_declared(const V9X_SM_PROGRAM *program,
                                    DWORD *declared, DWORD *cubes,
                                    DWORD *volumes)
{
    DWORD i;

    *declared = 0ul;
    *cubes = 0ul;
    *volumes = 0ul;
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (program->major == 1ul) {
            if (v9x_d3d_vi_ps9_lookup1x(inst->op) &&
                inst->dst.index < V9X_R3D_SHADER9_SAMPLERS) {
                *declared |= 1ul << inst->dst.index;
            }
            continue;
        }
        if (inst->op != V9X_SM_OP_DCL ||
            inst->dst.file != V9X_SM_FILE_SAMPLER ||
            inst->dst.index >= V9X_R3D_SHADER9_SAMPLERS) {
            continue;
        }
        *declared |= 1ul << inst->dst.index;
        if (inst->imm[2] == V9X_D3D_VI_PS9_DCL_CUBE) {
            *cubes |= 1ul << inst->dst.index;
        }
        if (inst->imm[2] == V9X_D3D_VI_PS9_DCL_VOLUME) {
            *volumes |= 1ul << inst->dst.index;
        }
    }
}

/*
 * What every PS 2.0/3.0 draw shares, whichever VS feeds it: the fixed-
 * function map into state, each declared sampler's T# and S# and the
 * constants into v9x_d3d_vi_ps9_table, and the compiled PS in *entry.
 * The VS, its vertices and the draw are the caller's: the wide9 VS over
 * the core's wide vertices (v9x_d3d_vi_draw_shader9), or the fetch VS
 * over the runtime's own (v9x_d3d_vi_draw_shader9_fetch). Zero, counted,
 * when the draw is refused.
 */
static int v9x_d3d_vi_ps9_prepare(const V9X_R3D_DRAW *draw,
                                  const V9X_R3D_SHADER9 *shader, DWORD flat,
                                  struct v9x_vi_tl_draw *out,
                                  V9X_D3D_VI_PS9_ENTRY **entry_out)
{
    struct v9x_vi_tl_draw state;
    struct v9x_vi_tl_draw unit;
    struct v9x_vi_d3d_ps built;
    V9X_D3D_VI_TEXTURE none;
    V9X_D3D_VI_TEXTURE resolved;
    V9X_D3D_VI_PS9_ENTRY *entry;
    v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];
    v9x_u32 ps;
    v9x_u32 reason;
    DWORD high;
    DWORD heap_low;
    DWORD declared;
    DWORD cubes;
    DWORD volumes;
    DWORD unbound = 0ul;
    DWORD sampler;
    DWORD index;
    int ps1x;
    int keep_constants;

    if (draw == 0 || shader == 0 || shader->program == 0 ||
        shader->constants == 0 ||
        !v9x_d3d_vi_ready() || !v9x_d3d_vi_mubuf() ||
        !v9x_vi_cp_addresses(&high, &heap_low)) {
        return 0;
    }
    ps1x = shader->program->major == 1ul;
    v9x_d3d_vi_flip_guard(draw);

    /* The fixed-function map for target, depth, blend, and the alpha
     * test's and fog's terms, as the 1.1 path takes it (the same static
     * draw: both run under the Win16 lock). */
    v9x_d3d_vi_ps_plain = *draw;
    v9x_d3d_vi_ps_plain.texture.object = 0;
    v9x_d3d_vi_ps_plain.texture.levels = 0;
    v9x_d3d_vi_ps_plain.texture1.object = 0;
    v9x_d3d_vi_ps_plain.texture1.levels = 0;
    v9x_d3d_vi_ps_plain.texcoords1 = 0;
    v9x_d3d_vi_ps_plain.specular_enable = 0ul;
    v9x_d3d_vi_ps_plain.color_key_enable = 0ul;
    none.format = V9X_D3D_VI_TEXTURE_UNKNOWN;
    none.levels = 1ul;
    none.cube = 0ul;
    none.snorm = 0ul;
    none.volume = 0ul;
    none.depth = 0ul;
    reason = v9x_d3d_vi_map_draw(&v9x_d3d_vi_ps_plain, &none, 0, high,
                                 heap_low, v9x_d3d_vi_depth_bytes(draw),
                                 &state, 0, &ps, &built);
    reason = v9x_d3d_vi_gfx9_pass(reason, &state);
    if (reason != V9X_D3D_VI_REFUSE_NONE) {
        v9x_d3d_vi_count_refusal(draw, reason);
        return 0;
    }

    /* The constants, ints and bools as the last draw made them when they
     * are the same values for the same program (constants_version, r3d.h):
     * their conversion was a sixth of a draw on the t630 (docs\decisions\
     * 2026-12-21-gcn-per-draw-cost.md). The draw's own terms after them
     * (fog, alpha reference, bump, luminance) are written every draw. */
    keep_constants = shader->constants_version != 0ul &&
                     shader->constants_version ==
                         v9x_d3d_vi_ps9_made_version &&
                     shader->program == v9x_d3d_vi_ps9_made_program &&
                     shader->serial == v9x_d3d_vi_ps9_made_serial;

    /* Each declared sampler's T# and S#; a sampler with no texture is
     * unbound. */
    if (!keep_constants) {
        v9x_d3d_vi_ps9_made_version = 0ul;  /* until made again below */
    }
    for (index = 0ul;
         index < (keep_constants ? V9X_VI_PS20_CONST_TABLE
                                 : V9X_VI_PS20_TABLE_DWORDS);
         ++index) {
        v9x_d3d_vi_ps9_table[index] = 0ul;
    }
    v9x_d3d_vi_ps9_declared(shader->program, &declared, &cubes, &volumes);
    v9x_d3d_vi_border_reset();
    for (sampler = 0ul; sampler < V9X_R3D_SHADER9_SAMPLERS; ++sampler) {
        if ((declared & (1ul << sampler)) == 0ul) {
            continue;
        }
        if (shader->texture[sampler].object == 0) {
            unbound |= 1ul << sampler;
            continue;
        }
        resolved.format = V9X_D3D_VI_TEXTURE_UNKNOWN;
        resolved.levels = 1ul;
        resolved.cube = 0ul;
        v9x_d3d_vi_resolve_texture(&shader->texture[sampler], &resolved);
        if (ps1x && resolved.cube != 0ul) {
            cubes |= 1ul << sampler;    /* 1.x: the texture decides */
        }
        /* A volume where the program declares one, and only there
         * (slice 5f5): a 1.x program declares none. */
        if ((resolved.cube != 0ul) != ((cubes & (1ul << sampler)) != 0ul) ||
            (resolved.volume != 0ul) !=
                ((volumes & (1ul << sampler)) != 0ul)) {
            v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_STATE);
            return 0;
        }
        reason = v9x_d3d_vi_map_shader_unit(&shader->texture[sampler],
                                            &resolved, high, heap_low, &unit);
        reason = v9x_d3d_vi_gfx9_pass(reason, &unit);
        if (reason != V9X_D3D_VI_REFUSE_NONE) {
            v9x_d3d_vi_count_refusal(draw, reason);
            return 0;
        }
        /* Fenced as a group (vi_cp.c), as the 1.1 path's stages. */
        if (!v9x_vi_cp_before_read(unit.texture_low)) {
            return 0;
        }
        v9x_d3d_vi_border_note(&unit, sampler);
        v9x_vi_3d_texture_sharps(&unit, sharps);
        for (index = 0ul; index < 8ul; ++index) {
            v9x_d3d_vi_ps9_table[V9X_VI_PS20_T_SHARP + 8ul * sampler +
                                 index] = sharps[index];
        }
        for (index = 0ul; index < 4ul; ++index) {
            v9x_d3d_vi_ps9_table[V9X_VI_PS20_S_SHARP + 4ul * sampler +
                                 index] = sharps[8ul + index];
        }
    }
    if (!keep_constants) {
        v9x_vi_ps20_constants(shader->program, shader->constants,
                              V9X_R3D_SHADER9_CONSTANTS,
                              v9x_d3d_vi_ps9_table + V9X_VI_PS20_CONST_TABLE);
        v9x_vi_ps20_ints(shader->program, shader->ints,
                         v9x_d3d_vi_ps9_table + V9X_VI_PS20_CONST_TABLE);
        v9x_vi_ps20_bools(shader->program, shader->bools,
                          v9x_d3d_vi_ps9_table + V9X_VI_PS20_CONST_TABLE);
        v9x_d3d_vi_ps9_made_version = shader->constants_version;
        v9x_d3d_vi_ps9_made_program = shader->program;
        v9x_d3d_vi_ps9_made_serial = shader->serial;
    }
    if (ps1x) {
        v9x_vi_ps20_bump((const float (*)[4])shader->bump,
                         v9x_d3d_vi_ps9_table + V9X_VI_PS20_CONST_TABLE);
        v9x_vi_ps20_luminance((const float (*)[2])shader->luminance,
                              v9x_d3d_vi_ps9_table +
                                  V9X_VI_PS20_CONST_TABLE);
    }
    /* The map's fog colour is B, G, R in memory order; the table's R, G,
     * B. Its alpha reference is a float on [0, 1]. */
    index = V9X_VI_PS20_CONST_TABLE + V9X_VI_PS20_FOG;
    v9x_d3d_vi_ps9_table[index] = built.fog_colour[2];
    v9x_d3d_vi_ps9_table[index + 1ul] = built.fog_colour[1];
    v9x_d3d_vi_ps9_table[index + 2ul] = built.fog_colour[0];
    v9x_d3d_vi_ps9_table[V9X_VI_PS20_CONST_TABLE + V9X_VI_PS20_ALPHA_REF] =
        built.alpha_ref;

    entry = v9x_d3d_vi_ps9_entry(shader, unbound,
                                 built.fog != 0ul ? 1ul : 0ul,
                                 built.alpha_test != 0ul ? 1ul : 0ul,
                                 built.alpha_test != 0ul ? built.alpha_func
                                                         : 0ul,
                                 ps1x ? cubes : 0ul,
                                 ps1x ? shader->projected : 0ul, flat);
    if (entry == 0) {
        v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_STATE);
        return 0;
    }

    state.texture_low = 0ul;
    state.target_swap = draw->target.format == V9X_R3D_FORMAT_RGB565
                            ? V9X_VI_CB_SWAP_STD_REV : V9X_VI_CB_SWAP_ALT;
    v9x_d3d_vi_export_rgba(&state);
    state.params = V9X_SI_WIDE9_PARAMS;
    state.ps_vgprs = entry->vgprs;
    state.ps_sgprs = entry->sgprs;
    state.ps_kill = entry->kills;
    state.ps_z_export = entry->depth;
    state.ps_position = entry->position;
    state.ps_face = entry->face;
    state.shader_high = state.target_high;
    state.vertex_high = state.target_high;
    state.fence_high = state.target_high;
    state.ps_table_high = state.target_high;
    *out = state;
    *entry_out = entry;
    return 1;
}

static int v9x_d3d_vi_draw_shader9(const V9X_R3D_DRAW *draw,
                                   const V9X_R3D_SHADER9 *shader,
                                   const float *vertices,
                                   DWORD triangle_count)
{
    struct v9x_vi_tl_draw state;
    struct v9x_vi_pm4 stream;
    V9X_D3D_VI_PS9_ENTRY *entry;
    DWORD chunk;
    DWORD started;
    DWORD ps_low;
    DWORD table_low;
    DWORD gpu_low;
    int synced;

    if (vertices == 0 || triangle_count == 0ul) {
        return 0;
    }
    started = V9X_TIME_BEGIN();
    if (!v9x_d3d_vi_ps9_prepare(draw, shader, 0ul, &state, &entry)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    /* The wide9 VS over the core's wide vertices (si_shader.h). */
    state.vs_low = v9x_vi_cp_shader_low(V9X_VI_CP_SLOT_VS_WIDE9);
    state.vs_vgprs = V9X_SI_WIDE9_VS_VGPRS;
    state.vertex_stride = V9X_SI_WIDE9_VERTEX_BYTES;
    state.vertex_resource = v9x_d3d_vi_vertex_resource();

    while (triangle_count != 0ul) {
        chunk = triangle_count > V9X_D3D_VI_PS9_CHUNK ? V9X_D3D_VI_PS9_CHUNK
                                                      : triangle_count;
        ps_low = v9x_d3d_vi_arena_reuse(entry->at, entry->words,
                                        V9X_VI_CP_SHADER_PAD, 1);
        table_low = ps_low != 0ul
                        ? v9x_d3d_vi_arena_reuse(v9x_d3d_vi_ps9_table,
                                                 entry->table_dwords, 0ul, 0)
                        : 0ul;
        gpu_low = table_low != 0ul
                      ? v9x_d3d_vi_arena_copy(
                            (const v9x_u32 *)vertices,
                            chunk * 3ul * V9X_R3D_SHADER9_FLOATS, 0ul)
                      : 0ul;
        if (gpu_low == 0ul) {
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        /* The border table with the chunk (slice 5f3). */
        if (!v9x_d3d_vi_border_put(&state)) {
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        state.ps_low = ps_low;
        state.ps_table_low = table_low;
        state.vertex_low = gpu_low;
        state.vertex_count = chunk * 3ul;
        state.no_fence = 1ul;
        synced = v9x_vi_cp_sync_due();
        state.no_cache_sync = synced ? 0ul : 1ul;

        v9x_d3d_vi_stream_init(&stream);
        if (v9x_vi_3d_tl_draw(&stream, &state) != V9X_STATUS_OK) {
            v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_STATE);
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        v9x_vi_pm4_pad(&stream);
        if (stream.overflow != 0ul) {
            v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_OVERFLOW);
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        V9X_TIME_END(V9X_TIME_DECODE, started);
        if (!v9x_vi_cp_submit_open(stream.dwords, stream.count,
                                   state.target_low, state.depth_low,
                                   synced)) {
            return 0;
        }
        v9x_present_note_submission();
        started = V9X_TIME_BEGIN();
        vertices += chunk * 3ul * V9X_R3D_SHADER9_FLOATS;
        triangle_count -= chunk;
    }
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return 1;
}

/*
 * Step 3 of docs\plans\ati-gcn-hardware-vertex-processing.md: the
 * runtime's transformed vertices read in place. The fetch VS for a plan
 * is built once and kept, round robin. Its words are a function of the
 * plan alone, so a slot another process filled is as good as one of this
 * process's (HAL statics are shared).
 */
#define V9X_D3D_VI_VSFETCH_SLOTS 4ul
/* A draw's vertices and indices each go into one arena allocation, which
 * vi_cp.c caps at a quarter of the arena; a draw past this is declined to
 * the core's own path. */
#define V9X_D3D_VI_FETCH_BYTES_MAX (256ul * 1024ul)
/* The V#s' STRIDE, 14 bits (vi_3d.c's VI_GFX6_STRIDE_MAX). */
#define V9X_D3D_VI_FETCH_STRIDE_MAX 0x3ffful

typedef struct v9x_d3d_vi_vsfetch_slot {
    DWORD words;
    struct v9x_vi_vsfetch key;
    v9x_u32 code[V9X_VI_VSFETCH_MAX];
} V9X_D3D_VI_VSFETCH_SLOT;

static V9X_D3D_VI_VSFETCH_SLOT
    v9x_d3d_vi_vsfetch_slots[V9X_D3D_VI_VSFETCH_SLOTS];
static DWORD v9x_d3d_vi_vsfetch_next;

static const V9X_D3D_VI_VSFETCH_SLOT *v9x_d3d_vi_vsfetch(
    const V9X_VP_WIDE9_PLAN *plan)
{
    struct v9x_vi_vsfetch key;
    V9X_D3D_VI_VSFETCH_SLOT *slot;
    DWORD index;
    DWORD quad;

    for (index = 0ul; index < sizeof(key); ++index) {
        ((BYTE *)&key)[index] = 0u;
    }
    key.loaded = plan->loaded;
    for (quad = 0ul; quad < V9X_VI_VSFETCH_QUADS; ++quad) {
        if ((plan->loaded & (1ul << quad)) != 0ul) {
            key.offset[quad] = plan->offset[quad];
        }
    }
    for (index = 0ul; index < V9X_D3D_VI_VSFETCH_SLOTS; ++index) {
        slot = &v9x_d3d_vi_vsfetch_slots[index];
        if (slot->words != 0ul && slot->key.loaded == key.loaded) {
            for (quad = 0ul; quad < V9X_VI_VSFETCH_QUADS; ++quad) {
                if (slot->key.offset[quad] != key.offset[quad]) {
                    break;
                }
            }
            if (quad == V9X_VI_VSFETCH_QUADS) {
                return slot;
            }
        }
    }
    slot = &v9x_d3d_vi_vsfetch_slots[v9x_d3d_vi_vsfetch_next];
    v9x_d3d_vi_vsfetch_next =
        (v9x_d3d_vi_vsfetch_next + 1ul) % V9X_D3D_VI_VSFETCH_SLOTS;
    slot->words = 0ul;
    ++v9x_d3d_vi_code_generation;
    slot->key = key;
    slot->words = v9x_vi_shader_vsfetch(&key, slot->code);
    /* The Oland's and Mullins' words, as the pixel shaders'. */
    if (slot->words != 0ul &&
        !v9x_d3d_vi_chip_words(slot->code, slot->words)) {
        slot->words = 0ul;
    }
    return slot->words != 0ul ? slot : 0;
}

/*
 * The draw. -1, nothing submitted, for anything the fetch does not take, so
 * the core draws it as before.
 */
static int v9x_d3d_vi_draw_shader9_fetch(const V9X_R3D_DRAW *draw,
                                         const V9X_R3D_SHADER9 *shader,
                                         const V9X_D3D_FETCH9 *fetch)
{
    struct v9x_vi_tl_draw state;
    struct v9x_vi_pm4 stream;
    V9X_D3D_VI_PS9_ENTRY *entry;
    const V9X_D3D_VI_VSFETCH_SLOT *vs;
    v9x_u32 sharps[4ul * V9X_VI_VSFETCH_QUADS];
    v9x_u32 word3;
    DWORD stride;
    DWORD records;
    DWORD prim;
    DWORD quad;
    DWORD high;
    DWORD heap_low;
    DWORD started;
    DWORD ps_low;
    DWORD table_low;
    DWORD vs_low;
    DWORD vertex_low;
    DWORD sharps_low;
    DWORD index_low = 0ul;
    int synced;

    /* Each refusal its own negative number, which the core counts
     * (d3d_internal.h's draw_shader9_fetch). */
    if (fetch == 0 || fetch->vertex_count == 0ul ||
        (fetch->resident == 0ul &&
         (fetch->vertices == 0 || fetch->vertex_bytes == 0ul)) ||
        (fetch->resident != 0ul &&
         (fetch->records == 0ul || (fetch->vertex_offset & 3ul) != 0ul)) ||
        !v9x_vi_cp_addresses(&high, &heap_low)) {
        return -1;   /* addresses */
    }
    if (fetch->resident == 0ul &&
        fetch->vertex_bytes > V9X_D3D_VI_FETCH_BYTES_MAX) {
        return V9X_D3D_FETCH_TOO_LARGE;   /* past the largest allocation */
    }
    stride = fetch->plan.stride;
    if (stride == 0ul || stride > V9X_D3D_VI_FETCH_STRIDE_MAX) {
        return -2;   /* stride */
    }
    /* The draw's own primitive: a strip or fan goes to the VGT as one
     * (vi_3d.h), not rebuilt into a list on the CPU. */
    prim = fetch->primitive == V9X_D3DPT_TRIANGLESTRIP ? V9X_VI_PRIM_TRISTRIP
           : fetch->primitive == V9X_D3DPT_TRIANGLEFAN ? V9X_VI_PRIM_TRIFAN
           : fetch->primitive == V9X_D3DPT_TRIANGLELIST ? 0ul
           : 0xfffffffful;
    if (prim == 0xfffffffful) {
        return -3;   /* primitive */
    }
    if (fetch->index_count != 0ul
            ? ((fetch->resident == 0ul &&
                (fetch->indices == 0 ||
                 fetch->index_count > V9X_D3D_VI_INDEXED_INDICES)) ||
               (prim == 0ul ? (fetch->index_count % 3ul) != 0ul
                            : fetch->index_count < 3ul))
            : (prim == 0ul ? (fetch->vertex_count % 3ul) != 0ul
                           : fetch->vertex_count < 3ul)) {
        return -3;   /* count */
    }
    vs = v9x_d3d_vi_vsfetch(&fetch->plan);
    if (vs == 0) {
        return -4;   /* fetch VS */
    }

    /* A V# per fetched quad, over the one copy of the vertices: its
     * stride the application's, its records the draw's vertices, counted
     * in bytes on GFX8 as the wide VS's are (vi_3d.c, V9XD32 T12 on the
     * t630). */
    for (quad = 0ul; quad < 4ul * V9X_VI_VSFETCH_QUADS; ++quad) {
        sharps[quad] = 0ul;
    }
    /* Resident: what the buffer holds from the first vertex (an index
     * past it reads zeros through the bound). */
    records = fetch->resident != 0ul ? fetch->records : fetch->vertex_count;
    if (v9x_d3d_vi_gfx8()) {
        records *= stride;
    }

    started = V9X_TIME_BEGIN();
    if (!v9x_d3d_vi_ps9_prepare(draw, shader, 0ul, &state, &entry)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return -5;   /* ps9_prepare */
    }
    ps_low = v9x_d3d_vi_arena_reuse(entry->at, entry->words,
                                    V9X_VI_CP_SHADER_PAD, 1);
    table_low = ps_low != 0ul
                    ? v9x_d3d_vi_arena_reuse(v9x_d3d_vi_ps9_table,
                                             entry->table_dwords, 0ul, 0)
                    : 0ul;
    vs_low = table_low != 0ul
                 ? v9x_d3d_vi_arena_reuse(vs->code, vs->words,
                                          V9X_VI_CP_SHADER_PAD, 1)
                 : 0ul;
    vertex_low = vs_low == 0ul ? 0ul
                 : fetch->resident != 0ul
                     ? heap_low + v9x_hal->fb.vram_bytes +
                           fetch->vertex_offset
                     : v9x_d3d_vi_arena_bytes(fetch->vertices,
                                              fetch->vertex_bytes);
    if (vertex_low == 0ul) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return -6;   /* arena */
    }
    for (quad = 0ul; quad < V9X_VI_VSFETCH_QUADS; ++quad) {
        if ((fetch->plan.loaded & (1ul << quad)) == 0ul) {
            continue;
        }
        if (!v9x_vi_fetch_word3(fetch->plan.type[quad], &word3)) {
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return -7;   /* element type */
        }
        sharps[4ul * quad] = vertex_low;
        sharps[4ul * quad + 1ul] = (high & 0x0000fffful) | (stride << 16);
        sharps[4ul * quad + 2ul] = records;
        sharps[4ul * quad + 3ul] = word3;
    }
    sharps_low = v9x_d3d_vi_arena_copy(sharps, 4ul * V9X_VI_VSFETCH_QUADS,
                                       0ul);
    if (sharps_low != 0ul && fetch->index_count != 0ul) {
        index_low = fetch->resident != 0ul
                        ? heap_low + v9x_hal->fb.vram_bytes +
                              fetch->index_offset
                        : v9x_d3d_vi_arena_bytes(
                              (const v9x_u8 *)fetch->indices,
                              fetch->index_count * 2ul);
    }
    if (sharps_low == 0ul ||
        (fetch->index_count != 0ul && index_low == 0ul) ||
        !v9x_d3d_vi_border_put(&state)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return -6;   /* arena, border */
    }

    state.vs_low = vs_low;
    state.vs_vgprs = V9X_VI_VSFETCH_VGPRS;
    state.vs_sgprs = V9X_VI_VSFETCH_SGPRS;
    state.vs_table_low = sharps_low;
    state.vertex_resource = 0ul;
    state.vertex_stride = 0ul;
    state.ps_low = ps_low;
    state.ps_table_low = table_low;
    state.vertex_low = vertex_low;
    state.vertex_count = fetch->vertex_count;
    state.index_low = index_low;
    /* The indices are in the arena, beside the vertices: its high half,
     * as the indexed TL path sets it. Left 0 (map_draw clears the
     * state), every indexed in-place draw read its indices from the wrong
     * 4 GiB and drew nothing while counted as drawn (V9XD9 /gputime's
     * strips on the t630, boot 34). */
    state.index_high = state.target_high;
    state.index_count = fetch->index_count;
    state.index_32 = fetch->resident != 0ul ? fetch->index_32 : 0ul;
    state.primitive = prim;
    /* The fetch VS's position is in clip space; the PA cuts the depth. */
    state.clip_space = 1ul;
    state.z_clip = fetch->z_clip != 0ul ? 1ul : 0ul;
    state.cull = fetch->cull;
    state.no_fence = 1ul;
    synced = v9x_vi_cp_sync_due();
    state.no_cache_sync = synced ? 0ul : 1ul;

    v9x_d3d_vi_stream_init(&stream);
    if (v9x_vi_3d_tl_draw(&stream, &state) != V9X_STATUS_OK) {
        v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_STATE);
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return -8;   /* state */
    }
    v9x_vi_pm4_pad(&stream);
    if (stream.overflow != 0ul) {
        v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_OVERFLOW);
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return -8;   /* overflow */
    }
    V9X_TIME_END(V9X_TIME_DECODE, started);
    if (!v9x_vi_cp_submit_open(stream.dwords, stream.count, state.target_low,
                               state.depth_low, synced)) {
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

/*
 * Step 4's wiring: a draw under a vs_1_1, translated by vi_vs.c, its
 * untransformed vertices fetched by declaration, its constants a block of
 * their own, the clip-space draw state of step 5. Translations are kept
 * by the program's identity (the context's VP state and the function's
 * serial), round robin; a rebuilt slot bumps the code generation, so an
 * arena copy of the old code is not taken for the new
 * (v9x_d3d_vi_arena_reuse).
 */
#define V9X_D3D_VI_VS_SLOTS 64ul
/* A vs_1_1's code fits a slot's own words; a longer program (a vs_2_0
 * unrolled) takes one of a few long buffers, round robin, and the slot
 * that had it is emptied. Four slots, all long, were translated again at
 * nearly every change of material in AquaMark 3, and each miss drops
 * every shader copy the arena holds. */
#define V9X_D3D_VI_VS_CODE_MAX 4096ul
#define V9X_D3D_VI_VS_LONGS    4ul
/* The constants' V# format: four floats a register (D3DDECLTYPE_FLOAT4),
 * as test_vi_vs gives it; buffer_load_dword reads a dword of it. */
#define V9X_D3D_VI_VS_CONST_TYPE 3ul

typedef struct v9x_d3d_vi_vs_slot {
    const void *owner;
    DWORD serial;
    /* The inputs' byte offsets and which are defaulted: the code bakes
     * them in, and one function may be drawn under several
     * declarations. */
    struct v9x_vi_vs_desc desc;
    struct v9x_vi_vs_info info;     /* words 0: an empty slot */
    v9x_u32 *at;                    /* code, or a long buffer */
    v9x_u32 code[V9X_D3D_VI_VS_CODE_MAX];
} V9X_D3D_VI_VS_SLOT;

static v9x_u32 v9x_d3d_vi_vs_long[V9X_D3D_VI_VS_LONGS][V9X_VI_VS_WORDS_MAX];
static V9X_D3D_VI_VS_SLOT *v9x_d3d_vi_vs_long_owner[V9X_D3D_VI_VS_LONGS];
static DWORD v9x_d3d_vi_vs_long_next;

static V9X_D3D_VI_VS_SLOT v9x_d3d_vi_vs_slots[V9X_D3D_VI_VS_SLOTS];
static DWORD v9x_d3d_vi_vs_next;
/* The constant block last made, and what it was made from: kept in the
 * arena while its epoch holds (v9x_d3d_vi_arena_reuse's rule). */
static v9x_u32 v9x_d3d_vi_vs_block[4ul * V9X_VI_VS_CONSTANTS];
static const void *v9x_d3d_vi_vs_block_owner;
static DWORD v9x_d3d_vi_vs_block_version;
static DWORD v9x_d3d_vi_vs_block_serial;
static DWORD v9x_d3d_vi_vs_block_epoch;
static DWORD v9x_d3d_vi_vs_block_low;

static const V9X_D3D_VI_VS_SLOT *v9x_d3d_vi_vs_translate(
    const struct v9x_d3d_vs9 *vs)
{
    V9X_D3D_VI_VS_SLOT *slot;
    struct v9x_vi_vs_desc desc;
    DWORD index;
    DWORD n;
    v9x_status status;

    /* Offsets of inputs not fetched are 0, so they do not split slots. */
    for (n = 0ul; n < V9X_VI_VS_INPUTS; ++n) {
        desc.offset[n] = (vs->inputs.inputs & (1ul << n)) != 0ul
                             ? vs->inputs.offset[n] : 0ul;
    }
    desc.defaulted = vs->inputs.defaulted;
    desc.points = ((vs->points & V9X_D3D_VS9_POINTS) != 0ul
                       ? V9X_VI_VS_POINTS : 0ul) |
                  ((vs->points & V9X_D3D_VS9_SPRITE) != 0ul
                       ? V9X_VI_VS_SPRITE : 0ul);
    /* The core's fog modes are the translator's (d3d_fog.h, vi_vs.h). */
    desc.fog = vs->fog;
    for (index = 0ul; index < V9X_D3D_VI_VS_SLOTS; ++index) {
        slot = &v9x_d3d_vi_vs_slots[index];
        if (slot->info.words == 0ul || slot->owner != vs->owner ||
            slot->serial != vs->serial ||
            slot->desc.defaulted != desc.defaulted ||
            slot->desc.points != desc.points ||
            slot->desc.fog != desc.fog) {
            continue;
        }
        for (n = 0ul; n < V9X_VI_VS_INPUTS &&
                      slot->desc.offset[n] == desc.offset[n]; ++n) {
        }
        if (n == V9X_VI_VS_INPUTS) {
            return slot;
        }
    }
    slot = &v9x_d3d_vi_vs_slots[v9x_d3d_vi_vs_next];
    v9x_d3d_vi_vs_next = (v9x_d3d_vi_vs_next + 1ul) % V9X_D3D_VI_VS_SLOTS;
    slot->info.words = 0ul;
    ++v9x_d3d_vi_code_generation;
    slot->at = slot->code;
    status = v9x_vi_vs_build(slot->code, V9X_D3D_VI_VS_CODE_MAX, vs->program,
                             &desc, &slot->info);
    if (status == V9X_STATUS_INSUFFICIENT_MEMORY) {
        n = v9x_d3d_vi_vs_long_next;
        v9x_d3d_vi_vs_long_next = (n + 1ul) % V9X_D3D_VI_VS_LONGS;
        /* Only if its owner still runs from it: the owner may have been
         * given a short program since. */
        if (v9x_d3d_vi_vs_long_owner[n] != 0 &&
            v9x_d3d_vi_vs_long_owner[n]->at == v9x_d3d_vi_vs_long[n]) {
            v9x_d3d_vi_vs_long_owner[n]->info.words = 0ul;
        }
        v9x_d3d_vi_vs_long_owner[n] = slot;
        slot->at = v9x_d3d_vi_vs_long[n];
        status = v9x_vi_vs_build(slot->at, V9X_VI_VS_WORDS_MAX, vs->program,
                                 &desc, &slot->info);
    }
    if (status != V9X_STATUS_OK) {
        slot->info.words = 0ul;
        return 0;
    }
    /* SI's words on the Oland and Mullins, whose SMRD is the same. A
     * constant past c63 is out of reach of its load's immediate, so its
     * offset goes through one SGPR more. */
    if (v9x_d3d_vi_gfx6() || v9x_d3d_vi_gfx7()) {
        if (v9x_si_vertex_from_vi(slot->at, slot->info.words,
                                  slot->info.sgprs, 0) != V9X_STATUS_OK) {
            slot->info.words = 0ul;
            return 0;
        }
        ++slot->info.sgprs;
    }
    slot->owner = vs->owner;
    slot->serial = vs->serial;
    slot->desc = desc;
    return slot;
}

/*
 * The resident buffer span (steps 3 and 4 of docs\plans\
 * ati-gcn-resident-vertex-buffers.md): on every row but the Cezanne's, the
 * V9X_VI_VB_SPAN_BYTES the 16-bit side took off the top of a full heap
 * mapping (ati_hw16.c), found where the heap ends. Only where the heap and
 * the span add up to the full mapping again: a halved mapping has neither.
 * The GPU reads it at the heap's address plus the same offset.
 */
static int v9x_d3d_vi_buffer_span(DWORD *linear, DWORD *bytes)
{
    if (v9x_hal == 0 || (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        v9x_d3d_vi_gfx9() ||
        v9x_hal->fb.vram_bytes != V9X_VI_VB_SPAN_MAP_BYTES -
                                      V9X_VI_VB_SPAN_BYTES) {
        return 0;
    }
    *linear = v9x_hal->fb.linear_base + v9x_hal->fb.vram_bytes;
    *bytes = V9X_VI_VB_SPAN_BYTES;
    return 1;
}

static const V9X_D3D_BUFFER_OPS v9x_d3d_vi_buffer_ops = {
    v9x_d3d_vi_buffer_span,
    v9x_vi_cp_fence_next,
    v9x_vi_cp_completed,
    v9x_vi_cp_starts_count,
    v9x_vi_cp_wait_stamp,
    v9x_vi_cp_note_cpu_write
};

static int v9x_d3d_vi_draw_shader9_vs(const V9X_R3D_DRAW *draw,
                                      const V9X_R3D_SHADER9 *shader,
                                      const struct v9x_d3d_vs9 *vs)
{
    struct v9x_vi_tl_draw state;
    struct v9x_vi_pm4 stream;
    V9X_D3D_VI_PS9_ENTRY *entry;
    const V9X_D3D_VI_VS_SLOT *code;
    v9x_u32 table[4ul * V9X_VI_VS_TABLE_ENTRIES];
    DWORD stream_low[V9X_D3D_VS9_STREAMS];
    DWORD high;
    DWORD heap_low;
    DWORD ps_low;
    DWORD ps_table_low;
    DWORD vs_low;
    DWORD table_low;
    DWORD consts_low;
    DWORD index_low = 0ul;
    DWORD epoch;
    DWORD prim;
    DWORD n;
    v9x_u32 word3;
    int synced;

    if (vs == 0 || vs->program == 0 || vs->vertex_count == 0ul ||
        !v9x_vi_cp_addresses(&high, &heap_low)) {
        return -1;
    }
    prim = vs->primitive == V9X_D3DPT_TRIANGLESTRIP ? V9X_VI_PRIM_TRISTRIP
           : vs->primitive == V9X_D3DPT_TRIANGLEFAN ? V9X_VI_PRIM_TRIFAN
           : vs->primitive == V9X_D3DPT_TRIANGLELIST ? 0ul
           : vs->primitive == V9X_D3DPT_LINELIST ? V9X_VI_PRIM_LINELIST
           : vs->primitive == V9X_D3DPT_LINESTRIP ? V9X_VI_PRIM_LINESTRIP
           : 0xfffffffful;
    /* Resident indices are read in place, so the copy's bound does not
     * apply to them; a resident draw's indices made on the CPU (a point
     * list's corners, vs->indices set) are copied as ever. */
    if (prim == 0xfffffffful ||
        (vs->index_count != 0ul &&
         (vs->resident == 0ul || vs->indices != 0) &&
         (vs->indices == 0 ||
          vs->index_count > V9X_D3D_VI_INDEXED_INDICES))) {
        return -3;
    }
    code = v9x_d3d_vi_vs_translate(vs);
    if (code == 0) {
        return -4;
    }
    /* Flat shading: the core never sees these colours to copy them. */
    if (!v9x_d3d_vi_ps9_prepare(draw, shader,
                                draw->shade_mode == V9X_R3D_SHADE_FLAT
                                    ? 1ul : 0ul,
                                &state, &entry)) {
        return -5;
    }

    /* The pixel shader and its table, the vertex shader's code. */
    ps_low = v9x_d3d_vi_arena_reuse(entry->at, entry->words,
                                    V9X_VI_CP_SHADER_PAD, 1);
    ps_table_low = ps_low != 0ul
                       ? v9x_d3d_vi_arena_reuse(v9x_d3d_vi_ps9_table,
                                                entry->table_dwords, 0ul, 0)
                       : 0ul;
    vs_low = ps_table_low != 0ul
                 ? v9x_d3d_vi_arena_reuse(code->at, code->info.words,
                                          V9X_VI_CP_SHADER_PAD, 1)
                 : 0ul;
    if (vs_low == 0ul) {
        return -6;
    }

    /* Each stream an input reads, once. */
    for (n = 0ul; n < V9X_D3D_VS9_STREAMS; ++n) {
        stream_low[n] = 0ul;
    }
    for (n = 0ul; n < V9X_VI_VS_INPUTS; ++n) {
        DWORD s = vs->inputs.stream[n];

        if ((code->info.inputs & (1ul << n)) == 0ul) {
            continue;
        }
        /* A resident stream: read where it is, in the span past the heap
         * (v9x_d3d_vi_buffer_span), at a dword the fetch can address. */
        if (vs->resident != 0ul) {
            if (s >= V9X_D3D_VS9_STREAMS || vs->stream_records[s] == 0ul ||
                vs->stream_stride[s] > V9X_D3D_VI_FETCH_STRIDE_MAX ||
                (vs->stream_offset[s] & 3ul) != 0ul) {
                return -1;
            }
            stream_low[s] = heap_low + v9x_hal->fb.vram_bytes +
                            vs->stream_offset[s];
            continue;
        }
        if (s >= V9X_D3D_VS9_STREAMS || vs->stream_data[s] == 0 ||
            vs->stream_bytes[s] == 0ul ||
            vs->stream_stride[s] > V9X_D3D_VI_FETCH_STRIDE_MAX) {
            return -1;
        }
        if (vs->stream_bytes[s] > V9X_D3D_VI_FETCH_BYTES_MAX) {
            return V9X_D3D_FETCH_TOO_LARGE;
        }
        if (stream_low[s] == 0ul) {
            stream_low[s] = v9x_d3d_vi_arena_bytes(vs->stream_data[s],
                                                   vs->stream_bytes[s]);
            if (stream_low[s] == 0ul) {
                return -6;
            }
        }
    }

    /* The constant block: kept while it is the same block in the same
     * arena epoch, else made again (the program's def over the
     * application's) and copied. */
    epoch = v9x_vi_cp_vertex_epoch();
    if (v9x_d3d_vi_vs_block_low != 0ul &&
        v9x_d3d_vi_vs_block_owner == vs->owner &&
        v9x_d3d_vi_vs_block_version == vs->constants_version &&
        v9x_d3d_vi_vs_block_serial == vs->serial &&
        v9x_d3d_vi_vs_block_epoch == epoch) {
        consts_low = v9x_d3d_vi_vs_block_low;
    } else {
        /* Only the rows the code reads: all 256 at every change were a
         * tenth of AquaMark 3's time on the t630. The block is keyed on
         * the program, so another that reads more makes its own. */
        DWORD rows = code->info.constants != 0ul ? code->info.constants
                                                 : 1ul;

        v9x_vi_vs_constants(vs->program, (const float (*)[4])vs->constants,
                            V9X_VI_VS_CONSTANTS, v9x_d3d_vi_vs_block, rows);
        consts_low = v9x_d3d_vi_arena_copy(v9x_d3d_vi_vs_block, 4ul * rows,
                                           0ul);
        if (consts_low == 0ul) {
            return -6;
        }
        v9x_d3d_vi_vs_block_low = v9x_vi_cp_vertex_epoch() == epoch
                                      ? consts_low : 0ul;
        v9x_d3d_vi_vs_block_owner = vs->owner;
        v9x_d3d_vi_vs_block_version = vs->constants_version;
        v9x_d3d_vi_vs_block_serial = vs->serial;
        v9x_d3d_vi_vs_block_epoch = epoch;
    }

    /* The table: a V# per input, its stream's copy, stride and records
     * (in bytes on GFX8 when strided, as the fetch VS's), the element's
     * format; the constants' V# over the block. */
    for (n = 0ul; n < 4ul * V9X_VI_VS_TABLE_ENTRIES; ++n) {
        table[n] = 0ul;
    }
    for (n = 0ul; n < V9X_VI_VS_INPUTS; ++n) {
        DWORD s = vs->inputs.stream[n];
        DWORD stride;
        DWORD records;

        if ((code->info.inputs & (1ul << n)) == 0ul) {
            continue;
        }
        stride = vs->stream_stride[s];
        /* A resident stream's records are what its buffer holds from
         * there: an index past them reads zeros through the bound
         * (decision 3 of the plan), where Direct3D leaves it undefined. */
        records = vs->resident != 0ul ? vs->stream_records[s]
                                      : vs->vertex_count;
        if (!v9x_vi_fetch_word3(vs->inputs.type[n], &word3)) {
            return -7;
        }
        table[4ul * n] = stream_low[s];
        table[4ul * n + 1ul] = (high & 0x0000fffful) | (stride << 16);
        table[4ul * n + 2ul] = v9x_d3d_vi_gfx8() && stride != 0ul
                                   ? records * stride
                                   : records;
        table[4ul * n + 3ul] = word3;
    }
    if (!v9x_vi_fetch_word3(V9X_D3D_VI_VS_CONST_TYPE, &word3)) {
        return -7;
    }
    table[4ul * V9X_VI_VS_TABLE_CONST_SHARP] = consts_low;
    table[4ul * V9X_VI_VS_TABLE_CONST_SHARP + 1ul] = high & 0x0000fffful;
    table[4ul * V9X_VI_VS_TABLE_CONST_SHARP + 2ul] =
        16ul * V9X_VI_VS_CONSTANTS;
    table[4ul * V9X_VI_VS_TABLE_CONST_SHARP + 3ul] = word3;
    /* Point mode's figures, entries 17 and 18 (vi_vs.h). */
    if (vs->points != 0ul) {
        union {
            float f;
            v9x_u32 u;
        } fig;

        for (n = 0ul; n < 5ul; ++n) {
            fig.f = vs->point_fig[n];
            table[4ul * V9X_VI_VS_TABLE_POINT + n] = fig.u;
        }
    }
    if (vs->fog != 0ul) {
        union {
            float f;
            v9x_u32 u;
        } fig;

        for (n = 0ul; n < 2ul; ++n) {
            fig.f = vs->fog_fig[n];
            table[V9X_VI_VS_TABLE_FOG + n] = fig.u;
        }
    }
    table_low = v9x_d3d_vi_arena_copy(
        table, 4ul * V9X_VI_VS_TABLE_ENTRIES, 0ul);
    if (table_low != 0ul && vs->index_count != 0ul) {
        index_low = vs->resident != 0ul && vs->indices == 0
                        ? heap_low + v9x_hal->fb.vram_bytes +
                              vs->index_offset
                        : v9x_d3d_vi_arena_bytes(
                              (const v9x_u8 *)vs->indices,
                              vs->index_count * 2ul);
    }
    if (table_low == 0ul || (vs->index_count != 0ul && index_low == 0ul) ||
        !v9x_d3d_vi_border_put(&state)) {
        return -6;
    }

    state.vs_low = vs_low;
    state.vs_vgprs = code->info.vgprs;
    state.vs_sgprs = code->info.sgprs;
    state.vs_table_low = table_low;
    state.vs_consts_low = consts_low;
    state.vertex_high = state.target_high;
    state.vertex_resource = 0ul;
    state.vertex_stride = 0ul;
    state.ps_low = ps_low;
    state.ps_table_low = ps_table_low;
    state.vertex_count = vs->vertex_count;
    state.index_low = index_low;
    state.index_high = state.target_high;
    state.index_count = vs->index_count;
    state.index_32 = vs->resident != 0ul && vs->indices == 0 ? vs->index_32
                                                              : 0ul;
    state.primitive = prim;
    /* Step 5's state: Direct3D clip coordinates through the viewport. */
    state.clip_space = 1ul;
    state.viewport = 1ul;
    v9x_vi_3d_viewport(vs->viewport[0], vs->viewport[1], vs->viewport[2],
                       vs->viewport[3], vs->viewport[4], vs->viewport[5],
                       state.vport);
    for (n = 0ul; n < 4ul; ++n) {
        state.vport_rect[n] = vs->vport_rect[n];
    }
    {
        union {
            float f;
            v9x_u32 u;
        } z;

        z.f = vs->viewport[4];
        state.vport_z[0] = z.u;
        z.f = vs->viewport[5];
        state.vport_z[1] = z.u;
    }
    state.cull = vs->cull;
    state.z_clip = vs->z_clip != 0ul ? 1ul : 0ul;
    state.planes = vs->planes;
    for (n = 0ul; n < vs->planes * 4ul; ++n) {
        union {
            float f;
            v9x_u32 u;
        } value;

        value.f = vs->plane[n / 4ul][n % 4ul];
        state.plane[n / 4ul][n % 4ul] = value.u;
    }
    /* Flat shading: the two colours, which come first; the fog factor is a
     * parameter of its own (vi_ps20.h). */
    state.flat_params = draw->shade_mode == V9X_R3D_SHADE_FLAT
                            ? V9X_VI_PS20_PARAM_TEXTURE : 0ul;
    state.no_fence = 1ul;
    synced = v9x_vi_cp_sync_due();
    state.no_cache_sync = synced ? 0ul : 1ul;

    v9x_d3d_vi_stream_init(&stream);
    if (v9x_vi_3d_tl_draw(&stream, &state) != V9X_STATUS_OK) {
        v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_STATE);
        return -8;
    }
    v9x_vi_pm4_pad(&stream);
    if (stream.overflow != 0ul) {
        v9x_d3d_vi_count_refusal(draw, V9X_D3D_VI_REFUSE_OVERFLOW);
        return -8;
    }
    if (!v9x_vi_cp_submit_open(stream.dwords, stream.count, state.target_low,
                               state.depth_low, synced)) {
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

/* One corner of a fill's rectangle: a flat colour, no texture. */
static void v9x_d3d_vi_fill_vertex(V9X_R3D_VERTEX *vertex, LONG x, LONG y,
                                   float z, DWORD color)
{
    vertex->sx = (float)x;
    vertex->sy = (float)y;
    vertex->sz = z;
    vertex->rhw = 1.0f;
    vertex->color = color;
    vertex->specular = 0ul;
    vertex->tu = 0.0f;
    vertex->tv = 0.0f;
}

/*
 * A fill's rectangle as two triangles under state (target, depth and
 * shaders already set), into the arena and out as an open batch: no fence
 * of its own, so a frame's clears join its draws' group (vi_cp.c), and
 * the shader-cache sync only when due. The core's centres are whole
 * coordinates, so the edges cover pixels left to right - 1.
 */
static int v9x_d3d_vi_rect_draw(struct v9x_vi_tl_draw *state,
                                const LONG *rect, float z, DWORD color)
{
    struct v9x_vi_pm4 stream;
    V9X_R3D_VERTEX vertices[6];
    int synced;

    v9x_d3d_vi_fill_vertex(&vertices[0], rect[0], rect[1], z, color);
    v9x_d3d_vi_fill_vertex(&vertices[1], rect[2], rect[1], z, color);
    v9x_d3d_vi_fill_vertex(&vertices[2], rect[0], rect[3], z, color);
    v9x_d3d_vi_fill_vertex(&vertices[3], rect[2], rect[1], z, color);
    v9x_d3d_vi_fill_vertex(&vertices[4], rect[2], rect[3], z, color);
    v9x_d3d_vi_fill_vertex(&vertices[5], rect[0], rect[3], z, color);
    state->vertex_low = v9x_d3d_vi_arena_copy(
        (const v9x_u32 *)vertices, sizeof(vertices) / 4ul, 0ul);
    if (state->vertex_low == 0ul) {
        return 0;
    }
    state->vertex_count = 6ul;
    state->no_fence = 1ul;

    /* After the arena space is taken, which can make the sync due. */
    synced = v9x_vi_cp_sync_due();
    state->no_cache_sync = synced ? 0ul : 1ul;
    v9x_d3d_vi_stream_init(&stream);
    if (v9x_vi_3d_tl_draw(&stream, state) != V9X_STATUS_OK) {
        return 0;
    }
    v9x_vi_pm4_pad(&stream);
    if (stream.overflow != 0ul ||
        !v9x_vi_cp_submit_open(stream.dwords, stream.count,
                               state->target_low, state->depth_low,
                               synced)) {
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

/*
 * A rectangle of a Z16 or Z24 at value, drawn on the CP: every depth fill,
 * the whole surface's included (eng_vi.c). The SDMA engine cannot write
 * part of one tiled (Cedar's d3d_eg.c the same way), and a fill of all of
 * it there made the CPU wait for the CP first (docs\decisions\
 * 2026-11-18-gcn-batch-cost.md). Two triangles over it, ZFUNC ALWAYS
 * with writes on; the colour target is the Z buffer's own memory named
 * as RGB565, or 8888 for a 32-bit cell, which only sizes the draw: no
 * channel is written. The batch waits for queued SDMA work itself
 * (vi_cp.c).
 */
int v9x_d3d_vi_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                          DWORD value, DWORD mask, int wait)
{
    struct v9x_vi_tl_draw state;
    DWORD high;
    DWORD heap_low;
    DWORD offset;
    DWORD rows;
    DWORD index;
    DWORD bytes;
    int stencil;
    float z;

    (void)wait;
    bytes = v9x_d3d_depth_bytes_per_pixel(surface);
    stencil = v9x_d3d_depth_has_stencil(surface);
    /* Masked fills are a D24S8's: its depth (00FFFFFFh) or stencil
     * (FF000000h) alone (slice 5f4). */
    if (mask != 0ul && (!stencil ||
                        (mask != V9X_BLT_MASK_DEPTH24 &&
                         mask != V9X_BLT_MASK_STENCIL8))) {
        return V9X_BLT_DECLINED;
    }
    if (surface == 0 || rect == 0 || surface->lpGbl == 0 ||
        surface->lpGbl->lPitch <= 0l || !v9x_d3d_vi_ready() ||
        (bytes != 2ul && bytes != 4ul) ||
        rect[0] < 0l || rect[1] < 0l || rect[2] <= rect[0] ||
        rect[3] <= rect[1] ||
        rect[2] > (LONG)surface->lpGbl->wWidth ||
        rect[3] > (LONG)surface->lpGbl->wHeight ||
        !v9x_vi_cp_addresses(&high, &heap_low)) {
        return V9X_BLT_DECLINED;
    }
    offset = v9x_surface_offset(surface);
    if (offset == 0xfffffffful || heap_low + offset < heap_low) {
        return V9X_BLT_DECLINED;
    }
    rows = ((DWORD)surface->lpGbl->wHeight + V9X_D3D_VI_DEPTH_TILE_ROWS - 1ul) &
           ~(V9X_D3D_VI_DEPTH_TILE_ROWS - 1ul);

    for (index = 0ul; index < sizeof(state); ++index) {
        ((unsigned char *)&state)[index] = 0u;
    }
    state.target_low = heap_low + offset;
    state.target_high = high;
    state.pitch_pixels = (DWORD)surface->lpGbl->lPitch / bytes;
    state.height = rows;
    state.format = bytes == 4ul ? V9X_VI_CB_FORMAT_8_8_8_8
                                : V9X_VI_CB_FORMAT_5_6_5;
    state.depth_32 = bytes == 4ul ? 1ul : 0ul;
    state.tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    state.target_mask_none = 1ul;
    state.d3d_pixel_centres = 1ul;
    state.depth_low = state.target_low;
    state.depth_high = high;
    state.depth_func = V9X_VI_ZFUNC_ALWAYS;
    state.depth_write = mask != V9X_BLT_MASK_STENCIL8 ? 1ul : 0ul;
    state.depth_pitch = state.pitch_pixels;
    state.depth_height = rows;
    /* A D24S8's stencil plane takes the value's top byte by REPLACE under
     * ALWAYS, unless the fill is its depth's alone. */
    if (stencil) {
        state.stencil_low = state.depth_low +
                            V9X_D3D_VI_STENCIL_OFFSET(
                                (DWORD)surface->lpGbl->lPitch, rows);
        if (mask != V9X_BLT_MASK_DEPTH24) {
            state.stencil_enable = 1ul;
            state.stencil_func = V9X_VI_ZFUNC_ALWAYS;
            state.stencil_fail = V9X_VI_STENCIL_REPLACE_TEST;
            state.stencil_zfail = V9X_VI_STENCIL_REPLACE_TEST;
            state.stencil_pass = V9X_VI_STENCIL_REPLACE_TEST;
            state.stencil_ref = (value >> 24) & 0xfful;
            state.stencil_mask = 0xfful;
            state.stencil_write_mask = 0xfful;
        }
    }
    /* GFX9: the depth's height on its SW_4KB_Z block and a D24S8's plane
     * where create_surface put it, as a draw's (v9x_d3d_vi_map_gfx9). */
    if (v9x_d3d_vi_gfx9() &&
        v9x_d3d_vi_map_gfx9(&state) != V9X_D3D_VI_REFUSE_NONE) {
        return V9X_BLT_DECLINED;
    }
    state.vs_low = v9x_vi_cp_shader_low(V9X_VI_CP_SLOT_VS);
    state.ps_low = v9x_vi_cp_shader_low(V9X_VI_CP_SLOT_PS_FIRST +
                                        V9X_VI_PS_COLOUR);
    state.shader_high = high;
    state.vertex_high = high;
    state.fence_high = high;

    /* On the cell's full scale: 16 bits, or the low 24 of a 32-bit cell
     * (v9x_d3d_depth_fill_value masks it to depth32_bits); the DB turns
     * the float back into 24-bit UNORM. */
    if (bytes == 4ul) {
        z = (float)(long)(value & 0x00fffffful) / 16777215.0f;
    } else {
        z = (float)(long)(value & 0xfffful) / 65535.0f;
    }
    if (!v9x_d3d_vi_rect_draw(&state, rect, z, 0ul)) {
        return V9X_BLT_DECLINED;
    }
    return V9X_BLT_DONE;
}

/*
 * A 5:6:5 value's channels widened to a D3DCOLOR's eight bits, each
 * field's top bits repeated below it: the CB's UNORM conversion of the
 * result back to five and six bits returns the field it came from.
 */
static DWORD v9x_d3d_vi_rgb565_color(DWORD value)
{
    DWORD red = (value >> 11) & 0x1ful;
    DWORD green = (value >> 5) & 0x3ful;
    DWORD blue = value & 0x1ful;

    red = (red << 3) | (red >> 2);
    green = (green << 2) | (green >> 4);
    blue = (blue << 3) | (blue >> 2);
    return 0xff000000ul | (red << 16) | (green << 8) | blue;
}

/*
 * A rectangle of a render target at value (in the surface's own format),
 * drawn on the CP as d3d_core.c's Clear and DirectDraw's colour fills ask
 * (eng_vi.c). On the SDMA engine each one made the CPU wait for the CP
 * to drain first: 31,642 colour fills in one 3DMark 2001 SE run
 * (docs\decisions\2026-11-18-gcn-batch-cost.md). Only a 3D device's
 * surface, in the two layouts the CB draws here: 5:6:5 and 32 bpp, all
 * four bytes written as value has them. Anything else, and any surface
 * the CB's linear-aligned rules refuse, is declined to the SDMA fill.
 */
int v9x_d3d_vi_color_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                          DWORD value)
{
    struct v9x_vi_tl_draw state;
    const V9X_DDPIXELFORMAT *format;
    DWORD high;
    DWORD heap_low;
    DWORD offset;
    DWORD pitch;
    DWORD bytes;
    DWORD color;
    DWORD index;

    if (surface == 0 || rect == 0 || surface->lpGbl == 0 ||
        surface->lpGbl->lPitch <= 0l || !v9x_d3d_vi_ready() ||
        (surface->ddsCaps & V9X_DDSCAPS_3DDEVICE) == 0ul ||
        rect[0] < 0l || rect[1] < 0l || rect[2] <= rect[0] ||
        rect[3] <= rect[1] ||
        rect[2] > (LONG)surface->lpGbl->wWidth ||
        rect[3] > (LONG)surface->lpGbl->wHeight ||
        !v9x_vi_cp_addresses(&high, &heap_low)) {
        return V9X_BLT_DECLINED;
    }

    /* The surface's own format when it carries one, else the display's,
     * as d3d_core.c classifies a render target. */
    format = (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul
                 ? &surface->lpGbl->ddpfSurface
                 : &v9x_hal->info.vmiData.ddpfDisplay;
    if ((format->dwFlags & V9X_DDPF_RGB) == 0ul) {
        return V9X_BLT_DECLINED;
    }
    for (index = 0ul; index < sizeof(state); ++index) {
        ((unsigned char *)&state)[index] = 0u;
    }
    if (format->dwRGBBitCount == 32ul) {
        bytes = 4ul;
        state.format = V9X_VI_CB_FORMAT_8_8_8_8;
        color = value;
    } else if (format->dwRGBBitCount == 16ul &&
               format->dwRBitMask == 0x0000f800ul &&
               format->dwGBitMask == 0x000007e0ul &&
               format->dwBBitMask == 0x0000001ful) {
        bytes = 2ul;
        state.format = V9X_VI_CB_FORMAT_5_6_5;
        color = v9x_d3d_vi_rgb565_color(value);
    } else {
        return V9X_BLT_DECLINED;
    }

    /* d3d_vi_map.c's target rules: rows of whole 64 bytes and 8-pixel
     * tiles, the slice whole 64-pixel tiles, the base on 256 bytes. */
    pitch = (DWORD)surface->lpGbl->lPitch;
    offset = v9x_surface_offset(surface);
    if (offset == 0xfffffffful || heap_low + offset < heap_low ||
        ((heap_low + offset) & (V9X_D3D_VI_SURFACE_ALIGN - 1ul)) != 0ul ||
        (pitch % V9X_D3D_VI_ROW_ALIGN) != 0ul ||
        (pitch % (8ul * bytes)) != 0ul ||
        pitch / bytes < (DWORD)surface->lpGbl->wWidth ||
        ((pitch / bytes) * (DWORD)surface->lpGbl->wHeight) % 64ul != 0ul) {
        return V9X_BLT_DECLINED;
    }

    state.target_low = heap_low + offset;
    state.target_high = high;
    state.pitch_pixels = pitch / bytes;
    state.height = (DWORD)surface->lpGbl->wHeight;
    state.tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    state.d3d_pixel_centres = 1ul;
    state.vs_low = v9x_vi_cp_shader_low(V9X_VI_CP_SLOT_VS);
    state.ps_low = v9x_vi_cp_shader_low(V9X_VI_CP_SLOT_PS_FIRST +
                                        V9X_VI_PS_COLOUR);
    state.shader_high = high;
    state.vertex_high = high;
    state.fence_high = high;
    if (!v9x_d3d_vi_rect_draw(&state, rect, 0.0f, color)) {
        return V9X_BLT_DECLINED;
    }
    return V9X_BLT_DONE;
}

/* A surface's volume depth, ddsCapsEx.dwCaps4 in its
 * DDRAWI_DDRAWSURFACE_MORE (slice 5f5); 0 when unreadable. */
static DWORD v9x_d3d_vi_volume_depth(const V9X_DD_SURFACE_LCL *surface)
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
 * The answer for a texture this engine would sample and could not place.
 * No room in the heap is out of video memory, not NOTHANDLED: declined,
 * DirectDraw places the levels itself, one by one and on 8 bytes, where a
 * T# (a base on 256 bytes) cannot reach them, and every draw with that
 * texture is refused. 3DMark2001 SE at 800x600x32 on M-JJN1ZZ (R3E,
 * 16 MiB) lost 3,926 batches so in one Game 1 run (2026-12-24). Told, the
 * runtime evicts managed textures and tries again, as on the RIVA 128
 * (d3d_nv3.c). Any other reason is DirectDraw's to place, as before.
 */
static DWORD v9x_d3d_vi_unplaced(V9X_DDHAL_CREATESURFACEDATA *data,
                                 DWORD reason)
{
    if (reason == V9X_D3D_PLACE_ALLOC) {
        data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

/*
 * A video-memory volume (slice 5f5), placed whole in
 * v9x_vi_3d_volume_layout's order: the runtime hands the chain as one
 * list, level 0 first, each level its width and height with its depth in
 * dwCaps4 (the 4570, 2026-12-07). Each level's lSlicePitch (dwBlockSizeY)
 * is set to its slice's bytes, which the core's VOLUMEBLT copies by.
 * Remembered by level 0's offset. Declined, for DirectDraw to place, when
 * the format is DXT, a side is not a power of two, the levels do not
 * halve, or no slot is free; such a volume is not sampled as one.
 */
static DWORD v9x_d3d_vi_create_volume(V9X_DDHAL_CREATESURFACEDATA *data,
                                      DWORD format, DWORD bytes)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 slices[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 total;
    V9X_D3D_VI_VOLUME *slot = 0;
    DWORD width = (DWORD)list[0]->lpGbl->wWidth;
    DWORD height = (DWORD)list[0]->lpGbl->wHeight;
    DWORD depth = v9x_d3d_vi_volume_depth(list[0]);
    DWORD levels = data->dwSCnt;
    DWORD w = width;
    DWORD h = height;
    DWORD d = depth;
    DWORD level;
    DWORD base;
    DWORD reason;
    DWORD pitch_unit = bytes;

    if (V9X_VI_IMG_FORMAT_IS_BC(format) || depth == 0ul ||
        depth > V9X_D3D_VI_VOLUME_EXTENT ||
        width > V9X_D3D_VI_VOLUME_EXTENT ||
        height > V9X_D3D_VI_VOLUME_EXTENT || levels == 0ul ||
        levels > V9X_VI_MIP_LEVELS_MAX) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    /* GFX9: addrlib's linear 3D layout, each slice the whole chain and
     * every level's slices that far apart (v9x_d3d_vi_gfx9_layout), the
     * pitches already in bytes. */
    if (v9x_d3d_vi_gfx9()) {
        v9x_u32 layer;

        if (v9x_d3d_vi_gfx9_layout(bytes, width, height, depth, levels,
                                   offsets, pitches, &layer, &total) ==
            V9X_FALSE) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        for (level = 0ul; level < levels; ++level) {
            slices[level] = layer;
        }
        pitch_unit = 1ul;
    } else if (!v9x_vi_3d_volume_layout(bytes, width, height, depth, levels,
                                        offsets, slices, pitches, &total)) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (level = 0ul; level < levels; ++level) {
        const V9X_DD_SURFACE_LCL *member = list[level];

        if (member == 0 || member->lpGbl == 0 ||
            (member->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
            (DWORD)member->lpGbl->wWidth != w ||
            (DWORD)member->lpGbl->wHeight != h ||
            v9x_d3d_vi_volume_depth(member) != d) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        pitches[level] *= pitch_unit;
        w = w > 1ul ? w >> 1 : 1ul;
        h = h > 1ul ? h >> 1 : 1ul;
        d = d > 1ul ? d >> 1 : 1ul;
    }
    for (level = 0ul; level < V9X_D3D_VI_VOLUMES; ++level) {
        if (v9x_d3d_vi_volumes[level].base == 0ul) {
            slot = &v9x_d3d_vi_volumes[level];
            break;
        }
    }
    if (slot == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    reason = v9x_d3d_place_chain(data, V9X_D3D_VI_SURFACE_ALIGN, total,
                                 offsets, pitches, &base);
    if (reason != 0ul) {
        return v9x_d3d_vi_unplaced(data, reason);
    }
    for (level = 0ul; level < levels; ++level) {
        list[level]->lpGbl->dwBlockSizeY = slices[level];
    }
    slot->base = base;
    slot->depth = depth;
    slot->levels = levels;
    ++v9x_hal->d3d_diagnostics.texture_placed;
    v9x_hal->d3d_diagnostics.texture_placed_bytes += total;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * A video-memory cube, placed whole in v9x_vi_3d_cube_layout's order (the
 * note above v9x_d3d_vi_cubes): six square faces of equal levels, +X's top
 * first, and a free slot to remember it by. Declined, for DirectDraw to
 * place, when any of that does not hold; a cube DirectDraw places is
 * sampled as nothing usable, as on the HD 4600 before its step 5c. A DXT
 * cube takes the same level-major order with each face a 1D-thin level
 * (v9x_vi_3d_bc_layout); that combination is unmeasured.
 */
static DWORD v9x_d3d_vi_create_cube(V9X_DDHAL_CREATESURFACEDATA *data,
                                    DWORD format, DWORD bytes)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    v9x_u32 level_offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 slices[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 level_pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 offsets[V9X_VI_CUBE_FACES * V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_CUBE_FACES * V9X_VI_MIP_LEVELS_MAX];
    DWORD seen[V9X_VI_CUBE_FACES];
    V9X_D3D_VI_CUBE *slot = 0;
    v9x_u32 total;
    DWORD side = (DWORD)list[0]->lpGbl->wWidth;
    DWORD levels = data->dwSCnt / V9X_VI_CUBE_FACES;
    DWORD index;
    DWORD face;
    DWORD level;
    DWORD base;
    DWORD reason;
    DWORD pitch_unit = bytes;

    if (data->dwSCnt % V9X_VI_CUBE_FACES != 0ul || levels == 0ul ||
        levels > V9X_VI_MIP_LEVELS_MAX ||
        side != (DWORD)list[0]->lpGbl->wHeight ||
        side > v9x_d3d_vi_limits.texture_size_max) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    if (v9x_d3d_vi_gfx9() && V9X_VI_IMG_FORMAT_IS_BC(format)) {
        v9x_u32 full;
        v9x_u32 chain_pitch;
        v9x_u32 field;
        v9x_u32 layer;

        /* GFX9 DXT: a thin 2D array in SW_4KB_S, each face a layer
         * holding the whole chain (v9x_d3d_vi_gfx9_bc_chain, addrlib's
         * mipChainSlice), so a level's faces are a layer apart; every
         * level's lPitch the chain's pitch in blocks times a block. */
        if (v9x_d3d_vi_gfx9_bc_chain(bytes, side, side, &full,
                                     level_offsets, &chain_pitch, &field,
                                     &layer) == V9X_FALSE ||
            levels > full) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        for (level = 0ul; level < levels; ++level) {
            slices[level] = layer;
            level_pitches[level] = chain_pitch * bytes;
        }
        total = layer * V9X_VI_CUBE_FACES;
        pitch_unit = 1ul;
    } else if (v9x_d3d_vi_gfx9()) {
        /* GFX9 linear: level-major, level 0's faces one level-0 face
         * apart as M-VEYK4N's sampler read them (boot 229), the other
         * levels after them for the runtime; sampled at level 0 alone
         * (v9x_d3d_vi_gfx9_cube_layout). Pitches already in bytes. */
        if (v9x_d3d_vi_gfx9_cube_layout(bytes, side, levels, level_offsets,
                                        slices, level_pitches, &total) ==
            V9X_FALSE) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        pitch_unit = 1ul;
    } else if (V9X_VI_IMG_FORMAT_IS_BC(format)) {
        /* One face's 1D-thin chain gives each level's slice and pitch in
         * blocks; the six faces of a level go together, as for a linear
         * cube. */
        if (!v9x_vi_3d_bc_layout(bytes, side, side, levels, level_offsets,
                                 slices, level_pitches, &total)) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        /* Each level's face slots as a linear cube's: eight once there
         * are levels (v9x_vi_3d_cube_slots). */
        total = 0ul;
        for (level = 0ul; level < levels; ++level) {
            level_offsets[level] = total;
            total += slices[level] * v9x_vi_3d_cube_slots(levels);
        }
    } else if (!v9x_vi_3d_cube_layout(bytes, side, levels, level_offsets,
                                      slices, level_pitches, &total)) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (index = 0ul; index < V9X_D3D_VI_CUBES; ++index) {
        if (v9x_d3d_vi_cubes[index].base == 0ul) {
            slot = &v9x_d3d_vi_cubes[index];
            break;
        }
    }
    if (slot == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }

    /* Each surface's face from its DDSCAPS2 and level from its edge, each
     * pair once; +X's top must lead the list, the block's first byte. */
    for (face = 0ul; face < V9X_VI_CUBE_FACES; ++face) {
        seen[face] = 0ul;
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        const V9X_DD_SURFACE_LCL *surface = list[index];
        DWORD edge;

        if (surface == 0 || surface->lpGbl == 0 ||
            (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        face = v9x_d3d_vi_cube_face(v9x_d3d_vi_caps2(surface));
        edge = (DWORD)surface->lpGbl->wWidth;
        for (level = 0ul; level < levels; ++level) {
            if (edge == ((side >> level) != 0ul ? side >> level : 1ul)) {
                break;
            }
        }
        if (face >= V9X_VI_CUBE_FACES || level == levels ||
            (DWORD)surface->lpGbl->wHeight != edge ||
            (seen[face] & (1ul << level)) != 0ul ||
            (index == 0ul && (face != 0ul || level != 0ul))) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        seen[face] |= 1ul << level;
        offsets[index] = level_offsets[level] + face * slices[level];
        pitches[index] = level_pitches[level] * pitch_unit;
    }
    reason = v9x_d3d_place_chain(data, V9X_D3D_VI_SURFACE_ALIGN, total,
                                 offsets, pitches, &base);
    if (reason != 0ul) {
        return v9x_d3d_vi_unplaced(data, reason);
    }
    slot->base = base;
    slot->side = side;
    slot->levels = levels;
    ++v9x_hal->d3d_diagnostics.texture_placed;
    v9x_hal->d3d_diagnostics.texture_placed_bytes += total;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * Placement, as Cedar's (d3d_eg.c), on GFX8's rules (d3d_vi_map.h). An
 * offscreen render target alone gets its rows whole 64 bytes and whole
 * 8-pixel tiles, 256-aligned. A Z16 buffer gets its rows whole 64 bytes
 * (whole 8-pixel tiles too) and padded to 8, the DB's 1D tile,
 * 256-aligned. A
 * video-memory texture of a format this engine samples gets its rows whole
 * 64 bytes, which a linear-aligned T# needs. A mip chain goes in one
 * block, each level where the sampler finds it from the base
 * (v9x_vi_3d_mip_layout); a chain that layout does not take is left to
 * DirectDraw, and only its level 0 is sampled. A cube goes in one block
 * too (v9x_d3d_vi_create_cube). A signed texture is placed here like any
 * other: the runtime describes Q8W8V8U8 as a FourCC with no bit count,
 * which DirectDraw cannot size (the HD 4600, boot 133).
 */
static DWORD v9x_d3d_vi_create_surface(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list;
    V9X_DD_SURFACE_LCL *surface;
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 rows[1];
    v9x_u32 total;
    DWORD bytes = 0ul;
    DWORD has_alpha = 0ul;
    DWORD snorm = 0ul;
    DWORD format;
    DWORD width;
    DWORD height;
    DWORD level;
    DWORD base;
    DWORD reason;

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
    width = (DWORD)surface->lpGbl->wWidth;
    height = (DWORD)surface->lpGbl->wHeight;
    if (width == 0ul || height == 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }

    if ((surface->ddsCaps & V9X_DDSCAPS_3DDEVICE) != 0ul &&
        (surface->ddsCaps & (V9X_DDSCAPS_PRIMARYSURFACE |
                             V9X_DDSCAPS_FLIP)) == 0ul) {
        if (data->dwSCnt != 1ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        bytes = (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul ?
                surface->lpGbl->ddpfSurface.dwRGBBitCount / 8ul :
                v9x_hal->info.vmiData.ddpfDisplay.dwRGBBitCount / 8ul;
        if (bytes != 2ul && bytes != 4ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        pitches[0] = (((width + 7ul) & ~7ul) * bytes +
                      V9X_D3D_VI_ROW_ALIGN - 1ul) & ~(V9X_D3D_VI_ROW_ALIGN - 1ul);
        /* GFX9: rows of whole 256 bytes, the only colour target pitch the
         * Cezanne has drawn into (eng_soc15.c's checks; DCN scans 256-byte
         * rows too, docs\decisions\2026-12-18-cezanne-scanout-pitch-256.md). */
        if (v9x_d3d_vi_gfx9()) {
            pitches[0] = (pitches[0] + V9X_D3D_VI_SURFACE_ALIGN - 1ul) &
                         ~(V9X_D3D_VI_SURFACE_ALIGN - 1ul);
        }
        rows[0] = height;
    } else if ((surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        bytes = v9x_d3d_depth_bytes_per_pixel(surface);
        if (data->dwSCnt != 1ul || (bytes != 2ul && bytes != 4ul)) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        /* GFX9: the SW_4KB_Z surface, pitch and height on its block
         * (64x32 Z16, 32x32 in 32-bit cells); a D24S8's stencil plane
         * after it in the same block, a 1-byte SW_4KB_Z surface
         * (v9x_gfx9_zorder_stencil, where d3d_vi_map.c's GFX9 post-pass
         * finds it). */
        if (v9x_d3d_vi_gfx9()) {
            v9x_u32 z_pitch;
            v9x_u32 z_height;
            v9x_u32 z_bytes;
            v9x_u32 s_offset;
            v9x_u32 s_pitch;

            if (v9x_gfx9_zorder_surface(bytes == 4ul ? 2ul : 1ul, width,
                                        height, &z_pitch, &z_height,
                                        &z_bytes) == V9X_FALSE) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            pitches[0] = z_pitch * bytes;
            rows[0] = z_height;
            if (v9x_d3d_depth_has_stencil(surface)) {
                if (v9x_gfx9_zorder_stencil(width, height, &s_offset,
                                            &s_pitch, &total) ==
                        V9X_FALSE) {
                    return V9X_DDHAL_DRIVER_NOTHANDLED;
                }
                offsets[0] = 0ul;
                if (v9x_d3d_place_chain(data, V9X_D3D_VI_SURFACE_ALIGN,
                                        total, offsets, pitches, &base) !=
                    0ul) {
                    return V9X_DDHAL_DRIVER_NOTHANDLED;
                }
                ++v9x_hal->d3d_diagnostics.texture_placed;
                data->ddRVal = V9X_DD_OK;
                return V9X_DDHAL_DRIVER_HANDLED;
            }
            if (v9x_d3d_place_each(data, V9X_D3D_VI_SURFACE_ALIGN, pitches,
                                   rows) != 0ul) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            ++v9x_hal->d3d_diagnostics.texture_placed;
            data->ddRVal = V9X_DD_OK;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        /* Rows of whole 64 bytes, not just the DB's 8-pixel tiles: the
         * core binds a depth buffer only at the engine's target row
         * alignment (v9x_d3d_set_target), and an 800-byte Z for a 400-wide
         * OpenGL window was refused, every batch with it (V9XGLP, boot 37).
         * 64 bytes is 16 Z24 cells, so a Z24's rows are whole tiles too. */
        pitches[0] = (width * bytes + V9X_D3D_VI_ROW_ALIGN - 1ul) &
                     ~(V9X_D3D_VI_ROW_ALIGN - 1ul);
        rows[0] = (height + V9X_D3D_VI_DEPTH_TILE_ROWS - 1ul) &
                  ~(V9X_D3D_VI_DEPTH_TILE_ROWS - 1ul);
        /* A D24S8 (slice 5f4): the DB keeps stencil in a plane of its
         * own, a byte a pixel in the depth's tile mode and size, which
         * goes in the same block after the depth (the map finds it with
         * V9X_D3D_VI_STENCIL_OFFSET). */
        if (v9x_d3d_depth_has_stencil(surface)) {
            offsets[0] = 0ul;
            total = V9X_D3D_VI_STENCIL_OFFSET(pitches[0], rows[0]) +
                    (pitches[0] / bytes) * rows[0];
            if (v9x_d3d_place_chain(data, V9X_D3D_VI_SURFACE_ALIGN, total,
                                    offsets, pitches, &base) != 0ul) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            ++v9x_hal->d3d_diagnostics.texture_placed;
            data->ddRVal = V9X_DD_OK;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
    } else {
        if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
            width > v9x_d3d_vi_limits.texture_size_max ||
            height > v9x_d3d_vi_limits.texture_size_max) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        format = v9x_d3d_vi_format_of(surface, &bytes, &has_alpha, &snorm);
        if (format == V9X_D3D_VI_TEXTURE_UNKNOWN) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        if ((v9x_d3d_vi_caps2(surface) & V9X_DDSCAPS2_VOLUME) != 0ul) {
            return v9x_d3d_vi_create_volume(data, format, bytes);
        }
        if ((v9x_d3d_vi_caps2(surface) & V9X_DDSCAPS2_CUBEMAP) != 0ul) {
            return v9x_d3d_vi_create_cube(data, format, bytes);
        }
        /* DXT, one level or a chain, in 1D-thin tiles: rows of blocks
         * rounded to whole tiles, which DirectDraw cannot size. */
        if (V9X_VI_IMG_FORMAT_IS_BC(format) && data->dwSCnt == 1ul) {
            if (!v9x_d3d_vi_chain_layout(format, bytes, width, height, 1ul,
                                         offsets, pitches, &total)) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            reason = v9x_d3d_place_chain(data, V9X_D3D_VI_SURFACE_ALIGN,
                                         total, offsets, pitches, &base);
            if (reason != 0ul) {
                return v9x_d3d_vi_unplaced(data, reason);
            }
            ++v9x_hal->d3d_diagnostics.texture_placed;
            v9x_hal->d3d_diagnostics.texture_placed_bytes += total;
            data->ddRVal = V9X_DD_OK;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        if (data->dwSCnt > 1ul) {
            /* Each level half the last, as v9x_d3d_vi_chain_layout lays
             * them out, and in video memory with the top. */
            for (level = 0ul; level < data->dwSCnt; ++level) {
                const V9X_DD_SURFACE_LCL *member = list[level];

                if (member == 0 || member->lpGbl == 0 ||
                    (member->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
                    (DWORD)member->lpGbl->wWidth != width ||
                    (DWORD)member->lpGbl->wHeight != height) {
                    return V9X_DDHAL_DRIVER_NOTHANDLED;
                }
                width = width > 1ul ? width >> 1 : 1ul;
                height = height > 1ul ? height >> 1 : 1ul;
            }
            if (!v9x_d3d_vi_chain_layout(format, bytes,
                                         (DWORD)surface->lpGbl->wWidth,
                                         (DWORD)surface->lpGbl->wHeight,
                                         data->dwSCnt, offsets, pitches,
                                         &total)) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            reason = v9x_d3d_place_chain(data, V9X_D3D_VI_SURFACE_ALIGN,
                                         total, offsets, pitches, &base);
            if (reason != 0ul) {
                return v9x_d3d_vi_unplaced(data, reason);
            }
            ++v9x_hal->d3d_diagnostics.texture_placed;
            v9x_hal->d3d_diagnostics.texture_placed_bytes += total;
            data->ddRVal = V9X_DD_OK;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        /* A DirectX 9 lightweight chain: its top alone, with room after it
         * for the levels the layout puts there (the note above
         * v9x_d3d_vi_chains). A chain that does not fit is placed as its
         * top alone; one with no slot to be remembered in keeps its room
         * and samples its top alone. */
        level = v9x_d3d_vi_lightweight_levels(surface, width, height);
        if (level > 1ul &&
            v9x_d3d_vi_chain_layout(format, bytes, width, height, level,
                                    offsets, pitches, &total) &&
            v9x_d3d_place_chain(data, V9X_D3D_VI_SURFACE_ALIGN, total,
                                offsets, pitches, &base) == 0ul) {
            V9X_D3D_VI_CHAIN *slot = v9x_d3d_vi_chain_free(base);

            if (slot != 0) {
                slot->base = base;
                slot->levels = level;
            }
            ++v9x_hal->d3d_diagnostics.texture_placed;
            v9x_hal->d3d_diagnostics.texture_placed_bytes += total;
            data->ddRVal = V9X_DD_OK;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        /* One level as a chain's level 0: the sampler widens its rows 64
         * bytes at a time until the level is whole 256-byte blocks, as the
         * chain layout measured. Rows of 64 bytes alone put a 2x2's second
         * row where the sampler did not read it (V9XGLP Small2x2T01, boot
         * 39). The layout takes powers of two only; other sides keep
         * 64-byte rows, unmeasured. */
        if (v9x_d3d_vi_gfx9()) {
            /* GFX9: rows of whole 256 bytes (v9x_d3d_vi_gfx9_linear_chain). */
            if (v9x_d3d_vi_gfx9_linear_chain(bytes, width, height, 1ul,
                                             offsets, pitches, &total) ==
                V9X_FALSE) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
        } else if (v9x_vi_3d_mip_layout(bytes, width, height, 1ul, offsets,
                                        pitches, &total)) {
            pitches[0] *= bytes;
        } else {
            pitches[0] = (width * bytes + V9X_D3D_VI_ROW_ALIGN - 1ul) &
                         ~(V9X_D3D_VI_ROW_ALIGN - 1ul);
        }
        rows[0] = height;
        reason = v9x_d3d_place_each(data, V9X_D3D_VI_SURFACE_ALIGN, pitches,
                                    rows);
        if (reason != 0ul) {
            return v9x_d3d_vi_unplaced(data, reason);
        }
        ++v9x_hal->d3d_diagnostics.texture_placed;
        data->ddRVal = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (v9x_d3d_place_each(data, V9X_D3D_VI_SURFACE_ALIGN, pitches,
                           rows) != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    ++v9x_hal->d3d_diagnostics.texture_placed;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * A CPU Lock of a Z16 buffer. The DB writes it 1D-tiled and writes no
 * linear depth (V9XCZ3D /zlinear, boot 35), while DirectDraw hands the CPU
 * a linear pointer: V9XDDP /mixed read 0xFFFF where the DB had written 0.5,
 * and the DB ignored the CPU's 0x4000. So a Z16 this engine placed is
 * tiled at rest and linear only while locked: detiled at Lock and retiled
 * at Unlock, eight rows - one row of tiles, the same bytes either way - at
 * a time through a band buffer (vi_3d.h). The band is the locking
 * process's own memory for the call (LocalAlloc): a static one would be
 * 32 KB in this DLL's file, which put the S3 floppy over. Placed means
 * rows padded to whole tiles, so the last band is the surface's own;
 * recognised by v9x_d3d_place_release's signature. A nested Lock converts
 * nothing, and a surface past the table, the band's pitch or the
 * allocation is left as it is. A Z24 in 32-bit cells is converted the same
 * way, band by band, in the same sample order (vi_3d.h).
 */
#define V9X_D3D_VI_LOCKED_MAX     4ul
#define V9X_D3D_VI_BAND_PITCH_MAX 2048ul

static DWORD v9x_d3d_vi_locked[V9X_D3D_VI_LOCKED_MAX];

static int v9x_d3d_vi_tiled_depth(const V9X_DD_SURFACE_LCL *surface)
{
    const V9X_DD_SURFACE_GBL *global;
    DWORD bytes;

    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        return 0;
    }
    bytes = v9x_d3d_depth_bytes_per_pixel(surface);
    if (bytes != 2ul && bytes != 4ul) {
        return 0;
    }
    global = surface->lpGbl;
    /* GFX9: whole SW_4KB_Z blocks across, 128 bytes either size (64 Z16
     * or 32 32-bit cells), as create_surface placed it. */
    if (v9x_d3d_vi_gfx9() && global->lPitch > 0l &&
        ((DWORD)global->lPitch % (V9X_GFX9_ZORDER_BLOCK_BYTES / 32ul)) !=
            0ul) {
        return 0;
    }
    return global->fpVidMem != 0ul && global->dwReserved1 != 0ul &&
           global->dwBlockSizeX == 0ul &&
           global->fpVidMem >= global->dwReserved1 &&
           global->fpVidMem - global->dwReserved1 < V9X_D3D_VI_SURFACE_ALIGN &&
           global->lPitch > 0l &&
           ((DWORD)global->lPitch %
            (V9X_D3D_VI_DEPTH_PITCH_UNIT / 2ul * bytes)) == 0ul &&
           (DWORD)global->lPitch / bytes <= V9X_D3D_VI_BAND_PITCH_MAX;
}

/* The table slot holding the surface's memory, or LOCKED_MAX. */
static DWORD v9x_d3d_vi_locked_slot(DWORD memory)
{
    DWORD slot;

    for (slot = 0ul; slot < V9X_D3D_VI_LOCKED_MAX; ++slot) {
        if (v9x_d3d_vi_locked[slot] == memory) {
            return slot;
        }
    }
    return V9X_D3D_VI_LOCKED_MAX;
}

/* Nonzero when converted; zero, touching nothing, when the band could not
 * be allocated. */
static int v9x_d3d_vi_convert_depth(const V9X_DD_SURFACE_LCL *surface,
                                    int to_linear)
{
    const V9X_DD_SURFACE_GBL *global = surface->lpGbl;
    DWORD bytes = v9x_d3d_depth_bytes_per_pixel(surface);
    DWORD pitch_pixels = (DWORD)global->lPitch / bytes;
    DWORD band_bytes = (DWORD)global->lPitch * V9X_VI_Z16_TILE_ROWS;
    DWORD bands = ((DWORD)global->wHeight + V9X_VI_Z16_TILE_ROWS - 1ul) /
                  V9X_VI_Z16_TILE_ROWS;
    DWORD *band_words;
    DWORD band;
    DWORD index;
    v9x_u32 block_width;
    v9x_u32 block_height;

    /* GFX9: SW_4KB_Z, a row of 4 KiB blocks (32 rows) a band, through
     * gfx9_zorder.c's equation; placed on whole blocks, so the last band
     * is the surface's own as on VI. */
    if (v9x_d3d_vi_gfx9()) {
        v9x_u32 bytes_log2 = bytes == 4ul ? 2ul : 1ul;

        if (v9x_gfx9_zorder_block(bytes_log2, &block_width, &block_height) ==
            V9X_FALSE) {
            return 0;
        }
        band_bytes = (DWORD)global->lPitch * block_height;
        bands = ((DWORD)global->wHeight + block_height - 1ul) / block_height;
        band_words = (DWORD *)LocalAlloc(LMEM_FIXED, band_bytes);
        if (band_words == 0) {
            return 0;
        }
        for (band = 0ul; band < bands; ++band) {
            volatile DWORD *memory =
                (volatile DWORD *)(global->fpVidMem + band * band_bytes);

            for (index = 0ul; index < band_bytes / 4ul; ++index) {
                band_words[index] = memory[index];
            }
            v9x_gfx9_zorder_band(bytes_log2, pitch_pixels, band_words,
                                 (void *)memory, to_linear);
        }
        LocalFree(band_words);
        return 1;
    }
    band_words = (DWORD *)LocalAlloc(LMEM_FIXED, band_bytes);
    if (band_words == 0) {
        return 0;
    }
    for (band = 0ul; band < bands; ++band) {
        volatile DWORD *memory =
            (volatile DWORD *)(global->fpVidMem + band * band_bytes);

        for (index = 0ul; index < band_bytes / 4ul; ++index) {
            band_words[index] = memory[index];
        }
        if (bytes == 4ul && to_linear) {
            v9x_vi_z32_detile_band((const v9x_u32 *)band_words,
                                   (v9x_u32 *)memory, pitch_pixels);
        } else if (bytes == 4ul) {
            v9x_vi_z32_retile_band((const v9x_u32 *)band_words,
                                   (v9x_u32 *)memory, pitch_pixels);
        } else if (to_linear) {
            v9x_vi_z16_detile_band((const v9x_u16 *)band_words,
                                   (v9x_u16 *)memory, pitch_pixels);
        } else {
            v9x_vi_z16_retile_band((const v9x_u16 *)band_words,
                                   (v9x_u16 *)memory, pitch_pixels);
        }
    }
    LocalFree(band_words);
    return 1;
}

/*
 * DXT levels and the CPU, as the HD 4600's (d3d_hsw.c). DirectDraw keeps a
 * DXT surface's lPitch as a linear size, and whatever writes one - the
 * Direct3D 8 runtime uploading a managed texture, or DirectDraw's own Blt -
 * writes its rows of blocks back to back from the address Lock hands out.
 * The engine keeps the level in 1D-thin tiles (v9x_vi_3d_bc_block_offset),
 * so Lock points the level, for the lock's length, at a linear copy in the
 * locking process's memory, filled from the tiles block by block; Unlock
 * writes it back the same way and points the level at the tiles again.
 * Locks come and go under the Win16 lock, a few at a time. HAL statics
 * are shared by every process; the copy is the locking process's own.
 */
#define V9X_D3D_VI_BC_LOCKS 8ul

typedef struct v9x_d3d_vi_bc_lock {
    const V9X_DD_SURFACE_LCL *surface;
    DWORD process;
    DWORD tiled;
    BYTE *linear;
} V9X_D3D_VI_BC_LOCK;

static V9X_D3D_VI_BC_LOCK v9x_d3d_vi_bc_locks[V9X_D3D_VI_BC_LOCKS];

/* An engine-placed DXT level: its blocks across and down, a block's bytes
 * and its pitch in blocks; 0 for any other surface. */
static int v9x_d3d_vi_bc_level(const V9X_DD_SURFACE_LCL *surface,
                               DWORD *across, DWORD *down, DWORD *block,
                               DWORD *pitch_blocks)
{
    DWORD has_alpha = 0ul;
    DWORD snorm = 0ul;
    DWORD format;

    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        surface->lpGbl->fpVidMem == 0ul ||
        surface->lpGbl->dwBlockSizeX != 0ul ||
        surface->lpGbl->lPitch <= 0l) {
        return 0;
    }
    format = v9x_d3d_vi_format_of(surface, block, &has_alpha, &snorm);
    if (!V9X_VI_IMG_FORMAT_IS_BC(format)) {
        return 0;
    }
    *across = ((DWORD)surface->lpGbl->wWidth + 3ul) / 4ul;
    *down = ((DWORD)surface->lpGbl->wHeight + 3ul) / 4ul;
    *pitch_blocks = (DWORD)surface->lpGbl->lPitch / *block;
    return *across != 0ul && *down != 0ul && *across <= *pitch_blocks &&
           (*pitch_blocks % V9X_VI_BC_TILE_BLOCKS) == 0ul;
}

/* Every block between the tiles at tiled and the packed rows at linear,
 * to_linear the direction. */
/*
 * Where block (bx, by) of an engine-placed DXT level sits from the
 * level's start: in VI's 1D-thin tiles, or on GFX9 in SW_4KB_S across the
 * chain's pitch in blocks, which create_surface gave every level as its
 * lPitch (gfx9_standard.h; a level in the mip tail stays in its block).
 */
static DWORD v9x_d3d_vi_bc_offset(DWORD block, DWORD pitch_blocks, DWORD bx,
                                  DWORD by)
{
    if (v9x_d3d_vi_gfx9()) {
        return v9x_gfx9_standard_offset(block == 8ul ? 3ul : 4ul,
                                        pitch_blocks, bx, by);
    }
    return v9x_vi_3d_bc_block_offset(block, pitch_blocks, bx, by);
}

static void v9x_d3d_vi_bc_copy(BYTE *tiled, BYTE *linear, DWORD across,
                               DWORD down, DWORD block, DWORD pitch_blocks,
                               int to_linear)
{
    DWORD bx;
    DWORD by;
    DWORD i;

    for (by = 0ul; by < down; ++by) {
        for (bx = 0ul; bx < across; ++bx) {
            BYTE *t = tiled + v9x_d3d_vi_bc_offset(block, pitch_blocks, bx,
                                                   by);
            BYTE *l = linear + (by * across + bx) * block;

            for (i = 0ul; i < block; ++i) {
                if (to_linear) {
                    l[i] = t[i];
                } else {
                    t[i] = l[i];
                }
            }
        }
    }
}

/* Nonzero when surface is a DXT level, whether or not it could be pointed
 * at a copy. */
static int v9x_d3d_vi_bc_lock(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_VI_BC_LOCK *slot = 0;
    DWORD across;
    DWORD down;
    DWORD block;
    DWORD pitch_blocks;
    DWORD n;

    if (!v9x_d3d_vi_bc_level(surface, &across, &down, &block,
                             &pitch_blocks)) {
        return 0;
    }
    for (n = 0ul; n < V9X_D3D_VI_BC_LOCKS; ++n) {
        if (v9x_d3d_vi_bc_locks[n].surface == surface) {
            return 1;   /* already pointed at its linear copy */
        }
        if (slot == 0 && v9x_d3d_vi_bc_locks[n].surface == 0) {
            slot = &v9x_d3d_vi_bc_locks[n];
        }
    }
    if (slot == 0) {
        return 1;
    }
    slot->linear = (BYTE *)VirtualAlloc(0, across * down * block,
                                        MEM_COMMIT | MEM_RESERVE,
                                        PAGE_READWRITE);
    if (slot->linear == 0) {
        return 1;
    }
    v9x_d3d_vi_bc_copy((BYTE *)surface->lpGbl->fpVidMem, slot->linear,
                       across, down, block, pitch_blocks, 1);
    slot->surface = surface;
    slot->process = GetCurrentProcessId();
    slot->tiled = surface->lpGbl->fpVidMem;
    surface->lpGbl->fpVidMem = (DWORD)slot->linear;
    return 1;
}

/* Puts a locked DXT level back in its tiles; nonzero when it was one. */
static int v9x_d3d_vi_bc_unlock(const V9X_DD_SURFACE_LCL *surface,
                                int write_back)
{
    V9X_D3D_VI_BC_LOCK *slot = 0;
    DWORD across;
    DWORD down;
    DWORD block;
    DWORD pitch_blocks;
    DWORD n;

    for (n = 0ul; n < V9X_D3D_VI_BC_LOCKS; ++n) {
        if (surface != 0 && v9x_d3d_vi_bc_locks[n].surface == surface) {
            slot = &v9x_d3d_vi_bc_locks[n];
            break;
        }
    }
    if (slot == 0) {
        return 0;
    }
    surface->lpGbl->fpVidMem = slot->tiled;
    /* The copy lives in the process that locked; from another one only
     * the address can be put back. */
    if (slot->process == GetCurrentProcessId()) {
        if (write_back &&
            v9x_d3d_vi_bc_level(surface, &across, &down, &block,
                                &pitch_blocks)) {
            v9x_d3d_vi_bc_copy((BYTE *)slot->tiled, slot->linear, across,
                               down, block, pitch_blocks, 0);
        }
        (void)VirtualFree(slot->linear, 0ul, MEM_RELEASE);
    }
    slot->surface = 0;
    slot->linear = 0;
    return 1;
}

/*
 * The core's TEXBLT into an engine-placed DXT level: DirectX 9 at DDI 9
 * uploads a managed texture that way, its blocks as rows, never through
 * Lock (3DMark03 on the R7 250; docs\issues\2026-12-08-r7-250-3dmark03-
 * gt1-garbled-textures.md). Each block goes to its tile. A level locked
 * at the time points at its linear copy, where rows are right, so it is
 * left to the core.
 */
static int v9x_d3d_vi_texture_write_cells(const V9X_DD_SURFACE_LCL *surface,
                                          DWORD x, DWORD y, const BYTE *from,
                                          LONG from_pitch, DWORD cell_bytes,
                                          DWORD across, DWORD down)
{
    DWORD level_across;
    DWORD level_down;
    DWORD block;
    DWORD pitch_blocks;
    DWORD n;

    if (from == 0 || from_pitch <= 0l ||
        !v9x_d3d_vi_bc_level(surface, &level_across, &level_down, &block,
                             &pitch_blocks) ||
        block != cell_bytes || x + across > level_across ||
        y + down > level_down) {
        return 0;
    }
    for (n = 0ul; n < V9X_D3D_VI_BC_LOCKS; ++n) {
        if (v9x_d3d_vi_bc_locks[n].surface == surface) {
            return 0;
        }
    }
    /* GFX9: each block through SW_4KB_S (v9x_d3d_vi_bc_offset). */
    if (v9x_d3d_vi_gfx9()) {
        DWORD bx;
        DWORD by;
        DWORD i;

        for (by = 0ul; by < down; ++by) {
            for (bx = 0ul; bx < across; ++bx) {
                BYTE *to = (BYTE *)surface->lpGbl->fpVidMem +
                           v9x_d3d_vi_bc_offset(block, pitch_blocks, x + bx,
                                                y + by);
                const BYTE *cell = from + by * (DWORD)from_pitch +
                                   bx * block;

                for (i = 0ul; i < block; ++i) {
                    to[i] = cell[i];
                }
            }
        }
        return 1;
    }
    v9x_vi_3d_bc_write_blocks((v9x_u8 *)surface->lpGbl->fpVidMem, block,
                              pitch_blocks, x, y, (const v9x_u8 *)from,
                              (v9x_u32)from_pitch, across, down);
    return 1;
}

static void v9x_d3d_vi_lock_surface(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD slot;

    if (v9x_d3d_vi_bc_lock(surface)) {
        return;
    }
    if (!v9x_d3d_vi_tiled_depth(surface) ||
        v9x_d3d_vi_locked_slot(surface->lpGbl->fpVidMem) !=
            V9X_D3D_VI_LOCKED_MAX) {
        return;
    }
    slot = v9x_d3d_vi_locked_slot(0ul);
    if (slot == V9X_D3D_VI_LOCKED_MAX) {
        return;
    }
    if (v9x_d3d_vi_convert_depth(surface, 1)) {
        v9x_d3d_vi_locked[slot] = surface->lpGbl->fpVidMem;
    }
}

static void v9x_d3d_vi_unlock_surface(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD slot;

    if (surface == 0 || surface->lpGbl == 0 ||
        surface->lpGbl->fpVidMem == 0ul) {
        return;
    }
    if (v9x_d3d_vi_bc_unlock(surface, 1)) {
        return;
    }
    slot = v9x_d3d_vi_locked_slot(surface->lpGbl->fpVidMem);
    if (slot == V9X_D3D_VI_LOCKED_MAX) {
        return;
    }
    /* A failed allocation here leaves the buffer linear: the DB then reads
     * it misaddressed, as every Lock did before this. */
    (void)v9x_d3d_vi_convert_depth(surface, 0);
    v9x_d3d_vi_locked[slot] = 0ul;
}

static void v9x_d3d_vi_destroy_surface(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    const V9X_DD_SURFACE_LCL *surface =
        data != 0 ? (const V9X_DD_SURFACE_LCL *)data->lpDDSurface : 0;
    DWORD slot;
    DWORD offset;
    DWORD n;

    /* Destroyed while locked: its memory is no longer a lock to undo. A
     * DXT level is pointed back at its tiles first, so the release below
     * finds the block it placed. */
    (void)v9x_d3d_vi_bc_unlock(surface, 0);
    if (surface != 0 && surface->lpGbl != 0 &&
        surface->lpGbl->fpVidMem != 0ul) {
        slot = v9x_d3d_vi_locked_slot(surface->lpGbl->fpVidMem);
        if (slot != V9X_D3D_VI_LOCKED_MAX) {
            v9x_d3d_vi_locked[slot] = 0ul;
        }
    }
    /* A cube's +X top frees the block; forget the cube that started there,
     * by the offset it had before the release. */
    offset = surface != 0 && surface->lpGbl != 0 ? v9x_surface_offset(surface)
                                                 : 0xfffffffful;
    /* GFX9 DXT: a chain in one block's mip tail starts 2 KiB into its
     * block (v9x_d3d_vi_gfx9_bc_chain), so the first surface is up to a
     * 4 KiB block from the heap block it frees, and its cube was
     * remembered by the chain's base. */
    if (offset != 0xfffffffful && v9x_d3d_vi_gfx9()) {
        v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
        v9x_u32 full;
        v9x_u32 chain_pitch;
        v9x_u32 field;
        v9x_u32 slice;
        DWORD bytes = 0ul;
        DWORD has_alpha = 0ul;
        DWORD snorm = 0ul;
        DWORD format = v9x_d3d_vi_format_of(surface, &bytes, &has_alpha,
                                            &snorm);

        if (V9X_VI_IMG_FORMAT_IS_BC(format) &&
            v9x_d3d_vi_gfx9_bc_chain(bytes, (DWORD)surface->lpGbl->wWidth,
                                     (DWORD)surface->lpGbl->wHeight, &full,
                                     offsets, &chain_pitch, &field,
                                     &slice) == V9X_TRUE &&
            offset >= offsets[0]) {
            offset -= offsets[0];
        }
    }
    if (v9x_d3d_place_release(data, v9x_d3d_vi_gfx9()
                                        ? V9X_GFX9_STANDARD_BLOCK_BYTES
                                        : V9X_D3D_VI_SURFACE_ALIGN)) {
        V9X_D3D_VI_CHAIN *chain = v9x_d3d_vi_chain_at(offset);
        V9X_D3D_VI_VOLUME *volume = v9x_d3d_vi_volume_at(offset);

        for (n = 0ul; n < V9X_D3D_VI_CUBES; ++n) {
            if (v9x_d3d_vi_cubes[n].base == offset) {
                v9x_d3d_vi_cubes[n].base = 0ul;
            }
        }
        if (chain != 0) {
            chain->base = 0ul;
        }
        if (volume != 0) {
            volume->base = 0ul;
        }
    }
}

/*
 * Level `level` of a lightweight chain this engine placed with surface as
 * its top (the note above v9x_d3d_vi_chains), for the core's TEXBLT: its
 * address, its pitch in bytes and its edges. Zero for any other surface,
 * level 0, or a level past the chain. DXT chains are never recorded (their
 * levels are tiled), so a linear copy is right for every level answered.
 */
static int v9x_d3d_vi_texture_level(const V9X_DD_SURFACE_LCL *surface,
                                    DWORD level, DWORD *memory, LONG *pitch,
                                    DWORD *width, DWORD *height)
{
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 total;
    const V9X_D3D_VI_CHAIN *chain;
    DWORD bytes = 0ul;
    DWORD has_alpha = 0ul;
    DWORD snorm = 0ul;
    DWORD format;
    DWORD w;
    DWORD h;

    if (surface == 0 || surface->lpGbl == 0 || level == 0ul ||
        surface->lpGbl->fpVidMem == 0ul) {
        return 0;
    }
    chain = v9x_d3d_vi_chain_at(v9x_surface_offset(surface));
    if (chain == 0 || level >= chain->levels) {
        return 0;
    }
    format = v9x_d3d_vi_format_of(surface, &bytes, &has_alpha, &snorm);
    w = (DWORD)surface->lpGbl->wWidth;
    h = (DWORD)surface->lpGbl->wHeight;
    if (format == V9X_D3D_VI_TEXTURE_UNKNOWN ||
        V9X_VI_IMG_FORMAT_IS_BC(format) ||
        !v9x_d3d_vi_chain_layout(format, bytes, w, h, chain->levels, offsets,
                                 pitches, &total)) {
        return 0;
    }
    *memory = surface->lpGbl->fpVidMem + offsets[level];
    *pitch = (LONG)pitches[level];
    *width = (w >> level) != 0ul ? w >> level : 1ul;
    *height = (h >> level) != 0ul ? h >> level : 1ul;
    return 1;
}

/* Mullins': the Oland's functions under its own limits (docs\plans\
 * ati-mullins-dx9.md), the hardware vertex draws and the resident buffers
 * among them. Positional: V9X_D3D_ENGINE_OPS is append-only (d3d_internal.h). */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_vi = {
    &v9x_d3d_vi_limits,
    v9x_d3d_vi_texture_format,
    v9x_d3d_vi_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_vi_ready,
    v9x_d3d_vi_create_surface,
    v9x_d3d_vi_destroy_surface,
    v9x_d3d_vi_draw,
    v9x_d3d_vi_accepts,
    v9x_d3d_vi_draw_indexed,            /* draw_indexed */
    0,                                  /* draw_tnl */
    0,                                  /* tnl_available */
    v9x_d3d_vi_lock_surface,
    v9x_d3d_vi_unlock_surface,
    v9x_d3d_vi_draw_shader,             /* draw_shader */
    0,                                  /* surface_written */
    1ul,                                /* ddi9 */
    v9x_d3d_vi_draw_shader9,            /* draw_shader9 */
    v9x_d3d_vi_texture_level,           /* texture_level: DDI 9's chains */
    v9x_d3d_vi_texture_write_cells,     /* texture_write_cells: DXT tiles */
    0,                                  /* volume_slice */
    0,                                  /* cpu_access */
    v9x_d3d_vi_draw_shader9_fetch,      /* draw_shader9_fetch */
    v9x_d3d_vi_draw_shader9_vs,         /* draw_shader9_vs */
    &v9x_d3d_vi_buffer_ops              /* buffers */
};

/* The Carrizo's: the Oland's functions under its own limits (docs\plans\
 * ati-carrizo-dx9-3dmark03.md: two stages in step 1, pixel shaders and
 * DDI 9 in step 2). The built pixel shaders run as GCN 3 words. */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_vi_carrizo = {
    &v9x_d3d_vi_carrizo_limits,
    v9x_d3d_vi_texture_format,
    v9x_d3d_vi_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_vi_ready,
    v9x_d3d_vi_create_surface,
    v9x_d3d_vi_destroy_surface,
    v9x_d3d_vi_draw,
    v9x_d3d_vi_accepts,
    v9x_d3d_vi_draw_indexed,            /* draw_indexed: step 7 */
    0,                                  /* draw_tnl */
    0,                                  /* tnl_available */
    v9x_d3d_vi_lock_surface,
    v9x_d3d_vi_unlock_surface,
    v9x_d3d_vi_draw_shader,             /* draw_shader: step 2 */
    0,                                  /* surface_written */
    1ul,                                /* ddi9 */
    v9x_d3d_vi_draw_shader9,            /* draw_shader9: step 2 */
    v9x_d3d_vi_texture_level,           /* texture_level: DDI 9's chains */
    v9x_d3d_vi_texture_write_cells,     /* texture_write_cells: DXT tiles */
    0,                                  /* volume_slice */
    0,                                  /* cpu_access */
    v9x_d3d_vi_draw_shader9_fetch,      /* draw_shader9_fetch: HW VP step 3 */
    v9x_d3d_vi_draw_shader9_vs,         /* draw_shader9_vs: HW VP step 4 */
    /* buffers: resident vertex and index buffers. The Carrizo and the
     * Oland: the Cezanne shares the draw but has not run it (docs\plans\
     * ati-gcn-resident-vertex-buffers.md). */
    &v9x_d3d_vi_buffer_ops
};

/* The Oland's: the same functions under its two-stage limits, and pixel
 * shaders (step 5 of docs\plans\ati-gcn-ps11.md). */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_vi_oland = {
    &v9x_d3d_vi_oland_limits,
    v9x_d3d_vi_texture_format,
    v9x_d3d_vi_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_vi_ready,
    v9x_d3d_vi_create_surface,
    v9x_d3d_vi_destroy_surface,
    v9x_d3d_vi_draw,
    v9x_d3d_vi_accepts,
    v9x_d3d_vi_draw_indexed,            /* draw_indexed: GFX6's VS only */
    0,                                  /* draw_tnl */
    0,                                  /* tnl_available */
    v9x_d3d_vi_lock_surface,
    v9x_d3d_vi_unlock_surface,
    v9x_d3d_vi_draw_shader,             /* draw_shader: step 5 */
    0,                                  /* surface_written */
    /* DDI 9 for a DirectX 9 runtime: the handshake, with PS 1.1 as at
     * DDI 8 (step 1 of docs\plans\directx9c-shader-model-3.md). */
    1ul,                                /* ddi9 */
    v9x_d3d_vi_draw_shader9,            /* draw_shader9: DX9 step 4c */
    v9x_d3d_vi_texture_level,           /* texture_level: DDI 9's chains */
    v9x_d3d_vi_texture_write_cells,     /* texture_write_cells: DXT tiles */
    0,                                  /* volume_slice */
    0,                                  /* cpu_access */
    v9x_d3d_vi_draw_shader9_fetch,      /* draw_shader9_fetch */
    v9x_d3d_vi_draw_shader9_vs,         /* draw_shader9_vs */
    &v9x_d3d_vi_buffer_ops              /* buffers */
};

/* The Cezanne's: the Oland's functions under its GFX9 limits (Phase 5b
 * of docs\plans\ati-cezanne-gfx9-3d.md). */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_vi_gfx9 = {
    &v9x_d3d_vi_gfx9_limits,
    v9x_d3d_vi_texture_format,
    v9x_d3d_vi_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_vi_ready,
    v9x_d3d_vi_create_surface,
    v9x_d3d_vi_destroy_surface,
    v9x_d3d_vi_draw,
    v9x_d3d_vi_accepts,
    v9x_d3d_vi_draw_indexed,            /* draw_indexed: VGT_INDEX_TYPE */
    0,                                  /* draw_tnl */
    0,                                  /* tnl_available */
    v9x_d3d_vi_lock_surface,
    v9x_d3d_vi_unlock_surface,
    v9x_d3d_vi_draw_shader,             /* draw_shader */
    0,                                  /* surface_written */
    1ul,                                /* ddi9 */
    v9x_d3d_vi_draw_shader9,            /* draw_shader9 */
    v9x_d3d_vi_texture_level,           /* texture_level */
    v9x_d3d_vi_texture_write_cells,     /* texture_write_cells: SW_4KB_S */
    0,                                  /* volume_slice */
    0,                                  /* cpu_access */
    v9x_d3d_vi_draw_shader9_fetch,      /* draw_shader9_fetch: HW VP step 3 */
    v9x_d3d_vi_draw_shader9_vs          /* draw_shader9_vs: HW VP step 4 */
};
