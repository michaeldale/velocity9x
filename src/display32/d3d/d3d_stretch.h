/*
 * A rectangle of plain pixels copied over one of another size with
 * D3DTEXF_LINEAR, as DirectX 9's StretchRect asks: each pixel from the four
 * around its centre's place in the source, held to the rectangle's edge.
 * Pure; host tested in tests\host\test_d3d_stretch.c.
 */
#ifndef VELOCITY9X_D3D_STRETCH_H
#define VELOCITY9X_D3D_STRETCH_H

#include "velocity9x/types.h"

#define V9X_D3D_STRETCH_NONE 0ul    /* no layout this blends */
#define V9X_D3D_STRETCH_8888 1ul    /* any four bytes */
#define V9X_D3D_STRETCH_565  2ul

/* from and to are the rectangles' first pixels, the pitches in bytes, the
 * sizes in pixels and at least 1. */
void v9x_d3d_stretch_linear(const v9x_u8 *from, v9x_s32 from_pitch,
                            v9x_u32 from_width, v9x_u32 from_height,
                            v9x_u8 *to, v9x_s32 to_pitch, v9x_u32 to_width,
                            v9x_u32 to_height, v9x_u32 layout);

#endif
