#ifndef V9X_STARTUP_LOGO_H
#define V9X_STARTUP_LOGO_H

#include "velocity9x/r3d_abi.h"

#define V9X_STARTUP_LOGO_MS 2000ul
/* Clear, trails, two strips around 17 edges, face and glint. */
#define V9X_STARTUP_LOGO_MAX 128u

typedef struct v9x_startup_logo {
    V9X_R3D_ABI_VERTEX vertices[3u * V9X_STARTUP_LOGO_MAX];
    unsigned int triangles;
    /* Keep projection scratch off the calling game's HAL stack. */
    V9X_R3D_ABI_VERTEX rings[3][17];
} V9X_STARTUP_LOGO;

/* The first two triangles cover the screen in black. At the end of the
 * animation these are the whole frame, also used to clean the chain. */
void v9x_startup_logo_frame(V9X_STARTUP_LOGO *frame, v9x_u32 width,
                            v9x_u32 height, v9x_u32 elapsed_ms);

/* The caller supplies a zeroed draw with generation and either the
 * DirectDraw surface or the raw target set. Stop on the first refusal. */
int v9x_startup_logo_draw(const V9X_STARTUP_LOGO *frame,
                          V9X_R3D_ABI_DRAW *draw, V9X_R3D_DRAW_FN submit,
                          v9x_u32 width, v9x_u32 height);

#endif
