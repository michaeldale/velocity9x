/*
 * GA102 Direct3D 7: shaders, tables and method words; see
 * include\velocity9x\ga102_d3d.h. Pure policy, no I/O.
 *
 * The tiled layout follows Mesa's nil_image.rs and nil_tiling.rs, the
 * tables nil_descriptor.rs, the state nvk_cmd_draw.c and the 2D class
 * nvc0_surface.c, all under the licence in ga102_3d.c:
 *
 * Copyright 2008 Ben Skeggs
 * Copyright 2022, 2023, 2024 Collabora, Ltd.
 */
#include "velocity9x/ga102_d3d.h"
#include "velocity9x/ga102_shader.h"

/* ---- Tiled surfaces. ---- */

#define V9X_GA102_D3D_TILE_BYTES     64ul
#define V9X_GA102_D3D_TILE_LINES     8ul
/* What a chain starts on in memory (nil's least image alignment). */
#define V9X_GA102_D3D_CHAIN_ALIGN    4096ul
#define V9X_GA102_D3D_TEXTURE_MAX    16384ul
/* Direct3D 9's, and as far as a volume's bytes stay in 32 bits. */
#define V9X_GA102_D3D_VOLUME_MAX     512ul

static v9x_u32 v9x_ga102_d3d_up(v9x_u32 value, v9x_u32 step)
{
    return (value + step - 1ul) & ~(step - 1ul);
}

/* The smallest block, as a power of two of tiles, that holds lines, or
 * limit. */
static v9x_u32 v9x_ga102_d3d_block(v9x_u32 lines, v9x_u32 limit)
{
    v9x_u32 block = 0ul;

    while (block < limit && (V9X_GA102_D3D_TILE_LINES << block) < lines) {
        ++block;
    }
    return block;
}

void v9x_ga102_d3d_tiled(v9x_u32 width, v9x_u32 height, v9x_u32 bytes,
                         v9x_u32 *pitch, v9x_u32 *block, v9x_u32 *total)
{
    *pitch = v9x_ga102_d3d_up(width * bytes, V9X_GA102_D3D_TILE_BYTES);
    *block = v9x_ga102_d3d_block(height, V9X_GA102_D3D_BLOCK_MAX);
    *total = *pitch * v9x_ga102_d3d_up(height, V9X_GA102_D3D_TILE_LINES <<
                                       *block);
}

/* The levels of a chain, and *end where the last one ends. */
static int v9x_ga102_d3d_levels(v9x_u32 width, v9x_u32 height, v9x_u32 levels,
                                v9x_u32 bytes, v9x_u32 edge, v9x_u32 *offsets,
                                v9x_u32 *blocks, v9x_u32 *end)
{
    v9x_u32 longest = width > height ? width : height;
    v9x_u32 level;
    v9x_u32 across;
    v9x_u32 down;
    v9x_u32 at = 0ul;

    if (width == 0ul || height == 0ul ||
        longest > V9X_GA102_D3D_TEXTURE_MAX || levels == 0ul ||
        levels > V9X_GA102_D3D_LEVELS_MAX || bytes == 0ul ||
        (edge != 1ul && edge != 4ul) || (longest >> (levels - 1ul)) == 0ul) {
        return 0;
    }
    for (level = 0ul; level < levels; ++level) {
        across = (width + edge - 1ul) / edge * bytes;
        down = (height + edge - 1ul) / edge;
        /* A smaller level's block shrinks to its height, never past level
         * 0's: nil's Tiling::clamp, and what the sampler works out. */
        blocks[level] = v9x_ga102_d3d_block(
            down, level == 0ul ? V9X_GA102_D3D_BLOCK_MAX : blocks[0]);
        offsets[level] = at;
        at += v9x_ga102_d3d_up(across, V9X_GA102_D3D_TILE_BYTES) *
              v9x_ga102_d3d_up(down, V9X_GA102_D3D_TILE_LINES <<
                               blocks[level]);
        width = width > 1ul ? width >> 1 : 1ul;
        height = height > 1ul ? height >> 1 : 1ul;
    }
    *end = at;
    return 1;
}

/* A block's bytes. */
static v9x_u32 v9x_ga102_d3d_block_bytes(v9x_u32 block)
{
    return (V9X_GA102_D3D_TILE_BYTES * V9X_GA102_D3D_TILE_LINES) << block;
}

int v9x_ga102_d3d_chain(v9x_u32 width, v9x_u32 height, v9x_u32 levels,
                        v9x_u32 bytes, v9x_u32 edge, v9x_u32 *offsets,
                        v9x_u32 *blocks, v9x_u32 *total)
{
    v9x_u32 end;
    v9x_u32 align;

    if (!v9x_ga102_d3d_levels(width, height, levels, bytes, edge, offsets,
                              blocks, &end)) {
        return 0;
    }
    align = v9x_ga102_d3d_block_bytes(blocks[0]);
    if (align < V9X_GA102_D3D_CHAIN_ALIGN) {
        align = V9X_GA102_D3D_CHAIN_ALIGN;
    }
    *total = v9x_ga102_d3d_up(end, align);
    return 1;
}

int v9x_ga102_d3d_cube(v9x_u32 side, v9x_u32 levels, v9x_u32 bytes,
                       v9x_u32 edge, v9x_u32 *offsets, v9x_u32 *blocks,
                       v9x_u32 *step)
{
    v9x_u32 end;

    if (!v9x_ga102_d3d_levels(side, side, levels, bytes, edge, offsets,
                              blocks, &end)) {
        return 0;
    }
    *step = v9x_ga102_d3d_up(end, v9x_ga102_d3d_block_bytes(blocks[0]));
    return 1;
}

int v9x_ga102_d3d_volume(v9x_u32 width, v9x_u32 height, v9x_u32 depth,
                         v9x_u32 levels, v9x_u32 bytes, v9x_u32 *offsets,
                         v9x_u32 *slices, v9x_u32 *total)
{
    v9x_u32 longest = width > height ? width : height;
    v9x_u32 level;
    v9x_u32 at = 0ul;

    if (depth > longest) {
        longest = depth;
    }
    if (width == 0ul || height == 0ul || depth == 0ul ||
        longest > V9X_GA102_D3D_VOLUME_MAX || levels == 0ul ||
        levels > V9X_GA102_D3D_LEVELS_MAX || bytes == 0ul ||
        (longest >> (levels - 1ul)) == 0ul) {
        return 0;
    }
    for (level = 0ul; level < levels; ++level) {
        offsets[level] = at;
        slices[level] = v9x_ga102_d3d_up(width * bytes,
                                         V9X_GA102_D3D_TILE_BYTES) *
                        v9x_ga102_d3d_up(height, V9X_GA102_D3D_TILE_LINES);
        at += slices[level] * depth;
        width = width > 1ul ? width >> 1 : 1ul;
        height = height > 1ul ? height >> 1 : 1ul;
        depth = depth > 1ul ? depth >> 1 : 1ul;
    }
    *total = v9x_ga102_d3d_up(at, V9X_GA102_D3D_CHAIN_ALIGN);
    return 1;
}

/* ---- The tables. The names are clc797tex.h's. ---- */

/* Component layouts. */
#define V9X_GA102_D3D_A8B8G8R8       0x08ul
#define V9X_GA102_D3D_A4B4G4R4       0x12ul
#define V9X_GA102_D3D_A1B5G5R5       0x14ul
#define V9X_GA102_D3D_B5G6R5         0x15ul
#define V9X_GA102_D3D_DXT1           0x24ul
#define V9X_GA102_D3D_DXT23          0x25ul
#define V9X_GA102_D3D_DXT45          0x26ul
#define V9X_GA102_D3D_G8R8           0x18ul
#define V9X_GA102_D3D_R16            0x1bul
#define V9X_GA102_D3D_R8             0x1dul
#define V9X_GA102_D3D_R32_G32_B32_A32 0x01ul
#define V9X_GA102_D3D_R16_G16_B16_A16 0x03ul
#define V9X_GA102_D3D_R32_G32        0x04ul
#define V9X_GA102_D3D_R16_G16        0x0cul
#define V9X_GA102_D3D_R32            0x0ful
/* All four components normalised integers, bits 18:7, or signed ones, or
 * floats. */
#define V9X_GA102_D3D_UNORM          0x00024900ul
#define V9X_GA102_D3D_SNORM          0x00012480ul
#define V9X_GA102_D3D_FLOAT          0x0007ff80ul
/* Where x, y, z and w come from, bits 30:19: R 2, G 3, B 4, A 5, one 7.
 * Direct3D's memory order is blue first. */
#define V9X_GA102_D3D_SOURCE_BGRA    0x54e00000ul
#define V9X_GA102_D3D_SOURCE_BGR1    0x74e00000ul
#define V9X_GA102_D3D_SOURCE_RGBA    0x58d00000ul
/* x and y, then zero and one: what the other engines read V8U8 as. */
#define V9X_GA102_D3D_SOURCE_RG01    0x70d00000ul
#define V9X_GA102_D3D_SOURCE_RRR1    0x74900000ul
/* Zero three times and R; and R three times and G. */
#define V9X_GA102_D3D_SOURCE_000R    0x20000000ul
#define V9X_GA102_D3D_SOURCE_RRRG    0x34900000ul
#define V9X_GA102_D3D_SOURCE_R111    0x7fd00000ul
#define V9X_GA102_D3D_SOURCE_RG11    0x7ed00000ul

#define V9X_GA102_D3D_VERSION_PITCH  0x00400000ul
#define V9X_GA102_D3D_VERSION_BLOCK  0x00600000ul
/* The three level of detail qualities high, as nil sets them. */
#define V9X_GA102_D3D_QUALITY        0x00070000ul
#define V9X_GA102_D3D_PITCH_SHIFT    5u
#define V9X_GA102_D3D_BLOCK_SHIFT    3u
#define V9X_GA102_D3D_LEVELS_SHIFT   28u
/* The border from the sampler; two-dimensional, without mipmaps or with. */
#define V9X_GA102_D3D_2D_NO_MIPMAP   0xe3800000ul
#define V9X_GA102_D3D_2D             0xe0800000ul
/* The type, bits 26:23, a cube's 3. */
#define V9X_GA102_D3D_CUBEMAP        0xe1800000ul
#define V9X_GA102_D3D_3D             0xe1000000ul
/* Slices less one, in the word of the height. */
#define V9X_GA102_D3D_DEPTH_SHIFT    16u
#define V9X_GA102_D3D_NORMALIZED     0x80000000ul
#define V9X_GA102_D3D_SPREAD         0x03000000ul
#define V9X_GA102_D3D_VIEW_LAST_SHIFT 4u
#define V9X_GA102_D3D_LINEAR_ALIGN   32ul
#define V9X_GA102_D3D_BLOCK_ALIGN    512ul

/* The floats, each as a texture and as a target (clc797.h's
 * SET_COLOR_TARGET_FORMAT). */
static const struct {
    v9x_u32 bytes;
    v9x_u32 components;
    v9x_u32 target;
} v9x_ga102_d3d_floats[] = {
    { 2ul, V9X_GA102_D3D_R16 | V9X_GA102_D3D_SOURCE_R111, 0xf2ul },
    { 4ul, V9X_GA102_D3D_R16_G16 | V9X_GA102_D3D_SOURCE_RG11, 0xdeul },
    { 8ul, V9X_GA102_D3D_R16_G16_B16_A16 | V9X_GA102_D3D_SOURCE_RGBA,
      0xcaul },
    { 4ul, V9X_GA102_D3D_R32 | V9X_GA102_D3D_SOURCE_R111, 0xe5ul },
    { 8ul, V9X_GA102_D3D_R32_G32 | V9X_GA102_D3D_SOURCE_RG11, 0xcbul },
    { 16ul, V9X_GA102_D3D_R32_G32_B32_A32 | V9X_GA102_D3D_SOURCE_RGBA,
      0xc0ul }
};

v9x_u32 v9x_ga102_d3d_texel_bytes(v9x_u32 format)
{
    if (V9X_GA102_D3D_TEX_IS_FLOAT(format)) {
        return v9x_ga102_d3d_floats[format - V9X_GA102_D3D_TEX_R16F].bytes;
    }
    switch (format) {
    case V9X_GA102_D3D_TEX_A8R8G8B8:
    case V9X_GA102_D3D_TEX_X8R8G8B8:
    case V9X_GA102_D3D_TEX_Q8W8V8U8:
        return 4ul;
    case V9X_GA102_D3D_TEX_R5G6B5:
    case V9X_GA102_D3D_TEX_A1R5G5B5:
    case V9X_GA102_D3D_TEX_A4R4G4B4:
    case V9X_GA102_D3D_TEX_V8U8:
    case V9X_GA102_D3D_TEX_L16:
    case V9X_GA102_D3D_TEX_A8L8:
        return 2ul;
    case V9X_GA102_D3D_TEX_L8:
    case V9X_GA102_D3D_TEX_A8:
        return 1ul;
    default:
        return 0ul;
    }
}

static v9x_u32 v9x_ga102_d3d_components(v9x_u32 format)
{
    if (V9X_GA102_D3D_TEX_IS_FLOAT(format)) {
        return V9X_GA102_D3D_FLOAT |
               v9x_ga102_d3d_floats[format -
                                    V9X_GA102_D3D_TEX_R16F].components;
    }
    switch (format) {
    case V9X_GA102_D3D_TEX_A8R8G8B8:
        return V9X_GA102_D3D_A8B8G8R8 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_BGRA;
    case V9X_GA102_D3D_TEX_X8R8G8B8:
        return V9X_GA102_D3D_A8B8G8R8 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_BGR1;
    case V9X_GA102_D3D_TEX_R5G6B5:
        return V9X_GA102_D3D_B5G6R5 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_BGR1;
    case V9X_GA102_D3D_TEX_A1R5G5B5:
        return V9X_GA102_D3D_A1B5G5R5 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_BGRA;
    case V9X_GA102_D3D_TEX_A4R4G4B4:
        return V9X_GA102_D3D_A4B4G4R4 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_BGRA;
    case V9X_GA102_D3D_TEX_DXT1:
        return V9X_GA102_D3D_DXT1 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_RGBA;
    case V9X_GA102_D3D_TEX_DXT3:
        return V9X_GA102_D3D_DXT23 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_RGBA;
    case V9X_GA102_D3D_TEX_DXT5:
        return V9X_GA102_D3D_DXT45 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_RGBA;
    case V9X_GA102_D3D_TEX_Q8W8V8U8:
        return V9X_GA102_D3D_A8B8G8R8 | V9X_GA102_D3D_SNORM |
               V9X_GA102_D3D_SOURCE_RGBA;
    case V9X_GA102_D3D_TEX_V8U8:
        return V9X_GA102_D3D_G8R8 | V9X_GA102_D3D_SNORM |
               V9X_GA102_D3D_SOURCE_RG01;
    case V9X_GA102_D3D_TEX_L16:
        return V9X_GA102_D3D_R16 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_RRR1;
    case V9X_GA102_D3D_TEX_L8:
        return V9X_GA102_D3D_R8 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_RRR1;
    case V9X_GA102_D3D_TEX_A8:
        return V9X_GA102_D3D_R8 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_000R;
    case V9X_GA102_D3D_TEX_A8L8:
        return V9X_GA102_D3D_G8R8 | V9X_GA102_D3D_UNORM |
               V9X_GA102_D3D_SOURCE_RRRG;
    default:
        return 0ul;
    }
}

/* S_R_G_B_CONVERSION, bit 150 of the header: before the filter, and not of
 * alpha. */
#define V9X_GA102_D3D_HEADER_SRGB    0x00400000ul

#ifndef V9X_GA102_AS_GF108
int v9x_ga102_d3d_header(v9x_u32 *header,
                         const struct v9x_ga102_d3d_texture *texture)
{
    v9x_u32 components = v9x_ga102_d3d_components(texture->format);
    v9x_u32 last = texture->levels - 1ul;
    v9x_u32 type = V9X_GA102_D3D_2D;

    if (texture->cube != 0ul) {
        type = V9X_GA102_D3D_CUBEMAP;
    } else if (texture->depth != 0ul) {
        type = V9X_GA102_D3D_3D;
    }
    if (texture->depth != 0ul &&
        (texture->tiled == 0ul || texture->cube != 0ul ||
         texture->block != 0ul ||
         texture->depth > V9X_GA102_D3D_VOLUME_MAX ||
         V9X_GA102_D3D_TEX_IS_DXT(texture->format))) {
        return 0;
    }
    if (components == 0ul || texture->width == 0ul ||
        texture->height == 0ul ||
        texture->width > V9X_GA102_D3D_TEXTURE_MAX ||
        texture->height > V9X_GA102_D3D_TEXTURE_MAX ||
        (texture->cube != 0ul &&
         (texture->tiled == 0ul || texture->width != texture->height))) {
        return 0;
    }
    header[0] = components;
    header[1] = texture->address;
    header[5] = V9X_GA102_D3D_NORMALIZED | (texture->height - 1ul);
    header[6] = V9X_GA102_D3D_SPREAD;
    if (texture->tiled == 0ul) {
        if (((texture->address | texture->pitch) &
             (V9X_GA102_D3D_LINEAR_ALIGN - 1ul)) != 0ul ||
            texture->pitch == 0ul ||
            V9X_GA102_D3D_TEX_IS_DXT(texture->format)) {
            return 0;
        }
        header[2] = V9X_GA102_D3D_VERSION_PITCH;
        header[3] = V9X_GA102_D3D_QUALITY |
                    (texture->pitch >> V9X_GA102_D3D_PITCH_SHIFT);
        header[4] = V9X_GA102_D3D_2D_NO_MIPMAP | (texture->width - 1ul) |
                    (texture->srgb != 0ul ? V9X_GA102_D3D_HEADER_SRGB :
                                            0ul);
        header[7] = 0ul;
        return 1;
    }
    if ((texture->address & (V9X_GA102_D3D_BLOCK_ALIGN - 1ul)) != 0ul ||
        texture->levels == 0ul ||
        texture->levels > V9X_GA102_D3D_LEVELS_MAX ||
        texture->block > V9X_GA102_D3D_BLOCK_MAX) {
        return 0;
    }
    header[2] = V9X_GA102_D3D_VERSION_BLOCK;
    header[3] = V9X_GA102_D3D_QUALITY |
                (texture->block << V9X_GA102_D3D_BLOCK_SHIFT) |
                (last << V9X_GA102_D3D_LEVELS_SHIFT);
    header[4] = type | (texture->width - 1ul) |
                (texture->srgb != 0ul ? V9X_GA102_D3D_HEADER_SRGB : 0ul);
    if (texture->depth != 0ul) {
        header[5] |= (texture->depth - 1ul) << V9X_GA102_D3D_DEPTH_SHIFT;
    }
    header[7] = last << V9X_GA102_D3D_VIEW_LAST_SHIFT;
    return 1;
}
#endif

/* Linear light conversion on, and two font filter bits, as ga102_3d.c. */
#define V9X_GA102_D3D_SAMPLER_BASE   0x00026000ul
#define V9X_GA102_D3D_WRAP_V_SHIFT   3u
#define V9X_GA102_D3D_WRAP_P_SHIFT   6u
/* Cube edges spanned; filters in 2:0, 5:4 and 7:6, 1 nearest, 2 linear,
 * between levels 1 none, 2 nearest, 3 linear. */
#ifdef V9X_GA102_AS_GF108
/* No such bit here (Mesa's g80_texture.xml.h): a method for all samplers. */
#define V9X_GA102_D3D_FILTER_BASE    0ul
#else
#define V9X_GA102_D3D_FILTER_BASE    0x00000200ul
#endif
#define V9X_GA102_D3D_MIN_SHIFT      4u
#define V9X_GA102_D3D_MIP_SHIFT      6u
/* The largest level of detail, 4.8 fixed point in bits 23:12. */
#define V9X_GA102_D3D_MAX_LOD_SHIFT  20u
/* Anisotropy: the ratio's code, the minifying filter 3, and the hint nvk
 * gives with it (nvk_sampler.c, "matching nouveau"). */
#define V9X_GA102_D3D_ANISO_SHIFT    20u
#define V9X_GA102_D3D_MIN_ANISO      3ul
#define V9X_GA102_D3D_TRILIN_SHIFT   26u
/* The bias, 5.8 signed fixed point in bits 24:12. */
#define V9X_GA102_D3D_BIAS_SHIFT     12u
#define V9X_GA102_D3D_BIAS_MASK      0x1ffful
#define V9X_GA102_D3D_BIAS_LEAST     0x1000ul
#define V9X_GA102_D3D_BIAS_MOST      0x0ffful

/* A float's bits as that field, rounded towards zero and held to its range;
 * 0 for what is not a number. In integers: this file uses no floats. */
static v9x_u32 v9x_ga102_d3d_bias(v9x_u32 bits)
{
    v9x_u32 exponent = (bits >> 23) & 0xfful;
    v9x_u32 fraction = bits & 0x007ffffful;
    int negative = (bits & 0x80000000ul) != 0ul;
    v9x_u32 value;

    if (exponent == 0xfful && fraction != 0ul) {
        return 0ul;
    }
    /* 16 and up, past either end; and under a 256th. */
    if (exponent >= 131ul) {
        return negative ? V9X_GA102_D3D_BIAS_LEAST : V9X_GA102_D3D_BIAS_MOST;
    }
    if (exponent < 119ul) {
        return 0ul;
    }
    /* The value times 256: 1.fraction by 2 to the exponent less 127. */
    value = (fraction | 0x00800000ul) >> (142ul - exponent);
    return negative ? (0ul - value) & V9X_GA102_D3D_BIAS_MASK : value;
}

/* nvk's codes: half the ratio, but 6 for 12 and 7 for 16. */
static v9x_u32 v9x_ga102_d3d_aniso_code(v9x_u32 ratio)
{
    if (ratio >= 16ul) {
        return 7ul;
    }
    return ratio >= 12ul ? 6ul : ratio >> 1;
}

static v9x_u32 v9x_ga102_d3d_trilin(v9x_u32 ratio)
{
    if (ratio >= 12ul || ratio < 2ul) {
        return 0ul;
    }
    return ratio >= 4ul ? 6ul : 4ul;
}

void v9x_ga102_d3d_sampler_words(v9x_u32 *words,
                                 const struct v9x_ga102_d3d_sampler *sampler)
{
    v9x_u32 minify = sampler->min_linear != 0ul ? 2ul : 1ul;
    v9x_u32 index;

    for (index = 0ul; index < V9X_GA102_TABLE_WORDS; ++index) {
        words[index] = 0ul;
    }
    if (sampler->anisotropy >= 2ul) {
        minify = V9X_GA102_D3D_MIN_ANISO;
    }
    words[0] = V9X_GA102_D3D_SAMPLER_BASE | sampler->wrap_u |
               (sampler->wrap_v << V9X_GA102_D3D_WRAP_V_SHIFT) |
               (sampler->wrap_u << V9X_GA102_D3D_WRAP_P_SHIFT) |
               (v9x_ga102_d3d_aniso_code(sampler->anisotropy) <<
                V9X_GA102_D3D_ANISO_SHIFT);
    words[1] = V9X_GA102_D3D_FILTER_BASE |
               (sampler->mag_linear != 0ul ? 2ul : 1ul) |
               (minify << V9X_GA102_D3D_MIN_SHIFT) |
               ((sampler->mip + 1ul) << V9X_GA102_D3D_MIP_SHIFT) |
               (v9x_ga102_d3d_bias(sampler->lod_bias) <<
                V9X_GA102_D3D_BIAS_SHIFT) |
               (v9x_ga102_d3d_trilin(sampler->anisotropy) <<
                V9X_GA102_D3D_TRILIN_SHIFT);
    for (index = 0ul; index < 4ul; ++index) {
        words[4ul + index] = sampler->border[index];
    }
    if (sampler->mip != V9X_GA102_D3D_MIP_NONE && sampler->levels > 1ul) {
        words[2] = (sampler->levels - 1ul) << V9X_GA102_D3D_MAX_LOD_SHIFT;
    }
}

/* ---- The programs. ---- */

#define V9X_GA102_D3D_ATTR_DIFFUSE   V9X_GA102_ATTR_GENERIC(0ul)
#define V9X_GA102_D3D_ATTR_SPECULAR  V9X_GA102_ATTR_GENERIC(1ul)
/* Both pairs: unit 0's in x and y, unit 1's in z and w. */
#define V9X_GA102_D3D_ATTR_UV        V9X_GA102_ATTR_GENERIC(2ul)
/* The varying whose reciprocal is w. */
#define V9X_GA102_D3D_ATTR_W         0x07cul
/* As ga102_3d.c's programs: two registers over those named, at least
 * four. */
#define V9X_GA102_D3D_REGS_KEPT      2ul
#define V9X_GA102_D3D_REGS_MIN       4ul

/* The pixel program's registers. The colour is where the target reads
 * it. */
#define V9X_GA102_D3D_R_COLOR        0ul
#define V9X_GA102_D3D_R_W            4ul
#define V9X_GA102_D3D_R_UV           6ul
#define V9X_GA102_D3D_R_TEXEL        12ul
#define V9X_GA102_D3D_R_SPECULAR     20ul
#define V9X_GA102_D3D_R_TEMP         24ul

#define V9X_GA102_D3D_ALPHA          3ul

#define V9X_GA102_D3D_CONST(word)    V9X_GA102_SH_C(0ul, (word) * 4ul)

v9x_u32 v9x_ga102_d3d_combine_key(const struct v9x_ga102_d3d_combine *c)
{
    v9x_u32 key = c->units | (c->specular << 2) | (c->fog << 3) |
                  (c->flat << 15);
    v9x_u32 unit;

    if (c->units != 0ul) {
        key |= c->key << 4;
    }
    for (unit = 0ul; unit < c->units; ++unit) {
        key |= (c->color[unit] | (c->alpha[unit] << 3)) << (5ul + unit * 5ul);
    }
    return key;
}

/* Beyond the last program: Mesa's nvk leaves a page after its shader heap
 * for what the instruction fetch reads ahead. */
#define V9X_GA102_D3D_STORE_SPARE    4096ul

void v9x_ga102_d3d_store_reset(struct v9x_ga102_d3d_store *store,
                               v9x_u32 limit)
{
    store->limit = limit > V9X_GA102_D3D_STORE_SPARE ?
                   limit - V9X_GA102_D3D_STORE_SPARE : 0ul;
    store->at = 0ul;
}

int v9x_ga102_d3d_store_take(struct v9x_ga102_d3d_store *store,
                             v9x_u32 words, v9x_u32 *offset)
{
    v9x_u32 bytes;

    if (words == 0ul || words > store->limit / 4ul) {
        return 0;
    }
    bytes = v9x_ga102_d3d_up(words * 4ul, V9X_GA102_PROGRAM_ALIGN);
    if (bytes > store->limit - store->at) {
        return 0;
    }
    *offset = store->at;
    store->at += bytes;
    return 1;
}

static v9x_status v9x_ga102_d3d_program_end(const struct v9x_ga102_sh *sh,
                                            struct v9x_ga102_program *program)
{
    if (sh->overflow) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    if (sh->invalid) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    program->words = V9X_GA102_SPH_WORDS + sh->count;
    program->registers = sh->registers + V9X_GA102_D3D_REGS_KEPT;
    if (program->registers < V9X_GA102_D3D_REGS_MIN) {
        program->registers = V9X_GA102_D3D_REGS_MIN;
    }
    return V9X_STATUS_OK;
}

/*
 * The screen position with 1/w in R0-R3 to clip space, in place; work is a
 * register to spare. The position is after the division by w, so the chip's
 * own division is undone here: w = 1 / rhw, and each coordinate times it.
 */
static void v9x_ga102_d3d_clip_space(struct v9x_ga102_sh *sh, v9x_u32 work)
{
    v9x_u32 axis;

    v9x_ga102_sh_mufu(sh, work, V9X_GA102_SH_MUFU_RCP, V9X_GA102_SH_R(3));
    for (axis = 0ul; axis < 2ul; ++axis) {
        v9x_ga102_sh_fmul(sh, V9X_GA102_SH_R(axis), V9X_GA102_SH_R(axis),
                          V9X_GA102_D3D_CONST(V9X_GA102_D3D_VC_SCALE +
                                              axis));
        v9x_ga102_sh_fadd(sh, V9X_GA102_SH_R(axis), V9X_GA102_SH_R(axis),
                          V9X_GA102_D3D_CONST(V9X_GA102_D3D_VC_OFFSET +
                                              axis));
    }
    for (axis = 0ul; axis < 3ul; ++axis) {
        v9x_ga102_sh_fmul(sh, V9X_GA102_SH_R(axis), V9X_GA102_SH_R(axis),
                          work);
    }
    v9x_ga102_sh_mov(sh, V9X_GA102_SH_R(3), work);
}

v9x_status v9x_ga102_d3d_vertex_program_wide(
    v9x_u32 *words, v9x_u32 max, v9x_u32 vectors,
    struct v9x_ga102_program *program)
{
    struct v9x_ga102_sh sh;
    v9x_u32 vector;

    if (vectors < 2ul || vectors > V9X_GA102_D3D_WIDE9_VECTORS) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (max < V9X_GA102_SPH_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    v9x_ga102_sph_init(words, V9X_GA102_SPH_VERTEX);
    v9x_ga102_sph_vertex_in(words, V9X_GA102_ATTR_GENERIC(0ul),
                            vectors * 4ul);
    v9x_ga102_sph_vertex_out(words, V9X_GA102_ATTR_POSITION, 4ul);
    v9x_ga102_sph_vertex_out(words, V9X_GA102_ATTR_GENERIC(0ul),
                             (vectors - 1ul) * 4ul);

    v9x_ga102_sh_init(&sh, words + V9X_GA102_SPH_WORDS,
                      max - V9X_GA102_SPH_WORDS);
    for (vector = 0ul; vector < vectors; ++vector) {
        v9x_ga102_sh_ald(&sh, V9X_GA102_SH_R(vector * 4ul),
                         V9X_GA102_ATTR_GENERIC(vector), 4ul);
    }
    v9x_ga102_d3d_clip_space(&sh, V9X_GA102_SH_R(vectors * 4ul));
    v9x_ga102_sh_ast(&sh, V9X_GA102_ATTR_POSITION, V9X_GA102_SH_R(0), 4ul);
    for (vector = 1ul; vector < vectors; ++vector) {
        v9x_ga102_sh_ast(&sh, V9X_GA102_ATTR_GENERIC(vector - 1ul),
                         V9X_GA102_SH_R(vector * 4ul), 4ul);
    }
    v9x_ga102_sh_exit(&sh);
    return v9x_ga102_d3d_program_end(&sh, program);
}

v9x_status v9x_ga102_d3d_vertex_program(v9x_u32 *words, v9x_u32 max,
                                        v9x_u32 two_units,
                                        struct v9x_ga102_program *program)
{
    struct v9x_ga102_sh sh;
    v9x_u32 pairs = two_units != 0ul ? 4ul : 2ul;

    if (max < V9X_GA102_SPH_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    v9x_ga102_sph_init(words, V9X_GA102_SPH_VERTEX);
    /* Attributes: position, diffuse, specular, then a pair each. */
    v9x_ga102_sph_vertex_in(words, V9X_GA102_ATTR_GENERIC(0ul), 12ul);
    v9x_ga102_sph_vertex_in(words, V9X_GA102_ATTR_GENERIC(3ul), 2ul);
    if (two_units != 0ul) {
        v9x_ga102_sph_vertex_in(words, V9X_GA102_ATTR_GENERIC(4ul), 2ul);
    }
    v9x_ga102_sph_vertex_out(words, V9X_GA102_ATTR_POSITION, 4ul);
    v9x_ga102_sph_vertex_out(words, V9X_GA102_D3D_ATTR_DIFFUSE, 8ul);
    v9x_ga102_sph_vertex_out(words, V9X_GA102_D3D_ATTR_UV, pairs);

    v9x_ga102_sh_init(&sh, words + V9X_GA102_SPH_WORDS,
                      max - V9X_GA102_SPH_WORDS);
    v9x_ga102_sh_ald(&sh, V9X_GA102_SH_R(0), V9X_GA102_ATTR_GENERIC(0ul),
                     4ul);
    v9x_ga102_sh_ald(&sh, V9X_GA102_SH_R(4), V9X_GA102_ATTR_GENERIC(1ul),
                     4ul);
    v9x_ga102_sh_ald(&sh, V9X_GA102_SH_R(8), V9X_GA102_ATTR_GENERIC(2ul),
                     4ul);
    v9x_ga102_sh_ald(&sh, V9X_GA102_SH_R(12), V9X_GA102_ATTR_GENERIC(3ul),
                     2ul);
    if (two_units != 0ul) {
        v9x_ga102_sh_ald(&sh, V9X_GA102_SH_R(14),
                         V9X_GA102_ATTR_GENERIC(4ul), 2ul);
    }

    v9x_ga102_d3d_clip_space(&sh, V9X_GA102_SH_R(16));

    v9x_ga102_sh_ast(&sh, V9X_GA102_ATTR_POSITION, V9X_GA102_SH_R(0), 4ul);
    v9x_ga102_sh_ast(&sh, V9X_GA102_D3D_ATTR_DIFFUSE, V9X_GA102_SH_R(4),
                     4ul);
    v9x_ga102_sh_ast(&sh, V9X_GA102_D3D_ATTR_SPECULAR, V9X_GA102_SH_R(8),
                     4ul);
    v9x_ga102_sh_ast(&sh, V9X_GA102_D3D_ATTR_UV, V9X_GA102_SH_R(12), pairs);
    v9x_ga102_sh_exit(&sh);
    return v9x_ga102_d3d_program_end(&sh, program);
}

/* count words of a varying, still over w: v9x_ga102_d3d_unproject ends it. */
static void v9x_ga102_d3d_vary(struct v9x_ga102_sh *sh, v9x_u32 *header,
                               v9x_u32 reg, v9x_u32 address, v9x_u32 count)
{
    v9x_u32 index;

    v9x_ga102_sph_pixel_in(header, address, count,
                           V9X_GA102_INTERP_PERSPECTIVE);
    for (index = 0ul; index < count; ++index) {
        v9x_ga102_sh_ipa(sh, V9X_GA102_SH_R(reg + index),
                         address + index * 4ul, V9X_GA102_SH_IPA_PASS);
    }
}

/* count words of a varying that is not interpolated, and so not over w. */
static void v9x_ga102_d3d_vary_flat(struct v9x_ga102_sh *sh, v9x_u32 *header,
                                    v9x_u32 reg, v9x_u32 address,
                                    v9x_u32 count)
{
    v9x_u32 index;

    v9x_ga102_sph_pixel_in(header, address, count, V9X_GA102_INTERP_FLAT);
    for (index = 0ul; index < count; ++index) {
        v9x_ga102_sh_ipa(sh, V9X_GA102_SH_R(reg + index),
                         address + index * 4ul, V9X_GA102_SH_IPA_FLAT);
    }
}

static void v9x_ga102_d3d_unproject(struct v9x_ga102_sh *sh, v9x_u32 reg,
                                    v9x_u32 count)
{
    v9x_u32 index;

    for (index = 0ul; index < count; ++index) {
        v9x_ga102_sh_fmul_rz(sh, V9X_GA102_SH_R(reg + index),
                             V9X_GA102_SH_R(reg + index),
                             V9X_GA102_SH_R(V9X_GA102_D3D_R_W));
    }
}

/* Discard where the largest difference between unit 0's texel and the key
 * is within the tolerance. */
static void v9x_ga102_d3d_key_kill(struct v9x_ga102_sh *sh)
{
    v9x_u32 at = V9X_GA102_D3D_R_TEMP;
    v9x_u32 index;

    for (index = 0ul; index < 3ul; ++index) {
        v9x_ga102_sh_fadd(sh, V9X_GA102_SH_R(at + index),
                          V9X_GA102_SH_R(V9X_GA102_D3D_R_TEXEL + index),
                          V9X_GA102_SH_NEG(V9X_GA102_D3D_CONST(
                              V9X_GA102_D3D_PC_KEY + index)));
    }
    v9x_ga102_sh_fmax(sh, V9X_GA102_SH_R(at),
                      V9X_GA102_SH_ABS(V9X_GA102_SH_R(at)),
                      V9X_GA102_SH_ABS(V9X_GA102_SH_R(at + 1ul)));
    v9x_ga102_sh_fmax(sh, V9X_GA102_SH_R(at), V9X_GA102_SH_R(at),
                      V9X_GA102_SH_ABS(V9X_GA102_SH_R(at + 2ul)));
    v9x_ga102_sh_fsetp(sh, 0ul, V9X_GA102_SH_CC_LE, V9X_GA102_SH_R(at),
                       V9X_GA102_D3D_CONST(V9X_GA102_D3D_PC_KEY + 3ul));
    v9x_ga102_sh_predicate(sh, 0ul);
    v9x_ga102_sh_kill(sh);
}

/* One unit's combine into the colour. The colour goes first: DECAL reads
 * the texel's alpha, and nothing reads the old colour after it. */
static void v9x_ga102_d3d_unit(struct v9x_ga102_sh *sh, v9x_u32 texel,
                               v9x_u32 color, v9x_u32 alpha)
{
    v9x_u32 index;
    v9x_u32 to;
    v9x_u32 from;

    for (index = 0ul; index < 3ul; ++index) {
        to = V9X_GA102_SH_R(V9X_GA102_D3D_R_COLOR + index);
        from = V9X_GA102_SH_R(texel + index);
        switch (color) {
        case V9X_GA102_D3D_COLOR_MODULATE:
            v9x_ga102_sh_fmul(sh, to, to, from);
            break;
        case V9X_GA102_D3D_COLOR_MODULATE2X:
            v9x_ga102_sh_fmul(sh, to, to, from);
            v9x_ga102_sh_fadd(sh, V9X_GA102_SH_SAT(to), to, to);
            break;
        case V9X_GA102_D3D_COLOR_DECAL:
            v9x_ga102_sh_fadd(sh, from, from, V9X_GA102_SH_NEG(to));
            v9x_ga102_sh_fmad(sh, to, from,
                              V9X_GA102_SH_R(texel + V9X_GA102_D3D_ALPHA),
                              to);
            break;
        case V9X_GA102_D3D_COLOR_ADD:
            v9x_ga102_sh_fadd(sh, V9X_GA102_SH_SAT(to), to, from);
            break;
        case V9X_GA102_D3D_COLOR_INPUT:
            break;
        default:
            v9x_ga102_sh_mov(sh, to, from);
            break;
        }
    }
    to = V9X_GA102_SH_R(V9X_GA102_D3D_R_COLOR + V9X_GA102_D3D_ALPHA);
    from = V9X_GA102_SH_R(texel + V9X_GA102_D3D_ALPHA);
    if (alpha == V9X_GA102_D3D_ALPHA_REPLACE) {
        v9x_ga102_sh_mov(sh, to, from);
    } else if (alpha == V9X_GA102_D3D_ALPHA_MODULATE) {
        v9x_ga102_sh_fmul(sh, to, to, from);
    }
}

v9x_status v9x_ga102_d3d_pixel_program(v9x_u32 *words, v9x_u32 max,
                                       const struct v9x_ga102_d3d_combine *c,
                                       struct v9x_ga102_program *program)
{
    struct v9x_ga102_sh sh;
    v9x_u32 specular = 0ul;
    v9x_u32 unit;
    v9x_u32 index;
    v9x_u32 to;

    if (c->units > 2ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (max < V9X_GA102_SPH_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    v9x_ga102_sph_init(words, V9X_GA102_SPH_PIXEL);
    v9x_ga102_sph_pixel_colour(words);
    v9x_ga102_sh_init(&sh, words + V9X_GA102_SPH_WORDS,
                      max - V9X_GA102_SPH_WORDS);

    /* The varyings, all together so that none waits for another. The
     * specular's alpha is the fog factor. */
    v9x_ga102_sh_ipa(&sh, V9X_GA102_SH_R(V9X_GA102_D3D_R_W),
                     V9X_GA102_D3D_ATTR_W, V9X_GA102_SH_IPA_PASS);
    v9x_ga102_sh_mufu(&sh, V9X_GA102_SH_R(V9X_GA102_D3D_R_W),
                      V9X_GA102_SH_MUFU_RCP,
                      V9X_GA102_SH_R(V9X_GA102_D3D_R_W));
    if (c->flat != 0ul) {
        v9x_ga102_d3d_vary_flat(&sh, words, V9X_GA102_D3D_R_COLOR,
                                V9X_GA102_D3D_ATTR_DIFFUSE, 4ul);
    } else {
        v9x_ga102_d3d_vary(&sh, words, V9X_GA102_D3D_R_COLOR,
                           V9X_GA102_D3D_ATTR_DIFFUSE, 4ul);
    }
    if (c->units != 0ul) {
        v9x_ga102_d3d_vary(&sh, words, V9X_GA102_D3D_R_UV,
                           V9X_GA102_D3D_ATTR_UV, c->units * 2ul);
    }
    if (c->specular != 0ul || c->fog != 0ul) {
        specular = 4ul;
        if (c->flat != 0ul) {
            v9x_ga102_d3d_vary_flat(&sh, words, V9X_GA102_D3D_R_SPECULAR,
                                    V9X_GA102_D3D_ATTR_SPECULAR,
                                    V9X_GA102_D3D_ALPHA);
            v9x_ga102_d3d_vary(&sh, words,
                               V9X_GA102_D3D_R_SPECULAR + V9X_GA102_D3D_ALPHA,
                               V9X_GA102_D3D_ATTR_SPECULAR +
                                   4ul * V9X_GA102_D3D_ALPHA, 1ul);
        } else {
            v9x_ga102_d3d_vary(&sh, words, V9X_GA102_D3D_R_SPECULAR,
                               V9X_GA102_D3D_ATTR_SPECULAR, specular);
        }
    }
    if (c->flat == 0ul) {
        v9x_ga102_d3d_unproject(&sh, V9X_GA102_D3D_R_COLOR, 4ul);
    }
    v9x_ga102_d3d_unproject(&sh, V9X_GA102_D3D_R_UV, c->units * 2ul);
    if (c->flat != 0ul && specular != 0ul) {
        v9x_ga102_d3d_unproject(
            &sh, V9X_GA102_D3D_R_SPECULAR + V9X_GA102_D3D_ALPHA, 1ul);
    } else {
        v9x_ga102_d3d_unproject(&sh, V9X_GA102_D3D_R_SPECULAR, specular);
    }

    for (unit = 0ul; unit < c->units; ++unit) {
        to = V9X_GA102_D3D_R_TEXEL + unit * 4ul;
        v9x_ga102_sh_tex(&sh, V9X_GA102_SH_R(to), V9X_GA102_SH_R(to + 2ul),
                         V9X_GA102_SH_R(V9X_GA102_D3D_R_UV + unit * 2ul),
                         V9X_GA102_SH_RZ, 0ul,
                         V9X_GA102_D3D_PC_HANDLE + unit,
                         V9X_GA102_SH_TEX_2D, V9X_GA102_SH_LOD_AUTO, 0xful,
                         1ul);
    }
    if (c->key != 0ul && c->units != 0ul) {
        v9x_ga102_sph_pixel_kill(words);
        v9x_ga102_d3d_key_kill(&sh);
    }
    for (unit = 0ul; unit < c->units; ++unit) {
        v9x_ga102_d3d_unit(&sh, V9X_GA102_D3D_R_TEXEL + unit * 4ul,
                           c->color[unit], c->alpha[unit]);
    }

    /* Specular is added, at most 1, before fog blends towards its colour:
     * Direct3D's order. */
    for (index = 0ul; index < 3ul && c->specular != 0ul; ++index) {
        to = V9X_GA102_SH_R(V9X_GA102_D3D_R_COLOR + index);
        v9x_ga102_sh_fadd(&sh, V9X_GA102_SH_SAT(to), to,
                          V9X_GA102_SH_R(V9X_GA102_D3D_R_SPECULAR + index));
    }
    for (index = 0ul; index < 3ul && c->fog != 0ul; ++index) {
        to = V9X_GA102_SH_R(V9X_GA102_D3D_R_COLOR + index);
        v9x_ga102_sh_fadd(&sh, to, to, V9X_GA102_SH_NEG(
                              V9X_GA102_D3D_CONST(V9X_GA102_D3D_PC_FOG +
                                                  index)));
        v9x_ga102_sh_fmad(&sh, to, to,
                          V9X_GA102_SH_R(V9X_GA102_D3D_R_SPECULAR +
                                         V9X_GA102_D3D_ALPHA),
                          V9X_GA102_D3D_CONST(V9X_GA102_D3D_PC_FOG + index));
    }
    v9x_ga102_sh_exit(&sh);
    return v9x_ga102_d3d_program_end(&sh, program);
}

static v9x_u32 v9x_ga102_d3d_bits(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;

    convert.value = value;
    return convert.bits;
}

void v9x_ga102_d3d_vertex_constants(v9x_u32 *words, v9x_u32 width,
                                    v9x_u32 height, float offset)
{
    double across = (double)(long)width;
    double down = (double)(long)height;

    words[V9X_GA102_D3D_VC_SCALE] = v9x_ga102_d3d_bits((float)(2.0 / across));
    words[V9X_GA102_D3D_VC_SCALE + 1ul] =
        v9x_ga102_d3d_bits((float)(2.0 / down));
    words[V9X_GA102_D3D_VC_OFFSET] =
        v9x_ga102_d3d_bits((float)(2.0 * offset / across - 1.0));
    words[V9X_GA102_D3D_VC_OFFSET + 1ul] =
        v9x_ga102_d3d_bits((float)(2.0 * offset / down - 1.0));
}

/* ---- Method words. The names are clc797.h's and cl902d.h's. ---- */

#define V9X_GA102_D3D_HEAD(method, count) \
    (0x20000000ul | ((v9x_u32)(count) << 16) | ((v9x_u32)(method) >> 2))
/* The 2D class is on subchannel 3 (v9x_ga102_push_2d_setup). */
#define V9X_GA102_D3D_HEAD_2D(method, count) \
    (V9X_GA102_D3D_HEAD(method, count) | (3ul << 13))

#define V9X_GA102_D3D_WAIT_FOR_IDLE        0x0110ul
/* The index buffer's size, its address, an index's size and the first one,
 * whose next method draws a count of them. */
#define V9X_GA102_D3D_INDEX_SIZE           0x0238ul
#define V9X_GA102_D3D_INDEX_BUFFER         0x17c8ul
#define V9X_GA102_D3D_INDEX_BYTES          0x17d8ul
#define V9X_GA102_D3D_INDEX_FIRST          0x17dcul
#ifdef V9X_GA102_AS_GF108
/* Where a stream's last byte is, not its size (cl9097.h's
 * SET_VERTEX_STREAM_LIMIT_A). */
#define V9X_GA102_D3D_STREAM_LIMIT         0x1f00ul
#else
#define V9X_GA102_D3D_STREAM_SIZE          0x0600ul
#endif
#define V9X_GA102_D3D_COLOR_TARGET         0x0800ul
#define V9X_GA102_D3D_VIEWPORT_SCALE       0x0a00ul
#define V9X_GA102_D3D_VIEWPORT_CLIP        0x0c00ul
#define V9X_GA102_D3D_CLEAR_RECT           0x0d6cul
#define V9X_GA102_D3D_VERTEX_ARRAY_START   0x0d74ul
#define V9X_GA102_D3D_VIEWPORT_Z_CLIP      0x0d7cul
#define V9X_GA102_D3D_COLOR_CLEAR_VALUE    0x0d80ul
#define V9X_GA102_D3D_Z_CLEAR_VALUE        0x0d90ul
#define V9X_GA102_D3D_STENCIL_CLEAR_VALUE  0x0da0ul
#define V9X_GA102_D3D_POLY_OFFSET          0x0dc8ul
#define V9X_GA102_D3D_SCISSOR              0x0e00ul
/* The reference, the write mask, the compare's mask. */
#define V9X_GA102_D3D_BACK_STENCIL_BYTES   0x0f54ul
#define V9X_GA102_D3D_ZETA                 0x0fe0ul
#define V9X_GA102_D3D_SURFACE_CLIP         0x0ff4ul
#define V9X_GA102_D3D_CLEAR_CONTROL        0x10f8ul
/* Whether the offset's step follows the buffer's format as Vulkan has it
 * for floats, or is a normalised integer's. */
#define V9X_GA102_D3D_DEPTH_BIAS_CONTROL   0x1110ul
#define V9X_GA102_D3D_ATTRIBUTE            0x1160ul
#define V9X_GA102_D3D_ZETA_SPARSE          0x1208ul
#define V9X_GA102_D3D_SRGB_WRITE           0x15b8ul
#define V9X_GA102_D3D_CT_SELECT            0x121cul
#define V9X_GA102_D3D_ZETA_SIZE            0x1228ul
#define V9X_GA102_D3D_BLEND_PER_TARGET     0x12e4ul
#define V9X_GA102_D3D_ALPHA_TEST           0x12ecul
#define V9X_GA102_D3D_ALPHA_REF            0x1310ul
#define V9X_GA102_D3D_BLEND_CONST          0x131cul
#define V9X_GA102_D3D_BLEND_SEPARATE       0x133cul
#define V9X_GA102_D3D_BLEND_COLOR          0x1340ul
#define V9X_GA102_D3D_BLEND_ALPHA_DEST     0x1358ul
#define V9X_GA102_D3D_BLEND_ENABLE         0x1360ul
#define V9X_GA102_D3D_STENCIL_TEST         0x1380ul
/* Smooth lines', then plain ones'. */
#define V9X_GA102_D3D_LINE_WIDTHS          0x13b0ul
/* Fail, zfail, pass, compare; the reference, its mask, the write mask. */
#define V9X_GA102_D3D_STENCIL_OPS          0x1384ul
#define V9X_GA102_D3D_ZETA_SELECT          0x1538ul
/* A bit a clip distance (clc797.h's SET_USER_CLIP_ENABLE); and whether each
 * cuts, 0, or drops a triangle whole. */
#define V9X_GA102_D3D_USER_CLIP            0x1510ul
#define V9X_GA102_D3D_USER_CLIP_OP         0x1940ul
#define V9X_GA102_D3D_SLOPE_DEPTH_BIAS     0x156cul
#define V9X_GA102_D3D_TWO_SIDED_STENCIL    0x1594ul
#define V9X_GA102_D3D_BACK_STENCIL_OPS     0x1598ul
#define V9X_GA102_D3D_DEPTH_BIAS           0x15bcul
#define V9X_GA102_D3D_END                  0x1614ul
#define V9X_GA102_D3D_BEGIN                0x1618ul
#define V9X_GA102_D3D_PROVOKING_VERTEX     0x1684ul
#define V9X_GA102_D3D_ZETA_LAYER           0x179cul
#define V9X_GA102_D3D_DEPTH_BIAS_CLAMP     0x187cul
#define V9X_GA102_D3D_CULL                 0x1918ul
#define V9X_GA102_D3D_FRONT_FACE           0x191cul
#define V9X_GA102_D3D_CULL_FACE            0x1920ul
#define V9X_GA102_D3D_CLIP_CONTROL         0x193cul
#define V9X_GA102_D3D_Z_COMPRESSION        0x19ccul
#define V9X_GA102_D3D_CLEAR_SURFACE        0x19d0ul
#define V9X_GA102_D3D_CT_WRITE             0x1a00ul
#define V9X_GA102_D3D_STREAM               0x1c00ul
#define V9X_GA102_D3D_STREAM_STRIDE        0x10ul
#define V9X_GA102_D3D_CONSTANT_BUFFER      0x2380ul
/* Buffer 0 of the vertex stage's binding group. */
#define V9X_GA102_D3D_BIND_VERTEX          0x2410ul

#define V9X_GA102_D3D_FORMAT_R5G6B5        0x000000e8ul
#define V9X_GA102_D3D_FORMAT_A8R8G8B8      0x000000cful
#define V9X_GA102_D3D_ZETA_Z16             0x00000013ul
/* Direct3D's D24S8 and D24X8: depth the low 24 bits, stencil the top byte
 * (Mesa's NIL gives it to Z24_UNORM_S8_UINT). */
#define V9X_GA102_D3D_ZETA_S8Z24           0x00000016ul
/* OpenGL's number for clockwise. With the window's origin at the top left
 * and y scaled downwards, as the setup has it, that is clockwise as seen
 * (nvk passes Vulkan's front face the same way). */
#define V9X_GA102_D3D_FRONT_CLOCKWISE      0x00000900ul
#define V9X_GA102_D3D_FACE_FRONT           0x00000404ul
#define V9X_GA102_D3D_FACE_BACK            0x00000405ul
/* Triangles cut at w = 0 only, z held to the viewport's depths, as
 * v9x_ga102_push_3d_setup leaves it. */
#define V9X_GA102_D3D_CLIP_PLAIN           0x00000018ul
/* Direct3D's, as nvk sets it: the geometry cut to the viewport's sides,
 * some way outside it, and in z just at 0 and w, or not at all. */
#define V9X_GA102_D3D_CLIP_XYZ             0x0000181dul
#define V9X_GA102_D3D_CLIP_XY              0x0000101bul
#define V9X_GA102_D3D_BLOCK_HEIGHT_SHIFT   4u
#define V9X_GA102_D3D_FLOAT_ONE            0x3f800000ul
#define V9X_GA102_D3D_STREAM_ENABLE        0x00001000ul
#define V9X_GA102_D3D_TRIANGLES            4ul
#define V9X_GA102_D3D_CLEAR_USE_RECT       0x00000010ul
/* CLEAR_SURFACE's red, green, blue and alpha of target 0. */
#define V9X_GA102_D3D_CLEAR_COLOUR         0x0000003cul
#define V9X_GA102_D3D_UV1_BYTES            8ul
#define V9X_GA102_D3D_SIDE_MAX             16384ul
#define V9X_GA102_D3D_VC_BYTES             16ul
#define V9X_GA102_D3D_PC_BYTES             (V9X_GA102_D3D_PC_WORDS * 4ul)

/* Vertex attributes: stream in 4:0, offset in 20:7, widths in 26:21 (four,
 * two 32-bit; four 8-bit), type in 29:27 (float 7, normalised 2), red and
 * blue exchanged by 31, which makes 8:8:8:8 a D3DCOLOR (nvk's
 * B8G8R8A8_UNORM). */
#define V9X_GA102_D3D_ATTR_FLOAT4          0x38200000ul
#define V9X_GA102_D3D_ATTR_FLOAT2          0x38800000ul
#define V9X_GA102_D3D_ATTR_COLOR           0x91400000ul
#define V9X_GA102_D3D_ATTR_OFFSET(bytes)   ((v9x_u32)(bytes) << 7)
#define V9X_GA102_D3D_ATTR_OFFSET_MAX      0x3ffful
#define V9X_GA102_D3D_STRIDE_MAX           0xffful
/* No stream: the default value. */
#define V9X_GA102_D3D_ATTR_INACTIVE        0x00000040ul

static void v9x_ga102_d3d_word(struct v9x_ga102_push *push, v9x_u32 word)
{
    if (push->count >= push->max) {
        push->overflow = 1ul;
        return;
    }
    push->words[push->count] = word;
    ++push->count;
}

static void v9x_ga102_d3d_set(struct v9x_ga102_push *push, v9x_u32 method,
                              v9x_u32 value)
{
    v9x_ga102_d3d_word(push, V9X_GA102_D3D_HEAD(method, 1ul));
    v9x_ga102_d3d_word(push, value);
}

static void v9x_ga102_d3d_run(struct v9x_ga102_push *push, v9x_u32 header,
                              const v9x_u32 *words, v9x_u32 count)
{
    v9x_u32 index;

    v9x_ga102_d3d_word(push, header | (count << 16));
    for (index = 0ul; index < count; ++index) {
        v9x_ga102_d3d_word(push, words[index]);
    }
}

/* A tiled surface the 3D class draws in: whole tiles across, blocks 16 (or,
 * for a short one, fewer: v9x_ga102_d3d_tiled) tiles tall and on the largest
 * block's boundary, as every one measured was. */
static int v9x_ga102_d3d_drawable(const struct v9x_ga102_d3d_surface *surface,
                                  v9x_u32 bytes)
{
    return surface->tiled != 0ul &&
           surface->block <= V9X_GA102_D3D_BLOCK_MAX &&
           surface->width != 0ul && surface->height != 0ul &&
           surface->width <= V9X_GA102_D3D_SIDE_MAX &&
           surface->height <= V9X_GA102_D3D_SIDE_MAX &&
           surface->pitch >= surface->width * bytes &&
           (surface->pitch & (V9X_GA102_D3D_TILE_BYTES - 1ul)) == 0ul &&
           (surface->address & 0x1ffful) == 0ul;
}

/* One layer of it, in words. */
static v9x_u32 v9x_ga102_d3d_layer(const struct v9x_ga102_d3d_surface *surface)
{
    return surface->pitch / 4ul *
           v9x_ga102_d3d_up(surface->height, V9X_GA102_D3D_TILE_LINES <<
                            surface->block);
}

static void v9x_ga102_d3d_push_zeta(struct v9x_ga102_push *push,
                                    const struct v9x_ga102_d3d_surface *zeta,
                                    v9x_u32 bytes)
{
    v9x_u32 run[5];

    run[0] = 0ul;
    run[1] = zeta->address;
    run[2] = bytes == 2ul ? V9X_GA102_D3D_ZETA_Z16 :
                            V9X_GA102_D3D_ZETA_S8Z24;
    run[3] = zeta->block << V9X_GA102_D3D_BLOCK_HEIGHT_SHIFT;
    run[4] = v9x_ga102_d3d_layer(zeta);
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_ZETA, 0ul), run,
                      5ul);
    run[0] = zeta->pitch / bytes;
    run[1] = zeta->height;
    run[2] = 1ul;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_ZETA_SIZE, 0ul),
                      run, 3ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_ZETA_LAYER, 0ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_Z_COMPRESSION, 0ul);
#ifndef V9X_GA102_AS_GF108
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_ZETA_SPARSE, 0ul);
#endif
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_ZETA_SELECT, 1ul);
}

/* A8RL8GL8BL8: A8R8G8B8 with the three as sRGB. */
#define V9X_GA102_D3D_FORMAT_SRGB    0xd0ul

/* The class's number for a target of format, 0 for one it is not given. */
static v9x_u32 v9x_ga102_d3d_target_code(v9x_u32 format)
{
    if (V9X_GA102_D3D_TEX_IS_FLOAT(format)) {
        return v9x_ga102_d3d_floats[format - V9X_GA102_D3D_TEX_R16F].target;
    }
    if (format == V9X_GA102_D3D_TEX_R5G6B5) {
        return V9X_GA102_D3D_FORMAT_R5G6B5;
    }
    return format == V9X_GA102_D3D_TEX_A8R8G8B8 ?
           V9X_GA102_D3D_FORMAT_A8R8G8B8 : 0ul;
}

/* The one colour target, and the surface clip its size. */
static void v9x_ga102_d3d_push_colour(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_surface *target,
    v9x_u32 format, v9x_u32 srgb)
{
    v9x_u32 run[9];

    run[0] = target->width << 16;
    run[1] = target->height << 16;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_SURFACE_CLIP,
                                               0ul), run, 2ul);
    /* The width of a tiled target is its pitch in pixels. */
    run[0] = 0ul;
    run[1] = target->address;
    run[2] = target->pitch / v9x_ga102_d3d_texel_bytes(format);
    run[3] = target->height;
    run[4] = srgb != 0ul ? V9X_GA102_D3D_FORMAT_SRGB :
                           v9x_ga102_d3d_target_code(format);
    run[5] = target->block << V9X_GA102_D3D_BLOCK_HEIGHT_SHIFT;
    run[6] = 1ul;
    run[7] = v9x_ga102_d3d_layer(target);
    run[8] = 0ul;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_COLOR_TARGET,
                                               0ul), run, 9ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CT_SELECT, 1ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_SRGB_WRITE,
                      srgb != 0ul ? 1ul : 0ul);
}

static void v9x_ga102_d3d_push_target(struct v9x_ga102_push *push,
                                      const struct v9x_ga102_d3d_state *state)
{
    const struct v9x_ga102_d3d_surface *target = &state->target;
    v9x_u32 run[6];

    v9x_ga102_d3d_push_colour(push, target, state->target_format,
                              state->target_srgb);
    /* Clip space to pixels: scale by half the size, then add it. */
    run[0] = v9x_ga102_d3d_bits((float)(long)target->width * 0.5f);
    run[1] = v9x_ga102_d3d_bits((float)(long)target->height * 0.5f);
    run[2] = V9X_GA102_D3D_FLOAT_ONE;
    run[3] = run[0];
    run[4] = run[1];
    run[5] = 0ul;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_VIEWPORT_SCALE,
                                               0ul), run, 6ul);
    run[0] = target->width << 16;
    run[1] = target->height << 16;
    run[2] = 0ul;
    run[3] = V9X_GA102_D3D_FLOAT_ONE;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_VIEWPORT_CLIP,
                                               0ul), run, 4ul);
    run[0] = 1ul;
    run[1] = (state->scissor.x1 << 16) | state->scissor.x0;
    run[2] = (state->scissor.y1 << 16) | state->scissor.y0;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_SCISSOR, 0ul),
                      run, 3ul);
}

static void v9x_ga102_d3d_push_stencil(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_stencil *stencil)
{
    v9x_u32 run[7];

    /* Direct3D's front is clockwise, for a pixel shader's vFace as well as
     * for a two-sided stencil. */
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_FRONT_FACE,
                      V9X_GA102_D3D_FRONT_CLOCKWISE);
    if (stencil->enable == 0ul) {
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_STENCIL_TEST, 0ul);
        return;
    }
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_STENCIL_TEST, 1ul);
    run[0] = stencil->front.fail;
    run[1] = stencil->front.zfail;
    run[2] = stencil->front.pass;
    run[3] = stencil->front.func;
    run[4] = stencil->ref;
    run[5] = stencil->mask;
    run[6] = stencil->write_mask;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_STENCIL_OPS,
                                               0ul), run, 7ul);
    if (stencil->two_sided == 0ul) {
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_TWO_SIDED_STENCIL, 0ul);
        return;
    }
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_TWO_SIDED_STENCIL, 1ul);
    run[0] = stencil->back.fail;
    run[1] = stencil->back.zfail;
    run[2] = stencil->back.pass;
    run[3] = stencil->back.func;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_BACK_STENCIL_OPS,
                                               0ul), run, 4ul);
    run[0] = stencil->ref;
    run[1] = stencil->write_mask;
    run[2] = stencil->mask;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(
                                V9X_GA102_D3D_BACK_STENCIL_BYTES, 0ul), run,
                      3ul);
}

static void v9x_ga102_d3d_push_tests(struct v9x_ga102_push *push,
                                     const struct v9x_ga102_d3d_state *state)
{
    v9x_u32 run[6];

    if (state->has_zeta != 0ul) {
        v9x_ga102_d3d_push_zeta(push, &state->zeta, state->zeta_bytes);
        (void)v9x_ga102_push_depth_state(push, state->depth_func,
                                         state->depth_write);
    } else {
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_ZETA_SELECT, 0ul);
        (void)v9x_ga102_push_depth_state(push, V9X_GA102_DEPTH_OFF, 0ul);
    }
    v9x_ga102_d3d_push_stencil(push, &state->stencil);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_POLY_OFFSET,
                      state->depth_offset != 0ul ? 1ul : 0ul);
    if (state->depth_offset != 0ul) {
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_DEPTH_BIAS_CONTROL, 0ul);
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_DEPTH_BIAS,
                          state->depth_units);
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_SLOPE_DEPTH_BIAS,
                          state->depth_slope);
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_DEPTH_BIAS_CLAMP, 0ul);
    }

    v9x_ga102_d3d_set(push, V9X_GA102_D3D_ALPHA_TEST,
                      state->alpha_test != 0ul ? 1ul : 0ul);
    if (state->alpha_test != 0ul) {
        run[0] = state->alpha_ref;
        run[1] = state->alpha_func;
        v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_ALPHA_REF,
                                                   0ul), run, 2ul);
    }

    v9x_ga102_d3d_set(push, V9X_GA102_D3D_BLEND_PER_TARGET, 0ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_BLEND_SEPARATE, 0ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_BLEND_ENABLE,
                      state->blend != 0ul ? 1ul : 0ul);
    if (state->blend != 0ul) {
        v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_BLEND_CONST,
                                                   0ul), state->blend_color,
                          4ul);
        /* Colour, then alpha the same, as Direct3D has one pair. */
        run[0] = state->blend_op;
        run[1] = state->blend_src;
        run[2] = state->blend_dst;
        run[3] = state->blend_op;
        run[4] = state->blend_src;
        v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_BLEND_COLOR,
                                                   0ul), run, 5ul);
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_BLEND_ALPHA_DEST,
                          state->blend_dst);
    }
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CT_WRITE, state->color_mask);
}

static void v9x_ga102_d3d_push_stream(struct v9x_ga102_push *push,
                                      v9x_u32 stream, v9x_u32 address,
                                      v9x_u32 stride, v9x_u32 count)
{
    v9x_u32 run[3];

    run[0] = V9X_GA102_D3D_STREAM_ENABLE | stride;
    run[1] = 0ul;
    run[2] = address;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(
                                V9X_GA102_D3D_STREAM +
                                stream * V9X_GA102_D3D_STREAM_STRIDE, 0ul),
                      run, 3ul);
    run[0] = 0ul;
#ifdef V9X_GA102_AS_GF108
    run[1] = address + count * stride - 1ul;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_STREAM_LIMIT +
                                               stream * 8ul, 0ul), run, 2ul);
#else
    run[1] = count * stride;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_STREAM_SIZE +
                                               stream * 8ul, 0ul), run, 2ul);
#endif
}

/*
 * The attributes and their streams, all twelve each time: one a shader's
 * draw used is off again for the next draw. r3d.h's vertex is x y z rhw,
 * diffuse, specular, u v, with a second pair in a stream of its own; its
 * wide ones are vectors.
 */
static void v9x_ga102_d3d_push_vertices(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_parts *parts,
    v9x_u32 two_units)
{
    v9x_u32 run[V9X_GA102_D3D_WIDE9_VECTORS];
    v9x_u32 index;

    for (index = 0ul; index < V9X_GA102_D3D_WIDE9_VECTORS; ++index) {
        run[index] = V9X_GA102_D3D_ATTR_FLOAT4 |
                     (index < parts->wide ?
                      V9X_GA102_D3D_ATTR_OFFSET(index * 16ul) :
                      V9X_GA102_D3D_ATTR_INACTIVE);
    }
    if (parts->wide == 0ul) {
        run[0] = V9X_GA102_D3D_ATTR_FLOAT4;
        run[1] = V9X_GA102_D3D_ATTR_COLOR | V9X_GA102_D3D_ATTR_OFFSET(16ul);
        run[2] = V9X_GA102_D3D_ATTR_COLOR | V9X_GA102_D3D_ATTR_OFFSET(20ul);
        run[3] = V9X_GA102_D3D_ATTR_FLOAT2 | V9X_GA102_D3D_ATTR_OFFSET(24ul);
        if (two_units != 0ul) {
            run[4] = V9X_GA102_D3D_ATTR_FLOAT2 | 1ul;
        }
    }
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_ATTRIBUTE, 0ul),
                      run, V9X_GA102_D3D_WIDE9_VECTORS);
    v9x_ga102_d3d_push_stream(push, 0ul, parts->vertices,
                              parts->wide != 0ul ? parts->wide * 16ul :
                                                   V9X_GA102_VERTEX_BYTES,
                              parts->count);
    if (two_units != 0ul) {
        v9x_ga102_d3d_push_stream(push, 1ul, parts->coordinates,
                                  V9X_GA102_D3D_UV1_BYTES, parts->count);
    } else {
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_STREAM +
                                V9X_GA102_D3D_STREAM_STRIDE, 0ul);
    }
}

/* What both kinds of draw have before their vertices: the target and tests,
 * the programs with their constants, and the pixel program's tables. */
static v9x_status v9x_ga102_d3d_push_state(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_state *state,
    const struct v9x_ga102_d3d_parts *parts, v9x_u32 vertex_bytes,
    v9x_u32 pixel_bytes, v9x_u32 tables,
    const struct v9x_ga102_program *vertex,
    const struct v9x_ga102_program *pixel)
{
    v9x_u32 run[3];
    v9x_status status;

    if ((parts->vertex_constants & 0xfful) != 0ul ||
        v9x_ga102_d3d_target_code(state->target_format) == 0ul ||
        !v9x_ga102_d3d_drawable(
            &state->target,
            v9x_ga102_d3d_texel_bytes(state->target_format)) ||
        (state->has_zeta != 0ul &&
         ((state->zeta_bytes != 2ul && state->zeta_bytes != 4ul) ||
          !v9x_ga102_d3d_drawable(&state->zeta, state->zeta_bytes) ||
          state->zeta.width < state->scissor.x1 ||
          state->zeta.height < state->scissor.y1)) ||
        (state->stencil.enable != 0ul &&
         (state->has_zeta == 0ul || state->zeta_bytes != 4ul)) ||
        state->scissor.x0 >= state->scissor.x1 ||
        state->scissor.y0 >= state->scissor.y1 ||
        state->scissor.x1 > state->target.width ||
        state->scissor.y1 > state->target.height) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_ga102_d3d_push_target(push, state);
    v9x_ga102_d3d_push_tests(push, state);

    status = v9x_ga102_push_programs(push, parts->vertex_program, vertex,
                                     parts->pixel_program, pixel);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    run[0] = V9X_GA102_CONSTANT_SIZE(vertex_bytes);
    run[1] = 0ul;
    run[2] = parts->vertex_constants;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_CONSTANT_BUFFER,
                                               0ul), run, 3ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_BIND_VERTEX, 1ul);
    status = v9x_ga102_push_constants(push, parts->pixel_constants,
                                      pixel_bytes);
    if (status == V9X_STATUS_OK && tables != 0ul) {
        status = v9x_ga102_push_textures(push, parts->headers,
                                         parts->samplers, tables);
    }
    return status;
}

v9x_status v9x_ga102_d3d_push_draw(struct v9x_ga102_push *push,
                                   const struct v9x_ga102_d3d_state *state,
                                   const struct v9x_ga102_d3d_parts *parts,
                                   const struct v9x_ga102_program *vertex,
                                   const struct v9x_ga102_program *pixel)
{
    v9x_u32 run[2];
    v9x_status status;

    if (parts->count == 0ul || parts->count % 3ul != 0ul ||
        parts->wide > V9X_GA102_D3D_WIDE9_VECTORS ||
        (parts->vertices & 3ul) != 0ul ||
        (parts->coordinates & 3ul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    status = v9x_ga102_d3d_push_state(
        push, state, parts, V9X_GA102_D3D_VC_BYTES,
        parts->wide != 0ul ? parts->constant_bytes : V9X_GA102_D3D_PC_BYTES,
        parts->wide != 0ul ? parts->tables : state->combine.units, vertex,
        pixel);
    if (status != V9X_STATUS_OK) {
        return status;
    }

    v9x_ga102_d3d_push_vertices(
        push, parts,
        parts->wide == 0ul && state->combine.units == 2ul ? 1ul : 0ul);

    v9x_ga102_d3d_set(push, V9X_GA102_D3D_BEGIN, V9X_GA102_D3D_TRIANGLES);
    run[0] = 0ul;
    run[1] = parts->count;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(
                                V9X_GA102_D3D_VERTEX_ARRAY_START, 0ul), run,
                      2ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_END, 0ul);
    return push->overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY :
                                   V9X_STATUS_OK;
}

/* ---- A draw whose vertices the chip fetches. ---- */

int v9x_ga102_d3d_attribute(v9x_u32 type, v9x_u32 stream, v9x_u32 offset,
                            v9x_u32 *word)
{
    /* Widths and numerical type, SET_VERTEX_ATTRIBUTE_A's, in D3DDECLTYPE's
     * order. D3DCOLOR has blue first. */
    static const v9x_u32 types[] = {
        0x3a400000ul,                   /* FLOAT1 to 4 */
        0x38800000ul, 0x38400000ul, 0x38200000ul,
        V9X_GA102_D3D_ATTR_COLOR,       /* D3DCOLOR */
        0x29400000ul,                   /* UBYTE4, whole numbers */
        0x31e00000ul, 0x30600000ul,     /* SHORT2 and 4 */
        0x11400000ul,                   /* UBYTE4N */
        0x09e00000ul, 0x08600000ul,     /* SHORT2N and 4N */
        0x11e00000ul, 0x10600000ul,     /* USHORT2N and 4N */
        0x2e000000ul, 0x0e000000ul,     /* UDEC3, DEC3N */
        0x39e00000ul, 0x38600000ul      /* FLOAT16_2 and _4 */
    };

    if (type >= sizeof(types) / sizeof(types[0]) ||
        stream >= V9X_GA102_D3D_FETCHES ||
        offset > V9X_GA102_D3D_ATTR_OFFSET_MAX) {
        return 0;
    }
    *word = types[type] | stream | V9X_GA102_D3D_ATTR_OFFSET(offset);
    return 1;
}

static int v9x_ga102_d3d_fetchable(const struct v9x_ga102_d3d_fetch *fetch)
{
    v9x_u32 index;

    for (index = 0ul; index < V9X_GA102_D3D_FETCHES; ++index) {
        if ((fetch->streams & (1ul << index)) != 0ul &&
            ((fetch->stream[index].address & 3ul) != 0ul ||
             fetch->stream[index].stride > V9X_GA102_D3D_STRIDE_MAX ||
             fetch->stream[index].bytes == 0ul)) {
            return 0;
        }
    }
    return fetch->count != 0ul && (fetch->index_address & 1ul) == 0ul &&
           fetch->rect.x0 < fetch->rect.x1 &&
           fetch->rect.y0 < fetch->rect.y1 &&
           fetch->rect.x1 <= V9X_GA102_D3D_SIDE_MAX &&
           fetch->rect.y1 <= V9X_GA102_D3D_SIDE_MAX;
}

/* The viewport, over the whole target's, and what becomes of the triangles
 * at its edges. */
static void v9x_ga102_d3d_push_viewport(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_fetch *fetch)
{
    v9x_u32 run[4];

    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_VIEWPORT_SCALE,
                                               0ul), fetch->viewport, 6ul);
    run[0] = ((fetch->rect.x1 - fetch->rect.x0) << 16) | fetch->rect.x0;
    run[1] = ((fetch->rect.y1 - fetch->rect.y0) << 16) | fetch->rect.y0;
    run[2] = fetch->z_min;
    run[3] = fetch->z_max;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_VIEWPORT_CLIP,
                                               0ul), run, 4ul);
    /* Direct3D's clip space: z from 0 to w. */
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_VIEWPORT_Z_CLIP, 1ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CLIP_CONTROL,
                      fetch->z_clip != 0ul ? V9X_GA102_D3D_CLIP_XYZ :
                                             V9X_GA102_D3D_CLIP_XY);
    if (fetch->cull == V9X_GA102_D3D_CULL_CW ||
        fetch->cull == V9X_GA102_D3D_CULL_CCW) {
        /* The front is the clockwise one (v9x_ga102_d3d_push_stencil). */
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_CULL_FACE,
                          fetch->cull == V9X_GA102_D3D_CULL_CW ?
                              V9X_GA102_D3D_FACE_FRONT :
                              V9X_GA102_D3D_FACE_BACK);
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_CULL, 1ul);
    } else {
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_CULL, 0ul);
    }
    if (fetch->planes != 0ul) {
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_USER_CLIP_OP, 0ul);
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_USER_CLIP,
                          (1ul << fetch->planes) - 1ul);
    }
    /* The first corner's flat colours, a fan's being its middle one. */
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_PROVOKING_VERTEX, 0ul);
    run[0] = V9X_GA102_D3D_FLOAT_ONE;
    run[1] = V9X_GA102_D3D_FLOAT_ONE;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_LINE_WIDTHS,
                                               0ul), run, 2ul);
}

/* The attributes and streams, stream 1 off when it is not one: another kind
 * of draw may have left it on. */
static void v9x_ga102_d3d_push_fetch(struct v9x_ga102_push *push,
                                     const struct v9x_ga102_d3d_fetch *fetch)
{
    v9x_u32 run[3];
    v9x_u32 index;

    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_ATTRIBUTE, 0ul),
                      fetch->attribute, V9X_GA102_D3D_FETCHES);
    for (index = 0ul; index < V9X_GA102_D3D_FETCHES; ++index) {
        if ((fetch->streams & (1ul << index)) == 0ul) {
            if (index == 1ul) {
                v9x_ga102_d3d_set(push, V9X_GA102_D3D_STREAM +
                                        V9X_GA102_D3D_STREAM_STRIDE, 0ul);
            }
            continue;
        }
        run[0] = V9X_GA102_D3D_STREAM_ENABLE | fetch->stream[index].stride;
        run[1] = 0ul;
        run[2] = fetch->stream[index].address;
        v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(
                                    V9X_GA102_D3D_STREAM +
                                    index * V9X_GA102_D3D_STREAM_STRIDE,
                                    0ul), run, 3ul);
        run[0] = 0ul;
#ifdef V9X_GA102_AS_GF108
        run[1] = fetch->stream[index].address + fetch->stream[index].bytes -
                 1ul;
        v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_STREAM_LIMIT +
                                                   index * 8ul, 0ul), run,
                          2ul);
#else
        run[1] = fetch->stream[index].bytes;
        v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_STREAM_SIZE +
                                                   index * 8ul, 0ul), run,
                          2ul);
#endif
    }
}

/* What the other kinds of draw do not set themselves, as they rely on. */
static void v9x_ga102_d3d_push_unfetch(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_fetch *fetch)
{
    v9x_u32 index;

    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CLIP_CONTROL,
                      V9X_GA102_D3D_CLIP_PLAIN);
    if (fetch->planes != 0ul) {
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_USER_CLIP, 0ul);
    }
    if (fetch->cull == V9X_GA102_D3D_CULL_CW ||
        fetch->cull == V9X_GA102_D3D_CULL_CCW) {
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_CULL, 0ul);
    }
    for (index = V9X_GA102_D3D_WIDE9_VECTORS; index < V9X_GA102_D3D_FETCHES;
         ++index) {
        if (fetch->attribute[index] != V9X_GA102_D3D_ATTRIBUTE_NONE) {
            v9x_ga102_d3d_set(push, V9X_GA102_D3D_ATTRIBUTE + index * 4ul,
                              V9X_GA102_D3D_ATTRIBUTE_NONE);
        }
    }
    for (index = 1ul; index < V9X_GA102_D3D_FETCHES; ++index) {
        if ((fetch->streams & (1ul << index)) != 0ul) {
            v9x_ga102_d3d_set(push, V9X_GA102_D3D_STREAM +
                                    index * V9X_GA102_D3D_STREAM_STRIDE,
                              0ul);
        }
    }
}

v9x_status v9x_ga102_d3d_push_draw_fetched(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_state *state,
    const struct v9x_ga102_d3d_parts *parts,
    const struct v9x_ga102_d3d_fetch *fetch,
    const struct v9x_ga102_program *vertex,
    const struct v9x_ga102_program *pixel)
{
    v9x_u32 run[4];
    v9x_status status;

    if (!v9x_ga102_d3d_fetchable(fetch)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    status = v9x_ga102_d3d_push_state(push, state, parts,
                                      fetch->constant_bytes,
                                      parts->constant_bytes, parts->tables,
                                      vertex, pixel);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    v9x_ga102_d3d_push_viewport(push, fetch);
    v9x_ga102_d3d_push_fetch(push, fetch);

    if (fetch->index_address != 0ul) {
        run[0] = 0ul;
#ifdef V9X_GA102_AS_GF108
        /* The last byte's address follows (SET_INDEX_BUFFER_C). */
        run[1] = fetch->index_address;
        run[2] = 0ul;
        run[3] = fetch->index_address + fetch->count * 2ul - 1ul;
        v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_INDEX_BUFFER,
                                                   0ul), run, 4ul);
#else
        run[1] = fetch->count * 2ul;
        v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_INDEX_SIZE,
                                                   0ul), run, 2ul);
        run[1] = fetch->index_address;
        v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_INDEX_BUFFER,
                                                   0ul), run, 2ul);
#endif
        v9x_ga102_d3d_set(push, V9X_GA102_D3D_INDEX_BYTES, 1ul);
    }
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_BEGIN, fetch->topology);
    run[0] = 0ul;
    run[1] = fetch->count;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(
                                fetch->index_address != 0ul ?
                                    V9X_GA102_D3D_INDEX_FIRST :
                                    V9X_GA102_D3D_VERTEX_ARRAY_START, 0ul),
                      run, 2ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_END, 0ul);
    v9x_ga102_d3d_push_unfetch(push, fetch);
    return push->overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY :
                                   V9X_STATUS_OK;
}

v9x_status v9x_ga102_d3d_push_clear_zeta(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_surface *zeta,
    v9x_u32 bytes, const struct v9x_ga102_rect *rect, v9x_u32 parts,
    v9x_u32 z, v9x_u32 stencil)
{
    v9x_u32 run[2];

    /* The parts are CLEAR_SURFACE's own bits. */
    if ((bytes != 2ul && bytes != 4ul) || parts == 0ul ||
        (parts & ~(bytes == 4ul ? V9X_GA102_D3D_CLEAR_DEPTH |
                                      V9X_GA102_D3D_CLEAR_STENCIL
                                : V9X_GA102_D3D_CLEAR_DEPTH)) != 0ul ||
        !v9x_ga102_d3d_drawable(zeta, bytes) || rect->x0 >= rect->x1 ||
        rect->y0 >= rect->y1 || rect->x1 > zeta->width ||
        rect->y1 > zeta->height) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    run[0] = zeta->width << 16;
    run[1] = zeta->height << 16;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_SURFACE_CLIP,
                                               0ul), run, 2ul);
    /* No colour target: the last one may be smaller than the Z buffer. */
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CT_SELECT, 0ul);
    v9x_ga102_d3d_push_zeta(push, zeta, bytes);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CLEAR_CONTROL,
                      V9X_GA102_D3D_CLEAR_USE_RECT);
    run[0] = (rect->x1 << 16) | rect->x0;
    run[1] = (rect->y1 << 16) | rect->y0;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_CLEAR_RECT,
                                               0ul), run, 2ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_Z_CLEAR_VALUE, z);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_STENCIL_CLEAR_VALUE,
                      stencil & 0xfful);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CLEAR_SURFACE, parts);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CLEAR_CONTROL, 0ul);
    return push->overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY :
                                   V9X_STATUS_OK;
}

/* A draw's write mask has no say in a clear (Mesa's nvc0_clear). */
v9x_status v9x_ga102_d3d_push_clear_colour(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_surface *target,
    v9x_u32 format, const struct v9x_ga102_rect *rect, const v9x_u32 *rgba)
{
    v9x_u32 run[2];

    if (v9x_ga102_d3d_target_code(format) == 0ul ||
        !v9x_ga102_d3d_drawable(target,
                                v9x_ga102_d3d_texel_bytes(format)) ||
        rect->x0 >= rect->x1 || rect->y0 >= rect->y1 ||
        rect->x1 > target->width ||
        rect->y1 > target->height) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* A clear's colour is stored as it is given. */
    v9x_ga102_d3d_push_colour(push, target, format, 0ul);
    /* No Z buffer: the last one may be smaller than the target. */
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_ZETA_SELECT, 0ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CLEAR_CONTROL,
                      V9X_GA102_D3D_CLEAR_USE_RECT);
    run[0] = (rect->x1 << 16) | rect->x0;
    run[1] = (rect->y1 << 16) | rect->y0;
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(V9X_GA102_D3D_CLEAR_RECT,
                                               0ul), run, 2ul);
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD(
                                V9X_GA102_D3D_COLOR_CLEAR_VALUE, 0ul), rgba,
                      4ul);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CLEAR_SURFACE,
                      V9X_GA102_D3D_CLEAR_COLOUR);
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_CLEAR_CONTROL, 0ul);
    return push->overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY :
                                   V9X_STATUS_OK;
}

void v9x_ga102_d3d_push_wait(struct v9x_ga102_push *push)
{
    v9x_ga102_d3d_set(push, V9X_GA102_D3D_WAIT_FOR_IDLE, 0ul);
}

v9x_u32 v9x_ga102_d3d_slots_pick(const v9x_u32 *stamps,
                                 const v9x_u32 *spans, v9x_u32 count,
                                 v9x_u32 need)
{
    v9x_u32 best = count;
    v9x_u32 best_stamp = 0ul;
    v9x_u32 first;
    v9x_u32 owner;
    v9x_u32 latest;

    if (need == 0ul || need > count) {
        return count;
    }
    for (first = 0ul; first + need <= count; ++first) {
        latest = 0ul;
        for (owner = 0ul; owner < first + need; ++owner) {
            if (spans[owner] != 0ul && owner + spans[owner] > first &&
                stamps[owner] > latest) {
                latest = stamps[owner];
            }
        }
        if (best == count || latest < best_stamp) {
            best = first;
            best_stamp = latest;
        }
    }
    return best;
}

/* ---- The memory a draw's words, tables and vertices are written to. ---- */

int v9x_ga102_stream_done(v9x_u32 number, v9x_u32 completed)
{
    return completed - number < 0x80000000ul;
}

void v9x_ga102_stream_reset(struct v9x_ga102_stream *stream, v9x_u32 first)
{
    v9x_u32 index;

    stream->submitted = first;
    stream->segment = 0ul;
    stream->at = 0ul;
    for (index = 0ul; index < V9X_GA102_STREAM_SEGMENTS; ++index) {
        stream->fence[index] = first;
    }
}

v9x_u32 v9x_ga102_stream_take(struct v9x_ga102_stream *stream, v9x_u32 bytes,
                              v9x_u32 completed, v9x_u32 *offset,
                              v9x_u32 *number)
{
    v9x_u32 next;

    if (bytes == 0ul || bytes > V9X_GA102_STREAM_SEGMENT) {
        return V9X_GA102_STREAM_TOO_BIG;
    }
    if (stream->submitted - completed >= V9X_GA102_STREAM_QUEUE) {
        *number = stream->submitted - V9X_GA102_STREAM_QUEUE + 1ul;
        return V9X_GA102_STREAM_WAIT;
    }
    bytes = v9x_ga102_d3d_up(bytes, V9X_GA102_STREAM_ALIGN);
    if (stream->at + bytes > V9X_GA102_STREAM_SEGMENT) {
        next = (stream->segment + 1ul) % V9X_GA102_STREAM_SEGMENTS;
        if (!v9x_ga102_stream_done(stream->fence[next], completed)) {
            *number = stream->fence[next];
            return V9X_GA102_STREAM_WAIT;
        }
        stream->segment = next;
        stream->at = 0ul;
    }
    *offset = stream->segment * V9X_GA102_STREAM_SEGMENT + stream->at;
    stream->at += bytes;
    return V9X_GA102_STREAM_OK;
}

v9x_u32 v9x_ga102_stream_note(struct v9x_ga102_stream *stream)
{
    ++stream->submitted;
    stream->fence[stream->segment] = stream->submitted;
    return stream->submitted;
}

/* ---- The 2D class's copy. ---- */

#define V9X_GA102_D3D_2D_DST               0x0200ul
#define V9X_GA102_D3D_2D_SRC               0x0230ul
#define V9X_GA102_D3D_2D_INVALIDATE        0x0240ul
#define V9X_GA102_D3D_2D_SRC_PITCH         0x0244ul
#define V9X_GA102_D3D_2D_SAMPLE_MODE       0x088cul
#define V9X_GA102_D3D_2D_COPY              0x08b0ul
/* A linear surface it writes needs rows and a base on 128 bytes, as nvk's
 * nvk_cmd_draw.c asserts of a linear render target; one it reads does not. */
#define V9X_GA102_D3D_2D_DST_ALIGN         128ul
#ifdef V9X_GA102_AS_GF108
/* And one it reads a base on 64, where the later chip takes 32: measured on
 * M-WR8B90 (docs\decisions\2026-12-31-gf108-driver-2d.md). */
#define V9X_GA102_D3D_2D_SRC_ALIGN         64ul
#else
#define V9X_GA102_D3D_2D_SRC_ALIGN         V9X_GA102_D3D_LINEAR_ALIGN
#endif
/* The sample point is the start itself, not half a step past it. */
#define V9X_GA102_D3D_2D_ORIGIN_CORNER     1ul
#define V9X_GA102_D3D_2D_HALF              0x80000000ul

static int v9x_ga102_d3d_copyable(const struct v9x_ga102_d3d_surface *surface,
                                  v9x_u32 bytes, v9x_u32 width,
                                  v9x_u32 height)
{
    if (width == 0ul || height == 0ul || width > surface->width ||
        height > surface->height || surface->width > V9X_GA102_D3D_SIDE_MAX ||
        surface->height > V9X_GA102_D3D_SIDE_MAX ||
        surface->pitch < surface->width * bytes) {
        return 0;
    }
    if (surface->tiled != 0ul) {
        return surface->block <= V9X_GA102_D3D_BLOCK_MAX &&
               (surface->address &
                (V9X_GA102_D3D_TILE_BYTES * V9X_GA102_D3D_TILE_LINES - 1ul)) ==
                   0ul &&
               (surface->pitch & (V9X_GA102_D3D_TILE_BYTES - 1ul)) == 0ul;
    }
    return (surface->address & (V9X_GA102_D3D_2D_SRC_ALIGN - 1ul)) == 0ul &&
           (surface->pitch & (V9X_GA102_D3D_LINEAR_ALIGN - 1ul)) == 0ul;
}

static void v9x_ga102_d3d_run_2d(struct v9x_ga102_push *push, v9x_u32 method,
                                 const v9x_u32 *words, v9x_u32 count)
{
    v9x_ga102_d3d_run(push, V9X_GA102_D3D_HEAD_2D(method, 0ul), words,
                      count);
}

static v9x_u32 v9x_ga102_d3d_copy_format(v9x_u32 bytes)
{
    return bytes == 2ul ? V9X_GA102_D3D_FORMAT_R5G6B5 :
                          V9X_GA102_D3D_FORMAT_A8R8G8B8;
}

v9x_status v9x_ga102_d3d_push_copy(struct v9x_ga102_push *push,
                                   const struct v9x_ga102_d3d_surface *source,
                                   const struct v9x_ga102_d3d_surface *dest,
                                   v9x_u32 bytes, v9x_u32 dest_bytes,
                                   v9x_u32 width, v9x_u32 height)
{
    struct v9x_ga102_d3d_surface fours[2];
    v9x_u32 run[12];
    v9x_u32 times;
    v9x_u32 ways = 1ul;
    v9x_u32 way;
    v9x_u32 rows;
    v9x_u32 address;
    v9x_u32 aside;

    /* The larger pixels as two or four of A8R8G8B8 each: a tile is laid out
     * in bytes, and such a copy changes none, where one of floats might. */
    if ((bytes == 8ul || bytes == 16ul) && dest_bytes == bytes) {
        times = bytes / 4ul;
        fours[0] = *source;
        fours[0].width *= times;
        fours[1] = *dest;
        fours[1].width *= times;
        source = &fours[0];
        dest = &fours[1];
        width *= times;
        bytes = 4ul;
        dest_bytes = 4ul;
    }
    if ((bytes != 2ul && bytes != 4ul) ||
        (dest_bytes != bytes && dest_bytes != 4ul) ||
        !v9x_ga102_d3d_copyable(source, bytes, width, height) ||
        !v9x_ga102_d3d_copyable(dest, dest_bytes, width, height)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* The source is read as a texture: what is drawn has to be in memory,
     * and nothing older in the cache. */
    run[0] = 0ul;
    v9x_ga102_d3d_run_2d(push, V9X_GA102_D3D_WAIT_FOR_IDLE, run, 1ul);
    v9x_ga102_d3d_run_2d(push, V9X_GA102_D3D_2D_INVALIDATE, run, 1ul);

    /* Format, layout (1 linear), block, depth; pitch, size, address. */
    run[0] = v9x_ga102_d3d_copy_format(bytes);
    run[1] = source->tiled != 0ul ? 0ul : 1ul;
    run[2] = source->tiled != 0ul ?
             source->block << V9X_GA102_D3D_BLOCK_HEIGHT_SHIFT : 0ul;
    run[3] = 1ul;
    v9x_ga102_d3d_run_2d(push, V9X_GA102_D3D_2D_SRC, run, 4ul);
    run[0] = source->pitch;
    run[1] = source->width;
    run[2] = source->height;
    run[3] = 0ul;
    run[4] = source->address;
    v9x_ga102_d3d_run_2d(push, V9X_GA102_D3D_2D_SRC_PITCH, run, 5ul);

    /*
     * A linear destination whose rows are not on 128 bytes, 800 pixels of
     * 16 bits among them, is written every ways-th row at a time: a surface
     * of as many times the pitch, starting on the 128 bytes below its first
     * row, which is then drawn that many pixels to the right.
     */
    if (dest->tiled == 0ul) {
        while (((dest->pitch * ways) & (V9X_GA102_D3D_2D_DST_ALIGN - 1ul)) !=
               0ul) {
            ways <<= 1;
        }
        if (ways == 1ul &&
            (dest->address & (V9X_GA102_D3D_2D_DST_ALIGN - 1ul)) != 0ul) {
            ways = 2ul;
        }
    }
    for (way = 0ul; way < ways && way < height; ++way) {
        address = dest->address + way * dest->pitch;
        aside = ways > 1ul ?
                address & (V9X_GA102_D3D_2D_DST_ALIGN - 1ul) : 0ul;
        rows = (height - way + ways - 1ul) / ways;

        /* The same as the source's with a layer, in one run. */
        run[0] = v9x_ga102_d3d_copy_format(dest_bytes);
        run[1] = dest->tiled != 0ul ? 0ul : 1ul;
        run[2] = dest->tiled != 0ul ?
                 dest->block << V9X_GA102_D3D_BLOCK_HEIGHT_SHIFT : 0ul;
        run[3] = 1ul;
        run[4] = 0ul;
        run[5] = dest->pitch * ways;
        run[6] = ways > 1ul ? aside / dest_bytes + width : dest->width;
        run[7] = ways > 1ul ? rows : dest->height;
        run[8] = 0ul;
        run[9] = address - aside;
        v9x_ga102_d3d_run_2d(push, V9X_GA102_D3D_2D_DST, run, 10ul);

        run[0] = ways > 1ul ? V9X_GA102_D3D_2D_ORIGIN_CORNER : 0ul;
        v9x_ga102_d3d_run_2d(push, V9X_GA102_D3D_2D_SAMPLE_MODE, run, 1ul);
        /* The destination, the source's step across and down (fraction,
         * whole) and its start; the last word draws. In several goes the
         * start is a texel's middle, so a step of several rows stays in
         * the middle of each. */
        run[0] = aside / dest_bytes;
        run[1] = 0ul;
        run[2] = width;
        run[3] = rows;
        run[4] = 0ul;
        run[5] = 1ul;
        run[6] = 0ul;
        run[7] = ways;
        run[8] = ways > 1ul ? V9X_GA102_D3D_2D_HALF : 0ul;
        run[9] = 0ul;
        run[10] = run[8];
        run[11] = way;
        v9x_ga102_d3d_run_2d(push, V9X_GA102_D3D_2D_COPY, run, 12ul);
    }
    return push->overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY :
                                   V9X_STATUS_OK;
}
