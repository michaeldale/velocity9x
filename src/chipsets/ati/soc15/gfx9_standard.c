/*
 * GFX9's SW_4KB_S layout (gfx9_standard.h).
 *
 * Pure: no memory or register access. Ported from Mesa's addrlib (MIT,
 * Copyright 2007-2026 Advanced Micro Devices, Inc.): the equation from
 * Gfx9Lib::HwlComputeThinEquation and HwlComputeBlock256Equation, the
 * chain from HwlComputeSurfaceInfoTiled, GetMipChainInfo and
 * GetMipStartPos, for a thin 2D surface in a 4 KiB standard mode without
 * XOR.
 */
#include "velocity9x/gfx9_standard.h"

/* A 4 KiB block's address bits; the 256-byte micro block's. */
#define V9X_STANDARD_BLOCK_BITS     12ul
#define V9X_STANDARD_MICRO_BITS     8ul
#define V9X_STANDARD_MAX_LOG2       4ul
/* GFX9's largest 2D surface dimension. */
#define V9X_STANDARD_MAX_DIM        16384ul
/*
 * Gfx9Lib::MipTailOffset256B, in 256-byte units, indexed by a level's
 * place in the tail plus MaxMacroBits (20) less the block's bits (12).
 */
#define V9X_STANDARD_TAIL_INDEX     8ul
static const v9x_u8 v9x_standard_tail_256b[16] = {
    0, 0, 0, 0, 0, 0, 0, 0,         /* 2048 .. 16: larger blocks only */
    8, 6, 5, 4, 3, 2, 1, 0
};

/*
 * HwlComputeBlock256Equation's standard table: the micro block's address
 * bits from bit bytes_log2 up to bit 7, each the next bit of x (0) or of
 * y (1), and the micro block's sides as log2 (Lib::Block256_2d).
 */
static const v9x_u8 v9x_standard_micro_y[5][8] = {
    { 0, 0, 0, 0, 1, 1, 1, 1 },     /* x0 x1 x2 x3 y0 y1 y2 y3 */
    { 0, 0, 0, 1, 1, 1, 0, 0 },     /* x0 x1 x2 y0 y1 y2 x3 */
    { 0, 0, 1, 1, 1, 0, 0, 0 },     /* x0 x1 y0 y1 y2 x2 */
    { 0, 1, 1, 0, 0, 0, 0, 0 },     /* x0 y0 y1 x1 x2 */
    { 1, 1, 0, 0, 0, 0, 0, 0 }      /* y0 y1 x0 x1 */
};
static const v9x_u8 v9x_standard_micro_w_log2[5] = { 4, 4, 3, 3, 2 };
static const v9x_u8 v9x_standard_micro_h_log2[5] = { 4, 3, 3, 2, 2 };

v9x_u32 v9x_gfx9_standard_block(v9x_u32 bytes_log2, v9x_u32 *width,
                                v9x_u32 *height)
{
    if (bytes_log2 > V9X_STANDARD_MAX_LOG2) {
        return V9X_FALSE;
    }
    /* Bits 8 to 11 add two of x and two of y to the micro block. */
    *width = 1ul << (v9x_standard_micro_w_log2[bytes_log2] + 2ul);
    *height = 1ul << (v9x_standard_micro_h_log2[bytes_log2] + 2ul);
    return V9X_TRUE;
}

static v9x_u32 v9x_standard_round_half(v9x_u32 value)
{
    return (value >> 1) + (value & 1ul);
}

/*
 * GetMipStartPos for a thin 2D chain in a 4 KiB block (an even block
 * size): level `level`'s block position across the chain and, for a level
 * in the tail, its byte offset in the tail's block. width and height are
 * HwlComputeSurfaceInfoTiled's pitch and height for the call, in
 * elements. V9X_FALSE when the tail would be deeper than the table.
 */
static v9x_u32 v9x_standard_start(v9x_u32 width, v9x_u32 height,
                                  v9x_u32 block_width, v9x_u32 block_height,
                                  v9x_u32 level, v9x_u32 *start_x,
                                  v9x_u32 *start_y, v9x_u32 *tail_bytes)
{
    v9x_u32 in_tail = width <= block_width / 2ul && height <= block_height;
    v9x_u32 index = level;
    v9x_u32 i;

    *start_x = 0ul;
    *start_y = 0ul;
    *tail_bytes = 0ul;
    if (!in_tail) {
        v9x_u32 across = width / block_width;
        v9x_u32 down = height / block_height;
        v9x_u32 y_major = across < down;
        v9x_u32 ending = level + 1ul;

        for (i = 1ul; i <= level; ++i) {
            /* Levels 1 and 3 go across the major axis, the rest along
             * it. */
            if ((i == 1ul || i == 3ul) ? y_major : !y_major) {
                *start_x += across;
            } else {
                *start_y += down;
            }
            if (across == 1ul && down <= 2ul) {
                ending = i;
                break;
            }
            across = v9x_standard_round_half(across);
            down = v9x_standard_round_half(down);
        }
        if (level >= ending) {
            in_tail = 1ul;
            index = level - ending;
        }
    }
    if (in_tail) {
        if (index + V9X_STANDARD_TAIL_INDEX >= 16ul) {
            return V9X_FALSE;
        }
        *tail_bytes =
            (v9x_u32)v9x_standard_tail_256b[index + V9X_STANDARD_TAIL_INDEX]
            << 8;
    }
    return V9X_TRUE;
}

v9x_u32 v9x_gfx9_standard_chain(v9x_u32 bytes_log2, v9x_u32 width,
                                v9x_u32 height, v9x_u32 levels,
                                v9x_u32 *offsets, v9x_u32 *chain_pitch,
                                v9x_u32 *pitch_field, v9x_u32 *slice_bytes)
{
    v9x_u32 block_width;
    v9x_u32 block_height;
    v9x_u32 pitch;
    v9x_u32 aligned_height;
    v9x_u32 chain_height;
    v9x_u32 start_width;
    v9x_u32 start_height;
    v9x_u32 epitch_is_height = 0ul;
    v9x_u32 level;

    if (width == 0ul || height == 0ul || width > V9X_STANDARD_MAX_DIM ||
        height > V9X_STANDARD_MAX_DIM || levels == 0ul ||
        levels > V9X_GFX9_STANDARD_LEVELS_MAX ||
        v9x_gfx9_standard_block(bytes_log2, &block_width, &block_height) ==
            V9X_FALSE) {
        return V9X_FALSE;
    }
    pitch = (width + block_width - 1ul) & ~(block_width - 1ul);
    aligned_height = (height + block_height - 1ul) & ~(block_height - 1ul);
    *chain_pitch = pitch;
    chain_height = aligned_height;
    start_width = pitch;
    start_height = aligned_height;

    if (levels > 1ul) {
        /* GetMipChainInfo's first level in the tail (half a block wide,
         * a block tall, for a thin mode): each level from the last one's
         * block-aligned sides halved. */
        v9x_u32 first_in_tail = levels;
        v9x_u32 level_width = width;
        v9x_u32 level_height = height;
        v9x_u32 ending;

        for (level = 0ul; level < levels; ++level) {
            if (level_width <= block_width / 2ul &&
                level_height <= block_height) {
                first_in_tail = level;
                break;
            }
            level_width = (level_width + block_width - 1ul) &
                          ~(block_width - 1ul);
            level_height = (level_height + block_height - 1ul) &
                           ~(block_height - 1ul);
            level_width = level_width > 1ul ? level_width >> 1 : 1ul;
            level_height = level_height > 1ul ? level_height >> 1 : 1ul;
        }
        ending = first_in_tail < levels - 1ul ? first_in_tail : levels - 1ul;
        if (ending == 0ul) {
            /* The whole chain in one block's tail. */
            epitch_is_height = 1ul;
            start_width = block_width / 2ul;
            start_height = block_height;
        } else {
            v9x_u32 across = pitch / block_width;
            v9x_u32 down = aligned_height / block_height;
            v9x_u32 level1;

            if (across < down) {
                level1 = v9x_standard_round_half(across);
                if (level1 == 1ul && ending > 2ul) {
                    ++level1;
                }
                *chain_pitch += level1 * block_width;
            } else {
                level1 = v9x_standard_round_half(down);
                if (level1 == 1ul && ending > 2ul) {
                    ++level1;
                }
                chain_height += level1 * block_height;
                epitch_is_height = 1ul;
            }
        }
    }
    for (level = 0ul; level < levels; ++level) {
        v9x_u32 start_x;
        v9x_u32 start_y;
        v9x_u32 tail_bytes;

        if (levels == 1ul) {
            offsets[0] = 0ul;
            break;
        }
        if (v9x_standard_start(start_width, start_height, block_width,
                               block_height, level, &start_x, &start_y,
                               &tail_bytes) == V9X_FALSE) {
            return V9X_FALSE;
        }
        offsets[level] = (start_y * (*chain_pitch / block_width) + start_x) *
                             V9X_GFX9_STANDARD_BLOCK_BYTES +
                         tail_bytes;
    }
    *pitch_field = epitch_is_height ? chain_height : *chain_pitch;
    *slice_bytes = *chain_pitch * chain_height << bytes_log2;
    return V9X_TRUE;
}

/*
 * The standard table up to bit 7, then from bit 8 to 11 even bits take
 * the next y bit and odd bits the next x bit; bits 12 and up the block's
 * index across the chain's pitch.
 */
v9x_u32 v9x_gfx9_standard_offset(v9x_u32 bytes_log2, v9x_u32 chain_pitch,
                                 v9x_u32 x, v9x_u32 y)
{
    v9x_u32 block_width;
    v9x_u32 block_height;
    v9x_u32 offset = 0ul;
    v9x_u32 x_index = 0ul;
    v9x_u32 y_index = 0ul;
    v9x_u32 bit;

    if (v9x_gfx9_standard_block(bytes_log2, &block_width, &block_height) ==
        V9X_FALSE) {
        return 0ul;
    }
    for (bit = bytes_log2; bit < V9X_STANDARD_MICRO_BITS; ++bit) {
        if (v9x_standard_micro_y[bytes_log2][bit - bytes_log2] != 0u) {
            offset |= ((y >> y_index++) & 1ul) << bit;
        } else {
            offset |= ((x >> x_index++) & 1ul) << bit;
        }
    }
    for (bit = V9X_STANDARD_MICRO_BITS; bit < V9X_STANDARD_BLOCK_BITS;
         ++bit) {
        if ((bit & 1ul) == 0ul) {
            offset |= ((y >> y_index++) & 1ul) << bit;
        } else {
            offset |= ((x >> x_index++) & 1ul) << bit;
        }
    }
    return offset +
           ((y / block_height) * (chain_pitch / block_width) +
            x / block_width) *
               V9X_GFX9_STANDARD_BLOCK_BYTES;
}
