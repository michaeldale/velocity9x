/*
 * DDI 8's answers built from what the driver already tells a DDI 7
 * runtime: the DX8 forms of the DX7 cap words that changed, and the
 * DirectX 8 format list from the texture, render and depth formats
 * (docs\specifications\ddi8-on-win9x.md sections 3 and 4). d3d_core.c
 * copies the rest of D3DCAPS8 field for field.
 *
 * Pure, so the mapping is held to tests\host\test_d3d_caps8.c.
 */
#ifndef VELOCITY9X_D3D_CAPS8_H
#define VELOCITY9X_D3D_CAPS8_H

#include "velocity9x/types.h"

/* D3DFORMAT, d3d8types.h. */
#define V9X_D3DFMT_A8R8G8B8 21ul
#define V9X_D3DFMT_X8R8G8B8 22ul
#define V9X_D3DFMT_R5G6B5   23ul
#define V9X_D3DFMT_X1R5G5B5 24ul
#define V9X_D3DFMT_A1R5G5B5 25ul
#define V9X_D3DFMT_A4R4G4B4 26ul
#define V9X_D3DFMT_A8       28ul
#define V9X_D3DFMT_L8       50ul
#define V9X_D3DFMT_A8L8     51ul
#define V9X_D3DFMT_V8U8     60ul
#define V9X_D3DFMT_L6V5U5   61ul
#define V9X_D3DFMT_X8L8V8U8 62ul
#define V9X_D3DFMT_Q8W8V8U8 63ul
#define V9X_D3DFMT_D16      80ul
#define V9X_D3DFMT_L16      81ul
#define V9X_D3DFMT_D24X8    77ul
#define V9X_D3DFMT_D24S8    75ul
/* Direct3D 9's float formats, channels from the lowest address: R16F,
 * G16R16F (R first), A16B16G16R16F (R, G, B, A), and the 32-bit forms. */
#define V9X_D3DFMT_R16F          111ul
#define V9X_D3DFMT_G16R16F       112ul
#define V9X_D3DFMT_A16B16G16R16F 113ul
#define V9X_D3DFMT_R32F          114ul
#define V9X_D3DFMT_G32R32F       115ul
#define V9X_D3DFMT_A32B32G32R32F 116ul
/* MAKEFOURCC('D','X','T','1') and so on. */
#define V9X_D3DFMT_DXT1     0x31545844ul
#define V9X_D3DFMT_DXT3     0x33545844ul
#define V9X_D3DFMT_DXT5     0x35545844ul

/* D3DFORMAT_OP_*, the DDK's ddrawi.h. */
#define V9X_D3DFORMAT_OP_TEXTURE                  0x00000001ul
#define V9X_D3DFORMAT_OP_CUBETEXTURE              0x00000004ul
#define V9X_D3DFORMAT_OP_OFFSCREEN_RENDERTARGET   0x00000008ul
#define V9X_D3DFORMAT_OP_SAME_FORMAT_RENDERTARGET 0x00000010ul
#define V9X_D3DFORMAT_OP_ZSTENCIL                 0x00000040ul
#define V9X_D3DFORMAT_OP_ZSTENCIL_WITH_ARBITRARY_COLOR_DEPTH 0x00000080ul
/* A render target where the display mode is this format less its alpha:
 * A8R8G8B8 on an X8R8G8B8 desktop. The DirectX 8 DDK's ddrawint.h value;
 * that the 9x runtime reads it so is shown by its taking an A8R8G8B8
 * back buffer (docs\decisions\2026-12-07-gen3-framebuffer-alpha.md). */
#define V9X_D3DFORMAT_OP_SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET 0x00000100ul
#define V9X_D3DFORMAT_OP_DISPLAYMODE              0x00000400ul
#define V9X_D3DFORMAT_OP_3DACCELERATION           0x00000800ul
/* DirectX 9's: without it d3d9.dll makes no offscreen plain surface of the
 * format, in system memory either. The DDI 9 headers' value. */
#define V9X_D3DFORMAT_OP_OFFSCREENPLAIN           0x00004000ul
#define V9X_D3DFORMAT_OP_SRGBREAD                 0x00008000ul
#define V9X_D3DFORMAT_OP_SRGBWRITE                0x00100000ul

/*
 * The DX8 forms of four DX7 cap words, matched to what the runtime makes
 * of a DDI 7 driver's (V9XD32 T17 on the 4570, boot 111).
 *
 * Texture filters: DX8 reads the MINF, MIPF and MAGF bits, so the DX5
 * words a DX7 driver may report alone (NEAREST to LINEARMIPLINEAR) add
 * them; the DX5 bits stay, as the runtime keeps them.
 * Texture caps: DX8's MIPMAP where the filters name any mip filter.
 * Raster: DX8 has no ROP2, XOR, SUBPIXEL, SUBPIXELX, STIPPLE, the
 * antialias sort bits or TRANSLUCENTSORTINDEPENDENT.
 * DITHER is claimed for every engine, dithering or not. The DirectX 9
 * runtime refuses ValidateDevice with E_FAIL, before the driver is asked,
 * while D3DRS_DITHERENABLE is on and the bit is missing (the code of
 * d3d9.dll 4.09.00.0904). D3DX validates each technique of an effect that
 * way, and F.E.A.R., which leaves the state on, then has nothing to draw
 * its walls with. The state asks for a better picture on a 16-bit target
 * and changes nothing on a 32-bit one, so what an engine that ignores it
 * draws is the undithered picture it drew before.
 * Misc: DX8 has no MASKPLANES or CONFORMANT.
 */
v9x_u32 v9x_d3d_caps8_filter(v9x_u32 dx7);
v9x_u32 v9x_d3d_caps8_texture(v9x_u32 dx7, v9x_u32 filter_dx7);
v9x_u32 v9x_d3d_caps8_raster(v9x_u32 dx7);
v9x_u32 v9x_d3d_caps8_misc(v9x_u32 dx7);

/* D3DLINECAPS for a device that draws lines (as triangles, so with what
 * triangles have), or 0. */
v9x_u32 v9x_d3d_caps8_lines(int drawn);

/* The D3DFORMAT of an RGB DDPIXELFORMAT's flags, bit count and masks, or
 * 0 for one with no DX8 name here. */
v9x_u32 v9x_d3d_caps8_format_of(v9x_u32 flags, v9x_u32 bits, v9x_u32 red,
                                v9x_u32 green, v9x_u32 blue, v9x_u32 alpha);

typedef struct v9x_d3d_format8 {
    v9x_u32 format;              /* D3DFORMAT                      */
    v9x_u32 operations;          /* D3DFORMAT_OP_*                 */
} V9X_D3D_FORMAT8;

#define V9X_D3D_RENDERS_16 0x1ul
#define V9X_D3D_RENDERS_32 0x2ul
/* With RENDERS_32: A8R8G8B8 as well, its alpha kept (framebuffer alpha). */
#define V9X_D3D_RENDERS_32_ALPHA 0x4ul

/* DirectX 9's sRGB (limits.srgb) added to the list's 8-bit formats: read where
 * one is a texture, written where it is a target. */
void v9x_d3d_caps8_srgb(V9X_D3D_FORMAT8 *list, v9x_u32 count);

/*
 * The format list: every texture format (D3DFORMATs, zeros skipped), the
 * display and render formats for renders (V9X_D3D_RENDERS_*), and depth
 * formats for depth16_bits (16: D16) and depth32_bits (24: D24X8, and
 * D24S8 too with stencil_bits 8), each with the colour depth free, as the
 * DDI 7 description already allows any pairing. One entry per format, its
 * operations merged. The RGB formats, those v9x_d3d_caps8_format_of names,
 * are offscreen plain surfaces too. Writes at most room entries; returns how
 * many there are.
 */
v9x_u32 v9x_d3d_caps8_formats(const v9x_u32 *textures, v9x_u32 texture_count,
                              v9x_u32 renders, v9x_u32 depth16_bits,
                              v9x_u32 depth32_bits, v9x_u32 stencil_bits,
                              V9X_D3D_FORMAT8 *out, v9x_u32 room);

#endif
