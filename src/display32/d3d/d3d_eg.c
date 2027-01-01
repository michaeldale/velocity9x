/*
 * AMD Evergreen (Radeon HD 5450, Cedar) Direct3D engine, through the
 * command processor.
 *
 * Item 5 of docs\plans\ati-evergreen-cedar-3d.md. The streams come from
 * src\chipsets\ati\evergreen\eg_3d.c and the shaders from eg_shader.c,
 * the translation from the neutral draw from d3d_eg_map.c, all
 * host-tested; V9XEG3D drew the same streams right on M-BXMFA8's card:
 * TL vertices with D3DCOLORs, a normalised texture, perspective, Z16 and a
 * 565 target (docs\decisions\2026-10-27-cedar-d3d-streams.md). This file
 * resolves DirectDraw surfaces, places textures and Z buffers, copies the
 * vertices into the CP's arena and submits (engines\eg_cp.c).
 *
 * Every batch carries the whole state: set_default_state, then its own.
 * That costs about 400 dwords of ring a batch and spares any tracking of
 * what the CP holds; it is the first thing to trim once a benchmark says
 * the ring is the cost.
 *
 * Emission order is the refusal contract: the mapping and the state are
 * built first, and a batch the map refuses writes nothing.
 *
 * Trinity (V9X_DD_ENGINE_CAP_EG_TRINITY) takes Cayman's set_default_state
 * (cm_3d.c) with CP_COHER_CNTL2 = 0 after it, and its lit PS relocated to
 * Cayman's control flow (cm_shader.c), as eg_cp.c relocates the slot
 * shaders; the batch state is Evergreen's, which V9XCM3D drew with. It has
 * its own ops table, with one texture stage: a draw with two runs a
 * translated pixel shader (velocity9x/ts_ps11.h), which nothing relocates
 * for it yet (step 9 of docs\plans\ati-terascale-ps11.md).
 */
#include "d3d_internal.h"
#include "d3d_eg_map.h"
#include "d3d_caps9.h"
#include "velocity9x/ati_mach64.h"
#include "velocity9x/eg_3d.h"
#include "velocity9x/eg_shader.h"
#include "velocity9x/cm_3d.h"
#include "velocity9x/cm_shader.h"
#include "velocity9x/ts_ps11.h"
#include "velocity9x/ts_ps20.h"
#include "velocity9x/ts_vs.h"
#include "d3d_vi_map.h"
#include "velocity9x/blt_mask.h"

/* Triangles a batch takes from one call: the arena holds 2 MiB, this is
 * 48 KiB of vertices. */
#define V9X_D3D_EG_CHUNK_TRIANGLES 512ul
#define V9X_D3D_EG_VERTEX_DWORDS   (V9X_EG_D3D_STRIDE / 4ul)
/* Levels of a 4096-texel chain. */
#define V9X_D3D_EG_LEVELS_MAX      13ul
/* The DXT FourCCs a surface carries ('DXT1', 'DXT3', 'DXT5'). */
#define V9X_D3D_EG_FOURCC_DXT1     0x31545844ul
#define V9X_D3D_EG_FOURCC_DXT3     0x33545844ul
#define V9X_D3D_EG_FOURCC_DXT5     0x35545844ul

/* A batch's stream: set_default_state (262), the state (under 200), what a
 * translated pixel shader adds with sixteen textures, each with a border
 * colour of its own (under 490), what a vertex shader adds with seventeen
 * buffers and six clip planes (under 260), the draw (12), padding to 16;
 * the cache flush goes out per group (eg_cp.c). */
#define V9X_D3D_EG_STREAM_DWORDS 1280ul

static v9x_u32 v9x_d3d_eg_stream[V9X_D3D_EG_STREAM_DWORDS];

/* 16 and 32 bpp targets, Z16 and Z24 1D-tiled, textures to 4096; the core clips
 * every triangle to the target (the guard band is not measured); pixel
 * centres at whole coordinates, which the PA is told (PIX_CENTER_HALF
 * clear), so the core moves nothing. */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_eg_limits = {
    16ul,           /* target_bits_per_pixel */
    32752ul,        /* target_pitch_max */
    32ul,           /* target_pitch_align: 8 pixels at 32 bpp */
    8192ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    V9X_D3D_EG_TEXTURE_SIDE_MAX, /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    V9X_D3D_EG_SURFACE_ALIGN, /* texture_align */
    1ul,            /* clip_in_core */
    1ul,            /* depth_pitch_own: DB_DEPTH_SIZE takes the pitch */
    0ul,            /* depth_fill_shift */
    1ul,            /* texture_units */
    0ul,            /* pixel_centre_half: the PA samples D3D's centres */
    1ul,            /* depth_tiled: Z16 and Z24 are 1D tiled */
    65504ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits: Z_24 in the low 24 bits */
    0ul,            /* centre_in_engine */
    2ul,            /* texture_stages: v9x_d3d_eg_draw_two */
    0ul,            /* guard_band_ddi6 */
    1ul,            /* dxt_textures: step 7 of docs\plans\ati-terascale-
                     * ps11.md. Only DDI 8's format list offers them */
    0ul,            /* modulate2x */
    0ul,            /* bump_luminance */
    /* batch_triangles: the core's runs as long as one call of
     * v9x_d3d_eg_draw takes, not V9X_D3D_INDEXED_BATCH's 64, as on GCN.
     * It changed nothing measurable in 3DMark 2000 on Trinity: its calls
     * average 48 triangles, so each was one batch already (3.64 M before
     * and after, M-D7TFW4 boots 73 and 76). */
    V9X_D3D_EG_CHUNK_TRIANGLES,
    0ul,            /* indexed_pool_vertices */
    0ul,            /* indexed_two_units */
    8ul,            /* stencil_bits: D24S8, its stencil in a plane beside
                     * the depth (d3d_eg_map.h) */
    /* dx9_features: all that pixel shader 3.0 requires (step 5 of docs\
     * plans\ati-terascale-dx9.md). POINT is also the core's cut of
     * pre-transformed triangles to 0 <= z <= 1, which the runtime leaves to
     * the driver at DDI 9: without it, V9XD9 Clip9TlZFf drew past it. */
    V9X_D3D_DX9_PS30_LIST | V9X_D3D_DX9_CLIP_PLANES,
    1ul,            /* alpha_targets: an A8R8G8B8 target keeps its alpha */
    1ul,            /* luminance16: FMT_16, its one channel in all three */
    0ul,            /* depth32_shift */
    1ul,            /* color_input: V9X_EG_D3D_OP_INPUT */
    0ul,            /* specular_fog_program */
    V9X_D3D_CUBES_WITH_DDI8 /* cube_textures_off: step 6 of docs\plans\
                     * ati-terascale-ps11.md places them */
};

/* Trinity's: the same with one stage (the note at the top). */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_eg_trinity_limits = {
    16ul,           /* target_bits_per_pixel */
    32752ul,        /* target_pitch_max */
    32ul,           /* target_pitch_align: 8 pixels at 32 bpp */
    8192ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    2048ul,         /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    V9X_D3D_EG_SURFACE_ALIGN, /* texture_align */
    1ul,            /* clip_in_core */
    1ul,            /* depth_pitch_own: DB_DEPTH_SIZE takes the pitch */
    0ul,            /* depth_fill_shift */
    1ul,            /* texture_units */
    0ul,            /* pixel_centre_half: the PA samples D3D's centres */
    1ul,            /* depth_tiled: Z16 and Z24 are 1D tiled */
    65504ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits: Z_24 in the low 24 bits */
    0ul,            /* centre_in_engine */
    1ul,            /* texture_stages */
    0ul,            /* guard_band_ddi6 */
    0ul,            /* dxt_textures */
    0ul,            /* modulate2x */
    0ul,            /* bump_luminance */
    V9X_D3D_EG_CHUNK_TRIANGLES,
    0ul,            /* indexed_pool_vertices */
    0ul,            /* indexed_two_units */
    0ul,            /* stencil_bits */
    0ul,            /* dx9_features */
    0ul,            /* alpha_targets */
    0ul,            /* luminance16 */
    0ul,            /* depth32_shift */
    1ul             /* color_input: the same PS, relocated for Cayman */
};

static int v9x_d3d_eg_trinity(void);

/* The engine's own table: Trinity's has the smaller textures. */
static const V9X_D3D_ENGINE_LIMITS *v9x_d3d_eg_own_limits(void)
{
    return v9x_d3d_eg_trinity() ? &v9x_d3d_eg_trinity_limits
                                : &v9x_d3d_eg_limits;
}

/* RGB565, ARGB1555, ARGB4444, ARGB8888 and XRGB8888: the colour-buffer
 * format number the sampler takes, or UNKNOWN. Also Q8W8V8U8 and V8U8,
 * signed, which the core publishes where pixel shaders run, and DXT1, DXT3
 * and DXT5 (dxt_textures), whose bytes are a 4 x 4 block's. */
static DWORD v9x_d3d_eg_format_of(const V9X_DD_SURFACE_LCL *surface,
                                  DWORD *bytes_out, DWORD *has_alpha,
                                  DWORD *snorm)
{
    const V9X_DDPIXELFORMAT *format;

    *snorm = 0ul;
    if (surface == 0 || surface->lpGbl == 0) {
        return V9X_D3D_EG_TEXTURE_UNKNOWN;
    }
    if ((surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul) {
        format = &surface->lpGbl->ddpfSurface;
    } else {
        format = &v9x_hal->info.vmiData.ddpfDisplay;
    }
    if ((format->dwFlags & V9X_DDPF_RGB) == 0ul) {
        v9x_u32 unused;
        v9x_u32 bytes;

        if (!v9x_d3d_eg_trinity() &&
            (format->dwFlags & V9X_DDPF_FOURCC) != 0ul &&
            (format->dwFourCC == V9X_D3D_EG_FOURCC_DXT1 ||
             format->dwFourCC == V9X_D3D_EG_FOURCC_DXT3 ||
             format->dwFourCC == V9X_D3D_EG_FOURCC_DXT5)) {
            *bytes_out = format->dwFourCC == V9X_D3D_EG_FOURCC_DXT1 ? 8ul
                                                                    : 16ul;
            *has_alpha = 1ul;
            return format->dwFourCC == V9X_D3D_EG_FOURCC_DXT1
                       ? V9X_EG_FORMAT_BC1
                       : format->dwFourCC == V9X_D3D_EG_FOURCC_DXT3
                             ? V9X_EG_FORMAT_BC2 : V9X_EG_FORMAT_BC3;
        }
        /* L16, 3DMark03's volume format (limits->luminance16). */
        if (!v9x_d3d_eg_trinity() &&
            v9x_d3d_vi_luminance_format(format->dwFlags, format->dwFourCC,
                                        format->dwRGBBitCount,
                                        format->dwRBitMask, &unused,
                                        &bytes)) {
            *bytes_out = bytes;
            *has_alpha = 0ul;
            return V9X_EG_FORMAT_16;
        }
        /* GCN's rule for what names the two (d3d_vi_map.h). */
        if (v9x_d3d_eg_trinity() ||
            !v9x_d3d_vi_signed_format(format->dwFlags, format->dwFourCC,
                                      format->dwRGBBitCount,
                                      format->dwRBitMask, format->dwGBitMask,
                                      format->dwBBitMask, &unused, &bytes)) {
            return V9X_D3D_EG_TEXTURE_UNKNOWN;
        }
        *bytes_out = bytes;
        *has_alpha = bytes == 4ul ? 1ul : 0ul;
        *snorm = 1ul;
        return bytes == 4ul ? V9X_EG_COLOR_8_8_8_8 : V9X_EG_COLOR_8_8;
    }
    if (format->dwRGBBitCount == 16ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) == 0ul &&
        format->dwRBitMask == 0x0000f800ul &&
        format->dwGBitMask == 0x000007e0ul &&
        format->dwBBitMask == 0x0000001ful) {
        *bytes_out = 2ul;
        *has_alpha = 0ul;
        return V9X_EG_COLOR_5_6_5;
    }
    /* ARGB1555 and ARGB4444, blue in the low bits like every format here:
     * the sampler's x is the low field, which the shaders take as blue. */
    if (format->dwRGBBitCount == 16ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul &&
        format->dwRBitMask == 0x00007c00ul &&
        format->dwGBitMask == 0x000003e0ul &&
        format->dwBBitMask == 0x0000001ful &&
        format->dwRGBAlphaBitMask == 0x00008000ul) {
        *bytes_out = 2ul;
        *has_alpha = 1ul;
        return V9X_EG_COLOR_1_5_5_5;
    }
    if (format->dwRGBBitCount == 16ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul &&
        format->dwRBitMask == 0x00000f00ul &&
        format->dwGBitMask == 0x000000f0ul &&
        format->dwBBitMask == 0x0000000ful &&
        format->dwRGBAlphaBitMask == 0x0000f000ul) {
        *bytes_out = 2ul;
        *has_alpha = 1ul;
        return V9X_EG_COLOR_4_4_4_4;
    }
    if (format->dwRGBBitCount == 32ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul &&
        format->dwRBitMask == 0x00ff0000ul &&
        format->dwGBitMask == 0x0000ff00ul &&
        format->dwBBitMask == 0x000000fful &&
        format->dwRGBAlphaBitMask == 0xff000000ul) {
        *bytes_out = 4ul;
        *has_alpha = 1ul;
        return V9X_EG_COLOR_8_8_8_8;
    }
    /* XRGB8888: ARGB8888's layout, its top byte not alpha, so sampled
     * opaque (V9XD32 T22X drew black while it was not offered, Trinity
     * M-D7TFW4 boot 74; d3d_r6.c has the same entry). */
    if (format->dwRGBBitCount == 32ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) == 0ul &&
        format->dwRBitMask == 0x00ff0000ul &&
        format->dwGBitMask == 0x0000ff00ul &&
        format->dwBBitMask == 0x000000fful) {
        *bytes_out = 4ul;
        *has_alpha = 0ul;
        return V9X_EG_COLOR_8_8_8_8;
    }
    return V9X_D3D_EG_TEXTURE_UNKNOWN;
}

/* A placed level's lPitch from its pitch in texels, bytes being
 * v9x_d3d_eg_format_of's: a DXT level's is a row of blocks. */
static DWORD v9x_d3d_eg_row_bytes(DWORD format, DWORD bytes,
                                  DWORD pitch_texels)
{
    return (V9X_EG_FORMAT_IS_BC(format) ? pitch_texels / 4ul
                                        : pitch_texels) * bytes;
}

static int v9x_d3d_eg_texture_format(const V9X_DD_SURFACE_LCL *surface,
                                     DWORD *format_out)
{
    DWORD bytes = 0ul;
    DWORD has_alpha = 0ul;
    DWORD snorm;

    if (format_out == 0) {
        return 0;
    }
    *format_out = v9x_d3d_eg_format_of(surface, &bytes, &has_alpha,
                                         &snorm);
    return *format_out != V9X_D3D_EG_TEXTURE_UNKNOWN;
}

/*
 * What d3d_eg_map.c accepts: Z and alpha tests with every function, the
 * blend factors without destination alpha, flat and Gouraud colour and
 * alpha, textures in RGB565 and ARGB8888 with point and bilinear filters,
 * wrap, mirror and clamp, DECAL, COPY, MODULATE and MODULATEALPHA, and mip
 * chains with every Direct3D mip filter; specular, and vertex and table
 * fog, both by the factor the core leaves in the specular alpha.
 */
static void v9x_d3d_eg_describe_caps(V9X_DD_SHARED *shared)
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
                              V9X_D3DPTBLENDCAPS_MODULATE |
                              V9X_D3DPTBLENDCAPS_MODULATEALPHA |
                              V9X_D3DPTBLENDCAPS_COPY;
    tri->dwTextureAddressCaps = V9X_D3DPTADDRESSCAPS_WRAP |
                                V9X_D3DPTADDRESSCAPS_MIRROR |
                                V9X_D3DPTADDRESSCAPS_CLAMP;

    shared->d3d_extended_caps.dwSize = sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS);
    shared->d3d_extended_caps.dwMinTextureWidth =
        v9x_d3d_eg_own_limits()->texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureWidth =
        v9x_d3d_eg_own_limits()->texture_size_max;
    shared->d3d_extended_caps.dwMinTextureHeight =
        v9x_d3d_eg_own_limits()->texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureHeight =
        v9x_d3d_eg_own_limits()->texture_size_max;
    shared->d3d_extended_caps.dwMinStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMaxStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMinStippleHeight = 0ul;
    shared->d3d_extended_caps.dwMaxStippleHeight = 0ul;
    shared->d3d_global.hwCaps.dwDeviceRenderBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;
    /* Depth Z16, or Z24 in a 32-bit cell, at both target depths. Without the
     * 32-bit one, Direct3D 8 had no depth format for an X8R8G8B8 back buffer
     * and UT2004 stopped at its device setup, as on GCN before it
     * (docs\decisions\2026-11-20-gcn-z24-depth.md). */
    shared->d3d_global.hwCaps.dwDeviceZBufferBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;

    /* RGB565, ARGB1555, ARGB4444, ARGB8888, then XRGB8888 below. */
    for (index = 0ul; index < 4ul; ++index) {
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
    /* XRGB8888, the fifth and last entry the table holds. */
    shared->texture_formats[4] = shared->texture_formats[3];
    shared->texture_formats[4].ddpfPixelFormat.dwFlags = V9X_DDPF_RGB;
    shared->texture_formats[4].ddpfPixelFormat.dwRGBAlphaBitMask = 0ul;
    shared->d3d_global.lpTextureFormats = &shared->texture_formats[0];
    shared->d3d_global.dwNumTextureFormats = 5ul;
    shared->d3d_global.dwNumVertices = 0ul;
    shared->d3d_global.dwNumClipVertices = 0ul;
}

static int v9x_d3d_eg_ready(void)
{
    return v9x_eg_cp_ready();
}

/*
 * A mip chain's levels, counted as far as each sits where
 * v9x_eg_3d_mip_layout puts it - create_surface placed it there in one
 * block - with level 0's pitch the layout's. The first attached level that
 * is not ends the chain; a chain of one is no chain. The diagnostics count
 * as the Rage 128's do.
 */
static void v9x_d3d_eg_resolve_chain(const V9X_DD_SURFACE_LCL *surface,
                                     DWORD bytes, V9X_D3D_EG_TEXTURE *texture)
{
    v9x_u32 offsets[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 pitches[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 total;
    const V9X_DD_SURFACE_LCL *level = surface;
    DWORD longest = texture->width > texture->height ? texture->width
                                                     : texture->height;
    DWORD possible = 1ul;
    DWORD found = 1ul;

    ++v9x_hal->d3d_diagnostics.mip_chain_checks;
    while (longest > 1ul && possible < V9X_D3D_EG_LEVELS_MAX) {
        longest >>= 1;
        ++possible;
    }
    if (!v9x_eg_3d_mip_layout(texture->format, texture->width,
                              texture->height, possible, offsets, pitches,
                              &total) ||
        texture->pitch_texels != pitches[0]) {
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
            (DWORD)next->lpGbl->lPitch !=
                v9x_d3d_eg_row_bytes(texture->format, bytes,
                                     pitches[found])) {
            if (next != 0) {
                ++v9x_hal->d3d_diagnostics.mip_gap_shape;
            }
            break;
        }
        ++found;
        level = next;
    }
    v9x_hal->d3d_diagnostics.mip_chain_levels = found;
    if (found > 1ul) {
        texture->levels = found;
        texture->mip_offset = texture->offset + offsets[1];
    }
}

/*
 * Cubes, step 6 of docs\plans\ati-terascale-ps11.md, as the Oland's
 * (d3d_vi.c). The Direct3D 8 runtime hands a video-memory cube to
 * CreateSurface whole, its six faces named in DDSCAPS2. It is placed in
 * v9x_eg_3d_cube_layout's order and remembered by +X's top's offset, which
 * is what a stage's texture record carries; a texture there samples as a
 * cube. HAL statics are shared by every process, as video memory is.
 */
#define V9X_D3D_EG_CUBES 64ul

typedef struct v9x_d3d_eg_cube {
    DWORD base;         /* 0: the slot is free */
    DWORD levels;
    DWORD mip_offset;   /* level 1, or base for one level */
} V9X_D3D_EG_CUBE;

static V9X_D3D_EG_CUBE v9x_d3d_eg_cubes[V9X_D3D_EG_CUBES];

/* The placed cube whose +X top is at offset, or null. */
static V9X_D3D_EG_CUBE *v9x_d3d_eg_cube_at(DWORD offset)
{
    DWORD n;

    for (n = 0ul; offset != 0ul && n < V9X_D3D_EG_CUBES; ++n) {
        if (v9x_d3d_eg_cubes[n].base == offset) {
            return &v9x_d3d_eg_cubes[n];
        }
    }
    return 0;
}

/*
 * Volumes, as the Oland's (d3d_vi.c): level 0's offset, its slices and the
 * chain's levels, so a texture there samples as a volume. The side is
 * MaxVolumeExtent's, 256.
 */
#define V9X_D3D_EG_VOLUMES       64ul
#define V9X_D3D_EG_VOLUME_EXTENT 256ul

typedef struct v9x_d3d_eg_volume {
    DWORD base;         /* 0: the slot is free */
    DWORD depth;
    DWORD levels;
    DWORD mip_offset;   /* level 1, or base for one level */
} V9X_D3D_EG_VOLUME;

static V9X_D3D_EG_VOLUME v9x_d3d_eg_volumes[V9X_D3D_EG_VOLUMES];

/* The placed volume whose level 0 is at offset, or null. */
static V9X_D3D_EG_VOLUME *v9x_d3d_eg_volume_at(DWORD offset)
{
    DWORD n;

    for (n = 0ul; offset != 0ul && n < V9X_D3D_EG_VOLUMES; ++n) {
        if (v9x_d3d_eg_volumes[n].base == offset) {
            return &v9x_d3d_eg_volumes[n];
        }
    }
    return 0;
}

static DWORD v9x_d3d_eg_caps2(const V9X_DD_SURFACE_LCL *surface)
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

/* The face a surface's DDSCAPS2 names, 0 to 5 from +X, or
 * V9X_EG_CUBE_FACES for none or more than one. */
static DWORD v9x_d3d_eg_cube_face(DWORD caps2)
{
    DWORD bits = caps2 & V9X_DDSCAPS2_CUBEMAP_ALLFACES;
    DWORD face;

    for (face = 0ul; face < V9X_EG_CUBE_FACES; ++face) {
        if (bits == (0x400ul << face)) {
            return face;
        }
    }
    return V9X_EG_CUBE_FACES;
}

/*
 * DirectX 9 lightweight mip chains, as GCN's (d3d_vi.c, docs\decisions\
 * 2026-12-07-ddi9-lightweight-mipmaps.md): at DDI 9 the runtime creates a
 * full chain as its top alone (V9X_DDSCAPS3_LIGHTWEIGHTMIPMAP). The top is
 * placed with room for every level in v9x_eg_3d_mip_layout's order and
 * remembered by its offset. The levels have no surfaces, so the attachment
 * walk cannot find them: the sampler finds them from this record, and the
 * core's TEXBLT fills them through v9x_d3d_eg_texture_level. Hashed by
 * offset (256-aligned) into a window of slots, so a draw's lookup is a
 * fixed few compares. Shared by every process, as video memory is.
 */
#define V9X_D3D_EG_CHAINS       1024ul
#define V9X_D3D_EG_CHAIN_WINDOW 8ul

typedef struct v9x_d3d_eg_chain {
    DWORD base;         /* the top's offset; 0: the slot is free */
    DWORD levels;
    DWORD mip_offset;   /* level 1 */
} V9X_D3D_EG_CHAIN;

static V9X_D3D_EG_CHAIN v9x_d3d_eg_chains[V9X_D3D_EG_CHAINS];

/* The slot in offset's window whose base is wanted, or null: offset's own
 * record for wanted = offset, a free slot for wanted = 0. */
static V9X_D3D_EG_CHAIN *v9x_d3d_eg_chain_slot(DWORD offset, DWORD wanted)
{
    DWORD probe;

    for (probe = 0ul; probe < V9X_D3D_EG_CHAIN_WINDOW; ++probe) {
        V9X_D3D_EG_CHAIN *chain =
            &v9x_d3d_eg_chains[((offset >> 8) + probe) &
                               (V9X_D3D_EG_CHAINS - 1ul)];

        if (chain->base == wanted) {
            return chain;
        }
    }
    return 0;
}

/* The lightweight chain whose top is at offset, or null. */
static V9X_D3D_EG_CHAIN *v9x_d3d_eg_chain_at(DWORD offset)
{
    return offset != 0ul ? v9x_d3d_eg_chain_slot(offset, offset) : 0;
}

/* The levels of the lightweight chain surface is the top of: every level
 * its edges allow, or the runtime's own count when it sends a smaller one
 * (Windows 98 sends none). 0 for any other surface. */
static DWORD v9x_d3d_eg_lightweight_levels(const V9X_DD_SURFACE_LCL *surface,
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
    while (longest > 1ul && possible < V9X_D3D_EG_LEVELS_MAX) {
        longest >>= 1;
        ++possible;
    }
    count = *(const DWORD *)(more + V9X_DD_SURFACE_MORE_MIPMAPCOUNT);
    return count != 0ul && count < possible ? count : possible;
}

/* The bound texture's level 0 as the map takes it. */
static void v9x_d3d_eg_resolve_texture(const V9X_R3D_TEXTURE *sampler,
                                       V9X_D3D_EG_TEXTURE *texture)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)sampler->object;
    DWORD bytes = 0ul;
    DWORD has_alpha = 0ul;
    const V9X_D3D_EG_CUBE *cube;
    const V9X_D3D_EG_VOLUME *volume;
    DWORD snorm = 0ul;
    DWORD offset;

    texture->format = V9X_D3D_EG_TEXTURE_UNKNOWN;
    texture->cube = 0ul;
    texture->depth = 0ul;
    texture->has_key = 0ul;
    texture->key = 0ul;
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
    texture->format = v9x_d3d_eg_format_of(surface, &bytes, &has_alpha,
                                         &snorm);
    if (texture->format == V9X_D3D_EG_TEXTURE_UNKNOWN) {
        return;
    }
    /* A DXT surface DirectDraw placed (its heap named: the engine's
     * placements leave lpVidMemHeap, dwBlockSizeX, null) is rows, not the
     * tiles the sampler reads, and its lPitch a linear size. */
    if (V9X_EG_FORMAT_IS_BC(texture->format) &&
        surface->lpGbl->dwBlockSizeX != 0ul) {
        texture->format = V9X_D3D_EG_TEXTURE_UNKNOWN;
        return;
    }
    texture->has_alpha = has_alpha;
    texture->snorm = snorm;
    texture->width = (DWORD)surface->lpGbl->wWidth;
    texture->height = (DWORD)surface->lpGbl->wHeight;
    texture->pitch_texels = (DWORD)surface->lpGbl->lPitch / bytes *
                            (V9X_EG_FORMAT_IS_BC(texture->format) ? 4ul
                                                                  : 1ul);
    texture->offset = offset;
    texture->levels = 1ul;
    texture->mip_offset = offset;
    /* The key is level 0's: DirectDraw keeps it on the chain's top. */
    if ((surface->dwFlags & V9X_DDRAWISURF_HASCKEYSRCBLT) != 0ul) {
        texture->has_key = 1ul;
        texture->key = surface->ddckCKSrcBltLow;
    }
    /* A cube's other faces are attached to its +X top as levels are, so
     * its levels come from the record and the list is not walked. */
    cube = v9x_d3d_eg_cube_at(offset);
    volume = v9x_d3d_eg_volume_at(offset);
    if (cube != 0) {
        texture->cube = 1ul;
        texture->levels = cube->levels;
        texture->mip_offset = cube->mip_offset;
    } else if (volume != 0) {
        texture->depth = volume->depth;
        texture->levels = volume->levels;
        texture->mip_offset = volume->mip_offset;
    } else if ((v9x_d3d_eg_caps2(surface) &
                (V9X_DDSCAPS2_CUBEMAP | V9X_DDSCAPS2_VOLUME)) != 0ul) {
        /* A cube or a volume DirectDraw placed, its parts wherever they
         * fell: refused and counted, where sampling the first of them flat
         * would draw a wrong picture. */
        texture->format = V9X_D3D_EG_TEXTURE_UNKNOWN;
    } else {
        const V9X_D3D_EG_CHAIN *chain = v9x_d3d_eg_chain_at(offset);

        if (chain != 0) {
            texture->levels = chain->levels;
            texture->mip_offset = chain->mip_offset;
        } else if ((surface->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
            v9x_d3d_eg_resolve_chain(surface, bytes, texture);
        }
    }
}

static DWORD v9x_d3d_eg_depth_bytes(const V9X_R3D_DRAW *draw)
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
static void v9x_d3d_eg_count_refusal(const V9X_R3D_DRAW *draw, v9x_u32 reason)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;

    diagnostics->m64_policy_last = reason;
    if (reason < 20ul) {
        ++diagnostics->m64_policy_counts[reason];
    }
    if (reason == V9X_D3D_EG_REFUSE_TEXTURE_OP && draw->texture.op < 32ul) {
        diagnostics->m64_texop_refused_mask |= 1ul << draw->texture.op;
    }
    if (reason == V9X_D3D_EG_REFUSE_BLEND) {
        diagnostics->blend_last_pair =
            (draw->src_blend << 16) | (draw->dst_blend & 0xfffful);
    }
}

/* Which Evergreen chip, from the identity bits the 16-bit side stamps;
 * Cedar's engine carries neither, nor does Turks's, which is told by its
 * PCI id as eg_cp.c tells it. Palm, the HD 6250, has Cedar's numbers and
 * answers Cedar. */
static v9x_u32 v9x_d3d_eg_chip(void)
{
    if (v9x_hal->engine.pci_device == (DWORD)V9X_PCI_DEVICE_TURKS_675D) {
        return V9X_EG_CHIP_TURKS;
    }
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_EG_CAICOS) != 0ul) {
        return V9X_EG_CHIP_CAICOS;
    }
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_EG_JUNIPER) != 0ul) {
        return V9X_EG_CHIP_JUNIPER;
    }
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_EG_REDWOOD) != 0ul) {
        return V9X_EG_CHIP_REDWOOD;
    }
    return V9X_EG_CHIP_CEDAR;
}

/* Trinity, whose streams and shaders are Cayman's. */
static int v9x_d3d_eg_trinity(void)
{
    return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_EG_TRINITY) != 0ul;
}

/* Juniper, Redwood and Turks have a vertex cache; Cedar and Caicos do not
 * (evergreen_gpu_init's no-vertex-cache list). */
static v9x_u32 v9x_d3d_eg_vertex_cache(void)
{
    v9x_u32 chip = v9x_d3d_eg_chip();

    return chip == V9X_EG_CHIP_JUNIPER || chip == V9X_EG_CHIP_REDWOOD ||
           chip == V9X_EG_CHIP_TURKS ? 1ul : 0ul;
}

static v9x_u32 v9x_d3d_eg_map(const V9X_R3D_DRAW *draw,
                              struct v9x_eg_3d_state *state,
                              v9x_u32 *vs_slot, v9x_u32 *ps_slot,
                              V9X_D3D_EG_LIT *lit)
{
    V9X_D3D_EG_TEXTURE texture;
    DWORD gpu_high;
    DWORD heap_gpu;
    v9x_u32 reason;

    /* Every address in the batch is the heap's or the window's: without
     * them located the batch would point at the wrong memory. */
    if (!v9x_eg_cp_addresses(&gpu_high, &heap_gpu)) {
        return V9X_D3D_EG_REFUSE_ADDRESS;
    }
    texture.format = V9X_D3D_EG_TEXTURE_UNKNOWN;
    if (draw->texture.object != 0) {
        v9x_d3d_eg_resolve_texture(&draw->texture, &texture);
    }
    reason = v9x_d3d_eg_map_draw(draw, &texture, heap_gpu,
                                 v9x_d3d_eg_depth_bytes(draw), state, vs_slot,
                                 ps_slot, lit);
    /* The map clears the state; all of the batch's addresses share VRAM's
     * bits 39:32 (0Fh on M-D7TFW4's Caicos). */
    state->gpu_high = gpu_high;
    return reason;
}

/* The same for a draw with a second unit (v9x_d3d_eg_map_two). */
static v9x_u32 v9x_d3d_eg_map_pair(const V9X_R3D_DRAW *draw,
                                   struct v9x_eg_3d_state *state,
                                   struct v9x_eg_3d_ps11 *ps11,
                                   v9x_u32 *combine)
{
    V9X_D3D_EG_TEXTURE texture[2];
    DWORD gpu_high;
    DWORD heap_gpu;
    v9x_u32 reason;

    if (!v9x_eg_cp_addresses(&gpu_high, &heap_gpu)) {
        return V9X_D3D_EG_REFUSE_ADDRESS;
    }
    v9x_d3d_eg_resolve_texture(&draw->texture, &texture[0]);
    v9x_d3d_eg_resolve_texture(&draw->texture1, &texture[1]);
    reason = v9x_d3d_eg_map_two(draw, texture, heap_gpu,
                                v9x_d3d_eg_depth_bytes(draw), state, ps11,
                                combine);
    state->gpu_high = gpu_high;
    return reason;
}

static int v9x_d3d_eg_accepts(const V9X_R3D_DRAW *draw)
{
    struct v9x_eg_3d_state state;
    struct v9x_eg_3d_ps11 ps11;
    v9x_u32 combine;
    V9X_D3D_EG_LIT lit;
    v9x_u32 vs_slot;
    v9x_u32 ps_slot;
    v9x_u32 reason;

    if (draw == 0 || v9x_hal == 0) {
        return 0;
    }
    if (draw->texcoords1 != 0 && !v9x_d3d_eg_trinity()) {
        reason = v9x_d3d_eg_map_pair(draw, &state, &ps11, &combine);
    } else {
        reason = v9x_d3d_eg_map(draw, &state, &vs_slot, &ps_slot, &lit);
    }
    if (reason != V9X_D3D_EG_REFUSE_NONE && reason < 20ul) {
        ++v9x_hal->d3d_diagnostics.m64_accept_policy[reason];
    }
    return reason == V9X_D3D_EG_REFUSE_NONE;
}

/*
 * TRANSLATED PIXEL SHADERS (velocity9x/ts_ps11.h; the first draws,
 * docs\decisions\2026-12-28-terascale-ps11-step3-first-draws.md). Each is
 * kept in a slot of the window by what it was built from, and a slot is
 * taken round when all are used. HAL statics are shared by every process,
 * as the CP and its window are. The translation is about 20 KB, so static.
 */
typedef struct v9x_d3d_eg_program_key {
    DWORD combine;      /* a two-unit draw's (d3d_eg_map.h), else 0 */
    /* An application's, else null: a V9X_PS11_PROGRAM in
     * v9x_d3d_eg_programs, a V9X_SM_PROGRAM in v9x_d3d_eg_programs9. */
    const void *program;
    DWORD serial;
    DWORD projected;
    DWORD unbound;      /* stages sampled with no texture */
    DWORD cube;         /* stages whose texture is a cube */
    DWORD fog;
} V9X_D3D_EG_PROGRAM_KEY;

typedef struct v9x_d3d_eg_program {
    V9X_D3D_EG_PROGRAM_KEY key;
    DWORD used;
    DWORD gpu;
    DWORD gprs;
    DWORD kills;
    DWORD depth;        /* it exports the pixel's depth */
    DWORD stack;        /* and position and face, eg_3d.h's */
    DWORD position;
    DWORD face;
    DWORD constant_rows;    /* ts_ps11.h: a DirectX 9 one's only */
    DWORD input_count;
    v9x_u8 input[V9X_EG_PS11_INPUTS_MAX];
} V9X_D3D_EG_PROGRAM;

static V9X_D3D_EG_PROGRAM v9x_d3d_eg_programs[V9X_EG_WINDOW_PROGRAM_COUNT];
static DWORD v9x_d3d_eg_program_next;
static DWORD v9x_d3d_eg_program_last;
static struct v9x_ts_program v9x_d3d_eg_list;
static V9X_PS11_PROGRAM v9x_d3d_eg_combined;
static v9x_u32 v9x_d3d_eg_words[V9X_EG_WINDOW_PROGRAM_BYTES / 4ul];
static v9x_u32 v9x_d3d_eg_table[V9X_TS_PS11_TABLE_DWORDS];

static int v9x_d3d_eg_program_is(const V9X_D3D_EG_PROGRAM *entry,
                                 const V9X_D3D_EG_PROGRAM_KEY *key)
{
    return entry->used != 0ul && entry->key.combine == key->combine &&
           entry->key.program == key->program &&
           entry->key.serial == key->serial &&
           entry->key.projected == key->projected &&
           entry->key.unbound == key->unbound &&
           entry->key.cube == key->cube &&
           entry->key.fog == key->fog;
}

/* The program in the cache for key, or null. */
static V9X_D3D_EG_PROGRAM *v9x_d3d_eg_program_find(
    const V9X_D3D_EG_PROGRAM_KEY *key)
{
    DWORD index;

    if (v9x_d3d_eg_program_is(&v9x_d3d_eg_programs[v9x_d3d_eg_program_last],
                              key)) {
        return &v9x_d3d_eg_programs[v9x_d3d_eg_program_last];
    }
    for (index = 0ul; index < V9X_EG_WINDOW_PROGRAM_COUNT; ++index) {
        if (v9x_d3d_eg_program_is(&v9x_d3d_eg_programs[index], key)) {
            v9x_d3d_eg_program_last = index;
            return &v9x_d3d_eg_programs[index];
        }
    }
    return 0;
}

/* v9x_d3d_eg_list's words into the window at linear, and entry theirs. */
static void v9x_d3d_eg_program_keep(V9X_D3D_EG_PROGRAM *entry,
                                    const V9X_D3D_EG_PROGRAM_KEY *key,
                                    const v9x_u32 *words, DWORD count,
                                    volatile DWORD *linear, DWORD gpu)
{
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        linear[index] = words[index];
    }
    entry->key = *key;
    entry->gpu = gpu;
    entry->gprs = v9x_d3d_eg_list.gprs;
    entry->kills = v9x_d3d_eg_list.kills;
    entry->depth = v9x_d3d_eg_list.depth != V9X_TS_NO_DEPTH ? 1ul : 0ul;
    entry->stack = v9x_d3d_eg_list.stack;
    entry->constant_rows = v9x_d3d_eg_list.constant_rows;
    entry->position = v9x_d3d_eg_list.position != V9X_TS_NO_REGISTER ?
                      v9x_d3d_eg_list.position + 1ul : 0ul;
    entry->face = v9x_d3d_eg_list.face != V9X_TS_NO_REGISTER ?
                  v9x_d3d_eg_list.face + 1ul : 0ul;
    entry->input_count = v9x_d3d_eg_list.input_count;
    for (index = 0ul; index < V9X_EG_PS11_INPUTS_MAX; ++index) {
        entry->input[index] = index < entry->input_count ?
                              v9x_d3d_eg_list.input[index] : 0u;
    }
    entry->used = 1ul;
}

/* program translated for key into the next slot; null when it does not
 * translate or the CP gave up. */
static V9X_D3D_EG_PROGRAM *v9x_d3d_eg_program_make(
    const V9X_D3D_EG_PROGRAM_KEY *key, const V9X_PS11_PROGRAM *program)
{
    struct v9x_ts_ps11_desc desc;
    V9X_D3D_EG_PROGRAM *entry;
    volatile DWORD *linear;
    v9x_u32 words;
    DWORD slot = v9x_d3d_eg_program_next;
    DWORD gpu;

    desc.cube = key->cube;
    desc.projected = key->projected;
    desc.unbound = key->unbound;
    desc.fog = key->fog;
    if (v9x_ts_ps11_build(program, &desc, &v9x_d3d_eg_list) !=
            V9X_STATUS_OK ||
        v9x_eg_shader_from_ts(&v9x_d3d_eg_list, v9x_d3d_eg_words,
                              V9X_EG_WINDOW_PROGRAM_BYTES / 4ul, &words) !=
            V9X_STATUS_OK ||
        !v9x_eg_cp_program_space(slot, &linear, &gpu)) {
        return 0;
    }
    entry = &v9x_d3d_eg_programs[slot];
    entry->used = 0ul;
    v9x_d3d_eg_program_keep(entry, key, v9x_d3d_eg_words, words, linear,
                            gpu);
    v9x_d3d_eg_program_last = slot;
    v9x_d3d_eg_program_next = (slot + 1ul) % V9X_EG_WINDOW_PROGRAM_COUNT;
    return entry;
}

/* The fog colour as three floats at out, red first as the translated
 * programs have it. */
static void v9x_d3d_eg_fog_floats(DWORD color, v9x_u32 *out)
{
    DWORD c;

    for (c = 0ul; c < 3ul; ++c) {
        out[c] = v9x_eg_unorm_float_bits(
            (color >> (16ul - 8ul * c)) & 0xfful, 255ul);
    }
}

static void v9x_d3d_eg_table_fog(DWORD color)
{
    v9x_d3d_eg_fog_floats(color, v9x_d3d_eg_table + V9X_TS_PS11_FOG * 4ul);
}

/* The arena is write-combined, and its lines go over the bus whole only
 * when they are filled whole: rep movsd does that (d3d_hsw.c,
 * v9x_d3d_hsw_movsd), and what is left of the last line is filled. */
#define V9X_D3D_EG_LINE_DWORDS 16ul

static void v9x_d3d_eg_movsd(volatile DWORD *dst, const void *src,
                             DWORD dwords);
#pragma aux v9x_d3d_eg_movsd = \
    "cld" \
    "rep movsd" \
    parm [edi] [esi] [ecx] \
    modify exact [edi esi ecx];

static void v9x_d3d_eg_stosd(volatile DWORD *dst, DWORD value, DWORD dwords);
#pragma aux v9x_d3d_eg_stosd = \
    "cld" \
    "rep stosd" \
    parm [edi] [eax] [ecx] \
    modify exact [edi ecx];

/* bytes from memory to the arena at the start of a line, and zeros to the
 * end of the last one: every piece has the whole of its last line to itself
 * (the arena is given out in 256 bytes, and a table's parts are lines). */
static void v9x_d3d_eg_arena_put(volatile DWORD *linear, const void *memory,
                                 DWORD bytes)
{
    const v9x_u8 *from = (const v9x_u8 *)memory;
    DWORD whole = bytes / 4ul;
    DWORD tail = 0ul;
    DWORD index;

    v9x_d3d_eg_movsd(linear, memory, whole);
    for (index = 0ul; index < (bytes & 3ul); ++index) {
        tail |= (DWORD)from[4ul * whole + index] << (8u * (unsigned)index);
    }
    if ((bytes & 3ul) != 0ul) {
        linear[whole++] = tail;
    }
    v9x_d3d_eg_stosd(linear + whole, 0ul,
                     (0ul - whole) & (V9X_D3D_EG_LINE_DWORDS - 1ul));
}

/* The part of a table its program reads: its first rows, and four dwords
 * at extra when that is not 0. The rest of its place keeps what was there,
 * which nothing reads: a whole table was 768 bytes to 4 KB a draw. */
static void v9x_d3d_eg_table_put(volatile DWORD *linear, const v9x_u32 *table,
                                 DWORD rows, DWORD extra)
{
    v9x_d3d_eg_arena_put(linear, table, rows * 16ul);
    if (extra != 0ul) {
        v9x_d3d_eg_arena_put(linear + extra, table + extra, 16ul);
    }
}

/*
 * Room in the arena for a batch under a translated program: its table of
 * table_dwords constants, of which it reads rows and extra
 * (v9x_d3d_eg_table_put), written here, and vertex_bytes after them, at
 * linear. One piece, so that the arena never wraps, and is never drained,
 * between the two.
 */
static int v9x_d3d_eg_program_space(const v9x_u32 *table,
                                    DWORD table_dwords,
                                    DWORD rows,
                                    DWORD extra,
                                    DWORD vertex_bytes,
                                    struct v9x_eg_3d_state *state,
                                    struct v9x_eg_3d_ps11 *ps11,
                                    volatile DWORD **linear)
{
    DWORD gpu;

    if (!v9x_eg_cp_vertex_space(table_dwords * 4ul + vertex_bytes, linear,
                                &gpu)) {
        return 0;
    }
    v9x_d3d_eg_table_put(*linear, table, rows, extra);
    *linear += table_dwords;
    ps11->constants_gpu = gpu;
    ps11->constants_bytes = table_dwords * 4ul;
    state->vertex_gpu = gpu + table_dwords * 4ul;
    state->vertex_bytes = vertex_bytes;
    return 1;
}

/*
 * One batch under a translated program: the stream from state and ps11,
 * their constants, vertices and textures already filled, and vertex's when
 * it is not null (vertex_count is then unused). Zero when it was not
 * submitted; refused, which is counted, V9X_D3D_EG_REFUSED.
 */
#define V9X_D3D_EG_REFUSED (-8)

static int v9x_d3d_eg_send_program(const V9X_R3D_DRAW *draw,
                                   struct v9x_eg_3d_state *state,
                                   struct v9x_eg_3d_ps11 *ps11,
                                   const struct v9x_eg_3d_vertex *vertex,
                                   const V9X_D3D_EG_PROGRAM *entry,
                                   DWORD vertex_count)
{
    struct v9x_eg_pm4 stream;
    DWORD index;

    ps11->position = entry->position;
    ps11->face = entry->face;
    ps11->input_count = entry->input_count;
    for (index = 0ul; index < V9X_EG_PS11_INPUTS_MAX; ++index) {
        ps11->input[index] = entry->input[index];
    }
    state->ps_gpu = entry->gpu;
    state->ps_gprs = entry->gprs;
    state->kill = entry->kills;
    state->ps_depth = entry->depth;
    state->ps_stack = entry->stack;

    v9x_eg_pm4_begin(&stream, v9x_d3d_eg_stream, V9X_D3D_EG_STREAM_DWORDS);
    stream.shadow = v9x_eg_cp_shadow_attach();
    v9x_eg_3d_default_state(&stream, v9x_d3d_eg_chip());
    if (v9x_eg_3d_build_state(state, &stream) != V9X_STATUS_OK ||
        v9x_eg_3d_build_ps11(state, ps11, &stream) != V9X_STATUS_OK ||
        (vertex != 0 && v9x_eg_3d_build_vertex(state, ps11, vertex,
                                               &stream) != V9X_STATUS_OK)) {
        v9x_d3d_eg_count_refusal(draw, V9X_D3D_EG_REFUSE_STATE);
        return V9X_D3D_EG_REFUSED;
    }
    if (vertex != 0) {
        v9x_eg_3d_draw_vertex(&stream, vertex, state->gpu_high);
    } else {
        v9x_eg_3d_draw(&stream, vertex_count);
    }
    v9x_eg_pm4_pad(&stream);
    if (stream.overflow != 0ul) {
        v9x_d3d_eg_count_refusal(draw, V9X_D3D_EG_REFUSE_OVERFLOW);
        return V9X_D3D_EG_REFUSED;
    }
    for (index = 0ul; index < V9X_EG_PS11_STAGES; ++index) {
        if ((ps11->textures & (1ul << index)) != 0ul &&
            !v9x_eg_cp_before_read(ps11->texture[index].gpu)) {
            return 0;
        }
    }
    if (!v9x_eg_cp_submit_open(stream.dwords, stream.count, state->target_gpu,
                               state->has_depth != 0ul ? state->depth_gpu
                                                       : 0ul)) {
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

/*
 * A run of triangles with a second texture unit (step 4 of docs\plans\
 * ati-terascale-ps11.md): each vertex into the arena with its second pair
 * after it, under the program for the two units' combine.
 */
static int v9x_d3d_eg_draw_two(const V9X_R3D_DRAW *draw,
                               const V9X_R3D_VERTEX *vertices,
                               DWORD triangle_count)
{
    struct v9x_eg_3d_state state;
    struct v9x_eg_3d_ps11 ps11;
    V9X_D3D_EG_PROGRAM_KEY key;
    const V9X_D3D_EG_PROGRAM *entry;
    volatile DWORD *linear;
    const DWORD *words = (const DWORD *)vertices;
    const DWORD *pairs = (const DWORD *)draw->texcoords1;
    DWORD chunk;
    DWORD vertex;
    DWORD index;
    DWORD started = V9X_TIME_BEGIN();
    v9x_u32 reason;

    key.combine = 0ul;
    key.program = 0;
    key.serial = 0ul;
    key.projected = 0ul;
    key.unbound = 0ul;
    key.cube = 0ul;
    key.fog = draw->fog_enable != 0ul ? 1ul : 0ul;
    reason = v9x_d3d_eg_map_pair(draw, &state, &ps11, &key.combine);
    if (reason != V9X_D3D_EG_REFUSE_NONE) {
        v9x_d3d_eg_count_refusal(draw, reason);
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    entry = v9x_d3d_eg_program_find(&key);
    if (entry == 0) {
        v9x_d3d_eg_combine_program(key.combine, &v9x_d3d_eg_combined);
        entry = v9x_d3d_eg_program_make(&key, &v9x_d3d_eg_combined);
    }
    if (entry == 0) {
        v9x_d3d_eg_count_refusal(draw, V9X_D3D_EG_REFUSE_PROGRAM);
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    /* Fog is the one constant a combine reads. */
    v9x_d3d_eg_table_fog(draw->fog_color);
    state.vs_gpu = v9x_eg_cp_shader_gpu(V9X_EG_SLOT_VS_TWO);
    state.vertex_cache = v9x_d3d_eg_vertex_cache();
    ps11.export_count = V9X_EG_TWO_PARAMS;

    while (triangle_count != 0ul) {
        chunk = triangle_count > V9X_D3D_EG_CHUNK_TRIANGLES ?
                V9X_D3D_EG_CHUNK_TRIANGLES : triangle_count;
        if (!v9x_d3d_eg_program_space(v9x_d3d_eg_table,
                                      V9X_TS_PS11_TABLE_DWORDS,
                                      V9X_TS_PS11_TABLE_DWORDS / 4ul, 0ul,
                                      chunk * 3ul * V9X_EG_TWO_STRIDE,
                                      &state, &ps11, &linear)) {
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        for (vertex = 0ul; vertex < chunk * 3ul; ++vertex) {
            for (index = 0ul; index < V9X_D3D_EG_VERTEX_DWORDS; ++index) {
                *linear++ = *words++;
            }
            *linear++ = *pairs++;
            *linear++ = *pairs++;
        }
        V9X_TIME_END(V9X_TIME_DECODE, started);
        if (v9x_d3d_eg_send_program(draw, &state, &ps11, 0, entry,
                                    chunk * 3ul) <= 0) {
            return 0;
        }
        started = V9X_TIME_BEGIN();
        triangle_count -= chunk;
    }
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return 1;
}

/*
 * PIXEL SHADERS, step 5 of docs\plans\ati-terascale-ps11.md: a list of
 * triangles under a DirectX 8 pixel shader (d3d_internal.h, draw_shader),
 * from the wide vertices as they are. DirectX 9's draws, at the end, share
 * all of it but the translator and their wider vertex.
 *
 * The chip's guard band is not measured, so nothing past the target's edge
 * is sent: a batch with such a triangle goes through v9x_d3d_eg_wide, its
 * triangles cut to the target there. A cut makes at most
 * V9X_R3D_MAX_FAN_TRIANGLES of one.
 */
#define V9X_D3D_EG_WIDE_TRIANGLES 96ul
#define V9X_D3D_EG_WIDE_FLOATS    (V9X_D3D_EG_WIDE_TRIANGLES * 3ul * \
                                   V9X_R3D_WIDE_MAX_FLOATS)

static float v9x_d3d_eg_wide[V9X_D3D_EG_WIDE_FLOATS];
static float v9x_d3d_eg_wide_scratch[2 * V9X_R3D_CLIP_MAX_VERTICES *
                                     V9X_R3D_WIDE_MAX_FLOATS];
static float v9x_d3d_eg_wide_clipped[V9X_R3D_CLIP_MAX_VERTICES *
                                     V9X_R3D_WIDE_MAX_FLOATS];

/* What a run of wide triangles is drawn with: floats a vertex, and the
 * constants its program reads. */
typedef struct v9x_d3d_eg_run {
    const V9X_R3D_DRAW *draw;
    struct v9x_eg_3d_state state;
    struct v9x_eg_3d_ps11 ps11;
    const V9X_D3D_EG_PROGRAM *entry;
    const v9x_u32 *table;
    DWORD table_dwords;
    DWORD table_rows;       /* v9x_d3d_eg_table_put's */
    DWORD table_extra;
    DWORD floats;
} V9X_D3D_EG_RUN;

static int v9x_d3d_eg_wide_inside(const float *triangle, DWORD floats,
                                  const V9X_R3D_DRAW *draw)
{
    V9X_R3D_VERTEX corners[3];
    DWORD index;

    for (index = 0ul; index < 3ul; ++index) {
        corners[index].sx = triangle[index * floats];
        corners[index].sy = triangle[index * floats + 1ul];
    }
    return v9x_r3d_triangle_on_target(corners, (float)draw->target.width,
                                      (float)draw->target.height);
}

/* triangle cut to the target into out, as triangles; how many. One the
 * clipper refuses is dropped and counted. */
static DWORD v9x_d3d_eg_wide_cut(const float *triangle, DWORD floats,
                                 const V9X_R3D_DRAW *draw, float *out)
{
    V9X_R3D_RECT rect;
    const float *source;
    DWORD index;
    int corners;
    int fan;
    int pick;

    rect.left = 0.0f;
    rect.top = 0.0f;
    rect.right = (float)draw->target.width;
    rect.bottom = (float)draw->target.height;
    corners = v9x_r3d_clip_wide_floats(triangle, floats, &rect,
                                       v9x_d3d_eg_wide_scratch,
                                       v9x_d3d_eg_wide_clipped);
    if (corners < 0) {
        ++v9x_hal->d3d_diagnostics.ps11_triangles_dropped;
        return 0ul;
    }
    for (fan = 1; fan + 1 < corners; ++fan) {
        for (pick = 0; pick < 3; ++pick) {
            source = v9x_d3d_eg_wide_clipped +
                     (DWORD)(pick == 0 ? 0 : fan + pick - 1) * floats;
            for (index = 0ul; index < floats; ++index) {
                *(DWORD *)out++ = ((const DWORD *)source)[index];
            }
        }
    }
    return corners > 2 ? (DWORD)(corners - 2) : 0ul;
}

static int v9x_d3d_eg_send_wide(V9X_D3D_EG_RUN *run, const float *vertices,
                                DWORD triangle_count)
{
    volatile DWORD *linear;
    const DWORD *words = (const DWORD *)vertices;
    DWORD dwords = triangle_count * 3ul * run->floats;
    DWORD index;

    if (triangle_count == 0ul) {
        return 1;
    }
    if (!v9x_d3d_eg_program_space(run->table, run->table_dwords,
                                  run->table_rows, run->table_extra,
                                  dwords * 4ul, &run->state, &run->ps11,
                                  &linear)) {
        return 0;
    }
    for (index = 0ul; index < dwords; ++index) {
        linear[index] = words[index];
    }
    return v9x_d3d_eg_send_program(run->draw, &run->state, &run->ps11, 0,
                                   run->entry, triangle_count * 3ul) > 0;
}

/* triangle_count triangles from vertices under run, those past the target's
 * edge cut to it. */
static int v9x_d3d_eg_draw_wide(V9X_D3D_EG_RUN *run, const float *vertices,
                                DWORD triangle_count)
{
    const float *triangle;
    DWORD chunk;
    DWORD staged;
    DWORD index;

    while (triangle_count != 0ul) {
        chunk = triangle_count > V9X_D3D_EG_WIDE_TRIANGLES ?
                V9X_D3D_EG_WIDE_TRIANGLES : triangle_count;
        for (index = 0ul; index < chunk; ++index) {
            if (!v9x_d3d_eg_wide_inside(vertices + index * 3ul * run->floats,
                                        run->floats, run->draw)) {
                break;
            }
        }
        if (index == chunk) {
            if (!v9x_d3d_eg_send_wide(run, vertices, chunk)) {
                return 0;
            }
        } else {
            staged = 0ul;
            for (index = 0ul; index < chunk; ++index) {
                if (staged + V9X_R3D_MAX_FAN_TRIANGLES >
                    V9X_D3D_EG_WIDE_TRIANGLES) {
                    if (!v9x_d3d_eg_send_wide(run, v9x_d3d_eg_wide, staged)) {
                        return 0;
                    }
                    staged = 0ul;
                }
                /* The clipper gives a triangle inside the target back as
                 * it was. */
                triangle = vertices + index * 3ul * run->floats;
                staged += v9x_d3d_eg_wide_cut(
                    triangle, run->floats, run->draw,
                    v9x_d3d_eg_wide + staged * 3ul * run->floats);
            }
            if (!v9x_d3d_eg_send_wide(run, v9x_d3d_eg_wide, staged)) {
                return 0;
            }
        }
        vertices += chunk * 3ul * run->floats;
        triangle_count -= chunk;
    }
    return 1;
}

/* Whether the program looks one of the flat textures up with a 3D
 * direction (texm3x3tex and its kin), which only a cube or a volume takes;
 * volumes are not offered here. */
static int v9x_d3d_eg_wants_cube(const V9X_PS11_PROGRAM *program,
                                 v9x_u32 flat)
{
    v9x_u32 index;

    for (index = 0ul; index < program->count; ++index) {
        const V9X_PS11_INST *inst = &program->inst[index];

        if ((inst->op == V9X_PS11_TEXM3X3TEX ||
             inst->op == V9X_PS11_TEXM3X3SPEC ||
             inst->op == V9X_PS11_TEXM3X3VSPEC) &&
            (flat & (1ul << inst->dst_reg)) != 0ul) {
            return 1;
        }
    }
    return 0;
}

static int v9x_d3d_eg_draw_shader(const V9X_R3D_DRAW *draw,
                                  const V9X_R3D_SHADER *shader,
                                  const float *vertices,
                                  DWORD triangle_count)
{
    V9X_D3D_EG_RUN run;
    V9X_D3D_EG_TEXTURE texture[V9X_R3D_SHADER_STAGES];
    V9X_D3D_EG_PROGRAM_KEY key;
    const V9X_D3D_EG_PROGRAM *entry;
    DWORD gpu_high;
    DWORD heap_gpu;
    DWORD index;
    DWORD started;
    v9x_u32 bound = 0ul;
    v9x_u32 cubes = 0ul;
    v9x_u32 reason;

    if (draw == 0 || shader == 0 || shader->program == 0 || vertices == 0 ||
        triangle_count == 0ul || !v9x_d3d_eg_ready()) {
        return 0;
    }
    started = V9X_TIME_BEGIN();
    for (index = 0ul; index < V9X_R3D_SHADER_STAGES; ++index) {
        if ((shader->program->samples & (1ul << index)) != 0ul &&
            shader->texture[index].object != 0) {
            v9x_d3d_eg_resolve_texture(&shader->texture[index],
                                       &texture[index]);
            bound |= 1ul << index;
            if (texture[index].cube != 0ul) {
                cubes |= 1ul << index;
            }
        }
    }
    if (!v9x_eg_cp_addresses(&gpu_high, &heap_gpu)) {
        reason = V9X_D3D_EG_REFUSE_ADDRESS;
    } else if (v9x_d3d_eg_wants_cube(shader->program, bound & ~cubes)) {
        reason = V9X_D3D_EG_REFUSE_TEXTURE_SHAPE;
    } else {
        reason = v9x_d3d_eg_map_shader(draw, shader->texture, texture, bound,
                                       heap_gpu, v9x_d3d_eg_depth_bytes(draw),
                                       &run.state, &run.ps11);
        run.state.gpu_high = gpu_high;
    }
    if (reason != V9X_D3D_EG_REFUSE_NONE) {
        v9x_d3d_eg_count_refusal(draw, reason);
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }

    key.combine = 0ul;
    key.program = shader->program;
    key.serial = shader->serial;
    key.projected = shader->env.projected;
    key.unbound = shader->program->samples & ~bound;
    key.cube = cubes;
    key.fog = draw->fog_enable != 0ul ? 1ul : 0ul;
    entry = v9x_d3d_eg_program_find(&key);
    if (entry == 0) {
        entry = v9x_d3d_eg_program_make(&key, shader->program);
        if (entry != 0) {
            ++v9x_hal->d3d_diagnostics.ps11_kernels_built;
        }
    }
    if (entry == 0) {
        ++v9x_hal->d3d_diagnostics.ps11_kernels_refused;
        v9x_d3d_eg_count_refusal(draw, V9X_D3D_EG_REFUSE_PROGRAM);
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    v9x_ts_ps11_constants(shader->program, &shader->env, v9x_d3d_eg_table);
    if (draw->fog_enable != 0ul) {
        v9x_d3d_eg_table_fog(draw->fog_color);
        ++v9x_hal->d3d_diagnostics.ps11_fogged;
    }
    run.state.vs_gpu = v9x_eg_cp_shader_gpu(V9X_EG_SLOT_VS_WIDE);
    run.state.vertex_cache = v9x_d3d_eg_vertex_cache();
    run.ps11.export_count = V9X_EG_WIDE_PARAMS;
    run.draw = draw;
    run.entry = entry;
    run.table = v9x_d3d_eg_table;
    run.table_dwords = V9X_TS_PS11_TABLE_DWORDS;
    run.table_rows = V9X_TS_PS11_TABLE_DWORDS / 4ul;
    run.table_extra = 0ul;
    run.floats = V9X_R3D_SHADER_FLOATS;
    V9X_TIME_END(V9X_TIME_DECODE, started);

    return v9x_d3d_eg_draw_wide(&run, vertices, triangle_count);
}

/*
 * DIRECTX 9 PIXEL SHADERS, step 4 of docs\plans\ati-terascale-dx9.md: a list
 * of triangles under a ps_1_1 to ps_3_0 (d3d_internal.h, draw_shader9),
 * translated by ts_ps20.c. As the DirectX 8 draws above, from the core's
 * 48-float vertex.
 *
 * Their programs are packed one after another in their own part of the
 * window, as they are up to 7 KB, and a 3.0 up to 64, with the vertex
 * shaders' beside them. When it or a table is full every one of them is
 * forgotten and it starts again: the CP is drained before any is written,
 * so none in use is written over.
 */
#define V9X_D3D_EG_PROGRAMS9     256ul
#define V9X_D3D_EG_PROGRAM_ALIGN 256ul
#define V9X_D3D_EG_WORDS9        16384ul

static V9X_D3D_EG_PROGRAM v9x_d3d_eg_programs9[V9X_D3D_EG_PROGRAMS9];
static DWORD v9x_d3d_eg_program9_count;
static DWORD v9x_d3d_eg_program9_last;
static DWORD v9x_d3d_eg_program9_at;    /* bytes used */
static v9x_u32 v9x_d3d_eg_words9[V9X_D3D_EG_WORDS9];
static v9x_u32 v9x_d3d_eg_table9[V9X_TS_PS30_TABLE_DWORDS];

/* A vertex shader's: the core's owner and serial name the program, and
 * desc is zero where the program has no input. */
typedef struct v9x_d3d_eg_vs {
    const void *owner;
    DWORD serial;
    struct v9x_ts_vs_desc desc;
    struct v9x_ts_vs_info info;
    DWORD constant_rows;
    DWORD gpu;
    DWORD gprs;
} V9X_D3D_EG_VS;

static V9X_D3D_EG_VS v9x_d3d_eg_vs9[V9X_D3D_EG_PROGRAMS9];
static DWORD v9x_d3d_eg_vs9_count;
static DWORD v9x_d3d_eg_vs9_last;

/* Room for words of code in the window, whichever kind it is. */
static int v9x_d3d_eg_code9_space(DWORD words, volatile DWORD **linear,
                                  DWORD *gpu)
{
    DWORD bytes = (words * 4ul + V9X_D3D_EG_PROGRAM_ALIGN - 1ul) &
                  ~(V9X_D3D_EG_PROGRAM_ALIGN - 1ul);

    if (v9x_d3d_eg_program9_count == V9X_D3D_EG_PROGRAMS9 ||
        v9x_d3d_eg_vs9_count == V9X_D3D_EG_PROGRAMS9 ||
        v9x_d3d_eg_program9_at + bytes > V9X_EG_WINDOW_PROGRAMS9_BYTES) {
        v9x_d3d_eg_program9_count = 0ul;
        v9x_d3d_eg_vs9_count = 0ul;
        v9x_d3d_eg_program9_at = 0ul;
    }
    if (!v9x_eg_cp_program9_space(v9x_d3d_eg_program9_at, bytes, linear,
                                  gpu)) {
        return 0;
    }
    v9x_d3d_eg_program9_at += bytes;
    return 1;
}

/* The program for key, found or translated; null when it does not translate
 * or the CP gave up. */
static const V9X_D3D_EG_PROGRAM *v9x_d3d_eg_program9(
    const V9X_D3D_EG_PROGRAM_KEY *key, const V9X_SM_PROGRAM *program)
{
    struct v9x_ts_ps20_desc desc;
    union {
        float f;
        v9x_u32 bits;
    } max1x;
    V9X_D3D_EG_PROGRAM *entry;
    volatile DWORD *linear;
    v9x_u32 words;
    DWORD gpu;
    DWORD index;

    if (v9x_d3d_eg_program9_last < v9x_d3d_eg_program9_count &&
        v9x_d3d_eg_program_is(&v9x_d3d_eg_programs9[v9x_d3d_eg_program9_last],
                              key)) {
        return &v9x_d3d_eg_programs9[v9x_d3d_eg_program9_last];
    }
    for (index = 0ul; index < v9x_d3d_eg_program9_count; ++index) {
        if (v9x_d3d_eg_program_is(&v9x_d3d_eg_programs9[index], key)) {
            v9x_d3d_eg_program9_last = index;
            return &v9x_d3d_eg_programs9[index];
        }
    }

    max1x.f = V9X_D3D_CAPS9_PS1X_MAX;
    desc.unbound = key->unbound;
    desc.fog = key->fog;
    desc.cube = key->cube;
    desc.projected = key->projected;
    desc.max1x = max1x.bits;
    if (v9x_ts_ps20_build(program, &desc, &v9x_d3d_eg_list) !=
            V9X_STATUS_OK ||
        v9x_eg_shader_from_ts(&v9x_d3d_eg_list, v9x_d3d_eg_words9,
                              V9X_D3D_EG_WORDS9, &words) != V9X_STATUS_OK ||
        !v9x_d3d_eg_code9_space(words, &linear, &gpu)) {
        return 0;
    }
    index = v9x_d3d_eg_program9_count;
    entry = &v9x_d3d_eg_programs9[index];
    v9x_d3d_eg_program_keep(entry, key, v9x_d3d_eg_words9, words, linear,
                            gpu);
    v9x_d3d_eg_program9_count = index + 1ul;
    v9x_d3d_eg_program9_last = index;
    return entry;
}

/*
 * The samplers program looks up, and of those the ones it declares as cubes
 * and as volumes. A 1.x program declares none: its stage N is what a lookup
 * into tN or rN names, a cube when its texture is.
 */
static void v9x_d3d_eg_samplers9(const V9X_SM_PROGRAM *program,
                                 DWORD *declared, DWORD *cubes,
                                 DWORD *volumes)
{
    DWORD index;

    *declared = 0ul;
    *cubes = 0ul;
    *volumes = 0ul;
    for (index = 0ul; index < program->count; ++index) {
        const V9X_SM_INST *inst = &program->inst[index];
        DWORD bit = 1ul << (inst->dst.index & 31u);

        if (inst->dst.index >= V9X_R3D_SHADER9_SAMPLERS) {
            continue;
        }
        if (program->major == 1ul) {
            if (v9x_ts_ps20_samples1x(inst->op)) {
                *declared |= bit;
            }
        } else if (inst->op == V9X_SM_OP_DCL &&
                   inst->dst.file == V9X_SM_FILE_SAMPLER) {
            *declared |= bit;
            if (inst->imm[2] == V9X_TS_PS20_DCL_CUBE) {
                *cubes |= bit;
            } else if (inst->imm[2] == V9X_TS_PS20_DCL_VOLUME) {
                *volumes |= bit;
            }
        }
    }
}

/* The state, pixel shader and table of a draw under shader into run, all
 * but its vertices; zero, counted, when it is refused. */
static int v9x_d3d_eg_prepare9(const V9X_R3D_DRAW *draw,
                               const V9X_R3D_SHADER9 *shader,
                               V9X_D3D_EG_RUN *run)
{
    static V9X_D3D_EG_TEXTURE texture[V9X_R3D_SHADER9_SAMPLERS];
    V9X_D3D_EG_PROGRAM_KEY key;
    V9X_SM_STAGES stages;
    DWORD declared;
    DWORD cubes;
    DWORD volumes;
    DWORD gpu_high;
    DWORD heap_gpu;
    DWORD index;
    DWORD k;
    v9x_u32 bound = 0ul;
    v9x_u32 bound_cubes = 0ul;
    v9x_u32 bound_volumes = 0ul;
    v9x_u32 reason;

    v9x_d3d_eg_samplers9(shader->program, &declared, &cubes, &volumes);
    for (index = 0ul; index < V9X_R3D_SHADER9_SAMPLERS; ++index) {
        if ((declared & (1ul << index)) != 0ul &&
            shader->texture[index].object != 0) {
            v9x_d3d_eg_resolve_texture(&shader->texture[index],
                                       &texture[index]);
            bound |= 1ul << index;
            if (texture[index].cube != 0ul) {
                bound_cubes |= 1ul << index;
            }
            if (texture[index].depth != 0ul) {
                bound_volumes |= 1ul << index;
            }
        }
    }
    if (shader->program->major == 1ul) {
        cubes = bound_cubes;
    }
    if (!v9x_eg_cp_addresses(&gpu_high, &heap_gpu)) {
        reason = V9X_D3D_EG_REFUSE_ADDRESS;
    } else if (bound_cubes != (cubes & bound) ||
               bound_volumes != (volumes & bound)) {
        /* A texture that is not what its sampler was declared. */
        reason = V9X_D3D_EG_REFUSE_TEXTURE_SHAPE;
    } else {
        reason = v9x_d3d_eg_map_shader9(draw, shader->texture, texture, bound,
                                        heap_gpu,
                                        v9x_d3d_eg_depth_bytes(draw),
                                        &run->state, &run->ps11);
        run->state.gpu_high = gpu_high;
    }
    if (reason != V9X_D3D_EG_REFUSE_NONE) {
        v9x_d3d_eg_count_refusal(draw, reason);
        return 0;
    }

    key.combine = 0ul;
    key.program = shader->program;
    key.serial = shader->serial;
    key.projected = shader->program->major == 1ul ? shader->projected : 0ul;
    key.unbound = declared & ~bound;
    key.cube = shader->program->major == 1ul ? cubes : 0ul;
    key.fog = draw->fog_enable != 0ul ? 1ul : 0ul;
    run->entry = v9x_d3d_eg_program9(&key, shader->program);
    if (run->entry == 0) {
        v9x_d3d_eg_count_refusal(draw, V9X_D3D_EG_REFUSE_PROGRAM);
        return 0;
    }

    for (index = 0ul; index < V9X_R3D_SHADER9_BUMP; ++index) {
        for (k = 0ul; k < 4ul; ++k) {
            stages.bump[index][k] = shader->bump[index][k];
        }
        stages.luminance[index][0] = shader->luminance[index][0];
        stages.luminance[index][1] = shader->luminance[index][1];
    }
    stages.projected = shader->projected;
    stages.cube = cubes;
    v9x_ts_ps20_constants(shader->program, shader->constants,
                          V9X_R3D_SHADER9_CONSTANTS, &stages,
                          shader->ints, shader->bools,
                          run->entry->constant_rows, v9x_d3d_eg_table9);
    v9x_d3d_eg_fog_floats(draw->fog_color,
                          v9x_d3d_eg_table9 +
                              v9x_ts_ps20_table_fog(shader->program));
    run->draw = draw;
    run->state.vs_gpu = v9x_eg_cp_shader_gpu(V9X_EG_SLOT_VS_WIDE9);
    run->state.vertex_cache = v9x_d3d_eg_vertex_cache();
    run->ps11.export_count = V9X_EG_WIDE9_PARAMS;
    run->table = v9x_d3d_eg_table9;
    run->table_dwords = v9x_ts_ps20_table_dwords(shader->program);
    run->table_rows = run->entry->constant_rows;
    run->table_extra = key.fog != 0ul ?
                       v9x_ts_ps20_table_fog(shader->program) : 0ul;
    run->floats = V9X_R3D_SHADER9_FLOATS;
    return 1;
}

static int v9x_d3d_eg_draw_shader9(const V9X_R3D_DRAW *draw,
                                   const V9X_R3D_SHADER9 *shader,
                                   const float *vertices,
                                   DWORD triangle_count)
{
    V9X_D3D_EG_RUN run;
    DWORD started;
    int ready;

    if (draw == 0 || shader == 0 || shader->program == 0 ||
        shader->constants == 0 || vertices == 0 || triangle_count == 0ul ||
        !v9x_d3d_eg_ready()) {
        return 0;
    }
    started = V9X_TIME_BEGIN();
    ready = v9x_d3d_eg_prepare9(draw, shader, &run);
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return ready && v9x_d3d_eg_draw_wide(&run, vertices, triangle_count);
}

/*
 * DIRECTX 9 VERTEX SHADERS, docs\plans\ati-terascale-vertex.md: a draw
 * whose vertices the card transforms (d3d_internal.h, draw_shader9_vs),
 * under the application's program or the one the core makes of the fixed
 * function, translated by ts_ps20.c (ts_vs.h).
 *
 * All a draw reads goes into the arena as one piece, so that the arena is
 * never drained part of the way: the pixel shader's table, the vertex
 * shader's, each stream, the indices, each from a 256-byte line.
 */
#define V9X_D3D_EG_VS_ALIGN(bytes) (((bytes) + 0xfful) & ~0xfful)
/* Of the arena's 2 MiB: past it the core compacts the draw or halves it. */
#define V9X_D3D_EG_VS_BYTES_MAX  0x00100000ul

static v9x_u32 v9x_d3d_eg_vs_table[V9X_TS_VS_TABLE_DWORDS];

static int v9x_d3d_eg_vs_is(const V9X_D3D_EG_VS *entry,
                            const struct v9x_d3d_vs9 *vs,
                            const struct v9x_ts_vs_desc *desc)
{
    DWORD n;

    if (entry->serial != vs->serial || entry->owner != vs->owner ||
        entry->desc.defaulted != desc->defaulted ||
        entry->desc.points != desc->points || entry->desc.fog != desc->fog) {
        return 0;
    }
    for (n = 0ul; n < V9X_TS_VS_INPUTS; ++n) {
        if (entry->desc.stream[n] != desc->stream[n] ||
            entry->desc.offset[n] != desc->offset[n] ||
            entry->desc.type[n] != desc->type[n]) {
            return 0;
        }
    }
    return 1;
}

/* vs's program, found or translated; null when it does not translate or the
 * CP gave up. */
static const V9X_D3D_EG_VS *v9x_d3d_eg_vertex_program(
    const struct v9x_d3d_vs9 *vs)
{
    static struct v9x_ts_vs_desc desc;
    V9X_D3D_EG_VS *entry;
    volatile DWORD *linear;
    v9x_u32 words;
    DWORD index;
    DWORD read;

    for (index = 0ul; index < V9X_TS_VS_INPUTS; ++index) {
        read = (vs->inputs.inputs & ~vs->inputs.defaulted) &
               (1ul << index);
        desc.stream[index] = read != 0ul ? vs->inputs.stream[index] : 0ul;
        desc.offset[index] = read != 0ul ? vs->inputs.offset[index] : 0ul;
        desc.type[index] = read != 0ul ? vs->inputs.type[index] : 0ul;
    }
    desc.defaulted = vs->inputs.defaulted;
    /* The core's points and fog modes are the translator's. */
    desc.points = vs->points;
    desc.fog = vs->fog;

    if (v9x_d3d_eg_vs9_last < v9x_d3d_eg_vs9_count &&
        v9x_d3d_eg_vs_is(&v9x_d3d_eg_vs9[v9x_d3d_eg_vs9_last], vs, &desc)) {
        return &v9x_d3d_eg_vs9[v9x_d3d_eg_vs9_last];
    }
    for (index = 0ul; index < v9x_d3d_eg_vs9_count; ++index) {
        if (v9x_d3d_eg_vs_is(&v9x_d3d_eg_vs9[index], vs, &desc)) {
            v9x_d3d_eg_vs9_last = index;
            return &v9x_d3d_eg_vs9[index];
        }
    }

    /* The entry past the last is spare: a full table is emptied as the
     * space is asked for, and the entry is filled in after that. */
    {
        static struct v9x_ts_vs_info info;
        DWORD gpu;

        if (v9x_ts_vs_build(vs->program, &desc, &info, &v9x_d3d_eg_list) !=
                V9X_STATUS_OK ||
            v9x_eg_shader_from_ts(&v9x_d3d_eg_list, v9x_d3d_eg_words9,
                                  V9X_D3D_EG_WORDS9, &words) !=
                V9X_STATUS_OK ||
            !v9x_d3d_eg_code9_space(words, &linear, &gpu)) {
            return 0;
        }
        for (index = 0ul; index < words; ++index) {
            linear[index] = v9x_d3d_eg_words9[index];
        }
        index = v9x_d3d_eg_vs9_count;
        entry = &v9x_d3d_eg_vs9[index];
        entry->owner = vs->owner;
        entry->serial = vs->serial;
        entry->desc = desc;
        entry->info = info;
        entry->gpu = gpu;
        entry->constant_rows = v9x_d3d_eg_list.constant_rows;
        entry->gprs = v9x_d3d_eg_list.gprs;
        v9x_d3d_eg_vs9_count = index + 1ul;
        v9x_d3d_eg_vs9_last = index;
    }
    return entry;
}

static v9x_u32 v9x_d3d_eg_bits(float value)
{
    union {
        float f;
        v9x_u32 u;
    } x;

    x.f = value;
    return x.u;
}

/* The program's constants into linear and, for a point or table fog, their
 * figures: the rows it reads of the table's place. */
static void v9x_d3d_eg_vertex_table(const struct v9x_d3d_vs9 *vs,
                                    const V9X_D3D_EG_VS *program,
                                    volatile DWORD *linear)
{
    DWORD n;

    v9x_ts_vs_constants(vs->program, vs->constants, V9X_TS_VS_CONSTS,
                        program->constant_rows, v9x_d3d_eg_vs_table);
    v9x_d3d_eg_arena_put(linear, v9x_d3d_eg_vs_table,
                         program->constant_rows * 16ul);
    if (program->info.constants > V9X_TS_VS_CONSTS) {
        for (n = 4ul * V9X_TS_VS_POINT; n < 4ul * V9X_TS_VS_SIZE + 4ul; ++n) {
            v9x_d3d_eg_vs_table[n] = 0ul;
        }
        for (n = 0ul; n < 5ul; ++n) {
            v9x_d3d_eg_vs_table[4ul * V9X_TS_VS_POINT + n] =
                v9x_d3d_eg_bits(vs->point_fig[n]);
        }
        for (n = 0ul; n < 2ul; ++n) {
            v9x_d3d_eg_vs_table[4ul * V9X_TS_VS_SIZE + 1ul + n] =
                v9x_d3d_eg_bits(vs->fog_fig[n]);
        }
        v9x_d3d_eg_arena_put(linear + 4ul * V9X_TS_VS_POINT,
                             v9x_d3d_eg_vs_table + 4ul * V9X_TS_VS_POINT,
                             32ul);
    }
}

/* The viewport's scales, offsets and depth range, y going down the screen,
 * and the scissor cut to its rectangle; zero when nothing is left. */
static int v9x_d3d_eg_viewport(const struct v9x_d3d_vs9 *vs,
                               struct v9x_eg_3d_state *state,
                               struct v9x_eg_3d_vertex *vertex)
{
    vertex->viewport[0] = v9x_d3d_eg_bits(vs->viewport[2] * 0.5f);
    vertex->viewport[1] = v9x_d3d_eg_bits(vs->viewport[0] +
                                          vs->viewport[2] * 0.5f);
    vertex->viewport[2] = v9x_d3d_eg_bits(-vs->viewport[3] * 0.5f);
    vertex->viewport[3] = v9x_d3d_eg_bits(vs->viewport[1] +
                                          vs->viewport[3] * 0.5f);
    vertex->viewport[4] = v9x_d3d_eg_bits(vs->viewport[5] - vs->viewport[4]);
    vertex->viewport[5] = v9x_d3d_eg_bits(vs->viewport[4]);
    vertex->z_range[0] = v9x_d3d_eg_bits(vs->viewport[4]);
    vertex->z_range[1] = v9x_d3d_eg_bits(vs->viewport[5]);

    if (state->scissor_left < vs->vport_rect[0]) {
        state->scissor_left = vs->vport_rect[0];
    }
    if (state->scissor_top < vs->vport_rect[1]) {
        state->scissor_top = vs->vport_rect[1];
    }
    if (state->scissor_right > vs->vport_rect[2]) {
        state->scissor_right = vs->vport_rect[2];
    }
    if (state->scissor_bottom > vs->vport_rect[3]) {
        state->scissor_bottom = vs->vport_rect[3];
    }
    return state->scissor_left < state->scissor_right &&
           state->scissor_top < state->scissor_bottom;
}

static int v9x_d3d_eg_draw_shader9_vs(const V9X_R3D_DRAW *draw,
                                      const V9X_R3D_SHADER9 *shader,
                                      const struct v9x_d3d_vs9 *vs)
{
    V9X_D3D_EG_RUN run;
    struct v9x_eg_3d_vertex vertex;
    const V9X_D3D_EG_VS *program;
    volatile DWORD *linear;
    DWORD at[V9X_D3D_VS9_STREAMS];
    DWORD table_bytes;
    DWORD vs_at;
    DWORD vs_bytes;
    DWORD index_at;
    DWORD total;
    DWORD gpu;
    DWORD n;
    DWORD started;

    if (draw == 0 || shader == 0 || shader->program == 0 ||
        shader->constants == 0 || vs == 0 || vs->program == 0 ||
        vs->constants == 0 || vs->vertex_count == 0ul ||
        vs->resident != 0ul || !v9x_d3d_eg_ready()) {
        return -1;
    }
    vertex.primitive =
        vs->primitive == V9X_D3DPT_TRIANGLELIST ? V9X_EG_PRIM_TRIANGLE_LIST :
        vs->primitive == V9X_D3DPT_TRIANGLESTRIP
            ? V9X_EG_PRIM_TRIANGLE_STRIP :
        vs->primitive == V9X_D3DPT_TRIANGLEFAN ? V9X_EG_PRIM_TRIANGLE_FAN :
        vs->primitive == V9X_D3DPT_LINELIST ? V9X_EG_PRIM_LINE_LIST :
        vs->primitive == V9X_D3DPT_LINESTRIP ? V9X_EG_PRIM_LINE_STRIP : 0ul;
    if (vertex.primitive == 0ul ||
        (vs->index_count != 0ul && vs->indices == 0)) {
        return -3;
    }

    started = V9X_TIME_BEGIN();
    /* The vertex shader first: finding room for the pixel shader may
     * forget both kinds, and then this one is made again. */
    program = v9x_d3d_eg_vertex_program(vs);
    if (program == 0) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return -4;
    }
    if (!v9x_d3d_eg_prepare9(draw, shader, &run)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return -5;
    }
    program = v9x_d3d_eg_vertex_program(vs);
    if (program == 0 ||
        !v9x_d3d_eg_viewport(vs, &run.state, &vertex)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        /* Nothing inside the target is drawn whole. */
        return program == 0 ? -4 : 1;
    }

    /* Where each part goes. */
    table_bytes = run.table_dwords * 4ul;
    vs_at = V9X_D3D_EG_VS_ALIGN(table_bytes);
    vs_bytes = program->info.constants * 16ul;
    total = vs_at + V9X_D3D_EG_VS_ALIGN(vs_bytes);
    for (n = 0ul; n < V9X_D3D_VS9_STREAMS; ++n) {
        at[n] = total;
        if ((program->info.streams & (1ul << n)) == 0ul) {
            continue;
        }
        if (vs->stream_data[n] == 0 || vs->stream_bytes[n] == 0ul ||
            vs->stream_stride[n] > V9X_EG_VERTEX_STRIDE_MAX) {
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return -1;
        }
        if (vs->stream_bytes[n] > V9X_D3D_EG_VS_BYTES_MAX) {
            total = V9X_D3D_EG_VS_BYTES_MAX + 1ul;
            break;
        }
        total += V9X_D3D_EG_VS_ALIGN(vs->stream_bytes[n]);
    }
    index_at = total;
    if (vs->index_count > V9X_D3D_EG_VS_BYTES_MAX / 2ul ||
        total + vs->index_count * 2ul > V9X_D3D_EG_VS_BYTES_MAX) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return V9X_D3D_FETCH_TOO_LARGE;
    }
    total += vs->index_count * 2ul;
    if (!v9x_eg_cp_vertex_space(total, &linear, &gpu)) {
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return -6;
    }

    v9x_d3d_eg_table_put(linear, run.table, run.table_rows, run.table_extra);
    v9x_d3d_eg_vertex_table(vs, program, linear + vs_at / 4ul);
    run.ps11.constants_gpu = gpu;
    run.ps11.constants_bytes = table_bytes;
    vertex.constants_gpu = gpu + vs_at;
    vertex.constants_bytes = vs_bytes;
    vertex.buffers = program->info.streams;
    for (n = 0ul; n < V9X_D3D_VS9_STREAMS; ++n) {
        if ((vertex.buffers & (1ul << n)) == 0ul) {
            continue;
        }
        v9x_d3d_eg_arena_put(linear + at[n] / 4ul, vs->stream_data[n],
                             vs->stream_bytes[n]);
        vertex.buffer[n].gpu = gpu + at[n];
        vertex.buffer[n].stride = vs->stream_stride[n];
        vertex.buffer[n].bytes = (vs->stream_bytes[n] + 3ul) & ~3ul;
    }
    /* The constants again, as a stream that starts before them. */
    if (program->info.relative != 0ul) {
        vertex.buffers |= 1ul << V9X_TS_VS_CONST_BUFFER;
        vertex.buffer[V9X_TS_VS_CONST_BUFFER].gpu =
            vertex.constants_gpu - V9X_TS_VS_A0_BYTES;
        vertex.buffer[V9X_TS_VS_CONST_BUFFER].stride = 16ul;
        vertex.buffer[V9X_TS_VS_CONST_BUFFER].bytes =
            V9X_TS_VS_A0_BYTES + V9X_TS_VS_CONSTS * 16ul;
    }
    vertex.indexed = vs->index_count != 0ul ? 1ul : 0ul;
    vertex.index_gpu = gpu + index_at;
    vertex.count = vertex.indexed != 0ul ? vs->index_count
                                         : vs->vertex_count;
    if (vertex.indexed != 0ul) {
        v9x_d3d_eg_arena_put(linear + index_at / 4ul, vs->indices,
                             vs->index_count * 2ul);
    }
    vertex.z_clip = vs->z_clip;
    vertex.planes = vs->planes;
    for (n = 0ul; n < vs->planes * 4ul; ++n) {
        vertex.plane[n / 4ul][n % 4ul] =
            v9x_d3d_eg_bits(vs->plane[n / 4ul][n % 4ul]);
    }
    vertex.cull = vs->cull;
    vertex.flat = draw->shade_mode == V9X_R3D_SHADE_FLAT ? 1ul : 0ul;
    run.state.own_vertices = 1ul;
    run.state.vs_gpu = program->gpu;
    run.state.vs_gprs = program->gprs;
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return v9x_d3d_eg_send_program(draw, &run.state, &run.ps11, &vertex,
                                   run.entry, 0ul);
}

/* The lit PS of the draw in hand (eg_shader.h, v9x_eg_shader_d3d_ps_lit),
 * and on Trinity the Evergreen one it is relocated from. */
static v9x_u32 v9x_d3d_eg_lit_ps[V9X_EG_SHADER_DWORDS_MAX];
static v9x_u32 v9x_d3d_eg_lit_ps_eg[V9X_EG_SHADER_DWORDS_MAX];

/*
 * A run of triangles, in batches of at most V9X_D3D_EG_CHUNK_TRIANGLES:
 * each batch's vertices copied into the CP's arena as they are, then the
 * default state, the batch's state and the draw, flushed as a group. A lit
 * draw's PS goes into the arena ahead of each batch's vertices: it holds
 * the fog colour, and the arena is the only space that is not reused
 * before the GPU has read it.
 */
static int v9x_d3d_eg_draw(const V9X_R3D_DRAW *draw,
                           const V9X_R3D_VERTEX *vertices,
                           DWORD triangle_count)
{
    struct v9x_eg_3d_state state;
    struct v9x_eg_pm4 stream;
    V9X_D3D_EG_LIT lit;
    volatile DWORD *linear;
    const DWORD *words;
    DWORD gpu;
    DWORD chunk;
    DWORD dwords;
    DWORD index;
    DWORD started;
    DWORD ps_dwords = 0ul;
    v9x_u32 vs_slot;
    v9x_u32 ps_slot;
    v9x_u32 reason;

    if (draw == 0 || vertices == 0 || triangle_count == 0ul ||
        !v9x_d3d_eg_ready()) {
        return 0;
    }
    if (draw->texcoords1 != 0 && !v9x_d3d_eg_trinity()) {
        return v9x_d3d_eg_draw_two(draw, vertices, triangle_count);
    }
    started = V9X_TIME_BEGIN();
    reason = v9x_d3d_eg_map(draw, &state, &vs_slot, &ps_slot, &lit);
    if (reason != V9X_D3D_EG_REFUSE_NONE) {
        v9x_d3d_eg_count_refusal(draw, reason);
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    state.vs_gpu = v9x_eg_cp_shader_gpu(vs_slot);
    if (ps_slot == V9X_D3D_EG_PS_LIT && v9x_d3d_eg_trinity()) {
        ps_dwords = v9x_cm_shader_from_eg(
            v9x_d3d_eg_lit_ps_eg,
            v9x_eg_shader_d3d_ps_built(&lit, v9x_d3d_eg_lit_ps_eg),
            v9x_d3d_eg_lit_ps);
        if (ps_dwords == 0ul) {
            v9x_d3d_eg_count_refusal(draw, V9X_D3D_EG_REFUSE_STATE);
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
    } else if (ps_slot == V9X_D3D_EG_PS_LIT) {
        ps_dwords = v9x_eg_shader_d3d_ps_built(&lit, v9x_d3d_eg_lit_ps);
    } else {
        state.ps_gpu = v9x_eg_cp_shader_gpu(ps_slot);
    }
    state.vertex_stride = V9X_EG_D3D_STRIDE;
    state.vertex_cache = v9x_d3d_eg_vertex_cache();

    while (triangle_count != 0ul) {
        if (ps_dwords != 0ul) {
            if (!v9x_eg_cp_vertex_space(ps_dwords * 4ul, &linear, &gpu)) {
                V9X_TIME_END(V9X_TIME_DECODE, started);
                return 0;
            }
            for (index = 0ul; index < ps_dwords; ++index) {
                linear[index] = v9x_d3d_eg_lit_ps[index];
            }
            state.ps_gpu = gpu;
        }
        chunk = triangle_count > V9X_D3D_EG_CHUNK_TRIANGLES ?
                V9X_D3D_EG_CHUNK_TRIANGLES : triangle_count;
        dwords = chunk * 3ul * V9X_D3D_EG_VERTEX_DWORDS;
        if (!v9x_eg_cp_vertex_space(dwords * 4ul, &linear, &gpu)) {
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        words = (const DWORD *)vertices;
        for (index = 0ul; index < dwords; ++index) {
            linear[index] = words[index];
        }
        state.vertex_gpu = gpu;
        state.vertex_bytes = dwords * 4ul;

        v9x_eg_pm4_begin(&stream, v9x_d3d_eg_stream,
                         V9X_D3D_EG_STREAM_DWORDS);
        stream.shadow = v9x_eg_cp_shadow_attach();
        if (v9x_d3d_eg_trinity()) {
            v9x_cm_3d_default_state(&stream);
            v9x_cm_3d_coher_cntl2(&stream);
        } else {
            v9x_eg_3d_default_state(&stream, v9x_d3d_eg_chip());
        }
        if (v9x_eg_3d_build_state(&state, &stream) != V9X_STATUS_OK) {
            /* The target the builder would not take, in the trace's
             * DrawsTargetLast, DrawsPitchLast and DrawsExtentLast. */
            v9x_hal->d3d_diagnostics.draws_target_last = state.target_gpu;
            v9x_hal->d3d_diagnostics.draws_pitch_last = state.target_pitch;
            v9x_hal->d3d_diagnostics.draws_extent_last =
                state.scissor_right | (state.target_height << 16);
            v9x_d3d_eg_count_refusal(draw, V9X_D3D_EG_REFUSE_STATE);
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        /* No cache flush of its own: batches are flushed as a group
         * (eg_cp.c), and a texture drawn into since the group's last flush
         * is flushed to memory before this batch samples it. */
        v9x_eg_3d_draw(&stream, chunk * 3ul);
        v9x_eg_pm4_pad(&stream);
        if (stream.overflow != 0ul) {
            v9x_d3d_eg_count_refusal(draw, V9X_D3D_EG_REFUSE_OVERFLOW);
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        V9X_TIME_END(V9X_TIME_DECODE, started);
        if (!v9x_eg_cp_before_read(state.has_texture != 0ul ?
                                   state.texture_gpu : 0ul) ||
            !v9x_eg_cp_submit_open(stream.dwords, stream.count,
                                   state.target_gpu,
                                   state.has_depth != 0ul ? state.depth_gpu
                                                          : 0ul)) {
            return 0;
        }
        v9x_present_note_submission();
        started = V9X_TIME_BEGIN();
        vertices += chunk * 3ul;
        triangle_count -= chunk;
    }
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return 1;
}

/*
 * A rectangle of a Z16 or Z24 at value, drawn on the CP (d3d_eg_map.h,
 * v9x_d3d_eg_depth_fill_draw): eng_eg.c's fill hands over every depth fill
 * short of the whole surface, which its DMA engine cannot write tiled, and
 * every fill of a D24S8, whose value is the stencil and the depth below it,
 * or with a mask one of them alone.
 * The CP's batch waits for queued DMA work itself (eg_cp.c).
 */
int v9x_d3d_eg_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                          DWORD value, DWORD mask, int wait)
{
    V9X_R3D_DRAW draw;
    V9X_R3D_VERTEX vertices[6];
    DWORD offset;
    int stencil;

    /* v9x_d3d_eg_depth_fill_draw refuses a cell that is not 2 or 4 bytes. */
    (void)wait;
    if (surface == 0 || rect == 0 || surface->lpGbl == 0 ||
        surface->lpGbl->lPitch <= 0l || !v9x_d3d_eg_ready() ||
        rect[0] < 0l || rect[1] < 0l) {
        return V9X_BLT_DECLINED;
    }
    stencil = v9x_d3d_depth_has_stencil(surface);
    if (mask != 0ul && (!stencil || (mask != V9X_BLT_MASK_DEPTH24 &&
                                     mask != V9X_BLT_MASK_STENCIL8))) {
        return V9X_BLT_DECLINED;
    }
    offset = v9x_surface_offset(surface);
    if (offset == 0xfffffffful ||
        !v9x_d3d_eg_depth_fill_draw(offset, (DWORD)surface->lpGbl->lPitch,
                                    (DWORD)surface->lpGbl->wWidth,
                                    (DWORD)surface->lpGbl->wHeight,
                                    v9x_d3d_depth_bytes_per_pixel(surface),
                                    (DWORD)rect[0], (DWORD)rect[1],
                                    (DWORD)rect[2], (DWORD)rect[3], value,
                                    surface, &draw, vertices)) {
        return V9X_BLT_DECLINED;
    }
    if (stencil) {
        v9x_d3d_eg_stencil_fill(&draw, value,
                                mask != V9X_BLT_MASK_STENCIL8 ? 1ul : 0ul,
                                mask != V9X_BLT_MASK_DEPTH24 ? 1ul : 0ul);
    }
    return v9x_d3d_eg_draw(&draw, vertices, 2ul) ? V9X_BLT_DONE
                                                  : V9X_BLT_DECLINED;
}

/* A surface's volume depth, ddsCapsEx.dwCaps4 in its
 * DDRAWI_DDRAWSURFACE_MORE; 0 when unreadable. */
static DWORD v9x_d3d_eg_volume_depth(const V9X_DD_SURFACE_LCL *surface)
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
 * A video-memory volume, placed whole in v9x_eg_3d_volume_layout's order,
 * as GCN's (d3d_vi.c, v9x_d3d_vi_create_volume): the runtime hands the
 * chain as one list, level 0 first, each level its width and height with
 * its slices in dwCaps4. A level's lSlicePitch (dwBlockSizeY) is set to a
 * slice's bytes, which the core's VOLUMEBLT copies by. Declined, for
 * DirectDraw to place, when the levels are not such a chain or no slot is
 * free; it is then refused at the draw.
 */
static DWORD v9x_d3d_eg_create_volume(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    v9x_u32 offsets[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 slices[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 pitches[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 total;
    V9X_D3D_EG_VOLUME *slot = 0;
    DWORD w = (DWORD)list[0]->lpGbl->wWidth;
    DWORD h = (DWORD)list[0]->lpGbl->wHeight;
    DWORD d = v9x_d3d_eg_volume_depth(list[0]);
    DWORD depth = d;
    DWORD levels = data->dwSCnt;
    DWORD bytes = 0ul;
    DWORD has_alpha = 0ul;
    DWORD snorm = 0ul;
    DWORD format;
    DWORD index;
    DWORD base;

    format = v9x_d3d_eg_format_of(list[0], &bytes, &has_alpha, &snorm);
    if (format == V9X_D3D_EG_TEXTURE_UNKNOWN ||
        w > V9X_D3D_EG_VOLUME_EXTENT || h > V9X_D3D_EG_VOLUME_EXTENT ||
        d > V9X_D3D_EG_VOLUME_EXTENT || levels > V9X_D3D_EG_LEVELS_MAX ||
        !v9x_eg_3d_volume_layout(format, w, h, d, levels, offsets, slices,
                                 pitches, &total)) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (index = 0ul; index < levels; ++index) {
        const V9X_DD_SURFACE_LCL *member = list[index];

        if (member == 0 || member->lpGbl == 0 ||
            (member->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
            (DWORD)member->lpGbl->wWidth != w ||
            (DWORD)member->lpGbl->wHeight != h ||
            v9x_d3d_eg_volume_depth(member) != d) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        pitches[index] = v9x_d3d_eg_row_bytes(format, bytes, pitches[index]);
        w = w > 1ul ? w >> 1 : 1ul;
        h = h > 1ul ? h >> 1 : 1ul;
        d = d > 1ul ? d >> 1 : 1ul;
    }
    for (index = 0ul; index < V9X_D3D_EG_VOLUMES; ++index) {
        if (v9x_d3d_eg_volumes[index].base == 0ul) {
            slot = &v9x_d3d_eg_volumes[index];
            break;
        }
    }
    if (slot == 0 ||
        v9x_d3d_place_chain(data, V9X_D3D_EG_SURFACE_ALIGN, total, offsets,
                            pitches, &base) != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (index = 0ul; index < levels; ++index) {
        list[index]->lpGbl->dwBlockSizeY = slices[index];
    }
    slot->base = base;
    slot->depth = depth;
    slot->levels = levels;
    slot->mip_offset = levels > 1ul ? base + offsets[1] : base;
    ++v9x_hal->d3d_diagnostics.texture_placed;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * A video-memory cube, placed whole in v9x_eg_3d_cube_layout's order: six
 * square faces of equal levels, +X's top first, and a free slot to
 * remember it by. Declined, for DirectDraw to place, when any of that does
 * not hold.
 */
static DWORD v9x_d3d_eg_create_cube(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    v9x_u32 level_offsets[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 level_pitches[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 slices[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 offsets[V9X_EG_CUBE_FACES * V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 pitches[V9X_EG_CUBE_FACES * V9X_D3D_EG_LEVELS_MAX];
    DWORD seen[V9X_EG_CUBE_FACES];
    V9X_D3D_EG_CUBE *slot = 0;
    v9x_u32 total;
    DWORD side = (DWORD)list[0]->lpGbl->wWidth;
    DWORD levels = data->dwSCnt / V9X_EG_CUBE_FACES;
    DWORD bytes = 0ul;
    DWORD has_alpha = 0ul;
    DWORD snorm = 0ul;
    DWORD format;
    DWORD index;
    DWORD face;
    DWORD level;
    DWORD base;

    format = v9x_d3d_eg_format_of(list[0], &bytes, &has_alpha, &snorm);
    if (format == V9X_D3D_EG_TEXTURE_UNKNOWN ||
        data->dwSCnt % V9X_EG_CUBE_FACES != 0ul || levels == 0ul ||
        levels > V9X_D3D_EG_LEVELS_MAX ||
        side > v9x_d3d_eg_own_limits()->texture_size_max ||
        !v9x_eg_3d_cube_layout(format, side, levels, level_offsets, slices,
                               level_pitches, &total)) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (index = 0ul; index < V9X_D3D_EG_CUBES; ++index) {
        if (v9x_d3d_eg_cubes[index].base == 0ul) {
            slot = &v9x_d3d_eg_cubes[index];
            break;
        }
    }
    if (slot == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }

    /* Each surface's face from its DDSCAPS2 and level from its edge, each
     * pair once; +X's top must lead the list, the block's first byte. */
    for (face = 0ul; face < V9X_EG_CUBE_FACES; ++face) {
        seen[face] = 0ul;
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        const V9X_DD_SURFACE_LCL *surface = list[index];
        DWORD edge;

        if (surface == 0 || surface->lpGbl == 0 ||
            (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        face = v9x_d3d_eg_cube_face(v9x_d3d_eg_caps2(surface));
        edge = (DWORD)surface->lpGbl->wWidth;
        for (level = 0ul; level < levels; ++level) {
            if (edge == ((side >> level) != 0ul ? side >> level : 1ul)) {
                break;
            }
        }
        if (face >= V9X_EG_CUBE_FACES || level == levels ||
            (DWORD)surface->lpGbl->wHeight != edge ||
            (seen[face] & (1ul << level)) != 0ul ||
            (index == 0ul && (face != 0ul || level != 0ul))) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        seen[face] |= 1ul << level;
        offsets[index] = level_offsets[level] + face * slices[level];
        pitches[index] = v9x_d3d_eg_row_bytes(format, bytes,
                                              level_pitches[level]);
    }
    if (v9x_d3d_place_chain(data, V9X_D3D_EG_SURFACE_ALIGN, total, offsets,
                            pitches, &base) != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    slot->base = base;
    slot->levels = levels;
    slot->mip_offset = levels > 1ul ? base + level_offsets[1] : base;
    ++v9x_hal->d3d_diagnostics.texture_placed;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * Placement. An offscreen render target gets its pitch rounded to 8
 * pixels and 32 bytes, 256-aligned. A Z buffer gets its pitch rounded to 32
 * bytes, the bind alignment and whole 8-pixel tiles, and its rows to 8, the
 * DB's 1D tile, 256-aligned. A video-memory
 * texture of a format this engine samples gets each level in a block of
 * its own, 256-aligned, its rows whole multiples of 64 bytes, which the
 * sampler needs (eg_3d.h, v9x_eg_3d_texture_pitch): V9XDDP's 16x16 1555
 * TexPhase texture at 32 bytes a row read every odd row wrong. A DXT level
 * is whole tiles both ways, which DirectDraw cannot size.
 */
static DWORD v9x_d3d_eg_create_surface(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list;
    V9X_DD_SURFACE_LCL *surface;
    v9x_u32 pitches[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 rows[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 offsets[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 total = 0ul;
    DWORD base = 0ul;
    DWORD bytes = 0ul;
    DWORD has_alpha = 0ul;
    DWORD snorm = 0ul;
    DWORD format = V9X_D3D_EG_TEXTURE_UNKNOWN;
    DWORD width;
    DWORD height;
    DWORD level;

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
    if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul &&
        (v9x_d3d_eg_caps2(surface) & V9X_DDSCAPS2_CUBEMAP) != 0ul) {
        return v9x_d3d_eg_create_cube(data);
    }
    if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul &&
        (v9x_d3d_eg_caps2(surface) & V9X_DDSCAPS2_VOLUME) != 0ul) {
        return v9x_d3d_eg_create_volume(data);
    }
    if (data->dwSCnt > V9X_D3D_EG_LEVELS_MAX) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }

    if ((surface->ddsCaps & V9X_DDSCAPS_3DDEVICE) != 0ul &&
        (surface->ddsCaps & (V9X_DDSCAPS_PRIMARYSURFACE |
                             V9X_DDSCAPS_FLIP)) == 0ul) {
        /* An offscreen render target alone: its pitch whole 8-pixel
         * tiles and its base on 256 bytes, which CB_COLOR0_PITCH and
         * _BASE need and DirectDraw's 8-byte placement does not give.
         * V9XD32's T4 target was refused for it once the textures before
         * it were placed (boot 18). A flip chain's back buffers come with
         * the primary, which this does not place; the heap puts them
         * after it, on whole screens. */
        if (data->dwSCnt != 1ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        bytes = (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul ?
                surface->lpGbl->ddpfSurface.dwRGBBitCount / 8ul :
                v9x_hal->info.vmiData.ddpfDisplay.dwRGBBitCount / 8ul;
        if (bytes != 2ul && bytes != 4ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        /* Whole 8-pixel tiles, and the row whole target_pitch_align
         * bytes, which the core's target check asks: at 16 bpp, 8
         * pixels are only 16 bytes. A 360-pixel 16 bpp OpenGL back
         * buffer at 720 bytes was refused at every clear and draw on
         * Trinity, which then read white (2026-11-08). */
        pitches[0] = ((width + 7ul) & ~7ul) * bytes;
        pitches[0] = (pitches[0] + v9x_d3d_eg_limits.target_pitch_align -
                      1ul) & ~(v9x_d3d_eg_limits.target_pitch_align - 1ul);
        rows[0] = height;
    } else if ((surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        bytes = v9x_d3d_depth_bytes_per_pixel(surface);
        if (data->dwSCnt != 1ul || (bytes != 2ul && bytes != 4ul)) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        pitches[0] = (width * bytes + V9X_D3D_EG_DEPTH_ROW_ALIGN - 1ul) &
                     ~(V9X_D3D_EG_DEPTH_ROW_ALIGN - 1ul);
        rows[0] = (height + V9X_D3D_EG_DEPTH_TILE_ROWS - 1ul) &
                  ~(V9X_D3D_EG_DEPTH_TILE_ROWS - 1ul);
        /* A D24S8: its stencil plane after the depth (d3d_eg_map.h). */
        if (v9x_d3d_depth_has_stencil(surface)) {
            pitches[0] = (pitches[0] + V9X_D3D_EG_STENCIL_ROW_ALIGN - 1ul) &
                         ~(V9X_D3D_EG_STENCIL_ROW_ALIGN - 1ul);
            offsets[0] = 0ul;
            total = V9X_D3D_EG_STENCIL_OFFSET(pitches[0], rows[0]) +
                    (pitches[0] / bytes) * rows[0];
            if (v9x_d3d_place_chain(data, V9X_D3D_EG_SURFACE_ALIGN, total,
                                    offsets, pitches, &base) != 0ul) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            ++v9x_hal->d3d_diagnostics.texture_placed;
            data->ddRVal = V9X_DD_OK;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
    } else {
        format = v9x_d3d_eg_format_of(surface, &bytes, &has_alpha,
                                         &snorm);
        if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
            width > v9x_d3d_eg_own_limits()->texture_size_max ||
            height > v9x_d3d_eg_own_limits()->texture_size_max ||
            format == V9X_D3D_EG_TEXTURE_UNKNOWN) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        for (level = 0ul; level < data->dwSCnt; ++level) {
            const V9X_DD_SURFACE_LCL *member = list[level];

            if (level != 0ul) {
                width = width > 1ul ? width >> 1 : 1ul;
                height = height > 1ul ? height >> 1 : 1ul;
            }
            if (member == 0 || member->lpGbl == 0 ||
                (member->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
                (DWORD)member->lpGbl->wWidth != width ||
                (DWORD)member->lpGbl->wHeight != height) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            pitches[level] = v9x_d3d_eg_row_bytes(
                format, bytes, v9x_eg_3d_texture_pitch(format, width));
            rows[level] = V9X_EG_FORMAT_IS_BC(format) ?
                          v9x_eg_3d_texture_pitch(format, height) / 4ul :
                          height;
        }
        /* A chain in one block, where the sampler finds its levels from
         * the base and MIP_ADDRESS (eg_3d.h, v9x_eg_3d_mip_layout). */
        if (data->dwSCnt > 1ul) {
            if (!v9x_eg_3d_mip_layout(format,
                                      (DWORD)surface->lpGbl->wWidth,
                                      (DWORD)surface->lpGbl->wHeight,
                                      data->dwSCnt, offsets, pitches,
                                      &total)) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            for (level = 0ul; level < data->dwSCnt; ++level) {
                pitches[level] = v9x_d3d_eg_row_bytes(format, bytes,
                                                      pitches[level]);
            }
            if (v9x_d3d_place_chain(data, V9X_D3D_EG_SURFACE_ALIGN, total,
                                    offsets, pitches, &base) != 0ul) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            ++v9x_hal->d3d_diagnostics.texture_placed;
            data->ddRVal = V9X_DD_OK;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        /* A DirectX 9 lightweight chain (the note above v9x_d3d_eg_chains).
         * Not DXT, whose levels are tiles that TEXBLT's row copy would
         * scramble: that is placed as its top alone, as is a chain that
         * does not fit. One with no slot to be remembered in keeps its
         * room and samples its top. */
        level = v9x_d3d_eg_lightweight_levels(surface, width, height);
        if (level > 1ul && !V9X_EG_FORMAT_IS_BC(format) &&
            v9x_eg_3d_mip_layout(format, width, height, level, offsets,
                                 pitches, &total)) {
            DWORD levels = level;

            for (level = 0ul; level < levels; ++level) {
                pitches[level] = v9x_d3d_eg_row_bytes(format, bytes,
                                                      pitches[level]);
            }
            if (v9x_d3d_place_chain(data, V9X_D3D_EG_SURFACE_ALIGN, total,
                                    offsets, pitches, &base) == 0ul) {
                V9X_D3D_EG_CHAIN *slot = v9x_d3d_eg_chain_slot(base, 0ul);

                if (slot != 0) {
                    slot->base = base;
                    slot->levels = levels;
                    slot->mip_offset = base + offsets[1];
                }
                ++v9x_hal->d3d_diagnostics.texture_placed;
                data->ddRVal = V9X_DD_OK;
                return V9X_DDHAL_DRIVER_HANDLED;
            }
            /* The top alone, at the row a single level takes. */
            pitches[0] = v9x_d3d_eg_row_bytes(
                format, bytes, v9x_eg_3d_texture_pitch(format, width));
        }
    }
    if (v9x_d3d_place_each(data, V9X_D3D_EG_SURFACE_ALIGN, pitches,
                           rows) != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    ++v9x_hal->d3d_diagnostics.texture_placed;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * DXT levels and the CPU, as GCN's (d3d_vi.c). Whatever writes a DXT
 * surface - the Direct3D 8 runtime uploading a managed texture, or
 * DirectDraw's own Blt - writes its rows of blocks back to back from the
 * address Lock hands out, while the engine keeps the level in tiles
 * (v9x_eg_3d_bc_block_offset). So Lock points the level, for the lock's
 * length, at a packed copy in the locking process's memory, filled from the
 * tiles; Unlock writes it back and points the level at its tiles again.
 * Locks come and go under the Win16 lock, a few at a time. HAL statics are
 * shared by every process; the copy is the locking process's own.
 */
#define V9X_D3D_EG_BC_LOCKS 8ul

typedef struct v9x_d3d_eg_bc_lock {
    const V9X_DD_SURFACE_LCL *surface;  /* null: the slot is free */
    DWORD process;
    DWORD tiled;
    DWORD *linear;
} V9X_D3D_EG_BC_LOCK;

static V9X_D3D_EG_BC_LOCK v9x_d3d_eg_bc_locks[V9X_D3D_EG_BC_LOCKS];

/* The slot surface is locked in, or null; for null, a free slot. */
static V9X_D3D_EG_BC_LOCK *v9x_d3d_eg_bc_slot(
    const V9X_DD_SURFACE_LCL *surface)
{
    DWORD n;

    for (n = 0ul; n < V9X_D3D_EG_BC_LOCKS; ++n) {
        if (v9x_d3d_eg_bc_locks[n].surface == surface) {
            return &v9x_d3d_eg_bc_locks[n];
        }
    }
    return 0;
}

/* An engine-placed DXT level: its blocks across and down, a block's bytes
 * and its pitch in blocks; 0 for any other surface. */
static int v9x_d3d_eg_bc_level(const V9X_DD_SURFACE_LCL *surface,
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
    format = v9x_d3d_eg_format_of(surface, block, &has_alpha, &snorm);
    if (!V9X_EG_FORMAT_IS_BC(format)) {
        return 0;
    }
    *across = ((DWORD)surface->lpGbl->wWidth + 3ul) / 4ul;
    *down = ((DWORD)surface->lpGbl->wHeight + 3ul) / 4ul;
    *pitch_blocks = (DWORD)surface->lpGbl->lPitch / *block;
    return *across != 0ul && *down != 0ul && *across <= *pitch_blocks &&
           (*pitch_blocks % V9X_EG_BC_TILE_BLOCKS) == 0ul;
}

static void v9x_d3d_eg_lock_surface(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_EG_BC_LOCK *slot;
    DWORD across;
    DWORD down;
    DWORD block;
    DWORD pitch_blocks;

    /* A level locked already points at its copy. */
    if (!v9x_d3d_eg_bc_level(surface, &across, &down, &block,
                             &pitch_blocks) ||
        v9x_d3d_eg_bc_slot(surface) != 0) {
        return;
    }
    slot = v9x_d3d_eg_bc_slot(0);
    if (slot == 0) {
        return;
    }
    slot->linear = (DWORD *)VirtualAlloc(0, across * down * block,
                                         MEM_COMMIT | MEM_RESERVE,
                                         PAGE_READWRITE);
    if (slot->linear == 0) {
        return;
    }
    v9x_eg_3d_bc_copy((v9x_u32 *)surface->lpGbl->fpVidMem,
                      (v9x_u32 *)slot->linear, across * block, block,
                      pitch_blocks, 0ul, 0ul, across, down, 0ul);
    slot->surface = surface;
    slot->process = GetCurrentProcessId();
    slot->tiled = surface->lpGbl->fpVidMem;
    surface->lpGbl->fpVidMem = (DWORD)slot->linear;
}

/* Points a locked DXT level back at its tiles, its copy written into them
 * when write_back. */
static void v9x_d3d_eg_bc_unlock(const V9X_DD_SURFACE_LCL *surface,
                                 int write_back)
{
    V9X_D3D_EG_BC_LOCK *slot;
    DWORD across;
    DWORD down;
    DWORD block;
    DWORD pitch_blocks;

    if (surface == 0 || surface->lpGbl == 0) {
        return;
    }
    slot = v9x_d3d_eg_bc_slot(surface);
    if (slot == 0) {
        return;
    }
    surface->lpGbl->fpVidMem = slot->tiled;
    /* The copy lives in the process that locked; from another one only
     * the address can be put back. */
    if (slot->process == GetCurrentProcessId()) {
        if (write_back &&
            v9x_d3d_eg_bc_level(surface, &across, &down, &block,
                                &pitch_blocks)) {
            v9x_eg_3d_bc_copy((v9x_u32 *)slot->tiled,
                              (v9x_u32 *)slot->linear, across * block, block,
                              pitch_blocks, 0ul, 0ul, across, down, 1ul);
        }
        (void)VirtualFree(slot->linear, 0ul, MEM_RELEASE);
    }
    slot->surface = 0;
    slot->linear = 0;
}

static void v9x_d3d_eg_unlock_surface(const V9X_DD_SURFACE_LCL *surface)
{
    v9x_d3d_eg_bc_unlock(surface, 1);
}

/*
 * The core's TEXBLT into an engine-placed DXT level, its blocks handed over
 * as rows: each goes to its tile. A level locked at the time points at its
 * copy, where rows are right, so it is left to the core.
 */
static int v9x_d3d_eg_texture_write_cells(const V9X_DD_SURFACE_LCL *surface,
                                          DWORD x, DWORD y, const BYTE *from,
                                          LONG from_pitch, DWORD cell_bytes,
                                          DWORD across, DWORD down)
{
    DWORD level_across;
    DWORD level_down;
    DWORD block;
    DWORD pitch_blocks;

    if (from == 0 || from_pitch <= 0l ||
        !v9x_d3d_eg_bc_level(surface, &level_across, &level_down, &block,
                             &pitch_blocks) ||
        block != cell_bytes || x + across > level_across ||
        y + down > level_down || v9x_d3d_eg_bc_slot(surface) != 0) {
        return 0;
    }
    v9x_eg_3d_bc_copy((v9x_u32 *)surface->lpGbl->fpVidMem, (v9x_u32 *)from,
                      (v9x_u32)from_pitch, block, pitch_blocks, x, y, across,
                      down, 1ul);
    return 1;
}

static void v9x_d3d_eg_destroy_surface(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    const V9X_DD_SURFACE_LCL *surface =
        data != 0 ? (const V9X_DD_SURFACE_LCL *)data->lpDDSurface : 0;
    V9X_D3D_EG_CUBE *cube;
    V9X_D3D_EG_VOLUME *volume;
    V9X_D3D_EG_CHAIN *chain;
    DWORD offset;

    /* Destroyed while locked: a DXT level is pointed back at its tiles
     * first, so the release below finds the block it placed. */
    v9x_d3d_eg_bc_unlock(surface, 0);
    /* A cube's +X top frees the block; forget the cube that started there,
     * by the offset it had before the release. */
    offset = surface != 0 && surface->lpGbl != 0 ? v9x_surface_offset(surface)
                                                 : 0xfffffffful;
    if (v9x_d3d_place_release(data, V9X_D3D_EG_SURFACE_ALIGN)) {
        cube = v9x_d3d_eg_cube_at(offset);
        if (cube != 0) {
            cube->base = 0ul;
        }
        volume = v9x_d3d_eg_volume_at(offset);
        if (volume != 0) {
            volume->base = 0ul;
        }
        chain = v9x_d3d_eg_chain_at(offset);
        if (chain != 0) {
            chain->base = 0ul;
        }
    }
}

/*
 * Level `level` of a lightweight chain placed here with surface as its top
 * (the note above v9x_d3d_eg_chains), for the core's TEXBLT: its address,
 * pitch in bytes and edges. Zero for any other surface, for level 0 and for
 * a level past the chain.
 */
static int v9x_d3d_eg_texture_level(const V9X_DD_SURFACE_LCL *surface,
                                    DWORD level, DWORD *memory, LONG *pitch,
                                    DWORD *width, DWORD *height)
{
    v9x_u32 offsets[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 pitches[V9X_D3D_EG_LEVELS_MAX];
    v9x_u32 total;
    const V9X_D3D_EG_CHAIN *chain;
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
    chain = v9x_d3d_eg_chain_at(v9x_surface_offset(surface));
    if (chain == 0 || level >= chain->levels) {
        return 0;
    }
    format = v9x_d3d_eg_format_of(surface, &bytes, &has_alpha, &snorm);
    w = (DWORD)surface->lpGbl->wWidth;
    h = (DWORD)surface->lpGbl->wHeight;
    if (format == V9X_D3D_EG_TEXTURE_UNKNOWN || V9X_EG_FORMAT_IS_BC(format) ||
        !v9x_eg_3d_mip_layout(format, w, h, chain->levels, offsets, pitches,
                              &total)) {
        return 0;
    }
    *memory = surface->lpGbl->fpVidMem + offsets[level];
    *pitch = (LONG)v9x_d3d_eg_row_bytes(format, bytes, pitches[level]);
    *width = (w >> level) != 0ul ? w >> level : 1ul;
    *height = (h >> level) != 0ul ? h >> level : 1ul;
    return 1;
}

/* Positional: V9X_D3D_ENGINE_OPS is append-only (d3d_internal.h). */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_eg = {
    &v9x_d3d_eg_limits,
    v9x_d3d_eg_texture_format,
    v9x_d3d_eg_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_eg_ready,
    v9x_d3d_eg_create_surface,
    v9x_d3d_eg_destroy_surface,
    v9x_d3d_eg_draw,
    v9x_d3d_eg_accepts,
    0,                                  /* draw_indexed */
    0,                                  /* draw_tnl */
    0,                                  /* tnl_available */
    v9x_d3d_eg_lock_surface,            /* DXT levels, tiled */
    v9x_d3d_eg_unlock_surface,
    v9x_d3d_eg_draw_shader,
    0,                                  /* surface_written */
    1ul,                                /* ddi9: step 1 of docs\plans\
                                         * ati-terascale-dx9.md */
    v9x_d3d_eg_draw_shader9,
    v9x_d3d_eg_texture_level,           /* texture_level: DDI 9's chains */
    v9x_d3d_eg_texture_write_cells,
    0,                                  /* volume_slice */
    0,                                  /* cpu_access */
    0,                                  /* draw_shader9_fetch */
    v9x_d3d_eg_draw_shader9_vs          /* docs\plans\
                                         * ati-terascale-vertex.md */
};

/* Trinity's: one texture stage. */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_eg_trinity = {
    &v9x_d3d_eg_trinity_limits,
    v9x_d3d_eg_texture_format,
    v9x_d3d_eg_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_eg_ready,
    v9x_d3d_eg_create_surface,
    v9x_d3d_eg_destroy_surface,
    v9x_d3d_eg_draw,
    v9x_d3d_eg_accepts
};
