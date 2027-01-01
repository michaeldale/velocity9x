/*
 * NVIDIA GA102 (GeForce RTX 3080) Direct3D engine, on the Ampere 3D class
 * (C797h) of the graphics channel eng_ga102_3d.c keeps.
 *
 * Step 5 of docs\plans\nvidia-ga102-3d.md. The programs, tables, state and
 * the copies come from src\chipsets\nvidia\ga102\ga102_d3d.c and the
 * translation from the neutral draw from d3d_ga102_map.c, both host-tested.
 * This file is d3d_nv50.c's counterpart: it resolves DirectDraw surfaces,
 * places targets and textures, and owns the tiled copies.
 *
 * Nothing is drawn into a linear surface. The class takes a Z buffer only
 * beside a tiled target, and in a copied or converted mode DirectDraw's
 * surfaces are system memory, slow to blend in. So:
 *
 * - A target is drawn in one of V9X_GA102_VM_SLOTS tiled colour slots,
 *   loaded from it by a copy before the first draw and copied back before
 *   anything else reads or writes it: eng_ga102.c's wait_idle, which Flip,
 *   Lock and Blt pass through, or a write to it (surface_written).
 * - A Z buffer lives in a tiled Z slot of its own as 32-bit float, whatever
 *   its cell. Its DirectDraw memory is there for a Lock and never read.
 * - A mipmapped or a DXT texture is sampled from a tiled copy in the pool,
 *   since the table has neither for a linear one. One of a single level has
 *   a copy while there is room, for speed alone.
 *
 * The slots and the pool are video memory DirectDraw does not know of.
 *
 * Emission order is the refusal contract: the mapping is made first, and
 * a draw the map refuses draws nothing.
 *
 * d3d_gf108.c compiles this file a second time for the GeForce GT 630
 * (include\velocity9x\gf108_d3d.h): V9X_GA102_AS_GF108 is that build, which
 * has no DirectX 9 and no vertices on the chip.
 */
#include "d3d_internal.h"
#include "d3d_query.h"
#include "d3d_caps8.h"
#include "d3d_caps9.h"
#include "d3d_ffvs.h"
#include "d3d_ga102_map.h"
#include "d3d_vs11_sm.h"
#include "../r3d/r3d_cull.h"
#include "velocity9x/ga102_d3d.h"
#include "velocity9x/ga102_ps11.h"
#include "velocity9x/ga102_ps20.h"
#include "velocity9x/ga102_vs.h"

/* What a target's rows and base must be a multiple of for the 2D class's
 * copy (V9X_GA102_D3D_LINEAR_ALIGN). Surfaces placed here go on more. */
#define V9X_D3D_GA102_TARGET_ALIGN   32ul
#define V9X_D3D_GA102_TARGET_SIDE_MAX 2048ul
#define V9X_D3D_GA102_DXT_EDGE       4ul
/* DirectX 7's bump maps, as d3d_nv50.c has it. */
#define V9X_D3D_GA102_DDPF_BUMPDUDV  0x00080000ul
#define V9X_D3D_GA102_DDPF_LUMINANCE 0x00020000ul
#define V9X_D3D_GA102_DDPF_ALPHA     0x00000002ul

/* Two stages and the guard band, as d3d_nv50.c has them: the core neither
 * clips nor moves the vertices. A target is at most what a slot holds, or,
 * of floats, four slots. */
#ifndef V9X_GA102_AS_GF108
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_ga102_limits = {
    16ul,           /* target_bits_per_pixel */
    32704ul,        /* target_pitch_max */
    V9X_D3D_GA102_TARGET_ALIGN, /* target_pitch_align */
    V9X_D3D_GA102_TARGET_SIDE_MAX, /* target_dimension_max */
    1ul,            /* texture_size_min */
    V9X_D3D_GA102_TEXTURE_SIDE_MAX, /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    V9X_D3D_GA102_SURFACE_ALIGN, /* texture_align */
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
    /* bump_luminance: none. L6V5U5 by Mesa's table entry, two components
     * signed and one not, came out of the sampler all unsigned (boot 64,
     * docs\decisions\2026-12-29-ga102-cube-maps-and-samplers.md). */
    0ul,
    0ul,            /* batch_triangles */
    0ul,            /* indexed_pool_vertices */
    0ul,            /* indexed_two_units */
    8ul,            /* stencil_bits */
    V9X_D3D_DX9_PS30_LIST | V9X_D3D_DX9_CLIP_PLANES, /* dx9_features */
    1ul,            /* alpha_targets */
    1ul,            /* luminance16 */
    0ul,            /* depth32_shift: S8Z24, the stencil the top byte */
    1ul,            /* color_input */
    0ul,            /* specular_fog_program */
    0ul,            /* cube_textures_off */
    0ul,            /* pool_targets */
    /* flip_waits_itself: draws go to a tiled copy, never on the screen. The
     * copy back into the page waits (v9x_d3d_ga102_flush). */
    1ul,
    1ul,            /* float_textures */
    1ul,            /* float_targets */
    0ul,            /* float_four_channel */
    0ul,            /* max_anisotropy */
    0ul,            /* fog_per_pixel */
    1ul,            /* srgb */
    V9X_D3D_GREY_ALL /* grey_textures */
};
#endif

/* As d3d_nv50.c's, whose measurement was on another chip: a triangle with
 * a vertex past it, or not finite, is dropped. */
#define V9X_D3D_GA102_GUARD          16384.0f
#define V9X_D3D_GA102_EXPONENT_MASK  0x7f800000ul
#define V9X_D3D_GA102_SIGN           0x80000000ul
#define V9X_D3D_GA102_ONE            0x3f800000ul

#define V9X_D3D_GA102_NONE           0xfffffffful

#ifndef V9X_GA102_AS_GF108
#define V9X_D3D_GA102_ENGINE_TYPE    V9X_DD_ENGINE_TYPE_GA102
#endif

/* ---- The shared state. HAL statics are every process's. ---- */

typedef struct v9x_d3d_ga102_slot {
    DWORD owner;            /* the linear target's offset, or NONE */
    DWORD dirty;            /* drawn into since it was copied back */
    DWORD stamp;            /* when a draw last used it */
    DWORD bytes;
    DWORD span;             /* the slots it covers, from this one */
    struct v9x_ga102_d3d_surface linear;
    struct v9x_ga102_d3d_surface tiled;
} V9X_D3D_GA102_SLOT;

typedef struct v9x_d3d_ga102_depth {
    DWORD used;
    DWORD offset;           /* its DirectDraw memory's */
    DWORD cell;             /* the application's, 2 or 4 bytes */
    DWORD bytes;            /* the slot's: 2 is Z16, 4 is S8Z24 */
    struct v9x_ga102_d3d_surface tiled;
} V9X_D3D_GA102_DEPTH;

static V9X_D3D_GA102_SLOT v9x_d3d_ga102_slots[V9X_GA102_VM_SLOTS];
static V9X_D3D_GA102_DEPTH v9x_d3d_ga102_depths[V9X_GA102_VM_SLOTS];
static DWORD v9x_d3d_ga102_stamp;

/* What was put on the channel, good for one generation of it. */
static int v9x_d3d_ga102_setup_sent = 0;
static DWORD v9x_d3d_ga102_generation;

/*
 * Programs: the four vertex ones - one coordinate pair, two, a DirectX 8
 * pixel shader's seven vectors and a DirectX 9 one's twelve - then pixel
 * programs as they are first used. One is known by its combine's key, or by
 * its shader and what of the draw that depends on.
 */
#define V9X_D3D_GA102_PROGRAMS       512ul
#define V9X_D3D_GA102_VERTEX_WIDE    2ul
#define V9X_D3D_GA102_VERTEX_WIDE9   3ul
#define V9X_D3D_GA102_PIXEL_FIRST    4ul
/* The longest the host test makes of a 2.0 shader is 10,860, and of one of
 * 3.0's 512 slots 25,000. A 3.0 shader can be written that takes more: its
 * draws are refused and counted. */
#define V9X_D3D_GA102_WORDS_MAX      32768ul

typedef struct v9x_d3d_ga102_code {
    /* A V9X_PS11_PROGRAM or a V9X_SM_PROGRAM; null for a combine. */
    const void *shader;
    DWORD serial;
    v9x_u32 key;
    /* 0 but for a vertex shader's: V9X_D3D_GA102_VERTEX_KEY and more. */
    v9x_u32 more;
    v9x_u32 offset;
    struct v9x_ga102_program program;
    struct v9x_ga102_vs_info vs;
} V9X_D3D_GA102_CODE;

#define V9X_D3D_GA102_VERTEX_KEY     0x80000000ul

static V9X_D3D_GA102_CODE v9x_d3d_ga102_programs[V9X_D3D_GA102_PROGRAMS];
static DWORD v9x_d3d_ga102_program_count;
static struct v9x_ga102_d3d_store v9x_d3d_ga102_store;
/* The store as it was with the vertex programs alone. */
static struct v9x_ga102_d3d_store v9x_d3d_ga102_store_vertex;
static v9x_u32 v9x_d3d_ga102_words[V9X_D3D_GA102_WORDS_MAX];

/* ---- Formats and caps. ---- */

/* The surface's texture format (V9X_GA102_D3D_TEX_*) and a cell's bytes, a
 * texel's or a DXT block's; NONE for one the engine does not sample. */
static DWORD v9x_d3d_ga102_format_of(const V9X_DD_SURFACE_LCL *surface,
                                     DWORD *bytes_out)
{
    static const struct {
        DWORD bits;
        DWORD red;
        DWORD green;
        DWORD blue;
        DWORD alpha;
        DWORD format;
    } formats[] = {
        { 16ul, 0xf800ul, 0x07e0ul, 0x001ful, 0ul,
          V9X_GA102_D3D_TEX_R5G6B5 },
        { 16ul, 0x7c00ul, 0x03e0ul, 0x001ful, 0x8000ul,
          V9X_GA102_D3D_TEX_A1R5G5B5 },
        { 16ul, 0x0f00ul, 0x00f0ul, 0x000ful, 0xf000ul,
          V9X_GA102_D3D_TEX_A4R4G4B4 },
        { 32ul, 0xff0000ul, 0xff00ul, 0xfful, 0xff000000ul,
          V9X_GA102_D3D_TEX_A8R8G8B8 },
        { 32ul, 0xff0000ul, 0xff00ul, 0xfful, 0ul,
          V9X_GA102_D3D_TEX_X8R8G8B8 }
    };
    const V9X_DDPIXELFORMAT *format;
    DWORD alpha;
    DWORD index;

    if (surface == 0 || surface->lpGbl == 0) {
        return V9X_GA102_D3D_TEX_NONE;
    }
    if ((surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul) {
        format = &surface->lpGbl->ddpfSurface;
    } else {
        format = &v9x_hal->info.vmiData.ddpfDisplay;
    }
    if ((format->dwFlags & V9X_DDPF_RGB) == 0ul) {
        /* Q8W8V8U8 and V8U8, which the core publishes where pixel shaders
         * run, by d3d_nv50.c's rules: V8U8 may come in DirectX 7's terms. */
        if ((format->dwFlags & (V9X_DDPF_D3DFORMAT | V9X_DDPF_FOURCC)) ==
            0ul) {
            if ((format->dwFlags & V9X_D3D_GA102_DDPF_BUMPDUDV) != 0ul &&
                format->dwRGBBitCount == 16ul &&
                format->dwRBitMask == 0x00fful &&
                format->dwGBitMask == 0xff00ul &&
                format->dwBBitMask == 0ul) {
                *bytes_out = 2ul;
                return V9X_GA102_D3D_TEX_V8U8;
            }
            /* L16 the same way, as d3d_hsw_map.c met it. */
            if ((format->dwFlags & V9X_D3D_GA102_DDPF_LUMINANCE) != 0ul &&
                (format->dwFlags & V9X_DDPF_ALPHAPIXELS) == 0ul &&
                format->dwRGBBitCount == 16ul &&
                format->dwRBitMask == 0xfffful) {
                *bytes_out = 2ul;
                return V9X_GA102_D3D_TEX_L16;
            }
            /* And L8, A8L8 and A8, whose dwRGBBitCount is the alpha's. */
            if ((format->dwFlags & V9X_D3D_GA102_DDPF_LUMINANCE) != 0ul &&
                format->dwRBitMask == 0xfful) {
                alpha = (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul ?
                        1ul : 0ul;
                if (format->dwRGBBitCount == 8ul && alpha == 0ul) {
                    *bytes_out = 1ul;
                    return V9X_GA102_D3D_TEX_L8;
                }
                if (format->dwRGBBitCount == 16ul && alpha != 0ul) {
                    *bytes_out = 2ul;
                    return V9X_GA102_D3D_TEX_A8L8;
                }
            }
            if ((format->dwFlags & V9X_D3D_GA102_DDPF_ALPHA) != 0ul &&
                format->dwRGBBitCount == 8ul) {
                *bytes_out = 1ul;
                return V9X_GA102_D3D_TEX_A8;
            }
            return V9X_GA102_D3D_TEX_NONE;
        }
        if (format->dwFourCC == V9X_D3DFMT_L8 ||
            format->dwFourCC == V9X_D3DFMT_A8) {
            *bytes_out = 1ul;
            return format->dwFourCC == V9X_D3DFMT_L8 ?
                   V9X_GA102_D3D_TEX_L8 : V9X_GA102_D3D_TEX_A8;
        }
        if (format->dwFourCC == V9X_D3DFMT_A8L8) {
            *bytes_out = 2ul;
            return V9X_GA102_D3D_TEX_A8L8;
        }
        if (format->dwFourCC == V9X_D3DFMT_Q8W8V8U8) {
            *bytes_out = 4ul;
            return V9X_GA102_D3D_TEX_Q8W8V8U8;
        }
        if (format->dwFourCC == V9X_D3DFMT_V8U8) {
            *bytes_out = 2ul;
            return V9X_GA102_D3D_TEX_V8U8;
        }
        if (format->dwFourCC == V9X_D3DFMT_L16) {
            *bytes_out = 2ul;
            return V9X_GA102_D3D_TEX_L16;
        }
        if (format->dwFourCC >= V9X_D3DFMT_R16F &&
            format->dwFourCC <= V9X_D3DFMT_A32B32G32R32F) {
            index = V9X_GA102_D3D_TEX_R16F +
                    (format->dwFourCC - V9X_D3DFMT_R16F);
            *bytes_out = v9x_ga102_d3d_texel_bytes(index);
            return index;
        }
        *bytes_out = 16ul;
        if (format->dwFourCC == V9X_D3DFMT_DXT1) {
            *bytes_out = 8ul;
            return V9X_GA102_D3D_TEX_DXT1;
        }
        if (format->dwFourCC == V9X_D3DFMT_DXT3) {
            return V9X_GA102_D3D_TEX_DXT3;
        }
        if (format->dwFourCC == V9X_D3DFMT_DXT5) {
            return V9X_GA102_D3D_TEX_DXT5;
        }
        return V9X_GA102_D3D_TEX_NONE;
    }
    alpha = (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul ?
            format->dwRGBAlphaBitMask : 0ul;
    for (index = 0ul; index < sizeof(formats) / sizeof(formats[0]);
         ++index) {
        if (format->dwRGBBitCount == formats[index].bits &&
            format->dwRBitMask == formats[index].red &&
            format->dwGBitMask == formats[index].green &&
            format->dwBBitMask == formats[index].blue &&
            alpha == formats[index].alpha) {
            *bytes_out = formats[index].bits / 8ul;
            return formats[index].format;
        }
    }
    return V9X_GA102_D3D_TEX_NONE;
}

static int v9x_d3d_ga102_texture_format(const V9X_DD_SURFACE_LCL *surface,
                                        DWORD *format_out)
{
    DWORD bytes = 0ul;

    if (format_out == 0) {
        return 0;
    }
    *format_out = v9x_d3d_ga102_format_of(surface, &bytes);
    return *format_out != V9X_GA102_D3D_TEX_NONE;
}

/* As the GT218's (d3d_nv50.c): what d3d_ga102_map.c accepts, and no more. */
static void v9x_d3d_ga102_describe_caps(V9X_DD_SHARED *shared)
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
                        V9X_D3DPRASTERCAPS_FOGTABLE |
                        V9X_D3DPRASTERCAPS_ANISOTROPY |
                        V9X_D3DPRASTERCAPS_MIPMAPLODBIAS;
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
        V9X_D3DPBLENDCAPS_DESTALPHA | V9X_D3DPBLENDCAPS_INVDESTALPHA |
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
                               V9X_D3DPTFILTERCAPS_LINEARMIPLINEAR |
                               /* DirectX 6's, which 3DMark 2000 looks for
                                * before it calls a card anisotropic
                                * (d3d_hsw.c); magnifying is linear. */
                               V9X_D3DPTFILTERCAPS_MINFPOINT |
                               V9X_D3DPTFILTERCAPS_MINFLINEAR |
                               V9X_D3DPTFILTERCAPS_MINFANISOTROPIC |
                               V9X_D3DPTFILTERCAPS_MIPFPOINT |
                               V9X_D3DPTFILTERCAPS_MIPFLINEAR |
                               V9X_D3DPTFILTERCAPS_MAGFPOINT |
                               V9X_D3DPTFILTERCAPS_MAGFLINEAR |
                               V9X_D3DPTFILTERCAPS_MAGFANISOTROPIC;
    tri->dwTextureBlendCaps = V9X_D3DPTBLENDCAPS_DECAL |
                              V9X_D3DPTBLENDCAPS_MODULATE |
                              V9X_D3DPTBLENDCAPS_MODULATEALPHA |
                              V9X_D3DPTBLENDCAPS_DECALALPHA |
                              V9X_D3DPTBLENDCAPS_ADD |
                              V9X_D3DPTBLENDCAPS_COPY;
    tri->dwTextureAddressCaps = V9X_D3DPTADDRESSCAPS_WRAP |
                                V9X_D3DPTADDRESSCAPS_MIRROR |
                                V9X_D3DPTADDRESSCAPS_CLAMP |
                                V9X_D3DPTADDRESSCAPS_BORDER |
                                V9X_D3DPTADDRESSCAPS_INDEPENDENTUV |
                                V9X_D3DPTADDRESSCAPS_MIRRORONCE;

    shared->d3d_extended_caps.dwSize = sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS);
    shared->d3d_extended_caps.dwMinTextureWidth =
        v9x_d3d_ga102_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureWidth =
        v9x_d3d_ga102_limits.texture_size_max;
    shared->d3d_extended_caps.dwMinTextureHeight =
        v9x_d3d_ga102_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureHeight =
        v9x_d3d_ga102_limits.texture_size_max;
    shared->d3d_extended_caps.dwMinStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMaxStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMinStippleHeight = 0ul;
    shared->d3d_extended_caps.dwMaxStippleHeight = 0ul;
    shared->d3d_global.hwCaps.dwDeviceRenderBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;
    shared->d3d_global.hwCaps.dwDeviceZBufferBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;

    /* RGB565, ARGB1555, ARGB4444, ARGB8888, XRGB8888. */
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

/* Whether it can draw, the engine's start included: that comes with the
 * first context (eng_ga102.c, direct3d_used). */
static int v9x_d3d_ga102_ready(void)
{
    return v9x_hal != 0 &&
           (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
           v9x_hal->engine.engine_type == V9X_D3D_GA102_ENGINE_TYPE &&
           v9x_ga102_3d_possible();
}

/* ---- The channel. ---- */

static void v9x_d3d_ga102_forget_targets(void)
{
    DWORD index;

    for (index = 0ul; index < V9X_GA102_VM_SLOTS; ++index) {
        v9x_d3d_ga102_slots[index].owner = V9X_D3D_GA102_NONE;
        v9x_d3d_ga102_slots[index].dirty = 0ul;
    }
}

/* One submission of words alone. */
static int v9x_d3d_ga102_send(struct v9x_ga102_push *push, int settle)
{
    volatile DWORD *memory;
    DWORD address;

    if (push->overflow != 0ul ||
        !v9x_ga102_3d_take((push->count + V9X_GA102_3D_RELEASE_WORDS) * 4ul,
                           &memory, &address) ||
        !v9x_ga102_3d_submit(memory, address, push, settle)) {
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

/* v9x_d3d_ga102_words, made for program index, into the program memory; 0
 * when there is no room. */
static int v9x_d3d_ga102_place_program(DWORD index)
{
    V9X_D3D_GA102_CODE *code = &v9x_d3d_ga102_programs[index];
    volatile DWORD *to;
    DWORD address;
    DWORD at;

    if (!v9x_ga102_d3d_store_take(&v9x_d3d_ga102_store, code->program.words,
                                  &code->offset)) {
        return 0;
    }
    to = v9x_ga102_3d_code(&address) + code->offset / 4ul;
    for (at = 0ul; at < code->program.words; ++at) {
        to[at] = v9x_d3d_ga102_words[at];
    }
    return 1;
}

static DWORD v9x_d3d_ga102_program_address(DWORD index)
{
#ifdef V9X_GA102_AS_GF108
    /* From the region v9x_gf108_push_3d_memory named. */
    return v9x_d3d_ga102_programs[index].offset;
#else
    DWORD address;

    (void)v9x_ga102_3d_code(&address);
    return address + v9x_d3d_ga102_programs[index].offset;
#endif
}

/*
 * The channel ready for a draw, a fill or a copy: its setup and the vertex
 * programs on it, and the copy channel done with the surfaces. In a new
 * mode, or after another load of this DLL, the slots' targets are gone.
 */
static int v9x_d3d_ga102_begin(void)
{
    static v9x_u32 words[1024];
    struct v9x_ga102_push push;
    struct v9x_ga102_program *program;
    v9x_status status;
    DWORD generation;
    DWORD index;

    if (!v9x_ga102_3d_ready(&generation) || !v9x_ga102_copies_done()) {
        return 0;
    }
    if (v9x_d3d_ga102_setup_sent &&
        generation == v9x_d3d_ga102_generation) {
        return 1;
    }
    v9x_d3d_ga102_setup_sent = 0;
    v9x_d3d_ga102_forget_targets();
    if (!v9x_ga102_3d_idle()) {
        return 0;
    }
    v9x_ga102_d3d_store_reset(&v9x_d3d_ga102_store, V9X_GA102_3D_CODE_BYTES);
    for (index = 0ul; index < V9X_D3D_GA102_PIXEL_FIRST; ++index) {
        program = &v9x_d3d_ga102_programs[index].program;
        if (index >= V9X_D3D_GA102_VERTEX_WIDE) {
            status = v9x_ga102_d3d_vertex_program_wide(
                v9x_d3d_ga102_words, V9X_D3D_GA102_WORDS_MAX,
                index == V9X_D3D_GA102_VERTEX_WIDE9 ?
                    V9X_GA102_D3D_WIDE9_VECTORS : V9X_GA102_D3D_WIDE_VECTORS,
                program);
        } else {
            status = v9x_ga102_d3d_vertex_program(
                v9x_d3d_ga102_words, V9X_D3D_GA102_WORDS_MAX, index,
                program);
        }
        if (status != V9X_STATUS_OK || !v9x_d3d_ga102_place_program(index)) {
            return 0;
        }
    }
    v9x_d3d_ga102_program_count = V9X_D3D_GA102_PIXEL_FIRST;
    v9x_d3d_ga102_store_vertex = v9x_d3d_ga102_store;
    v9x_ga102_push_init(&push, words, sizeof(words) / sizeof(words[0]));
    v9x_ga102_push_3d_setup(&push);
#ifdef V9X_GA102_AS_GF108
    (void)v9x_ga102_3d_code(&index);
    v9x_gf108_push_3d_memory(&push, index, V9X_GF108_VM_VERTEX_CACHE);
#endif
    v9x_ga102_push_2d_setup(&push);
    if (!v9x_d3d_ga102_send(&push, 1)) {
        return 0;
    }
    v9x_d3d_ga102_generation = generation;
    v9x_d3d_ga102_setup_sent = 1;
    return 1;
}

/* The pixel program made before for this, or V9X_D3D_GA102_PROGRAMS. */
static DWORD v9x_d3d_ga102_find_program(const void *shader,
                                        DWORD serial, v9x_u32 key,
                                        v9x_u32 more)
{
    const V9X_D3D_GA102_CODE *code;
    DWORD index;

    for (index = V9X_D3D_GA102_PIXEL_FIRST;
         index < v9x_d3d_ga102_program_count; ++index) {
        code = &v9x_d3d_ga102_programs[index];
        if (code->key == key && code->shader == shader &&
            code->serial == serial && code->more == more) {
            return index;
        }
    }
    return V9X_D3D_GA102_PROGRAMS;
}

/*
 * v9x_d3d_ga102_words as a new pixel program. Once placed it is never
 * moved; when the memory or the table is full everything drawn is waited
 * for and all of it starts over. V9X_D3D_GA102_PROGRAMS when it does not
 * fit at all.
 */
static DWORD v9x_d3d_ga102_add_program(
    const void *shader, DWORD serial, v9x_u32 key, v9x_u32 more,
    const struct v9x_ga102_program *program)
{
    DWORD index = v9x_d3d_ga102_program_count;
    int placed = 0;

    if (index < V9X_D3D_GA102_PROGRAMS) {
        v9x_d3d_ga102_programs[index].program = *program;
        placed = v9x_d3d_ga102_place_program(index);
    }
    if (!placed) {
        if (!v9x_ga102_3d_idle()) {
            return V9X_D3D_GA102_PROGRAMS;
        }
        index = V9X_D3D_GA102_PIXEL_FIRST;
        v9x_d3d_ga102_program_count = index;
        v9x_d3d_ga102_store = v9x_d3d_ga102_store_vertex;
        v9x_d3d_ga102_programs[index].program = *program;
        if (!v9x_d3d_ga102_place_program(index)) {
            return V9X_D3D_GA102_PROGRAMS;
        }
    }
    v9x_d3d_ga102_programs[index].shader = shader;
    v9x_d3d_ga102_programs[index].serial = serial;
    v9x_d3d_ga102_programs[index].key = key;
    v9x_d3d_ga102_programs[index].more = more;
    v9x_d3d_ga102_program_count = index + 1ul;
    return index;
}

/* The pixel program for a combine; V9X_D3D_GA102_PROGRAMS for none. */
static DWORD v9x_d3d_ga102_pixel_program(
    const struct v9x_ga102_d3d_combine *combine)
{
    v9x_u32 key = v9x_ga102_d3d_combine_key(combine);
    struct v9x_ga102_program program;
    DWORD index = v9x_d3d_ga102_find_program(0, 0ul, key, 0ul);

    if (index != V9X_D3D_GA102_PROGRAMS) {
        return index;
    }
    if (v9x_ga102_d3d_pixel_program(v9x_d3d_ga102_words,
                                    V9X_D3D_GA102_WORDS_MAX, combine,
                                    &program) != V9X_STATUS_OK) {
        return V9X_D3D_GA102_PROGRAMS;
    }
    return v9x_d3d_ga102_add_program(0, 0ul, key, 0ul, &program);
}

/* The same for a pixel shader as this draw binds it. Each mask of desc is
 * four stages, so all of it is the key. */
static DWORD v9x_d3d_ga102_shader_program(
    const V9X_R3D_SHADER *shader, const struct v9x_ga102_ps11_desc *desc)
{
    v9x_u32 key = desc->projected | (desc->unbound << 4) |
                  (desc->cube << 8) | (desc->fog << 12);
    struct v9x_ga102_program program;
    DWORD index = v9x_d3d_ga102_find_program(shader->program, shader->serial,
                                             key, 0ul);

    if (index != V9X_D3D_GA102_PROGRAMS) {
        return index;
    }
    if (v9x_ga102_ps11_build(v9x_d3d_ga102_words, V9X_D3D_GA102_WORDS_MAX,
                             shader->program, desc, &program) !=
        V9X_STATUS_OK) {
        return V9X_D3D_GA102_PROGRAMS;
    }
    return v9x_d3d_ga102_add_program(shader->program, shader->serial, key, 0ul,
                                     &program);
}

#ifndef V9X_GA102_AS_GF108
/*
 * And for a DirectX 9 one. The key is sixteen samplers without a texture;
 * a 1.x shader's stages, of which it has six and projects four, then the
 * cubes among them and those that divide by w; the fog, and flat
 * colours.
 */
static DWORD v9x_d3d_ga102_shader9_program(
    const V9X_R3D_SHADER9 *shader, const struct v9x_ga102_ps20_desc *desc)
{
    v9x_u32 key = desc->unbound | (desc->cube << 16) |
                  (desc->projected << 24) | (desc->fog << 28) |
                  (desc->flat << 29);
    struct v9x_ga102_program program;
    DWORD index = v9x_d3d_ga102_find_program(shader->program, shader->serial,
                                             key, 0ul);

    if (index != V9X_D3D_GA102_PROGRAMS) {
        return index;
    }
    if (v9x_ga102_ps20_build(v9x_d3d_ga102_words, V9X_D3D_GA102_WORDS_MAX,
                             shader->program, desc, &program) !=
        V9X_STATUS_OK) {
        return V9X_D3D_GA102_PROGRAMS;
    }
    return v9x_d3d_ga102_add_program(shader->program, shader->serial, key, 0ul,
                                     &program);
}

#endif

/* One copy, behind everything before it and done before anything after. */
static int v9x_d3d_ga102_copy(const struct v9x_ga102_d3d_surface *source,
                              const struct v9x_ga102_d3d_surface *dest,
                              DWORD bytes, DWORD dest_bytes, DWORD width,
                              DWORD height)
{
    v9x_u32 words[192];
    struct v9x_ga102_push push;

    v9x_ga102_push_init(&push, words, sizeof(words) / sizeof(words[0]));
    return v9x_ga102_d3d_push_copy(&push, source, dest, bytes, dest_bytes,
                                   width, height) == V9X_STATUS_OK &&
           v9x_d3d_ga102_send(&push, 1);
}

/* ---- Tiled copies of mipmapped and DXT textures. ---- */

/*
 * As d3d_nv50.c's pool, in memory of its own: a record is known by its
 * level 0's offset, the levels stay where DirectDraw writes them, and any
 * write to one makes the copy stale. Blocks are taken first fit. A texture
 * that finds no room is drawn from level 0; a DXT one could not be drawn at
 * all, so its creation fails for want of memory, and the runtime throws
 * another out. A row of DXT blocks is copied as A8R8G8B8 pixels of the same
 * bytes.
 *
 * A cube is six records in a row, a face each, whose copies lie side by side
 * in one piece of the pool as the sampler wants them
 * (v9x_ga102_d3d_cube): a write makes its own face stale, and a face goes
 * with its own surface. The cube is known by +X, the first.
 *
 * A volume is one record; each of a level's slices is copied by itself. At
 * DDI 9 a chain's levels below the top have no surfaces of their own
 * (docs\decisions\2026-12-07-ddi9-lightweight-mipmaps.md): they are placed
 * in one block with the top, and the record is where the core's TEXBLT finds
 * them (v9x_d3d_ga102_texture_level).
 *
 * A texture of one level can be sampled where DirectDraw put it, and was:
 * 24 to 48 times slower than a copy, that being system memory in most modes
 * (docs\issues\2027-01-01-rtx3080-one-level-textures-slow.md). Its copy, a
 * spare, is made by the first draw to sample it and is the first to go: a
 * texture that must have a place and finds none has every spare dropped.
 * Each time halves what spares may hold, or a game that keeps the pool full
 * would have them all copied again after every texture it makes.
 */
/* As many as fill 94 MiB at 94 KiB each. */
#define V9X_D3D_GA102_MIPS           1024ul
#define V9X_D3D_GA102_POOL_ALIGN     0x2000ul   /* a block 16 tiles tall */
#define V9X_D3D_GA102_COPY_CELL      4ul
#define V9X_D3D_GA102_TILE_PITCH     64ul

typedef struct v9x_d3d_ga102_mip {
    DWORD used;
    DWORD base;
    DWORD levels;
    DWORD width;
    DWORD height;
    DWORD bytes;
    DWORD edge;
    DWORD linear[V9X_GA102_D3D_LEVELS_MAX];
    DWORD linear_pitch[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 offsets[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 blocks[V9X_GA102_D3D_LEVELS_MAX];
    DWORD pool_offset;
    DWORD pool_bytes;
    DWORD dirty;
    DWORD cube;             /* 0, or a cube's face and 1 */
    DWORD depth;            /* a volume's slices, else 0 */
    DWORD spare;            /* one level, copied for speed alone */
    v9x_u32 slices[V9X_GA102_D3D_LEVELS_MAX];   /* its tiled ones' bytes */
} V9X_D3D_GA102_MIP;

static V9X_D3D_GA102_MIP v9x_d3d_ga102_mips[V9X_D3D_GA102_MIPS];

/* The records in use; the pool bytes spares hold and the most they may; and
 * the bytes of the smallest texture that found no place for one since a
 * record last went, or 0, so that not every draw of it looks again. */
static DWORD v9x_d3d_ga102_mips_used;
static DWORD v9x_d3d_ga102_spare_bytes;
static DWORD v9x_d3d_ga102_spare_limit = V9X_GA102_VM_POOL_BYTES;
static DWORD v9x_d3d_ga102_spare_refused;

/* A record and its place given back. */
static void v9x_d3d_ga102_mip_release(V9X_D3D_GA102_MIP *mip)
{
    mip->used = 0ul;
    v9x_hal->d3d_diagnostics.nv50_pool_used -= mip->pool_bytes;
    if (mip->spare != 0ul) {
        v9x_d3d_ga102_spare_bytes -= mip->pool_bytes;
    }
    v9x_d3d_ga102_spare_refused = 0ul;
    --v9x_d3d_ga102_mips_used;
    /* The next program starts with the whole pool. */
    if (v9x_d3d_ga102_mips_used == 0ul) {
        v9x_d3d_ga102_spare_limit = V9X_GA102_VM_POOL_BYTES;
    }
}

/* Every spare dropped; 0 when there was none. Draws already sent still read
 * them rightly: what takes their place is copied there behind those draws,
 * by the same channel. */
static int v9x_d3d_ga102_drop_spares(void)
{
    DWORD limit = v9x_d3d_ga102_spare_bytes >> 1;
    DWORD index;

    if (v9x_d3d_ga102_spare_bytes == 0ul) {
        return 0;
    }
    for (index = 0ul; index < V9X_D3D_GA102_MIPS; ++index) {
        if (v9x_d3d_ga102_mips[index].used != 0ul &&
            v9x_d3d_ga102_mips[index].spare != 0ul) {
            v9x_d3d_ga102_mip_release(&v9x_d3d_ga102_mips[index]);
        }
    }
    v9x_d3d_ga102_spare_limit = limit;
    return 1;
}

/* V9X_D3D_GA102_NONE when nothing fits. */
static DWORD v9x_d3d_ga102_pool_take(DWORD bytes)
{
    DWORD candidate = 0ul;
    DWORD index;
    int moved;

    if (bytes > V9X_GA102_VM_POOL_BYTES) {
        return V9X_D3D_GA102_NONE;
    }
    do {
        moved = 0;
        for (index = 0ul; index < V9X_D3D_GA102_MIPS; ++index) {
            const V9X_D3D_GA102_MIP *mip = &v9x_d3d_ga102_mips[index];

            if (mip->used != 0ul &&
                candidate < mip->pool_offset + mip->pool_bytes &&
                mip->pool_offset < candidate + bytes) {
                /* A face ends where the next one starts, on less. */
                candidate = (mip->pool_offset + mip->pool_bytes +
                             V9X_D3D_GA102_POOL_ALIGN - 1ul) &
                            ~(V9X_D3D_GA102_POOL_ALIGN - 1ul);
                moved = 1;
            }
        }
    } while (moved && candidate + bytes <= V9X_GA102_VM_POOL_BYTES);
    return candidate + bytes <= V9X_GA102_VM_POOL_BYTES ? candidate :
                                                          V9X_D3D_GA102_NONE;
}

static V9X_D3D_GA102_MIP *v9x_d3d_ga102_mip_at(DWORD offset)
{
    DWORD index;

    for (index = 0ul; index < V9X_D3D_GA102_MIPS; ++index) {
        if (v9x_d3d_ga102_mips[index].used != 0ul &&
            v9x_d3d_ga102_mips[index].base == offset) {
            return &v9x_d3d_ga102_mips[index];
        }
    }
    return 0;
}

static void v9x_d3d_ga102_mip_written(DWORD offset)
{
    DWORD index;
    DWORD level;

    for (index = 0ul; index < V9X_D3D_GA102_MIPS; ++index) {
        V9X_D3D_GA102_MIP *mip = &v9x_d3d_ga102_mips[index];

        if (mip->used == 0ul) {
            continue;
        }
        for (level = 0ul; level < mip->levels; ++level) {
            if (mip->linear[level] == offset) {
                mip->dirty = 1ul;
            }
        }
    }
}

/* The most words one of v9x_d3d_ga102_copies' copies takes, with the
 * release after the last. */
#define V9X_D3D_GA102_COPY_WORDS     128ul

/* count surfaces of one size, each step bytes after the one before, as few
 * submissions as hold them. */
static int v9x_d3d_ga102_copies(struct v9x_ga102_d3d_surface *source,
                                DWORD source_step,
                                struct v9x_ga102_d3d_surface *dest,
                                DWORD dest_step, DWORD bytes, DWORD count)
{
    static v9x_u32 words[1024];
    struct v9x_ga102_push push;
    DWORD index;

    v9x_ga102_push_init(&push, words, sizeof(words) / sizeof(words[0]));
    for (index = 0ul; index < count; ++index) {
        if (v9x_ga102_d3d_push_copy(&push, source, dest, bytes, bytes,
                                    source->width, source->height) !=
            V9X_STATUS_OK) {
            return 0;
        }
        source->address += source_step;
        dest->address += dest_step;
        if (index + 1ul == count ||
            push.count + V9X_D3D_GA102_COPY_WORDS >
                sizeof(words) / sizeof(words[0])) {
            if (!v9x_d3d_ga102_send(&push, 1)) {
                return 0;
            }
            v9x_ga102_push_init(&push, words,
                                sizeof(words) / sizeof(words[0]));
        }
    }
    return 1;
}

static int v9x_d3d_ga102_mip_copy(V9X_D3D_GA102_MIP *mip)
{
    struct v9x_ga102_d3d_surface linear;
    struct v9x_ga102_d3d_surface tiled;
    DWORD width = mip->width;
    DWORD height = mip->height;
    DWORD depth = mip->depth != 0ul ? mip->depth : 1ul;
    DWORD bytes = mip->edge > 1ul ? V9X_D3D_GA102_COPY_CELL : mip->bytes;
    DWORD level;

    if (mip->dirty == 0ul) {
        return 1;
    }
    for (level = 0ul; level < mip->levels; ++level) {
        linear.address = V9X_GA102_VM_WINDOW + mip->linear[level];
        linear.pitch = mip->linear_pitch[level];
        linear.width = (width + mip->edge - 1ul) / mip->edge * mip->bytes /
                       bytes;
        linear.height = (height + mip->edge - 1ul) / mip->edge;
        linear.tiled = 0ul;
        linear.block = 0ul;
        tiled = linear;
        tiled.address = V9X_GA102_VM_POOL + mip->pool_offset +
                        mip->offsets[level];
        tiled.pitch = (linear.width * bytes + V9X_D3D_GA102_TILE_PITCH -
                       1ul) & ~(V9X_D3D_GA102_TILE_PITCH - 1ul);
        tiled.tiled = 1ul;
        tiled.block = mip->blocks[level];
        if (!v9x_d3d_ga102_copies(&linear, linear.pitch * linear.height,
                                  &tiled, mip->slices[level], bytes,
                                  depth)) {
            return 0;
        }
        width = width > 1ul ? width >> 1 : 1ul;
        height = height > 1ul ? height >> 1 : 1ul;
        depth = depth > 1ul ? depth >> 1 : 1ul;
    }
    mip->dirty = 0ul;
    return 1;
}

/* A record's shape as its top has it, its levels' and its own place in the
 * pool already set. */
static void v9x_d3d_ga102_mip_keep(V9X_D3D_GA102_MIP *slot,
                                   const V9X_DD_SURFACE_LCL *top, DWORD count,
                                   DWORD bytes, DWORD edge)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;
    V9X_D3D_GA102_MIP *stale;

    slot->base = slot->linear[0];
    stale = v9x_d3d_ga102_mip_at(slot->base);
    if (stale != 0) {
        v9x_d3d_ga102_mip_release(stale);
    }
    slot->levels = count;
    slot->width = (DWORD)top->lpGbl->wWidth;
    slot->height = (DWORD)top->lpGbl->wHeight;
    slot->bytes = bytes;
    slot->edge = edge;
    slot->dirty = 1ul;
    slot->spare = 0ul;
    slot->used = 1ul;
    ++v9x_d3d_ga102_mips_used;
    diagnostics->nv50_pool_used += slot->pool_bytes;
    if (diagnostics->nv50_pool_used > diagnostics->nv50_pool_peak) {
        diagnostics->nv50_pool_peak = diagnostics->nv50_pool_used;
    }
}

/* The same, its levels where surfaces of their own are. */
static void v9x_d3d_ga102_mip_fill(V9X_D3D_GA102_MIP *slot,
                                   V9X_DD_SURFACE_LCL **levels, DWORD count,
                                   DWORD bytes, DWORD edge)
{
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        slot->linear[index] = v9x_surface_sample_offset(levels[index]);
        slot->linear_pitch[index] = (DWORD)levels[index]->lpGbl->lPitch;
        slot->slices[index] = 0ul;
    }
    slot->depth = 0ul;
    v9x_d3d_ga102_mip_keep(slot, levels[0], count, bytes, edge);
}

static V9X_D3D_GA102_MIP *v9x_d3d_ga102_mip_free(void)
{
    DWORD index;

    for (index = 0ul; index < V9X_D3D_GA102_MIPS; ++index) {
        if (v9x_d3d_ga102_mips[index].used == 0ul) {
            return &v9x_d3d_ga102_mips[index];
        }
    }
    return 0;
}

/* A free record with a place in the pool, of most bytes at most, for top's
 * chain of count levels. Null without one. */
static V9X_D3D_GA102_MIP *v9x_d3d_ga102_mip_fit(
    const V9X_DD_SURFACE_LCL *top, DWORD count, DWORD bytes, DWORD edge,
    DWORD most)
{
    V9X_D3D_GA102_MIP *slot = v9x_d3d_ga102_mip_free();
    v9x_u32 total;

    v9x_hal->d3d_diagnostics.nv50_pool_size = V9X_GA102_VM_POOL_BYTES;
    if (slot == 0 ||
        !v9x_ga102_d3d_chain((v9x_u32)top->lpGbl->wWidth,
                             (v9x_u32)top->lpGbl->wHeight, count, bytes, edge,
                             slot->offsets, slot->blocks, &total)) {
        return 0;
    }
    slot->pool_bytes = (total + V9X_D3D_GA102_POOL_ALIGN - 1ul) &
                       ~(V9X_D3D_GA102_POOL_ALIGN - 1ul);
    if (slot->pool_bytes > most) {
        return 0;
    }
    slot->pool_offset = v9x_d3d_ga102_pool_take(slot->pool_bytes);
    if (slot->pool_offset == V9X_D3D_GA102_NONE) {
        return 0;
    }
    slot->cube = 0ul;
    return slot;
}

/* The same for a texture being made, the spares dropped if it takes that.
 * Null, and counted, without one. */
static V9X_D3D_GA102_MIP *v9x_d3d_ga102_mip_room(
    const V9X_DD_SURFACE_LCL *top, DWORD count, DWORD bytes, DWORD edge)
{
    V9X_D3D_GA102_MIP *slot = v9x_d3d_ga102_mip_fit(
        top, count, bytes, edge, V9X_GA102_VM_POOL_BYTES);

    if (slot == 0 && v9x_d3d_ga102_drop_spares()) {
        slot = v9x_d3d_ga102_mip_fit(top, count, bytes, edge,
                                     V9X_GA102_VM_POOL_BYTES);
    }
    if (slot == 0) {
        ++v9x_hal->d3d_diagnostics.nv50_pool_refused;
    }
    return slot;
}

/* Whether a spare is still the shape of the surface at its offset: one may
 * have gone without a word, in another mode, and another come there. */
static int v9x_d3d_ga102_spare_holds(const V9X_D3D_GA102_MIP *mip,
                                     const V9X_DD_SURFACE_LCL *surface,
                                     DWORD bytes)
{
    return mip->width == (DWORD)surface->lpGbl->wWidth &&
           mip->height == (DWORD)surface->lpGbl->wHeight &&
           mip->linear_pitch[0] == (DWORD)surface->lpGbl->lPitch &&
           mip->bytes == bytes;
}

/* A spare for a texture about to be sampled. Null without room, or for a
 * surface the copy cannot read. One made to be drawn into is left out: every
 * change of its picture would cross the bus twice. */
static V9X_D3D_GA102_MIP *v9x_d3d_ga102_mip_spare(V9X_DD_SURFACE_LCL *surface,
                                                  DWORD offset, DWORD bytes)
{
    V9X_D3D_GA102_MIP *slot;
    DWORD pitch = (DWORD)surface->lpGbl->lPitch;
    DWORD size = pitch * (DWORD)surface->lpGbl->wHeight;

    if ((v9x_d3d_ga102_spare_refused != 0ul &&
         size >= v9x_d3d_ga102_spare_refused) || bytes == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_3DDEVICE) != 0ul ||
        (pitch & (V9X_D3D_GA102_PITCH_ALIGN - 1ul)) != 0ul ||
        pitch < (DWORD)surface->lpGbl->wWidth * bytes ||
        (offset & (V9X_D3D_GA102_SURFACE_ALIGN - 1ul)) != 0ul) {
        return 0;
    }
    /* Under the limit, always: nothing is added past it, and it is only
     * lowered with no spare left. */
    slot = v9x_d3d_ga102_mip_fit(
        surface, 1ul, bytes, 1ul,
        v9x_d3d_ga102_spare_limit - v9x_d3d_ga102_spare_bytes);
    if (slot == 0) {
        v9x_d3d_ga102_spare_refused = size;
        return 0;
    }
    v9x_d3d_ga102_mip_fill(slot, &surface, 1ul, bytes, 1ul);
    slot->spare = 1ul;
    v9x_d3d_ga102_spare_bytes += slot->pool_bytes;
    return slot;
}

/* ---- The colour slots. ---- */

/* A slot nothing has set yet is all zero: no pitch, no owner. */
static int v9x_d3d_ga102_slot_owned(const V9X_D3D_GA102_SLOT *slot)
{
    return slot->owner != V9X_D3D_GA102_NONE && slot->linear.pitch != 0ul;
}

static V9X_D3D_GA102_SLOT *v9x_d3d_ga102_slot_of(DWORD offset)
{
    DWORD index;

    for (index = 0ul; index < V9X_GA102_VM_SLOTS; ++index) {
        if (v9x_d3d_ga102_slots[index].owner == offset &&
            v9x_d3d_ga102_slot_owned(&v9x_d3d_ga102_slots[index])) {
            return &v9x_d3d_ga102_slots[index];
        }
    }
    return 0;
}

/* What was drawn, back into the surface, which the slot still holds. */
static int v9x_d3d_ga102_flush(V9X_D3D_GA102_SLOT *slot)
{
    if (slot->dirty == 0ul) {
        return 1;
    }
    /* Not into the page a pending flip is still taking off the screen. One
     * that never ends goes ahead, as v9x_d3d_flip_guard. */
    if (slot->owner == v9x_present_retiring_offset() &&
        v9x_flip_pending()) {
        ++v9x_hal->d3d_diagnostics.draws_flip_waited;
        if (v9x_flip_wait_done() == V9X_FLIP_WAIT_TIMEOUT) {
            ++v9x_hal->d3d_diagnostics.draws_flip_wait_timeouts;
        }
    }
    slot->dirty = 0ul;
    /* Drawn into a texture's level: its tiled copy is stale. */
    v9x_d3d_ga102_mip_written(slot->owner);
    return v9x_d3d_ga102_copy(&slot->tiled, &slot->linear, slot->bytes,
                              slot->bytes, slot->linear.width,
                              slot->linear.height);
}

/* ddhal_internal.h. The engine being gone, or the mode, what was drawn is
 * gone with it. */
int v9x_d3d_ga102_resolve(void)
{
    DWORD index;
    int ok = 1;

    for (index = 0ul; index < V9X_GA102_VM_SLOTS; ++index) {
        if (v9x_d3d_ga102_slots[index].dirty != 0ul) {
            /* Forgets every slot itself when they no longer hold. */
            if (!v9x_d3d_ga102_begin()) {
                v9x_d3d_ga102_forget_targets();
                return 0;
            }
            if (!v9x_d3d_ga102_flush(&v9x_d3d_ga102_slots[index])) {
                ok = 0;
            }
        }
    }
#ifdef V9X_GA102_AS_GF108
    /* DirectDraw's copies come behind it on the one channel, and whoever
     * lets the CPU in waits for that channel (eng_gf108.c). */
    return ok;
}
#else
    /* Textures too: the CPU may be about to write one a draw still reads. */
    return v9x_ga102_3d_idle() && ok;
}

/*
 * The CPU converted a flipped page after waiting for its drawing: 3 ms of
 * waiting and 2 to 3 of converting in each of Half-Life's 1024x768 frames
 * (docs\decisions\2026-12-28-ga102-half-life-frame-time.md). The engine
 * has the picture and the screen both in its own memory.
 */
int v9x_d3d_ga102_can_show(DWORD offset)
{
    const V9X_D3D_GA102_SLOT *slot;

    if (v9x_hal == 0 || v9x_hal->convert_screen == 0ul ||
        !v9x_d3d_ga102_ready() || offset == V9X_D3D_GA102_NONE ||
        v9x_hal->convert_pitch * v9x_hal->fb.height >
            V9X_GA102_VM_SCREEN_BYTES) {
        return 0;
    }
    slot = v9x_d3d_ga102_slot_of(offset);
    return slot != 0 && slot->dirty != 0ul &&
           slot->linear.width == v9x_hal->fb.width &&
           slot->linear.height == v9x_hal->fb.height &&
           slot->linear.pitch == v9x_hal->fb.pitch &&
           slot->bytes == v9x_hal->fb.bits_per_pixel >> 3 &&
           v9x_hal->convert_bits == 32ul;
}

int v9x_d3d_ga102_show(DWORD offset, DWORD front)
{
    struct v9x_ga102_d3d_surface screen;
    struct v9x_ga102_d3d_surface page;
    V9X_D3D_GA102_SLOT *slot;

    /* begin may find a new mode or a new load, whose slots are empty. */
    if (!v9x_d3d_ga102_can_show(offset) || !v9x_d3d_ga102_begin() ||
        !v9x_d3d_ga102_can_show(offset) || !v9x_ga102_3d_pace()) {
        return 0;
    }
    slot = v9x_d3d_ga102_slot_of(offset);
    /* The page too, since GDI and a screenshot read it. Everything of ours
     * that hands it to the CPU waits for the engine first. */
    page = slot->linear;
    page.address = V9X_GA102_VM_WINDOW + front;
    if (front == offset ? !v9x_d3d_ga102_flush(slot) :
        !v9x_d3d_ga102_copy(&slot->tiled, &page, slot->bytes, slot->bytes,
                            page.width, page.height)) {
        return 0;
    }
    screen.address = V9X_GA102_VM_SCREEN;
    screen.pitch = v9x_hal->convert_pitch;
    screen.width = v9x_hal->fb.width;
    screen.height = v9x_hal->fb.height;
    screen.tiled = 0ul;
    screen.block = 0ul;
    return v9x_d3d_ga102_copy(&slot->tiled, &screen, slot->bytes, 4ul,
                              screen.width, screen.height);
}
#endif

void v9x_d3d_ga102_target_written(DWORD offset)
{
    V9X_D3D_GA102_SLOT *slot = v9x_d3d_ga102_slot_of(offset);

    if (slot != 0) {
        if (slot->dirty != 0ul) {
            (void)v9x_d3d_ga102_resolve();
        }
        slot->owner = V9X_D3D_GA102_NONE;
    }
}

/* The first of the slots a target of total bytes should have, with nothing
 * in any of them. Null when what was in one could not be given back. */
static V9X_D3D_GA102_SLOT *v9x_d3d_ga102_empty_slots(DWORD total)
{
    v9x_u32 stamps[V9X_GA102_VM_SLOTS];
    v9x_u32 spans[V9X_GA102_VM_SLOTS];
    V9X_D3D_GA102_SLOT *slot;
    DWORD need = (total + V9X_GA102_VM_SLOT_BYTES - 1ul) /
                 V9X_GA102_VM_SLOT_BYTES;
    DWORD first;
    DWORD index;

    for (index = 0ul; index < V9X_GA102_VM_SLOTS; ++index) {
        slot = &v9x_d3d_ga102_slots[index];
        stamps[index] = slot->stamp;
        spans[index] = v9x_d3d_ga102_slot_owned(slot) ? slot->span : 0ul;
    }
    first = v9x_ga102_d3d_slots_pick(stamps, spans, V9X_GA102_VM_SLOTS, need);
    if (first == V9X_GA102_VM_SLOTS) {
        return 0;
    }
    for (index = 0ul; index < first + need; ++index) {
        slot = &v9x_d3d_ga102_slots[index];
        if (spans[index] != 0ul && index + spans[index] > first) {
            if (!v9x_d3d_ga102_flush(slot)) {
                return 0;
            }
            slot->owner = V9X_D3D_GA102_NONE;
        }
    }
    v9x_d3d_ga102_slots[first].span = need;
    return &v9x_d3d_ga102_slots[first];
}

/*
 * The slot for a target of bytes a pixel: the one that holds it, else the one
 * longest unused, given back and, unless all of it is about to be cleared,
 * loaded. A target of floats may take several in a row.
 */
static V9X_D3D_GA102_SLOT *v9x_d3d_ga102_take_slot(
    const V9X_R3D_SURFACE *target, DWORD bytes, int load)
{
    V9X_D3D_GA102_SLOT *slot = v9x_d3d_ga102_slot_of(target->offset);
    v9x_u32 pitch;
    v9x_u32 block;
    v9x_u32 total;

    if (slot != 0) {
        if (slot->linear.width == target->width &&
            slot->linear.height == target->height &&
            slot->linear.pitch == target->pitch &&
            slot->bytes == bytes) {
            slot->stamp = ++v9x_d3d_ga102_stamp;
            return slot;
        }
        v9x_d3d_ga102_target_written(target->offset);
    }
    v9x_ga102_d3d_tiled(target->width, target->height, bytes, &pitch, &block,
                        &total);
    slot = v9x_d3d_ga102_empty_slots(total);
    if (slot == 0) {
        return 0;
    }
    slot->bytes = bytes;
    slot->linear.address = V9X_GA102_VM_WINDOW + target->offset;
    slot->linear.pitch = target->pitch;
    slot->linear.width = target->width;
    slot->linear.height = target->height;
    slot->linear.tiled = 0ul;
    slot->linear.block = 0ul;
    slot->tiled = slot->linear;
    slot->tiled.address = V9X_GA102_VM_COLOUR +
        (DWORD)(slot - v9x_d3d_ga102_slots) * V9X_GA102_VM_SLOT_BYTES;
    slot->tiled.tiled = 1ul;
    slot->tiled.pitch = pitch;
    slot->tiled.block = block;
    if (load &&
        !v9x_d3d_ga102_copy(&slot->linear, &slot->tiled, bytes, bytes,
                            slot->linear.width, slot->linear.height)) {
        return 0;
    }
    slot->owner = target->offset;
    slot->stamp = ++v9x_d3d_ga102_stamp;
    return slot;
}

/* ddhal_internal.h. The copy engine's fill, which this comes before, had
 * what was drawn written back, waited for, and loaded again by the next
 * draw, up to three passes over the target a clear. */
int v9x_d3d_ga102_colour_fill(const V9X_DD_SURFACE_LCL *surface, DWORD layout,
                              LONG x1, LONG y1, LONG x2, LONG y2,
                              DWORD pixel)
{
    v9x_u32 words[96];
    v9x_u32 rgba[4];
    struct v9x_ga102_push push;
    struct v9x_ga102_rect rect;
    V9X_R3D_SURFACE target;
    V9X_D3D_GA102_SLOT *slot;
    DWORD format = v9x_d3d_ga102_target_format(layout);
    DWORD bytes = v9x_ga102_d3d_texel_bytes(format);

    if (format == V9X_GA102_D3D_TEX_NONE || surface == 0 ||
        surface->lpGbl == 0 || x1 < 0l || y1 < 0l || x2 <= x1 ||
        y2 <= y1 || surface->lpGbl->lPitch <= 0l) {
        return 0;
    }
    target.offset = v9x_surface_offset(surface);
    target.pitch = (DWORD)surface->lpGbl->lPitch;
    target.width = (DWORD)surface->lpGbl->wWidth;
    target.height = (DWORD)surface->lpGbl->wHeight;
    /* One the engine could not copy back is not taken. */
    if (target.offset == V9X_D3D_GA102_NONE ||
        ((target.offset | target.pitch) &
         (V9X_D3D_GA102_TARGET_ALIGN - 1ul)) != 0ul ||
        target.width > V9X_D3D_GA102_TARGET_SIDE_MAX ||
        target.height > V9X_D3D_GA102_TARGET_SIDE_MAX ||
        target.pitch < target.width * bytes || (DWORD)x2 > target.width ||
        (DWORD)y2 > target.height || !v9x_d3d_ga102_ready() ||
        !v9x_d3d_ga102_begin()) {
        return 0;
    }
    rect.x0 = (v9x_u32)x1;
    rect.y0 = (v9x_u32)y1;
    rect.x1 = (v9x_u32)x2;
    rect.y1 = (v9x_u32)y2;
    slot = v9x_d3d_ga102_take_slot(&target, bytes,
                                   rect.x0 != 0ul || rect.y0 != 0ul ||
                                   rect.x1 != target.width ||
                                   rect.y1 != target.height);
    if (slot == 0) {
        return 0;
    }
    /* A float target's pixel comes as an A8R8G8B8 one. */
    v9x_d3d_ga102_clear_colour(
        pixel, format == V9X_GA102_D3D_TEX_R5G6B5 ? 2ul : 4ul, rgba);
    v9x_ga102_push_init(&push, words, sizeof(words) / sizeof(words[0]));
    if (v9x_ga102_d3d_push_clear_colour(&push, &slot->tiled, format, &rect,
                                        rgba) != V9X_STATUS_OK ||
        !v9x_d3d_ga102_send(&push, 0)) {
        /* It may hold nothing: what was in it is given back first. */
        v9x_d3d_ga102_target_written(target.offset);
        return 0;
    }
    slot->dirty = 1ul;
    return 1;
}

static V9X_D3D_GA102_DEPTH *v9x_d3d_ga102_depth_at(DWORD offset)
{
    DWORD index;

    for (index = 0ul; index < V9X_GA102_VM_SLOTS; ++index) {
        if (v9x_d3d_ga102_depths[index].used != 0ul &&
            v9x_d3d_ga102_depths[index].offset == offset) {
            return &v9x_d3d_ga102_depths[index];
        }
    }
    return 0;
}

/* ---- The draw. ---- */

/* A cube's copy brought up to date, what was drawn into its faces first.
 * 0 when it could not be, or a face is gone. */
static int v9x_d3d_ga102_cube_copy(V9X_D3D_GA102_MIP *first)
{
    V9X_D3D_GA102_SLOT *slot;
    V9X_D3D_GA102_MIP *mip;
    DWORD face;
    DWORD level;

    for (face = 0ul; face < V9X_GA102_D3D_CUBE_FACES; ++face) {
        mip = first + face;
        if (mip->used == 0ul || mip->cube != face + 1ul ||
            mip->pool_offset < first->pool_offset) {
            return 0;
        }
        for (level = 0ul; level < mip->levels; ++level) {
            slot = v9x_d3d_ga102_slot_of(mip->linear[level]);
            if (slot != 0 && !v9x_d3d_ga102_flush(slot)) {
                return 0;
            }
        }
        if (!v9x_d3d_ga102_mip_copy(mip)) {
            return 0;
        }
    }
    return 1;
}

/* The bound texture as the map takes it. update: its copies are brought up
 * to date, for a draw rather than a question. */
static void v9x_d3d_ga102_resolve_texture(const V9X_R3D_TEXTURE *sampler,
                                          int update,
                                          V9X_D3D_GA102_TEXTURE *texture)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)sampler->object;
    V9X_D3D_GA102_SLOT *slot;
    V9X_D3D_GA102_MIP *mip;
    DWORD bytes = 0ul;
    DWORD offset;

    texture->format = V9X_GA102_D3D_TEX_NONE;
    texture->has_key = 0ul;
    texture->key = 0ul;
    texture->tiled_address = 0ul;
    texture->tiled_levels = 0ul;
    texture->tiled_block = 0ul;
    texture->cube = 0ul;
    texture->depth = 0ul;
    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        surface->lpGbl->lPitch <= 0l) {
        return;
    }
    offset = v9x_surface_sample_offset(surface);
    if (offset == V9X_D3D_GA102_NONE) {
        return;
    }
    texture->format = v9x_d3d_ga102_format_of(surface, &bytes);
    texture->width = (DWORD)surface->lpGbl->wWidth;
    texture->height = (DWORD)surface->lpGbl->wHeight;
    texture->pitch = (DWORD)surface->lpGbl->lPitch;
    texture->address = V9X_GA102_VM_WINDOW + offset;
    if ((surface->dwFlags & V9X_DDRAWISURF_HASCKEYSRCBLT) != 0ul) {
        texture->has_key = 1ul;
        texture->key = surface->ddckCKSrcBltLow;
    }
    if (texture->format == V9X_GA102_D3D_TEX_NONE) {
        return;
    }
    slot = v9x_d3d_ga102_slot_of(offset);
    if (update && slot != 0) {
        (void)v9x_d3d_ga102_flush(slot);
    }
    mip = v9x_d3d_ga102_mip_at(offset);
    if (mip != 0 && mip->spare != 0ul &&
        !v9x_d3d_ga102_spare_holds(mip, surface, bytes)) {
        v9x_d3d_ga102_mip_release(mip);
        mip = 0;
    }
    if (mip == 0 && update && slot == 0 &&
        !V9X_GA102_D3D_TEX_IS_DXT(texture->format)) {
        mip = v9x_d3d_ga102_mip_spare((V9X_DD_SURFACE_LCL *)sampler->object,
                                      offset, bytes);
    }
    /* +X's top is the surface a stage names; another face alone is an
     * ordinary texture. */
    if (mip != 0 && mip->cube == 1ul) {
        texture->cube = 1ul;
    }
    if (mip != 0) {
        texture->depth = mip->depth;
    }
    if (mip != 0 &&
        (!update || (texture->cube != 0ul ? v9x_d3d_ga102_cube_copy(mip) :
                                            v9x_d3d_ga102_mip_copy(mip)))) {
        texture->tiled_address = V9X_GA102_VM_POOL + mip->pool_offset;
        texture->tiled_levels = mip->levels;
        texture->tiled_block = mip->blocks[0];
    }
}

/* size may be 0; it takes unit 0's width and height when the draw samples
 * points from it, else zeros. */
static v9x_u32 v9x_d3d_ga102_map(const V9X_R3D_DRAW *draw, int update,
                                 const V9X_D3D_GA102_VIEW *view,
                                 struct v9x_ga102_d3d_state *state,
                                 v9x_u32 *headers, v9x_u32 *samplers,
                                 v9x_u32 *size)
{
    V9X_D3D_GA102_TEXTURE texture[2];

    texture[0].format = V9X_GA102_D3D_TEX_NONE;
    texture[1].format = V9X_GA102_D3D_TEX_NONE;
    if (draw->texture.object != 0) {
        v9x_d3d_ga102_resolve_texture(&draw->texture, update, &texture[0]);
    }
    if (draw->texcoords1 != 0 && draw->texture1.object != 0) {
        v9x_d3d_ga102_resolve_texture(&draw->texture1, update, &texture[1]);
    }
    if (size != 0) {
        size[0] = 0ul;
        size[1] = 0ul;
        if (draw->texture.object != 0 &&
            draw->texture.mag_filter == V9X_R3D_FILTER_NEAREST &&
            draw->texture.min_filter == V9X_R3D_FILTER_NEAREST) {
            size[0] = texture[0].width;
            size[1] = texture[0].height;
        }
    }
    return v9x_d3d_ga102_map_draw(draw, texture, view, state, headers,
                                  samplers);
}

static int v9x_d3d_ga102_accepts(const V9X_R3D_DRAW *draw)
{
    struct v9x_ga102_d3d_state state;
    v9x_u32 headers[2ul * V9X_GA102_TABLE_WORDS];
    v9x_u32 samplers[2ul * V9X_GA102_TABLE_WORDS];
    v9x_u32 reason;

    if (draw == 0 || v9x_hal == 0) {
        return 0;
    }
    reason = v9x_d3d_ga102_map(draw, 0, 0, &state, headers, samplers, 0);
    if (reason != V9X_D3D_GA102_REFUSE_NONE && reason < 20ul) {
        ++v9x_hal->d3d_diagnostics.m64_accept_policy[reason];
    }
    return reason == V9X_D3D_GA102_REFUSE_NONE;
}

/* A refused draw by reason, in the shared policy counters (V9XTRACE's
 * M64PolicyNN), as the other engines count their own. */
static void v9x_d3d_ga102_count_refusal(const V9X_R3D_DRAW *draw,
                                        v9x_u32 reason)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;

    diagnostics->m64_policy_last = reason;
    if (reason < 20ul) {
        ++diagnostics->m64_policy_counts[reason];
    }
    if (reason == V9X_D3D_GA102_REFUSE_TEXTURE_OP &&
        draw->texture.op < 32ul) {
        diagnostics->m64_texop_refused_mask |= 1ul << draw->texture.op;
    }
    if (reason == V9X_D3D_GA102_REFUSE_BLEND) {
        diagnostics->blend_last_pair =
            (draw->src_blend << 16) | (draw->dst_blend & 0xfffful);
    }
}

static int v9x_d3d_ga102_guard(const V9X_R3D_VERTEX *triangle)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;
    DWORD index;

    for (index = 0ul; index < 6ul; ++index) {
        convert.value = (index & 1ul) == 0ul ? triangle[index >> 1].sx
                                             : triangle[index >> 1].sy;
        if ((convert.bits & V9X_D3D_GA102_EXPONENT_MASK) ==
                V9X_D3D_GA102_EXPONENT_MASK ||
            !(convert.value >= -V9X_D3D_GA102_GUARD &&
              convert.value < V9X_D3D_GA102_GUARD)) {
            return 0;
        }
    }
    return 1;
}

/* Where a draw's parts go in its piece of the stream, in bytes: the words
 * first, everything on 256. */
#define V9X_D3D_GA102_AT_VC          1280ul
#define V9X_D3D_GA102_AT_PC          1536ul
#define V9X_D3D_GA102_AT_HEADERS     1792ul
#define V9X_D3D_GA102_AT_SAMPLERS    1920ul
#define V9X_D3D_GA102_AT_VERTICES    2048ul
#define V9X_D3D_GA102_UV1_BYTES      8ul
/* A pixel shader's stages, whose tables just fit before the vertices, as
 * its constants do before the tables. */
#define V9X_D3D_GA102_STAGES         4ul
/* With both coordinate pairs 120 bytes a triangle: 247,808 of a segment's
 * 262,144. */
#define V9X_D3D_GA102_CHUNK_TRIANGLES 2048ul
/* 336 bytes a triangle: 260,096. */
#define V9X_D3D_GA102_CHUNK_WIDE     768ul

/* Where the pixel program's constants, the tables and the vertices are: a
 * DirectX 9 shader's sixteen samplers and longer constants want more. */
typedef struct v9x_d3d_ga102_layout {
    DWORD headers;
    DWORD samplers;
    DWORD vertices;
} V9X_D3D_GA102_LAYOUT;

static const V9X_D3D_GA102_LAYOUT v9x_d3d_ga102_layout = {
    V9X_D3D_GA102_AT_HEADERS, V9X_D3D_GA102_AT_SAMPLERS,
    V9X_D3D_GA102_AT_VERTICES
};

#ifndef V9X_GA102_AS_GF108
#define V9X_D3D_GA102_AT_HEADERS9    2176ul
#define V9X_D3D_GA102_AT_SAMPLERS9   2688ul
#define V9X_D3D_GA102_AT_VERTICES9   3200ul
/* 576 bytes a triangle: 261,248. */
#define V9X_D3D_GA102_CHUNK_WIDE9    448ul

static const V9X_D3D_GA102_LAYOUT v9x_d3d_ga102_layout9 = {
    V9X_D3D_GA102_AT_HEADERS9, V9X_D3D_GA102_AT_SAMPLERS9,
    V9X_D3D_GA102_AT_VERTICES9
};

/* The same tables past pixel shader 3.0's constants, 3,456 bytes further on
 * than 2.0's. */
#define V9X_D3D_GA102_AT_LATER30     3456ul
#define V9X_D3D_GA102_CHUNK_WIDE30   440ul

static const V9X_D3D_GA102_LAYOUT v9x_d3d_ga102_layout30 = {
    V9X_D3D_GA102_AT_HEADERS9 + V9X_D3D_GA102_AT_LATER30,
    V9X_D3D_GA102_AT_SAMPLERS9 + V9X_D3D_GA102_AT_LATER30,
    V9X_D3D_GA102_AT_VERTICES9 + V9X_D3D_GA102_AT_LATER30
};

typedef char v9x_d3d_ga102_assert_tables9[
    (V9X_D3D_GA102_AT_PC + V9X_GA102_PS20_C_WORDS * 4ul <=
     V9X_D3D_GA102_AT_HEADERS9 &&
     V9X_D3D_GA102_AT_HEADERS9 + V9X_R3D_SHADER9_SAMPLERS *
     V9X_GA102_TABLE_WORDS * 4ul <= V9X_D3D_GA102_AT_SAMPLERS9 &&
     V9X_D3D_GA102_AT_SAMPLERS9 + V9X_R3D_SHADER9_SAMPLERS *
     V9X_GA102_TABLE_WORDS * 4ul <= V9X_D3D_GA102_AT_VERTICES9 &&
     V9X_D3D_GA102_AT_VERTICES9 + V9X_D3D_GA102_CHUNK_WIDE9 * 3ul *
     V9X_GA102_D3D_WIDE9_BYTES <= V9X_GA102_STREAM_SEGMENT) ? 1 : -1];
typedef char v9x_d3d_ga102_assert_tables30[
    (V9X_D3D_GA102_AT_PC + V9X_GA102_PS20_C_MOST * 4ul <=
     V9X_D3D_GA102_AT_HEADERS9 + V9X_D3D_GA102_AT_LATER30 &&
     (V9X_D3D_GA102_AT_LATER30 & 0x7ful) == 0ul &&
     V9X_D3D_GA102_AT_VERTICES9 + V9X_D3D_GA102_AT_LATER30 +
     V9X_D3D_GA102_CHUNK_WIDE30 * 3ul * V9X_GA102_D3D_WIDE9_BYTES <=
     V9X_GA102_STREAM_SEGMENT) ? 1 : -1];
typedef char v9x_d3d_ga102_assert_wide9[
    (V9X_R3D_SHADER9_FLOATS * 4ul == V9X_GA102_D3D_WIDE9_BYTES &&
     V9X_R3D_SHADER9_SAMPLERS == V9X_GA102_PS20_SAMPLERS &&
     V9X_R3D_SHADER9_CONSTANTS >= V9X_GA102_PS30_CONSTANTS) ? 1 : -1];
#endif

typedef char v9x_d3d_ga102_assert_tables[
    (V9X_D3D_GA102_AT_HEADERS + V9X_D3D_GA102_STAGES *
     V9X_GA102_TABLE_WORDS * 4ul <= V9X_D3D_GA102_AT_SAMPLERS &&
     V9X_D3D_GA102_AT_SAMPLERS + V9X_D3D_GA102_STAGES *
     V9X_GA102_TABLE_WORDS * 4ul <= V9X_D3D_GA102_AT_VERTICES &&
     V9X_D3D_GA102_AT_PC + V9X_GA102_PS11_C_WORDS * 4ul <=
     V9X_D3D_GA102_AT_HEADERS) ? 1 : -1];
typedef char v9x_d3d_ga102_assert_wide[
    (V9X_R3D_SHADER_FLOATS * 4ul == V9X_GA102_D3D_WIDE_BYTES &&
     V9X_R3D_SHADER_STAGES == V9X_D3D_GA102_STAGES) ? 1 : -1];
typedef char v9x_d3d_ga102_assert_words[
    ((V9X_GA102_D3D_DRAW_WORDS + V9X_GA102_3D_RELEASE_WORDS) * 4ul <=
     V9X_D3D_GA102_AT_VC) ? 1 : -1];
typedef char v9x_d3d_ga102_assert_vertex[
    sizeof(V9X_R3D_VERTEX) == V9X_GA102_VERTEX_BYTES ? 1 : -1];

/* A vertex's 1/w, as bits. One that is not above zero, or not a number, is
 * taken as 1: the hardware divides by it. */
static v9x_u32 v9x_d3d_ga102_rhw(v9x_u32 rhw)
{
    if (rhw == 0ul || (rhw & V9X_D3D_GA102_SIGN) != 0ul ||
        (rhw & V9X_D3D_GA102_EXPONENT_MASK) == V9X_D3D_GA102_EXPONENT_MASK) {
        return V9X_D3D_GA102_ONE;
    }
    return rhw;
}

/* One triangle at out, and its second coordinate pairs at uv_out. */
static void v9x_d3d_ga102_write_triangle(volatile DWORD *out,
                                         const V9X_R3D_VERTEX *triangle,
                                         volatile DWORD *uv_out,
                                         const float *uv1)
{
    const v9x_u32 *from = (const v9x_u32 *)triangle;
    DWORD vertex;
    DWORD index;
    v9x_u32 rhw;

    for (vertex = 0ul; vertex < 3ul; ++vertex) {
        rhw = v9x_d3d_ga102_rhw(from[3]);
        for (index = 0ul; index < V9X_GA102_VERTEX_BYTES / 4ul; ++index) {
            out[index] = index == 3ul ? rhw : from[index];
        }
        from += V9X_GA102_VERTEX_BYTES / 4ul;
        out += V9X_GA102_VERTEX_BYTES / 4ul;
    }
    if (uv_out != 0) {
        from = (const v9x_u32 *)uv1;
        for (index = 0ul; index < 6ul; ++index) {
            uv_out[index] = from[index];
        }
    }
}

/*
 * A batch's piece of the stream with its vertices in it, sent: what both
 * kinds of draw share. constants is the pixel program's, of count words;
 * parts has the vertices' count, coordinates (from the piece's start) and
 * a pixel shader's fields. 0 when it could not be sent.
 */
static int v9x_d3d_ga102_send_batch(const V9X_R3D_DRAW *draw,
                                    const struct v9x_ga102_d3d_state *state,
                                    const V9X_D3D_GA102_LAYOUT *at,
                                    volatile DWORD *memory, DWORD address,
                                    struct v9x_ga102_d3d_parts *parts,
                                    const v9x_u32 *constants, DWORD count,
                                    const v9x_u32 *headers,
                                    const v9x_u32 *samplers, DWORD tables,
                                    DWORD vertex, DWORD pixel)
{
    v9x_u32 words[V9X_GA102_D3D_DRAW_WORDS + V9X_GA102_3D_RELEASE_WORDS];
    v9x_u32 viewport[V9X_GA102_D3D_VC_WORDS];
    struct v9x_ga102_push push;
    DWORD index;

    v9x_ga102_d3d_vertex_constants(viewport, state->target.width,
                                   state->target.height,
                                   draw->centre_offset);
    for (index = 0ul; index < V9X_GA102_D3D_VC_WORDS; ++index) {
        memory[V9X_D3D_GA102_AT_VC / 4ul + index] = viewport[index];
    }
    for (index = 0ul; index < count; ++index) {
        memory[V9X_D3D_GA102_AT_PC / 4ul + index] = constants[index];
    }
    for (index = 0ul; index < tables * V9X_GA102_TABLE_WORDS; ++index) {
        memory[at->headers / 4ul + index] = headers[index];
        memory[at->samplers / 4ul + index] = samplers[index];
    }

    parts->vertex_program = v9x_d3d_ga102_program_address(vertex);
    parts->pixel_program = v9x_d3d_ga102_program_address(pixel);
    parts->vertex_constants = address + V9X_D3D_GA102_AT_VC;
    parts->pixel_constants = address + V9X_D3D_GA102_AT_PC;
    parts->headers = address + at->headers;
    parts->samplers = address + at->samplers;
    parts->vertices = address + at->vertices;
    parts->coordinates += address;
    v9x_ga102_push_init(&push, words, sizeof(words) / sizeof(words[0]));
    if (v9x_ga102_d3d_push_draw(&push, state, parts,
                                &v9x_d3d_ga102_programs[vertex].program,
                                &v9x_d3d_ga102_programs[pixel].program) !=
        V9X_STATUS_OK) {
        v9x_d3d_ga102_count_refusal(draw, V9X_D3D_GA102_REFUSE_STATE);
        return 0;
    }
    if (!v9x_ga102_3d_submit(memory, address, &push, 0)) {
        v9x_d3d_ga102_count_refusal(draw, V9X_D3D_GA102_REFUSE_OVERFLOW);
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

/* What a combine's program reads. */
static void v9x_d3d_ga102_combine_constants(
    const struct v9x_ga102_d3d_state *state,
    v9x_u32 constants[V9X_GA102_D3D_PC_WORDS])
{
    DWORD index;

    for (index = 0ul; index < V9X_GA102_D3D_PC_WORDS; ++index) {
        constants[index] = 0ul;
    }
    for (index = 0ul; index < state->combine.units; ++index) {
        constants[V9X_GA102_D3D_PC_HANDLE + index] =
            V9X_GA102_TEXTURE_HANDLE(index, index);
    }
    for (index = 0ul; index < 3ul; ++index) {
        constants[V9X_GA102_D3D_PC_FOG + index] = state->fog[index];
    }
    for (index = 0ul; index < 4ul; ++index) {
        constants[V9X_GA102_D3D_PC_KEY + index] = state->key[index];
    }
}

/* One batch, its state already mapped. 0 when it could not be sent. */
static int v9x_d3d_ga102_batch(const V9X_R3D_DRAW *draw,
                               const struct v9x_ga102_d3d_state *state,
                               const v9x_u32 *headers,
                               const v9x_u32 *samplers,
                               const v9x_u32 *size, DWORD pixel,
                               const V9X_R3D_VERTEX *vertices,
                               const float *uv1, DWORD triangles)
{
    v9x_u32 constants[V9X_GA102_D3D_PC_WORDS];
    struct v9x_ga102_d3d_parts parts;
    volatile DWORD *memory;
    volatile DWORD *out;
    volatile DWORD *uv_out = 0;
    DWORD vertex = state->combine.units == 2ul ? 1ul : 0ul;
    DWORD address;
    DWORD bytes = V9X_D3D_GA102_AT_VERTICES +
                  triangles * 3ul * V9X_GA102_VERTEX_BYTES;
    V9X_R3D_VERTEX flat[3];
    DWORD index;

    parts.coordinates = bytes;
    if (vertex != 0ul) {
        bytes += triangles * 3ul * V9X_D3D_GA102_UV1_BYTES;
    }
    if (!v9x_ga102_3d_take(bytes, &memory, &address)) {
        return 0;
    }
    out = memory + V9X_D3D_GA102_AT_VERTICES / 4ul;
    if (vertex != 0ul) {
        uv_out = memory + parts.coordinates / 4ul;
    }
    parts.wide = 0ul;
    parts.tables = 0ul;
    parts.constant_bytes = 0ul;
    parts.count = 0ul;
    for (index = 0ul; index < triangles; ++index) {
        if (!v9x_d3d_ga102_guard(&vertices[index * 3ul])) {
            v9x_d3d_ga102_count_refusal(draw, V9X_D3D_GA102_DROP_GUARD);
            continue;
        }
        v9x_d3d_ga102_screen_triangle(flat, &vertices[index * 3ul], size[0],
                                      size[1]);
        v9x_d3d_ga102_write_triangle(
            out + parts.count * (V9X_GA102_VERTEX_BYTES / 4ul), flat,
            uv_out != 0 ? uv_out + parts.count * 2ul : 0,
            uv1 != 0 ? uv1 + index * 6ul : 0);
        parts.count += 3ul;
    }
    if (parts.count == 0ul) {
        return 1;
    }

    v9x_d3d_ga102_combine_constants(state, constants);
    return v9x_d3d_ga102_send_batch(draw, state, &v9x_d3d_ga102_layout,
                                    memory, address, &parts,
                                    constants, V9X_GA102_D3D_PC_WORDS,
                                    headers, samplers, state->combine.units,
                                    vertex, pixel);
}

/* The surfaces a draw goes to: its target's slot, brought up to date, and
 * its Z buffer's. Null, and counted, when it has no slot. */
static V9X_D3D_GA102_SLOT *v9x_d3d_ga102_take_view(const V9X_R3D_DRAW *draw,
                                                   V9X_D3D_GA102_VIEW *view)
{
    V9X_D3D_GA102_SLOT *slot;
    const V9X_D3D_GA102_DEPTH *depth = 0;

    if (!v9x_d3d_ga102_begin()) {
        v9x_d3d_ga102_count_refusal(draw, V9X_D3D_GA102_REFUSE_STATE);
        return 0;
    }
    slot = v9x_d3d_ga102_take_slot(
        &draw->target,
        v9x_ga102_d3d_texel_bytes(
            v9x_d3d_ga102_target_format(draw->target.format)), 1);
    if (slot == 0) {
        v9x_d3d_ga102_count_refusal(draw, V9X_D3D_GA102_REFUSE_TARGET);
        return 0;
    }
    if ((draw->depth_enable != 0ul || draw->stencil.enable != 0ul) &&
        draw->depth.object != 0) {
        depth = v9x_d3d_ga102_depth_at(draw->depth.offset);
    }
    view->colour = slot->tiled;
    view->zeta = slot->tiled;
    view->zeta_bytes = 4ul;
    view->with_zeta = 0ul;
    if (depth != 0) {
        view->zeta = depth->tiled;
        view->zeta_bytes = depth->bytes;
        view->with_zeta = 1ul;
    }
    return slot;
}

static int v9x_d3d_ga102_draw_body(const V9X_R3D_DRAW *draw,
                                   const V9X_R3D_VERTEX *vertices,
                                   DWORD triangle_count)
{
    struct v9x_ga102_d3d_state state;
    v9x_u32 headers[2ul * V9X_GA102_TABLE_WORDS];
    v9x_u32 samplers[2ul * V9X_GA102_TABLE_WORDS];
    v9x_u32 size[2];
    V9X_D3D_GA102_VIEW view;
    V9X_D3D_GA102_SLOT *slot;
    const float *uv1 = draw->texcoords1;
    v9x_u32 reason;
    DWORD pixel;
    DWORD chunk;

    /* Whether it can be drawn at all, before a slot is loaded for it. */
    reason = v9x_d3d_ga102_map(draw, 0, 0, &state, headers, samplers, 0);
    if (reason != V9X_D3D_GA102_REFUSE_NONE) {
        v9x_d3d_ga102_count_refusal(draw, reason);
        return 0;
    }
    slot = v9x_d3d_ga102_take_view(draw, &view);
    if (slot == 0) {
        return 0;
    }
    reason = v9x_d3d_ga102_map(draw, 1, &view, &state, headers, samplers,
                               size);
    if (reason != V9X_D3D_GA102_REFUSE_NONE) {
        v9x_d3d_ga102_count_refusal(draw, reason);
        return 0;
    }
    pixel = v9x_d3d_ga102_pixel_program(&state.combine);
    if (pixel == V9X_D3D_GA102_PROGRAMS) {
        v9x_d3d_ga102_count_refusal(draw, V9X_D3D_GA102_REFUSE_PROGRAMS);
        return 0;
    }
    slot->dirty = 1ul;
    while (triangle_count != 0ul) {
        chunk = triangle_count > V9X_D3D_GA102_CHUNK_TRIANGLES ?
                V9X_D3D_GA102_CHUNK_TRIANGLES : triangle_count;
        if (!v9x_d3d_ga102_batch(draw, &state, headers, samplers, size, pixel,
                                 vertices, uv1, chunk)) {
            return 0;
        }
        vertices += chunk * 3ul;
        if (uv1 != 0) {
            uv1 += chunk * 6ul;
        }
        triangle_count -= chunk;
    }
    return 1;
}

static int v9x_d3d_ga102_draw(const V9X_R3D_DRAW *draw,
                              const V9X_R3D_VERTEX *vertices,
                              DWORD triangle_count)
{
    DWORD started;
    int drawn;

    if (draw == 0 || vertices == 0 || triangle_count == 0ul ||
        v9x_hal == 0) {
        return 0;
    }
    started = V9X_TIME_BEGIN();
    drawn = v9x_d3d_ga102_draw_body(draw, vertices, triangle_count);
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return drawn;
}

/* ---- The draw under a pixel shader. ---- */

/*
 * DirectX 8's pixel shaders, slice 2 of docs\plans\nvidia-ga102-dx8-dx9.md:
 * ga102_ps11.c's programs behind the wide vertex program. The target, Z,
 * blend and alpha test are the fixed-function map's, asked about a copy of
 * the draw without its textures; the fog is the program's own.
 *
 * A lookup with three coordinates into a bound texture that is no cube
 * would be a volume's, which is not placed here: refused.
 *
 * The core marks no stage a cube: the engine knows one by where it put it.
 */

/* Static, as HAL stacks are small. */
static V9X_R3D_DRAW v9x_d3d_ga102_plain;

static void v9x_d3d_ga102_plain_draw(const V9X_R3D_DRAW *draw)
{
    v9x_d3d_ga102_plain = *draw;
    v9x_d3d_ga102_plain.texture.object = 0;
    v9x_d3d_ga102_plain.texture.levels = 0;
    v9x_d3d_ga102_plain.texture1.object = 0;
    v9x_d3d_ga102_plain.texture1.levels = 0;
    v9x_d3d_ga102_plain.texcoords1 = 0;
    v9x_d3d_ga102_plain.specular_enable = 0ul;
    v9x_d3d_ga102_plain.fog_enable = 0ul;
    v9x_d3d_ga102_plain.color_key_enable = 0ul;
}

/* The stages the shader samples into their table entries, an empty one for
 * the rest; *bound the stages with a texture, *cubes those with a cube. A
 * refusal's reason. */
static v9x_u32 v9x_d3d_ga102_map_stages(const V9X_R3D_SHADER *shader,
                                        v9x_u32 *headers, v9x_u32 *samplers,
                                        v9x_u32 *bound, v9x_u32 *cubes)
{
    V9X_D3D_GA102_TEXTURE texture;
    const V9X_PS11_INST *inst;
    v9x_u32 reason;
    DWORD index;

    *bound = 0ul;
    *cubes = 0ul;
    for (index = 0ul; index < V9X_D3D_GA102_STAGES * V9X_GA102_TABLE_WORDS;
         ++index) {
        headers[index] = 0ul;
        samplers[index] = 0ul;
    }
    for (index = 0ul; index < V9X_D3D_GA102_STAGES; ++index) {
        if ((shader->program->samples & (1ul << index)) == 0ul ||
            shader->texture[index].object == 0) {
            continue;
        }
        v9x_d3d_ga102_resolve_texture(&shader->texture[index], 1, &texture);
        reason = v9x_d3d_ga102_map_texture(
            &shader->texture[index], &texture,
            headers + index * V9X_GA102_TABLE_WORDS,
            samplers + index * V9X_GA102_TABLE_WORDS);
        if (reason != V9X_D3D_GA102_REFUSE_NONE) {
            return reason;
        }
        *bound |= 1ul << index;
        if (texture.cube != 0ul) {
            *cubes |= 1ul << index;
        }
    }
    for (index = 0ul; index < shader->program->count; ++index) {
        inst = &shader->program->inst[index];
        if ((inst->op == V9X_PS11_TEXM3X3TEX ||
             inst->op == V9X_PS11_TEXM3X3SPEC ||
             inst->op == V9X_PS11_TEXM3X3VSPEC) &&
            (*bound & ~*cubes & (1ul << inst->dst_reg)) != 0ul) {
            return V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE;
        }
    }
    return V9X_D3D_GA102_REFUSE_NONE;
}

/* What a run of a pixel shader's triangles is drawn with. */
typedef struct v9x_d3d_ga102_run {
    const V9X_R3D_DRAW *draw;
    struct v9x_ga102_d3d_state state;
    const V9X_D3D_GA102_LAYOUT *at;
    const v9x_u32 *headers;
    const v9x_u32 *samplers;
    DWORD tables;
    const v9x_u32 *constants;
    DWORD constant_words;
    DWORD floats;           /* a vertex's */
    DWORD chunk;            /* triangles a batch */
    DWORD vertex;
    DWORD pixel;
    /* What the pixel program is of: one shader and what of the draw it
     * depends on, or neither, the state's combine. */
    const V9X_R3D_SHADER9 *shader9;
    struct v9x_ga102_ps20_desc desc9;
    const V9X_R3D_SHADER *shader11;
    struct v9x_ga102_ps11_desc desc11;
} V9X_D3D_GA102_RUN;

static DWORD v9x_d3d_ga102_run_program(const V9X_D3D_GA102_RUN *run)
{
#ifndef V9X_GA102_AS_GF108
    if (run->shader9 != 0) {
        return v9x_d3d_ga102_shader9_program(run->shader9, &run->desc9);
    }
#endif
    if (run->shader11 != 0) {
        return v9x_d3d_ga102_shader_program(run->shader11, &run->desc11);
    }
    return v9x_d3d_ga102_pixel_program(&run->state.combine);
}

static int v9x_d3d_ga102_guard_wide(const float *triangle, DWORD floats)
{
    V9X_R3D_VERTEX corners[3];
    DWORD index;

    for (index = 0ul; index < 3ul; ++index) {
        corners[index].sx = triangle[index * floats];
        corners[index].sy = triangle[index * floats + 1ul];
    }
    return v9x_d3d_ga102_guard(corners);
}

/* One wide triangle at out. Corners that share one 1/w get 1, for the
 * reason v9x_d3d_ga102_screen_triangle gives. */
static void v9x_d3d_ga102_write_wide(volatile DWORD *out,
                                     const float *triangle, DWORD floats)
{
    const v9x_u32 *from = (const v9x_u32 *)triangle;
    DWORD vertex;
    DWORD index;
    v9x_u32 rhw;
    int flat = from[3] == from[floats + 3ul] &&
               from[3] == from[2ul * floats + 3ul];

    for (vertex = 0ul; vertex < 3ul; ++vertex) {
        rhw = flat ? V9X_D3D_GA102_ONE : v9x_d3d_ga102_rhw(from[3]);
        for (index = 0ul; index < floats; ++index) {
            out[index] = index == 3ul ? rhw : from[index];
        }
        from += floats;
        out += floats;
    }
}

/* One batch, its state already mapped. 0 when it could not be sent. */
static int v9x_d3d_ga102_batch_wide(const V9X_D3D_GA102_RUN *run,
                                    const float *vertices, DWORD triangles)
{
    struct v9x_ga102_d3d_parts parts;
    const float *triangle = vertices;
    volatile DWORD *memory;
    volatile DWORD *out;
    DWORD address;
    DWORD index;

    if (!v9x_ga102_3d_take(run->at->vertices +
                               triangles * 3ul * run->floats * 4ul,
                           &memory, &address)) {
        return 0;
    }
    out = memory + run->at->vertices / 4ul;
    parts.count = 0ul;
    for (index = 0ul; index < triangles; ++index) {
        if (v9x_d3d_ga102_guard_wide(triangle, run->floats)) {
            v9x_d3d_ga102_write_wide(out, triangle, run->floats);
            out += 3ul * run->floats;
            parts.count += 3ul;
        } else {
            v9x_d3d_ga102_count_refusal(run->draw, V9X_D3D_GA102_DROP_GUARD);
        }
        triangle += 3ul * run->floats;
    }
    if (parts.count == 0ul) {
        return 1;
    }
    parts.coordinates = 0ul;
    parts.wide = run->floats / 4ul;
    parts.tables = run->tables;
    parts.constant_bytes = run->constant_words * 4ul;
    return v9x_d3d_ga102_send_batch(run->draw, &run->state, run->at, memory,
                                    address, &parts, run->constants,
                                    run->constant_words, run->headers,
                                    run->samplers, run->tables, run->vertex,
                                    run->pixel);
}

static int v9x_d3d_ga102_run_wide(const V9X_D3D_GA102_RUN *run,
                                  const float *vertices, DWORD triangles)
{
    DWORD chunk;

    while (triangles != 0ul) {
        chunk = triangles > run->chunk ? run->chunk : triangles;
        if (!v9x_d3d_ga102_batch_wide(run, vertices, chunk)) {
            return 0;
        }
        vertices += chunk * 3ul * run->floats;
        triangles -= chunk;
    }
    return 1;
}

/*
 * What both kinds of shader draw begin with: the state of the draw without
 * its textures, and its target's slot. Null, and counted, when it cannot be
 * drawn.
 */
static V9X_D3D_GA102_SLOT *v9x_d3d_ga102_begin_wide(
    const V9X_R3D_DRAW *draw, struct v9x_ga102_d3d_state *state)
{
    V9X_D3D_GA102_VIEW view;
    V9X_D3D_GA102_SLOT *slot;
    v9x_u32 reason;

    /* Whether it can be drawn at all, before a slot is loaded for it. */
    v9x_d3d_ga102_plain_draw(draw);
    reason = v9x_d3d_ga102_map_draw(&v9x_d3d_ga102_plain, 0, 0, state, 0, 0);
    if (reason != V9X_D3D_GA102_REFUSE_NONE) {
        v9x_d3d_ga102_count_refusal(draw, reason);
        return 0;
    }
    slot = v9x_d3d_ga102_take_view(draw, &view);
    if (slot == 0) {
        return 0;
    }
    reason = v9x_d3d_ga102_map_draw(&v9x_d3d_ga102_plain, 0, &view, state, 0,
                                    0);
    if (reason != V9X_D3D_GA102_REFUSE_NONE) {
        v9x_d3d_ga102_count_refusal(draw, reason);
        return 0;
    }
    return slot;
}

/* Static, as HAL stacks are small: a draw's four stages, and the constants of
 * a 1.x shader or a combine. */
static v9x_u32 v9x_d3d_ga102_headers4[V9X_D3D_GA102_STAGES *
                                      V9X_GA102_TABLE_WORDS];
static v9x_u32 v9x_d3d_ga102_samplers4[V9X_D3D_GA102_STAGES *
                                       V9X_GA102_TABLE_WORDS];
static v9x_u32 v9x_d3d_ga102_constants4[V9X_GA102_PS11_C_WORDS];

/* What a draw under a 1.x shader needs but its programs and vertices. Its
 * target's slot; null, and counted, when it cannot be drawn. */
static V9X_D3D_GA102_SLOT *v9x_d3d_ga102_prepare11(
    const V9X_R3D_DRAW *draw, const V9X_R3D_SHADER *shader, DWORD flat,
    V9X_D3D_GA102_RUN *run)
{
    v9x_u32 *constants = v9x_d3d_ga102_constants4;
    V9X_D3D_GA102_SLOT *slot;
    v9x_u32 bound;
    v9x_u32 cubes;
    v9x_u32 reason;
    DWORD index;

    slot = v9x_d3d_ga102_begin_wide(draw, &run->state);
    if (slot == 0) {
        return 0;
    }
    reason = v9x_d3d_ga102_map_stages(shader, v9x_d3d_ga102_headers4,
                                      v9x_d3d_ga102_samplers4, &bound,
                                      &cubes);
    if (reason != V9X_D3D_GA102_REFUSE_NONE) {
        v9x_d3d_ga102_count_refusal(draw, reason);
        return 0;
    }
    run->shader9 = 0;
    run->shader11 = shader;
    run->desc11.cube = cubes;
    run->desc11.projected = shader->env.projected & 0xful;
    run->desc11.unbound = shader->program->samples & ~bound & 0xful;
    run->desc11.fog = draw->fog_enable != 0ul ? 1ul : 0ul;
    run->desc11.flat = flat;

    v9x_ga102_ps11_constants(shader->program, &shader->env, constants);
    for (index = 0ul; index < V9X_D3D_GA102_STAGES; ++index) {
        constants[V9X_GA102_PS11_C_HANDLE + index] =
            V9X_GA102_TEXTURE_HANDLE(index, index);
    }
    for (index = 0ul; index < 3ul; ++index) {
        constants[V9X_GA102_PS11_C_FOG + index] = run->state.fog[index];
    }
    run->draw = draw;
    run->headers = v9x_d3d_ga102_headers4;
    run->samplers = v9x_d3d_ga102_samplers4;
    run->tables = bound != 0ul ? V9X_D3D_GA102_STAGES : 0ul;
    run->constants = constants;
    run->constant_words = V9X_GA102_PS11_C_WORDS;
    return slot;
}

static int v9x_d3d_ga102_shader_body(const V9X_R3D_DRAW *draw,
                                     const V9X_R3D_SHADER *shader,
                                     const float *vertices,
                                     DWORD triangle_count)
{
    V9X_D3D_GA102_RUN run;
    V9X_D3D_GA102_SLOT *slot;

    /* The core has copied a flat triangle's colours to its corners. */
    slot = v9x_d3d_ga102_prepare11(draw, shader, 0ul, &run);
    if (slot == 0) {
        return 0;
    }
    run.pixel = v9x_d3d_ga102_run_program(&run);
    if (run.pixel == V9X_D3D_GA102_PROGRAMS) {
        v9x_d3d_ga102_count_refusal(draw, V9X_D3D_GA102_REFUSE_PROGRAMS);
        return 0;
    }
    run.at = &v9x_d3d_ga102_layout;
    run.floats = V9X_R3D_SHADER_FLOATS;
    run.chunk = V9X_D3D_GA102_CHUNK_WIDE;
    run.vertex = V9X_D3D_GA102_VERTEX_WIDE;
    slot->dirty = 1ul;
    return v9x_d3d_ga102_run_wide(&run, vertices, triangle_count);
}

static int v9x_d3d_ga102_draw_shader(const V9X_R3D_DRAW *draw,
                                     const V9X_R3D_SHADER *shader,
                                     const float *vertices,
                                     DWORD triangle_count)
{
    DWORD started;
    int drawn;

    if (draw == 0 || shader == 0 || shader->program == 0 || vertices == 0 ||
        triangle_count == 0ul || v9x_hal == 0) {
        return 0;
    }
    started = V9X_TIME_BEGIN();
    drawn = v9x_d3d_ga102_shader_body(draw, shader, vertices,
                                      triangle_count);
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return drawn;
}

#ifndef V9X_GA102_AS_GF108
/*
 * DirectX 9's, slices 5 and 6: ga102_ps20.c's programs, 1.1 to 3.0, behind
 * the twelve-vector vertex program, with sixteen samplers.
 */

/* Static, as HAL stacks are small. */
static v9x_u32 v9x_d3d_ga102_headers9[V9X_R3D_SHADER9_SAMPLERS *
                                      V9X_GA102_TABLE_WORDS];
static v9x_u32 v9x_d3d_ga102_samplers9[V9X_R3D_SHADER9_SAMPLERS *
                                       V9X_GA102_TABLE_WORDS];
static v9x_u32 v9x_d3d_ga102_constants9[V9X_GA102_PS20_C_MOST];

/*
 * The samplers the shader reads into their table entries, as
 * v9x_d3d_ga102_map_stages. A texture has to be the kind its sampler is
 * declared. A 1.x shader declares none, and may look up a cube or not where
 * it likes; but its three-coordinate lookups take a cube or a volume, and
 * the rest no volume.
 */
static v9x_u32 v9x_d3d_ga102_map_samplers9(
    const V9X_R3D_SHADER9 *shader,
    const struct v9x_ga102_ps20_samplers *samplers, v9x_u32 *bound,
    v9x_u32 *cubes)
{
    V9X_D3D_GA102_TEXTURE texture;
    v9x_u32 reason;
    v9x_u32 bit;
    DWORD index;
    int right;

    *bound = 0ul;
    *cubes = 0ul;
    for (index = 0ul;
         index < V9X_R3D_SHADER9_SAMPLERS * V9X_GA102_TABLE_WORDS; ++index) {
        v9x_d3d_ga102_headers9[index] = 0ul;
        v9x_d3d_ga102_samplers9[index] = 0ul;
    }
    for (index = 0ul; index < V9X_R3D_SHADER9_SAMPLERS; ++index) {
        bit = 1ul << index;
        if ((samplers->used & bit) == 0ul ||
            shader->texture[index].object == 0) {
            continue;
        }
        v9x_d3d_ga102_resolve_texture(&shader->texture[index], 1, &texture);
        if (shader->program->major == 1ul) {
            right = (samplers->cube & bit) != 0ul ?
                    texture.cube != 0ul || texture.depth != 0ul :
                    texture.depth == 0ul;
        } else {
            right = (texture.cube != 0ul) ==
                        ((samplers->cube & bit) != 0ul) &&
                    (texture.depth != 0ul) ==
                        ((samplers->volume & bit) != 0ul);
        }
        if (!right) {
            return V9X_D3D_GA102_REFUSE_TEXTURE_SHAPE;
        }
        reason = v9x_d3d_ga102_map_texture(
            &shader->texture[index], &texture,
            v9x_d3d_ga102_headers9 + index * V9X_GA102_TABLE_WORDS,
            v9x_d3d_ga102_samplers9 + index * V9X_GA102_TABLE_WORDS);
        if (reason != V9X_D3D_GA102_REFUSE_NONE) {
            return reason;
        }
        *bound |= bit;
        if (texture.cube != 0ul) {
            *cubes |= bit;
        }
    }
    return V9X_D3D_GA102_REFUSE_NONE;
}

static void v9x_d3d_ga102_table9(const V9X_R3D_SHADER9 *shader,
                                 const struct v9x_ga102_ps20_samplers *needs,
                                 const v9x_u32 *fog)
{
    static V9X_SM_STAGES stages;
    DWORD index;
    DWORD k;

    for (index = 0ul; index < V9X_R3D_SHADER9_BUMP; ++index) {
        for (k = 0ul; k < 4ul; ++k) {
            stages.bump[index][k] = shader->bump[index][k];
        }
        stages.luminance[index][0] = shader->luminance[index][0];
        stages.luminance[index][1] = shader->luminance[index][1];
    }
    v9x_ga102_ps20_constants(shader->program, needs, shader->constants,
                             V9X_R3D_SHADER9_CONSTANTS, &stages,
                             shader->ints, shader->bools,
                             v9x_d3d_ga102_constants9);
    for (index = 0ul; index < 3ul; ++index) {
        v9x_d3d_ga102_constants9[needs->fog + index] = fog[index];
    }
    for (index = 0ul; index < V9X_R3D_SHADER9_SAMPLERS; ++index) {
        v9x_d3d_ga102_constants9[needs->handle + index] =
            V9X_GA102_TEXTURE_HANDLE(index, index);
    }
}

/*
 * What a draw under one of these needs but its programs and vertices: the
 * state, the tables and constants, and what the pixel program depends on.
 * Its target's slot; null, and counted, when it cannot be drawn.
 */
static V9X_D3D_GA102_SLOT *v9x_d3d_ga102_prepare9(
    const V9X_R3D_DRAW *draw, const V9X_R3D_SHADER9 *shader, DWORD flat,
    V9X_D3D_GA102_RUN *run)
{
    struct v9x_ga102_ps20_desc *desc = &run->desc9;
    struct v9x_ga102_ps20_samplers samplers;
    V9X_D3D_GA102_SLOT *slot;
    union {
        float f;
        v9x_u32 bits;
    } max1x;
    v9x_u32 bound;
    v9x_u32 cubes;
    v9x_u32 reason;

    slot = v9x_d3d_ga102_begin_wide(draw, &run->state);
    if (slot == 0) {
        return 0;
    }
    v9x_ga102_ps20_scan(shader->program, &samplers);
    reason = v9x_d3d_ga102_map_samplers9(shader, &samplers, &bound, &cubes);
    if (reason != V9X_D3D_GA102_REFUSE_NONE) {
        v9x_d3d_ga102_count_refusal(draw, reason);
        return 0;
    }
    run->shader9 = shader;
    run->shader11 = 0;
    max1x.f = V9X_D3D_CAPS9_PS1X_MAX;
    desc->max1x = max1x.bits;
    desc->unbound = samplers.used & ~bound;
    desc->fog = draw->fog_enable != 0ul ? 1ul : 0ul;
    desc->flat = flat;
    desc->cube = 0ul;
    desc->projected = 0ul;
    if (shader->program->major == 1ul) {
        desc->cube = cubes;
        desc->projected = shader->projected & 0xful;
    }
    v9x_d3d_ga102_table9(shader, &samplers, run->state.fog);
    run->draw = draw;
    run->headers = v9x_d3d_ga102_headers9;
    run->samplers = v9x_d3d_ga102_samplers9;
    run->tables = bound != 0ul ? V9X_R3D_SHADER9_SAMPLERS : 0ul;
    run->constants = v9x_d3d_ga102_constants9;
    run->constant_words = samplers.words;
    return slot;
}

static int v9x_d3d_ga102_shader9_body(const V9X_R3D_DRAW *draw,
                                      const V9X_R3D_SHADER9 *shader,
                                      const float *vertices,
                                      DWORD triangle_count)
{
    V9X_D3D_GA102_RUN run;
    V9X_D3D_GA102_SLOT *slot;

    /* The core has copied a flat triangle's colours to its corners. */
    slot = v9x_d3d_ga102_prepare9(draw, shader, 0ul, &run);
    if (slot == 0) {
        return 0;
    }
    run.pixel = v9x_d3d_ga102_run_program(&run);
    if (run.pixel == V9X_D3D_GA102_PROGRAMS) {
        v9x_d3d_ga102_count_refusal(draw, V9X_D3D_GA102_REFUSE_PROGRAMS);
        return 0;
    }
    run.at = shader->program->major == 3ul ? &v9x_d3d_ga102_layout30 :
                                             &v9x_d3d_ga102_layout9;
    run.floats = V9X_R3D_SHADER9_FLOATS;
    run.chunk = shader->program->major == 3ul ? V9X_D3D_GA102_CHUNK_WIDE30 :
                                                V9X_D3D_GA102_CHUNK_WIDE9;
    run.vertex = V9X_D3D_GA102_VERTEX_WIDE9;
    slot->dirty = 1ul;
    return v9x_d3d_ga102_run_wide(&run, vertices, triangle_count);
}

static int v9x_d3d_ga102_draw_shader9(const V9X_R3D_DRAW *draw,
                                      const V9X_R3D_SHADER9 *shader,
                                      const float *vertices,
                                      DWORD triangle_count)
{
    DWORD started;
    int drawn;

    if (draw == 0 || shader == 0 || shader->program == 0 ||
        shader->constants == 0 || vertices == 0 || triangle_count == 0ul ||
        v9x_hal == 0) {
        return 0;
    }
    started = V9X_TIME_BEGIN();
    drawn = v9x_d3d_ga102_shader9_body(draw, shader, vertices,
                                       triangle_count);
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return drawn;
}

#endif

/*
 * DirectX 9's and the fixed function's vertices on the chip, slice 8: the
 * application's own, fetched as they lie, under vs's program (ga102_vs.h) and
 * the draw's pixel shader. The core offers it everything it has no transformed
 * vertices for, and draws nothing itself of what this declines.
 *
 * All a draw reads is one piece of the stream: the words, the two programs'
 * constants, the tables, each stream, the indices. A larger one is handed
 * back for the core to compact or halve.
 */
#define V9X_D3D_GA102_VS_CONSTANTS_AT 2560ul
#define V9X_D3D_GA102_TABLES9_BYTES \
    (V9X_R3D_SHADER9_SAMPLERS * V9X_GA102_TABLE_WORDS * 4ul)
/* What the chip wants a constant buffer on; enough for all the rest. */
#define V9X_D3D_GA102_PART_ALIGN(bytes) (((bytes) + 0xfful) & ~0xfful)
/* A point is four vertices, whose corner is a stream of two floats. */
#define V9X_D3D_GA102_CORNERS        4ul
#define V9X_D3D_GA102_CORNER_BYTES   8ul
#define V9X_D3D_GA102_TYPE_FLOAT2    1ul

typedef char v9x_d3d_ga102_assert_vs[
    (V9X_D3D_VS9_STREAMS == V9X_GA102_D3D_FETCHES &&
     V9X_VP_VS_INPUT_REGS == V9X_GA102_VS_INPUTS &&
     V9X_D3D_VS9_POINTS == V9X_GA102_VS_POINTS &&
     V9X_D3D_VS9_SPRITE == V9X_GA102_VS_SPRITE &&
     V9X_R3D_CULL_CW == V9X_GA102_D3D_CULL_CW &&
     V9X_R3D_CULL_CCW == V9X_GA102_D3D_CULL_CCW &&
     (V9X_GA102_D3D_VERTEX_DRAW_WORDS + V9X_GA102_3D_RELEASE_WORDS) * 4ul <=
     V9X_D3D_GA102_VS_CONSTANTS_AT) ? 1 : -1];

/*
 * What DirectX 7 and 8 draws add to a V9X_D3D_VS9: the core hands those over
 * otherwise (draw_tnl_fvf, draw_shader_tnl and draw_vs11). A DirectX 9 one has
 * v9x_d3d_ga102_feed9.
 */
typedef struct v9x_d3d_ga102_feed {
    /* The vertices by number, in the order the indices count them; null for
     * as they lie. */
    const v9x_u16 *gather;
    DWORD low;              /* what each index is less, to count from 0 */
    DWORD listed;           /* a point list's indices, one a point */
    v9x_u32 from;           /* ga102_vs.h's */
    v9x_u32 give;
    DWORD constants;        /* how many there are */
    /* What the program is of when the V9X_D3D_VS9 has none: made only when
     * its code is not there. */
    const V9X_R3D_TNL_KEY *key;
    const V9X_D3D_FFVS_SETS *sets;
    const V9X_VS11_PROGRAM *vs11;
} V9X_D3D_GA102_FEED;

static const V9X_D3D_GA102_FEED v9x_d3d_ga102_feed9 = {
    0, 0ul, 0ul, V9X_GA102_VS_FROM_SAME, 0ul, V9X_GA102_VS_CONSTANTS, 0, 0, 0
};

/* Where a draw's parts are, in bytes from its piece's start. */
typedef struct v9x_d3d_ga102_places {
    DWORD pixel;
    DWORD headers;
    DWORD samplers;
    DWORD stream[V9X_D3D_VS9_STREAMS];
    DWORD corners;
    DWORD indices;
    DWORD total;
} V9X_D3D_GA102_PLACES;

/* The feed's program as DirectX 9's instructions; null for one this does not
 * take. */
static const V9X_SM_PROGRAM *v9x_d3d_ga102_feed_program(
    const V9X_D3D_GA102_FEED *feed)
{
    static V9X_SM_INST room[V9X_D3D_VS11_SM_INSTS];
    static V9X_SM_PROGRAM program;
    v9x_status status;

    program.inst = room;
    program.room = V9X_D3D_VS11_SM_INSTS;
    program.count = 0ul;
    status = feed->vs11 != 0 ?
                 v9x_d3d_vs11_sm(feed->vs11, &program) :
                 v9x_d3d_ffvs_build(feed->key, feed->sets, &program);
    return status == V9X_STATUS_OK ? &program : 0;
}

/* vs's program, or V9X_D3D_GA102_PROGRAMS. */
static DWORD v9x_d3d_ga102_vertex_program(const struct v9x_d3d_vs9 *vs,
                                          const V9X_D3D_GA102_FEED *feed)
{
    const V9X_SM_PROGRAM *source = vs->program;
    struct v9x_ga102_vs_desc desc;
    struct v9x_ga102_vs_info info;
    struct v9x_ga102_program program;
    v9x_u32 key;
    v9x_u32 more;
    DWORD index;

    desc.defaulted = vs->inputs.defaulted & 0xfffful;
    desc.ones = 0ul;
    for (index = 0ul; index < V9X_GA102_VS_INPUTS; ++index) {
        if ((vs->inputs.inputs & ~desc.defaulted & (1ul << index)) != 0ul &&
            V9X_GA102_D3D_TYPE_HAS_ONE(vs->inputs.type[index])) {
            desc.ones |= 1ul << index;
        }
    }
    desc.points = vs->points;
    desc.fog = vs->fog;
    desc.from = feed->from;
    desc.give = feed->give;
    desc.planes = vs->planes;
    key = desc.defaulted | (desc.ones << 16);
    /* Sets 4 to 7 are never another's: DirectX 8 reads four. */
    more = V9X_D3D_GA102_VERTEX_KEY | desc.points | (desc.fog << 4) |
           (desc.give << 8) | ((desc.from & 0x7777ul) << 12) |
           (desc.planes << 28);
    index = v9x_d3d_ga102_find_program(vs->owner, vs->serial, key, more);
    if (index != V9X_D3D_GA102_PROGRAMS) {
        return index;
    }
    if (source == 0) {
        source = v9x_d3d_ga102_feed_program(feed);
    }
    if (source == 0 ||
        v9x_ga102_vs_build(v9x_d3d_ga102_words, V9X_D3D_GA102_WORDS_MAX,
                           source, &desc, &info, &program) !=
            V9X_STATUS_OK) {
        return V9X_D3D_GA102_PROGRAMS;
    }
    index = v9x_d3d_ga102_add_program(vs->owner, vs->serial, key, more,
                                      &program);
    if (index != V9X_D3D_GA102_PROGRAMS) {
        v9x_d3d_ga102_programs[index].vs = info;
    }
    return index;
}

/* The attributes the program reads and the streams they are in. 0 for what
 * the chip cannot fetch, or no stream left for a point's corners. */
static int v9x_d3d_ga102_fetches(const struct v9x_d3d_vs9 *vs,
                                 const struct v9x_ga102_vs_info *info,
                                 struct v9x_ga102_d3d_fetch *fetch,
                                 DWORD *corner_stream)
{
    DWORD index;

    fetch->streams = 0ul;
    for (index = 0ul; index < V9X_GA102_D3D_FETCHES; ++index) {
        fetch->attribute[index] = V9X_GA102_D3D_ATTRIBUTE_NONE;
        if ((info->inputs & ~vs->inputs.defaulted & (1ul << index)) == 0ul) {
            continue;
        }
        if (!v9x_ga102_d3d_attribute(vs->inputs.type[index],
                                     vs->inputs.stream[index],
                                     vs->inputs.offset[index],
                                     &fetch->attribute[index])) {
            return 0;
        }
        fetch->streams |= 1ul << vs->inputs.stream[index];
    }
    if (info->corner == V9X_GA102_VS_NO_CORNER) {
        return 1;
    }
    for (index = 0ul; index < V9X_GA102_D3D_FETCHES; ++index) {
        if ((fetch->streams & (1ul << index)) == 0ul) {
            *corner_stream = index;
            return v9x_ga102_d3d_attribute(V9X_D3D_GA102_TYPE_FLOAT2, index,
                                           0ul,
                                           &fetch->attribute[info->corner]);
        }
    }
    return 0;
}

/* Where everything goes. 0 when a stream is not there or its vertices are
 * not whole dwords; a piece too large comes back larger than a segment. */
static int v9x_d3d_ga102_place(const struct v9x_d3d_vs9 *vs,
                               const struct v9x_ga102_vs_info *info,
                               const V9X_D3D_GA102_RUN *run, DWORD streams,
                               V9X_D3D_GA102_PLACES *at)
{
    DWORD copies = vs->points != 0ul ? V9X_D3D_GA102_CORNERS : 1ul;
    DWORD bytes;
    DWORD index;

    at->pixel = V9X_D3D_GA102_PART_ALIGN(V9X_D3D_GA102_VS_CONSTANTS_AT +
                                         info->rows * 16ul);
    at->headers = V9X_D3D_GA102_PART_ALIGN(at->pixel +
                                           run->constant_words * 4ul);
    at->samplers = at->headers + V9X_D3D_GA102_TABLES9_BYTES;
    at->total = at->samplers + V9X_D3D_GA102_TABLES9_BYTES;
    for (index = 0ul; index < V9X_D3D_VS9_STREAMS; ++index) {
        at->stream[index] = at->total;
        if ((streams & (1ul << index)) == 0ul) {
            continue;
        }
        if (vs->stream_data[index] == 0 || vs->stream_bytes[index] == 0ul ||
            (vs->stream_stride[index] & 3ul) != 0ul) {
            return 0;
        }
        /* So that the sums stay small. */
        if (vs->stream_bytes[index] > V9X_GA102_STREAM_SEGMENT ||
            vs->vertex_count > V9X_GA102_STREAM_SEGMENT) {
            at->total = V9X_GA102_STREAM_SEGMENT + 1ul;
            return 1;
        }
        bytes = copies > 1ul && vs->stream_stride[index] != 0ul ?
                vs->vertex_count * copies * vs->stream_stride[index] :
                vs->stream_bytes[index];
        at->total += V9X_D3D_GA102_PART_ALIGN(bytes);
    }
    at->corners = at->total;
    if (copies > 1ul) {
        at->total += vs->vertex_count * copies * V9X_D3D_GA102_CORNER_BYTES;
    }
    at->indices = at->total;
    if (vs->index_count > V9X_GA102_STREAM_SEGMENT / 2ul) {
        at->total = V9X_GA102_STREAM_SEGMENT + 1ul;
        return 1;
    }
    at->total += vs->index_count * 2ul;
    return 1;
}

/* bytes from memory to a dword of video memory on; what is past the last
 * whole dword with zeros after. */
static void v9x_d3d_ga102_put(volatile DWORD *to, const void *memory,
                              DWORD bytes)
{
    const v9x_u8 *from = (const v9x_u8 *)memory;
    DWORD whole = bytes / 4ul;
    DWORD tail = 0ul;
    DWORD index;

    for (index = 0ul; index < whole; ++index) {
        to[index] = ((const DWORD *)from)[index];
    }
    for (index = 0ul; index < (bytes & 3ul); ++index) {
        tail |= (DWORD)from[4ul * whole + index] << (8u * (unsigned)index);
    }
    if ((bytes & 3ul) != 0ul) {
        to[whole] = tail;
    }
}

/* A stream's vertices, as they lie or by number. */
static void v9x_d3d_ga102_put_stream(volatile DWORD *to,
                                     const struct v9x_d3d_vs9 *vs,
                                     const V9X_D3D_GA102_FEED *feed,
                                     DWORD stream)
{
    DWORD stride = vs->stream_stride[stream];
    DWORD vertex;

    if (feed->gather == 0) {
        v9x_d3d_ga102_put(to, vs->stream_data[stream],
                          vs->stream_bytes[stream]);
        return;
    }
    for (vertex = 0ul; vertex < vs->vertex_count; ++vertex) {
        v9x_d3d_ga102_put(to, vs->stream_data[stream] +
                              (DWORD)feed->gather[vertex] * stride, stride);
        to += stride / 4ul;
    }
}

/* The indices, counted from the first vertex put. */
static void v9x_d3d_ga102_put_indices(volatile DWORD *to,
                                      const struct v9x_d3d_vs9 *vs,
                                      DWORD low)
{
    const v9x_u16 *from = vs->indices;
    DWORD count = vs->index_count;
    DWORD index;

    if (low == 0ul) {
        v9x_d3d_ga102_put(to, from, count * 2ul);
        return;
    }
    for (index = 0ul; index + 1ul < count; index += 2ul) {
        *to++ = ((DWORD)from[index] - low) |
                (((DWORD)from[index + 1ul] - low) << 16);
    }
    if (index < count) {
        *to = (DWORD)from[index] - low;
    }
}

/* A point list's vertices, each once for every corner, and the corners. The
 * core's index is vertex * 8 + corner, bit 0 right and bit 1 bottom; a list
 * of one index a point becomes the two triangles here. */
static void v9x_d3d_ga102_put_points(const struct v9x_d3d_vs9 *vs,
                                     const V9X_D3D_GA102_FEED *feed,
                                     const V9X_D3D_GA102_PLACES *at,
                                     DWORD streams, volatile DWORD *memory)
{
    static const v9x_u8 corners[6] = { 0u, 1u, 2u, 2u, 1u, 3u };
    volatile DWORD *to;
    DWORD stride;
    DWORD bytes;
    DWORD stream;
    DWORD vertex;
    DWORD corner;
    DWORD word;
    DWORD index;

    for (stream = 0ul; stream < V9X_D3D_VS9_STREAMS; ++stream) {
        stride = vs->stream_stride[stream];
        if ((streams & (1ul << stream)) == 0ul) {
            continue;
        }
        to = memory + at->stream[stream] / 4ul;
        if (stride == 0ul) {
            v9x_d3d_ga102_put(to, vs->stream_data[stream],
                              vs->stream_bytes[stream]);
            continue;
        }
        for (vertex = 0ul; vertex < vs->vertex_count; ++vertex) {
            /* The last one may end before its stride does. */
            bytes = vs->stream_bytes[stream] - vertex * stride;
            bytes = bytes < stride ? bytes : stride;
            for (corner = 0ul; corner < V9X_D3D_GA102_CORNERS; ++corner) {
                v9x_d3d_ga102_put(to, vs->stream_data[stream] +
                                      vertex * stride, bytes);
                to += stride / 4ul;
            }
        }
    }
    to = memory + at->corners / 4ul;
    for (vertex = 0ul; vertex < vs->vertex_count; ++vertex) {
        for (corner = 0ul; corner < V9X_D3D_GA102_CORNERS; ++corner) {
            to[0] = (corner & 1ul) != 0ul ? V9X_D3D_GA102_ONE : 0ul;
            to[1] = (corner & 2ul) != 0ul ? V9X_D3D_GA102_ONE : 0ul;
            to += V9X_D3D_GA102_CORNER_BYTES / 4ul;
        }
    }
    to = memory + at->indices / 4ul;
    word = 0ul;
    for (index = 0ul; index < vs->index_count; ++index) {
        if (feed->listed != 0ul) {
            vertex = ((DWORD)vs->indices[index / 6ul] - feed->low) *
                         V9X_D3D_GA102_CORNERS + corners[index % 6ul];
        } else {
            vertex = vs->indices[index];
            vertex = (vertex >> 3) * V9X_D3D_GA102_CORNERS + (vertex & 3ul);
        }
        word |= vertex << (16u * (unsigned)(index & 1ul));
        if ((index & 1ul) != 0ul || index + 1ul == vs->index_count) {
            to[index / 2ul] = word;
            word = 0ul;
        }
    }
}

/* The viewport's part of the draw, and its rectangle cut into the scissor's;
 * 0 when nothing is left of that. */
static int v9x_d3d_ga102_viewport(const V9X_R3D_DRAW *draw,
                                  const struct v9x_d3d_vs9 *vs,
                                  struct v9x_ga102_d3d_state *state,
                                  struct v9x_ga102_d3d_fetch *fetch)
{
    union {
        float f;
        v9x_u32 bits;
    } value[8];
    struct v9x_ga102_rect *scissor = &state->scissor;
    int ordered = vs->viewport[4] <= vs->viewport[5];
    DWORD index;

    /* Clip y is up. The centre is what the transformed vertices' program adds
     * for them. */
    value[0].f = vs->viewport[2] * 0.5f;
    value[1].f = vs->viewport[3] * -0.5f;
    value[2].f = vs->viewport[5] - vs->viewport[4];
    value[3].f = vs->viewport[0] + vs->viewport[2] * 0.5f +
                 draw->centre_offset;
    value[4].f = vs->viewport[1] + vs->viewport[3] * 0.5f +
                 draw->centre_offset;
    value[5].f = vs->viewport[4];
    value[6].f = ordered ? vs->viewport[4] : vs->viewport[5];
    value[7].f = ordered ? vs->viewport[5] : vs->viewport[4];
    for (index = 0ul; index < 6ul; ++index) {
        fetch->viewport[index] = value[index].bits;
    }
    fetch->z_min = value[6].bits;
    fetch->z_max = value[7].bits;

    if (scissor->x0 < vs->vport_rect[0]) {
        scissor->x0 = vs->vport_rect[0];
    }
    if (scissor->y0 < vs->vport_rect[1]) {
        scissor->y0 = vs->vport_rect[1];
    }
    if (scissor->x1 > vs->vport_rect[2]) {
        scissor->x1 = vs->vport_rect[2];
    }
    if (scissor->y1 > vs->vport_rect[3]) {
        scissor->y1 = vs->vport_rect[3];
    }
    if (scissor->x0 >= scissor->x1 || scissor->y0 >= scissor->y1) {
        return 0;
    }
    /* No part of it outside the target: the class takes none. */
    fetch->rect = *scissor;
    return 1;
}

/* The draw's words, constants, tables and vertices into the piece at memory,
 * sent. 0 when it could not be. */
static int v9x_d3d_ga102_send_fetched(const V9X_D3D_GA102_RUN *run,
                                      const struct v9x_d3d_vs9 *vs,
                                      const V9X_D3D_GA102_FEED *feed,
                                      const V9X_D3D_GA102_PLACES *at,
                                      struct v9x_ga102_d3d_fetch *fetch,
                                      volatile DWORD *memory, DWORD address)
{
    /* Static, as HAL stacks are small. */
    static v9x_u32 words[V9X_GA102_D3D_VERTEX_DRAW_WORDS +
                         V9X_GA102_3D_RELEASE_WORDS];
    static v9x_u32 table[V9X_GA102_VS_TABLE_WORDS];
    /* For constants that already have the program's own among them. */
    static const V9X_SM_PROGRAM none = { 0ul };
    const V9X_D3D_GA102_CODE *vertex = &v9x_d3d_ga102_programs[run->vertex];
    struct v9x_ga102_d3d_parts parts;
    struct v9x_ga102_push push;
    union {
        float f;
        v9x_u32 bits;
    } value;
    v9x_u32 figures[V9X_GA102_VS_FIGURE_WORDS];
    DWORD index;

    for (index = 0ul; index < V9X_GA102_VS_FIGURE_WORDS; ++index) {
        value.f = index < 5ul ? vs->point_fig[index] :
                                vs->fog_fig[index - 5ul];
        figures[index] = value.bits;
    }
    v9x_ga102_vs_constants(vs->program != 0 ? vs->program : &none,
                           &vertex->vs, vs->constants, feed->constants,
                           figures, table);
    for (index = 0ul; index < vs->planes * 4ul; ++index) {
        value.f = vs->plane[index / 4ul][index % 4ul];
        table[vertex->vs.planes * 4ul + index] = value.bits;
    }
    v9x_d3d_ga102_put(memory + V9X_D3D_GA102_VS_CONSTANTS_AT / 4ul, table,
                      vertex->vs.rows * 16ul);
    v9x_d3d_ga102_put(memory + at->pixel / 4ul, run->constants,
                      run->constant_words * 4ul);
    if (run->tables != 0ul) {
        v9x_d3d_ga102_put(memory + at->headers / 4ul, run->headers,
                          run->tables * V9X_GA102_TABLE_WORDS * 4ul);
        v9x_d3d_ga102_put(memory + at->samplers / 4ul, run->samplers,
                          run->tables * V9X_GA102_TABLE_WORDS * 4ul);
    }

    parts.vertex_program = v9x_d3d_ga102_program_address(run->vertex);
    parts.pixel_program = v9x_d3d_ga102_program_address(run->pixel);
    parts.vertex_constants = address + V9X_D3D_GA102_VS_CONSTANTS_AT;
    parts.pixel_constants = address + at->pixel;
    parts.headers = address + at->headers;
    parts.samplers = address + at->samplers;
    parts.tables = run->tables;
    parts.constant_bytes = run->constant_words * 4ul;
    fetch->constant_bytes = vertex->vs.rows * 16ul;
    fetch->index_address = vs->index_count != 0ul ? address + at->indices :
                                                    0ul;
    fetch->count = vs->index_count != 0ul ? vs->index_count :
                                            vs->vertex_count;
    v9x_ga102_push_init(&push, words, sizeof(words) / sizeof(words[0]));
    if (v9x_ga102_d3d_push_draw_fetched(
            &push, &run->state, &parts, fetch, &vertex->program,
            &v9x_d3d_ga102_programs[run->pixel].program) != V9X_STATUS_OK) {
        v9x_d3d_ga102_count_refusal(run->draw, V9X_D3D_GA102_REFUSE_STATE);
        return 0;
    }
    if (!v9x_ga102_3d_submit(memory, address, &push, 0)) {
        v9x_d3d_ga102_count_refusal(run->draw,
                                    V9X_D3D_GA102_REFUSE_OVERFLOW);
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

static DWORD v9x_d3d_ga102_topology(DWORD primitive)
{
    switch (primitive) {
    case V9X_D3DPT_TRIANGLELIST:
        return V9X_GA102_D3D_TOPOLOGY_LIST;
    case V9X_D3DPT_TRIANGLESTRIP:
        return V9X_GA102_D3D_TOPOLOGY_STRIP;
    case V9X_D3DPT_TRIANGLEFAN:
        return V9X_GA102_D3D_TOPOLOGY_FAN;
    case V9X_D3DPT_LINELIST:
        return V9X_GA102_D3D_TOPOLOGY_LINES;
    case V9X_D3DPT_LINESTRIP:
        return V9X_GA102_D3D_TOPOLOGY_LINE_STRIP;
    default:
        return 0ul;
    }
}

/*
 * vs drawn, in slot, as run has its state and pixels. The answers are
 * draw_shader9_vs's (d3d_internal.h): -3 for the shape, -4 a program, -6 no
 * room.
 */
static int v9x_d3d_ga102_fetched_body(V9X_D3D_GA102_RUN *run,
                                      const struct v9x_d3d_vs9 *vs,
                                      const V9X_D3D_GA102_FEED *feed,
                                      V9X_D3D_GA102_SLOT *slot)
{
    struct v9x_ga102_d3d_fetch fetch;
    V9X_D3D_GA102_PLACES at;
    volatile DWORD *memory;
    DWORD corner_stream = 0ul;
    DWORD address;
    DWORD tries;
    DWORD index;

    fetch.topology = v9x_d3d_ga102_topology(vs->primitive);
    if (fetch.topology == 0ul) {
        return -3;
    }
    /* Room for one may take the other's: with everything started over, both
     * are made again. */
    for (tries = 0ul; tries < 3ul; ++tries) {
        run->vertex = v9x_d3d_ga102_vertex_program(vs, feed);
        run->pixel = v9x_d3d_ga102_run_program(run);
        if (run->vertex == V9X_D3D_GA102_PROGRAMS ||
            run->pixel == V9X_D3D_GA102_PROGRAMS) {
            return -4;
        }
        if (run->vertex < v9x_d3d_ga102_program_count &&
            v9x_d3d_ga102_programs[run->vertex].shader == vs->owner &&
            v9x_d3d_ga102_programs[run->vertex].serial == vs->serial &&
            run->vertex != run->pixel) {
            break;
        }
    }
    if (tries == 3ul) {
        return -4;
    }
    if (!v9x_d3d_ga102_fetches(vs, &v9x_d3d_ga102_programs[run->vertex].vs,
                               &fetch, &corner_stream) ||
        !v9x_d3d_ga102_place(vs, &v9x_d3d_ga102_programs[run->vertex].vs, run,
                             fetch.streams, &at)) {
        return -3;
    }
    if (at.total > V9X_GA102_STREAM_SEGMENT) {
        return V9X_D3D_FETCH_TOO_LARGE;
    }
    if (!v9x_d3d_ga102_viewport(run->draw, vs, &run->state, &fetch)) {
        return 1;                       /* all of nothing is drawn */
    }
    if (!v9x_ga102_3d_take(at.total, &memory, &address)) {
        return -6;
    }
    for (index = 0ul; index < V9X_D3D_VS9_STREAMS; ++index) {
        if ((fetch.streams & (1ul << index)) == 0ul) {
            continue;
        }
        fetch.stream[index].address = address + at.stream[index];
        fetch.stream[index].stride = vs->stream_stride[index];
        fetch.stream[index].bytes =
            vs->points != 0ul && vs->stream_stride[index] != 0ul ?
                vs->vertex_count * V9X_D3D_GA102_CORNERS *
                    vs->stream_stride[index] :
                (vs->stream_bytes[index] + 3ul) & ~3ul;
        if (vs->points == 0ul) {
            v9x_d3d_ga102_put_stream(memory + at.stream[index] / 4ul, vs,
                                     feed, index);
        }
    }
    if (vs->points != 0ul) {
        v9x_d3d_ga102_put_points(vs, feed, &at, fetch.streams, memory);
        fetch.streams |= 1ul << corner_stream;
        fetch.stream[corner_stream].address = address + at.corners;
        fetch.stream[corner_stream].stride = V9X_D3D_GA102_CORNER_BYTES;
        fetch.stream[corner_stream].bytes = at.indices - at.corners;
    } else if (vs->index_count != 0ul) {
        v9x_d3d_ga102_put_indices(memory + at.indices / 4ul, vs, feed->low);
    }
    fetch.z_clip = vs->z_clip;
    fetch.cull = vs->cull;
    fetch.planes = vs->planes;
    slot->dirty = 1ul;
    return v9x_d3d_ga102_send_fetched(run, vs, feed, &at, &fetch, memory,
                                      address);
}

#ifndef V9X_GA102_AS_GF108
/* d3d_internal.h, draw_shader9_vs. Declined with -1 for what it is not given
 * and -5 for the state or a texture; the rest as above. */
static int v9x_d3d_ga102_vs_body(const V9X_R3D_DRAW *draw,
                                 const V9X_R3D_SHADER9 *shader,
                                 const struct v9x_d3d_vs9 *vs)
{
    V9X_D3D_GA102_RUN run;
    V9X_D3D_GA102_SLOT *slot;

    if (v9x_d3d_ga102_topology(vs->primitive) == 0ul ||
        (vs->index_count != 0ul && vs->indices == 0) ||
        (vs->points != 0ul && vs->index_count == 0ul)) {
        return -3;
    }
    slot = v9x_d3d_ga102_prepare9(draw, shader,
                                  draw->shade_mode == V9X_R3D_SHADE_FLAT ?
                                      1ul : 0ul, &run);
    if (slot == 0) {
        return -5;
    }
    return v9x_d3d_ga102_fetched_body(&run, vs, &v9x_d3d_ga102_feed9, slot);
}

static int v9x_d3d_ga102_draw_shader9_vs(const V9X_R3D_DRAW *draw,
                                         const V9X_R3D_SHADER9 *shader,
                                         const struct v9x_d3d_vs9 *vs)
{
    DWORD started;
    int drawn;

    if (draw == 0 || shader == 0 || shader->program == 0 ||
        shader->constants == 0 || vs == 0 || vs->program == 0 ||
        vs->constants == 0 || vs->vertex_count == 0ul ||
        vs->resident != 0ul || v9x_hal == 0 || !v9x_d3d_ga102_ready()) {
        return -1;
    }
    started = V9X_TIME_BEGIN();
    drawn = v9x_d3d_ga102_vs_body(draw, shader, vs);
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return drawn;
}

#endif

/*
 * DirectX 7 and 8: object-space vertices under the fixed function, with the
 * stages' combine or a 1.x pixel shader, and under a DirectX 8 vertex shader.
 * Each is made a V9X_D3D_VS9 and goes the way of the above. The core draws
 * nothing itself of a batch of the first that is declined, and transforms the
 * others on the processor.
 */

/* D3DDECLTYPE, which DirectX 8's types are the first eight of. */
#define V9X_D3D_GA102_TYPE_FLOAT(count) ((count) - 1ul)
#define V9X_D3D_GA102_TYPE_COLOUR       4ul
#define V9X_D3D_GA102_TYPES8            8ul

/* The fixed function's keys met, each with a serial for the program table. */
#define V9X_D3D_GA102_KEYS              64ul

typedef struct v9x_d3d_ga102_key {
    DWORD serial;                       /* 0: none */
    V9X_R3D_TNL_KEY key;
    v9x_u32 floats[V9X_D3D_FFVS_SETS_MOST];
} V9X_D3D_GA102_KEY;

static V9X_D3D_GA102_KEY v9x_d3d_ga102_keys[V9X_D3D_GA102_KEYS];
static DWORD v9x_d3d_ga102_key_last;
static DWORD v9x_d3d_ga102_key_next;
static DWORD v9x_d3d_ga102_key_serial;
/* A draw's constants: the core's block, then the program's own two. */
static v9x_u32 v9x_d3d_ga102_block[V9X_D3D_FFVS_DEF_FIRST + 2ul][4];

typedef char v9x_d3d_ga102_assert_block[
    (sizeof(V9X_R3D_TNL_CONSTANTS) == V9X_R3D_TNL_VEC4S * 16u &&
     V9X_D3D_FFVS_DEF_FIRST == V9X_R3D_TNL_VEC4S &&
     V9X_D3D_FFVS_V_PSIZE < V9X_GA102_VS_INPUTS) ? 1 : -1];

/* Dwords copied, and compared: the HAL has no C library. */
static void v9x_d3d_ga102_copy_words(void *to, const void *from, DWORD bytes)
{
    DWORD index;

    for (index = 0ul; index < bytes / 4ul; ++index) {
        ((DWORD *)to)[index] = ((const DWORD *)from)[index];
    }
}

static int v9x_d3d_ga102_same_words(const void *a, const void *b, DWORD bytes)
{
    DWORD index;

    for (index = 0ul; index < bytes / 4ul; ++index) {
        if (((const DWORD *)a)[index] != ((const DWORD *)b)[index]) {
            return 0;
        }
    }
    return 1;
}

/* The serial of a key and its sets' sizes; the oldest is given up for a new
 * one, and its code left to the table's next start. */
static DWORD v9x_d3d_ga102_key_find(const V9X_R3D_TNL_KEY *key,
                                    const V9X_D3D_FFVS_SETS *sets)
{
    V9X_D3D_GA102_KEY *entry;
    DWORD tries;
    DWORD index = v9x_d3d_ga102_key_last;

    for (tries = 0ul; tries < V9X_D3D_GA102_KEYS; ++tries) {
        entry = &v9x_d3d_ga102_keys[index];
        if (entry->serial != 0ul &&
            v9x_d3d_ga102_same_words(&entry->key, key, sizeof(*key)) &&
            v9x_d3d_ga102_same_words(entry->floats, sets->floats,
                                     sizeof(entry->floats))) {
            v9x_d3d_ga102_key_last = index;
            return entry->serial;
        }
        index = (index + 1ul) % V9X_D3D_GA102_KEYS;
    }
    index = v9x_d3d_ga102_key_next;
    v9x_d3d_ga102_key_next = (index + 1ul) % V9X_D3D_GA102_KEYS;
    v9x_d3d_ga102_key_last = index;
    entry = &v9x_d3d_ga102_keys[index];
    if (++v9x_d3d_ga102_key_serial == 0ul) {
        v9x_d3d_ga102_key_serial = 1ul;
    }
    entry->serial = v9x_d3d_ga102_key_serial;
    entry->key = *key;
    v9x_d3d_ga102_copy_words(entry->floats, sets->floats,
                             sizeof(entry->floats));
    return entry->serial;
}

/*
 * What is the same for all three: the vertices and indices, the viewport and
 * the cull. primitive's corners are in the indices. 0 for what this does not
 * take.
 */
static int v9x_d3d_ga102_object(const V9X_R3D_TNL *tnl,
                                const V9X_D3D_FVF_SOURCE *source,
                                DWORD primitive, struct v9x_d3d_vs9 *vs,
                                V9X_D3D_GA102_FEED *feed)
{
    DWORD low = source->index_low;
    DWORD high = source->index_high;
    DWORD index;

    if (tnl->indices == 0 || tnl->index_count == 0ul ||
        tnl->segment_count != 0ul || source->vertices == 0 ||
        source->stride == 0ul || (source->stride & 3ul) != 0ul ||
        !(tnl->viewport_width >= 1.0f) || !(tnl->viewport_height >= 1.0f) ||
        !(tnl->viewport_x >= 0.0f) || !(tnl->viewport_y >= 0.0f)) {
        return 0;
    }
    if (low == V9X_D3D_FVF_NONE) {
        low = 0xfffful;
        high = 0ul;
        for (index = 0ul; index < tnl->index_count; ++index) {
            low = tnl->indices[index] < low ? tnl->indices[index] : low;
            high = tnl->indices[index] > high ? tnl->indices[index] : high;
        }
    }
    if (high < low || (source->gather != 0 && low != 0ul)) {
        return 0;
    }
    for (index = 0ul; index < sizeof(*vs); ++index) {
        ((v9x_u8 *)vs)[index] = 0u;
    }
    *feed = v9x_d3d_ga102_feed9;
    feed->gather = source->gather;
    feed->low = low;

    vs->vertex_count = high - low + 1ul;
    vs->stream_data[0] = source->vertices + low * source->stride;
    vs->stream_stride[0] = source->stride;
    vs->stream_bytes[0] = vs->vertex_count * source->stride;
    vs->primitive = primitive;
    vs->indices = tnl->indices;
    vs->index_count = tnl->index_count;
    vs->viewport[0] = tnl->viewport_x;
    vs->viewport[1] = tnl->viewport_y;
    vs->viewport[2] = tnl->viewport_width;
    vs->viewport[3] = tnl->viewport_height;
    vs->viewport[4] = tnl->depth_near;
    vs->viewport[5] = tnl->depth_far;
    vs->vport_rect[0] = (DWORD)v9x_float_to_long(tnl->viewport_x);
    vs->vport_rect[1] = (DWORD)v9x_float_to_long(tnl->viewport_y);
    vs->vport_rect[2] = vs->vport_rect[0] +
                        (DWORD)v9x_float_to_long(tnl->viewport_width);
    vs->vport_rect[3] = vs->vport_rect[1] +
                        (DWORD)v9x_float_to_long(tnl->viewport_height);
    vs->cull = tnl->cull;
    vs->z_clip = 1ul;
    vs->planes = 0ul;
    if (source->points != 0ul) {
        /* Four vertices each, and an index is 16 bits. */
        if (vs->vertex_count > 0x10000ul / V9X_D3D_GA102_CORNERS) {
            return 0;
        }
        feed->listed = 1ul;
        vs->primitive = V9X_D3DPT_TRIANGLELIST;
        vs->index_count = tnl->index_count * 6ul;
        vs->cull = V9X_D3D_VS9_CULL_NONE;
        vs->points = V9X_D3D_VS9_POINTS |
                     (source->sprite != 0ul ? V9X_D3D_VS9_SPRITE : 0ul);
        vs->point_fig[0] = 1.0f / tnl->viewport_width;
        vs->point_fig[1] = 1.0f / tnl->viewport_height;
    }
    return 1;
}

/* The state and pixels of a draw under the stages' combine. Its target's
 * slot; null, and counted, when it cannot be drawn. */
static V9X_D3D_GA102_SLOT *v9x_d3d_ga102_prepare_combine(
    const V9X_R3D_DRAW *draw, V9X_D3D_GA102_RUN *run)
{
    V9X_D3D_GA102_VIEW view;
    V9X_D3D_GA102_SLOT *slot = 0;
    v9x_u32 reason;

    /* Whether it can be drawn at all, before a slot is loaded for it. */
    reason = v9x_d3d_ga102_map(draw, 0, 0, &run->state,
                               v9x_d3d_ga102_headers4,
                               v9x_d3d_ga102_samplers4, 0);
    if (reason == V9X_D3D_GA102_REFUSE_NONE) {
        slot = v9x_d3d_ga102_take_view(draw, &view);
        if (slot == 0) {
            return 0;
        }
        reason = v9x_d3d_ga102_map(draw, 1, &view, &run->state,
                                   v9x_d3d_ga102_headers4,
                                   v9x_d3d_ga102_samplers4, 0);
    }
    if (reason != V9X_D3D_GA102_REFUSE_NONE) {
        v9x_d3d_ga102_count_refusal(draw, reason);
        return 0;
    }
    run->state.combine.flat = draw->shade_mode == V9X_R3D_SHADE_FLAT ? 1ul :
                                                                       0ul;
    v9x_d3d_ga102_combine_constants(&run->state, v9x_d3d_ga102_constants4);
    run->draw = draw;
    run->shader9 = 0;
    run->shader11 = 0;
    run->headers = v9x_d3d_ga102_headers4;
    run->samplers = v9x_d3d_ga102_samplers4;
    run->tables = run->state.combine.units;
    run->constants = v9x_d3d_ga102_constants4;
    run->constant_words = V9X_GA102_D3D_PC_WORDS;
    return slot;
}

/* vs drawn under either. The core's answers: 1 drawn, -1 nothing was. */
static int v9x_d3d_ga102_object_draw(const V9X_R3D_DRAW *draw,
                                     const V9X_R3D_SHADER *shader,
                                     const struct v9x_d3d_vs9 *vs,
                                     V9X_D3D_GA102_FEED *feed, DWORD fog)
{
    V9X_D3D_GA102_RUN run;
    V9X_D3D_GA102_SLOT *slot;

    feed->give = fog != 0ul ? V9X_GA102_VS_GIVE_FOG_ALPHA : 0ul;
    if (shader != 0) {
        slot = v9x_d3d_ga102_prepare11(
            draw, shader, draw->shade_mode == V9X_R3D_SHADE_FLAT ? 1ul : 0ul,
            &run);
    } else {
        feed->give |= V9X_GA102_VS_GIVE_PAIRS;
        slot = v9x_d3d_ga102_prepare_combine(draw, &run);
    }
    if (slot == 0) {
        return -1;
    }
    return v9x_d3d_ga102_fetched_body(&run, vs, feed, slot) > 0 ? 1 : -1;
}

/* Input v from offset at of stream 0, unless the vertex has none. */
static void v9x_d3d_ga102_input(struct v9x_d3d_vs9 *vs, DWORD v, DWORD at,
                                DWORD type)
{
    if (at == V9X_D3D_FVF_NONE) {
        vs->inputs.defaulted |= 1ul << v;
        return;
    }
    vs->inputs.inputs |= 1ul << v;
    vs->inputs.stream[v] = 0ul;
    vs->inputs.offset[v] = at;
    vs->inputs.type[v] = type;
}

/* The fixed function's vertices; shader null for the stages' combine. */
static int v9x_d3d_ga102_fixed(const V9X_R3D_DRAW *draw,
                               const V9X_R3D_SHADER *shader,
                               const V9X_R3D_TNL *tnl,
                               const V9X_D3D_FVF_SOURCE *source)
{
    /* log2 e, FLT_MAX, 0, 1 and 1e-20: d3d_ffvs.c's own. */
    static const v9x_u32 own[2][4] = {
        { 0x3fb8aa3bul, 0x7f7ffffful, 0ul, 0x3f800000ul },
        { 0x1e3ce508ul, 0ul, 0ul, 0ul }
    };
    struct v9x_d3d_vs9 vs;
    V9X_D3D_GA102_FEED feed;
    V9X_D3D_FFVS_SETS sets;
    const V9X_R3D_TNL_KEY *key = tnl->key;
    DWORD unit;
    DWORD at;

    if (key == 0 || tnl->constants == 0 || key->blend != 0ul ||
        v9x_r3d_tnl_key_check(key) != V9X_STATUS_OK ||
        ((key->inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul &&
         source->normal == V9X_D3D_FVF_NONE) ||
        (source->points == 0ul && tnl->index_count % 3ul != 0ul) ||
        !v9x_d3d_ga102_object(tnl, source, V9X_D3DPT_TRIANGLELIST, &vs,
                              &feed)) {
        return -1;
    }
    v9x_d3d_ga102_input(&vs, 0ul, 0ul, V9X_D3D_GA102_TYPE_FLOAT(3ul));
    v9x_d3d_ga102_input(&vs, 1ul, source->normal,
                        V9X_D3D_GA102_TYPE_FLOAT(3ul));
    v9x_d3d_ga102_input(&vs, 2ul, source->diffuse, V9X_D3D_GA102_TYPE_COLOUR);
    v9x_d3d_ga102_input(&vs, 3ul, source->specular,
                        V9X_D3D_GA102_TYPE_COLOUR);
    for (unit = 0ul; unit < V9X_D3D_FFVS_SETS_MOST; ++unit) {
        at = unit < 2ul ? source->tex[unit] : source->tex23[unit - 2ul];
        sets.set[unit] = unit;
        sets.floats[unit] = at == V9X_D3D_FVF_NONE ? 0ul :
                            unit < 2ul ? source->tex_floats[unit] :
                                         source->tex23_floats[unit - 2ul];
        if (sets.floats[unit] == 0ul || sets.floats[unit] > 4ul) {
            sets.floats[unit] = 0ul;
            at = V9X_D3D_FVF_NONE;
        }
        v9x_d3d_ga102_input(&vs, V9X_D3D_FFVS_V_TEXTURE(unit), at,
                            V9X_D3D_GA102_TYPE_FLOAT(sets.floats[unit]));
    }
    v9x_d3d_ga102_input(&vs, V9X_D3D_FFVS_V_PSIZE, source->psize,
                        V9X_D3D_GA102_TYPE_FLOAT(1ul));
    sets.divide = 1ul;
    if (source->points != 0ul) {
        vs.point_fig[2] = tnl->constants->point[1];
        vs.point_fig[3] = tnl->constants->point[2];
        vs.point_fig[4] = tnl->constants->point[0];
    }

    v9x_d3d_ga102_copy_words(v9x_d3d_ga102_block, tnl->constants,
                             sizeof(*tnl->constants));
    v9x_d3d_ga102_copy_words(v9x_d3d_ga102_block[V9X_D3D_FFVS_DEF_FIRST], own,
                             sizeof(own));
    vs.constants = (const v9x_u32 (*)[4])v9x_d3d_ga102_block;
    feed.constants = V9X_D3D_FFVS_DEF_FIRST + 2ul;
    feed.key = key;
    feed.sets = &sets;
    vs.owner = v9x_d3d_ga102_keys;
    vs.serial = v9x_d3d_ga102_key_find(key, &sets);
    return v9x_d3d_ga102_object_draw(draw, shader, &vs, &feed, key->fog_mode);
}

/* d3d_internal.h, draw_tnl_fvf. */
static int v9x_d3d_ga102_draw_tnl_fvf(const V9X_R3D_DRAW *draw,
                                      const V9X_R3D_TNL *tnl,
                                      const V9X_D3D_FVF_SOURCE *source)
{
    DWORD started;
    int drawn;

    if (draw == 0 || tnl == 0 || source == 0 || !v9x_d3d_ga102_ready()) {
        return -1;
    }
    started = V9X_TIME_BEGIN();
    drawn = v9x_d3d_ga102_fixed(draw, 0, tnl, source);
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return drawn;
}

/* d3d_internal.h, draw_shader_tnl. */
static int v9x_d3d_ga102_draw_shader_tnl(const V9X_R3D_DRAW *draw,
                                         const V9X_R3D_SHADER *shader,
                                         const V9X_R3D_TNL *tnl,
                                         const V9X_D3D_FVF_SOURCE *source)
{
    DWORD started;
    int drawn;

    if (draw == 0 || shader == 0 || shader->program == 0 || tnl == 0 ||
        source == 0 || !v9x_d3d_ga102_ready()) {
        return -1;
    }
    started = V9X_TIME_BEGIN();
    drawn = v9x_d3d_ga102_fixed(draw, shader, tnl, source);
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return drawn;
}

/* Under a DirectX 8 vertex shader, its elements from streams 0 and 1. */
static int v9x_d3d_ga102_vs11_body(const V9X_R3D_DRAW *draw,
                                   const V9X_R3D_TNL *tnl,
                                   const V9X_D3D_FVF_SOURCE *source,
                                   const V9X_D3D_VS11_DRAW *vs11,
                                   const V9X_R3D_SHADER *shader)
{
    const V9X_VS11_PROGRAM *program = vs11->program;
    const V9X_VS11_ELEMENT *element;
    struct v9x_d3d_vs9 vs;
    V9X_D3D_GA102_FEED feed;
    union {
        DWORD bits;
        float f;
    } value;
    DWORD index;

    if (vs11->clip != 0u ||
        (vs11->points != 0u) != (source->points != 0ul) ||
        (source->points == 0ul &&
         tnl->index_count % (vs11->lines != 0u ? 2ul : 3ul) != 0ul) ||
        !v9x_d3d_ga102_object(tnl, source, vs11->lines != 0u ?
                                               V9X_D3DPT_LINELIST :
                                               V9X_D3DPT_TRIANGLELIST,
                              &vs, &feed)) {
        return -1;
    }
    if (vs11->lines != 0u) {
        vs.cull = V9X_D3D_VS9_CULL_NONE;
    }
    if (vs11->stream1 != 0) {
        vs.stream_data[1] = vs11->stream1 + feed.low * vs11->stride1;
        vs.stream_stride[1] = vs11->stride1;
        vs.stream_bytes[1] = vs.vertex_count * vs11->stride1;
    }
    /* An input that is read and not declared is DirectX 9's: 0, 0, 0, 1. */
    vs.inputs.defaulted = 0xfffful;
    for (index = 0ul; index < program->elements; ++index) {
        element = &program->element[index];
        if (element->stream > 1ul || element->type >= V9X_D3D_GA102_TYPES8 ||
            element->reg >= V9X_GA102_VS_INPUTS) {
            return -1;
        }
        vs.inputs.defaulted &= ~(1ul << element->reg);
        vs.inputs.inputs |= 1ul << element->reg;
        vs.inputs.stream[element->reg] = element->stream;
        vs.inputs.offset[element->reg] = element->offset;
        vs.inputs.type[element->reg] = element->type;
    }
    for (index = 0ul; index < 3ul && vs11->points != 0u; ++index) {
        /* The size, the least and the most to the figures' order. */
        value.bits = vs11->point[index];
        vs.point_fig[index == 0ul ? 4ul : index + 1ul] = value.f;
    }
    feed.from = V9X_GA102_VS_FROM_SAME & ~0xfffful;
    for (index = 0ul; index < 4ul; ++index) {
        feed.from |= (v9x_u32)(vs11->texture_from[index] & 7u)
                     << (4u * (unsigned)index);
    }
    feed.vs11 = program;
    feed.constants = program->constants;
    vs.constants = (const v9x_u32 (*)[4])vs11->constants;
    vs.owner = program;
    vs.serial = vs11->id;
    return v9x_d3d_ga102_object_draw(draw, shader, &vs, &feed, vs11->fog);
}

/* d3d_internal.h, draw_vs11. */
static int v9x_d3d_ga102_draw_vs11(const V9X_R3D_DRAW *draw,
                                   const V9X_R3D_TNL *tnl,
                                   const V9X_D3D_FVF_SOURCE *source,
                                   const V9X_D3D_VS11_DRAW *vs11,
                                   const V9X_R3D_SHADER *shader)
{
    DWORD started;
    int drawn;

    if (draw == 0 || tnl == 0 || source == 0 || vs11 == 0 ||
        vs11->program == 0 || vs11->constants == 0 ||
        !v9x_d3d_ga102_ready()) {
        return -1;
    }
    started = V9X_TIME_BEGIN();
    drawn = v9x_d3d_ga102_vs11_body(draw, tnl, source, vs11, shader);
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return drawn;
}


/* ---- Z buffers. ---- */

/* ddhal_internal.h: value a cell, its depth on the cell's own scale.
 * Declined for a Z buffer this engine did not place. */
int v9x_d3d_ga102_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                             DWORD value, DWORD mask)
{
    v9x_u32 words[192];
    struct v9x_ga102_push push;
    struct v9x_ga102_rect area;
    const V9X_D3D_GA102_DEPTH *depth;
    DWORD offset;

    if (surface == 0 || rect == 0 || surface->lpGbl == 0 ||
        rect[0] < 0l || rect[1] < 0l || rect[2] <= rect[0] ||
        rect[3] <= rect[1]) {
        return V9X_BLT_DECLINED;
    }
    offset = v9x_surface_sample_offset(surface);
    depth = offset != V9X_D3D_GA102_NONE ? v9x_d3d_ga102_depth_at(offset) :
                                           0;
    if (depth == 0 || !v9x_d3d_ga102_begin()) {
        return V9X_BLT_DECLINED;
    }
    area.x0 = (v9x_u32)rect[0];
    area.y0 = (v9x_u32)rect[1];
    area.x1 = (v9x_u32)rect[2];
    area.y1 = (v9x_u32)rect[3];
    v9x_ga102_push_init(&push, words, sizeof(words) / sizeof(words[0]));
    if (v9x_ga102_d3d_push_clear_zeta(
            &push, &depth->tiled, depth->bytes, &area,
            v9x_d3d_ga102_fill_parts(mask, depth->cell),
            v9x_d3d_ga102_depth_bits(value, depth->cell), value >> 24) !=
            V9X_STATUS_OK ||
        !v9x_d3d_ga102_send(&push, 0)) {
        return V9X_BLT_DECLINED;
    }
    return V9X_BLT_DONE;
}

/*
 * The record and a slot; its DirectDraw memory is placed by the caller.
 *
 * A 16-bit Z buffer is one here too, not a float: depths a program expects
 * to tie in 16 bits do (V9XD32's T5). One too large for the 16-bit slots
 * has 24.
 */
static V9X_D3D_GA102_DEPTH *v9x_d3d_ga102_new_depth(DWORD width,
                                                    DWORD height, DWORD cell)
{
    V9X_D3D_GA102_DEPTH *depth;
    v9x_u32 total;
    DWORD index;

    for (index = 0ul; index < V9X_GA102_VM_SLOTS; ++index) {
        depth = &v9x_d3d_ga102_depths[index];
        if (depth->used != 0ul) {
            continue;
        }
        depth->cell = cell;
        depth->tiled.width = width;
        depth->tiled.height = height;
        depth->tiled.tiled = 1ul;
        if (cell == 2ul) {
            depth->bytes = 2ul;
            depth->tiled.address = V9X_GA102_VM_ZETA16 +
                                   index * V9X_GA102_VM_ZETA16_BYTES;
            v9x_ga102_d3d_tiled(width, height, 2ul, &depth->tiled.pitch,
                                &depth->tiled.block, &total);
            if (total <= V9X_GA102_VM_ZETA16_BYTES) {
                return depth;
            }
        }
        depth->bytes = 4ul;
        depth->tiled.address = V9X_GA102_VM_ZETA +
                               index * V9X_GA102_VM_SLOT_BYTES;
        v9x_ga102_d3d_tiled(width, height, 4ul, &depth->tiled.pitch,
                            &depth->tiled.block, &total);
        return total <= V9X_GA102_VM_SLOT_BYTES ? depth : 0;
    }
    return 0;
}

/* ---- Surfaces. ---- */

/* DDSCAPS2_CUBEMAP_POSITIVEX, the first of the six faces' bits. */
#define V9X_D3D_GA102_CUBE_POSITIVEX 0x00000400ul
#define V9X_D3D_GA102_CUBE_SURFACES  (V9X_GA102_D3D_CUBE_FACES * \
                                      V9X_GA102_D3D_LEVELS_MAX)

/* The DWORD at byte `at` of a surface's DDRAWI_DDRAWSURFACE_MORE, 0 when
 * unreadable: V9X_DD_SURFACE_MORE_CAPS2 and its like. */
static DWORD v9x_d3d_ga102_more(const V9X_DD_SURFACE_LCL *surface, DWORD at)
{
    const BYTE *more;

    if (surface->lpSurfMore == 0ul) {
        return 0ul;
    }
    more = (const BYTE *)surface->lpSurfMore;
    if (IsBadReadPtr(more, at + 4ul)) {
        return 0ul;
    }
    return *(const DWORD *)(more + at);
}

static DWORD v9x_d3d_ga102_caps2(const V9X_DD_SURFACE_LCL *surface)
{
    return v9x_d3d_ga102_more(surface, V9X_DD_SURFACE_MORE_CAPS2);
}

/* The levels of the DirectX 9 chain surface is the top of, whose others
 * come with no surface: every one its edges allow, or the runtime's own
 * count when it sends a smaller one (Windows 98 sends none). 0 for any
 * other surface. */
static DWORD v9x_d3d_ga102_lightweight(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD longest = (DWORD)surface->lpGbl->wWidth;
    DWORD possible = 1ul;
    DWORD count;

    if ((v9x_d3d_ga102_more(surface, V9X_DD_SURFACE_MORE_CAPS3) &
         V9X_DDSCAPS3_LIGHTWEIGHTMIPMAP) == 0ul) {
        return 0ul;
    }
    if ((DWORD)surface->lpGbl->wHeight > longest) {
        longest = (DWORD)surface->lpGbl->wHeight;
    }
    while (longest > 1ul && possible < V9X_GA102_D3D_LEVELS_MAX) {
        longest >>= 1;
        ++possible;
    }
    count = v9x_d3d_ga102_more(surface, V9X_DD_SURFACE_MORE_MIPMAPCOUNT);
    return count != 0ul && count < possible ? count : possible;
}

static v9x_u32 v9x_d3d_ga102_pitch(DWORD bytes)
{
    return (bytes + V9X_D3D_GA102_PITCH_ALIGN - 1ul) &
           ~(V9X_D3D_GA102_PITCH_ALIGN - 1ul);
}

/* The face a surface is, by its DDSCAPS2, +X -X +Y -Y +Z -Z; the count of
 * them for none, or for more than one. */
static DWORD v9x_d3d_ga102_cube_face(DWORD caps2)
{
    DWORD bits = caps2 & V9X_DDSCAPS2_CUBEMAP_ALLFACES;
    DWORD face;

    for (face = 0ul; face < V9X_GA102_D3D_CUBE_FACES; ++face) {
        if (bits == (V9X_D3D_GA102_CUBE_POSITIVEX << face)) {
            break;
        }
    }
    return face;
}

/* Free records in a row for a cube's faces, null without them. */
static V9X_D3D_GA102_MIP *v9x_d3d_ga102_mip_six(void)
{
    DWORD run = 0ul;
    DWORD index;

    for (index = 0ul; index < V9X_D3D_GA102_MIPS; ++index) {
        run = v9x_d3d_ga102_mips[index].used == 0ul ? run + 1ul : 0ul;
        if (run == V9X_GA102_D3D_CUBE_FACES) {
            return &v9x_d3d_ga102_mips[index + 1ul - run];
        }
    }
    return 0;
}

/*
 * A cube: the runtime's list is six faces, each its top and then its levels,
 * +X first (d3d_nv50.c). Its place in the pool is found before anything is
 * placed, since a cube is sampled from there or not at all. NOTHANDLED,
 * having touched nothing, for a list that is not those surfaces once each.
 */
static DWORD v9x_d3d_ga102_create_cube(V9X_DDHAL_CREATESURFACEDATA *data,
                                       DWORD bytes, DWORD edge)
{
    static v9x_u32 pitches[V9X_D3D_GA102_CUBE_SURFACES];
    static v9x_u32 rows[V9X_D3D_GA102_CUBE_SURFACES];
    static V9X_DD_SURFACE_LCL *sorted[V9X_D3D_GA102_CUBE_SURFACES];
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    V9X_D3D_GA102_MIP *slot;
    DWORD levels = data->dwSCnt / V9X_GA102_D3D_CUBE_FACES;
    DWORD side = (DWORD)list[0]->lpGbl->wWidth;
    v9x_u32 step;
    DWORD whole;
    DWORD offset;
    DWORD reason;
    DWORD index;
    DWORD level;
    DWORD face;
    DWORD size;

    if (levels == 0ul || levels > V9X_GA102_D3D_LEVELS_MAX ||
        data->dwSCnt != levels * V9X_GA102_D3D_CUBE_FACES) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        sorted[index] = 0;
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        const V9X_DD_SURFACE_LCL *member = list[index];

        if (member == 0 || member->lpGbl == 0 ||
            (member->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        face = v9x_d3d_ga102_cube_face(v9x_d3d_ga102_caps2(member));
        size = (DWORD)member->lpGbl->wWidth;
        for (level = 0ul; level < levels; ++level) {
            if (size == ((side >> level) != 0ul ? side >> level : 1ul)) {
                break;
            }
        }
        if (face == V9X_GA102_D3D_CUBE_FACES || level == levels ||
            (DWORD)member->lpGbl->wHeight != size ||
            sorted[face * levels + level] != 0) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        sorted[face * levels + level] = list[index];
        pitches[index] = v9x_d3d_ga102_pitch((size + edge - 1ul) / edge *
                                             bytes);
        rows[index] = (size + edge - 1ul) / edge;
    }

    slot = v9x_d3d_ga102_mip_six();
    if (slot == 0 && v9x_d3d_ga102_drop_spares()) {
        slot = v9x_d3d_ga102_mip_six();
    }
    v9x_hal->d3d_diagnostics.nv50_pool_size = V9X_GA102_VM_POOL_BYTES;
    whole = 0ul;
    offset = V9X_D3D_GA102_NONE;
    if (slot != 0 && v9x_ga102_d3d_cube(side, levels, bytes, edge,
                                        slot->offsets, slot->blocks, &step)) {
        whole = (step * V9X_GA102_D3D_CUBE_FACES + V9X_D3D_GA102_POOL_ALIGN -
                 1ul) & ~(V9X_D3D_GA102_POOL_ALIGN - 1ul);
        offset = v9x_d3d_ga102_pool_take(whole);
        if (offset == V9X_D3D_GA102_NONE && v9x_d3d_ga102_drop_spares()) {
            offset = v9x_d3d_ga102_pool_take(whole);
        }
    }
    if (offset == V9X_D3D_GA102_NONE) {
        ++v9x_hal->d3d_diagnostics.nv50_pool_refused;
        data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    reason = v9x_d3d_place_each(data, V9X_D3D_GA102_SURFACE_ALIGN, pitches,
                                rows);
    if (reason == V9X_D3D_PLACE_ALLOC) {
        data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (reason != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (face = 0ul; face < V9X_GA102_D3D_CUBE_FACES; ++face) {
        for (level = 0ul; level < levels; ++level) {
            slot[face].offsets[level] = slot->offsets[level];
            slot[face].blocks[level] = slot->blocks[level];
        }
        slot[face].cube = face + 1ul;
        slot[face].pool_offset = offset + face * step;
        /* The last one's to the end of the piece. */
        slot[face].pool_bytes = face + 1ul == V9X_GA102_D3D_CUBE_FACES ?
                                whole - face * step : step;
        v9x_d3d_ga102_mip_fill(&slot[face], &sorted[face * levels], levels,
                               bytes, edge);
    }
    ++v9x_hal->d3d_diagnostics.texture_placed;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * A volume: one surface a level, its slices in dwCaps4 (d3d_eg.c), each
 * level's rows end to end, slice after slice, which its lSlicePitch
 * (dwBlockSizeY) says to the core's VOLUMEBLT. As a cube, sampled from the
 * pool or not at all, so its place there is found first.
 */
static DWORD v9x_d3d_ga102_create_volume(V9X_DDHAL_CREATESURFACEDATA *data,
                                         DWORD bytes)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    v9x_u32 pitches[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 rows[V9X_GA102_D3D_LEVELS_MAX];
    V9X_D3D_GA102_MIP *slot = v9x_d3d_ga102_mip_free();
    DWORD width = (DWORD)list[0]->lpGbl->wWidth;
    DWORD height = (DWORD)list[0]->lpGbl->wHeight;
    DWORD whole = v9x_d3d_ga102_more(list[0], V9X_DD_SURFACE_MORE_CAPS4);
    DWORD depth = whole;
    DWORD reason;
    DWORD level;
    v9x_u32 total;

    if (data->dwSCnt > V9X_GA102_D3D_LEVELS_MAX ||
        width > V9X_D3D_CAPS9_MAX_VOLUME_EXTENT ||
        height > V9X_D3D_CAPS9_MAX_VOLUME_EXTENT ||
        depth > V9X_D3D_CAPS9_MAX_VOLUME_EXTENT) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (level = 0ul; level < data->dwSCnt; ++level) {
        const V9X_DD_SURFACE_LCL *member = list[level];

        if (member == 0 || member->lpGbl == 0 || depth == 0ul ||
            (member->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
            (DWORD)member->lpGbl->wWidth != width ||
            (DWORD)member->lpGbl->wHeight != height ||
            v9x_d3d_ga102_more(member, V9X_DD_SURFACE_MORE_CAPS4) != depth) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        pitches[level] = v9x_d3d_ga102_pitch(width * bytes);
        rows[level] = height * depth;
        width = width > 1ul ? width >> 1 : 1ul;
        height = height > 1ul ? height >> 1 : 1ul;
        depth = depth > 1ul ? depth >> 1 : 1ul;
    }
    v9x_hal->d3d_diagnostics.nv50_pool_size = V9X_GA102_VM_POOL_BYTES;
    if (slot == 0 && v9x_d3d_ga102_drop_spares()) {
        slot = v9x_d3d_ga102_mip_free();
    }
    if (slot != 0 &&
        v9x_ga102_d3d_volume((DWORD)list[0]->lpGbl->wWidth,
                             (DWORD)list[0]->lpGbl->wHeight, whole,
                             data->dwSCnt, bytes, slot->offsets,
                             slot->slices, &total)) {
        slot->pool_bytes = (total + V9X_D3D_GA102_POOL_ALIGN - 1ul) &
                           ~(V9X_D3D_GA102_POOL_ALIGN - 1ul);
        slot->pool_offset = v9x_d3d_ga102_pool_take(slot->pool_bytes);
        if (slot->pool_offset == V9X_D3D_GA102_NONE &&
            v9x_d3d_ga102_drop_spares()) {
            slot->pool_offset = v9x_d3d_ga102_pool_take(slot->pool_bytes);
        }
    } else {
        slot = 0;
    }
    if (slot == 0 || slot->pool_offset == V9X_D3D_GA102_NONE) {
        ++v9x_hal->d3d_diagnostics.nv50_pool_refused;
        data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    reason = v9x_d3d_place_each(data, V9X_D3D_GA102_SURFACE_ALIGN, pitches,
                                rows);
    if (reason == V9X_D3D_PLACE_ALLOC) {
        data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (reason != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    for (level = 0ul; level < data->dwSCnt; ++level) {
        slot->linear[level] = v9x_surface_sample_offset(list[level]);
        slot->linear_pitch[level] = pitches[level];
        slot->blocks[level] = 0ul;
        list[level]->lpGbl->dwBlockSizeY =
            pitches[level] * (DWORD)list[level]->lpGbl->wHeight;
    }
    slot->cube = 0ul;
    slot->depth = whole;
    v9x_d3d_ga102_mip_keep(slot, list[0], data->dwSCnt, bytes, 1ul);
    ++v9x_hal->d3d_diagnostics.texture_placed;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* The top of a DirectX 9 chain with its other levels after it in one block.
 * 0, having placed nothing, for any other surface. Without room for the block
 * or its tiled copy that is the answer: the runtime throws another texture
 * out, where one placed as its top alone would be drawn without its levels. */
static int v9x_d3d_ga102_create_chain(V9X_DDHAL_CREATESURFACEDATA *data,
                                      DWORD bytes, DWORD edge)
{
    const V9X_DD_SURFACE_LCL *top =
        ((V9X_DD_SURFACE_LCL **)data->lplpSList)[0];
    v9x_u32 offsets[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 pitches[V9X_GA102_D3D_LEVELS_MAX];
    V9X_D3D_GA102_MIP *slot;
    DWORD levels = v9x_d3d_ga102_lightweight(top);
    DWORD width = (DWORD)top->lpGbl->wWidth;
    DWORD height = (DWORD)top->lpGbl->wHeight;
    DWORD total = 0ul;
    DWORD level;
    DWORD base;
    DWORD reason;

    if (levels < 2ul) {
        return 0;
    }
    slot = v9x_d3d_ga102_mip_room(top, levels, bytes, edge);
    if (slot == 0) {
        data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
        return 1;
    }
    for (level = 0ul; level < levels; ++level) {
        pitches[level] = v9x_d3d_ga102_pitch((width + edge - 1ul) / edge *
                                             bytes);
        offsets[level] = total;
        total += (pitches[level] * ((height + edge - 1ul) / edge) +
                  V9X_D3D_GA102_SURFACE_ALIGN - 1ul) &
                 ~(V9X_D3D_GA102_SURFACE_ALIGN - 1ul);
        width = width > 1ul ? width >> 1 : 1ul;
        height = height > 1ul ? height >> 1 : 1ul;
    }
    reason = v9x_d3d_place_chain(data, V9X_D3D_GA102_SURFACE_ALIGN, total,
                                 offsets, pitches, &base);
    if (reason == V9X_D3D_PLACE_ALLOC) {
        data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
        return 1;
    }
    if (reason != 0ul) {
        return 0;
    }
    base = v9x_surface_sample_offset(top);
    for (level = 0ul; level < levels; ++level) {
        slot->linear[level] = base + offsets[level];
        slot->linear_pitch[level] = pitches[level];
        slot->slices[level] = 0ul;
    }
    slot->depth = 0ul;
    v9x_d3d_ga102_mip_keep(slot, top, levels, bytes, edge);
    ++v9x_hal->d3d_diagnostics.texture_placed;
    data->ddRVal = V9X_DD_OK;
    return 1;
}

#ifndef V9X_GA102_AS_GF108
/* Level `level` of a chain placed there, for the core's TEXBLT. The rows
 * are DirectDraw's, DXT's too: the tiled copy is made of them. Known by the
 * record alone: the surface the core holds may be a copy whose
 * DDRAWI_DDRAWSURFACE_MORE is gone. */
static int v9x_d3d_ga102_texture_level(const V9X_DD_SURFACE_LCL *surface,
                                       DWORD level, DWORD *memory,
                                       LONG *pitch, DWORD *width,
                                       DWORD *height)
{
    const V9X_D3D_GA102_MIP *mip;
    DWORD offset;

    if (surface == 0 || surface->lpGbl == 0 || level == 0ul ||
        surface->lpGbl->fpVidMem == 0ul) {
        return 0;
    }
    offset = v9x_surface_sample_offset(surface);
    mip = offset != V9X_D3D_GA102_NONE ? v9x_d3d_ga102_mip_at(offset) : 0;
    if (mip == 0 || level >= mip->levels || mip->cube != 0ul ||
        mip->depth != 0ul) {
        return 0;
    }
    *memory = surface->lpGbl->fpVidMem + mip->linear[level] - mip->linear[0];
    *pitch = (LONG)mip->linear_pitch[level];
    *width = (mip->width >> level) != 0ul ? mip->width >> level : 1ul;
    *height = (mip->height >> level) != 0ul ? mip->height >> level : 1ul;
    return 1;
}
#endif

/*
 * Offscreen targets, Z buffers and textures, each surface in a block of its
 * own on the copies' and the table's alignment. A flip chain's buffers come
 * with the primary, which this does not place.
 */
static DWORD v9x_d3d_ga102_create_surface(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list;
    V9X_DD_SURFACE_LCL *surface;
    V9X_D3D_GA102_DEPTH *depth = 0;
    V9X_D3D_GA102_MIP *slot = 0;
    v9x_u32 pitches[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 rows[V9X_GA102_D3D_LEVELS_MAX];
    DWORD bytes = 0ul;
    DWORD edge = 1ul;
    DWORD format;
    DWORD width;
    DWORD height;
    DWORD level;
    DWORD reason;
    DWORD size;
    int texture;

    if (v9x_hal == 0 || data == 0 || data->dwSCnt == 0ul ||
        data->dwSCnt > V9X_D3D_GA102_CUBE_SURFACES || data->lplpSList == 0) {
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
    texture = (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul;
    /* What is drawn into has to fit a slot. */
    level = texture && (surface->ddsCaps & V9X_DDSCAPS_3DDEVICE) == 0ul ?
            V9X_D3D_GA102_TEXTURE_SIDE_MAX : V9X_D3D_GA102_TARGET_SIDE_MAX;
    if (width == 0ul || height == 0ul || width > level || height > level) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }

    if ((surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        texture = 0;
        bytes = v9x_d3d_depth_bytes_per_pixel(surface);
        if (data->dwSCnt != 1ul || (bytes != 2ul && bytes != 4ul)) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        depth = v9x_d3d_ga102_new_depth(width, height, bytes);
        if (depth == 0) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
    } else if (texture) {
        format = v9x_d3d_ga102_format_of(surface, &bytes);
        if (format == V9X_GA102_D3D_TEX_NONE) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        if (V9X_GA102_D3D_TEX_IS_DXT(format)) {
            edge = V9X_D3D_GA102_DXT_EDGE;
        }
        if ((v9x_d3d_ga102_caps2(surface) & V9X_DDSCAPS2_CUBEMAP) != 0ul) {
            return v9x_d3d_ga102_create_cube(data, bytes, edge);
        }
        if ((v9x_d3d_ga102_caps2(surface) & V9X_DDSCAPS2_VOLUME) != 0ul) {
            /* DXT ones are not offered. */
            return edge == 1ul ? v9x_d3d_ga102_create_volume(data, bytes) :
                                 V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        /* A cube's list is longer than a chain may be. */
        if (data->dwSCnt > V9X_GA102_D3D_LEVELS_MAX) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        if (data->dwSCnt == 1ul &&
            v9x_d3d_ga102_create_chain(data, bytes, edge)) {
            return V9X_DDHAL_DRIVER_HANDLED;
        }
    } else if ((surface->ddsCaps & V9X_DDSCAPS_3DDEVICE) != 0ul &&
               (surface->ddsCaps & (V9X_DDSCAPS_PRIMARYSURFACE |
                                    V9X_DDSCAPS_FLIP)) == 0ul) {
        bytes = (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul ?
                surface->lpGbl->ddpfSurface.dwRGBBitCount / 8ul :
                v9x_hal->info.vmiData.ddpfDisplay.dwRGBBitCount / 8ul;
        /* A float one is known by its code and has no bit count. */
        if ((surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul &&
            V9X_GA102_D3D_TEX_IS_FLOAT(
                v9x_d3d_ga102_format_of(surface, &size))) {
            bytes = size;
        } else if (bytes != 2ul && bytes != 4ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        if (data->dwSCnt != 1ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
    } else {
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
        pitches[level] = v9x_d3d_ga102_pitch((width + edge - 1ul) / edge *
                                             bytes);
        rows[level] = (height + edge - 1ul) / edge;
    }
    /* Its tiled copy's place first: a DXT texture is nothing without. */
    if (texture && (data->dwSCnt > 1ul || edge > 1ul)) {
        slot = v9x_d3d_ga102_mip_room(surface, data->dwSCnt, bytes, edge);
        if (slot == 0 && edge > 1ul) {
            data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
    }
    reason = v9x_d3d_place_each(data, V9X_D3D_GA102_SURFACE_ALIGN, pitches,
                                rows);
    if (reason == V9X_D3D_PLACE_ALLOC && texture) {
        /* Out of video memory, not NOTHANDLED: DirectDraw finds room for a
         * small texture where this did not, at a pitch the engine does not
         * sample, and its draws were refused (2,529 of them in Hitman,
         * docs\decisions\2026-12-28-ga102-hitman-memory.md). */
        data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (reason != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    if (depth != 0) {
        width = v9x_surface_sample_offset(surface);
        /* One whose surface went without a word, in another mode. */
        if (v9x_d3d_ga102_depth_at(width) != 0) {
            v9x_d3d_ga102_depth_at(width)->used = 0ul;
        }
        depth->offset = width;
        depth->used = 1ul;
    }
    if (slot != 0) {
        v9x_d3d_ga102_mip_fill(slot, list, data->dwSCnt, bytes, edge);
    }
    ++v9x_hal->d3d_diagnostics.texture_placed;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * DXT levels and the CPU, as the HD 4600's (d3d_hsw.c). Whatever writes a
 * DXT level - the Direct3D 8 runtime uploading a managed texture, or
 * DirectDraw's own Blt - writes its rows of blocks back to back from the
 * address Lock hands out, whatever lPitch says (the 4570, boot 156). This
 * engine keeps those rows on 128 bytes for the 2D engine's copy, so a level
 * whose rows are narrower is pointed, for the lock's length, at a packed
 * copy in the locking process's memory; Unlock writes it back at the
 * level's pitch and points the level home. The pool's copy is then stale
 * (surface_written). Locks come and go under the Win16 lock, a few at a
 * time; HAL statics are shared by every process, the copy is the locking
 * process's own.
 */
#define V9X_D3D_GA102_DXT_LOCKS       8ul

typedef struct v9x_d3d_ga102_dxt_lock {
    const V9X_DD_SURFACE_LCL *surface;
    DWORD process;
    DWORD home;
    BYTE *packed;
} V9X_D3D_GA102_DXT_LOCK;

static V9X_D3D_GA102_DXT_LOCK v9x_d3d_ga102_dxt_locks[V9X_D3D_GA102_DXT_LOCKS];

/* An engine-placed DXT level whose packed rows are narrower than its
 * pitch: its rows of blocks and their bytes; 0 for any other surface. */
static int v9x_d3d_ga102_dxt_level(const V9X_DD_SURFACE_LCL *surface,
                                  DWORD *rows, DWORD *row_bytes)
{
    DWORD bytes = 0ul;

    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        surface->lpGbl->fpVidMem == 0ul ||
        surface->lpGbl->dwBlockSizeX != 0ul ||
        surface->lpGbl->lPitch <= 0l ||
        !V9X_GA102_D3D_TEX_IS_DXT(v9x_d3d_ga102_format_of(surface, &bytes))) {
        return 0;
    }
    *rows = ((DWORD)surface->lpGbl->wHeight + V9X_D3D_GA102_DXT_EDGE - 1ul) /
            V9X_D3D_GA102_DXT_EDGE;
    *row_bytes = ((DWORD)surface->lpGbl->wWidth + V9X_D3D_GA102_DXT_EDGE -
                  1ul) / V9X_D3D_GA102_DXT_EDGE * bytes;
    return *rows != 0ul && *row_bytes < (DWORD)surface->lpGbl->lPitch;
}

static void v9x_d3d_ga102_lock_surface(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_GA102_DXT_LOCK *slot = 0;
    const BYTE *from;
    DWORD rows;
    DWORD row_bytes;
    DWORD pitch;
    DWORD n;
    DWORD row;
    DWORD i;

    if (!v9x_d3d_ga102_dxt_level(surface, &rows, &row_bytes)) {
        return;
    }
    for (n = 0ul; n < V9X_D3D_GA102_DXT_LOCKS; ++n) {
        if (v9x_d3d_ga102_dxt_locks[n].surface == surface) {
            return;     /* already pointed at its packed copy */
        }
        if (slot == 0 && v9x_d3d_ga102_dxt_locks[n].surface == 0) {
            slot = &v9x_d3d_ga102_dxt_locks[n];
        }
    }
    if (slot == 0) {
        return;
    }
    slot->packed = (BYTE *)VirtualAlloc(0, rows * row_bytes,
                                        MEM_COMMIT | MEM_RESERVE,
                                        PAGE_READWRITE);
    if (slot->packed == 0) {
        return;
    }
    pitch = (DWORD)surface->lpGbl->lPitch;
    from = (const BYTE *)surface->lpGbl->fpVidMem;
    for (row = 0ul; row < rows; ++row) {
        for (i = 0ul; i < row_bytes; ++i) {
            slot->packed[row * row_bytes + i] = from[row * pitch + i];
        }
    }
    slot->surface = surface;
    slot->process = GetCurrentProcessId();
    slot->home = surface->lpGbl->fpVidMem;
    surface->lpGbl->fpVidMem = (DWORD)slot->packed;
}

/* Puts a locked DXT level home, its rows written back at its pitch when
 * write_back; nonzero when it was one. */
static int v9x_d3d_ga102_dxt_unlock(const V9X_DD_SURFACE_LCL *surface,
                                   int write_back)
{
    V9X_D3D_GA102_DXT_LOCK *slot = 0;
    BYTE *to;
    DWORD rows;
    DWORD row_bytes;
    DWORD pitch;
    DWORD n;
    DWORD row;
    DWORD i;

    for (n = 0ul; n < V9X_D3D_GA102_DXT_LOCKS; ++n) {
        if (surface != 0 && v9x_d3d_ga102_dxt_locks[n].surface == surface) {
            slot = &v9x_d3d_ga102_dxt_locks[n];
            break;
        }
    }
    if (slot == 0) {
        return 0;
    }
    surface->lpGbl->fpVidMem = slot->home;
    /* The copy lives in the process that locked; from another one only
     * the address can be put back. */
    if (slot->process == GetCurrentProcessId()) {
        if (write_back &&
            v9x_d3d_ga102_dxt_level(surface, &rows, &row_bytes)) {
            pitch = (DWORD)surface->lpGbl->lPitch;
            to = (BYTE *)slot->home;
            for (row = 0ul; row < rows; ++row) {
                for (i = 0ul; i < row_bytes; ++i) {
                    to[row * pitch + i] = slot->packed[row * row_bytes + i];
                }
            }
        }
        (void)VirtualFree(slot->packed, 0ul, MEM_RELEASE);
    }
    slot->surface = 0;
    slot->packed = 0;
    return 1;
}

static void v9x_d3d_ga102_unlock_surface(const V9X_DD_SURFACE_LCL *surface)
{
    (void)v9x_d3d_ga102_dxt_unlock(surface, 1);
}

/* A surface going: its slot, Z or tiled copy with it, and without a copy
 * back, since the memory is no longer the application's. */
static void v9x_d3d_ga102_destroy_surface(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    const V9X_DD_SURFACE_LCL *surface =
        data != 0 ? (const V9X_DD_SURFACE_LCL *)data->lpDDSurface : 0;
    V9X_D3D_GA102_SLOT *slot;
    V9X_D3D_GA102_DEPTH *depth;
    V9X_D3D_GA102_MIP *mip;
    DWORD offset;

    (void)v9x_d3d_ga102_dxt_unlock(surface, 0);
    if (surface != 0 && surface->lpGbl != 0 &&
        surface->lpGbl->fpVidMem != 0ul) {
        offset = v9x_surface_sample_offset(surface);
        if (offset != V9X_D3D_GA102_NONE) {
            /* Whatever is made in its place may be written by the CPU. */
            (void)v9x_ga102_3d_idle();
            slot = v9x_d3d_ga102_slot_of(offset);
            if (slot != 0) {
                slot->owner = V9X_D3D_GA102_NONE;
                slot->dirty = 0ul;
            }
            depth = v9x_d3d_ga102_depth_at(offset);
            if (depth != 0) {
                depth->used = 0ul;
            }
            mip = v9x_d3d_ga102_mip_at(offset);
            if (mip != 0) {
                v9x_d3d_ga102_mip_release(mip);
            }
        }
    }
    (void)v9x_d3d_place_release(data, V9X_D3D_GA102_SURFACE_ALIGN);
}

/* A Blt is about to write the surface, or an Unlock has. */
static void v9x_d3d_ga102_surface_written(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD offset;

    if (surface == 0 || surface->lpGbl == 0) {
        return;
    }
    offset = v9x_surface_sample_offset(surface);
    if (offset != V9X_D3D_GA102_NONE) {
        v9x_d3d_ga102_target_written(offset);
        v9x_d3d_ga102_mip_written(offset);
    }
}

/* Positional: V9X_D3D_ENGINE_OPS is append-only (d3d_internal.h). */
#ifndef V9X_GA102_AS_GF108
/* ---- Queries (d3d_internal.h, query_mark). ---- */

/* A slot's two reports of four words, the end's first as nouveau's. */
#define V9X_D3D_GA102_REPORT_BYTES   16ul
typedef char v9x_d3d_ga102_assert_reports[
    (V9X_D3D_QUERIES * 2ul * V9X_D3D_GA102_REPORT_BYTES <=
     V9X_GA102_3D_REPORTS_BYTES) ? 1 : -1];

static DWORD v9x_d3d_ga102_query_mark(DWORD slot, int end, int last)
{
    v9x_u32 words[16ul + V9X_GA102_3D_RELEASE_WORDS];
    struct v9x_ga102_push push;
    DWORD address;

    if (!v9x_d3d_ga102_ready() || !v9x_d3d_ga102_begin()) {
        return 0ul;
    }
    (void)v9x_ga102_3d_reports(&address);
    address += (slot * 2ul + (end ? 0ul : 1ul)) * V9X_D3D_GA102_REPORT_BYTES;
    v9x_ga102_push_init(&push, words, sizeof(words) / sizeof(words[0]));
    if (!end) {
        v9x_ga102_push_pixel_count(&push, 1ul);
    }
    v9x_ga102_push_pixel_report(&push, address, slot);
    if (last) {
        v9x_ga102_push_pixel_count(&push, 0ul);
    }
    return v9x_d3d_ga102_send(&push, 0) ? v9x_ga102_3d_last() : 0ul;
}

static int v9x_d3d_ga102_query_read(v9x_u32 slot, v9x_u32 number,
                                    v9x_u32 *pixels)
{
    volatile DWORD *reports;
    DWORD address;

    if (!v9x_ga102_3d_reached(number)) {
        return 0;
    }
    reports = v9x_ga102_3d_reports(&address) +
              slot * 2ul * (V9X_D3D_GA102_REPORT_BYTES / 4ul);
    *pixels = reports[1] - reports[5];
    return 1;
}
#endif

const V9X_D3D_ENGINE_OPS v9x_d3d_engine_ga102 = {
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
#ifdef V9X_GA102_AS_GF108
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
#else
    1ul,                                /* ddi9 */
    v9x_d3d_ga102_draw_shader9,
    v9x_d3d_ga102_texture_level,
    0,                                  /* texture_write_cells */
    0,                                  /* volume_slice */
    0,                                  /* cpu_access */
    0,                                  /* draw_shader9_fetch */
    v9x_d3d_ga102_draw_shader9_vs,
    0,                                  /* buffers */
    0,                                  /* indexed_available */
    0,                                  /* surface_access */
    0,                                  /* draw_indexed_fvf */
    v9x_d3d_ga102_draw_tnl_fvf,
    v9x_d3d_ga102_draw_shader_tnl,
    0,                                  /* vertex_buffer */
    0,                                  /* vertex_resident */
    v9x_d3d_ga102_draw_vs11,
    1ul,                                /* ps11_extended */
    0,                                  /* draw_vs11_shader9 */
    v9x_d3d_ga102_query_mark,
    v9x_d3d_ga102_query_read
#endif
};
