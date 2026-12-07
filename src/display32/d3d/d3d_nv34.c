/*
 * NVIDIA GeForce FX 5200 (NV34, Rankine) Direct3D engine, by push buffer.
 *
 * Phase 4 of docs\plans\nvidia-nv34-3d.md. The methods come from
 * src\chipsets\nvidia\nv34\nv34_3d.c and the translation from the neutral
 * draw from d3d_nv34_map.c, both host-tested; the V9XN343D probes drew the
 * same methods right on M-28DFMK at 16 and 32 bpp
 * (docs\decisions\2026-12-06-nv34-3d-setup-traps.md, -phase3.md). This
 * file resolves DirectDraw surfaces, places textures, keeps their
 * swizzled copies, writes each draw's fragment program and sends the
 * batch. d3d_rv280.c is the model; the swizzled copies are the RIVA 128's
 * (d3d_nv3.c).
 *
 * eng_nv34.c owns the channel, which GDI's 16-bit arm shares: its 3D begin
 * waits for the engine to be idle and, once per bring-up, loads the 3D
 * context; every batch binds the 3D object on subchannel 7 and ends by
 * binding the 2D object back. The whole state goes with every batch (the
 * builder's init, then the draw's state), so nothing GDI's arm does
 * between batches can leave a stale 3D state.
 *
 * The fragment program is built per draw from the map's key
 * (v9x_nv34_ffp_build) and written into the second half of the engine's
 * reserve, beside the push buffer; the engine is idle when it is written,
 * so one slot serves. Vertices go through the fixed-function path, which
 * divides by w: (sx, sy, sz) times w = 1 / rhw, and w (phase 3's w
 * finding). The core clips every triangle to the target (clip_in_core)
 * and moves Direct3D's pixel centres onto this engine's half-pixel ones;
 * flat shading sends the first vertex's colours with all three.
 *
 * Textures: each video-memory texture is placed with its levels linear,
 * where the application writes them, and a swizzled copy of every level
 * after them, packed, which the engine samples. An Unlock or a Blt into it marks the
 * copy stale (surface_written) and the next draw rebuilds it with the CPU,
 * engine idle. That reads video memory over uncached PCI on M-28DFMK
 * (4.4 MB/s), so a texture upload costs tens of milliseconds; the engine's
 * own swizzle (SIFM) is the plan's answer, not yet built.
 *
 * Emission order is the refusal contract: the mapping is made first, and
 * only then is anything written, so a refused draw writes nothing.
 */
#include "d3d_internal.h"
#include "d3d_caps8.h"
#include "d3d_nv34_map.h"
#include "velocity9x/nv34_2d.h"
#include "velocity9x/nv34_3d.h"

/* Textures, Z buffers and render targets on 64-byte offsets and pitches
 * (the builder's rule, Mesa's nv30 alignment). */
#define V9X_D3D_NV34_SURFACE_ALIGN 64ul
#define V9X_D3D_NV34_TEXTURE_LEVELS 12ul
#define V9X_D3D_NV34_TEXTURES 512ul

/* The program slot: the second half of the engine's 64 KiB reserve, the
 * first being the push buffer (nv34_2d.h). */
#define V9X_D3D_NV34_PROGRAM_AT (V9X_NV34_PUSH_BYTES)

/* Triangles per vertex batch: 30 words a vertex at most (colour, specular,
 * both units' texture coordinates, the fog carrier and the position, five
 * each), so ten triangles, 900 words, and the begin, end and the units'
 * off fit the 1024-word stream. */
#define V9X_D3D_NV34_BATCH_TRIANGLES 10ul

static const V9X_D3D_ENGINE_LIMITS v9x_d3d_nv34_limits = {
    16ul,           /* target_bits_per_pixel */
    65472ul,        /* target_pitch_max: RT_PITCH's 16 bits, 64-aligned */
    64ul,           /* target_pitch_align */
    4096ul,         /* target_dimension_max: the builder's */
    1ul,            /* texture_size_min */
    2048ul,         /* texture_size_max */
    2048.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    V9X_D3D_NV34_SURFACE_ALIGN, /* texture_align */
    1ul,            /* clip_in_core: no guard band measured */
    1ul,            /* depth_pitch_own: RT_PITCH's high half */
    0ul,            /* depth_fill_shift: Z16 FFFFh is far */
    1ul,            /* texture_units */
    1ul,            /* pixel_centre_half: COORD_CONVENTIONS half-integer */
    0ul,            /* depth_tiled: linear */
    65472ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits: Z24S8's, in the top 24 bits
                       (depth32_shift below) */
    0ul,            /* centre_in_engine: the core moves, as it clips */
    /* Two stages in one pass, the builder's stage1 (phase 3's ST). The
     * core clips a two-unit run for this engine too (d3d_core.c,
     * v9x_d3d_draw_two_units). */
    2ul,            /* texture_stages */
    0ul,            /* guard_band_ddi6 */
    /* DXT1/3/5 in DDI 8's list: linear 4x4 blocks, sampled where the
     * application wrote them (phase 3's C6, D3, D5). */
    1ul,            /* dxt_textures */
    0ul,            /* modulate2x */
    0ul,            /* bump_luminance */
    0ul,            /* batch_triangles */
    0ul,            /* indexed_pool_vertices */
    0ul,            /* indexed_two_units */
    8ul,            /* stencil_bits: Z24S8's low byte; ops write since the
                       init sends 03B0h (boot 46) */
    0ul,            /* dx9_features */
    0ul,            /* alpha_targets */
    0ul,            /* luminance16 */
    8ul             /* depth32_shift: Z24S8, depth in bits 31..8 */
};

/* The formats this engine samples, in the order describe_caps publishes
 * them, each measured on the card (V9XN343D /p3, /p3c). */
#define V9X_D3D_NV34_FORMATS 8ul
#define V9X_D3D_NV34_RGB_FORMATS 5ul

/* The RGB formats by bit count and masks; DXT by FourCC, with bits 0 and
 * block the bytes of one 4x4 block. */
typedef struct v9x_d3d_nv34_format {
    DWORD bits;
    DWORD alpha_mask;           /* 0: no DDPF_ALPHAPIXELS */
    DWORD red_mask;
    DWORD green_mask;
    DWORD blue_mask;
    DWORD format;               /* V9X_NV34_3D_TEXFMT_* */
    DWORD fourcc;
    DWORD block;
} V9X_D3D_NV34_FORMAT;

static const V9X_D3D_NV34_FORMAT
    v9x_d3d_nv34_formats[V9X_D3D_NV34_FORMATS] = {
    { 16ul, 0x00000000ul, 0x0000f800ul, 0x000007e0ul, 0x0000001ful,
      V9X_NV34_3D_TEXFMT_R5G6B5 },
    { 16ul, 0x00008000ul, 0x00007c00ul, 0x000003e0ul, 0x0000001ful,
      V9X_NV34_3D_TEXFMT_A1R5G5B5 },
    { 16ul, 0x0000f000ul, 0x00000f00ul, 0x000000f0ul, 0x0000000ful,
      V9X_NV34_3D_TEXFMT_A4R4G4B4 },
    { 32ul, 0xff000000ul, 0x00ff0000ul, 0x0000ff00ul, 0x000000fful,
      V9X_NV34_3D_TEXFMT_A8R8G8B8 },
    { 32ul, 0x00000000ul, 0x00ff0000ul, 0x0000ff00ul, 0x000000fful,
      V9X_NV34_3D_TEXFMT_X8R8G8B8 },
    /* DXT1, 3 and 5: V9XN343D /p3c C6, /p3d D3 and D5 (phase 3). The
     * premultiplied DXT2 and DXT4 are not published (the core's list). */
    { 0ul, 0ul, 0ul, 0ul, 0ul, V9X_NV34_3D_TEXFMT_DXT1, V9X_D3DFMT_DXT1,
      8ul },
    { 0ul, 0ul, 0ul, 0ul, 0ul, V9X_NV34_3D_TEXFMT_DXT3, V9X_D3DFMT_DXT3,
      16ul },
    { 0ul, 0ul, 0ul, 0ul, 0ul, V9X_NV34_3D_TEXFMT_DXT5, V9X_D3DFMT_DXT5,
      16ul }
};

/* One placed texture: its levels linear, where the application writes
 * them, and its swizzled copy of every level, all video-memory offsets.
 * linear is level 0's, by which the record is found. A table, since HAL
 * statics are shared by every process. */
typedef struct v9x_d3d_nv34_record {
    DWORD linear;
    DWORD pitch;
    DWORD levels;
    DWORD level_linear[V9X_D3D_NV34_TEXTURE_LEVELS];
    DWORD level_pitch[V9X_D3D_NV34_TEXTURE_LEVELS];
    DWORD swizzled;
    DWORD width;
    DWORD height;
    DWORD bytes_per_pixel;
    const V9X_D3D_NV34_FORMAT *format;
    int dirty;
    /* What the copy holds: keyed for copy_key (d3d_nv34_map.h), or the
     * plain texels when copy_keyed is 0. */
    int copy_keyed;
    DWORD copy_key;
} V9X_D3D_NV34_RECORD;

static V9X_D3D_NV34_RECORD v9x_d3d_nv34_records[V9X_D3D_NV34_TEXTURES];
static struct v9x_nv34_3d_stream v9x_d3d_nv34_stream;
static struct v9x_nv34_fp v9x_d3d_nv34_program;

/* The surface's entry in v9x_d3d_nv34_formats, or 0. */
static const V9X_D3D_NV34_FORMAT *v9x_d3d_nv34_format_of(
    const V9X_DD_SURFACE_LCL *surface)
{
    const V9X_DDPIXELFORMAT *format;
    DWORD index;

    if (surface == 0 || surface->lpGbl == 0) {
        return 0;
    }
    if ((surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul) {
        format = &surface->lpGbl->ddpfSurface;
    } else {
        format = &v9x_hal->info.vmiData.ddpfDisplay;
    }
    if ((format->dwFlags & V9X_DDPF_RGB) == 0ul) {
        /* DXT, named by FourCC under DDPF_FOURCC or DDPF_D3DFORMAT. */
        if ((format->dwFlags & (V9X_DDPF_FOURCC | V9X_DDPF_D3DFORMAT)) ==
            0ul) {
            return 0;
        }
        for (index = V9X_D3D_NV34_RGB_FORMATS; index < V9X_D3D_NV34_FORMATS;
             ++index) {
            if (format->dwFourCC == v9x_d3d_nv34_formats[index].fourcc) {
                return &v9x_d3d_nv34_formats[index];
            }
        }
        return 0;
    }
    for (index = 0ul; index < V9X_D3D_NV34_RGB_FORMATS; ++index) {
        const V9X_D3D_NV34_FORMAT *entry = &v9x_d3d_nv34_formats[index];
        int alpha = (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul;

        if (format->dwRGBBitCount == entry->bits &&
            alpha == (entry->alpha_mask != 0ul) &&
            (!alpha || format->dwRGBAlphaBitMask == entry->alpha_mask) &&
            format->dwRBitMask == entry->red_mask &&
            format->dwGBitMask == entry->green_mask &&
            format->dwBBitMask == entry->blue_mask) {
            return entry;
        }
    }
    return 0;
}

static int v9x_d3d_nv34_texture_format(const V9X_DD_SURFACE_LCL *surface,
                                       DWORD *format_out)
{
    const V9X_D3D_NV34_FORMAT *entry;

    if (format_out == 0) {
        return 0;
    }
    entry = v9x_d3d_nv34_format_of(surface);
    if (entry == 0) {
        *format_out = V9X_D3D_NV34_TEXTURE_UNKNOWN;
        return 0;
    }
    *format_out = (DWORD)(entry - v9x_d3d_nv34_formats);
    return 1;
}

/*
 * What d3d_nv34_map.c accepts: Z and alpha tests with every function, the
 * blend factors, flat and Gouraud, specular, vertex fog (FOGTABLE drawn
 * per vertex by the core, d3d_fog.h), power-of-two textures to 2048 in
 * five formats, nearest and bilinear, wrap, mirror and clamp,
 * perspective-correct, the DX5 blends but the mask ones, and the four mip
 * filters over the swizzled chain. Source colour keys by a keyed copy and
 * the alpha test (d3d_nv34_map.h); TRANSPARENCY is not claimed, as on the
 * RV280 (d3d_rv280.c), until a game has run keyed.
 */
static void v9x_d3d_nv34_describe_caps(V9X_DD_SHARED *shared)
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
    /* The factors RV280 publishes; the map also takes destination alpha
     * and SRCALPHASAT should an application send them. */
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
        V9X_D3DPSHADECAPS_ALPHAGOURAUDBLEND;
    tri->dwTextureCaps = V9X_D3DPTEXTURECAPS_PERSPECTIVE |
                         V9X_D3DPTEXTURECAPS_POW2 |
                         V9X_D3DPTEXTURECAPS_ALPHA;
    tri->dwTextureFilterCaps = V9X_D3DPTFILTERCAPS_NEAREST |
                               V9X_D3DPTFILTERCAPS_LINEAR |
                               V9X_D3DPTFILTERCAPS_MIPNEAREST |
                               V9X_D3DPTFILTERCAPS_MIPLINEAR |
                               V9X_D3DPTFILTERCAPS_LINEARMIPNEAREST |
                               V9X_D3DPTFILTERCAPS_LINEARMIPLINEAR;
    tri->dwTextureBlendCaps = V9X_D3DPTBLENDCAPS_DECAL |
                              V9X_D3DPTBLENDCAPS_MODULATE |
                              V9X_D3DPTBLENDCAPS_DECALALPHA |
                              V9X_D3DPTBLENDCAPS_MODULATEALPHA |
                              V9X_D3DPTBLENDCAPS_COPY |
                              V9X_D3DPTBLENDCAPS_ADD;
    tri->dwTextureAddressCaps = V9X_D3DPTADDRESSCAPS_WRAP |
                                V9X_D3DPTADDRESSCAPS_MIRROR |
                                V9X_D3DPTADDRESSCAPS_CLAMP;

    shared->d3d_extended_caps.dwSize = sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS);
    shared->d3d_extended_caps.dwMinTextureWidth =
        v9x_d3d_nv34_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureWidth =
        v9x_d3d_nv34_limits.texture_size_max;
    shared->d3d_extended_caps.dwMinTextureHeight =
        v9x_d3d_nv34_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureHeight =
        v9x_d3d_nv34_limits.texture_size_max;
    shared->d3d_extended_caps.dwMinStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMaxStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMinStippleHeight = 0ul;
    shared->d3d_extended_caps.dwMaxStippleHeight = 0ul;
    shared->d3d_global.hwCaps.dwDeviceRenderBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;
    /* Z16, and Z24S8 as a 32-bit cell of 24 bits of depth, which the
     * core also publishes as D24S8 (stencil_bits). */
    shared->d3d_global.hwCaps.dwDeviceZBufferBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;

    /* The RGB formats; DXT goes in DDI 8's list (dxt_textures). */
    for (index = 0ul; index < V9X_D3D_NV34_RGB_FORMATS; ++index) {
        const V9X_D3D_NV34_FORMAT *entry = &v9x_d3d_nv34_formats[index];
        V9X_DDPIXELFORMAT *pf = &shared->texture_formats[index].ddpfPixelFormat;

        shared->texture_formats[index].dwSize = sizeof(V9X_DDSURFACEDESC);
        shared->texture_formats[index].dwFlags =
            V9X_DDSD_CAPS | V9X_DDSD_PIXELFORMAT;
        shared->texture_formats[index].ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
        pf->dwSize = sizeof(V9X_DDPIXELFORMAT);
        pf->dwFlags = V9X_DDPF_RGB |
                      (entry->alpha_mask != 0ul ? V9X_DDPF_ALPHAPIXELS : 0ul);
        pf->dwRGBBitCount = entry->bits;
        pf->dwRBitMask = entry->red_mask;
        pf->dwGBitMask = entry->green_mask;
        pf->dwBBitMask = entry->blue_mask;
        pf->dwRGBAlphaBitMask = entry->alpha_mask;
    }
    shared->d3d_global.lpTextureFormats = &shared->texture_formats[0];
    shared->d3d_global.dwNumTextureFormats = V9X_D3D_NV34_RGB_FORMATS;
    shared->d3d_global.dwNumVertices = 0ul;
    shared->d3d_global.dwNumClipVertices = 0ul;
}

/* The engine row and CAP_D3D, the channel's reserve, and the mapping. */
static int v9x_d3d_nv34_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_NV34 &&
        (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.reserve_offset != 0ul &&
        v9x_hal->fb.linear_base != 0ul;
}

/* The placed texture whose level 0 is at `linear`, or 0. */
static V9X_D3D_NV34_RECORD *v9x_d3d_nv34_find(DWORD linear)
{
    DWORD index;

    for (index = 0ul; index < V9X_D3D_NV34_TEXTURES; ++index) {
        if (v9x_d3d_nv34_records[index].linear == linear &&
            linear != 0ul) {
            return &v9x_d3d_nv34_records[index];
        }
    }
    return 0;
}

/* The bound texture's swizzled copy: format, shape and offset; the record
 * in *record_out for the rebuild. */
static void v9x_d3d_nv34_resolve_texture(const V9X_R3D_TEXTURE *sampler,
                                         V9X_D3D_NV34_TEXTURE *texture,
                                         V9X_D3D_NV34_RECORD **record_out)
{
    const V9X_DD_SURFACE_LCL *surface;
    V9X_D3D_NV34_RECORD *record;
    DWORD offset;

    texture->format = V9X_D3D_NV34_TEXTURE_UNKNOWN;
    texture->has_alpha = 0;
    texture->width = 0ul;
    texture->height = 0ul;
    texture->offset = 0ul;
    texture->has_key = 0;
    texture->levels = 0ul;
    *record_out = 0;

    surface = (const V9X_DD_SURFACE_LCL *)sampler->object;
    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        return;
    }
    offset = v9x_surface_offset(surface);
    record = offset != 0xfffffffful ? v9x_d3d_nv34_find(offset) : 0;
    if (record == 0) {
        return;
    }
    texture->format = record->format->format;
    /* DXT carries alpha: DXT1's punch-through, DXT3's and DXT5's. */
    texture->has_alpha = record->format->alpha_mask != 0ul ||
                         record->format->block != 0ul;
    texture->width = record->width;
    texture->height = record->height;
    texture->offset = record->swizzled;
    texture->levels = record->levels;
    texture->has_key =
        (surface->dwFlags & V9X_DDRAWISURF_HASCKEYSRCBLT) != 0ul;
    texture->key = surface->ddckCKSrcBltLow;
    *record_out = record;
}

/* The copy, rebuilt from every level in the engine's swizzled order
 * (v9x_nv34_3d_swizzle_index: Morton, x first, the order V9XN343D /p3c
 * measured), each level at v9x_nv34_3d_level_offset (phase 3's C2).
 * Keyed, each texel goes through v9x_d3d_nv34_key_texel; the keyed
 * formats have the plain ones' sizes, so the layout is the same. Engine
 * idle: the caller has begun the batch. */
static void v9x_d3d_nv34_swizzle(V9X_D3D_NV34_RECORD *record, int keyed,
                                 DWORD key)
{
    v9x_u32 format = record->format->format;
    const volatile BYTE *source;
    volatile BYTE *copy;
    DWORD level;
    DWORD width;
    DWORD height;
    DWORD x;
    DWORD y;

    for (level = 0ul; level < record->levels; ++level) {
        width = record->width >> level;
        height = record->height >> level;
        if (width == 0ul) {
            width = 1ul;
        }
        if (height == 0ul) {
            height = 1ul;
        }
        copy = (volatile BYTE *)(v9x_hal->fb.linear_base + record->swizzled +
                                 v9x_nv34_3d_level_offset(
                                     record->format->format, record->width,
                                     record->height, level));
        for (y = 0ul; y < height; ++y) {
            source = (const volatile BYTE *)(v9x_hal->fb.linear_base +
                                             record->level_linear[level] +
                                             y * record->level_pitch[level]);
            for (x = 0ul; x < width; ++x) {
                DWORD at = v9x_nv34_3d_swizzle_index(x, y, width, height) *
                           record->bytes_per_pixel;

                DWORD texel;

                if (record->bytes_per_pixel == 2ul) {
                    texel = *((const volatile WORD *)source + x);
                    if (keyed) {
                        texel = v9x_d3d_nv34_key_texel(format, key, texel);
                    }
                    *(volatile WORD *)(copy + at) = (WORD)texel;
                } else {
                    texel = *((const volatile DWORD *)source + x);
                    if (keyed) {
                        texel = v9x_d3d_nv34_key_texel(format, key, texel);
                    }
                    *(volatile DWORD *)(copy + at) = texel;
                }
            }
        }
    }
    v9x_wc_drain();
    record->dirty = 0;
    record->copy_keyed = keyed;
    record->copy_key = key;
    if (keyed) {
        ++v9x_hal->d3d_diagnostics.color_key_rewrites;
    }
}

static DWORD v9x_d3d_nv34_depth_bytes(const V9X_R3D_DRAW *draw)
{
    const V9X_DD_SURFACE_LCL *depth =
        (const V9X_DD_SURFACE_LCL *)draw->depth.object;

    if (depth == 0) {
        return 0ul;
    }
    return v9x_d3d_depth_bytes_per_pixel(depth);
}

static void v9x_d3d_nv34_count_refusal(const V9X_R3D_DRAW *draw,
                                       v9x_u32 reason)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;

    diagnostics->m64_policy_last = reason;
    if (reason < 20ul) {
        ++diagnostics->m64_policy_counts[reason];
    }
    if (reason == V9X_D3D_NV34_REFUSE_TEXTURE_OP && draw->texture.op < 32ul) {
        diagnostics->m64_texop_refused_mask |= 1ul << draw->texture.op;
    }
    if (reason == V9X_D3D_NV34_REFUSE_BLEND) {
        diagnostics->blend_last_pair =
            (draw->src_blend << 16) | (draw->dst_blend & 0xfffful);
    }
}

/* The draw's state, with each unit's texture record in record[0] and
 * record[1] (0 where none) for the rebuild. */
static v9x_u32 v9x_d3d_nv34_map(const V9X_R3D_DRAW *draw,
                                V9X_D3D_NV34_STATE *state,
                                V9X_D3D_NV34_RECORD **record)
{
    V9X_D3D_NV34_TEXTURE resolved;
    V9X_D3D_NV34_TEXTURE resolved1;

    v9x_d3d_nv34_resolve_texture(&draw->texture, &resolved, &record[0]);
    record[1] = 0;
    if (draw->texcoords1 != 0) {
        v9x_d3d_nv34_resolve_texture(&draw->texture1, &resolved1,
                                     &record[1]);
    }
    return v9x_d3d_nv34_map_draw2(draw, &resolved,
                                  draw->texcoords1 != 0 ? &resolved1 : 0,
                                  v9x_d3d_nv34_depth_bytes(draw), state);
}

static int v9x_d3d_nv34_accepts(const V9X_R3D_DRAW *draw)
{
    V9X_D3D_NV34_STATE state;
    V9X_D3D_NV34_RECORD *record[2];

    if (draw == 0 || v9x_hal == 0) {
        return 0;
    }
    return v9x_d3d_nv34_map(draw, &state, record) ==
           V9X_D3D_NV34_REFUSE_NONE;
}

/* The vertex checks, on the floats' bits. */
#define V9X_D3D_NV34_SIGN_BIT      0x80000000ul
#define V9X_D3D_NV34_EXPONENT_MASK 0x7f800000ul

static int v9x_d3d_nv34_finite(DWORD bits)
{
    return (bits & V9X_D3D_NV34_EXPONENT_MASK) != V9X_D3D_NV34_EXPONENT_MASK;
}

/* Every coordinate finite, rhw positive (the position is multiplied by
 * 1 / rhw), texture coordinates finite when textured. */
static int v9x_d3d_nv34_triangle_ok(const V9X_R3D_VERTEX *triangle,
                                    int textured)
{
    DWORD corner;

    for (corner = 0ul; corner < 3ul; ++corner) {
        const DWORD *words = (const DWORD *)&triangle[corner];
        DWORD rhw = words[3];

        if (!v9x_d3d_nv34_finite(words[0]) ||
            !v9x_d3d_nv34_finite(words[1]) ||
            !v9x_d3d_nv34_finite(words[2]) || !v9x_d3d_nv34_finite(rhw) ||
            (rhw & V9X_D3D_NV34_SIGN_BIT) != 0ul || rhw == 0ul) {
            return 0;
        }
        if (textured && (!v9x_d3d_nv34_finite(words[6]) ||
                         !v9x_d3d_nv34_finite(words[7]))) {
            return 0;
        }
    }
    return 1;
}

static DWORD v9x_d3d_nv34_float_bits(float value)
{
    union {
        float f;
        DWORD u;
    } bits;

    bits.f = value;
    return bits.u;
}

/* A packed ARGB colour as the four floats the builder sends, r g b a. */
static void v9x_d3d_nv34_colour(DWORD argb, unsigned long out[4])
{
    out[0] = v9x_d3d_nv34_float_bits((float)((argb >> 16) & 0xfful) /
                                     255.0f);
    out[1] = v9x_d3d_nv34_float_bits((float)((argb >> 8) & 0xfful) /
                                     255.0f);
    out[2] = v9x_d3d_nv34_float_bits((float)(argb & 0xfful) / 255.0f);
    out[3] = v9x_d3d_nv34_float_bits((float)((argb >> 24) & 0xfful) /
                                     255.0f);
}

/* One vertex: position times w = 1 / rhw (the fixed-function path divides
 * by w), the colours of `shade` (the triangle's first vertex when flat),
 * texture coordinates when textured, the fog factor - the specular
 * alpha - in texture coordinate set 7 when fogged. */
static void v9x_d3d_nv34_vertex(const V9X_D3D_NV34_STATE *state,
                                const V9X_R3D_VERTEX *vertex,
                                const V9X_R3D_VERTEX *shade,
                                const float *uv1)
{
    struct v9x_nv34_3d_vertex out;
    float w = 1.0f / vertex->rhw;

    out.position[0] = v9x_d3d_nv34_float_bits(vertex->sx * w);
    out.position[1] = v9x_d3d_nv34_float_bits(vertex->sy * w);
    out.position[2] = v9x_d3d_nv34_float_bits(vertex->sz * w);
    out.position[3] = v9x_d3d_nv34_float_bits(w);
    v9x_d3d_nv34_colour(shade->color, out.colour);
    out.has_tex = state->textured;
    out.tex[0] = v9x_d3d_nv34_float_bits(vertex->tu);
    out.tex[1] = v9x_d3d_nv34_float_bits(vertex->tv);
    out.tex[2] = 0ul;
    out.tex[3] = v9x_d3d_nv34_float_bits(1.0f);
    out.has_specular = state->key.specular;
    v9x_d3d_nv34_colour(shade->specular, out.specular);
    out.has_extra = state->key.fog;
    out.extra_attr = V9X_NV34_FFP_TEX7_ATTR;
    out.extra[0] = v9x_d3d_nv34_float_bits(
        (float)((vertex->specular >> 24) & 0xfful) / 255.0f);
    out.extra[1] = 0ul;
    out.extra[2] = 0ul;
    out.extra[3] = v9x_d3d_nv34_float_bits(1.0f);
    /* The second unit's pair, texture coordinate set 1. */
    out.has_tex1 = uv1 != 0 ? 1ul : 0ul;
    out.tex1[0] = uv1 != 0 ? v9x_d3d_nv34_float_bits(uv1[0]) : 0ul;
    out.tex1[1] = uv1 != 0 ? v9x_d3d_nv34_float_bits(uv1[1]) : 0ul;
    out.tex1[2] = 0ul;
    out.tex1[3] = v9x_d3d_nv34_float_bits(1.0f);
    v9x_nv34_3d_build_vertex(&v9x_d3d_nv34_stream, &out);
}

/* A triangle's second-unit pairs, six floats, all finite. */
static int v9x_d3d_nv34_pairs_ok(const float *uv1)
{
    const DWORD *words = (const DWORD *)uv1;
    DWORD i;

    for (i = 0ul; i < 6ul; ++i) {
        if (!v9x_d3d_nv34_finite(words[i])) {
            return 0;
        }
    }
    return 1;
}

static int v9x_d3d_nv34_send(void)
{
    struct v9x_nv34_3d_stream *stream = &v9x_d3d_nv34_stream;
    int sent;

    if (stream->overflow != 0ul) {
        ++v9x_hal->d3d_diagnostics.m64_unrenderable;
        return 0;
    }
    sent = stream->count == 0ul ||
           v9x_nv34_3d_submit(stream->words, stream->count);
    stream->count = 0ul;
    stream->overflow = 0ul;
    return sent;
}

/*
 * A run of clipped triangles: the program written, the state (the
 * builder's init for the target, then the draw's own), the vertices in
 * batches of twelve triangles, the texture unit off and the 2D object
 * back on subchannel 7. A triangle that fails the vertex check is left
 * out alone, as the core's clipper would refuse it.
 */
static int v9x_d3d_nv34_draw(const V9X_R3D_DRAW *draw,
                             const V9X_R3D_VERTEX *vertices,
                             DWORD triangle_count)
{
    struct v9x_nv34_3d_stream *stream = &v9x_d3d_nv34_stream;
    V9X_D3D_NV34_STATE state;
    V9X_D3D_NV34_RECORD *record[2];
    unsigned long fog_word;
    unsigned long texcoords;
    v9x_u32 reason;
    volatile DWORD *program;
    DWORD program_offset;
    DWORD at;
    DWORD in_batch;
    DWORD i;

    if (draw == 0 || vertices == 0 || triangle_count == 0ul) {
        return 0;
    }
    if (!v9x_d3d_nv34_ready()) {
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.m64_unrenderable;
        }
        return 0;
    }
    reason = v9x_d3d_nv34_map(draw, &state, record);
    if (reason == V9X_D3D_NV34_REFUSE_NONE &&
        v9x_nv34_ffp_build(&state.key, &v9x_d3d_nv34_program, &fog_word,
                           &texcoords) != V9X_STATUS_OK) {
        reason = V9X_D3D_NV34_REFUSE_STATE;
    }
    if (reason != V9X_D3D_NV34_REFUSE_NONE) {
        ++v9x_hal->d3d_diagnostics.m64_refused;
        v9x_d3d_nv34_count_refusal(draw, reason);
        return 0;
    }
    stream->count = 0ul;
    stream->overflow = 0ul;
    program_offset = v9x_hal->engine.reserve_offset + V9X_D3D_NV34_PROGRAM_AT;
    v9x_nv34_3d_build_bind(stream);
    if (v9x_nv34_3d_build_init(&state.target, stream) != V9X_STATUS_OK ||
        v9x_nv34_3d_build_program(program_offset,
                                  v9x_d3d_nv34_program.control, texcoords,
                                  stream) != V9X_STATUS_OK ||
        (state.textured != 0ul &&
         v9x_nv34_3d_build_texture(stream, 0ul, &state.texture) !=
             V9X_STATUS_OK) ||
        (state.textured1 != 0ul &&
         v9x_nv34_3d_build_texture(stream, 1ul, &state.texture1) !=
             V9X_STATUS_OK)) {
        ++v9x_hal->d3d_diagnostics.m64_refused;
        v9x_d3d_nv34_count_refusal(draw, V9X_D3D_NV34_REFUSE_STATE);
        return 0;
    }
    v9x_nv34_3d_build_shade(stream, state.flat);
    v9x_nv34_3d_build_depth(stream, state.depth_test, state.depth_write,
                            state.depth_func);
    v9x_nv34_3d_build_blend(stream, state.blend, state.src_blend,
                            state.dst_blend);
    v9x_nv34_3d_build_alpha_test(stream, state.alpha_test, state.alpha_func,
                                 state.alpha_ref);
    /* The init turned stencil off; a stencilled draw turns it on. */
    if (state.stencil.enable != 0ul) {
        v9x_nv34_3d_build_stencil(stream, &state.stencil);
    }

    /* Nothing is written before this point. */
    if (!v9x_nv34_3d_begin()) {
        ++v9x_hal->d3d_diagnostics.m64_unrenderable;
        return 0;
    }
    /* The copy this draw samples: rebuilt after a write, and whenever the
     * draw wants it keyed differently (keyed or not, or another key). DXT
     * has none: the engine samples the levels themselves. */
    if (record[0] != 0 && record[0]->format->block == 0ul &&
        (record[0]->dirty ||
         record[0]->copy_keyed != (state.key_draw != 0ul) ||
         (state.key_draw != 0ul &&
          record[0]->copy_key != state.colour_key))) {
        v9x_d3d_nv34_swizzle(record[0], state.key_draw != 0ul,
                             state.colour_key);
    }
    /* Unit 1 is never keyed (d3d_nv34_map.c's two-unit rule). */
    if (record[1] != 0 && record[1] != record[0] &&
        record[1]->format->block == 0ul &&
        (record[1]->dirty || record[1]->copy_keyed)) {
        v9x_d3d_nv34_swizzle(record[1], 0, 0ul);
    }
    if (state.key_draw != 0ul) {
        ++v9x_hal->d3d_diagnostics.color_key_draws;
    }
    program = (volatile DWORD *)(v9x_hal->fb.linear_base + program_offset);
    for (i = 0ul; i < v9x_d3d_nv34_program.count; ++i) {
        program[i] = v9x_d3d_nv34_program.words[i];
    }
    v9x_wc_drain();
    if (!v9x_d3d_nv34_send()) {
        return 0;
    }

    ++v9x_hal->d3d_diagnostics.m64_draws;
    v9x_hal->d3d_diagnostics.m64_triangles += triangle_count;
    if (state.textured != 0ul) {
        ++v9x_hal->d3d_diagnostics.m64_texture_draws;
    }
    in_batch = 0ul;
    for (at = 0ul; at < triangle_count; ++at) {
        const V9X_R3D_VERTEX *triangle = vertices + at * 3ul;

        const float *uv1 = state.textured1 != 0ul
                               ? draw->texcoords1 + at * 6ul : 0;

        if (!v9x_d3d_nv34_triangle_ok(triangle, state.textured != 0ul) ||
            (uv1 != 0 && !v9x_d3d_nv34_pairs_ok(uv1))) {
            continue;
        }
        if (in_batch == 0ul) {
            v9x_nv34_3d_build_begin(stream, V9X_NV34_3D_PRIM_TRIANGLES);
        }
        for (i = 0ul; i < 3ul; ++i) {
            v9x_d3d_nv34_vertex(&state, &triangle[i],
                                state.flat != 0ul ? &triangle[0]
                                                  : &triangle[i],
                                uv1 != 0 ? uv1 + i * 2ul : 0);
        }
        if (++in_batch == V9X_D3D_NV34_BATCH_TRIANGLES) {
            v9x_nv34_3d_build_end(stream);
            if (!v9x_d3d_nv34_send()) {
                return 0;
            }
            in_batch = 0ul;
        }
    }
    if (in_batch != 0ul) {
        v9x_nv34_3d_build_end(stream);
    }
    if (state.textured != 0ul) {
        v9x_nv34_3d_build_texture_off(stream, 0ul);
    }
    if (state.textured1 != 0ul) {
        v9x_nv34_3d_build_texture_off(stream, 1ul);
    }
    v9x_nv34_3d_build_unbind(stream);
    if (!v9x_d3d_nv34_send()) {
        return 0;
    }
    v9x_present_note_submission();
    return 1;
}

static DWORD v9x_d3d_nv34_align(DWORD bytes, DWORD align)
{
    return (bytes + align - 1ul) & ~(align - 1ul);
}

static int v9x_d3d_nv34_texture_edge(DWORD edge)
{
    return (edge & (edge - 1ul)) == 0ul &&
           edge >= v9x_d3d_nv34_limits.texture_size_min &&
           edge <= v9x_d3d_nv34_limits.texture_size_max;
}

/*
 * Placement. A video-memory texture of a format and size this engine
 * samples: its levels linear, each on 64 bytes, pitch whole 64 bytes,
 * where the application writes them, then the swizzled copy of every
 * level, packed, in one block (DirectDraw's heap, d3d_place.c). An offscreen render
 * target and a Z buffer alone, on 64 bytes with a pitch of whole 64
 * bytes, which DirectDraw's own placement does not promise.
 */
static DWORD v9x_d3d_nv34_create_surface(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list;
    V9X_DD_SURFACE_LCL *surface;
    V9X_D3D_NV34_RECORD *record;
    const V9X_D3D_NV34_FORMAT *entry;
    v9x_u32 offsets[V9X_D3D_NV34_TEXTURE_LEVELS];
    v9x_u32 pitches[V9X_D3D_NV34_TEXTURE_LEVELS];
    v9x_u32 rows[1];
    DWORD bytes = 0ul;
    DWORD width;
    DWORD height;
    DWORD level;
    DWORD copy;
    DWORD base;
    DWORD place;
    DWORD per;

    if (v9x_hal == 0 || data == 0 || data->dwSCnt == 0ul ||
        data->dwSCnt > V9X_D3D_NV34_TEXTURE_LEVELS ||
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

    if ((surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul ||
        ((surface->ddsCaps & V9X_DDSCAPS_3DDEVICE) != 0ul &&
         (surface->ddsCaps & (V9X_DDSCAPS_PRIMARYSURFACE |
                              V9X_DDSCAPS_FLIP)) == 0ul)) {
        if (data->dwSCnt != 1ul || width == 0ul || height == 0ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        if ((surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
            per = v9x_d3d_depth_bytes_per_pixel(surface);
        } else {
            per = ((surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul
                       ? surface->lpGbl->ddpfSurface.dwRGBBitCount
                       : v9x_hal->info.vmiData.ddpfDisplay.dwRGBBitCount) /
                  8ul;
        }
        if (per != 2ul && per != 4ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        pitches[0] = v9x_d3d_nv34_align(width * per,
                                        V9X_D3D_NV34_SURFACE_ALIGN);
        rows[0] = height;
        if (v9x_d3d_place_each(data, V9X_D3D_NV34_SURFACE_ALIGN, pitches,
                               rows) != 0ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        data->ddRVal = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_HANDLED;
    }

    if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        !v9x_d3d_nv34_texture_edge(width) ||
        !v9x_d3d_nv34_texture_edge(height)) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    entry = v9x_d3d_nv34_format_of(surface);
    if (entry == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    per = entry->bits / 8ul;
    record = 0;
    for (level = 0ul; level < V9X_D3D_NV34_TEXTURES; ++level) {
        if (v9x_d3d_nv34_records[level].linear == 0ul) {
            record = &v9x_d3d_nv34_records[level];
            break;
        }
    }
    if (record == 0) {
        /* Out of video memory, not NOTHANDLED: a texture DirectDraw places
         * alone has no swizzled copy and could never be sampled (the RIVA
         * 128's reasoning, d3d_nv3.c). */
        data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    for (level = 0ul; level < data->dwSCnt; ++level) {
        const V9X_DD_SURFACE_LCL *member = list[level];
        DWORD edge = width >> level;
        DWORD lines = height >> level;

        if (edge == 0ul && lines == 0ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        if (edge == 0ul) {
            edge = 1ul;
        }
        if (lines == 0ul) {
            lines = 1ul;
        }
        if (member == 0 || member->lpGbl == 0 ||
            (data->dwSCnt > 1ul &&
             (member->ddsCaps & V9X_DDSCAPS_MIPMAP) == 0ul) ||
            (member->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
            (DWORD)member->lpGbl->wWidth != edge ||
            (DWORD)member->lpGbl->wHeight != lines) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        if (entry->block != 0ul) {
            /* DXT: the levels where the engine samples them, packed at
             * v9x_nv34_3d_level_offset, each in rows of 4x4 blocks, a part
             * block whole, with no pitch padding - the rows a CPU writes
             * back to back from Lock's address whatever lPitch says (the
             * 4570, d3d_nv50.c). */
            offsets[level] = v9x_nv34_3d_level_offset(entry->format, width,
                                                      height, level);
            pitches[level] = (edge + 3ul) / 4ul * entry->block;
            continue;
        }
        offsets[level] = v9x_d3d_nv34_align(bytes,
                                            V9X_D3D_NV34_SURFACE_ALIGN);
        pitches[level] = v9x_d3d_nv34_align(edge * per,
                                            V9X_D3D_NV34_SURFACE_ALIGN);
        bytes = offsets[level] + pitches[level] * lines;
    }
    if (entry->block != 0ul) {
        /* DXT is linear on this engine (phase 3's C6, D3, D5): no copy;
         * the engine samples the application's levels. */
        copy = 0ul;
        bytes = v9x_nv34_3d_level_offset(entry->format, width, height,
                                         data->dwSCnt);
    } else {
        /* The copy holds every level, packed: its size is where a level
         * past the last would start. */
        copy = v9x_d3d_nv34_align(bytes, V9X_D3D_NV34_SURFACE_ALIGN);
        bytes = copy + v9x_nv34_3d_level_offset(entry->format, width,
                                                height, data->dwSCnt);
    }
    place = v9x_d3d_place_chain(data, V9X_D3D_NV34_SURFACE_ALIGN, bytes,
                                offsets, pitches, &base);
    if (place == V9X_D3D_PLACE_ALLOC) {
        data->ddRVal = V9X_DDERR_OUTOFVIDEOMEMORY;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (place != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    record->linear = base + offsets[0];
    record->pitch = pitches[0];
    record->levels = data->dwSCnt;
    for (level = 0ul; level < data->dwSCnt; ++level) {
        record->level_linear[level] = base + offsets[level];
        record->level_pitch[level] = pitches[level];
    }
    record->swizzled = base + copy;
    record->width = width;
    record->height = height;
    record->bytes_per_pixel = per;
    record->format = entry;
    record->dirty = entry->block == 0ul ? 1 : 0;
    record->copy_keyed = 0;
    record->copy_key = 0ul;
    ++v9x_hal->d3d_diagnostics.texture_placed;
    v9x_hal->d3d_diagnostics.texture_placed_bytes += bytes;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

static void v9x_d3d_nv34_destroy_surface(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    V9X_D3D_NV34_RECORD *record = 0;
    const V9X_DD_SURFACE_LCL *surface;
    DWORD offset;

    if (data == 0 || data->lpDDSurface == 0 || v9x_hal == 0) {
        return;
    }
    surface = (const V9X_DD_SURFACE_LCL *)data->lpDDSurface;
    offset = v9x_surface_offset(surface);
    if (offset != 0xfffffffful) {
        record = v9x_d3d_nv34_find(offset);
    }
    if (v9x_d3d_place_release(data, V9X_D3D_NV34_SURFACE_ALIGN) &&
        record != 0) {
        record->linear = 0ul;
        record->dirty = 0;
    }
}

/* An Unlock or a Blt into any level of a placed texture: its copy is
 * stale. */
static void v9x_d3d_nv34_surface_written(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD offset;
    DWORD index;
    DWORD level;

    if (v9x_hal == 0 || surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul) {
        return;
    }
    offset = v9x_surface_offset(surface);
    if (offset == 0xfffffffful || offset == 0ul) {
        return;
    }
    for (index = 0ul; index < V9X_D3D_NV34_TEXTURES; ++index) {
        V9X_D3D_NV34_RECORD *record = &v9x_d3d_nv34_records[index];

        if (record->linear == 0ul) {
            continue;
        }
        for (level = 0ul; level < record->levels; ++level) {
            if (record->level_linear[level] == offset) {
                record->dirty = 1;
                return;
            }
        }
    }
}

/* Positional: V9X_D3D_ENGINE_OPS is append-only (d3d_internal.h). */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_nv34 = {
    &v9x_d3d_nv34_limits,
    v9x_d3d_nv34_texture_format,
    v9x_d3d_nv34_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_nv34_ready,
    v9x_d3d_nv34_create_surface,
    v9x_d3d_nv34_destroy_surface,
    v9x_d3d_nv34_draw,
    v9x_d3d_nv34_accepts,
    0,                                  /* draw_indexed */
    0,                                  /* draw_tnl */
    0,                                  /* tnl_available */
    0,                                  /* lock_surface */
    0,                                  /* unlock_surface */
    0,                                  /* draw_shader */
    v9x_d3d_nv34_surface_written
};
