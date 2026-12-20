/*
 * The DCN 2.1 overlay's placement arithmetic (dcn21_overlay.h). Pure: no
 * register access; tests\host\test_dcn21_overlay.c.
 */
#include "velocity9x/dcn21_overlay.h"

/* VALUE * NUM / DEN without overflow for the sizes here (each below 2^14):
 * the product stays below 2^28. */
static v9x_u32 v9x_dcn21_scale(v9x_u32 value, v9x_u32 num, v9x_u32 den)
{
    return (value * num) / den;
}

/* The source's scale along one axis, in thousandths, from source pixels
 * to panel pixels. */
static v9x_u32 v9x_dcn21_ratio(v9x_u32 out, v9x_u32 view)
{
    return (out * 1000ul) / view;
}

int v9x_dcn21_overlay_place(const struct v9x_dcn21_overlay_request *request,
                            struct v9x_dcn21_overlay_place *place)
{
    v9x_s32 src_w;
    v9x_s32 src_h;
    v9x_s32 dst_w;
    v9x_s32 dst_h;
    v9x_s32 left;
    v9x_s32 top;
    v9x_s32 right;
    v9x_s32 bottom;
    v9x_s32 view_left;
    v9x_s32 view_top;
    v9x_s32 view_right;
    v9x_s32 view_bottom;
    v9x_u32 h_ratio;
    v9x_u32 v_ratio;

    if (request->desktop_w == 0ul || request->desktop_h == 0ul ||
        request->panel_w == 0ul || request->panel_h == 0ul ||
        (request->bytes_per_pixel != 2ul && request->bytes_per_pixel != 4ul)) {
        return V9X_DCN21_OVERLAY_REFUSED;
    }
    if ((request->pitch_bytes & (V9X_DCN21_OVERLAY_ROW_ALIGN - 1ul)) != 0ul ||
        request->pitch_bytes / request->bytes_per_pixel >
            V9X_DCN21_OVERLAY_PITCH_MAX ||
        request->pitch_bytes / request->bytes_per_pixel <
            request->surface_w) {
        return V9X_DCN21_OVERLAY_REFUSED;
    }

    src_w = request->src.right - request->src.left;
    src_h = request->src.bottom - request->src.top;
    dst_w = request->dst.right - request->dst.left;
    dst_h = request->dst.bottom - request->dst.top;
    if (src_w <= 0l || src_h <= 0l || dst_w <= 0l || dst_h <= 0l ||
        request->src.left < 0l || request->src.top < 0l ||
        (v9x_u32)request->src.right > request->surface_w ||
        (v9x_u32)request->src.bottom > request->surface_h) {
        return V9X_DCN21_OVERLAY_REFUSED;
    }

    /* The destination clipped to the desktop. */
    left = request->dst.left < 0l ? 0l : request->dst.left;
    top = request->dst.top < 0l ? 0l : request->dst.top;
    right = request->dst.right > (v9x_s32)request->desktop_w
        ? (v9x_s32)request->desktop_w : request->dst.right;
    bottom = request->dst.bottom > (v9x_s32)request->desktop_h
        ? (v9x_s32)request->desktop_h : request->dst.bottom;
    if (left >= right || top >= bottom) {
        return V9X_DCN21_OVERLAY_HIDDEN;
    }

    /* The source trimmed by what was clipped, in proportion. */
    view_left = request->src.left +
        (v9x_s32)v9x_dcn21_scale((v9x_u32)(left - request->dst.left),
                                 (v9x_u32)src_w, (v9x_u32)dst_w);
    view_top = request->src.top +
        (v9x_s32)v9x_dcn21_scale((v9x_u32)(top - request->dst.top),
                                 (v9x_u32)src_h, (v9x_u32)dst_h);
    view_right = request->src.right -
        (v9x_s32)v9x_dcn21_scale((v9x_u32)(request->dst.right - right),
                                 (v9x_u32)src_w, (v9x_u32)dst_w);
    view_bottom = request->src.bottom -
        (v9x_s32)v9x_dcn21_scale((v9x_u32)(request->dst.bottom - bottom),
                                 (v9x_u32)src_h, (v9x_u32)dst_h);
    if (view_left >= view_right || view_top >= view_bottom) {
        return V9X_DCN21_OVERLAY_HIDDEN;
    }

    place->view_x = (v9x_u32)view_left;
    place->view_y = (v9x_u32)view_top;
    place->view_w = (v9x_u32)(view_right - view_left);
    place->view_h = (v9x_u32)(view_bottom - view_top);

    /* The clipped destination on the panel, by pipe 0's own ratio. */
    place->out_x = v9x_dcn21_scale((v9x_u32)left, request->panel_w,
                                   request->desktop_w);
    place->out_y = v9x_dcn21_scale((v9x_u32)top, request->panel_h,
                                   request->desktop_h);
    place->out_w = v9x_dcn21_scale((v9x_u32)right, request->panel_w,
                                   request->desktop_w) - place->out_x;
    place->out_h = v9x_dcn21_scale((v9x_u32)bottom, request->panel_h,
                                   request->desktop_h) - place->out_y;
    if (place->out_w == 0ul || place->out_h == 0ul) {
        return V9X_DCN21_OVERLAY_HIDDEN;
    }
    if (place->view_w > V9X_DCN21_OVERLAY_FIELD_MAX ||
        place->view_h > V9X_DCN21_OVERLAY_FIELD_MAX ||
        place->out_w > V9X_DCN21_OVERLAY_FIELD_MAX ||
        place->out_h > V9X_DCN21_OVERLAY_FIELD_MAX) {
        return V9X_DCN21_OVERLAY_REFUSED;
    }

    /* The scaler's limits, on the panel. */
    h_ratio = v9x_dcn21_ratio(place->out_w, place->view_w);
    v_ratio = v9x_dcn21_ratio(place->out_h, place->view_h);
    if (h_ratio > V9X_DCN21_OVERLAY_UPSCALE_MAX ||
        v_ratio > V9X_DCN21_OVERLAY_UPSCALE_MAX ||
        h_ratio < V9X_DCN21_OVERLAY_DOWNSCALE_MIN ||
        v_ratio < V9X_DCN21_OVERLAY_DOWNSCALE_MIN) {
        return V9X_DCN21_OVERLAY_REFUSED;
    }

    if (place->view_w > V9X_DCN21_OVERLAY_SOURCE_MAX ||
        place->view_h > V9X_DCN21_OVERLAY_SOURCE_MAX) {
        return V9X_DCN21_OVERLAY_REFUSED;
    }

    place->pitch_pixels = request->pitch_bytes / request->bytes_per_pixel;
    place->h_ratio = v9x_dcn21_scaler_ratio(place->view_w, place->out_w);
    place->v_ratio = v9x_dcn21_scaler_ratio(place->view_h, place->out_h);
    place->h_init = v9x_dcn21_scaler_init(place->h_ratio);
    place->v_init = v9x_dcn21_scaler_init(place->v_ratio);
    place->v_init_bot = v9x_dcn21_scaler_init(place->v_ratio) +
                        place->v_ratio;
    return V9X_DCN21_OVERLAY_SHOW;
}

/* dc_fixpt_from_fraction then dc_fixpt_truncate(19) and u3d19 << 5: the
 * fraction kept to 19 bits, placed in a 24-bit fraction field. VIEW is at
 * most V9X_DCN21_OVERLAY_SOURCE_MAX, so VIEW << 19 fits 32 bits. */
v9x_u32 v9x_dcn21_scaler_ratio(v9x_u32 view, v9x_u32 out)
{
    v9x_u32 ratio19;

    if (out == 0ul) {
        return 0ul;
    }
    ratio19 = (view << V9X_DCN21_SCALER_FRACTION_BITS) / out;
    return ratio19 << V9X_DCN21_SCALER_REGISTER_SHIFT;
}

/* (ratio + taps + 1) / 2, truncated to 19 fraction bits (the low five of
 * the 24-bit fraction zero), INIT_INT above it. With no viewport offset
 * Linux adds nothing more (calculate_init_and_vp). */
v9x_u32 v9x_dcn21_scaler_init(v9x_u32 ratio)
{
    v9x_u32 init = (ratio + (V9X_DCN21_SCALER_TAPS + 1ul) *
                                V9X_DCN21_SCALER_ONE) / 2ul;

    return init & ~((1ul << V9X_DCN21_SCALER_REGISTER_SHIFT) - 1ul);
}

v9x_u32 v9x_dcn21_overlay_pitch(v9x_u32 width, v9x_u32 bytes_per_pixel)
{
    return (width * bytes_per_pixel + V9X_DCN21_OVERLAY_ROW_ALIGN - 1ul) &
           ~(V9X_DCN21_OVERLAY_ROW_ALIGN - 1ul);
}

/* Pipe 0 already stretches the desktop by panel_w / desktop_w, so an
 * overlay at the desktop's 1:1 is that much on the panel: the hardware's
 * limits, in desktop terms, are divided by it. Taken along the width,
 * the axis DirectDraw's stretch factors describe; v9x_dcn21_overlay_place
 * checks both axes against the hardware itself. */
v9x_u32 v9x_dcn21_overlay_stretch_min(v9x_u32 desktop_w, v9x_u32 panel_w)
{
    v9x_u32 value;

    if (panel_w == 0ul) {
        return 1000ul;
    }
    value = v9x_dcn21_scale(V9X_DCN21_OVERLAY_DOWNSCALE_MIN, desktop_w,
                            panel_w);
    return value + 1ul;
}

v9x_u32 v9x_dcn21_overlay_stretch_max(v9x_u32 desktop_w, v9x_u32 panel_w)
{
    if (panel_w == 0ul) {
        return 1000ul;
    }
    return v9x_dcn21_scale(V9X_DCN21_OVERLAY_UPSCALE_MAX, desktop_w, panel_w);
}
