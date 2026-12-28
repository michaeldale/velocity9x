/*
 * What the Haswell engine refuses of a render-interface draw.
 *
 * Pure: no DDHAL header, so scripts\build-host.ps1 compiles it and
 * tests\host\test_d3d_hsw_map.c holds it to its rules. Step 1 of
 * docs\plans\intel-haswell-glide-3dcif-opengl.md: an explicit draw is
 * honoured exactly or refused (r3d.h, explicit_state), and before this
 * d3d_hsw.c read neither the CPU levels nor the scissor nor the mask, so
 * it drew a CPU-level texture untextured and wrote outside a scissor.
 */
#ifndef VELOCITY9X_D3D_HSW_MAP_H
#define VELOCITY9X_D3D_HSW_MAP_H

#include "velocity9x/types.h"
#include "velocity9x/intel_hsw_eu.h"
#include "velocity9x/intel_hsw_3d.h"
#include "velocity9x/r3d_abi.h"
#include "../r3d/r3d.h"

/* Refusal reasons, continuing d3d_hsw.c's V9X_D3D_HSW_REFUSE_* (0-8) in the
 * same counters (V9XTRACE M64PolicyNN). */
#define V9X_D3D_HSW_REFUSE_CPU_TEXTURE 9ul   /* texture.levels: no sampler */
#define V9X_D3D_HSW_REFUSE_COMBINE     10ul  /* a two-unit combine with no
                                                exact kernel stage       */

/* d3d_internal.h's V9X_D3D_PLACE_ALLOC, "the heap had no room", which that
 * DDHAL header keeps from the host build; d3d_hsw.c asserts the two equal. */
#define V9X_D3D_HSW_PLACE_ALLOC 4ul

/*
 * 1 when a texture tree the engine could not place is answered
 * DDERR_OUTOFVIDEOMEMORY rather than left to DirectDraw: the heap had no
 * room (place_reason V9X_D3D_HSW_PLACE_ALLOC) and the format is not RGB -
 * DXT or signed, with no bit count DirectDraw could size a surface by.
 * The runtime then evicts managed textures and tries again. 0 otherwise.
 */
int v9x_d3d_hsw_unplaced_out_of_memory(v9x_u32 place_reason, int rgb);

/*
 * The most a surface can take of DirectDraw's heap, in bytes, for the check
 * that gives the tiled target shadows back before one is refused: rows in
 * whole 512-byte steps and 32s, half as much again for a chain's levels
 * under its top or a Z buffer's stencil plane. `bits` 0, a FourCC format,
 * counts as 128, the widest target. Too much only gives a shadow back
 * early; too little would let the surface be refused.
 */
v9x_u32 v9x_d3d_hsw_surface_room(v9x_u32 width, v9x_u32 height,
                                 v9x_u32 bits, int extra);

/* The RGB write mask, V9X_R3D_ABI_WRITE_RED | GREEN | BLUE. */
#define V9X_D3D_HSW_WRITE_RGB 7ul

/*
 * Zero when nothing the render interface states stops this engine drawing
 * the draw exactly, or the reason: a CPU-level texture, on any draw
 * (Direct3D never sets one). The scissor and mask are drawn since step 2,
 * through the helpers below.
 */
v9x_u32 v9x_d3d_hsw_explicit_refusal(const V9X_R3D_DRAW *draw);

/* BLEND_STATE's write-disable nibble (A R G B, 27:24) for the render
 * interface's RGB mask; alpha always written. Step 2. */
v9x_u8 v9x_d3d_hsw_write_disable(v9x_u32 write_mask);

/*
 * A draw's blending as BLEND_STATE (H5f1 of docs\plans\haswell-ps20-ps30-
 * pixel-shaders.md, the Oland's slice 5f1): the factors, BOTH* and the
 * BLENDFACTOR pair among them, DESTALPHA as ONE; blend_op as the colour
 * function, with ONE factors for MIN and MAX; and color_write_off ORed
 * into blend->write_disable, which the caller has set first. constant[0..3]
 * get blend_factor's red, green, blue and alpha as the float bits
 * COLOR_CALC_STATE's blend constant takes. blend->enable is set only when
 * the draw blends; the caller zeroes the rest. 0 for a factor or op this
 * engine does not take, and the draw is refused.
 */
int v9x_d3d_hsw_blend(const V9X_R3D_DRAW *draw, struct v9x_hsw_blend *blend,
                      v9x_u32 constant[4]);

/*
 * H5f2: D3DRS_DEPTHBIAS and SLOPESCALEDEPTHBIAS (float bits) as 3DSTATE_SF's
 * global depth offset for a depth cell of cell_bytes (2 D16, 4 D24):
 * *constant the bias in steps of the format, *scale the slope scale as it
 * is, both float bits. 1 when either is nonzero and the offset is on; 0,
 * both zeroed, when neither is.
 */
int v9x_d3d_hsw_depth_offset(v9x_u32 depth_bias, v9x_u32 slope_bias,
                             v9x_u32 cell_bytes, v9x_u32 *constant,
                             v9x_u32 *scale);

/* H5f2: D3DTSS_MIPMAPLODBIAS (float bits) as SAMPLER_STATE's S4.8 LOD
 * bias in its 13 bits, clamped to [-16, 4095/256]. */
v9x_u16 v9x_d3d_hsw_lod_bias(v9x_u32 bits);

/*
 * H5f3: a texture's addressing as SAMPLER_STATE DW3, before the rounding
 * enables (none are set): X from address_u, Y from address_v, each the
 * combined address when 0, Z the combined; WRAP, MIRROR, CLAMP, BORDER as
 * CLAMP_BORDER, MIRRORONCE as MIRROR_ONCE; and an anisotropy of 2 or more
 * as Maximum Anisotropy, 16 the most. 0 for an address this engine does
 * not take, *dw3 untouched.
 */
int v9x_d3d_hsw_sampler_dw3(const V9X_R3D_TEXTURE *texture, v9x_u32 *dw3);

/*
 * H5f4: the draw's stencil test as DEPTH_STENCIL_STATE's, and the
 * reference for COLOR_CALC_STATE. front_ccw: SF's front face is
 * counter-clockwise (a draw culling clockwise), so two-sided's CCW ops
 * are the hardware's front. The masks and reference are their low bytes.
 * 1 with out set (enable 0 for a draw with no stencil); 0 for a function
 * or op past Direct3D's lists, and the draw is refused.
 */
int v9x_d3d_hsw_stencil(const V9X_R3D_STENCIL *in, int front_ccw,
                        struct v9x_hsw_stencil *out, v9x_u8 *ref);

/* H5f3: a D3DCOLOR border as the four floats, red first, of the Gen7
 * border colour state the sampler's pointer names (float bits). */
void v9x_d3d_hsw_border_floats(v9x_u32 colour, v9x_u32 out[4]);

/*
 * The render target's SURFACE_STATE format for a render-interface layout,
 * and the write-disable bits it needs ORed into BLEND_STATE: 565 and 1555
 * as before, and XRGB8888 (a 32 bpp desktop,
 * docs\plans\32bpp-acceleration-and-3d.md) as B8G8R8A8_UNORM - the format
 * the Phase D and E scenes rendered on this chip - with alpha writes off,
 * so the X byte keeps what the clear wrote, as the Gen3 and software
 * engines do. With target_alpha (V9X_R3D_DRAW's: an A8R8G8B8 target,
 * framebuffer alpha) XRGB8888 keeps its alpha writes. 0 for any other
 * layout, nothing written.
 */
int v9x_d3d_hsw_target(v9x_u32 r3d_format, v9x_u32 target_alpha,
                       v9x_u16 *format, v9x_u8 *write_disable);

/*
 * A texture's pixel layout as the sampler's SURFACE_STATE format, whether
 * that format carries alpha, and its bytes a texel. Given the
 * DDPIXELFORMAT's bit count, whether it says it has alpha, and its four
 * masks. Five layouts: RGB565, ARGB1555 and ARGB4444 as before, and since
 * 2026-10-20 ARGB8888 as B8G8R8A8_UNORM and XRGB8888 as B8G8R8X8_UNORM,
 * whose alpha the sampler reads as 1 whatever the X byte holds. 0 for any
 * other layout, nothing written.
 */
int v9x_d3d_hsw_texel_format(v9x_u32 bits, int alpha_pixels, v9x_u32 red,
                             v9x_u32 green, v9x_u32 blue, v9x_u32 alpha,
                             v9x_u16 *format, int *has_alpha,
                             v9x_u32 *bytes);

/*
 * A signed (bump) texture, step 5d of docs\plans\haswell-ddi8-pixel-
 * shaders.md: 3DMark 2001 SE's Nature needs Q8W8V8U8 or W11V11U10 for
 * its "bump normal maps", and V8U8 or V16U16 for environment bump maps
 * (its D3D8 renderer's CheckDeviceFormat pairs, read from the binary).
 * Given the DDPIXELFORMAT's flags, FourCC, bit count and first three
 * masks: DDPF_D3DFORMAT (or DDPF_FOURCC) with D3DFMT_Q8W8V8U8 (63) is
 * R8G8B8A8_SNORM, 4 bytes, with alpha (Q); with D3DFMT_V8U8 (60), or
 * DirectX 7's DDPF_BUMPDUDV of 16 bits, du FFh, dv FF00h and no
 * luminance, is R8G8_SNORM, 2 bytes. Bytes run U V W Q from the lowest,
 * which is R G B A. And the two with a luminance, for
 * BUMPENVMAPLUMINANCE, by D3DFORMAT only: D3DFMT_L6V5U5 (61) is
 * R5G5_SNORM_B6_UNORM, 2 bytes, and D3DFMT_X8L8V8U8 (62)
 * X8B8_UNORM_G8R8_SNORM, 4 bytes, neither with alpha: du and dv signed
 * in red and green, the luminance unsigned in blue, where texbeml reads
 * it. 0 for anything else, nothing written.
 */
#define V9X_D3D_HSW_DDPF_FOURCC    0x00000004ul
#define V9X_D3D_HSW_DDPF_BUMPDUDV  0x00080000ul
#define V9X_D3D_HSW_DDPF_D3DFORMAT 0x00200000ul
#define V9X_D3D_HSW_D3DFMT_V8U8     60ul
#define V9X_D3D_HSW_D3DFMT_L6V5U5   61ul
#define V9X_D3D_HSW_D3DFMT_X8L8V8U8 62ul
#define V9X_D3D_HSW_D3DFMT_Q8W8V8U8 63ul

int v9x_d3d_hsw_signed_format(v9x_u32 flags, v9x_u32 fourcc, v9x_u32 bits,
                              v9x_u32 first, v9x_u32 second, v9x_u32 third,
                              v9x_u16 *format, int *has_alpha,
                              v9x_u32 *bytes);

/*
 * A luminance texture by its pixel format: Direct3D's L16 (81) by
 * D3DFORMAT under DDPF_D3DFORMAT or DDPF_FOURCC, or DDPF_LUMINANCE with
 * 16 bits, a mask of FFFFh and no alpha, as L16_UNORM (112h,
 * xf86-video-intel's brw_defines.h), two bytes, no alpha: the sampler
 * returns L, L, L, 1, Direct3D's L16. 3DMark03 makes 128-cubed L16
 * volumes and stops at "Unable to create volume texture" without them
 * (the R7 250, 2026-12-07). 0 for any other format, nothing written.
 */
#define V9X_D3D_HSW_DDPF_ALPHAPIXELS 0x00000001ul
#define V9X_D3D_HSW_DDPF_LUMINANCE   0x00020000ul
#define V9X_D3D_HSW_D3DFMT_L16     81ul
int v9x_d3d_hsw_luminance_format(v9x_u32 flags, v9x_u32 fourcc,
                                 v9x_u32 bits, v9x_u32 mask,
                                 v9x_u16 *format, int *has_alpha,
                                 v9x_u32 *bytes);

/*
 * A Direct3D 9 float texture by its D3DFORMAT (under DDPF_D3DFORMAT or
 * DDPF_FOURCC): R16F (111) R16_FLOAT, G16R16F (112) R16G16_FLOAT,
 * A16B16G16R16F (113) R16G16B16A16_FLOAT, R32F (114) R32_FLOAT, G32R32F
 * (115) R32G32_FLOAT, A32B32G32R32F (116) R32G32B32A32_FLOAT (Vol 2a
 * SURFACE_FORMAT; channels from the lowest address, as Direct3D's), with
 * 2, 4, 8, 4, 8 and 16 bytes; alpha only for the two four-channel ones.
 * Every one filters on Gen7.5 (Mesa's isl format table). The channels
 * Direct3D 9 reads as 1 where a format lacks them are surface_2d's
 * channel selects. 0 for any other format, nothing written.
 */
#define V9X_D3D_HSW_D3DFMT_R16F          111ul
#define V9X_D3D_HSW_D3DFMT_A32B32G32R32F 116ul
/* (v9x_d3d_hsw_target also maps V9X_R3D_FORMAT_R16F to _A32B32G32R32F,
 * 16-21, to these formats as render targets, nothing write-disabled.) */
int v9x_d3d_hsw_float_format(v9x_u32 flags, v9x_u32 fourcc,
                             v9x_u16 *format, int *has_alpha,
                             v9x_u32 *bytes);

/*
 * A DXT texture's pixel format (flags, FourCC) as the BC format the
 * sampler reads, and its block's bytes: DXT1 BC1 (8), DXT3 BC2 (16), DXT5
 * BC3 (16), named by FourCC or by D3DFORMAT, whose value is the same code.
 * DXT1's punch-through alpha counts as alpha. The premultiplied DXT2 and
 * DXT4 are not published and refused. 0 for any other format, nothing
 * written. Nature in 3DMark 2001 SE draws its distant terrain and
 * mountains with DXT1 and DXT3 (the 4570, boot 154).
 */
#define V9X_D3D_HSW_FOURCC_DXT1 0x31545844ul
#define V9X_D3D_HSW_FOURCC_DXT3 0x33545844ul
#define V9X_D3D_HSW_FOURCC_DXT5 0x35545844ul

int v9x_d3d_hsw_bc_format(v9x_u32 flags, v9x_u32 fourcc, v9x_u16 *format,
                          int *has_alpha, v9x_u32 *block_bytes);

/*
 * The Z buffer's 3DSTATE_DEPTH_BUFFER (and 3DSTATE_SF) format for its cell:
 * 2 bytes D16_UNORM, as F2b built it, or 4 bytes D24_UNORM_X8_UINT, 24 bits
 * of depth beside 16 (docs\plans\32bpp-acceleration-and-3d.md, decision 1).
 * 0 for any other cell, nothing written.
 */
int v9x_d3d_hsw_depth_format(v9x_u32 cell_bytes, v9x_u8 *format);

/* A depth fill's value as the z the depth-only draw writes: the value's
 * low 16 bits over 65535 for a 2-byte cell, its low 24 over 16777215 for a
 * 4-byte one, which is what each format stores (round(z x max)). */
float v9x_d3d_hsw_fill_z(v9x_u32 value, v9x_u32 cell_bytes);

/*
 * The draw's scissor as the inclusive rectangle 3DSTATE_DRAWING_RECTANGLE
 * takes, clamped to the target, in rect[0..3] = x0, y0, x1, y1: the whole
 * target for a draw that states none. 0 when it is empty, and nothing is
 * to be drawn. Step 2.
 */
int v9x_d3d_hsw_scissor(const V9X_R3D_DRAW *draw, v9x_u32 rect[4]);

/*
 * A two-unit draw's combines (V9X_R3D_ABI_COLOROP_* / _ALPHAOP_*, unit 1's
 * "fragment" being unit 0's result, OpenGL 1.2.1 table 3.18) as the
 * kernel generator's stages (intel_hsw_eu.h), exactly or not at all. Step
 * 4. has_alpha0/1 say whether the texture's format carries alpha: without
 * it the sampler returns alpha 1, so combines that differ only in what they
 * do with the texture's alpha agree. Zero, with *stage0 and *stage1 set, or
 * V9X_D3D_HSW_REFUSE_COMBINE.
 */
v9x_u32 v9x_d3d_hsw_two_unit_stages(v9x_u32 color0, v9x_u32 alpha0,
                                    int has_alpha0, v9x_u32 color1,
                                    v9x_u32 alpha1, int has_alpha1,
                                    v9x_u8 *stage0, v9x_u8 *stage1);

/*
 * One stage of MODULATE2X (V9X_R3D_COLOROP_MODULATE2X in texture.color_op)
 * as a stage 0 code, by the DX5 blend in texture.op that the core expressed
 * the stage's alpha with: MODULATE the texture's alpha when it has one,
 * else the vertex's; MODULATEALPHA their product. 0, nothing written, for
 * any other blend.
 */
int v9x_d3d_hsw_modulate2x_stage(v9x_u32 texop, int has_alpha,
                                 v9x_u8 *stage0);

/*
 * 1 when a draw is refused for its colour key: D3DRENDERSTATE_
 * COLORKEYENABLE is on and a bound texture carries a source colour key
 * (keyed0, keyed1) that the caller cannot test: any on Gen4 without its
 * chroma key, and on Gen6 and later one v9x_d3d_hsw_color_key has no
 * answer for, or unit 1's. Keying on with no keyed
 * texture changes nothing, as on every other engine: Flight Simulator 98
 * turns it on for its whole scene, and every textured draw was refused
 * (docs\issues\2026-12-04-fs98-d3d-black-sky-untextured.md).
 */
int v9x_d3d_hsw_key_refused(v9x_u32 color_key_enable, int keyed0,
                            int keyed1);

/*
 * A source colour key, in its texture's format (V9X_HSW_FMT_*), as the
 * kernel generator takes it (struct v9x_hsw_ps_desc, color_key): never 0
 * for a format with red, green and blue fields. 0 for any other: a DXT
 * block has no texel value to compare.
 */
v9x_u32 v9x_d3d_hsw_color_key(v9x_u16 format, v9x_u32 key);

#endif
