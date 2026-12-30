/*
 * DirectX 9 pixel shaders 2.0 and 3.0 for the GA102 (GeForce RTX 3080), and
 * 1.1 to 1.4, which DirectX 9 hands over in the same tokens: slices 5 and 6
 * of docs\plans\nvidia-ga102-dx8-dx9.md. A program read by v9x_sm_parse
 * (velocity9x\shader9.h) becomes a pixel program, header and all.
 *
 * What it does not take it refuses: 2.x, a second colour target, a sampler
 * that is not declared, an input that is neither a colour nor coordinates,
 * and texldd on a cube or a volume.
 *
 * Pure. Each program is run in a host model of the instructions and held to
 * the reference interpreter (tests\host\test_ga102_ps20.c).
 */
#ifndef VELOCITY9X_GA102_PS20_H
#define VELOCITY9X_GA102_PS20_H

#include "velocity9x/ga102_3d.h"
#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

/* The generic varyings, four floats each, as the wide vertex has them
 * (d3d_ps9.h): v0 and v1, t0 to t7, then the fog factor in x. */
#define V9X_GA102_PS20_IN_COLOUR     0ul
#define V9X_GA102_PS20_IN_TEXTURE    2ul
#define V9X_GA102_PS20_IN_FOG        10ul
#define V9X_GA102_PS20_INPUTS        11ul

#define V9X_GA102_PS20_CONSTANTS     32ul
#define V9X_GA102_PS20_SAMPLERS      16ul

/*
 * Constant buffer 0, in words: c0 to c31; the fog colour; the sixteen
 * samplers' texture handles. A 1.x program has c0 to c7 alone, and what it
 * takes from the texture stages lies in the rest's place: stage N's matrix
 * m00 m01 m10 m11 at BUMP + 4 N, its luminance scale and offset at LUMINANCE
 * + 2 N. The caller writes the fog colour and the handles.
 */
#define V9X_GA102_PS20_C_CONST       0ul
#define V9X_GA102_PS20_C_BUMP        32ul
#define V9X_GA102_PS20_C_LUMINANCE   64ul
#define V9X_GA102_PS20_C_FOG         128ul
#define V9X_GA102_PS20_C_HANDLE      132ul
#define V9X_GA102_PS20_C_WORDS       148ul

/*
 * A 3.0 program's: the handles and the fog colour; b0 to b15, each 1 or 0;
 * i0 to i15 as floats, x held to the 0 to 255 turns Direct3D allows; and
 * last c0 to c223, of which a draw needs only as many as the program reads.
 */
#define V9X_GA102_PS30_CONSTANTS     224ul
#define V9X_GA102_PS30_FLAGS         16ul
#define V9X_GA102_PS30_C_HANDLE      0ul
#define V9X_GA102_PS30_C_FOG         16ul
#define V9X_GA102_PS30_C_BOOL        20ul
#define V9X_GA102_PS30_C_INT         36ul
#define V9X_GA102_PS30_C_CONST       100ul
#define V9X_GA102_PS20_C_MOST        996ul

/* What the draw binds. Bit N is sampler, or stage, N. */
struct v9x_ga102_ps20_desc {
    v9x_u32 unbound;        /* no texture: lookups read (0, 0, 0, 1)      */
    v9x_u32 fog;            /* fog after the shader, by the fog factor    */
    /* 1.x only: the stages that are cubes, those whose tex and texbem    */
    /* divide by w (1.1 to 1.3), and PixelShader1xMaxValue's float bits,  */
    /* 0 for 1.0.                                                         */
    v9x_u32 cube;
    v9x_u32 projected;
    v9x_u32 max1x;
    v9x_u32 flat;           /* v0 and v1 a triangle's first corner's      */
};

/* The samplers a program looks up; of those, the ones whose lookup wants a
 * cube and a volume. A 1.x program declares none: cube is then the stages
 * whose lookup takes three coordinates, volume none. And constant buffer 0:
 * how many words, a multiple of four, and where in it the handles and the
 * fog colour are. */
struct v9x_ga102_ps20_samplers {
    v9x_u32 used;
    v9x_u32 cube;
    v9x_u32 volume;
    v9x_u32 words;
    v9x_u32 handle;
    v9x_u32 fog;
};
void v9x_ga102_ps20_scan(const V9X_SM_PROGRAM *program,
                         struct v9x_ga102_ps20_samplers *samplers);

/* The first needs->words of the constant buffer: the application's c_count
 * constants at c (fewer read as zero), the shader's own def over them. For a
 * 1.x program also its stages (none when null), and the constants held to
 * [-1, 1]; for a 3.0 one ints and bools, defi and defb over them. The rest of
 * those words is cleared. */
void v9x_ga102_ps20_constants(const V9X_SM_PROGRAM *program,
                              const struct v9x_ga102_ps20_samplers *needs,
                              const float (*c)[4], v9x_u32 c_count,
                              const V9X_SM_STAGES *stages,
                              const v9x_s32 (*ints)[4], const v9x_u32 *bools,
                              v9x_u32 out[V9X_GA102_PS20_C_MOST]);

/* V9X_STATUS_UNSUPPORTED for a program it does not take;
 * V9X_STATUS_INSUFFICIENT_MEMORY past max words. */
v9x_status v9x_ga102_ps20_build(v9x_u32 *words, v9x_u32 max,
                                const V9X_SM_PROGRAM *program,
                                const struct v9x_ga102_ps20_desc *desc,
                                struct v9x_ga102_program *out);

#endif
