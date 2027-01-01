/*
 * The intel-gma family's after_mode_set hook (hw16.h): after every
 * desktop mode set, on the Enable path and on the way back from a
 * full-screen DOS box, return a Haswell's scanout to the desktop origin.
 *
 * On sdz's mobile HD 4600 (Dell Precision M4800, GitHub PR 55) a DOS game
 * that paged its display left the primary plane's offset at its last page.
 * The VBIOS's 4F02h then restored the desktop's resolution and pitch but
 * not the offset, and the desktop came back shifted, with stale memory
 * below it. VBE 4F07h with BL=00h and CX=DX=0 (VBE 3.0, Set Display Start)
 * puts the start back at pixel (0,0) of the mode. It runs after the
 * stride is re-asserted (4F06h), because a start is measured in that
 * stride.
 *
 * Every Haswell row, not only the 0416 it was seen on: they share
 * one display engine and one VBIOS design. Gen3-Gen7 rows have not shown
 * the fault and are left alone.
 *
 * LEAFCODE, as the panel modules are: I9XXCODE and _TEXT are full.
 */
#include "velocity9x/hw16.h"

#define V9X_INTEL_HSW_DESKTOP_DEVICE 0x0412u
#define V9X_INTEL_HSW_HD4400_DEVICE 0x041eu
#define V9X_INTEL_HSW_MOBILE_DEVICE 0x0416u
#define V9X_INTEL_HSW_ULT_GT1_DEVICE 0x0a0eu
#define V9X_INTEL_HSW_DESKTOP_GT1_DEVICE 0x0402u

/* VBE 4F07h, BL=00h (set during vertical retrace not requested), CX=DX=0. */
static void v9x_intel_vbe_display_origin(void);
#pragma aux v9x_intel_vbe_display_origin = \
    "mov ax,4f07h"                          \
    "xor bx,bx"                             \
    "xor cx,cx"                             \
    "xor dx,dx"                             \
    "int 10h"                               \
    modify [ax bx cx dx si di es]

void V9X_LEAF_FAR v9x_intel_after_mode_set(const V9X_HW16_DEVICE *device)
{
    if (device == 0) {
        return;
    }
    if (device->device_id != V9X_INTEL_HSW_DESKTOP_DEVICE &&
        device->device_id != V9X_INTEL_HSW_HD4400_DEVICE &&
        device->device_id != V9X_INTEL_HSW_MOBILE_DEVICE &&
        device->device_id != V9X_INTEL_HSW_ULT_GT1_DEVICE &&
        device->device_id != V9X_INTEL_HSW_DESKTOP_GT1_DEVICE) {
        return;
    }
    v9x_intel_vbe_display_origin();
}
