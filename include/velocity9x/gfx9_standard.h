/*
 * GFX9's SW_4KB_S texture layout (src\chipsets\ati\soc15\gfx9_standard.c,
 * pure): where element (x, y) of a mip level lives, for the Cezanne's DXT
 * textures.
 *
 * GFX9 samples no linear BC texture: Mesa's addrlib refuses linear for a
 * block-compressed texture (Gfx9Lib::ValidateSwModeParams, "isBc &&
 * texture") and takes the standard or display swizzles, as the Oland's
 * sampler read no linear-aligned BC (V9XSICP /ps11). SW_4KB_S (swizzle
 * mode 5) is the smallest standard mode addrlib allows with mipmaps (the
 * 256-byte modes refuse them), and it has no pipe or bank XOR, so its
 * layout does not depend on GB_ADDR_CONFIG.
 *
 * Ported from Mesa's addrlib (MIT, Copyright 2007-2026 Advanced Micro
 * Devices, Inc.): Gfx9Lib::HwlComputeThinEquation with
 * HwlComputeBlock256Equation's standard table for the bits in a block;
 * HwlComputeSurfaceInfoTiled, GetMipChainInfo and GetMipStartPos for a
 * 2D chain: the levels placed by blocks along the major axis, the small
 * ones packed into one block's mip tail at MipTailOffset256B's offsets.
 * Dimensions here are in elements: a BC texture's are its 4x4 blocks.
 * The host test checks the equation against addrlib's other route,
 * HwlComputeSurfaceAddrFromCoordTiled's micro-block offset and Morton
 * generation, and pins chains worked from the source by hand.
 */
#ifndef VELOCITY9X_GFX9_STANDARD_H
#define VELOCITY9X_GFX9_STANDARD_H

#include "velocity9x/types.h"

/* The T#'s SW_MODE for SW_4KB_S (addrtypes.h ADDR_SW_4KB_S). */
#define V9X_GFX9_SW_4KB_S               5ul
#define V9X_GFX9_STANDARD_BLOCK_BYTES   4096ul
#define V9X_GFX9_STANDARD_LEVELS_MAX    16ul

/*
 * The block's width and height in elements for 1 to 16-byte elements
 * (bytes_log2 0 to 4): 64x64, 64x32, 32x32, 32x16, 16x16. V9X_FALSE for
 * any other size.
 */
v9x_u32 v9x_gfx9_standard_block(v9x_u32 bytes_log2, v9x_u32 *width,
                                v9x_u32 *height);

/*
 * A 2D chain of `levels` levels whose level 0 is width x height elements:
 * offsets[] each level's start from the chain's base in bytes (whole
 * blocks, plus its place in the mip tail for a level there), *chain_pitch
 * the chain's pitch in elements (addrlib's mipChainPitch, which the
 * blocks of every level are counted across), *pitch_field what the T#'s
 * PITCH field holds plus one (addrlib's epitch: the chain's height when
 * it grows downward or sits in the tail, else its pitch), *slice_bytes
 * the chain's size. V9X_FALSE for a bad element size, a zero or
 * oversized dimension, or levels 0 or past V9X_GFX9_STANDARD_LEVELS_MAX.
 */
v9x_u32 v9x_gfx9_standard_chain(v9x_u32 bytes_log2, v9x_u32 width,
                                v9x_u32 height, v9x_u32 levels,
                                v9x_u32 *offsets, v9x_u32 *chain_pitch,
                                v9x_u32 *pitch_field, v9x_u32 *slice_bytes);

/*
 * The byte offset of element (x, y) of a level from that level's start
 * (v9x_gfx9_standard_chain's offsets[]), for a chain of chain_pitch
 * elements: the bits in the block by the equation, then the block's
 * index across the chain's pitch. A level in the mip tail stays inside
 * its block, its x and y below the block's sides.
 */
v9x_u32 v9x_gfx9_standard_offset(v9x_u32 bytes_log2, v9x_u32 chain_pitch,
                                 v9x_u32 x, v9x_u32 y);

#endif
