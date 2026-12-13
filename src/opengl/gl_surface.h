/*
 * The ICD's DirectDraw side (gl_surface.c): the device - DirectDraw, the
 * HAL's render interface and its description - and one drawable per window
 * with its back and depth surfaces. Shared by the ICD's two platform files
 * only; it names no Windows type, so gl_icd.c's GL code and this contract
 * stay readable without <windows.h> (the window is a void pointer here).
 *
 * Everything here runs under the ICD's critical section, taken by
 * gl_icd.c; nothing here takes the Win16 mutex, which the HAL takes inside
 * each interface call.
 */
#ifndef VELOCITY9X_GL_SURFACE_H
#define VELOCITY9X_GL_SURFACE_H

#include "velocity9x/types.h"
#include "velocity9x/r3d_abi.h"
#include "gl_texture.h"

typedef struct v9x_gl_drawable V9X_GL_DRAWABLE;

/* Open the device once per process: DirectDraw first, because the HAL's
 * DriverInit runs when DirectDraw starts, then LoadLibrary of V9XHAL.DLL,
 * which returns the shared instance, then negotiation and describe. Zero
 * when any step fails; the ICD then offers no pixel format. */
int v9x_gl_device_open(void);
const V9X_R3D_INTERFACE *v9x_gl_device_interface(void);
const V9X_R3D_ABI_DESCRIBE *v9x_gl_device_description(void);
/* describe again - after STALE, a mode change - and drop every drawable's
 * surfaces so they are made again in the new mode. */
int v9x_gl_device_redescribe(void);
/* The target layout the pixel formats offer: V9X_R3D_ABI_FORMAT_RGB565,
 * _XRGB1555 or _XRGB8888, or zero for none. */
v9x_u32 v9x_gl_device_format(void);

/* The depth cell a window's pixel format asked for, 16 or 32, whether a
 * stencil in it (formats 3 and 4), and whether alpha bits in the colour
 * buffer (format 4), recorded when the format is set and used when its
 * surfaces are next made. Zero when no drawable can be had for the
 * window. */
int v9x_gl_drawable_set_depth(void *window, v9x_u32 depth_cell,
                              v9x_u32 stencil, v9x_u32 alpha);
/* The bits of stencil the drawable's depth buffer holds: describe's
 * stencil_bits when it was made with one, else 0. */
v9x_u32 v9x_gl_drawable_stencil_bits(const V9X_GL_DRAWABLE *drawable);
/* The bits of alpha its back buffer holds: 8 when it was made A8R8G8B8,
 * else 0. */
v9x_u32 v9x_gl_drawable_alpha_bits(const V9X_GL_DRAWABLE *drawable);
/* The bits of depth a drawable's depth buffer holds: 16, or the describe's
 * depth32_bits for a 32-bit cell. */
v9x_u32 v9x_gl_drawable_depth_bits(const V9X_GL_DRAWABLE *drawable);

/* The drawable for a window, made on first use, its surfaces sized to the
 * client area and remade when that has changed. `resized` is set non-zero
 * when the surfaces were (re)made. Null when the surfaces cannot be made. */
V9X_GL_DRAWABLE *v9x_gl_drawable_bind(void *window, int *resized);
/* After the HAL refused the drawable's surfaces as a target: made again
 * wider than the window, once per size, everything GL sees unchanged.
 * Non-zero when they were; the caller then names them again and retries. */
int v9x_gl_drawable_pad(V9X_GL_DRAWABLE *drawable);
void v9x_gl_drawable_size(const V9X_GL_DRAWABLE *drawable,
                          v9x_u32 *width, v9x_u32 *height);
/* The IDirectDrawSurface pointers the render interface names. */
void *v9x_gl_drawable_back(const V9X_GL_DRAWABLE *drawable);
void *v9x_gl_drawable_depth(const V9X_GL_DRAWABLE *drawable);
/*
 * The front buffer as a surface the engine can draw: made on first use as
 * a copy of what the window shows, and kept equal to it by every present,
 * which copies the back buffer into it too. Null when it cannot be made.
 * show_front puts it on the window through the clipper, which is how a
 * draw to GL_FRONT becomes visible. front_existing does not make one.
 */
void *v9x_gl_drawable_front(V9X_GL_DRAWABLE *drawable);
void *v9x_gl_drawable_front_existing(const V9X_GL_DRAWABLE *drawable);
int v9x_gl_drawable_show_front(V9X_GL_DRAWABLE *drawable);
/* A successful geometry submission to this drawable's back buffer. */
void v9x_gl_drawable_note_draw(V9X_GL_DRAWABLE *drawable);
/* SwapBuffers: the back buffer to the window's client area through its
 * clipper. Non-zero on success. */
int v9x_gl_drawable_present(V9X_GL_DRAWABLE *drawable);
/* The back buffer for the CPU: a DirectDraw Lock, whose HAL side drains
 * the engine first, so completed rendering is visible. Row 0 is the top.
 * Zero when the surface is lost or cannot be locked; every successful
 * lock is paired with an unlock before the ICD returns to the caller. */
int v9x_gl_drawable_lock(V9X_GL_DRAWABLE *drawable, int front,
                         const void **pixels, v9x_u32 *pitch);
void v9x_gl_drawable_unlock(V9X_GL_DRAWABLE *drawable, int front);
/*
 * A texture the engine samples from video memory: a DirectDraw texture of
 * `width` by `height`, `levels` levels (a mip chain when more than one), in
 * V9X_R3D_ABI_FORMAT_* `format`. Null when DirectDraw or the HAL's
 * placement refuses it. Upload copies each level of `source` (level 0
 * first, the interface's CPU description) through a Lock; the Lock's HAL
 * side drains the engine first, so no queued draw reads a half-written
 * texture. With `to_1555` each texel is written as ARGB1555: from RGB565
 * with alpha one (V9X_GL_TO_1555_FROM_565, v9x_gl_tex_565_to_1555), or
 * from ARGB4444 (V9X_GL_TO_1555_FROM_4444, v9x_gl_tex_4444_to_1555). Zero
 * when a level
 * cannot be locked.
 */
void *v9x_gl_hwtex_create(v9x_u32 width, v9x_u32 height, v9x_u32 levels,
                          v9x_u32 format);
int v9x_gl_hwtex_upload(void *surface, v9x_u32 levels,
                        const V9X_R3D_ABI_LEVEL *source, int to_1555);
/*
 * A cube map copy through IDirectDraw7 (slice 4b of docs\plans\
 * opengl-doom3-arb-path.md): six faces of `edge`, `levels` each, in a
 * 16-bit layout v9x_gl_hwtex_pixel_format takes; null when DirectDraw 7
 * or the HAL refuses it (logged). v9x_gl_hwtex_upload_cube fills every
 * face whole: `faces` holds face f's level i at f * levels + i, faces in
 * +X, -X, +Y, -Y, +Z, -Z order, each level's layout the copy's own (no
 * conversion). Release and lost checks are the 2D copy's functions.
 */
void *v9x_gl_hwtex_create_cube(v9x_u32 edge, v9x_u32 levels, v9x_u32 format);
int v9x_gl_hwtex_upload_cube(void *surface, v9x_u32 levels,
                             const V9X_R3D_ABI_LEVEL *faces);
/*
 * The same for a copy already filled, refilling only `rects[level]` of each
 * level and not locking a level whose rectangle is empty. Each rectangle is
 * inside its level. Zero when a level it needs cannot be locked.
 */
int v9x_gl_hwtex_upload_rects(void *surface, v9x_u32 levels,
                              const V9X_R3D_ABI_LEVEL *source,
                              const V9X_GL_TEXRECT *rects, int to_1555);
void v9x_gl_hwtex_release(void *surface);
/* Whether DirectDraw has taken the surface's video memory back
 * (DDERR_SURFACELOST): its address is gone, so it must be made again. */
int v9x_gl_hwtex_lost(void *surface);
/* The drawable for a window if one exists, without making or resizing. */
V9X_GL_DRAWABLE *v9x_gl_drawable_find(void *window);

/* The ICD's log, in gl_icd.c. */
void v9x_gl_log(const char *text);
void v9x_gl_log3(const char *format, v9x_u32 a, v9x_u32 b, v9x_u32 c);

#endif /* VELOCITY9X_GL_SURFACE_H */
