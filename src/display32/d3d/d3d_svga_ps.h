/*
 * Direct3D pixel shaders as the token streams SVGA3D takes: "the format of
 * the byte code directly corresponds to that defined by Microsoft DirectX
 * SDK 9.0c" (svga3d_shaderdefs.h, the copy in Mesa).
 *
 * 1.0 to 1.4 are lowered to ps_2_0 (d3d_svga_ps.c). They leave to the
 * device what this driver has already settled for its other engines - the
 * range of intermediate results, what an empty stage reads, fog after the
 * shader - and take their bump matrices from texture stage states. Written
 * out in 2.0 those are the same here as there.
 *
 * 2.0, 2.x and 3.0 are written back nearly as they came (d3d_svga_ps9.c):
 * what is added is what the draw brings beside the program - fog, a sampler
 * with no texture, a texture whose format has no alpha.
 *
 * Pure: host-tested in tests\host\test_d3d_svga_ps.c, the tokens run in
 * this tree's own interpreter beside the program they came from.
 */
#ifndef VELOCITY9X_D3D_SVGA_PS_H
#define VELOCITY9X_D3D_SVGA_PS_H

#include "velocity9x/ps11.h"
#include "velocity9x/shader9.h"
#include "velocity9x/types.h"

#define V9X_D3D_SVGA_PS_CONSTANTS 224u  /* ps_3_0's; 2.0 reads 32 */
#define V9X_D3D_SVGA_PS_TEXCOORDS 8u

/* The constant registers a lowered 1.x stream reads: the application's
 * eight, then the translation's. */
#define V9X_D3D_SVGA_PS_C_NUMBERS 8u    /* 0.5, 1, 2, 4 */
#define V9X_D3D_SVGA_PS_C_EMPTY   9u    /* 0, 0, 0, 1: an empty stage */
#define V9X_D3D_SVGA_PS_C_BUMP_U  10u   /* a stage: m00, m01, 0, 0 */
#define V9X_D3D_SVGA_PS_C_BUMP_V  16u   /* a stage: m10, m11, then the
                                           luminance's scale and offset */
#define V9X_D3D_SVGA_PS_C_FOG     22u   /* red, green, blue, 1 */
#define V9X_D3D_SVGA_PS_C_RANGE   23u   /* PixelShader1xMaxValue, then
                                           1/8, 1/4 and 8 */
#define V9X_D3D_SVGA_PS_CONSTANTS_1X 24u
#define V9X_D3D_SVGA_PS_STAGES    6u    /* 1.4's; 1.1 to 1.3 have four */

/* Where the fog factor comes from. */
#define V9X_D3D_SVGA_PS_FOG_NONE   0ul
#define V9X_D3D_SVGA_PS_FOG_COLOR1 1ul  /* v1's alpha, the program's own */
#define V9X_D3D_SVGA_PS_FOG_OWN    2ul  /* apart: info->fog_input says what
                                           the vertex is to carry it in */

/* Bit N of a mask is sampler N, in 1.x texture stage N. */
typedef struct v9x_d3d_svga_ps_desc {
    v9x_u32 cube;           /* 1.x: a cube map; 2.0 and up declare it */
    v9x_u32 projected;      /* 1.x: u and v over w */
    v9x_u32 unbound;        /* no texture: reads 0, 0, 0, 1 */
    v9x_u32 opaque;         /* a format without alpha: reads alpha 1,
                               whatever the host's copy has there */
    v9x_u32 fog;            /* V9X_D3D_SVGA_PS_FOG_* */
} V9X_D3D_SVGA_PS_DESC;

#define V9X_D3D_SVGA_PS_NONE 0xfffffffful
#define V9X_D3D_SVGA_PS_LOOPS 16u       /* i0 to i15 */

/* What a stream needs of its draw. */
typedef struct v9x_d3d_svga_ps_info {
    v9x_u32 words;
    v9x_u32 colors;         /* bit N: v N (3.0: COLOR N) is read */
    v9x_u32 coords;         /* bit N: coordinate set N is read */
    /* With FOG_OWN, the vertex's place for the factor: 1 is COLOR1's
     * alpha, 2 + N is TEXCOORD N's x; neither is the program's. */
    v9x_u32 fog_input;
    v9x_u32 constants;      /* registers from c0 that are read */
    v9x_u32 ints;           /* bit N: i N is read */
    v9x_u32 bools;          /* bit N: b N is read */
    /* 2.0 and up: the registers no program instruction reads that hold the
     * fog colour with a 1 in w, and 0, 0, 0, 1; NONE when not needed. */
    v9x_u32 fog_constant;
    v9x_u32 empty_constant;
    /* 3.0's loops that count by an integer constant the application sets,
     * where the stream counts beside them (d3d_svga_ps9.c): which i, and
     * the float register that holds its start and step in y and z. */
    v9x_u32 loops;
    v9x_u32 loop_int[V9X_D3D_SVGA_PS_LOOPS];
    v9x_u32 loop_constant[V9X_D3D_SVGA_PS_LOOPS];
} V9X_D3D_SVGA_PS_INFO;

/* The stream's length in words, its end token included; 0 when the program
 * cannot be built or does not fit capacity. */
v9x_u32 v9x_d3d_svga_ps_build(v9x_u32 *words, v9x_u32 capacity,
                              const V9X_SM_PROGRAM *program,
                              const V9X_D3D_SVGA_PS_DESC *desc,
                              V9X_D3D_SVGA_PS_INFO *info);

/* The samplers a program looks up in 1.x, or declares from 2.0, with the
 * cubes and volumes among the declared; 1.x leaves those to the texture. */
void v9x_d3d_svga_ps_samplers(const V9X_SM_PROGRAM *program,
                              v9x_u32 *samplers, v9x_u32 *cubes,
                              v9x_u32 *volumes);

/* A program of ps11.h's table as one of shader9.h's, its instructions in
 * room, which has V9X_D3D_SVGA_PS11_ROOM. */
#define V9X_D3D_SVGA_PS11_ROOM (V9X_PS11_MAX_INSTRUCTIONS + 8u)
void v9x_d3d_svga_ps11_program(const V9X_PS11_PROGRAM *from,
                               V9X_SM_INST *room, V9X_SM_PROGRAM *program);

/*
 * The constant registers a stream reads, four floats each as bits.
 * fog_color is 00RRGGBB.
 *
 * ps11 for a DDI 8 program, 24 registers; ps1x for a 1.x program of
 * shader9.h's, the same 24, max1x the range its results are held to; ps9
 * for 2.0 and up, info->constants registers, the program's own def tokens
 * standing over them in the stream.
 */
void v9x_d3d_svga_ps11_constants(const V9X_PS11_PROGRAM *program,
                                 const V9X_PS11_ENV *env, v9x_u32 fog_color,
                                 v9x_u32 *values);
void v9x_d3d_svga_ps1x_constants(const V9X_SM_PROGRAM *program,
                                 const float (*constants)[4],
                                 const float (*bump)[4],
                                 const float (*luminance)[2], float max1x,
                                 v9x_u32 fog_color, v9x_u32 *values);
void v9x_d3d_svga_ps9_constants(const V9X_D3D_SVGA_PS_INFO *info,
                                const float (*constants)[4],
                                const v9x_s32 (*ints)[4],
                                v9x_u32 fog_color, v9x_u32 *values);

/* d3d_svga_ps9.c's half of v9x_d3d_svga_ps_build. */
v9x_u32 v9x_d3d_svga_ps9_build(v9x_u32 *words, v9x_u32 capacity,
                               const V9X_SM_PROGRAM *program,
                               const V9X_D3D_SVGA_PS_DESC *desc,
                               V9X_D3D_SVGA_PS_INFO *info);

/* Token fields both halves write (d3d9types.h). */
#define V9X_SPS_PARAM        0x80000000ul
#define V9X_SPS_SATURATE     0x00100000ul
#define V9X_SPS_NEGATE       0x01000000ul
#define V9X_SPS_END          0x0000fffful
#define V9X_SPS_VERSION_2_0  0xffff0200ul
#define V9X_SPS_VERSION_2_X  0xffff0201ul
#define V9X_SPS_XYZW         0xe4ul

v9x_u32 v9x_d3d_svga_ps_register(v9x_u32 file, v9x_u32 reg);

#endif
