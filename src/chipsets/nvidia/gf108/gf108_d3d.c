/*
 * The GF108's Direct3D surfaces, tables, programs and draws: ga102_d3d.c
 * under GF108 names (include\velocity9x\gf108_d3d.h), and the texture
 * header, whose fields lie elsewhere here than from the GM107 on. Pure
 * policy, no I/O.
 *
 * The header's names are Mesa's g80_texture.xml.h, its values
 * nvc0_tex.c's gf100_create_texture_view.
 */
#include "velocity9x/gf108_d3d.h"
#include "../ga102/ga102_d3d.c"

/* Word 0: the layout has six bits here and seven there, and all after it
 * lies a bit lower. The numbers and their meaning are the same. */
#define V9X_GF108_D3D_LAYOUT_MASK    0x0000003ful
#define V9X_GF108_D3D_LATER_MASK     0xffffff80ul

/* Word 2, under the address's top byte. */
#define V9X_GF108_D3D_SRGB           0x00000400ul
#define V9X_GF108_D3D_ANISO_2        0x00001000ul
#define V9X_GF108_D3D_TYPE_2D        0x00004000ul
#define V9X_GF108_D3D_TYPE_3D        0x00008000ul
#define V9X_GF108_D3D_TYPE_CUBE      0x0000c000ul
#define V9X_GF108_D3D_TYPE_2D_NO_MIP 0x0001c000ul
#define V9X_GF108_D3D_PITCHED        0x00040000ul
#define V9X_GF108_D3D_BLOCK_AT       22u
#define V9X_GF108_D3D_BORDER_COLOUR  0x40000000ul
#define V9X_GF108_D3D_NORMALIZED     0x80000000ul
/* Word 3: both level of detail qualities high. A linear one's is its
 * pitch. */
#define V9X_GF108_D3D_QUALITY_HIGH   0x00300000ul
/* Word 4: the width whole, not less one; this form of header. */
#define V9X_GF108_D3D_HEADER_V2      0x80000000ul
/* Word 5: the height, then the slices, then the last level. */
#define V9X_GF108_D3D_DEPTH_AT       16u
#define V9X_GF108_D3D_LAST_AT        28u
#define V9X_GF108_D3D_SPREAD         0x03000000ul
#define V9X_GF108_D3D_VIEW_LAST_AT   4u

/* As the later chip's, the same textures refused. */
int v9x_ga102_d3d_header(v9x_u32 *header,
                         const struct v9x_ga102_d3d_texture *texture)
{
    v9x_u32 components = v9x_ga102_d3d_components(texture->format);
    v9x_u32 last = texture->levels - 1ul;
    v9x_u32 type = V9X_GF108_D3D_TYPE_2D;

    if (texture->cube != 0ul) {
        type = V9X_GF108_D3D_TYPE_CUBE;
    } else if (texture->depth != 0ul) {
        type = V9X_GF108_D3D_TYPE_3D;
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
    header[0] = (components & V9X_GF108_D3D_LAYOUT_MASK) |
                ((components & V9X_GF108_D3D_LATER_MASK) >> 1);
    header[1] = texture->address;
    header[2] = V9X_GF108_D3D_ANISO_2 | V9X_GF108_D3D_BORDER_COLOUR |
                V9X_GF108_D3D_NORMALIZED |
                (texture->srgb != 0ul ? V9X_GF108_D3D_SRGB : 0ul);
    if (texture->tiled == 0ul) {
        if (((texture->address | texture->pitch) &
             (V9X_GA102_D3D_LINEAR_ALIGN - 1ul)) != 0ul ||
            texture->pitch == 0ul ||
            V9X_GA102_D3D_TEX_IS_DXT(texture->format)) {
            return 0;
        }
        header[2] |= V9X_GF108_D3D_PITCHED | V9X_GF108_D3D_TYPE_2D_NO_MIP;
        header[3] = texture->pitch;
        header[4] = texture->width;
        header[5] = (1ul << V9X_GF108_D3D_DEPTH_AT) | texture->height;
        header[6] = 0ul;
        header[7] = 0ul;
        return 1;
    }
    if ((texture->address & (V9X_GA102_D3D_BLOCK_ALIGN - 1ul)) != 0ul ||
        texture->levels == 0ul ||
        texture->levels > V9X_GA102_D3D_LEVELS_MAX ||
        texture->block > V9X_GA102_D3D_BLOCK_MAX) {
        return 0;
    }
    header[2] |= type | (texture->block << V9X_GF108_D3D_BLOCK_AT);
    header[3] = V9X_GF108_D3D_QUALITY_HIGH;
    header[4] = V9X_GF108_D3D_HEADER_V2 | texture->width;
    header[5] = texture->height |
                ((texture->depth != 0ul ? texture->depth : 1ul)
                 << V9X_GF108_D3D_DEPTH_AT) |
                (last << V9X_GF108_D3D_LAST_AT);
    header[6] = V9X_GF108_D3D_SPREAD;
    header[7] = last << V9X_GF108_D3D_VIEW_LAST_AT;
    return 1;
}
