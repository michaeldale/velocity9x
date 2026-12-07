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

/* What v9x_gdi_nv34_submit did. */
#define V9X_GDI_NV34_FAILED     0u  /* nothing submitted; poison the arm */
#define V9X_GDI_NV34_DONE       1u

/*
 * Gate 8: build a fill (copy 0, colour the pixel alone) or a screen copy
 * (copy 1) on the screen surface at base, pitch and surface_bytes, into
 * op. 1 when nv34_2d.c's builder takes it; 0 and nothing built otherwise.
 */
WORD V9X_NV34_FAR v9x_gdi_nv34_prepare(DWORD base, DWORD pitch,
                                       DWORD surface_bytes,
                                       WORD bytes_per_pixel, WORD copy,
                                       WORD source_x, WORD source_y,
                                       WORD destination_x,
                                       WORD destination_y, WORD width,
                                       WORD height, DWORD color,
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

#endif
