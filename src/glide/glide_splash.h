#ifndef V9X_GLIDE_SPLASH_H
#define V9X_GLIDE_SPLASH_H

#include "velocity9x/r3d_abi.h"

#define V9X_GLIDE_SPLASH_MS 2000ul
/* Clear, trails, two strips around 17 edges, face and glint. */
#define V9X_GLIDE_SPLASH_MAX 128u

typedef struct v9x_glide_splash {
    V9X_R3D_ABI_VERTEX vertices[3u * V9X_GLIDE_SPLASH_MAX];
    unsigned int triangles;
} V9X_GLIDE_SPLASH;

/* The first two triangles cover the screen in black. At the end of the
 * animation these are the whole frame, also used to clean the chain. */
void v9x_glide_splash_frame(V9X_GLIDE_SPLASH *frame, v9x_u32 width,
                            v9x_u32 height, v9x_u32 elapsed_ms);

#endif
