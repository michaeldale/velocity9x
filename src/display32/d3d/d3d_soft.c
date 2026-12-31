/*
 * The CPU rasterizer's engine, selected by mode rather than by chip.
 *
 * This file is the engine, not the rasterizer. It answers the four questions
 * V9X_D3D_ENGINE_OPS asks - what it will accept, whether it is ready, what to
 * publish, and draw this batch - and hands the arithmetic to d3d_raster.c,
 * which knows nothing about DirectDraw and is held to a pixel table by
 * tests\host\test_d3d_raster.c. What stays here is everything that cannot
 * cross that line: the shared block, the DDHAL vertex layout, and the
 * float-to-fixed conversion, which needs a #pragma aux fistp because Open
 * Watcom lowers a float-to-int cast to __CHP and the HAL links with `option
 * nodefaultlibs`.
 *
 * Stage 1 of mode 2 shipped a stub here that filled each triangle's bounding
 * box with a flat colour, and it was not a placeholder - it was the
 * instrument that proved the whole path on a Trio64 before any arithmetic
 * existed: the SYSTEM.INI mode, the capability stamp, engine selection, caps
 * publication, context creation, the clipper, and the draw call arriving with
 * usable vertices. That measurement is in the 2026-08-30 commit and is what
 * lets this change be read as a rasterizer change and nothing else.
 *
 * Work-order step 6, and it has been run by the host tests only. No guest has
 * drawn a triangle through it.
 *
 * docs\plans\s3-trio64-voodoo2-hybrid-3d.md, mode 2, work-order steps 5 and 6.
 */
#include "d3d_internal.h"
#include "d3d_state.h"
#include "d3d_raster.h"
#include "d3d_soft_rows.h"
#include "d3d_soft_census.h"
#include "velocity9x/r3d_abi.h"

/*
 * The largest render target this engine accepts.
 *
 * It is the rasterizer's bound, restated where the limits table can use it.
 * Exceeding V9X_D3D_RASTER_DIMENSION_MAX would make that file's interpolation
 * products overflow a signed 32-bit integer - on large modes only, silently -
 * so the two numbers are tied together here rather than left to agree by
 * habit. The assert below is a negative array size on a mismatch, which is a
 * compile error rather than a review comment.
 */
#define V9X_D3D_SOFT_DIMENSION_MAX V9X_D3D_RASTER_DIMENSION_MAX

typedef char v9x_assert_soft_dimension[
    (V9X_D3D_SOFT_DIMENSION_MAX <= V9X_D3D_RASTER_DIMENSION_MAX) ? 1 : -1];

/*
 * The subpixel scale as a float, for the one conversion that needs it.
 *
 * Written as a literal because a cast of the integer macro would be a
 * float-to-int conversion's mirror image and this file is already careful
 * about those; the assert holds the two forms together.
 */
#define V9X_D3D_SOFT_SUBPIXEL_SCALE 16.0f

typedef char v9x_assert_soft_subpixel[
    (V9X_D3D_RASTER_SUBPIXEL_ONE == 16l) ? 1 : -1];

/* The depth and texture-coordinate scales, on the same terms. */
#define V9X_D3D_SOFT_DEPTH_SCALE 65535.0f

/*
 * 65536 and not 65535, because a texture coordinate tiles and a depth does
 * not. tu = 1.0 has to land on the first texel of the next repeat rather than
 * on the last texel of this one, or every seam in a tiled surface repeats one
 * texel column and the tiling is visibly wrong along every join. The depth
 * scale above stays 65535 because 1.0 there means the far plane itself, which
 * is a value and not a boundary.
 */
#define V9X_D3D_SOFT_TEXCOORD_SCALE 65536.0f

/*
 * How far a wrapped triangle's coordinates may reach, in repeats, once its
 * least corner has been moved into the first (v9x_d3d_state_repeat_base).
 *
 * Thirty-two, so the largest coordinate is inside the thirty-third repeat -
 * V9X_D3D_RASTER_TEXCOORD_REPEATS, and the assertion below holds the two
 * numbers together. A limit is needed at all because tu is a float from an
 * application and may be anything; without one the scaled value would overflow
 * before the rasterizer ever saw it. Until 2026-12-30 it was sixteen either
 * way of the origin, before the move, and a wall further out was smeared.
 */
#define V9X_D3D_SOFT_TEXCOORD_LIMIT 32.0f

typedef char v9x_assert_soft_texcoord_limit[
    (V9X_D3D_RASTER_TEXCOORD_REPEATS == 33l) ? 1 : -1];

typedef char v9x_assert_soft_texcoord[
    (V9X_D3D_RASTER_TEXCOORD_ONE == 65536l) ? 1 : -1];

typedef char v9x_assert_soft_depth[
    (V9X_D3D_RASTER_DEPTH_MAX == 65535l) ? 1 : -1];

/*
 * The rasterizer numbers its comparison functions as Direct3D numbers them, so
 * the engine hands context->z_func over untranslated. That is only safe while
 * the two agree, and this is what says so. The ViRGE engine needs a real table
 * in the same place, because the S3D encoding differs from D3DCMP - 1 in six
 * of the eight - and a driver that silently used the wrong order would draw a
 * scene that is inside out rather than one that is missing.
 */
/*
 * Filter and blend travel from the render state to the sampler untranslated
 * too, so they get the same treatment. Only the two values each that are
 * implemented are asserted: the mip filters have no meaning without mip
 * selection, and describe_caps advertises none of them.
 */
typedef char v9x_assert_soft_filter[
    (V9X_D3D_RASTER_FILTER_POINT == V9X_D3DFILTER_NEAREST &&
     V9X_D3D_RASTER_FILTER_LINEAR == V9X_D3DFILTER_LINEAR &&
     V9X_D3D_RASTER_BLEND_DECAL == V9X_D3DTBLEND_DECAL &&
     V9X_D3D_RASTER_BLEND_MODULATE == V9X_D3DTBLEND_MODULATE) ? 1 : -1];

/*
 * The five blend factors travel untranslated as well, and the assertion
 * carries more weight here than for the filters: an application sets
 * SRCBLEND and DESTBLEND to numbers from the same enumeration, and a
 * disagreement would not fail - it would blend with the wrong factor and put
 * a plausible wrong picture on screen.
 */
typedef char v9x_assert_soft_blend_factor[
    (V9X_D3D_RASTER_BLEND_SRC_ONE == V9X_D3DBLEND_ONE &&
     V9X_D3D_RASTER_BLEND_SRC_SRCALPHA == V9X_D3DBLEND_SRCALPHA &&
     V9X_D3D_RASTER_BLEND_SRC_DESTCOLOR == V9X_D3DBLEND_DESTCOLOR &&
     V9X_D3D_RASTER_BLEND_DST_ZERO == V9X_D3DBLEND_ZERO &&
     V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA == V9X_D3DBLEND_INVSRCALPHA)
        ? 1 : -1];

/*
 * The render-target layout travels from the core untranslated as well. It has
 * to be the core's vocabulary there, because d3d_raster.h is this engine's
 * private header, and this is what keeps the two sets of numbers equal.
 */
typedef char v9x_assert_soft_target_format[
    (V9X_D3D_TARGET_FORMAT_RGB565 == V9X_D3D_RASTER_PIXFMT_RGB565 &&
     V9X_D3D_TARGET_FORMAT_XRGB1555 == V9X_D3D_RASTER_PIXFMT_XRGB1555 &&
     V9X_D3D_TARGET_FORMAT_XRGB8888 == V9X_D3D_RASTER_PIXFMT_XRGB8888)
        ? 1 : -1];

typedef char v9x_assert_soft_compare[
    (V9X_D3D_RASTER_CMP_NEVER == V9X_D3DCMP_NEVER &&
     V9X_D3D_RASTER_CMP_LESS == V9X_D3DCMP_LESS &&
     V9X_D3D_RASTER_CMP_EQUAL == V9X_D3DCMP_EQUAL &&
     V9X_D3D_RASTER_CMP_LESSEQUAL == V9X_D3DCMP_LESSEQUAL &&
     V9X_D3D_RASTER_CMP_GREATER == V9X_D3DCMP_GREATER &&
     V9X_D3D_RASTER_CMP_NOTEQUAL == V9X_D3DCMP_NOTEQUAL &&
     V9X_D3D_RASTER_CMP_GREATEREQUAL == V9X_D3DCMP_GREATEREQUAL &&
     V9X_D3D_RASTER_CMP_ALWAYS == V9X_D3DCMP_ALWAYS) ? 1 : -1];

/*
 * What the rasterizer will accept, which is not what it can currently draw.
 *
 * 16 bpp only, matching the core's RGB565 surface validation and the ViRGE
 * path's own limit - widening it is a separate change with its own evidence.
 * The pitch ceiling and alignment are the ViRGE's numbers deliberately: a CPU
 * writing through a pointer has no such limits, but the core validates render
 * targets against these before any engine sees them, and loosening them here
 * would let a surface through on the software path that the hardware path
 * refuses, which is a difference nobody asked for while the two are supposed
 * to be interchangeable.
 *
 * APPEND ONLY, positionally initialised, every member arithmetic - see the
 * comment on V9X_D3D_ENGINE_LIMITS. A field inserted mid-struct here reassigns
 * every value after it with no diagnostic, which is how the clipper's guard
 * band once became sixteen pixels.
 */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_soft_limits = {
    16ul,           /* target_bits_per_pixel */
    0x00000ff8ul,   /* target_pitch_max */
    8ul,            /* target_pitch_align */
    V9X_D3D_SOFT_DIMENSION_MAX, /* target_dimension_max */
    4ul,            /* texture_size_min */
    512ul,          /* texture_size_max */
    2048.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    /* The ViRGE and the CPU rasterizer both bind a texture at any
     * eight-byte offset, which is the core default - stated rather than
     * left zero so the field reads as an answer and not an omission. */
    8ul,                        /* texture_align          */
    /* v9x_d3d_soft_coordinate clamps an off-target vertex, which moves the
     * triangle's edge rather than cutting it. */
    1ul,                        /* clip_in_core           */
    0ul,                        /* depth_pitch_own        */
    0ul,                        /* depth_fill_shift       */
    /* The rasterizer's second unit (v9x_d3d_raster_triangle2), for the
     * render interface's two-unit draws on CPU levels. */
    2ul,                        /* texture_units          */
    /* The CPU rasterizer is the contract: x + 0.5. */
    1ul,                        /* pixel_centre_half      */
    0ul,                        /* depth_tiled            */
    /* XRGB8888 on a 32 bpp desktop, at the same widest row in pixels as
     * the 16 bpp pitch limit above allows. */
    0x00001ff0ul,               /* target_pitch_max_xrgb8888 */
    0ul,                        /* depth32_bits           */
    0ul,                        /* centre_in_engine       */
    0ul,                        /* texture_stages         */
    0ul,                        /* guard_band_ddi6        */
    0ul,                        /* dxt_textures           */
    0ul,                        /* modulate2x             */
    0ul,                        /* bump_luminance         */
    0ul,                        /* batch_triangles        */
    0ul,                        /* indexed_pool_vertices  */
    0ul,                        /* indexed_two_units      */
    0ul,                        /* stencil_bits           */
    0ul,                        /* dx9_features           */
    0ul,                        /* alpha_targets          */
    0ul,                        /* luminance16            */
    0ul,                        /* depth32_shift          */
    0ul,                        /* color_input            */
    0ul,                        /* specular_fog_program   */
    0ul,                        /* cube_textures_off      */
    0ul,                        /* pool_targets           */
    0ul,                        /* flip_waits_itself      */
    0ul,                        /* float_textures         */
    0ul,                        /* float_targets          */
    0ul,                        /* float_four_channel     */
    0ul,                        /* max_anisotropy         */
    1ul                         /* fog_per_pixel          */
};

/*
 * Whether this surface is one the sampler can read, and as which format.
 *
 * The same two the ViRGE accepts and classified the same way, deliberately:
 * the two engines are meant to be interchangeable, and a software path taking
 * formats the hardware path refuses is a difference nobody asked for. The
 * value written out is this file's own vocabulary - the core carries it back
 * through the context and never interprets it.
 *
 * ddpfSurface exists only when the surface carries its own format, which
 * DDRAWISURF_HASPIXELFORMAT reports, and reading the field without the flag
 * would read past the allocation, since the DDK only allocates it in the
 * differing case.
 */
/*
 * Which pixel format describes this surface.
 *
 * A missing DDRAWISURF_HASPIXELFORMAT is not a missing format. It says the
 * surface does not *differ* from the primary, so the display's own format is
 * the answer - and this driver's display is 5:6:5 or 5:5:5, both of which
 * the classifier below accepts. Refusing on the absent flag instead dropped
 * every texture an application created without naming a format, which is
 * what an application ordinarily does: Final Reality's Robots scene refused
 * 39793 of them and drew the whole scene in untextured Gouraud
 * (docs\issues\2026-09-11-every-final-reality-texture-is-refused-for-having-no-pixel-format.md).
 *
 * `v9x_d3d_target_layout` in the core has resolved the same flag this way
 * since 2026-09-02. This is the sibling that was not given the fallback.
 */
static const V9X_DDPIXELFORMAT *v9x_d3d_soft_texture_pixel(
    const V9X_DD_SURFACE_LCL *surface)
{
    if (surface == 0 || surface->lpGbl == 0) {
        return 0;
    }
    if ((surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul) {
        return &surface->lpGbl->ddpfSurface;
    }
    if (v9x_hal == 0) {
        return 0;
    }
    return &v9x_hal->info.vmiData.ddpfDisplay;
}

static int v9x_d3d_soft_texture_format(const V9X_DD_SURFACE_LCL *surface,
                                       DWORD *format_out)
{
    const V9X_DDPIXELFORMAT *pixel = v9x_d3d_soft_texture_pixel(surface);

    if (pixel == 0 || format_out == 0) {
        return 0;
    }
    if ((pixel->dwFlags & V9X_DDPF_RGB) == 0ul) {
        return 0;
    }
    /*
     * 32-bit, eight bits a channel: ARGB8888 when the surface says it has
     * alpha, XRGB8888 when it does not. Refused until 2026-11-12, when V9XD32
     * T22's textures drew as white vertex colour on the vbe package.
     */
    if (pixel->dwRGBBitCount == 32ul &&
        pixel->dwRBitMask == 0x00ff0000ul &&
        pixel->dwGBitMask == 0x0000ff00ul &&
        pixel->dwBBitMask == 0x000000fful) {
        *format_out = (pixel->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul &&
                      pixel->dwRGBAlphaBitMask == 0xff000000ul
            ? V9X_D3D_RASTER_TEXFMT_ARGB8888
            : V9X_D3D_RASTER_TEXFMT_XRGB8888;
        return 1;
    }
    if (pixel->dwRGBBitCount != 16ul) {
        return 0;
    }
    if (pixel->dwRBitMask == 0x00007c00ul &&
        pixel->dwGBitMask == 0x000003e0ul &&
        pixel->dwBBitMask == 0x0000001ful) {
        *format_out = V9X_D3D_RASTER_TEXFMT_ARGB1555;
        return 1;
    }
    if (pixel->dwRBitMask == 0x00000f00ul &&
        pixel->dwGBitMask == 0x000000f0ul &&
        pixel->dwBBitMask == 0x0000000ful) {
        *format_out = V9X_D3D_RASTER_TEXFMT_ARGB4444;
        return 1;
    }
    /*
     * RGB565, which the ViRGE's classifier deliberately does not have. It is
     * the format of the display on every target this driver serves, so it is
     * the one an application is most likely to hand over - and the S3D
     * texture unit cannot sample it, which is why only this engine accepts it.
     */
    if (pixel->dwRBitMask == 0x0000f800ul &&
        pixel->dwGBitMask == 0x000007e0ul &&
        pixel->dwBBitMask == 0x0000001ful) {
        *format_out = V9X_D3D_RASTER_TEXFMT_RGB565;
        return 1;
    }
    return 0;
}

/*
 * The bound texture, as the sampler wants it, or zero when there is none.
 *
 * Every constraint checked here is one describe_caps declares, and the
 * pairing is the point: POW2 and SQUAREONLY are advertised because this
 * refuses anything else, and a driver that refused without declaring would
 * leave an application no way to comply - its textures would simply be
 * dropped with every call succeeding.
 *
 * Mip levels are not read. A mipmapped surface is accepted and its top level
 * sampled, which is what the filter mapping below already implies, and no mip
 * filter cap is published.
 */
/*
 * Why this engine did not sample a texture.
 *
 * The ViRGE path has counted its refusals since 3DMark 99, for the reason its
 * own comment gives: a refused texture draws as untextured Gouraud in the
 * vertex colour, which looks exactly like a texture full of that colour, and
 * nothing says which rule refused it. The software engine refused in silence
 * until now, and it cost a whole A/B: a probe cell that drew white could not
 * be told apart from a texture placement the engine had declined
 * (docs\decisions\2026-09-10-software-d3d-system-memory-textures.md).
 *
 * The two engines share the counters because a boot runs one of them, never
 * both: the mode decides, and V9XHW.INI records which.
 */
static void v9x_d3d_soft_refuse(const V9X_DD_SURFACE_LCL *surface,
                                DWORD kind, DWORD detail)
{
    if (v9x_hal == 0) {
        return;
    }
    if (kind == 0ul) {
        ++v9x_hal->d3d_diagnostics.texture_refused_format;
    } else if (kind == 1ul) {
        ++v9x_hal->d3d_diagnostics.texture_refused_shape;
    } else {
        ++v9x_hal->d3d_diagnostics.texture_refused_other;
        if (kind == 3ul) {
            ++v9x_hal->d3d_diagnostics.texture_refused_sysmem;
        } else if (kind == 4ul) {
            ++v9x_hal->d3d_diagnostics.texture_refused_nocap;
        } else if (kind == 5ul) {
            ++v9x_hal->d3d_diagnostics.texture_refused_bounds;
        }
    }
    v9x_hal->d3d_diagnostics.texture_refused_last = detail;
    if (surface != 0) {
        v9x_hal->d3d_diagnostics.texture_refused_caps = surface->ddsCaps;
        if (surface->lpGbl != 0) {
            v9x_hal->d3d_diagnostics.texture_refused_vidmem =
                surface->lpGbl->fpVidMem;
        }
    }
}

/*
 * May the CPU sample a texture the runtime placed in system memory?
 *
 * The 16-bit side decides and publishes the answer in the engine capability
 * word, the same channel that selects this engine at all. Read here rather
 * than cached, because the driver re-stamps the word on a mode change.
 */
static int v9x_d3d_soft_sysmem_allowed(void)
{
    return v9x_hal != 0 &&
           (v9x_hal->engine.engine_caps &
            V9X_DD_ENGINE_CAP_D3D_SOFT_SYSMEM) != 0ul;
}

/*
 * The levels below a texture's top, `size` texels a side and `bytes` a texel,
 * from the surfaces attached under it. Returns how many were found: the first
 * that is missing, is not half the one above, or lies where the CPU may not
 * read it ends the chain, and the levels before it are used.
 */
static DWORD v9x_d3d_soft_mip_chain(const V9X_DD_SURFACE_LCL *surface,
                                    DWORD size, DWORD bytes,
                                    V9X_D3D_RASTER_LEVEL *mips)
{
    const V9X_DD_SURFACE_LCL *level = surface;
    DWORD count = 0ul;

    while (count < V9X_D3D_RASTER_MIPS_MAX && size > 1ul) {
        const V9X_DD_ATTACH_NODE *node =
            (const V9X_DD_ATTACH_NODE *)level->lpAttachList;
        const V9X_DD_SURFACE_LCL *next = 0;
        DWORD pitch;
        DWORD offset;

        while (node != 0) {
            if (node->object != 0 && node->object != level &&
                (node->object->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
                next = node->object;
                break;
            }
            node = node->next;
        }
        if (next == 0 || next->lpGbl == 0 || next->lpGbl->lPitch <= 0l) {
            break;
        }
        size >>= 1;
        pitch = (DWORD)next->lpGbl->lPitch;
        if ((DWORD)next->lpGbl->wWidth != size ||
            (DWORD)next->lpGbl->wHeight != size || pitch < size * bytes) {
            break;
        }
        if ((next->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
            if (!v9x_d3d_soft_sysmem_allowed() ||
                next->lpGbl->fpVidMem == 0ul) {
                break;
            }
            mips[count].pixels = (void *)next->lpGbl->fpVidMem;
        } else {
            offset = v9x_surface_offset(next);
            if (offset == 0xfffffffful || v9x_hal == 0 ||
                pitch * size > v9x_hal->fb.vram_bytes ||
                offset > v9x_hal->fb.vram_bytes - pitch * size) {
                break;
            }
            mips[count].pixels = (void *)(v9x_hal->fb.linear_base + offset);
        }
        mips[count].pitch = pitch;
        mips[count].width = size;
        mips[count].height = size;
        ++count;
        level = next;
    }
    return count;
}

/* `mips` is the caller's, V9X_D3D_RASTER_MIPS_MAX of them, and has to outlive
 * the texture. */
static int v9x_d3d_soft_texture_setup(const V9X_R3D_DRAW *draw,
                                      V9X_D3D_RASTER_TEXTURE *texture,
                                      V9X_D3D_RASTER_LEVEL *mips)
{
    V9X_DD_SURFACE_LCL *surface = (V9X_DD_SURFACE_LCL *)draw->texture.object;
    DWORD format;
    DWORD size;
    DWORD offset;
    DWORD last_byte;

    if (surface == 0 || surface->lpGbl == 0) {
        v9x_d3d_soft_refuse(surface, 2ul, 0xfffffffful);
        return 0;
    }
    if ((surface->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul) {
        v9x_d3d_soft_refuse(surface, 4ul, surface->ddsCaps);
        return 0;
    }
    /*
     * A system-memory texture is refused unless the setting allows it.
     *
     * The refusal is not about the sampler's arithmetic - the CPU can read
     * either memory - but about the address. A video-memory surface is named
     * by an offset into the aperture and bounded against it; a system-memory
     * one carries a linear address of its own and can only be bounded by its
     * own extent. Both paths are below; which one is legal is the 16-bit
     * side's decision, published as V9X_DD_ENGINE_CAP_D3D_SOFT_SYSMEM.
     */
    if ((surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul &&
        !v9x_d3d_soft_sysmem_allowed()) {
        v9x_d3d_soft_refuse(surface, 3ul, surface->ddsCaps);
        return 0;
    }
    if (surface->lpGbl->wWidth != surface->lpGbl->wHeight) {
        v9x_d3d_soft_refuse(surface, 1ul,
                            ((DWORD)surface->lpGbl->wWidth << 16) |
                            (DWORD)surface->lpGbl->wHeight);
        return 0;
    }
    size = (DWORD)surface->lpGbl->wWidth;
    /* This engine's own minimum, which its caps publish; the rasterizer's
     * has since dropped to one for the mip tails, and a Direct3D texture
     * below four stays refused here as it always was. */
    if (size < v9x_d3d_soft_limits.texture_size_min ||
        size > V9X_D3D_RASTER_TEXTURE_SIZE_MAX) {
        v9x_d3d_soft_refuse(surface, 1ul, size);
        return 0;
    }
    if (!v9x_d3d_soft_texture_format(surface, &format)) {
        /* The mask actually classified, whichever format described the
         * surface, so the counter names the layout that was refused rather
         * than which of the two places it was read from. 0xffffffff now
         * means only that neither was available. */
        const V9X_DDPIXELFORMAT *pixel = v9x_d3d_soft_texture_pixel(surface);

        v9x_d3d_soft_refuse(surface, 0ul,
                            pixel != 0 ? pixel->dwRBitMask : 0xfffffffful);
        return 0;
    }

    /* The whole surface has to sit inside video memory, because the sampler
     * indexes it with a wrapped texel index and never re-checks. A mipmapped
     * chain adds a third again, the same arithmetic the ViRGE path uses. */
    last_byte = (DWORD)surface->lpGbl->lPitch * size;
    if ((surface->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
        last_byte += last_byte / 3ul;
    }
    if ((surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        /*
         * A system-memory surface's fpVidMem is a linear address in the
         * calling process's space, which is where this callback runs, so it
         * is used as it stands. There is no aperture to translate through and
         * no aperture to bound it against: what remains is that the pointer
         * exists and that the pitch spans the row the sampler will index,
         * which v9x_d3d_raster_texture_valid checks at the end.
         *
         * That is a weaker guarantee than the video-memory arm below, and it
         * is the whole reason this needs a setting to reach.
         */
        if (surface->lpGbl->fpVidMem == 0ul) {
            v9x_d3d_soft_refuse(surface, 2ul, 0ul);
            return 0;
        }
        texture->pixels = (void *)surface->lpGbl->fpVidMem;
    } else {
        offset = v9x_surface_offset(surface);
        if (offset == 0xfffffffful || v9x_hal == 0 ||
            last_byte > v9x_hal->fb.vram_bytes ||
            offset > v9x_hal->fb.vram_bytes - last_byte) {
            v9x_d3d_soft_refuse(surface, 5ul, offset);
            return 0;
        }
        texture->pixels = (void *)(v9x_hal->fb.linear_base + offset);
    }
    texture->pitch = (DWORD)surface->lpGbl->lPitch;
    texture->width = size;
    /* The texel's alpha where Direct3D takes it; the numbers are the
     * rasterizer's (v9x_assert_soft_explicit_numbers). Until 2026-12-29 only
     * MODULATEALPHA did, and what a texture cuts out was drawn solid. */
    texture->alpha = v9x_d3d_state_texel_alpha(
        draw->texture.op, draw->texture.alpha_diffuse,
        format == V9X_D3D_RASTER_TEXFMT_ARGB1555 ||
        format == V9X_D3D_RASTER_TEXFMT_ARGB4444 ||
        format == V9X_D3D_RASTER_TEXFMT_ARGB8888 ? 1ul : 0ul);
    /* The smaller levels when the filter asks for them, since 2026-12-30;
     * only the top was read before. The numbers are the rasterizer's
     * (v9x_assert_soft_explicit_numbers). */
    texture->mip = v9x_d3d_state_mip_select(draw->texture.min_filter);
    texture->mip_count = 0ul;
    if (texture->mip != V9X_D3D_RASTER_MIP_NONE &&
        (surface->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
        texture->mip_count = v9x_d3d_soft_mip_chain(
            surface, size,
            format == V9X_D3D_RASTER_TEXFMT_ARGB8888 ||
            format == V9X_D3D_RASTER_TEXFMT_XRGB8888 ? 4ul : 2ul, mips);
    }
    if (texture->mip_count == 0ul) {
        texture->mip = V9X_D3D_RASTER_MIP_NONE;
    }
    texture->mips = texture->mip_count != 0ul ? mips : 0;
    texture->height = size;
    texture->format = format;
    /* One filter inside a level for minification and magnification, taken from
     * the magnification state: the rasterizer has one. */
    texture->filter = draw->texture.mag_filter == V9X_R3D_FILTER_LINEAR
        ? V9X_D3D_RASTER_FILTER_LINEAR : V9X_D3D_RASTER_FILTER_POINT;
    /*
     * DECAL and MODULATE, with MODULATE the default. COPY is not published and
     * lands here as DECAL, which differs from it only in alpha - and no alpha
     * is sampled.
     */
    texture->blend = draw->texture.op == V9X_R3D_TEXOP_DECAL
        ? V9X_D3D_RASTER_BLEND_DECAL : V9X_D3D_RASTER_BLEND_MODULATE;
    texture->env_red = 0l;
    texture->env_green = 0l;
    texture->env_blue = 0l;
    /*
     * WRAP unless the application asked for CLAMP. MIRROR and BORDER are
     * published by neither engine and land here as WRAP, which is Direct3D's
     * own default and the mode an application that never sets the state
     * expects - a MIRROR request comes out tiled rather than mirrored, which
     * is wrong in the same visible way an unpublished texture blend is.
     */
    texture->address = draw->texture.address == V9X_R3D_ADDRESS_CLAMP
        ? V9X_D3D_RASTER_ADDRESS_CLAMP : V9X_D3D_RASTER_ADDRESS_WRAP;
    if (!v9x_d3d_raster_texture_valid(texture)) {
        /* The rasterizer's own validation, which the arms above cannot
         * anticipate: a pitch too narrow for the row it claims, or a size
         * that is not a power of two. */
        v9x_d3d_soft_refuse(surface, 1ul, texture->pitch);
        return 0;
    }
    return 1;
}

/*
 * A CPU rasterizer is always ready.
 *
 * The ViRGE's answer to this validates a 2D engine, a mapped MMIO window and
 * a status register. This engine has none of those and needs none: if the core
 * resolved it and handed it a context, it can write pixels. Returning the
 * ViRGE's answer here - which is what the chip-neutral code used to ask
 * unconditionally - would have made every draw a no-op on every card without
 * an S3D unit, silently.
 */
static int v9x_d3d_soft_ready(void)
{
    return 1;
}

/*
 * Advertise what steps 6 to 8 verified, and nothing else.
 *
 * The characteristic failure of this driver's Direct3D work has been
 * publishing a capability and not implementing it: depth testing was advertised
 * complete for weeks while the engine wrote Z_BASE = 0, set no depth bits and
 * never read context->zbuffer, so applications got depth accepted, ignored, and
 * drew in submission order. A second engine is a second chance to make exactly
 * that mistake, so every bit below is one a pixel test can hold this file to,
 * and the ones deliberately absent are listed with their reasons.
 *
 * Not published, each because nothing implements it:
 *
 *   - D3DPTADDRESSCAPS_WRAP. The sampler clamps. The texture coordinate range
 *     holds exactly one repeat, which is an overflow bound in the edge
 *     interpolator rather than a choice - see V9X_D3D_RASTER_TEXCOORD_MAX.
 *     CLAMP is published because clamping is what it actually does.
 *   - D3DPTBLENDCAPS_COPY. Distinguished from DECAL only by alpha.
 *
 * Published and each held to a measured pixel: RGB colour model, float TL
 * vertices, execute buffers from system memory, texturing from device memory,
 * 16-bit render target, 16-bit Z, all eight comparison functions, flat and
 * Gouraud RGB shading, subpixel setup, point and bilinear filtering, decal and
 * modulate blending, square power-of-two textures, clamped addressing.
 *
 * D3DDEVCAPS_EXECUTESYSTEMMEMORY is the one non-obvious entry and it is not a
 * claim about parsing: a DirectX 2/3-era title renders only through execute
 * buffers and selects its device by that bit, so omitting it makes the
 * application discard the HAL and fall back to a software device. The runtime
 * decomposes the buffers into RenderState and RenderPrimitive calls, which is
 * why the DDK's own ViRGE sample sets the bit while leaving the Execute
 * callbacks null.
 */
static void v9x_d3d_soft_describe_caps(V9X_DD_SHARED *shared)
{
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
        /*
         * "Device can texture from device memory", which this engine always
         * can: it reaches such a surface through the framebuffer's linear
         * aperture.
         *
         * System memory is added beside it only when [Velocity9x]
         * D3DSoftSysMem is on, because that is the one the engine's addressing
         * had to grow a second arm for, and because advertising a placement
         * v9x_d3d_soft_texture_setup would then refuse is the
         * advertise-then-ignore pattern this driver has paid for twice. The
         * two caps are not exclusive: with both published the runtime may put
         * a texture in either, and every textured pixel this engine draws
         * reads its texels with the CPU either way - one of them just does
         * not cross the PCI aperture to do it.
         */
        (v9x_d3d_soft_sysmem_allowed()
            ? V9X_D3DDEVCAPS_TEXTURESYSTEMMEMORY : 0ul) |
        V9X_D3DDEVCAPS_TEXTUREVIDEOMEMORY |
        V9X_D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
        V9X_D3DDEVCAPS_DRAWPRIMTLVERTEX;
    shared->d3d_global.hwCaps.dtcTransformCaps.dwSize =
        sizeof(V9X_D3DTRANSFORMCAPS);
    shared->d3d_global.hwCaps.dlcLightingCaps.dwSize =
        sizeof(V9X_D3DLIGHTINGCAPS);
    /* Left empty, and D3DDD_LINECAPS unset: nothing here rasterises a line. */
    shared->d3d_global.hwCaps.dpcLineCaps.dwSize = sizeof(V9X_D3DPRIMCAPS);
    shared->d3d_global.hwCaps.dpcTriCaps.dwSize = sizeof(V9X_D3DPRIMCAPS);
    shared->d3d_global.hwCaps.dpcTriCaps.dwMiscCaps =
        V9X_D3DPMISCCAPS_CULLNONE;
    /* Vertex fog, each pixel mixed after its texture by the interpolated
     * specular alpha, and table fog as a factor the core writes there for
     * each vertex (d3d_fog.h). */
    shared->d3d_global.hwCaps.dpcTriCaps.dwRasterCaps =
        V9X_D3DPRASTERCAPS_ZTEST | V9X_D3DPRASTERCAPS_SUBPIXEL |
        V9X_D3DPRASTERCAPS_FOGVERTEX | V9X_D3DPRASTERCAPS_FOGTABLE;
    shared->d3d_global.hwCaps.dpcTriCaps.dwZCmpCaps =
        V9X_D3DPCMPCAPS_NEVER | V9X_D3DPCMPCAPS_LESS |
        V9X_D3DPCMPCAPS_EQUAL | V9X_D3DPCMPCAPS_LESSEQUAL |
        V9X_D3DPCMPCAPS_GREATER | V9X_D3DPCMPCAPS_NOTEQUAL |
        V9X_D3DPCMPCAPS_GREATEREQUAL | V9X_D3DPCMPCAPS_ALWAYS;
    /* The alpha test has the same eight. */
    shared->d3d_global.hwCaps.dpcTriCaps.dwAlphaCmpCaps =
        shared->d3d_global.hwCaps.dpcTriCaps.dwZCmpCaps;
    /*
     * Source and destination blend: all the rasterizer has, on either side,
     * and Direct3D's two shorthands on the source's
     * (v9x_d3d_state_blend_pair). Five were claimed until 2026-12-29, and
     * 3DMark 2000 then drew its landscape without the light pass. The alpha is the vertex colour's top byte, the texel's or
     * their product (v9x_d3d_state_texel_alpha); a target's own reads as 1.
     */
    shared->d3d_global.hwCaps.dpcTriCaps.dwDestBlendCaps =
        V9X_D3DPBLENDCAPS_ZERO | V9X_D3DPBLENDCAPS_ONE |
        V9X_D3DPBLENDCAPS_SRCCOLOR | V9X_D3DPBLENDCAPS_INVSRCCOLOR |
        V9X_D3DPBLENDCAPS_SRCALPHA | V9X_D3DPBLENDCAPS_INVSRCALPHA |
        V9X_D3DPBLENDCAPS_DESTALPHA | V9X_D3DPBLENDCAPS_INVDESTALPHA |
        V9X_D3DPBLENDCAPS_DESTCOLOR | V9X_D3DPBLENDCAPS_INVDESTCOLOR |
        V9X_D3DPBLENDCAPS_SRCALPHASAT;
    shared->d3d_global.hwCaps.dpcTriCaps.dwSrcBlendCaps =
        shared->d3d_global.hwCaps.dpcTriCaps.dwDestBlendCaps |
        V9X_D3DPBLENDCAPS_BOTHSRCALPHA | V9X_D3DPBLENDCAPS_BOTHINVSRCALPHA;
    shared->d3d_global.hwCaps.dpcTriCaps.dwShadeCaps =
        V9X_D3DPSHADECAPS_COLORFLATRGB |
        V9X_D3DPSHADECAPS_COLORGOURAUDRGB |
        /*
         * Specular, each pixel's added after its texture and before the fog.
         * Flat shading reaches the engine as three equal vertices.
         */
        V9X_D3DPSHADECAPS_SPECULARFLATRGB |
        V9X_D3DPSHADECAPS_SPECULARGOURAUDRGB |
        V9X_D3DPSHADECAPS_FOGFLAT | V9X_D3DPSHADECAPS_FOGGOURAUD |
        /*
         * Alpha flat and Gouraud. The alpha channel is interpolated across the
         * triangle by the same lerp the colour channels use, so a triangle
         * whose three vertices carry different alphas fades across it; flat is
         * the case where they are equal, and claiming one without the other
         * would be describing an engine that special-cases something it does
         * not.
         */
        V9X_D3DPSHADECAPS_ALPHAFLATBLEND |
        V9X_D3DPSHADECAPS_ALPHAGOURAUDBLEND;
    /* Perspective whatever TEXTUREPERSPECTIVE says, as on every engine: the
     * core does not carry that state. */
    shared->d3d_global.hwCaps.dpcTriCaps.dwTextureCaps =
        V9X_D3DPTEXTURECAPS_PERSPECTIVE |
        V9X_D3DPTEXTURECAPS_POW2 | V9X_D3DPTEXTURECAPS_SQUAREONLY |
        V9X_D3DPTEXTURECAPS_ALPHA;
    shared->d3d_global.hwCaps.dpcTriCaps.dwTextureFilterCaps =
        V9X_D3DPTFILTERCAPS_NEAREST | V9X_D3DPTFILTERCAPS_LINEAR |
        V9X_D3DPTFILTERCAPS_MIPNEAREST | V9X_D3DPTFILTERCAPS_MIPLINEAR |
        V9X_D3DPTFILTERCAPS_LINEARMIPNEAREST |
        V9X_D3DPTFILTERCAPS_LINEARMIPLINEAR;
    shared->d3d_global.hwCaps.dpcTriCaps.dwTextureBlendCaps =
        V9X_D3DPTBLENDCAPS_DECAL | V9X_D3DPTBLENDCAPS_MODULATE |
        V9X_D3DPTBLENDCAPS_MODULATEALPHA;
    /*
     * WRAP as well as CLAMP since 2026-09-02. The sampler always wrapped -
     * it indexes texels through a mask - and what was missing was a coordinate
     * wide enough to leave the first repeat, which the interpolator's overflow
     * bound forbade. INDEPENDENTUV is not claimed: one context field carries
     * both axes.
     */
    shared->d3d_global.hwCaps.dpcTriCaps.dwTextureAddressCaps =
        V9X_D3DPTADDRESSCAPS_WRAP | V9X_D3DPTADDRESSCAPS_CLAMP;
    /*
     * GUID_D3DExtendedCaps, which the runtime asks for and which carries the
     * texture limits D3DDEVICEDESC_V1 has nowhere to put. These are the same
     * numbers the bind enforces, so what is published and what is accepted
     * are one statement rather than two that can drift.
     *
     * No stipple: this driver has no stippled-fill path, and zero is what a
     * device without one reports.
     */
    shared->d3d_extended_caps.dwSize =
        sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS);
    shared->d3d_extended_caps.dwMinTextureWidth = v9x_d3d_soft_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureWidth = v9x_d3d_soft_limits.texture_size_max;
    shared->d3d_extended_caps.dwMinTextureHeight = v9x_d3d_soft_limits.texture_size_min;
    shared->d3d_extended_caps.dwMaxTextureHeight = v9x_d3d_soft_limits.texture_size_max;
    shared->d3d_extended_caps.dwMinStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMaxStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMinStippleHeight = 0ul;
    shared->d3d_extended_caps.dwMaxStippleHeight = 0ul;

    /* 16 and 32 bpp targets; the depth buffer stays 16-bit at both, since
     * the rasterizer interpolates depth in 16.8 (24-bit depth on the CPU is
     * not built, docs\plans\32bpp-acceleration-and-3d.md). */
    shared->d3d_global.hwCaps.dwDeviceRenderBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;
    shared->d3d_global.hwCaps.dwDeviceZBufferBitDepth = V9X_DDBD_16;
    shared->d3d_global.dwNumVertices = 0ul;
    shared->d3d_global.dwNumClipVertices = 0ul;

    /* ARGB1555 first, ARGB4444 second, the same two the sampler classifies
     * and in the same order the ViRGE publishes them. */
    shared->texture_formats[0].dwSize = sizeof(V9X_DDSURFACEDESC);
    shared->texture_formats[0].dwFlags =
        V9X_DDSD_CAPS | V9X_DDSD_PIXELFORMAT;
    shared->texture_formats[0].ddpfPixelFormat.dwSize =
        sizeof(V9X_DDPIXELFORMAT);
    /*
     * DDPF_ALPHAPIXELS describes the surface an application must create; that
     * the sampler reads the alpha is D3DPTEXTURECAPS_ALPHA above.
     */
    shared->texture_formats[0].ddpfPixelFormat.dwFlags =
        V9X_DDPF_RGB | V9X_DDPF_ALPHAPIXELS;
    shared->texture_formats[0].ddpfPixelFormat.dwRGBBitCount = 16ul;
    shared->texture_formats[0].ddpfPixelFormat.dwRBitMask = 0x00007c00ul;
    shared->texture_formats[0].ddpfPixelFormat.dwGBitMask = 0x000003e0ul;
    shared->texture_formats[0].ddpfPixelFormat.dwBBitMask = 0x0000001ful;
    shared->texture_formats[0].ddpfPixelFormat.dwRGBAlphaBitMask =
        0x00008000ul;
    shared->texture_formats[0].ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;

    shared->texture_formats[1].dwSize = sizeof(V9X_DDSURFACEDESC);
    shared->texture_formats[1].dwFlags =
        V9X_DDSD_CAPS | V9X_DDSD_PIXELFORMAT;
    shared->texture_formats[1].ddpfPixelFormat.dwSize =
        sizeof(V9X_DDPIXELFORMAT);
    shared->texture_formats[1].ddpfPixelFormat.dwFlags =
        V9X_DDPF_RGB | V9X_DDPF_ALPHAPIXELS;
    shared->texture_formats[1].ddpfPixelFormat.dwRGBBitCount = 16ul;
    shared->texture_formats[1].ddpfPixelFormat.dwRBitMask = 0x00000f00ul;
    shared->texture_formats[1].ddpfPixelFormat.dwGBitMask = 0x000000f0ul;
    shared->texture_formats[1].ddpfPixelFormat.dwBBitMask = 0x0000000ful;
    shared->texture_formats[1].ddpfPixelFormat.dwRGBAlphaBitMask =
        0x0000f000ul;
    shared->texture_formats[1].ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;

    /*
     * RGB565, third and last, and the one entry the ViRGE's list does not
     * carry. No DDPF_ALPHAPIXELS and no alpha mask: the format has no alpha
     * bit to describe.
     *
     * It is published because it is the display's own format, so it is what an
     * application converting a bitmap for a 16-bit screen will produce, and
     * because DirectX's own diagnostic refuses a driver that offers no texture
     * format matching the display
     * (docs\issues\2026-09-02-dxdiag-fails-at-enumtextureformats.md).
     */
    shared->texture_formats[2].dwSize = sizeof(V9X_DDSURFACEDESC);
    shared->texture_formats[2].dwFlags =
        V9X_DDSD_CAPS | V9X_DDSD_PIXELFORMAT;
    shared->texture_formats[2].ddpfPixelFormat.dwSize =
        sizeof(V9X_DDPIXELFORMAT);
    shared->texture_formats[2].ddpfPixelFormat.dwFlags = V9X_DDPF_RGB;
    shared->texture_formats[2].ddpfPixelFormat.dwRGBBitCount = 16ul;
    shared->texture_formats[2].ddpfPixelFormat.dwRBitMask = 0x0000f800ul;
    shared->texture_formats[2].ddpfPixelFormat.dwGBitMask = 0x000007e0ul;
    shared->texture_formats[2].ddpfPixelFormat.dwBBitMask = 0x0000001ful;
    shared->texture_formats[2].ddpfPixelFormat.dwRGBAlphaBitMask = 0ul;
    shared->texture_formats[2].ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;

    /* ARGB8888 and XRGB8888, which the sampler reads since 2026-11-12. They
     * fill the shared block's five slots. */
    shared->texture_formats[3].dwSize = sizeof(V9X_DDSURFACEDESC);
    shared->texture_formats[3].dwFlags =
        V9X_DDSD_CAPS | V9X_DDSD_PIXELFORMAT;
    shared->texture_formats[3].ddpfPixelFormat.dwSize =
        sizeof(V9X_DDPIXELFORMAT);
    shared->texture_formats[3].ddpfPixelFormat.dwFlags =
        V9X_DDPF_RGB | V9X_DDPF_ALPHAPIXELS;
    shared->texture_formats[3].ddpfPixelFormat.dwRGBBitCount = 32ul;
    shared->texture_formats[3].ddpfPixelFormat.dwRBitMask = 0x00ff0000ul;
    shared->texture_formats[3].ddpfPixelFormat.dwGBitMask = 0x0000ff00ul;
    shared->texture_formats[3].ddpfPixelFormat.dwBBitMask = 0x000000fful;
    shared->texture_formats[3].ddpfPixelFormat.dwRGBAlphaBitMask =
        0xff000000ul;
    shared->texture_formats[3].ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;

    shared->texture_formats[4].dwSize = sizeof(V9X_DDSURFACEDESC);
    shared->texture_formats[4].dwFlags =
        V9X_DDSD_CAPS | V9X_DDSD_PIXELFORMAT;
    shared->texture_formats[4].ddpfPixelFormat.dwSize =
        sizeof(V9X_DDPIXELFORMAT);
    shared->texture_formats[4].ddpfPixelFormat.dwFlags = V9X_DDPF_RGB;
    shared->texture_formats[4].ddpfPixelFormat.dwRGBBitCount = 32ul;
    shared->texture_formats[4].ddpfPixelFormat.dwRBitMask = 0x00ff0000ul;
    shared->texture_formats[4].ddpfPixelFormat.dwGBitMask = 0x0000ff00ul;
    shared->texture_formats[4].ddpfPixelFormat.dwBBitMask = 0x000000fful;
    shared->texture_formats[4].ddpfPixelFormat.dwRGBAlphaBitMask = 0ul;
    shared->texture_formats[4].ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;

    shared->d3d_global.dwNumTextureFormats = 5ul;
    shared->d3d_global.lpTextureFormats = &shared->texture_formats[0];
}

/* RGB565 packing lives in d3d_raster.c now; the engine hands it channels. */

/*
 * A screen coordinate, in the rasterizer's 28.4 fixed point.
 *
 * v9x_float_to_long, not a C cast: the HAL links no runtime and Watcom lowers
 * the cast to __CHP. The inline fistp in ddhal_internal.h is what the ViRGE
 * path uses for the same reason, and it rounds to nearest, so a vertex on a
 * subpixel boundary lands on the same side here as it does there.
 *
 * The clamp is the rasterizer's precondition, and it is why that file can
 * refuse an out-of-range coordinate rather than wrap one. The core's clipper
 * has already cut the triangle to [0, extent] in both axes, so this is a
 * no-op on every vertex it will actually see - but "already clipped" is a
 * claim about another file, and the surface being written here is also the
 * desktop. The far edge itself is allowed: a triangle that covers the last
 * column has its vertex there. Direct3D's clamped a column short until its
 * vertices moved onto the core's pixel centres (d3d_core.c,
 * v9x_d3d_centre), when it would have lost that column.
 */
static v9x_s32 v9x_d3d_soft_coordinate(float value, DWORD extent)
{
    LONG fixed = v9x_float_to_long(value * V9X_D3D_SOFT_SUBPIXEL_SCALE);
    LONG limit = (LONG)extent << V9X_D3D_RASTER_SUBPIXEL_BITS;

    if (limit > V9X_D3D_RASTER_COORD_MAX) {
        limit = V9X_D3D_RASTER_COORD_MAX;
    }
    if (fixed < 0l) {
        fixed = 0l;
    }
    if (fixed > limit) {
        fixed = limit;
    }
    return (v9x_s32)fixed;
}

/*
 * NaN of either sign, from the bits: an all-ones exponent and a non-zero
 * mantissa. Open Watcom compiles `value >= 1.0f` as an integer compare of the
 * bit pattern and branches on its other float compares without testing PF, so
 * a NaN reads as less-than and equal at once and `value == value` is true
 * (docs\decisions\2026-09-25-nan-detection-in-the-z-conversion.md). The same
 * predicate as d3d_zfixed.c's, repeated rather than exported.
 */
#define V9X_D3D_SOFT_EXPONENT_MASK 0x7f800000ul
#define V9X_D3D_SOFT_MANTISSA_MASK 0x007ffffful

static int v9x_d3d_soft_is_nan(float value)
{
    union {
        float value;
        unsigned long bits;
    } stored;

    stored.value = value;
    if ((stored.bits & V9X_D3D_SOFT_EXPONENT_MASK) !=
            V9X_D3D_SOFT_EXPONENT_MASK) {
        return 0;
    }
    return (stored.bits & V9X_D3D_SOFT_MANTISSA_MASK) != 0ul ? 1 : 0;
}

/*
 * A vertex depth, scaled into the rasterizer's 16-bit buffer.
 *
 * sz is 0..1 and the buffer holds 0..65535, so this is a multiply and a clamp
 * - the same shape as the coordinate above and for the same reason. The
 * clamping is not defensive: sz = 1.0 is ordinary geometry, a cleared depth
 * buffer's far plane and any unprojected background quad, and it is exactly
 * the value that broke the ViRGE's 1.31 conversion by landing one past the
 * largest representable integer. Here the scale is 65535 rather than 2^31, so
 * the arithmetic has room - but the same input still has to be answered rather
 * than assumed away, and a NaN has to resolve to the far plane so that garbage
 * is occluded instead of occluding. d3d_zfixed.c is that argument at length.
 *
 * The NaN is found from its bits, before any comparison: under Open Watcom no
 * float comparison sees one
 * (docs\decisions\2026-09-25-nan-detection-in-the-z-conversion.md).
 */
static v9x_s32 v9x_d3d_soft_depth(float value)
{
    if (v9x_d3d_soft_is_nan(value)) {
        return (v9x_s32)V9X_D3D_RASTER_DEPTH_MAX;
    }
    if (value >= 1.0f) {
        return (v9x_s32)V9X_D3D_RASTER_DEPTH_MAX;
    }
    if (!(value > 0.0f)) {
        return 0l;
    }
    return (v9x_s32)v9x_float_to_long(value * V9X_D3D_SOFT_DEPTH_SCALE);
}

/*
 * A texture coordinate as the sampler's 16.16: one repeat under CLAMP, up to
 * V9X_D3D_SOFT_TEXCOORD_LIMIT under WRAP, where `value` has had its triangle's
 * whole repeats taken off, so that nothing here is below zero but a corner
 * beside a NaN. The rasterizer refuses a negative coordinate.
 *
 * NaN resolves to zero in both modes, found from its bits as the depth
 * conversion above finds it. Left to the comparisons, a negative NaN reached
 * v9x_float_to_long and came back as the integer indefinite.
 */
static v9x_s32 v9x_d3d_soft_texcoord(float value, int wrapping)
{
    if (v9x_d3d_soft_is_nan(value)) {
        return 0l;
    }
    if (!(value > 0.0f)) {
        return 0l;
    }
    if (!wrapping) {
        if (value >= 1.0f) {
            return V9X_D3D_RASTER_TEXCOORD_ONE - 1l;
        }
    } else if (value > V9X_D3D_SOFT_TEXCOORD_LIMIT) {
        value = V9X_D3D_SOFT_TEXCOORD_LIMIT;
    }
    return (v9x_s32)v9x_float_to_long(value * V9X_D3D_SOFT_TEXCOORD_SCALE);
}

/*
 * One DDHAL vertex as the rasterizer wants it.
 *
 * The colour is 0x00RRGGBB and is unpacked into separate channels because each
 * one is interpolated independently. Packing to RGB565 happens per pixel, at
 * the far end of the interpolation, not here.
 *
 * base_u and base_v are the whole repeats the triangle is moved by, the same
 * for its three vertices or the texture would shear across it; 0 under CLAMP.
 */
static void v9x_d3d_soft_vertex(const V9X_R3D_VERTEX *source,
                                const V9X_R3D_DRAW *draw,
                                int wrapping, float base_u, float base_v,
                                V9X_D3D_RASTER_VERTEX *result)
{
    result->x = v9x_d3d_soft_coordinate(source->sx, draw->target.width);
    result->y = v9x_d3d_soft_coordinate(source->sy, draw->target.height);
    result->z = v9x_d3d_soft_depth(source->sz);
    result->u = v9x_d3d_soft_texcoord(source->tu - base_u, wrapping);
    result->v = v9x_d3d_soft_texcoord(source->tv - base_v, wrapping);
    result->red = (v9x_s32)((source->color >> 16) & 0xfful);
    result->green = (v9x_s32)((source->color >> 8) & 0xfful);
    result->blue = (v9x_s32)(source->color & 0xfful);
    /* The top byte of the same DWORD. Read unconditionally, because a draw
     * with no blend ignores it, and reading it only when blending is enabled
     * would make the vertex mean two different things. */
    result->alpha = (v9x_s32)((source->color >> 24) & 0xfful);
    /* Affine until v9x_d3d_soft_perspective sets a textured triangle's. */
    result->q = V9X_D3D_RASTER_Q_ONE;
    /* The fog factor, 255 for none; read only when the draw is fogged. */
    result->fog = (v9x_s32)(source->specular >> 24);
    /* Read only when the draw adds specular. */
    result->specular_red = (v9x_s32)((source->specular >> 16) & 0xfful);
    result->specular_green = (v9x_s32)((source->specular >> 8) & 0xfful);
    result->specular_blue = (v9x_s32)(source->specular & 0xfful);
}

/*
 * An explicit draw's CPU texture (V9X_R3D_TEXTURE.levels) as the rasterizer
 * samples it. The render interface validated every level's extent and
 * readability before the call; this maps its numbers onto the
 * rasterizer's, which agree except for the format, and lets the
 * rasterizer's own validation have the last word.
 */
typedef char v9x_assert_soft_explicit_numbers[
    (V9X_R3D_ABI_COLOROP_REPLACE == V9X_D3D_RASTER_BLEND_DECAL &&
     V9X_R3D_ABI_COLOROP_MODULATE == V9X_D3D_RASTER_BLEND_MODULATE &&
     V9X_R3D_ABI_COLOROP_DECALALPHA == V9X_D3D_RASTER_BLEND_DECALALPHA &&
     V9X_R3D_ABI_COLOROP_BLEND == V9X_D3D_RASTER_BLEND_ENV &&
     V9X_R3D_ABI_ALPHAOP_FRAGMENT == V9X_D3D_RASTER_TEXALPHA_IGNORE &&
     V9X_R3D_ABI_ALPHAOP_REPLACE == V9X_D3D_RASTER_TEXALPHA_REPLACE &&
     V9X_R3D_ABI_ALPHAOP_MODULATE == V9X_D3D_RASTER_TEXALPHA_MODULATE &&
     V9X_R3D_ABI_MIP_NONE == V9X_D3D_RASTER_MIP_NONE &&
     V9X_R3D_ABI_MIP_LINEAR == V9X_D3D_RASTER_MIP_LINEAR) ? 1 : -1];

static int v9x_d3d_soft_texture_levels(const V9X_R3D_TEXTURE *source,
                                       V9X_D3D_RASTER_TEXTURE *texture,
                                       V9X_D3D_RASTER_LEVEL *mips)
{
    DWORD level;
    DWORD min = source->min_filter;

    if (source->levels == 0 || source->level_count == 0ul ||
        source->level_count > V9X_D3D_RASTER_MIPS_MAX + 1ul) {
        return 0;
    }
    texture->pixels = (void *)source->levels[0].pixels;
    texture->pitch = source->levels[0].pitch;
    texture->width = source->levels[0].width;
    texture->height = source->levels[0].height;
    if (source->format == V9X_R3D_ABI_FORMAT_ARGB1555) {
        texture->format = V9X_D3D_RASTER_TEXFMT_ARGB1555;
    } else if (source->format == V9X_R3D_ABI_FORMAT_ARGB4444) {
        texture->format = V9X_D3D_RASTER_TEXFMT_ARGB4444;
    } else {
        texture->format = V9X_D3D_RASTER_TEXFMT_RGB565;
    }
    /* The rasterizer has one texel filter; minification is where most
     * pixels of a textured scene are, so the minifying one decides it:
     * LINEAR, MIPLINEAR or LINEARMIPLINEAR. */
    texture->filter = (min == V9X_R3D_FILTER_LINEAR ||
                       min == V9X_R3D_FILTER_MIPLINEAR ||
                       min == V9X_R3D_FILTER_LINEARMIPLINEAR)
        ? V9X_D3D_RASTER_FILTER_LINEAR : V9X_D3D_RASTER_FILTER_POINT;
    texture->blend = source->color_op;
    texture->alpha = source->alpha_op;
    texture->env_red = (v9x_s32)((source->env_color >> 16) & 0xfful);
    texture->env_green = (v9x_s32)((source->env_color >> 8) & 0xfful);
    texture->env_blue = (v9x_s32)(source->env_color & 0xfful);
    texture->address = source->address == V9X_R3D_ADDRESS_CLAMP
        ? V9X_D3D_RASTER_ADDRESS_CLAMP : V9X_D3D_RASTER_ADDRESS_WRAP;
    texture->mip = source->mip;
    texture->mip_count = source->level_count - 1ul;
    for (level = 1ul; level < source->level_count; ++level) {
        mips[level - 1ul].pixels = (void *)source->levels[level].pixels;
        mips[level - 1ul].pitch = source->levels[level].pitch;
        mips[level - 1ul].width = source->levels[level].width;
        mips[level - 1ul].height = source->levels[level].height;
    }
    texture->mips = texture->mip_count != 0ul ? mips : 0;
    return v9x_d3d_raster_texture_valid(texture);
}

/*
 * Perspective for a textured triangle: q is each vertex's rhw over the
 * triangle's largest, as 1.16 (the rasterizer's V9X_D3D_RASTER_VERTEX.q),
 * never below 1. Equal rhw gives equal q and the affine path. A triangle
 * with a non-positive or non-finite rhw stays affine rather than divide by
 * it.
 */
static void v9x_d3d_soft_perspective(const V9X_R3D_VERTEX *source,
                                     V9X_D3D_RASTER_VERTEX *triangle)
{
    float largest = source[0].rhw;
    DWORD corner;

    for (corner = 1ul; corner < 3ul; ++corner) {
        if (source[corner].rhw > largest) {
            largest = source[corner].rhw;
        }
    }
    if (!(largest > 0.0f) || v9x_d3d_soft_is_nan(largest)) {
        return;
    }
    for (corner = 0ul; corner < 3ul; ++corner) {
        LONG q = 0l;

        if (source[corner].rhw > 0.0f) {
            q = v9x_float_to_long(source[corner].rhw / largest *
                                  (float)V9X_D3D_RASTER_Q_ONE);
        }
        if (q < 1l) {
            q = 1l;
        }
        if (q > V9X_D3D_RASTER_Q_ONE) {
            q = V9X_D3D_RASTER_Q_ONE;
        }
        triangle[corner].q = (v9x_s32)q;
    }
}

/*
 * Rasterize the batch, one triangle at a time.
 *
 * The render target is described once and handed down: the rasterizer takes a
 * pointer, a pitch and an extent and has no opinion about where that memory
 * is. That is deliberate - work-order step 1 of mode 2 is a measurement of
 * VRAM against system-memory write cost, and its answer has to be able to
 * change which pointer goes in here without touching any arithmetic.
 *
 * A refused triangle stops the batch, which is the contract V9X_D3D_ENGINE_OPS
 * states: non-zero when every triangle was emitted, zero on the first that was
 * not. The rasterizer refuses only what it cannot carry safely, and
 * v9x_d3d_soft_vertex has already clamped every coordinate into range, so a
 * zero here means the render target itself is not one this engine can write.
 */
static int v9x_d3d_soft_draw(const V9X_R3D_DRAW *draw,
                             const V9X_R3D_VERTEX *vertices,
                             DWORD triangle_count)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    const V9X_D3D_RASTER_DEPTH *depth_arg = 0;
    V9X_D3D_RASTER_TEXTURE texture;
    const V9X_D3D_RASTER_TEXTURE *texture_arg = 0;
    V9X_D3D_RASTER_ALPHA alpha;
    const V9X_D3D_RASTER_ALPHA *alpha_arg = 0;
    V9X_D3D_RASTER_ALPHA_TEST alpha_test;
    const V9X_D3D_RASTER_ALPHA_TEST *alpha_test_arg = 0;
    V9X_D3D_RASTER_FOG fog;
    const V9X_D3D_RASTER_FOG *fog_arg = 0;
    V9X_D3D_RASTER_LEVEL mips[V9X_D3D_RASTER_MIPS_MAX];
    V9X_D3D_RASTER_TEXTURE texture1;
    const V9X_D3D_RASTER_TEXTURE *texture1_arg = 0;
    V9X_D3D_RASTER_LEVEL mips1[V9X_D3D_RASTER_MIPS_MAX];
    int explicit_draw;
    int wrapping;
    int wrapping1 = 0;
    V9X_SOFT_ROWS_STATE sharing;
    V9X_SOFT_ROWS *rows;
    DWORD index;
#ifdef V9X_SOFT_CENSUS_BUILD
    DWORD census_started = v9x_rdtsc_low();
    DWORD census_convert = 0ul;
#endif

    if (draw == 0 || vertices == 0 || v9x_hal == 0) {
        return 0;
    }

    target.pixels = (void *)(v9x_hal->fb.linear_base + draw->target.offset);
    target.pitch = draw->target.pitch;
    target.width = draw->target.width;
    target.height = draw->target.height;
    target.format = draw->target.format;
    /* Direct3D's DX5 DDI has no scissor and no colour mask: the whole
     * target and every channel, which is what this engine drew before the
     * rasterizer carried either. */
    target.clip_left = 0ul;
    target.clip_top = 0ul;
    target.clip_right = target.width;
    target.clip_bottom = target.height;
    target.write_red = 1ul;
    target.write_green = 1ul;
    target.write_blue = 1ul;
    /* The render interface's explicit draws do carry both (r3d.h). */
    explicit_draw = draw->explicit_state != 0ul;
    if (explicit_draw) {
        target.clip_left = draw->scissor_left;
        target.clip_top = draw->scissor_top;
        target.clip_right = draw->scissor_right;
        target.clip_bottom = draw->scissor_bottom;
        target.write_red = (draw->write_mask & V9X_R3D_ABI_WRITE_RED) != 0ul;
        target.write_green =
            (draw->write_mask & V9X_R3D_ABI_WRITE_GREEN) != 0ul;
        target.write_blue = (draw->write_mask & V9X_R3D_ABI_WRITE_BLUE) != 0ul;
    }
    if (!v9x_d3d_raster_target_valid(&target)) {
        return 0;
    }
    /* The GT 630 fills and copies on the card and draws here: a clear or a
     * texture's upload still queued would land on top of this batch, or
     * after it was read. Costs nothing while nothing is queued. */
    if (v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_GF100) {
        (void)v9x_render_drain(1);
    }

    /*
     * The same three-part test the ViRGE engine's z_active makes, copied
     * deliberately rather than reduced to the render state. An application may
     * legally set ZENABLE with no Z buffer bound, and the runtime often
     * replays a whole default state block; acting on the render state alone
     * would point the depth unit at depth_offset 0, which is the visible
     * framebuffer. The DDK makes the same test - D3DRENDR.C:266.
     */
    if (v9x_d3d_state_depth_active(draw->depth_enable,
                                   draw->depth.object != 0 ? 1ul : 0ul,
                                   draw->depth.pitch) != 0ul) {
        depth.pixels = (void *)(v9x_hal->fb.linear_base +
                                draw->depth.offset);
        depth.pitch = draw->depth.pitch;
        depth.compare = draw->depth_func;
        depth.write = draw->depth_write;
        if (!v9x_d3d_raster_depth_valid(&depth, &target)) {
            return 0;
        }
        depth_arg = &depth;
    }

    /*
     * An unusable texture draws untextured rather than refusing the batch.
     *
     * The two are not the same and the difference matters: a refusal reports
     * failure for a draw the application asked for legally - the runtime
     * replays default state blocks that bind handles this engine has not
     * accepted - whereas dropping the texture draws the Gouraud colour, which
     * is what an engine with no sampler would have done and is visibly
     * untextured rather than absent.
     */
    if (draw->texture.object != 0 &&
        v9x_d3d_soft_texture_setup(draw, &texture, mips)) {
        texture_arg = &texture;
    } else if (explicit_draw && draw->texture.levels != 0) {
        /* An explicit draw's CPU texture refuses the batch when it does not
         * validate, rather than drawing untextured: the front end asked
         * for exactly this, and the render interface reports the refusal. */
        if (!v9x_d3d_soft_texture_levels(&draw->texture, &texture, mips)) {
            return 0;
        }
        texture_arg = &texture;
    }
    /* The render interface's second unit, CPU levels only (accepts). Its
     * coordinates arrive beside the vertices, two floats each. */
    if (explicit_draw && draw->texcoords1 != 0) {
        if (texture_arg == 0 ||
            !v9x_d3d_soft_texture_levels(&draw->texture1, &texture1,
                                         mips1)) {
            return 0;
        }
        texture1_arg = &texture1;
        wrapping1 = texture1.address == V9X_D3D_RASTER_ADDRESS_WRAP;
    }

    /*
     * A blend this rasterizer cannot express draws nothing, and the batch
     * still succeeds.
     *
     * It used to draw opaque, on the argument that the factor pair is render
     * state an application may set to anything and that a refusal would
     * report failure for a legal draw. The second half of that is right and
     * the first half does not follow from it: skipping the triangles is not
     * refusing the batch - the HRESULT stays zero, exactly as it does on the
     * ViRGE path, which has skipped and counted since 3DMark 99.
     *
     * Opaque is not "the wrong picture but a picture". For the multiplicative
     * pass a lightmap uses - DESTCOLOR over ZERO - the destination is what
     * the frame already drew, a correct multiply by white leaves it alone,
     * and drawing the pass opaque paints white over the scene. That is what
     * produced 3DMark 99's saw-toothed panels on the hardware path, and the
     * probe has carried a cell for it ever since: fill green, blend a white
     * triangle with DESTCOLOR/ZERO, and green is the only acceptable answer
     * whether the driver multiplied or declined. The emulated ViRGE returns
     * green and this engine returned white
     * (docs\decisions\2026-09-11-the-software-engine-drew-an-inexpressible-blend.md).
     *
     * Counted in the same two fields the ViRGE path uses, because a boot runs
     * one engine and a skipped blend is the same fact either way.
     */
    if (draw->blend_enable != 0ul && explicit_draw) {
        /* Any pair the rasterizer takes - the whole factor set. */
        alpha.src = draw->src_blend;
        alpha.dst = draw->dst_blend;
        if (!v9x_d3d_raster_alpha_valid(&alpha)) {
            return 0;
        }
        alpha_arg = &alpha;
    } else if (draw->blend_enable != 0ul) {
        if (!v9x_d3d_state_blend_pair(draw->src_blend, draw->dst_blend,
                                      &alpha.src, &alpha.dst)) {
            if (v9x_hal != 0) {
                ++v9x_hal->d3d_diagnostics.blend_skipped;
                v9x_hal->d3d_diagnostics.blend_last_pair =
                    (draw->src_blend << 16) |
                    (draw->dst_blend & 0xfffful);
            }
            return 1;
        }
        alpha_arg = &alpha;
    }

    /* Wrapping decides how the texture coordinates are converted, so it has
     * to be known before the first vertex is built - and it is a property of
     * the draw rather than of the vertex. An untextured draw takes the
     * clamping conversion, which is the cheaper one and samples nothing. */
    wrapping = texture_arg != 0 &&
               texture.address == V9X_D3D_RASTER_ADDRESS_WRAP;

    /* The alpha test, on both paths: the reference is the low byte, as on
     * every engine. */
    if (explicit_draw ? draw->alpha_test_enable != 0ul
                      : v9x_d3d_state_alpha_tests(draw->alpha_test_enable,
                                                  draw->alpha_func) != 0ul) {
        alpha_test.compare = draw->alpha_func;
        alpha_test.reference = (v9x_s32)(draw->alpha_ref & 0xfful);
        alpha_test_arg = &alpha_test;
    }
    if (draw->fog_enable != 0ul) {
        fog.red = (v9x_s32)((draw->fog_color >> 16) & 0xfful);
        fog.green = (v9x_s32)((draw->fog_color >> 8) & 0xfful);
        fog.blue = (v9x_s32)(draw->fog_color & 0xfful);
        fog_arg = &fog;
    }

    sharing.target = &target;
    sharing.depth = depth_arg;
    sharing.texture = texture_arg;
    sharing.texture1 = texture1_arg;
    sharing.alpha = alpha_arg;
    sharing.alpha_test = alpha_test_arg;
    sharing.fog = fog_arg;
    /* Direct3D's alone, and only where a vertex has some: a scene may leave
     * the state on over draws without any, which then cost nothing more. */
    sharing.specular = 0ul;
    if (!explicit_draw && draw->specular_enable != 0ul) {
        for (index = 0ul; index < triangle_count * 3ul &&
             sharing.specular == 0ul; ++index) {
            sharing.specular = vertices[index].specular & 0x00fffffful;
        }
    }
    if (explicit_draw) {
        v9x_soft_rows_hold();
    }
    rows =v9x_soft_rows_begin(&sharing, vertices, triangle_count);
    for (index = 0ul; index < triangle_count; ++index) {
        V9X_D3D_RASTER_VERTEX own[3];
        V9X_D3D_RASTER_VERTEX *triangle =
            rows != 0 ? v9x_soft_rows_next(rows) : own;
        float base_u = 0.0f;
        float base_v = 0.0f;
        float base_u1 = 0.0f;
        float base_v1 = 0.0f;
        DWORD corner;
#ifdef V9X_SOFT_CENSUS_BUILD
        DWORD census_at = v9x_rdtsc_low();
#endif

        if (wrapping) {
            const V9X_R3D_VERTEX *source = &vertices[index * 3ul];

            base_u = v9x_d3d_state_repeat_base(source[0].tu, source[1].tu,
                                               source[2].tu);
            base_v = v9x_d3d_state_repeat_base(source[0].tv, source[1].tv,
                                               source[2].tv);
        }
        /* Unit 1 wraps or clamps by its own address mode. */
        if (wrapping1) {
            const float *tex1 = &draw->texcoords1[index * 6ul];

            base_u1 = v9x_d3d_state_repeat_base(tex1[0], tex1[2], tex1[4]);
            base_v1 = v9x_d3d_state_repeat_base(tex1[1], tex1[3], tex1[5]);
        }
        for (corner = 0ul; corner < 3ul; ++corner) {
            const V9X_R3D_VERTEX *source = &vertices[index * 3ul + corner];

            v9x_d3d_soft_vertex(source, draw, wrapping, base_u, base_v,
                                &triangle[corner]);
            if (texture1_arg != 0) {
                const float *tex1 =
                    &draw->texcoords1[(index * 3ul + corner) * 2ul];

                triangle[corner].u1 = v9x_d3d_soft_texcoord(
                    tex1[0] - base_u1, wrapping1);
                triangle[corner].v1 = v9x_d3d_soft_texcoord(
                    tex1[1] - base_v1, wrapping1);
            }
        }
        /* Direct3D's too since 2026-12-30; it drew flat before, while the
         * core's clipper already cut its triangles in perspective. */
        if (texture_arg != 0) {
            v9x_d3d_soft_perspective(&vertices[index * 3ul], triangle);
        }
#ifdef V9X_SOFT_CENSUS_BUILD
        census_convert += v9x_rdtsc_low() - census_at;
#endif
        if (rows != 0) {
            /* Both refuse the same triangles, so a refusal here leaves
             * nothing of the batch to draw on either side. */
            if (!v9x_soft_rows_draw(rows)) {
                v9x_soft_rows_end(rows);
                return 0;
            }
        } else if (!v9x_d3d_raster_triangle_rows(
                       &target, depth_arg, texture_arg, texture1_arg,
                       alpha_arg, alpha_test_arg, fog_arg, sharing.specular,
                       triangle, 1ul, 0ul)) {
            return 0;
        }
    }
    if (rows != 0) {
        v9x_soft_rows_end(rows);
    }
#ifdef V9X_SOFT_CENSUS_BUILD
    v9x_d3d_soft_census_batch(draw, vertices, triangle_count,
                              v9x_rdtsc_low() - census_started,
                              census_convert);
#endif
    return 1;
}

/* Passive capability half of the software draw path. Descriptor validity is
 * the boundary validator's job; this answers only whether the state can be
 * represented without the D3D path's skip/substitute behavior. */
static int v9x_d3d_soft_accepts(const V9X_R3D_DRAW *draw)
{
    v9x_u32 src;
    v9x_u32 dst;

    if (draw == 0 ||
        (draw->target.format != V9X_R3D_FORMAT_RGB565 &&
         draw->target.format != V9X_R3D_FORMAT_XRGB1555 &&
         draw->target.format != V9X_R3D_FORMAT_XRGB8888)) {
        return 0;
    }
    /* An explicit draw is what the rasterizer implements in full - every
     * factor pair, the alpha test, fog, a scissor, a mask, CPU levels -
     * and its descriptors were validated by the render interface; the
     * rasterizer's own checks decide the rest when it draws. */
    if (draw->explicit_state != 0ul) {
        /* Two units on CPU levels only: the surface sampler reads one
         * linear level, which is not what a second unit names. */
        if (draw->texcoords1 != 0 &&
            (draw->texture.object != 0 || draw->texture.levels == 0 ||
             draw->texture1.object != 0 || draw->texture1.levels == 0)) {
            return 0;
        }
        return 1;
    }
    if (draw->blend_enable != 0ul &&
        !v9x_d3d_state_blend_pair(draw->src_blend, draw->dst_blend, &src,
                                  &dst)) {
        return 0;
    }
    if (draw->texture.object != 0) {
        if (draw->texture.op != V9X_R3D_TEXOP_DECAL &&
            draw->texture.op != V9X_R3D_TEXOP_MODULATE &&
            draw->texture.op != V9X_R3D_TEXOP_MODULATEALPHA) {
            return 0;
        }
        if (draw->texture.address != V9X_R3D_ADDRESS_WRAP &&
            draw->texture.address != V9X_R3D_ADDRESS_CLAMP) {
            return 0;
        }
    }
    return 1;
}

/*
 * Positional, and draw_triangles is null: this engine moved to the neutral
 * draw entry in Phase 1d of the OpenGL plan (2026-09-26) and reads nothing
 * from V9X_D3D_CONTEXT. The two null placement entries are the append-only
 * rule's price for reaching the slot after them.
 */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_soft = {
    &v9x_d3d_soft_limits,
    v9x_d3d_soft_texture_format,
    v9x_d3d_soft_describe_caps,
    0,
    v9x_d3d_soft_ready,
    0,
    0,
    v9x_d3d_soft_draw,
    v9x_d3d_soft_accepts
};
