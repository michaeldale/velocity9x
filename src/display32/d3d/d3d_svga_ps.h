/*
 * A parsed PS 1.0/1.1 program (velocity9x\ps11.h) as a Direct3D 9 ps_2_0
 * token stream, which is what SVGA3D takes: "the format of the byte code
 * directly corresponds to that defined by Microsoft DirectX SDK 9.0c"
 * (svga3d_shaderdefs.h, the copy in Mesa).
 *
 * The program is lowered and not passed on as ps_1_1, which the host would
 * also take by that header. 1.1 leaves to the device what this driver has
 * already settled for its other engines - the range of intermediate
 * results, what an empty stage reads, fog after the shader - and takes its
 * bump matrices from texture stage states. Written out in 2.0 they are the
 * same here as there, and a host test can hold the tokens to the reference
 * interpreter.
 *
 * Pure: host-tested in tests\host\test_d3d_svga_ps.c.
 */
#ifndef VELOCITY9X_D3D_SVGA_PS_H
#define VELOCITY9X_D3D_SVGA_PS_H

#include "velocity9x/ps11.h"
#include "velocity9x/types.h"

/* The constant registers the stream reads: the application's eight, then
 * this translation's. */
#define V9X_D3D_SVGA_PS_C_NUMBERS 8u    /* 0.5, 1, 2, 4 */
#define V9X_D3D_SVGA_PS_C_EMPTY   9u    /* 0, 0, 0, 1: an empty stage */
#define V9X_D3D_SVGA_PS_C_BUMP_U  10u   /* a stage: m00, m01, 0, 0 */
#define V9X_D3D_SVGA_PS_C_BUMP_V  14u   /* a stage: m10, m11, then the
                                           luminance's scale and offset */
#define V9X_D3D_SVGA_PS_C_FOG     18u   /* red, green, blue, 1 */
#define V9X_D3D_SVGA_PS_CONSTANTS 19u

/* The longest stream: 24 instructions of at most eight each, four tokens
 * at the most but mad's five, with the declarations. */
#define V9X_D3D_SVGA_PS_WORDS     1024u

/* Bit N of each is texture stage N. */
typedef struct v9x_d3d_svga_ps_desc {
    v9x_u32 cube;           /* a cube map, read with three coordinates */
    v9x_u32 projected;      /* u and v over w */
    v9x_u32 unbound;        /* no texture: reads 0, 0, 0, 1 */
    v9x_u32 opaque;         /* a format without alpha: reads alpha 1,
                               whatever the host's copy has there */
    v9x_u32 fog;            /* non-zero: blend to the fog colour by v1's
                               alpha after the program */
} V9X_D3D_SVGA_PS_DESC;

/* The stream's length in words, its end token included; 0 when the
 * program cannot be built (a texm3x3 lookup into no cube) or does not fit
 * capacity. */
v9x_u32 v9x_d3d_svga_ps_build(v9x_u32 *words, v9x_u32 capacity,
                              const V9X_PS11_PROGRAM *program,
                              const V9X_D3D_SVGA_PS_DESC *desc);

/* V9X_D3D_SVGA_PS_CONSTANTS registers of four floats, as bits. fog_color
 * is 00RRGGBB. */
void v9x_d3d_svga_ps_constants(const V9X_PS11_PROGRAM *program,
                               const V9X_PS11_ENV *env, v9x_u32 fog_color,
                               v9x_u32 *values);

#endif
