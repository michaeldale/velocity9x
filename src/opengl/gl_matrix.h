/*
 * The three matrix stacks of an OpenGL 1.1 context and the commands on them
 * (2.10.2): pure, no OS header, no C runtime. Part of V9X_GL_STATE; the
 * commands take the state so their errors land in its flag.
 *
 * Matrices are column-major, sixteen floats, element (row r, column c) at
 * index c * 4 + r, as glLoadMatrix takes them. Every command multiplies the
 * current matrix on the right: C = C * M.
 */
#ifndef VELOCITY9X_GL_MATRIX_H
#define VELOCITY9X_GL_MATRIX_H

#include "velocity9x/gl_types.h"

#define V9X_GL_MODELVIEW   0x1700u
#define V9X_GL_PROJECTION  0x1701u
#define V9X_GL_TEXTURE     0x1702u

#define V9X_GL_STACK_OVERFLOW  0x0503u
#define V9X_GL_STACK_UNDERFLOW 0x0504u

/* The minimum depths the specification requires (table 6.x), which is what
 * this implementation offers and what glGet will report. */
#define V9X_GL_MODELVIEW_DEPTH  32u
#define V9X_GL_PROJECTION_DEPTH 2u
#define V9X_GL_TEXTURE_DEPTH    2u

/* One texture matrix stack per texture unit (ARB_multitexture); equal to
 * gl_texture.h's V9X_GL_TEXTURE_UNITS, which gl_texture.c checks. */
#define V9X_GL_MATRIX_TEXTURE_UNITS 2u

typedef struct v9x_gl_matrix {
    GLfloat m[16];
} V9X_GL_MATRIX;

typedef struct v9x_gl_matrices {
    GLenum mode;
    V9X_GL_MATRIX modelview[V9X_GL_MODELVIEW_DEPTH];
    V9X_GL_MATRIX projection[V9X_GL_PROJECTION_DEPTH];
    V9X_GL_MATRIX texture[V9X_GL_MATRIX_TEXTURE_UNITS][V9X_GL_TEXTURE_DEPTH];
    /* The index of each stack's top. */
    unsigned int modelview_top;
    unsigned int projection_top;
    unsigned int texture_top[V9X_GL_MATRIX_TEXTURE_UNITS];
    /* The unit whose stack MatrixMode(TEXTURE) addresses: the active
     * texture unit, which the texture module sets on every change. */
    unsigned int texture_unit;
} V9X_GL_MATRICES;

/* Every stack one identity deep, mode MODELVIEW. */
void v9x_gl_matrices_init(V9X_GL_MATRICES *matrices);

/* C = A * B, column-major; `out` may alias neither input. */
void v9x_gl_matrix_multiply(V9X_GL_MATRIX *out, const V9X_GL_MATRIX *a,
                            const V9X_GL_MATRIX *b);

/* The top of a stack, read-only; `which` is one of the three modes, and
 * TEXTURE is the active unit's. */
const V9X_GL_MATRIX *v9x_gl_matrix_top(const V9X_GL_MATRICES *matrices,
                                       GLenum which);

/* The top of `unit`'s texture matrix stack, read-only. */
const V9X_GL_MATRIX *v9x_gl_matrix_texture(const V9X_GL_MATRICES *matrices,
                                           unsigned int unit);

/* Non-zero when `matrix` is the identity, exactly. */
int v9x_gl_matrix_is_identity(const V9X_GL_MATRIX *matrix);

/* Selects the unit MatrixMode(TEXTURE) addresses; an out-of-range unit is
 * ignored (the texture module refuses those first). */
void v9x_gl_matrices_texture_unit(V9X_GL_MATRICES *matrices,
                                  unsigned int unit);

#endif /* VELOCITY9X_GL_MATRIX_H */
