/*
 * StretchRect with D3DTEXF_LINEAR; see d3d_stretch.h.
 */
#include "d3d_stretch.h"

/*
 * Where pixel n of to lies in from, in 256ths of a pixel from the first
 * one's centre: ((n + 1/2) from / to - 1/2), held to the first and last.
 * Sizes up to 8,192 keep the product in 32 bits.
 */
static v9x_u32 v9x_d3d_stretch_at(v9x_u32 n, v9x_u32 from, v9x_u32 to)
{
    v9x_u32 whole = (2ul * n + 1ul) * from;
    v9x_u32 at = whole / (2ul * to) * 256ul +
                 whole % (2ul * to) * 128ul / to;
    v9x_u32 last = (from - 1ul) * 256ul;

    at = at < 128ul ? 0ul : at - 128ul;
    return at > last ? last : at;
}

/* a and b's byte at shift blended across, then the two rows down. */
static v9x_u32 v9x_d3d_stretch_mix(v9x_u32 a, v9x_u32 b, v9x_u32 c,
                                   v9x_u32 d, v9x_u32 u, v9x_u32 v,
                                   v9x_u32 shift, v9x_u32 mask)
{
    v9x_u32 top = ((a >> shift) & mask) * (256ul - u) +
                  ((b >> shift) & mask) * u;
    v9x_u32 low = ((c >> shift) & mask) * (256ul - u) +
                  ((d >> shift) & mask) * u;

    return ((top * (256ul - v) + low * v + 32768ul) >> 16) << shift;
}

void v9x_d3d_stretch_linear(const v9x_u8 *from, v9x_s32 from_pitch,
                            v9x_u32 from_width, v9x_u32 from_height,
                            v9x_u8 *to, v9x_s32 to_pitch, v9x_u32 to_width,
                            v9x_u32 to_height, v9x_u32 layout)
{
    v9x_u32 x;
    v9x_u32 y;

    for (y = 0ul; y < to_height; ++y) {
        v9x_u32 down = v9x_d3d_stretch_at(y, from_height, to_height);
        v9x_u32 v = down & 255ul;
        const v9x_u8 *top = from + (v9x_s32)(down >> 8) * from_pitch;
        const v9x_u8 *low = v != 0ul ? top + from_pitch : top;
        v9x_u8 *row = to + (v9x_s32)y * to_pitch;

        for (x = 0ul; x < to_width; ++x) {
            v9x_u32 across = v9x_d3d_stretch_at(x, from_width, to_width);
            v9x_u32 u = across & 255ul;
            v9x_u32 i = across >> 8;
            v9x_u32 j = u != 0ul ? i + 1ul : i;

            if (layout == V9X_D3D_STRETCH_565) {
                v9x_u32 a = ((const v9x_u16 *)top)[i];
                v9x_u32 b = ((const v9x_u16 *)top)[j];
                v9x_u32 c = ((const v9x_u16 *)low)[i];
                v9x_u32 d = ((const v9x_u16 *)low)[j];

                ((v9x_u16 *)row)[x] = (v9x_u16)(
                    v9x_d3d_stretch_mix(a, b, c, d, u, v, 0ul, 0x1ful) |
                    v9x_d3d_stretch_mix(a, b, c, d, u, v, 5ul, 0x3ful) |
                    v9x_d3d_stretch_mix(a, b, c, d, u, v, 11ul, 0x1ful));
            } else {
                v9x_u32 a = ((const v9x_u32 *)top)[i];
                v9x_u32 b = ((const v9x_u32 *)top)[j];
                v9x_u32 c = ((const v9x_u32 *)low)[i];
                v9x_u32 d = ((const v9x_u32 *)low)[j];

                ((v9x_u32 *)row)[x] =
                    v9x_d3d_stretch_mix(a, b, c, d, u, v, 0ul, 0xfful) |
                    v9x_d3d_stretch_mix(a, b, c, d, u, v, 8ul, 0xfful) |
                    v9x_d3d_stretch_mix(a, b, c, d, u, v, 16ul, 0xfful) |
                    v9x_d3d_stretch_mix(a, b, c, d, u, v, 24ul, 0xfful);
            }
        }
    }
}
