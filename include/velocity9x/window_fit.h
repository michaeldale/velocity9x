/*
 * Whether a full screen program's window still has the inside it had with a
 * frame (src\display32\ddhal_window.c asks; the answer is pure).
 *
 * MEASURED with D9WIN on the HD 5450 (2027-01-01): Direct3D 9 takes the frame
 * off a program's window by changing its style, and has the window laid over
 * the desktop before it sets the mode. The mode set then resizes it, and with
 * that Windows works out its inside again - but at the desktop's own width and
 * height nothing is resized, and a window 1024 x 768 keeps an inside of
 * 1016 x 741. GTA San Andreas believes that and quits
 * (docs\issues\2027-01-01-cezanne-gta-sa-quits-at-the-desktops-size.md).
 */
#ifndef VELOCITY9X_WINDOW_FIT_H
#define VELOCITY9X_WINDOW_FIT_H

#include "velocity9x/types.h"

/* WS_CAPTION (a border and a title) and WS_THICKFRAME, winuser.h. */
#define V9X_WINDOW_FRAME_STYLES 0x00c40000ul

/*
 * 1 when the window has no frame by its style, lies over exactly the whole
 * screen, and its inside is smaller than itself all the same. Width and
 * height are the window's, inside_width and inside_height its client area's.
 */
v9x_u32 v9x_window_inside_stale(v9x_u32 style, v9x_s32 left, v9x_s32 top,
                                v9x_s32 width, v9x_s32 height,
                                v9x_s32 inside_width, v9x_s32 inside_height,
                                v9x_s32 screen_width, v9x_s32 screen_height);

#endif
