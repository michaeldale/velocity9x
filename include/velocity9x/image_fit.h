#ifndef VELOCITY9X_IMAGE_FIT_H
#define VELOCITY9X_IMAGE_FIT_H

/*
 * Where a mode's picture goes when the display controller sends the monitor
 * a larger one (docs\plans\ati-image-size.md): the border round it, from the
 * registers of a DCE 4 to 11 display controller. Pure and host-tested; the
 * reads and the two writes are src\chipsets\ati\dce_fit16.c's.
 */
#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"

/* A border: EXT_OVERSCAN_LEFT_RIGHT and _TOP_BOTTOM hold left or top in
 * their high half and right or bottom in the low. */
struct v9x_image_border {
    v9x_u16 left;
    v9x_u16 right;
    v9x_u16 top;
    v9x_u16 bottom;
};

/* The controller as read. */
struct v9x_image_fit_state {
    v9x_u32 crtc_control;       /* 6E70h */
    v9x_u32 h_blank;            /* 6E04h: end 29:16, start 13:0 */
    v9x_u32 v_blank;            /* 6E34h, the same */
    v9x_u32 viewport_start;     /* 6D70h */
    v9x_u32 viewport_size;      /* 6D74h: width 31:16, height 15:0 */
};

/*
 * The largest picture of the mode's own shape inside active_width by
 * active_height, centred; an odd pixel over goes right or down. The sizes
 * that filled a 4:3 screen with pixels that were not square, 320, 640 or 720
 * wide and 400 lines or fewer, are given 4:3. V9X_FALSE, with nothing
 * written to *border, for a size of 0, past 4096, or more than four times
 * as long one way as the other.
 */
v9x_u16 V9X_LEAF_FAR v9x_image_fit(v9x_u16 active_width,
                                   v9x_u16 active_height,
                                   v9x_u16 width, v9x_u16 height,
                                   struct v9x_image_border *border);

/*
 * The same from the registers. V9X_FALSE too for a controller that is off, a
 * viewport that does not start at 0, or a mode larger than what is sent:
 * the border is then to be left as the BIOS set it.
 */
v9x_u16 V9X_LEAF_FAR v9x_image_fit_registers(
    const struct v9x_image_fit_state *state,
    struct v9x_image_border *border);

#endif /* VELOCITY9X_IMAGE_FIT_H */
