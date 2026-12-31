/*
 * How a mode's picture sits in a larger one (velocity9x\image_fit.h).
 *
 * LEAFCODE (leaf16.h) in the ati family: the 16-bit multiply and divide are
 * the inline ones, whose bounds v9x_image_fit's limits prove.
 */
#include "velocity9x/image_fit.h"

/* No size here is past it, and with V9X_FIT_LONGEST no quotient below is
 * past 16384, which the 16-bit divide has to hold. */
#define V9X_FIT_SIZE_MAX        ((v9x_u16)4096u)
#define V9X_FIT_LONGEST         ((v9x_u16)4u)

/* The sizes made for a 4:3 screen with pixels that are not square. */
#define V9X_FIT_OLD_HEIGHT_MAX  ((v9x_u16)400u)

#define V9X_FIT_ENABLED         0x00000001ul
#define V9X_FIT_BLANK_MASK      ((v9x_u16)0x3fffu)

static v9x_u16 v9x_fit_shape_known(v9x_u16 width, v9x_u16 height)
{
    if (width == 0u || height == 0u || width > V9X_FIT_SIZE_MAX ||
        height > V9X_FIT_SIZE_MAX) {
        return V9X_FALSE;
    }
    return width <= (v9x_u16)(height * V9X_FIT_LONGEST) &&
           height <= (v9x_u16)(width * V9X_FIT_LONGEST) ? V9X_TRUE
                                                        : V9X_FALSE;
}

v9x_u16 V9X_LEAF_FAR v9x_image_fit(v9x_u16 active_width,
                                   v9x_u16 active_height,
                                   v9x_u16 width, v9x_u16 height,
                                   struct v9x_image_border *border)
{
    v9x_u16 fitted;
    v9x_u16 spare;

    if (v9x_fit_shape_known(active_width, active_height) == V9X_FALSE ||
        v9x_fit_shape_known(width, height) == V9X_FALSE) {
        return V9X_FALSE;
    }
    if (height <= V9X_FIT_OLD_HEIGHT_MAX &&
        (width == 320u || width == 640u || width == 720u)) {
        width = 4u;
        height = 3u;
    }

    border->left = 0u;
    border->right = 0u;
    border->top = 0u;
    border->bottom = 0u;

    /* As tall as the whole, if that is not too wide; else as wide. */
    fitted = V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16(active_height, width), height);
    if (fitted <= active_width) {
        spare = (v9x_u16)(active_width - fitted);
        border->left = (v9x_u16)(spare >> 1);
        border->right = (v9x_u16)(spare - border->left);
        return V9X_TRUE;
    }
    fitted = V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16(active_width, height), width);
    spare = (v9x_u16)(active_height - fitted);
    border->top = (v9x_u16)(spare >> 1);
    border->bottom = (v9x_u16)(spare - border->top);
    return V9X_TRUE;
}

/* Blank start less blank end: the lines or pixels between them. */
static v9x_u16 v9x_fit_active(v9x_u32 blank)
{
    v9x_u16 start = (v9x_u16)((v9x_u16)blank & V9X_FIT_BLANK_MASK);
    v9x_u16 end = (v9x_u16)((v9x_u16)(blank >> 16) & V9X_FIT_BLANK_MASK);

    return start > end ? (v9x_u16)(start - end) : 0u;
}

v9x_u16 V9X_LEAF_FAR v9x_image_fit_registers(
    const struct v9x_image_fit_state *state,
    struct v9x_image_border *border)
{
    v9x_u16 active_width = v9x_fit_active(state->h_blank);
    v9x_u16 active_height = v9x_fit_active(state->v_blank);
    v9x_u16 width = (v9x_u16)(state->viewport_size >> 16);
    v9x_u16 height = (v9x_u16)state->viewport_size;

    if ((state->crtc_control & V9X_FIT_ENABLED) == 0ul ||
        state->viewport_start != 0ul || width > active_width ||
        height > active_height) {
        return V9X_FALSE;
    }
    return v9x_image_fit(active_width, active_height, width, height, border);
}
