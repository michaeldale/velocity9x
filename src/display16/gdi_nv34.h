/*
 * GDI fills and copies on the GeForce FX 5200's engine (NV34), the nvidia
 * family's NV34 arm of the BitBlt dispatcher (gdi_accel.c): the channel
 * test and the submission it calls. The implementation is
 * src\display16\gdi_nv34.c, in NV34CODE with the builders it serves
 * (docs\plans\nvidia-nv34.md, Phase 6).
 */
#ifndef VELOCITY9X_GDI_NV34_H
#define VELOCITY9X_GDI_NV34_H

/* The display ABI header first: it brings in <windows.h>. */
#include "win9x_display_abi.h"
#include "velocity9x/nv34_2d.h"
#include "gdi_accel.h"

/* What v9x_gdi_nv34_submit did. */
#define V9X_GDI_NV34_FAILED     0u  /* nothing submitted; poison the arm */
#define V9X_GDI_NV34_DONE       1u
#define V9X_GDI_NV34_REFUSED    2u  /* not built; the DIB Engine draws it */

/*
 * What gate 5 makes of a ROP (v9x_gdi_nv34_classify): 0 for the plain fill
 * of BLACKNESS, WHITENESS or a solid PATCOPY (the colour from gdi_accel.c);
 * PLAIN_COPY for SRCCOPY; any other ROP is ROP_FILL or, when it reads the
 * source, ROP_COPY, with the ROP in the low byte.
 */
#define V9X_GDI_NV34_PLAIN_COPY 0x0001u
#define V9X_GDI_NV34_ROP_FILL   0x0100u
#define V9X_GDI_NV34_ROP_COPY   0x0200u

WORD V9X_NV34_FAR v9x_gdi_nv34_classify(WORD rop256,
                                        const V9X_DIB_BRUSH FAR *brush);

/*
 * Gate 8: build the class's operation on the screen surface at base,
 * pitch and surface_bytes, into op: the plain fill (colour the pixel
 * alone) or copy, or any other ROP through nv34_2d.c's v9x_nv34_build_rop
 * with the brush and the DC's DRAWMODE as its pattern. A copy reads the
 * screen at source_x, source_y. 1 when the builder takes it; 0 and nothing
 * built otherwise.
 */
WORD V9X_NV34_FAR v9x_gdi_nv34_prepare(DWORD base, DWORD pitch,
                                       DWORD surface_bytes,
                                       WORD bytes_per_pixel, WORD rop_class,
                                       WORD source_x, WORD source_y,
                                       WORD destination_x,
                                       WORD destination_y, WORD width,
                                       WORD height, DWORD color,
                                       const V9X_DIB_BRUSH FAR *brush,
                                       LPVOID draw_mode,
                                       struct v9x_nv34_op *op);

/*
 * The HAL's channel is live with its push buffer at video-memory offset
 * reserve: what eng_nv34.c's hold check reads. Reads only. 1 when live.
 */
WORD V9X_NV34_FAR v9x_gdi_nv34_live(DWORD reserve);

/*
 * One operation's words into the push buffer at reserve, at PFIFO's PUT,
 * as eng_nv34.c writes them. The engine must be idle (the caller waited):
 * GET is at PUT. A wrap to the buffer's start waits for idle itself.
 */
WORD V9X_NV34_FAR v9x_gdi_nv34_submit(DWORD reserve,
                                      const struct v9x_nv34_op *op);

/*
 * The DIB Engine's string bitmap, as gdi_accel.c's text callback describes
 * it in text (rows of width_bytes at bits, bit 7 leftmost, set bits
 * foreground, the clip inclusive), on a surface of rows scan lines, through
 * nv34_2d.c's v9x_nv34_build_expand: the opening built into op, then the
 * rows streamed into the push buffer at reserve. The engine must be idle
 * (the caller waited). REFUSED when the builder refuses it or it would not
 * fit in the buffer; FAILED when the submission did not complete.
 */
WORD V9X_NV34_FAR v9x_gdi_nv34_text(DWORD reserve, struct v9x_nv34_op *op,
                                    const V9X_GDI_TEXT_OP *text,
                                    const BYTE FAR *bits, WORD rows);

#endif
