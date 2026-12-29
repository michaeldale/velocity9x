/*
 * Which plain copies the Blt callback takes, by their flags.
 *
 * From DDI 8 on the DirectX runtime marks every copy that shows a window's
 * frame with DDBLT_PRESENTATION, and the frame's last one with
 * DDBLT_LAST_PRESENTATION too; no application sets either (ddraw.h). Both
 * were unknown flags here, so each such copy was declined and DirectDraw
 * read the frame out of video memory with the CPU: Hitman 2 in a window went
 * from 58 frames a second to under one when the RTX 3080 was offered
 * DirectX 8 (docs\issues\2026-12-29-ddi8-windowed-presents-by-the-cpu.md).
 *
 * The runtime leaves it to the driver that no more than three frames wait in
 * the card, and tells one that cannot count them to queue none. That is
 * v9x_blt_copy_ends_frame: everything drawn before is waited for, then the
 * copy is given to the engine.
 */
#ifndef VELOCITY9X_BLT_PRESENT_H
#define VELOCITY9X_BLT_PRESENT_H

#include "velocity9x/types.h"

/* Every flag a copy may carry: DDBLT_ASYNC, KEYSRC, KEYSRCOVERRIDE, ROP,
 * WAIT, DONOTWAIT, PRESENTATION and LAST_PRESENTATION. ddhal_core.c holds it
 * to win9x_ddraw_abi.h's, which needs Windows' types and so is not included
 * here. */
#define V9X_BLT_COPY_FLAGS 0x39038200ul

/*
 * Nonzero for a copy the callback may do. clipped and rects are the
 * callback's IsClipped and dwRectCnt: the copy is done to the whole
 * destination rectangle, so a presentation that lists more than one piece of
 * it, a window partly covered by others, is DirectDraw's.
 */
int v9x_blt_copy_accepted(v9x_u32 flags, v9x_u32 clipped, v9x_u32 rects);

/* Nonzero for the last copy of a frame. */
int v9x_blt_copy_ends_frame(v9x_u32 flags);

#endif
