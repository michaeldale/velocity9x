/*
 * DCN 2.1 overlay placement (dcn21_overlay.c). The geometry is M-VEYK4N's:
 * a 1024x768 desktop that pipe 0 stretches to the 2560x1440 panel (boot
 * 239), and the rectangles boot 242 showed.
 */
#include <stdio.h>

#include "velocity9x/dcn21_overlay.h"

static unsigned int ovl_failures = 0u;

#define OVLCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++ovl_failures; \
    } \
} while (0)

static void ovl_rect(struct v9x_dcn21_rect *rect, long left, long top,
                     long right, long bottom)
{
    rect->left = left;
    rect->top = top;
    rect->right = right;
    rect->bottom = bottom;
}

/* A 16 bpp surface of WIDTH x HEIGHT shown whole at the desktop's
 * (x, y, w, h), on M-VEYK4N's desktop and panel. */
static void ovl_request(struct v9x_dcn21_overlay_request *request,
                        unsigned long width, unsigned long height,
                        long x, long y, long w, long h)
{
    request->desktop_w = 1024ul;
    request->desktop_h = 768ul;
    request->panel_w = 2560ul;
    request->panel_h = 1440ul;
    request->surface_w = width;
    request->surface_h = height;
    request->pitch_bytes = v9x_dcn21_overlay_pitch(width, 2ul);
    request->bytes_per_pixel = 2ul;
    ovl_rect(&request->src, 0l, 0l, (long)width, (long)height);
    ovl_rect(&request->dst, x, y, x + w, y + h);
}

static void test_dcn21_overlay_boot242(void)
{
    struct v9x_dcn21_overlay_request request;
    struct v9x_dcn21_overlay_place place;

    /* Boot 242's stretch: 384x288 into the desktop's middle quarter, the
     * RECOUT V9XOVL wrote (start 640,360, size 1280x720). */
    ovl_request(&request, 384ul, 288ul, 256l, 192l, 512l, 384l);
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_SHOW);
    OVLCHECK(place.view_x == 0ul && place.view_y == 0ul);
    OVLCHECK(place.view_w == 384ul && place.view_h == 288ul);
    OVLCHECK(place.out_x == 640ul && place.out_y == 360ul);
    OVLCHECK(place.out_w == 1280ul && place.out_h == 720ul);
    OVLCHECK(place.pitch_pixels == 384ul);

    /* 384 into 1280 is 0.3 exactly: 0.3 * 2^19 = 157286.4, kept 157286,
     * shifted 5. 288 into 720 is 0.4: 209715. Inits (r + 3) / 2. */
    OVLCHECK(place.h_ratio == (157286ul << 5));
    OVLCHECK(place.v_ratio == (209715ul << 5));
    OVLCHECK(place.h_init == (((157286ul << 5) + 0x03000000ul) / 2ul &
                              ~0x1ful));
    OVLCHECK((place.h_init >> 24) == 1ul);
    OVLCHECK(place.v_init_bot == place.v_init + place.v_ratio);

    /* The whole desktop: pipe 0's own geometry. */
    ovl_request(&request, 1024ul, 768ul, 0l, 0l, 1024l, 768l);
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_SHOW);
    OVLCHECK(place.out_w == 2560ul && place.out_h == 1440ul);

    /* 1:1 on the panel would be ratio 1.0 and init 2.0. */
    OVLCHECK(v9x_dcn21_scaler_ratio(640ul, 640ul) == 0x01000000ul);
    OVLCHECK(v9x_dcn21_scaler_init(0x01000000ul) == 0x02000000ul);
    /* 4 down: ratio 4.0, init 3.5. */
    OVLCHECK(v9x_dcn21_scaler_ratio(1024ul, 256ul) == 0x04000000ul);
    OVLCHECK(v9x_dcn21_scaler_init(0x04000000ul) == 0x03800000ul);
}

static void test_dcn21_overlay_clip(void)
{
    struct v9x_dcn21_overlay_request request;
    struct v9x_dcn21_overlay_place place;

    /* A 1:1 window hanging 100 pixels off the left and 68 off the bottom:
     * the source loses the same columns and rows. */
    ovl_request(&request, 512ul, 384ul, -100l, 452l, 512l, 384l);
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_SHOW);
    OVLCHECK(place.view_x == 100ul && place.view_y == 0ul);
    OVLCHECK(place.view_w == 412ul && place.view_h == 316ul);
    OVLCHECK(place.out_x == 0ul && place.out_y == 847ul);
    OVLCHECK(place.out_w == 1030ul && place.out_h == 593ul);

    /* A 2:1 stretch clipped on the right: half the clipped pixels of
     * source. */
    ovl_request(&request, 256ul, 128ul, 768l, 0l, 512l, 256l);
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_SHOW);
    OVLCHECK(place.view_w == 128ul && place.view_h == 128ul);
    OVLCHECK(place.out_x == 1920ul && place.out_w == 640ul);

    /* Entirely off the desktop: nothing to show. */
    ovl_request(&request, 256ul, 128ul, 1024l, 0l, 256l, 128l);
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_HIDDEN);
    ovl_request(&request, 256ul, 128ul, -300l, -200l, 256l, 128l);
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_HIDDEN);
}

static void test_dcn21_overlay_refused(void)
{
    struct v9x_dcn21_overlay_request request;
    struct v9x_dcn21_overlay_place place;

    /* A row not a multiple of 256 bytes: boot 242's 320-wide surface,
     * whose DirectDraw pitch was 640. */
    ovl_request(&request, 320ul, 240ul, 256l, 192l, 512l, 384l);
    request.pitch_bytes = 640ul;
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_REFUSED);

    /* A source rectangle outside the surface, or empty. */
    ovl_request(&request, 256ul, 128ul, 0l, 0l, 256l, 128l);
    request.src.right = 257l;
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_REFUSED);
    ovl_request(&request, 256ul, 128ul, 0l, 0l, 256l, 128l);
    request.src.left = 256l;
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_REFUSED);

    /* Past 16 times up on the panel: 64 pixels to 512 on the desktop is
     * 8 times, 20 on the panel. */
    ovl_request(&request, 128ul, 64ul, 0l, 0l, 512l, 256l);
    request.src.right = 64l;
    request.src.bottom = 32l;
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_REFUSED);

    /* Past 4 times down: 1024 source pixels into 64 desktop pixels (160
     * on the panel). */
    ovl_request(&request, 1024ul, 768ul, 0l, 0l, 64l, 48l);
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_REFUSED);

    /* 24 bits a pixel: not a format the plane is given. */
    ovl_request(&request, 256ul, 128ul, 0l, 0l, 256l, 128l);
    request.bytes_per_pixel = 3ul;
    OVLCHECK(v9x_dcn21_overlay_place(&request, &place) ==
             V9X_DCN21_OVERLAY_REFUSED);
}

static void test_dcn21_overlay_pitch_and_stretch(void)
{
    OVLCHECK(v9x_dcn21_overlay_pitch(320ul, 2ul) == 768ul);
    OVLCHECK(v9x_dcn21_overlay_pitch(384ul, 2ul) == 768ul);
    OVLCHECK(v9x_dcn21_overlay_pitch(640ul, 4ul) == 2560ul);
    OVLCHECK(v9x_dcn21_overlay_pitch(1ul, 2ul) == 256ul);

    /* 1024 to 2560 is 2.5: 16 up on the panel is 6.4 on the desktop, 1/4
     * down is a tenth. */
    OVLCHECK(v9x_dcn21_overlay_stretch_max(1024ul, 2560ul) == 6400ul);
    OVLCHECK(v9x_dcn21_overlay_stretch_min(1024ul, 2560ul) == 101ul);
}

unsigned int v9x_run_dcn21_overlay_tests(void)
{
    test_dcn21_overlay_boot242();
    test_dcn21_overlay_clip();
    test_dcn21_overlay_refused();
    test_dcn21_overlay_pitch_and_stretch();
    return ovl_failures;
}
