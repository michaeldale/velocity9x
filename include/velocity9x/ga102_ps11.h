/*
 * DirectX 8 pixel shaders, 1.0 to 1.3, as GA102 (GeForce RTX 3080) pixel
 * programs: the parsed shader (ps11.h) to a shader header and the
 * instructions of ga102_shader.h. Pure arithmetic, no I/O. Slice 1 of
 * docs\plans\nvidia-ga102-dx8-dx9.md.
 *
 * The host test runs every program in a model of the instructions and
 * holds it to the reference interpreter (d3d_ps11_ref.c).
 */
#ifndef VELOCITY9X_GA102_PS11_H
#define VELOCITY9X_GA102_PS11_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/ga102_3d.h"
#include "velocity9x/ps11.h"

/* The varyings the program reads, all perspective: diffuse, specular, then
 * coordinate sets 0 to 3, four floats each. Specular's alpha is the fog
 * factor. */
#define V9X_GA102_PS11_ATTR_DIFFUSE   V9X_GA102_ATTR_GENERIC(0ul)
#define V9X_GA102_PS11_ATTR_SPECULAR  V9X_GA102_ATTR_GENERIC(1ul)
#define V9X_GA102_PS11_ATTR_COORDS(n) V9X_GA102_ATTR_GENERIC(2ul + (n))

/* Constant buffer 0, in words: a texture handle a stage, c0-c7, the stages'
 * bump matrices, their luminance scale and offset, and the fog colour. The
 * handles and the fog colour are the caller's to fill. */
#define V9X_GA102_PS11_C_HANDLE       0ul
#define V9X_GA102_PS11_C_CONST        4ul
#define V9X_GA102_PS11_C_BUMP         36ul
#define V9X_GA102_PS11_C_LUMINANCE    52ul
#define V9X_GA102_PS11_C_FOG          60ul
#define V9X_GA102_PS11_C_WORDS        64ul

/* What of the draw the program depends on; bit N of a mask is stage N. */
struct v9x_ga102_ps11_desc {
    v9x_u32 cube;
    v9x_u32 projected;
    v9x_u32 unbound;         /* reads (0, 0, 0, 1) */
    v9x_u32 fog;             /* blend to the fog colour after the shader */
    v9x_u32 flat;            /* v0 and v1 a triangle's first corner's, but
                              * for v1's alpha, the fog */
};

/*
 * Header and code into words. V9X_STATUS_UNSUPPORTED for a bump lookup
 * into a cube, which Direct3D does not define;
 * V9X_STATUS_INSUFFICIENT_MEMORY when max words do not hold it.
 */
v9x_status v9x_ga102_ps11_build(v9x_u32 *words, v9x_u32 max,
                                const V9X_PS11_PROGRAM *shader,
                                const struct v9x_ga102_ps11_desc *desc,
                                struct v9x_ga102_program *program);

/* The constants of a draw, zero where the caller fills them in. */
void v9x_ga102_ps11_constants(const V9X_PS11_PROGRAM *shader,
                              const V9X_PS11_ENV *env,
                              v9x_u32 out[V9X_GA102_PS11_C_WORDS]);

#endif
