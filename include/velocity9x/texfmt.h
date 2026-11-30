/*
 * Whether a video-memory texture's pixel format is one the 3D engine
 * publishes, for CanCreateSurface.
 *
 * V9XD32's T22 drew black on the Rage 128 Pro, SiS 6326, Voodoo4, Rage XL
 * and RIVA 128 (docs\issues\2026-11-17 to 2026-11-27, "draws black"): in
 * every case the 32-bit layout that drew black is one the engine does not
 * publish, and CanCreateSurface accepted it anyway, so the texture was
 * created, given a handle and sampled as nothing. Engines that draw a
 * 32-bit layout publish it. Refusing an unpublished 32-bit RGB texture
 * makes the creation fail, as DirectDraw expects of a format the driver
 * did not list, instead of drawing black.
 *
 * Only 32-bit RGB layouts are judged: a 16-bit layout an engine samples
 * without publishing (the SiS's RGB555) is left as it was, and FourCC,
 * palette and luminance formats are not this rule's. Pure arithmetic.
 */
#ifndef VELOCITY9X_TEXFMT_H
#define VELOCITY9X_TEXFMT_H

#include "velocity9x/types.h"

/* The fields of a DDPIXELFORMAT the rule reads. */
struct v9x_texfmt {
    v9x_u32 flags;      /* DDPF_* */
    v9x_u32 bits;       /* dwRGBBitCount */
    v9x_u32 red;
    v9x_u32 green;
    v9x_u32 blue;
    v9x_u32 alpha;      /* dwRGBAlphaBitMask */
};

/*
 * Non-zero when want is a 32-bit RGB layout that matches none of the
 * count published formats. Zero when count is 0 (no 3D engine has
 * published a list, so nothing is judged) or want is anything else.
 */
v9x_u32 v9x_texfmt_unpublished_32(const struct v9x_texfmt *want,
                                  const struct v9x_texfmt *published,
                                  v9x_u32 count);

/*
 * The depth cell, in bytes, an engine gives a depth surface of this pixel
 * format; 0 when the engine does not take it. DirectDraw keeps the Z
 * fields in the RGB slots: bits is the bit depth and red the stencil
 * depth. depth_bits_per_pixel is the engine's own depth width (16 for
 * every engine with depth), depth32_bits how many bits of a 32-bit cell
 * hold depth (0 for none) and stencil_bits the stencil above them (0 for
 * none).
 *
 *   - a format without DDPF_ZBUFFER, or at the engine's own width: that
 *     width's cell;
 *   - 32 bits on an engine with depth32_bits: 4;
 *   - DDPF_STENCILBUFFER: 4 only at 32 bits with exactly the engine's
 *     stencil_bits, else 0. An engine without stencil refuses it rather
 *     than drawing the depth and dropping every stencil state;
 *   - anything else: 0.
 *
 * Shared by the Direct3D context (d3d_core.c) and CanCreateSurface, which
 * refuses a stencil depth surface the engine would refuse later.
 */
v9x_u32 v9x_texfmt_depth_cell(const struct v9x_texfmt *want,
                              v9x_u32 depth_bits_per_pixel,
                              v9x_u32 depth32_bits, v9x_u32 stencil_bits);

#endif
