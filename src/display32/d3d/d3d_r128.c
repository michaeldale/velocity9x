/*
 * ATI Rage 128 Direct3D engine, through the CCE.
 *
 * Phase 5 of docs\plans\ati-rage128.md. The packet streams come from
 * src\chipsets\ati\rage128\r128_3d.c and the translation from the neutral
 * draw from d3d_r128_map.c, both host-tested; the CCE probe drew the same
 * streams right on a Rage Fury Pro: Z16, a texture texel for texel, flat and
 * Gouraud colour (docs\decisions\2026-10-23-rage128-3d-builder-gouraud-z-
 * texture.md). This file resolves DirectDraw surfaces, places textures and
 * Z buffers, and submits.
 *
 * Submission is the CCE in PIO mode, in engines\r128_cce.c: started for
 * the first batch and left running, then drained - finished, caches
 * flushed, stopped back to NONPM4 - by whatever needs the drawing: Flip,
 * Lock, the blit status and eng_r128.c's own fills and copies.
 *
 * The vertices go as they are: V9X_R3D_VERTEX is the CCE's TL vertex. A
 * triangle with a coordinate that is not finite, or textured with an RHW
 * at or below zero, is left out of the stream.
 *
 * Emission order is the refusal contract: the mapping and the state are
 * built and the whole batch assembled first, and only then is the first
 * register written, so a refused batch writes nothing.
 */
#include "d3d_internal.h"
#include "d3d_r128_map.h"
#include "velocity9x/r128_2d.h"
#include "velocity9x/r128_3d.h"
#include "velocity9x/r128_ring.h"
#include "r3d/r3d_cull.h"

/* The core hands no batch over V9X_D3D_INDEXED_BATCH triangles. */
#define V9X_D3D_R128_MAX_TRIANGLES 64ul

/* The register window the mini-VDD maps (eng_r128.c's). */
#define V9X_D3D_R128_MMIO_BYTES 0x00004000ul
#define V9X_D3D_R128_APERTURE_BYTES 0x02000000ul

/* Texels and Z: textures placed 32-byte aligned (the offset registers count
 * 32-byte units), rows packed (TEX_SIZE_PITCH_C takes the pitch as the
 * width's log2); Z16 32-byte aligned with its pitch a whole number of
 * 8-pixel units. */
#define V9X_D3D_R128_SURFACE_ALIGN 32ul
#define V9X_D3D_R128_Z_PITCH_UNIT 16ul

/* Format, control, header: the stream a whole batch can make, rounded up
 * to a pair. */
#define V9X_D3D_R128_STREAM_DWORDS \
    (V9X_R128_WAIT_DWORDS + \
     V9X_R128_STATE_DWORDS_MAX + V9X_R128_PRIM_HEADER_DWORDS + \
     V9X_D3D_R128_MAX_TRIANGLES * 3ul * V9X_R128_VERTEX2_DWORDS + \
     V9X_R128_FLUSH_DWORDS + 2ul)

/* Fault-trace tag: "R13D". */
#define V9X_D3D_R128_FAULT_TAG 0x52313344ul

static struct v9x_r128_3d_stream v9x_d3d_r128_state_stream;
static v9x_u32 v9x_d3d_r128_stream[V9X_D3D_R128_STREAM_DWORDS];

/* 16 and 32 bpp targets; Z16; textures powers of two to 1024; the setup
 * engine draws vertices off the target inside a 2048 guard band, under a
 * scissor at the target's edges, so the core does not clip - V9XD32 T10
 * drew the same pixels as the core's clipping, every other test with it,
 * on A8U4I5 (boots 548 and 549, docs\plans\d3d-core-throughput.md); pixel
 * centres at +0.5, as the probe's texture mapped texel for texel from
 * whole-pixel edges. */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_r128_limits = {
    16ul,           /* target_bits_per_pixel */
    16368ul,        /* target_pitch_max: 2047 units of 8 pixels */
    16ul,           /* target_pitch_align */
    2048ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    1024ul,         /* texture_size_max */
    2048.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    V9X_D3D_R128_SURFACE_ALIGN, /* texture_align */
    0ul,            /* clip_in_core */
    1ul,            /* depth_pitch_own: Z_PITCH_C takes the pitch */
    0ul,            /* depth_fill_shift */
    /* texture_units: one while the AGP ring is parked. Two-unit vertices
     * (SEC_TEX_*, S2/T2) sent inline through PIO hard-lock A8U4I5 at
     * 3DMark 2000's start, at DDI 6, boots 607, 608 and 611; with one unit
     * it runs (613). They only ever ran through the vertex area, which needs
     * the ring (docs\issues\2026-10-25-rage128-32mib-map-corrupts.md). */
    1ul,
    1ul,            /* pixel_centre_half */
    0ul,            /* depth_tiled: linear, read back so */
    32752ul,        /* target_pitch_max_xrgb8888 */
    0ul,            /* depth32_bits: Z16 only for now */
    1ul,            /* centre_in_engine: draw and draw_indexed move */
    1ul,            /* texture_stages: one, as texture_units; two with the ring */
    0ul,            /* guard_band_ddi6 */
    0ul,            /* dxt_textures */
    0ul,            /* modulate2x */
    0ul,            /* bump_luminance */
    0ul,            /* batch_triangles */
    0ul,            /* indexed_pool_vertices */
    0ul,            /* indexed_two_units */
    0ul,            /* stencil_bits */
    0ul,            /* dx9_features */
    0ul,            /* alpha_targets */
    0ul,            /* luminance16 */
    0ul,            /* depth32_shift */
    0ul,            /* color_input */
    0ul,            /* specular_fog_program */
    0ul,            /* cube_textures_off */
    0ul,            /* pool_targets */
    1ul             /* flip_waits_itself: WAIT_UNTIL in the stream */
};

static DWORD v9x_d3d_r128_vram_base(void)
{
    return v9x_hal->fb.physical_base & (V9X_D3D_R128_APERTURE_BYTES - 1ul);
}

/* RGB565, ARGB1555 and ARGB4444 at 16 bits, ARGB8888 at 32: the datatype,
 * or 0 for a format this engine does not sample. */
static DWORD v9x_d3d_r128_datatype_of(const V9X_DD_SURFACE_LCL *surface,
                                      DWORD *bytes_out)
{
    const V9X_DDPIXELFORMAT *format;

    if (surface == 0 || surface->lpGbl == 0) {
        return 0ul;
    }
    if ((surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul) {
        format = &surface->lpGbl->ddpfSurface;
    } else {
        format = &v9x_hal->info.vmiData.ddpfDisplay;
    }
    if ((format->dwFlags & V9X_DDPF_RGB) == 0ul) {
        return 0ul;
    }
    if (format->dwRGBBitCount == 16ul) {
        *bytes_out = 2ul;
        if ((format->dwFlags & V9X_DDPF_ALPHAPIXELS) == 0ul) {
            return format->dwRBitMask == 0x0000f800ul &&
                   format->dwGBitMask == 0x000007e0ul &&
                   format->dwBBitMask == 0x0000001ful ?
                   V9X_R128_TEX_RGB565 : 0ul;
        }
        if (format->dwRBitMask == 0x00007c00ul &&
            format->dwGBitMask == 0x000003e0ul &&
            format->dwBBitMask == 0x0000001ful &&
            format->dwRGBAlphaBitMask == 0x00008000ul) {
            return V9X_R128_TEX_ARGB1555;
        }
        if (format->dwRBitMask == 0x00000f00ul &&
            format->dwGBitMask == 0x000000f0ul &&
            format->dwBBitMask == 0x0000000ful &&
            format->dwRGBAlphaBitMask == 0x0000f000ul) {
            return V9X_R128_TEX_ARGB4444;
        }
        return 0ul;
    }
    if (format->dwRGBBitCount == 32ul &&
        (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul &&
        format->dwRBitMask == 0x00ff0000ul &&
        format->dwGBitMask == 0x0000ff00ul &&
        format->dwBBitMask == 0x000000fful &&
        format->dwRGBAlphaBitMask == 0xff000000ul) {
        *bytes_out = 4ul;
        return V9X_R128_TEX_ARGB8888;
    }
    return 0ul;
}

static int v9x_d3d_r128_texture_format(const V9X_DD_SURFACE_LCL *surface,
                                       DWORD *format_out)
{
    DWORD bytes = 0ul;
    DWORD datatype;

    if (format_out == 0) {
        return 0;
    }
    datatype = v9x_d3d_r128_datatype_of(surface, &bytes);
    *format_out = datatype != 0ul ? datatype : V9X_D3D_R128_TEXTURE_UNKNOWN;
    return datatype != 0ul;
}

/*
 * What the builder expresses and d3d_r128_map.c accepts: Z and alpha tests
 * with every function, the blend factors without destination alpha, flat
 * and Gouraud with specular and vertex fog, textures to 1024 in four
 * formats with mip chains, every filter, wrap and clamp. Not measured
 * beyond the probe's Z16, nearest-replace texture and colour: the rest is
 * the builder's encoding of Mesa's choices.
 */
static void v9x_d3d_r128_describe_caps(V9X_DD_SHARED *shared)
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
                              V9X_D3DPTBLENDCAPS_COPY;
    tri->dwTextureAddressCaps = V9X_D3DPTADDRESSCAPS_WRAP |
                                V9X_D3DPTADDRESSCAPS_CLAMP;

    shared->d3d_extended_caps.dwSize = sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS);
    shared->d3d_extended_caps.dwMinTextureWidth =
        v9x_d3d_r128_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureWidth =
        v9x_d3d_r128_limits.texture_size_max;
    shared->d3d_extended_caps.dwMinTextureHeight =
        v9x_d3d_r128_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureHeight =
        v9x_d3d_r128_limits.texture_size_max;
    shared->d3d_extended_caps.dwMinStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMaxStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMinStippleHeight = 0ul;
    shared->d3d_extended_caps.dwMaxStippleHeight = 0ul;
    shared->d3d_global.hwCaps.dwDeviceRenderBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;
    shared->d3d_global.hwCaps.dwDeviceZBufferBitDepth = V9X_DDBD_16;

    /* RGB565, ARGB1555, ARGB4444, ARGB8888. */
    for (index = 0ul; index < 4ul; ++index) {
        V9X_DDPIXELFORMAT *pf = &shared->texture_formats[index].ddpfPixelFormat;

        shared->texture_formats[index].dwSize = sizeof(V9X_DDSURFACEDESC);
        shared->texture_formats[index].dwFlags =
            V9X_DDSD_CAPS | V9X_DDSD_PIXELFORMAT;
        shared->texture_formats[index].ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
        pf->dwSize = sizeof(V9X_DDPIXELFORMAT);
        pf->dwRGBBitCount = 16ul;
        pf->dwFlags = V9X_DDPF_RGB | V9X_DDPF_ALPHAPIXELS;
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
    shared->d3d_global.lpTextureFormats = &shared->texture_formats[0];
    shared->d3d_global.dwNumTextureFormats = 4ul;
    shared->d3d_global.dwNumVertices = 0ul;
    shared->d3d_global.dwNumClipVertices = 0ul;
}

/* eng_r128.c's conditions, CAP_D3D, the window mapped, and no timeout. */
static int v9x_d3d_r128_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_RAGE128 &&
        (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.mapped_aperture_bytes >= V9X_D3D_R128_MMIO_BYTES;
}

/* A unit's bound texture: its format, shape and the offset of each level
 * of its chain - each attached mip level whose sides halve and whose rows
 * are packed, as create_surface places them. The first that is not ends
 * it. */
static void v9x_d3d_r128_resolve_texture(const V9X_R3D_TEXTURE *sampler,
                                         V9X_D3D_R128_TEXTURE *texture)
{
    const V9X_DD_SURFACE_LCL *surface;
    const V9X_DD_SURFACE_LCL *level;
    DWORD bytes = 0ul;
    DWORD offset;
    DWORD width;
    DWORD height;

    texture->datatype = V9X_D3D_R128_TEXTURE_UNKNOWN;
    texture->has_alpha = 0;
    texture->width = 0ul;
    texture->height = 0ul;
    texture->bytes_per_texel = 0ul;
    texture->pitch_bytes = 0ul;
    texture->levels = 0ul;

    surface = (const V9X_DD_SURFACE_LCL *)sampler->object;
    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        return;
    }
    offset = v9x_surface_offset(surface);
    if (offset == 0xfffffffful || surface->lpGbl->lPitch <= 0l) {
        return;
    }
    texture->datatype = v9x_d3d_r128_datatype_of(surface, &bytes);
    if (texture->datatype == 0ul) {
        texture->datatype = V9X_D3D_R128_TEXTURE_UNKNOWN;
        return;
    }
    texture->has_alpha = texture->datatype != V9X_R128_TEX_RGB565;
    texture->width = (DWORD)surface->lpGbl->wWidth;
    texture->height = (DWORD)surface->lpGbl->wHeight;
    texture->bytes_per_texel = bytes;
    texture->pitch_bytes = (DWORD)surface->lpGbl->lPitch;
    texture->offsets[0] = offset;
    texture->levels = 1ul;
    if ((surface->ddsCaps & V9X_DDSCAPS_MIPMAP) == 0ul) {
        return;
    }

    ++v9x_hal->d3d_diagnostics.mip_chain_checks;
    level = surface;
    width = texture->width;
    height = texture->height;
    while (texture->levels < V9X_R128_TEXTURE_LEVELS &&
           (width > 1ul || height > 1ul)) {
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
        if (next == 0 || next->lpGbl == 0) {
            break;
        }
        width = width > 1ul ? width >> 1 : 1ul;
        height = height > 1ul ? height >> 1 : 1ul;
        offset = v9x_surface_offset(next);
        if ((DWORD)next->lpGbl->wWidth != width ||
            (DWORD)next->lpGbl->wHeight != height ||
            (DWORD)next->lpGbl->lPitch != width * bytes ||
            offset == 0xfffffffful ||
            offset % V9X_D3D_R128_SURFACE_ALIGN != 0ul) {
            ++v9x_hal->d3d_diagnostics.mip_gap_shape;
            break;
        }
        texture->offsets[texture->levels++] = offset;
        level = next;
    }
    v9x_hal->d3d_diagnostics.mip_chain_levels = texture->levels;
}

/* Z16 when a depth surface is bound: its bytes per pixel, 0 for none. */
static DWORD v9x_d3d_r128_depth_bytes(const V9X_R3D_DRAW *draw)
{
    const V9X_DD_SURFACE_LCL *depth =
        (const V9X_DD_SURFACE_LCL *)draw->depth.object;

    if (depth == 0) {
        return 0ul;
    }
    return v9x_d3d_depth_bytes_per_pixel(depth);
}

/* A refused draw by reason, in the shared policy counters (V9XTRACE's
 * M64PolicyNN), as the SiS and VSA-100 engines count their own. */
static void v9x_d3d_r128_count_refusal(const V9X_R3D_DRAW *draw,
                                       v9x_u32 reason)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;

    diagnostics->m64_policy_last = reason;
    if (reason < 20ul) {
        ++diagnostics->m64_policy_counts[reason];
    }
    if (reason == V9X_D3D_R128_REFUSE_TEXTURE_OP && draw->texture.op < 32ul) {
        diagnostics->m64_texop_refused_mask |= 1ul << draw->texture.op;
    }
    if (reason == V9X_D3D_R128_REFUSE_BLEND) {
        diagnostics->blend_last_pair =
            (draw->src_blend << 16) | (draw->dst_blend & 0xfffful);
    }
}

/* cull is V9X_R128_CULL_*: NONE on every path where the core culls. */
static v9x_u32 v9x_d3d_r128_map(const V9X_R3D_DRAW *draw,
                                struct v9x_r128_3d_state *state,
                                v9x_u32 cull)
{
    V9X_D3D_R128_TEXTURE resolved;
    V9X_D3D_R128_TEXTURE resolved1;
    v9x_u32 reason;

    v9x_d3d_r128_resolve_texture(&draw->texture, &resolved);
    if (draw->texcoords1 != 0) {
        v9x_d3d_r128_resolve_texture(&draw->texture1, &resolved1);
    }
    reason = v9x_d3d_r128_map_draw(draw, &resolved,
                                   draw->texcoords1 != 0 ? &resolved1 : 0,
                                   v9x_d3d_r128_vram_base(),
                                   v9x_hal->fb.vram_bytes,
                                   v9x_d3d_r128_depth_bytes(draw), state);
    state->cull = cull;
    if (reason == V9X_D3D_R128_REFUSE_NONE &&
        v9x_r128_3d_build_state(state, &v9x_d3d_r128_state_stream) !=
            V9X_STATUS_OK) {
        reason = V9X_D3D_R128_REFUSE_STATE;
    }
    return reason;
}

static int v9x_d3d_r128_accepts(const V9X_R3D_DRAW *draw)
{
    struct v9x_r128_3d_state state;
    v9x_u32 reason;

    if (draw == 0 || v9x_hal == 0) {
        return 0;
    }
    reason = v9x_d3d_r128_map(draw, &state, V9X_R128_CULL_NONE);
    if (reason != V9X_D3D_R128_REFUSE_NONE && reason < 20ul) {
        ++v9x_hal->d3d_diagnostics.m64_accept_policy[reason];
    }
    return reason == V9X_D3D_R128_REFUSE_NONE;
}

/*
 * The vertex checks, on the floats' bits: the x87 compares they replace
 * cost more than the copy beside them (3DMark 2000 on A8U4I5, 2026-10-24,
 * docs\plans\d3d-core-throughput.md). Each answers as the float compare
 * did, a NaN failing.
 */
#define V9X_D3D_R128_SIGN_BIT      0x80000000ul
#define V9X_D3D_R128_EXPONENT_MASK 0x7f800000ul

static DWORD v9x_d3d_r128_bits(float value)
{
    union {
        float value;
        DWORD bits;
    } converted;

    converted.value = value;
    return converted.bits;
}

static int v9x_d3d_r128_bits_finite(DWORD bits)
{
    return (bits & V9X_D3D_R128_EXPONENT_MASK) != V9X_D3D_R128_EXPONENT_MASK;
}

/* -limit <= value < limit, limit_bits being a positive limit's bits. */
static int v9x_d3d_r128_bits_in_band(DWORD bits, DWORD limit_bits)
{
    if ((bits & V9X_D3D_R128_SIGN_BIT) == 0ul) {
        return bits < limit_bits;
    }
    return (bits & ~V9X_D3D_R128_SIGN_BIT) <= limit_bits;
}

/*
 * A vertex the engine takes as it is, its x and y already moved by the
 * draw's centre_offset: every coordinate finite, rhw positive and the
 * texture coordinates finite when it is textured, and x and y inside the
 * guard band, which the scissor then cuts at the target's edges - the core
 * hands over unclipped triangles, and one with a vertex past the band is
 * not drawn. V9X_D3D_R128_VERTEX_OK, or the reason it is not.
 */
#define V9X_D3D_R128_VERTEX_OK 0xfffffffful

static DWORD v9x_d3d_r128_vertex_check(const V9X_R3D_VERTEX *v,
                                       DWORD x_bits, DWORD y_bits,
                                       int textured, DWORD limit_bits)
{
    DWORD rhw_bits = v9x_d3d_r128_bits(v->rhw);

    if (!v9x_d3d_r128_bits_finite(x_bits) ||
        !v9x_d3d_r128_bits_finite(y_bits) ||
        !v9x_d3d_r128_bits_finite(v9x_d3d_r128_bits(v->sz)) ||
        !v9x_d3d_r128_bits_finite(rhw_bits)) {
        return V9X_D3D_INDEXED_DECLINE_VERTEX;
    }
    if (textured &&
        ((rhw_bits & V9X_D3D_R128_SIGN_BIT) != 0ul || rhw_bits == 0ul ||
         !v9x_d3d_r128_bits_finite(v9x_d3d_r128_bits(v->tu)) ||
         !v9x_d3d_r128_bits_finite(v9x_d3d_r128_bits(v->tv)))) {
        return V9X_D3D_INDEXED_DECLINE_VERTEX;
    }
    if (!v9x_d3d_r128_bits_in_band(x_bits, limit_bits) ||
        !v9x_d3d_r128_bits_in_band(y_bits, limit_bits)) {
        return V9X_D3D_INDEXED_DECLINE_GUARD;
    }
    return V9X_D3D_R128_VERTEX_OK;
}

/*
 * A triangle into the stream at `at`, moved by centre as it is copied:
 * 1 when all three vertices pass, 0 when one does not, and then what was
 * written there is overwritten by the next. With uv1 - the triangle's
 * texcoords1 entries, two floats a vertex - each vertex is the two-unit
 * one, S2 and T2 after T, and they must be finite too.
 */
static int v9x_d3d_r128_put_triangle(const V9X_R3D_VERTEX *triangle,
                                     const float *uv1,
                                     float centre, int textured,
                                     DWORD limit_bits, v9x_u32 *at)
{
    DWORD corner;
    DWORD word;

    for (corner = 0ul; corner < 3ul; ++corner) {
        const V9X_R3D_VERTEX *v = &triangle[corner];
        const v9x_u32 *words = (const v9x_u32 *)v;
        DWORD x_bits = v9x_d3d_r128_bits(v->sx + centre);
        DWORD y_bits = v9x_d3d_r128_bits(v->sy + centre);

        if (v9x_d3d_r128_vertex_check(v, x_bits, y_bits, textured,
                                      limit_bits) != V9X_D3D_R128_VERTEX_OK) {
            return 0;
        }
        at[0] = x_bits;
        at[1] = y_bits;
        for (word = 2ul; word < V9X_R128_VERTEX_DWORDS; ++word) {
            at[word] = words[word];
        }
        if (uv1 == 0) {
            at += V9X_R128_VERTEX_DWORDS;
            continue;
        }
        at[V9X_R128_VERTEX_DWORDS] = v9x_d3d_r128_bits(uv1[corner * 2ul]);
        at[V9X_R128_VERTEX_DWORDS + 1ul] =
            v9x_d3d_r128_bits(uv1[corner * 2ul + 1ul]);
        if (!v9x_d3d_r128_bits_finite(at[V9X_R128_VERTEX_DWORDS]) ||
            !v9x_d3d_r128_bits_finite(at[V9X_R128_VERTEX_DWORDS + 1ul])) {
            return 0;
        }
        at += V9X_R128_VERTEX2_DWORDS;
    }
    return 1;
}

/* A draw's vertex as the engine takes it, in dwords: the TL vertex, with
 * the second S/T pair when the draw has two units. */
static DWORD v9x_d3d_r128_vertex_dwords(const V9X_R3D_DRAW *draw)
{
    return draw->texcoords1 != 0 ? V9X_R128_VERTEX2_DWORDS
                                 : V9X_R128_VERTEX_DWORDS;
}

/* The triangle's texcoords1 entries, or null for one unit. */
static const float *v9x_d3d_r128_uv1(const V9X_R3D_DRAW *draw,
                                     DWORD triangle)
{
    return draw->texcoords1 != 0 ? draw->texcoords1 + triangle * 6ul : 0;
}

/*
 * A run of triangles with its vertices in the AGP vertex area, walked by
 * the engine (v9x_r128_3d_build_list) rather than read from the ring: the
 * ring then carries five dwords a packet instead of 24 a triangle, and
 * the CCE's microcode no longer moves every vertex. -1 when there is no
 * vertex area, before anything is sent; otherwise the draw's answer.
 */
static int v9x_d3d_r128_draw_buffered(const V9X_R3D_DRAW *draw,
                                      const V9X_R3D_VERTEX *vertices,
                                      DWORD triangle_count, int textured,
                                      DWORD started)
{
    v9x_u32 header[V9X_R128_LIST_HEADER_DWORDS];
    volatile DWORD *vertex_linear;
    DWORD vertex_offset;
    DWORD limit_bits = v9x_d3d_r128_bits(v9x_d3d_r128_limits.coordinate_limit);
    DWORD vertex_dwords = v9x_d3d_r128_vertex_dwords(draw);
    DWORD segment_triangles = V9X_R128_VTX_SEGMENT_BYTES /
                              (3ul * vertex_dwords * 4ul);
    DWORD done = 0ul;
    DWORD count;
    DWORD chunk;
    DWORD kept;
    DWORD index;
    DWORD word;
    int first = 1;
    int with_state = 1;
    int flip_wait = draw->target.offset == v9x_present_retiring_offset() &&
                    v9x_flip_pending();

    while (triangle_count != 0ul) {
        chunk = triangle_count > segment_triangles
            ? segment_triangles : triangle_count;
        if (!v9x_r128_cce_vertex_space(chunk * 3ul * vertex_dwords * 4ul,
                                       &vertex_linear, &vertex_offset)) {
            if (first) {
                return -1;
            }
            V9X_TIME_END(V9X_TIME_DECODE, started);
            return 0;
        }
        first = 0;

        kept = 0ul;
        for (index = 0ul; index < chunk; ++index) {
            if (v9x_d3d_r128_put_triangle(
                    vertices + index * 3ul,
                    v9x_d3d_r128_uv1(draw, done + index),
                    draw->centre_offset, textured, limit_bits,
                    (v9x_u32 *)(vertex_linear +
                                kept * 3ul * vertex_dwords))) {
                ++kept;
            }
        }
        vertices += chunk * 3ul;
        done += chunk;
        triangle_count -= chunk;

        if (kept == 0ul) {
            continue;
        }
        count = 0ul;
        if (flip_wait) {
            v9x_d3d_r128_stream[count++] =
                V9X_R128_PACKET0(V9X_R128_WAIT_UNTIL, 0u);
            v9x_d3d_r128_stream[count++] = V9X_R128_EVENT_CRTC_OFFSET;
            ++v9x_hal->d3d_diagnostics.draws_flip_waited;
            flip_wait = 0;
        }
        if (with_state) {
            for (word = 0ul; word < v9x_d3d_r128_state_stream.count; ++word) {
                v9x_d3d_r128_stream[count++] =
                    v9x_d3d_r128_state_stream.dwords[word];
            }
        }
        (void)v9x_r128_3d_build_list(kept * 3ul, vertex_offset,
                                     draw->texcoords1 != 0, header);
        for (word = 0ul; word < V9X_R128_LIST_HEADER_DWORDS; ++word) {
            v9x_d3d_r128_stream[count++] = header[word];
        }
        v9x_r128_3d_build_flush(&v9x_d3d_r128_stream[count]);
        count += V9X_R128_FLUSH_DWORDS;
        if ((count & 1ul) != 0ul) {
            v9x_d3d_r128_stream[count++] = V9X_R128_PACKET2;
        }
        V9X_TIME_END(V9X_TIME_DECODE, started);

        /* The publish drains the CPU's write-combining buffers, vertices
         * included, before the CCE can read them. */
        if (!v9x_r128_cce_submit(v9x_d3d_r128_stream, count)) {
            return 0;
        }
        with_state = 0;
        v9x_present_note_submission();
        started = V9X_TIME_BEGIN();
    }
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return 1;
}

/*
 * A run of triangles of any length (the core hands over the application's
 * own runs unstaged, centre_in_engine): from the AGP vertex area when
 * there is one, otherwise inline, as packets of at most
 * V9X_D3D_R128_MAX_TRIANGLES: the first with the flip wait and the state,
 * the later ones without, which the engine keeps.
 */
static int v9x_d3d_r128_draw(const V9X_R3D_DRAW *draw,
                             const V9X_R3D_VERTEX *vertices,
                             DWORD triangle_count)
{
    struct v9x_r128_3d_state state;
    v9x_u32 header[V9X_R128_PRIM_HEADER_DWORDS];
    DWORD count = 0ul;
    DWORD header_at;
    DWORD kept;
    DWORD index;
    DWORD word;
    DWORD chunk;
    DWORD started;
    DWORD limit_bits;
    DWORD vertex_dwords;
    DWORD done = 0ul;
    v9x_u32 reason;
    int textured;
    int buffered;

    if (draw == 0 || vertices == 0 || triangle_count == 0ul ||
        !v9x_d3d_r128_ready()) {
        return 0;
    }

    /* The mapping and the state first: nothing is written for a draw they
     * refuse. DECODE times them and the batch's assembly; the submit is
     * timed in r128_cce.c. */
    started = V9X_TIME_BEGIN();
    reason = v9x_d3d_r128_map(draw, &state, V9X_R128_CULL_NONE);
    if (reason != V9X_D3D_R128_REFUSE_NONE) {
        v9x_d3d_r128_count_refusal(draw, reason);
        V9X_TIME_END(V9X_TIME_DECODE, started);
        return 0;
    }
    textured = state.texture.enable != 0ul;
    buffered = v9x_d3d_r128_draw_buffered(draw, vertices, triangle_count,
                                          textured, started);
    if (buffered >= 0) {
        return buffered;
    }

    /* A draw into the buffer the last flip is taking off the screen, while
     * that flip is pending, waits for it in the command stream: with flips
     * queued in the ring (r128_cce.c) the CPU no longer waits for the
     * frame, so the GPU waits for the display instead of drawing into what
     * it is still showing. */
    if (draw->target.offset == v9x_present_retiring_offset() &&
        v9x_flip_pending()) {
        v9x_d3d_r128_stream[count++] =
            V9X_R128_PACKET0(V9X_R128_WAIT_UNTIL, 0u);
        v9x_d3d_r128_stream[count++] = V9X_R128_EVENT_CRTC_OFFSET;
        ++v9x_hal->d3d_diagnostics.draws_flip_waited;
    }

    for (word = 0ul; word < v9x_d3d_r128_state_stream.count; ++word) {
        v9x_d3d_r128_stream[count++] = v9x_d3d_r128_state_stream.dwords[word];
    }

    /* Each packet: one primitive header, the triangles that pass, the
     * flush. A triangle that fails is dropped alone. */
    limit_bits = v9x_d3d_r128_bits(v9x_d3d_r128_limits.coordinate_limit);
    vertex_dwords = v9x_d3d_r128_vertex_dwords(draw);
    while (triangle_count != 0ul) {
        chunk = triangle_count > V9X_D3D_R128_MAX_TRIANGLES
            ? V9X_D3D_R128_MAX_TRIANGLES : triangle_count;
        header_at = count;
        count += V9X_R128_PRIM_HEADER_DWORDS;
        kept = 0ul;
        for (index = 0ul; index < chunk; ++index) {
            if (v9x_d3d_r128_put_triangle(vertices + index * 3ul,
                                          v9x_d3d_r128_uv1(draw,
                                                           done + index),
                                          draw->centre_offset, textured,
                                          limit_bits,
                                          &v9x_d3d_r128_stream[count])) {
                count += 3ul * vertex_dwords;
                ++kept;
            }
        }
        vertices += chunk * 3ul;
        done += chunk;
        triangle_count -= chunk;
        if (kept == 0ul) {
            count = header_at;
            continue;
        }
        (void)v9x_r128_3d_build_prim(kept, draw->texcoords1 != 0, header);
        for (word = 0ul; word < V9X_R128_PRIM_HEADER_DWORDS; ++word) {
            v9x_d3d_r128_stream[header_at + word] = header[word];
        }
        v9x_r128_3d_build_flush(&v9x_d3d_r128_stream[count]);
        count += V9X_R128_FLUSH_DWORDS;
        if ((count & 1ul) != 0ul) {
            v9x_d3d_r128_stream[count++] = V9X_R128_PACKET2;
        }
        V9X_TIME_END(V9X_TIME_DECODE, started);

        /* Left running: whatever needs the drawing drains it
         * (r128_cce.c). */
        if (!v9x_r128_cce_submit(v9x_d3d_r128_stream, count)) {
            return 0;
        }
        v9x_present_note_submission();
        started = V9X_TIME_BEGIN();
        count = 0ul;
    }
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return 1;
}

/*
 * The indexed draw's stream: the flip wait, the state, one packet's header
 * and its indices, a pad. A call longer than one packet is sent as several,
 * the later ones without the state, which the engine keeps.
 */
#define V9X_D3D_R128_INDEXED_STREAM_DWORDS \
    (V9X_R128_WAIT_DWORDS + V9X_R128_STATE_DWORDS_MAX + \
     V9X_R128_INDX_HEADER_DWORDS + V9X_R128_INDX_INDICES_MAX / 2ul + 2ul)
static v9x_u32 v9x_d3d_r128_indexed_stream[V9X_D3D_R128_INDEXED_STREAM_DWORDS];

/* Indices per packet: a whole number of triangles for a list; for a strip
 * an even count, each packet after the first starting two back, so every
 * triangle keeps its place - and its winding - in the strip. */
#define V9X_D3D_R128_LIST_CHUNK  (V9X_R128_INDX_INDICES_MAX / 3ul * 3ul)
#define V9X_D3D_R128_STRIP_CHUNK V9X_R128_INDX_INDICES_MAX

/* Direct3D's cull modes as the hardware applies them. */
static v9x_u32 v9x_d3d_r128_cull_of(DWORD cull_mode)
{
    if (cull_mode == V9X_R3D_CULL_CW) {
        return V9X_R128_CULL_CW;
    }
    if (cull_mode == V9X_R3D_CULL_CCW) {
        return V9X_R128_CULL_CCW;
    }
    return V9X_R128_CULL_NONE;
}

/* A declined indexed call, counted by why (win9x_ddraw_abi.h). */
static int v9x_d3d_r128_decline(DWORD reason, DWORD started)
{
    if (reason < V9X_D3D_INDEXED_DECLINE_REASONS) {
        ++v9x_hal->d3d_diagnostics.indexed_decline[reason];
    }
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return -1;
}

/*
 * A DrawOneIndexedPrimitive call whole (d3d_internal.h, draw_indexed): the
 * vertices it names copied once into the AGP vertex area, with the pixel
 * centre applied as the list path applies it, then 3D_RNDR_GEN_INDX_PRIM
 * packets carrying the indices, culled by the hardware. Declined (-1,
 * nothing submitted) for anything the list path would treat differently.
 */
static int v9x_d3d_r128_draw_indexed(const V9X_R3D_DRAW *draw,
                                     const V9X_R3D_VERTEX *pool,
                                     DWORD vertex_count,
                                     const v9x_u16 *indices,
                                     DWORD index_count,
                                     int strip,
                                     DWORD cull_mode)
{
    struct v9x_r128_3d_state state;
    v9x_u32 header[V9X_R128_INDX_HEADER_DWORDS];
    volatile DWORD *vertex_linear;
    DWORD vertex_offset;
    DWORD first = 0xfffffffful;
    DWORD last = 0ul;
    DWORD index;
    DWORD word;
    DWORD count;
    DWORD at;
    DWORD chunk;
    DWORD started;
    DWORD limit_bits;
    float centre;
    union {
        float value;
        DWORD bits;
    } moved;

    started = V9X_TIME_BEGIN();
    /* A second unit's coordinates follow the list's vertex order, which
     * an indexed call does not have: the core sends those as lists. */
    if (draw == 0 || pool == 0 || indices == 0 || index_count < 3ul ||
        draw->texcoords1 != 0 ||
        (!strip && index_count % 3ul != 0ul) || !v9x_d3d_r128_ready()) {
        return v9x_d3d_r128_decline(V9X_D3D_INDEXED_DECLINE_SHAPE, started);
    }
    centre = draw->centre_offset;
    limit_bits = v9x_d3d_r128_bits(v9x_d3d_r128_limits.coordinate_limit);
    for (index = 0ul; index < index_count; ++index) {
        DWORD vertex = (DWORD)indices[index];

        if (vertex >= vertex_count) {
            return v9x_d3d_r128_decline(V9X_D3D_INDEXED_DECLINE_INDEX,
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
    if (count * sizeof(V9X_R3D_VERTEX) > V9X_R128_VTX_SEGMENT_BYTES) {
        if (count > v9x_hal->d3d_diagnostics.indexed_decline_range_max) {
            v9x_hal->d3d_diagnostics.indexed_decline_range_max = count;
        }
        return v9x_d3d_r128_decline(V9X_D3D_INDEXED_DECLINE_RANGE, started);
    }
    if (v9x_d3d_r128_map(draw, &state, v9x_d3d_r128_cull_of(cull_mode)) !=
            V9X_D3D_R128_REFUSE_NONE) {
        return v9x_d3d_r128_decline(V9X_D3D_INDEXED_DECLINE_STATE, started);
    }
    /* Every vertex in the range. Checking only the ones the indices name
     * sent 65 times as many calls to the engine for no score (A8U4I5 boots
     * 551-552, docs\plans\d3d-core-throughput.md), and one of its two
     * 3DMark 2000 runs locked the machine, so it is not taken. */
    for (index = first; index <= last; ++index) {
        DWORD reason = v9x_d3d_r128_vertex_check(
            &pool[index], v9x_d3d_r128_bits(pool[index].sx + centre),
            v9x_d3d_r128_bits(pool[index].sy + centre),
            state.texture.enable != 0ul, limit_bits);

        if (reason != V9X_D3D_R128_VERTEX_OK) {
            return v9x_d3d_r128_decline(reason, started);
        }
    }
    if (!v9x_r128_cce_vertex_space(count * sizeof(V9X_R3D_VERTEX),
                                   &vertex_linear, &vertex_offset)) {
        return v9x_d3d_r128_decline(V9X_D3D_INDEXED_DECLINE_SPACE, started);
    }
    if (count > v9x_hal->d3d_diagnostics.indexed_drawn_range_max) {
        v9x_hal->d3d_diagnostics.indexed_drawn_range_max = count;
    }

    /* The vertices, once, into write-combined memory: the pixel centre on
     * x and y, the rest as given. The ring's publish drains the CPU's
     * write-combining buffers before the CCE can read them. */
    for (index = first; index <= last; ++index) {
        const v9x_u32 *words = (const v9x_u32 *)&pool[index];

        moved.value = pool[index].sx + centre;
        vertex_linear[0] = moved.bits;
        moved.value = pool[index].sy + centre;
        vertex_linear[1] = moved.bits;
        for (word = 2ul; word < V9X_R128_VERTEX_DWORDS; ++word) {
            vertex_linear[word] = words[word];
        }
        vertex_linear += V9X_R128_VERTEX_DWORDS;
    }

    /* The first packet carries the flip wait and the state. */
    word = 0ul;
    if (draw->target.offset == v9x_present_retiring_offset() &&
        v9x_flip_pending()) {
        v9x_d3d_r128_indexed_stream[word++] =
            V9X_R128_PACKET0(V9X_R128_WAIT_UNTIL, 0u);
        v9x_d3d_r128_indexed_stream[word++] = V9X_R128_EVENT_CRTC_OFFSET;
        ++v9x_hal->d3d_diagnostics.draws_flip_waited;
    }
    for (at = 0ul; at < v9x_d3d_r128_state_stream.count; ++at) {
        v9x_d3d_r128_indexed_stream[word++] =
            v9x_d3d_r128_state_stream.dwords[at];
    }
    at = 0ul;
    while (at + 2ul < index_count) {
        chunk = index_count - at;
        if (chunk > (strip ? V9X_D3D_R128_STRIP_CHUNK
                           : V9X_D3D_R128_LIST_CHUNK)) {
            chunk = strip ? V9X_D3D_R128_STRIP_CHUNK
                          : V9X_D3D_R128_LIST_CHUNK;
        }
        (void)v9x_r128_3d_build_indexed(chunk, strip, vertex_offset, count,
                                        header);
        for (index = 0ul; index < V9X_R128_INDX_HEADER_DWORDS; ++index) {
            v9x_d3d_r128_indexed_stream[word++] = header[index];
        }
        word += v9x_r128_3d_pack_indices(&indices[at], chunk, first,
                                         &v9x_d3d_r128_indexed_stream[word]);
        if ((word & 1ul) != 0ul) {
            v9x_d3d_r128_indexed_stream[word++] = V9X_R128_PACKET2;
        }
        V9X_TIME_END(V9X_TIME_DECODE, started);
        if (!v9x_r128_cce_submit(v9x_d3d_r128_indexed_stream, word)) {
            return 0;
        }
        v9x_present_note_submission();
        started = V9X_TIME_BEGIN();
        word = 0ul;
        at += strip ? chunk - 2ul : chunk;
    }
    V9X_TIME_END(V9X_TIME_DECODE, started);
    return 1;
}

/* One edge the sampler takes: a power of two in range. */
static int v9x_d3d_r128_texture_edge(DWORD edge)
{
    return (edge & (edge - 1ul)) == 0ul &&
           edge >= v9x_d3d_r128_limits.texture_size_min &&
           edge <= v9x_d3d_r128_limits.texture_size_max;
}

/*
 * Placement. A video-memory texture of a format and size this engine
 * samples gets each level in a block of its own, 32-byte aligned, rows
 * packed: TEX_SIZE_PITCH_C takes the pitch as the width's log2 and every
 * level has its own offset register. A Z16 buffer gets 32-byte alignment
 * and a pitch of whole 8-pixel units, which Z_OFFSET_C and Z_PITCH_C need
 * and DirectDraw's 8-byte heap alignment does not give. An offscreen
 * render target alone gets the same, as the Evergreen engine's does.
 */
static DWORD v9x_d3d_r128_create_surface(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list;
    V9X_DD_SURFACE_LCL *surface;
    v9x_u32 pitches[V9X_R128_TEXTURE_LEVELS];
    v9x_u32 rows[V9X_R128_TEXTURE_LEVELS];
    DWORD bytes = 0ul;
    DWORD width;
    DWORD height;
    DWORD level;

    if (v9x_hal == 0 || data == 0 || data->dwSCnt == 0ul ||
        data->dwSCnt > V9X_R128_TEXTURE_LEVELS || data->lplpSList == 0) {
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

    if ((surface->ddsCaps & V9X_DDSCAPS_3DDEVICE) != 0ul &&
        (surface->ddsCaps & (V9X_DDSCAPS_PRIMARYSURFACE |
                             V9X_DDSCAPS_FLIP)) == 0ul) {
        /* An offscreen render target alone: its base on 32 bytes and its
         * pitch whole 8-pixel units. The heap had put V9XD32's 64x64 T4
         * target at offset 2EF26Ch, 4 bytes past the 32, once the textures
         * of T20 and T21 were placed before it (this file's blocks): its
         * fill came back DDERR_UNSUPPORTED and its draw left nothing (A8U4I5,
         * boot 679; placed here, both pass, boot 680, 2026-11-08). A flip chain's back buffers come with the
         * primary, which this does not place. */
        if (data->dwSCnt != 1ul || width == 0ul || height == 0ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        bytes = (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul ?
                surface->lpGbl->ddpfSurface.dwRGBBitCount / 8ul :
                v9x_hal->info.vmiData.ddpfDisplay.dwRGBBitCount / 8ul;
        if (bytes != 2ul && bytes != 4ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        pitches[0] = ((width + 7ul) & ~7ul) * bytes;
        rows[0] = height;
    } else if ((surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        if (data->dwSCnt != 1ul ||
            v9x_d3d_depth_bytes_per_pixel(surface) != 2ul || width == 0ul ||
            height == 0ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        pitches[0] = (width * 2ul + V9X_D3D_R128_Z_PITCH_UNIT - 1ul) &
                     ~(V9X_D3D_R128_Z_PITCH_UNIT - 1ul);
        rows[0] = height;
    } else {
        if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
            !v9x_d3d_r128_texture_edge(width) ||
            !v9x_d3d_r128_texture_edge(height) ||
            v9x_d3d_r128_datatype_of(surface, &bytes) == 0ul) {
            return V9X_DDHAL_DRIVER_NOTHANDLED;
        }
        for (level = 0ul; level < data->dwSCnt; ++level) {
            const V9X_DD_SURFACE_LCL *member = list[level];

            if (level != 0ul) {
                if (width == 1ul && height == 1ul) {
                    return V9X_DDHAL_DRIVER_NOTHANDLED;
                }
                width = width > 1ul ? width >> 1 : 1ul;
                height = height > 1ul ? height >> 1 : 1ul;
            }
            if (member == 0 || member->lpGbl == 0 ||
                (data->dwSCnt > 1ul &&
                 (member->ddsCaps & V9X_DDSCAPS_MIPMAP) == 0ul) ||
                (member->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
                (DWORD)member->lpGbl->wWidth != width ||
                (DWORD)member->lpGbl->wHeight != height) {
                return V9X_DDHAL_DRIVER_NOTHANDLED;
            }
            pitches[level] = width * bytes;
            rows[level] = height;
        }
    }
    if (v9x_d3d_place_each(data, V9X_D3D_R128_SURFACE_ALIGN, pitches,
                           rows) != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    ++v9x_hal->d3d_diagnostics.texture_placed;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

static void v9x_d3d_r128_destroy_surface(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    (void)v9x_d3d_place_release(data, V9X_D3D_R128_SURFACE_ALIGN);
}

/* Positional: V9X_D3D_ENGINE_OPS is append-only (d3d_internal.h). */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_r128 = {
    &v9x_d3d_r128_limits,
    v9x_d3d_r128_texture_format,
    v9x_d3d_r128_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_r128_ready,
    v9x_d3d_r128_create_surface,
    v9x_d3d_r128_destroy_surface,
    v9x_d3d_r128_draw,
    v9x_d3d_r128_accepts,
    v9x_d3d_r128_draw_indexed
};
