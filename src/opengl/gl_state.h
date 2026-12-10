/*
 * OpenGL 1.1 context state the ICD keeps per context, and the pure
 * operations on it (docs\plans\opengl-1.1-icd.md, Phases 3 and 4).
 *
 * No OS header and no render-interface call: every function here reads and
 * writes a V9X_GL_STATE and, where a GL command produces work, fills a
 * project-owned description of it that the platform file (gl_icd.c) hands
 * to the HAL. So each command's errors, defaults and arithmetic are host
 * tests (tests\host\test_gl_state.c).
 *
 * Errors follow the specification's model (2.5): a command that fails sets
 * the error flag only if it is clear, and has no other effect; glGetError
 * returns the flag and clears it.
 */
#ifndef VELOCITY9X_GL_STATE_H
#define VELOCITY9X_GL_STATE_H

#include "velocity9x/types.h"
#include "velocity9x/gl_types.h"
#include "gl_matrix.h"

/* The values this file names, as <GL/gl.h> numbers them; V9X_ so the ICD
 * can include both. */
#define V9X_GL_NO_ERROR           0x0000u
#define V9X_GL_INVALID_ENUM       0x0500u
#define V9X_GL_INVALID_VALUE      0x0501u
#define V9X_GL_INVALID_OPERATION  0x0502u
#define V9X_GL_OUT_OF_MEMORY      0x0505u

/* glClear's buffers, which are also glPushAttrib's groups of those names,
 * and the rest of the attribute groups (table 6.30). */
#define V9X_GL_CURRENT_BIT         0x00000001u
#define V9X_GL_POINT_BIT           0x00000002u
#define V9X_GL_LINE_BIT            0x00000004u
#define V9X_GL_POLYGON_BIT         0x00000008u
#define V9X_GL_POLYGON_STIPPLE_BIT 0x00000010u
#define V9X_GL_PIXEL_MODE_BIT      0x00000020u
#define V9X_GL_LIGHTING_BIT        0x00000040u
#define V9X_GL_FOG_BIT             0x00000080u
#define V9X_GL_DEPTH_BUFFER_BIT   0x00000100u
#define V9X_GL_ACCUM_BUFFER_BIT   0x00000200u
#define V9X_GL_STENCIL_BUFFER_BIT 0x00000400u
/* glStencilFunc's range (NEVER to ALWAYS, the depth test's enums) and
 * glStencilOp's six ops. ZERO is the GL_ZERO token. */
#define V9X_GL_STENCIL_NEVER  0x0200u
#define V9X_GL_STENCIL_ALWAYS 0x0207u
#define V9X_GL_STENCIL_ZERO   0x0000u
#define V9X_GL_KEEP           0x1E00u
#define V9X_GL_REPLACE        0x1E01u
#define V9X_GL_INCR           0x1E02u
#define V9X_GL_DECR           0x1E03u
#define V9X_GL_INVERT         0x150Au
#define V9X_GL_VIEWPORT_BIT        0x00000800u
#define V9X_GL_TRANSFORM_BIT       0x00001000u
#define V9X_GL_ENABLE_BIT          0x00002000u
#define V9X_GL_COLOR_BUFFER_BIT   0x00004000u
#define V9X_GL_HINT_BIT            0x00008000u
#define V9X_GL_EVAL_BIT            0x00010000u
#define V9X_GL_LIST_BIT            0x00020000u
#define V9X_GL_TEXTURE_BIT         0x00040000u
#define V9X_GL_SCISSOR_BIT         0x00080000u

#define V9X_GL_DITHER             0x0BD0u
#define V9X_GL_DEPTH_TEST         0x0B71u
#define V9X_GL_SCISSOR_TEST       0x0C11u

/* The target layouts a context can be made current on, numbered as the
 * render interface numbers them. */
#define V9X_GL_TARGET_RGB565   1ul
#define V9X_GL_TARGET_XRGB1555 2ul
/* A 32 bpp desktop's (docs\plans\32bpp-acceleration-and-3d.md, Phase 4). */
#define V9X_GL_TARGET_XRGB8888 5ul

/*
 * Every capability glEnable accepts in OpenGL 1.1 (table 6.x and the
 * command descriptions), and GL 1.2's RESCALE_NORMAL: 61 of them, one flag
 * each - the client arrays go
 * through glEnableClientState, not here. Kept as an index into
 * a table rather than a bitfield per name, so glIsEnabled and push/pop can
 * treat them uniformly when those arrive.
 */
#define V9X_GL_CAP_COUNT 61u

typedef struct v9x_gl_state {
    GLenum error;
    /* Non-zero between glBegin and glEnd; most commands are then errors. */
    int in_begin;
    /* The drawable the context is current on: its size in pixels and the
     * layout of its colour buffer. Set by the platform file on every
     * DrvSetContext and resize. */
    v9x_u32 drawable_width;
    v9x_u32 drawable_height;
    v9x_u32 target_format;
    /* Bits of depth its depth buffer holds: 16, or the deeper format's 24
     * or 32 (the describe's depth32_bits). */
    v9x_u32 depth_bits;
    GLfloat clear_color[4];
    GLdouble clear_depth;
    GLint viewport[4];
    GLint scissor[4];
    GLboolean color_mask[4];
    GLboolean depth_mask;
    GLboolean caps[V9X_GL_CAP_COUNT];
    V9X_GL_MATRICES matrices;
    /* Held state the rasterizer does not act on yet, kept exactly so the
     * queries answer what was set: hints (PERSPECTIVE_CORRECTION, POINT,
     * LINE, POLYGON smooth, FOG, in that order), polygon mode per face,
     * the draw and read buffers, line width and point size. */
    GLenum hints[5];
    GLenum polygon_mode[2];
    GLenum draw_buffer;
    GLenum read_buffer;
    GLfloat line_width;
    GLfloat point_size;
    /* glIndexMask and glClearIndex (4.2.2, 4.2.3), held for queries:
     * there is no colour-index pixel format for them to act on. */
    GLuint index_mask;
    GLfloat clear_index;
    /* glClearStencil (4.2.3), written by a clear only where the pixel
     * format has a stencil buffer. */
    GLint clear_stencil;
    /*
     * The stencil test and write mask (4.1.4, 4.2.2; docs\plans\
     * stencil-buffers.md step 9): glStencilFunc's function, reference and
     * value mask, glStencilOp's three ops as GL enums, glStencilMask. The
     * buffer's bits are stencil_bits: 8 for the D24S8 pixel format, 0 for
     * every other, and then the test passes and nothing is written.
     */
    GLenum stencil_func;
    GLint stencil_ref;
    GLuint stencil_value_mask;
    GLenum stencil_fail;
    GLenum stencil_zfail;
    GLenum stencil_zpass;
    GLuint stencil_write_mask;
    v9x_u32 stencil_bits;
    /* The colour buffer's alpha bits: 8 for the A8R8G8B8 pixel format
     * (render ABI 10, docs\plans\opengl-doom3-arb-path.md step 3), 0 for
     * every other, whose alpha reads as one and is never written. */
    v9x_u32 alpha_bits;
    /* The attribute stacks' depths (gl_attrib.c), here for the queries. */
    v9x_u32 attrib_depth;
    v9x_u32 client_attrib_depth;
} V9X_GL_STATE;

#define V9X_GL_DONT_CARE 0x1100u
#define V9X_GL_FASTEST   0x1101u
#define V9X_GL_NICEST    0x1102u
#define V9X_GL_POINT     0x1B00u
#define V9X_GL_LINE      0x1B01u
#define V9X_GL_FILL      0x1B02u
#define V9X_GL_FRONT_LEFT  0x0400u
#define V9X_GL_BACK_LEFT   0x0402u
#define V9X_GL_FRONT_BUFFER 0x0404u
#define V9X_GL_BACK_BUFFER  0x0405u

/*
 * A clear the HAL can execute: rectangles already in surface rows (top
 * down), colour packed so that the render interface's truncation to the
 * target's bits lands exactly on the GL conversion (2.13.9: round
 * c * (2^m - 1)), and depth on the interface's 24-bit full scale, which
 * the HAL narrows or widens to the buffer's own (r3d_abi.h, ABI 6).
 */
#define V9X_GL_CLEAR_RED   1ul
#define V9X_GL_CLEAR_GREEN 2ul
#define V9X_GL_CLEAR_BLUE  4ul
/* With alpha bits only; the interface's V9X_R3D_ABI_WRITE_ALPHA. */
#define V9X_GL_CLEAR_ALPHA 8ul

typedef struct v9x_gl_clear_plan {
    v9x_u32 clear_color;
    v9x_u32 clear_depth;
    v9x_u32 color_value;        /* 0xAARRGGBB, alpha 0 without alpha bits */
    v9x_u32 depth_value;        /* 0..0xFFFFFF */
    v9x_u32 write_mask;         /* V9X_GL_CLEAR_* */
    v9x_u32 rect_left;
    v9x_u32 rect_top;
    v9x_u32 rect_right;
    v9x_u32 rect_bottom;
    /* The stencil part, with a stencil buffer only: the value and the
     * write mask as the buffer's bits hold them. */
    v9x_u32 clear_stencil;
    v9x_u32 stencil_value;
    v9x_u32 stencil_write_mask;
} V9X_GL_CLEAR_PLAN;

/* The initial state of a new context (2.x and the state tables): clear
 * colour 0,0,0,0, clear depth 1, masks all true, DITHER the only enabled
 * capability, viewport and scissor the drawable once it is known. */
void v9x_gl_state_init(V9X_GL_STATE *state);

/* The drawable changed (first bind, or a resize). The first bind also sets
 * the viewport and scissor boxes to it, as 2.10.1 and 4.1.2 say. */
void v9x_gl_state_drawable(V9X_GL_STATE *state, v9x_u32 width,
                           v9x_u32 height, v9x_u32 target_format,
                           int first_bind);
/* The bits of depth the drawable's depth buffer holds, as GL_DEPTH_BITS
 * reports and polygon offset steps; 16 until set. */
void v9x_gl_state_depth_bits(V9X_GL_STATE *state, v9x_u32 depth_bits);

/* Record an error, keeping an earlier one (2.5). */
void v9x_gl_state_error(V9X_GL_STATE *state, GLenum error);
/*
 * Called with every error v9x_gl_state_error is given, recorded or not,
 * when non-null: the ICD names the command that raised it in V9XGL.LOG
 * (gl_icd.c). Null in the host tests, where this module stays pure.
 */
extern void (*v9x_gl_error_hook)(GLenum error);
/* glGetError. */
GLenum v9x_gl_state_get_error(V9X_GL_STATE *state);

void v9x_gl_state_clear_color(V9X_GL_STATE *state, GLclampf red,
                              GLclampf green, GLclampf blue, GLclampf alpha);
void v9x_gl_state_clear_depth(V9X_GL_STATE *state, GLclampd depth);
void v9x_gl_state_viewport(V9X_GL_STATE *state, GLint x, GLint y,
                           GLsizei width, GLsizei height);
void v9x_gl_state_scissor(V9X_GL_STATE *state, GLint x, GLint y,
                          GLsizei width, GLsizei height);
void v9x_gl_state_color_mask(V9X_GL_STATE *state, GLboolean red,
                             GLboolean green, GLboolean blue,
                             GLboolean alpha);
void v9x_gl_state_depth_mask(V9X_GL_STATE *state, GLboolean flag);
void v9x_gl_state_enable(V9X_GL_STATE *state, GLenum cap, int enable);
GLboolean v9x_gl_state_is_enabled(V9X_GL_STATE *state, GLenum cap);
/* The same flag for the implementation's own use - the pipeline reads it
 * between glBegin and glEnd, where glIsEnabled itself is an error. Zero
 * for an unknown cap, with nothing recorded. */
GLboolean v9x_gl_state_cap(const V9X_GL_STATE *state, GLenum cap);

/*
 * glClear(mask): non-zero when there is work, with `plan` describing it;
 * zero when the command was an error (recorded) or has nothing to write.
 * The accumulation bit is legal and does nothing, no pixel format having
 * that buffer; the stencil bit likewise without stencil_bits (4.2.3).
 */
int v9x_gl_state_clear(V9X_GL_STATE *state, GLbitfield mask,
                       int has_depth, V9X_GL_CLEAR_PLAN *plan);

/* The matrix commands (2.10.2), in gl_matrix.c. Each is INVALID_OPERATION
 * between glBegin and glEnd. */
void v9x_gl_state_matrix_mode(V9X_GL_STATE *state, GLenum mode);
void v9x_gl_state_load_identity(V9X_GL_STATE *state);
void v9x_gl_state_load_matrix(V9X_GL_STATE *state, const GLfloat *m);
void v9x_gl_state_mult_matrix(V9X_GL_STATE *state, const GLfloat *m);
void v9x_gl_state_translate(V9X_GL_STATE *state, GLfloat x, GLfloat y,
                            GLfloat z);
void v9x_gl_state_scale(V9X_GL_STATE *state, GLfloat x, GLfloat y,
                        GLfloat z);
void v9x_gl_state_rotate(V9X_GL_STATE *state, GLfloat angle, GLfloat x,
                         GLfloat y, GLfloat z);
void v9x_gl_state_frustum(V9X_GL_STATE *state, GLdouble left,
                          GLdouble right, GLdouble bottom, GLdouble top,
                          GLdouble near_plane, GLdouble far_plane);
void v9x_gl_state_ortho(V9X_GL_STATE *state, GLdouble left, GLdouble right,
                        GLdouble bottom, GLdouble top, GLdouble near_plane,
                        GLdouble far_plane);
void v9x_gl_state_push_matrix(V9X_GL_STATE *state);
void v9x_gl_state_pop_matrix(V9X_GL_STATE *state);

/* Held state (5.6, 3.5.4, 4.2.1, 3.4, 3.3): stored and queryable, each
 * with its enum and value errors. The draw and read buffers take the
 * buffers a double-buffered format has: FRONT, BACK, LEFT, FRONT_LEFT,
 * BACK_LEFT, FRONT_AND_BACK (draw only) and NONE (draw only); a right or
 * auxiliary buffer is INVALID_OPERATION, which is the error for a buffer
 * the format lacks. */
void v9x_gl_state_hint(V9X_GL_STATE *state, GLenum target, GLenum mode);
void v9x_gl_state_polygon_mode(V9X_GL_STATE *state, GLenum face,
                               GLenum mode);
void v9x_gl_state_draw_buffer(V9X_GL_STATE *state, GLenum buffer);
void v9x_gl_state_read_buffer(V9X_GL_STATE *state, GLenum buffer);

/* The colour buffers a draw or clear writes, V9X_GL_DRAW_* bits (4.2.1):
 * FRONT and FRONT_LEFT the front, BACK and BACK_LEFT the back, LEFT and
 * FRONT_AND_BACK both, NONE neither. */
#define V9X_GL_DRAW_FRONT 1u
#define V9X_GL_DRAW_BACK  2u
unsigned int v9x_gl_state_draw_targets(const V9X_GL_STATE *state);
/* Non-zero when glReadPixels reads the front buffer: FRONT, LEFT and
 * FRONT_LEFT (4.3.2); BACK and BACK_LEFT read the back. */
int v9x_gl_state_reads_front(const V9X_GL_STATE *state);
void v9x_gl_state_line_width(V9X_GL_STATE *state, GLfloat width);
void v9x_gl_state_point_size(V9X_GL_STATE *state, GLfloat size);
/* Initially all ones and 0. INVALID_OPERATION inside Begin/End. */
void v9x_gl_state_index_mask(V9X_GL_STATE *state, GLuint mask);
void v9x_gl_state_clear_index(V9X_GL_STATE *state, GLfloat index);
/* Initially 0. INVALID_OPERATION inside Begin/End. */
void v9x_gl_state_clear_stencil(V9X_GL_STATE *state, GLint s);
/* glStencilFunc, glStencilOp and glStencilMask (4.1.4, 4.2.2):
 * INVALID_ENUM for a function or op GL 1.1 does not name, nothing set;
 * INVALID_OPERATION between glBegin and glEnd. */
void v9x_gl_state_stencil_func(V9X_GL_STATE *state, GLenum func, GLint ref,
                               GLuint mask);
void v9x_gl_state_stencil_op(V9X_GL_STATE *state, GLenum fail, GLenum zfail,
                             GLenum zpass);
void v9x_gl_state_stencil_mask(V9X_GL_STATE *state, GLuint mask);
/* The drawable's stencil bits, from its pixel format: 8 or 0. */
void v9x_gl_state_stencil_bits(V9X_GL_STATE *state, v9x_u32 bits);
void v9x_gl_state_alpha_bits(V9X_GL_STATE *state, v9x_u32 bits);

/*
 * For glPopAttrib: every capability in an attribute group `mask` names
 * takes its value from `saved`, the caps array as it was at the push.
 * ENABLE_BIT names them all; each other group names its own (table 6.30:
 * ALPHA_TEST, BLEND, DITHER and the logic ops COLOR_BUFFER; FOG FOG;
 * CULL_FACE and the polygon smooth, stipple and offsets POLYGON; and so
 * on).
 */
void v9x_gl_state_restore_caps(V9X_GL_STATE *state, const GLboolean *saved,
                               GLbitfield mask);

#endif /* VELOCITY9X_GL_STATE_H */
