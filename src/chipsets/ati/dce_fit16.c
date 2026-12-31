/*
 * The border round a scaled mode on DCE 4 to 6, in LEAFCODE (leaf16.h).
 *
 * With the BIOS patched for a 4K monitor (ati_timing16.c), it sends sizes
 * below 1600x1200 as 1920x1080, stretched, inside the border it keeps for
 * televisions: 64 pixels at each side and 36 above and below, read on
 * M-P2BQPT's HD 7570, with 1920x1080 itself in it too
 * (docs\decisions\2026-12-31-route-m-hd7570-4k-run.md). This gives each mode
 * the largest picture of its own shape instead (velocity9x\image_fit.h).
 *
 * Only while that patch is in force. Without it these cards sent 1280x1024 or
 * the mode's own timing, with no border, and what the BIOS sets is kept.
 *
 * Only the two border registers are written. The scaler works its ratio out
 * from the viewport and the border by itself: SCL_AUTOMATIC_MODE_CONTROL
 * (6D1Ch) reads 00010001h there, and the ratios were the border's.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/image_fit.h"
#include "velocity9x/leaf16.h"

/* The first display controller's registers. A second one's are another
 * 0C00h on; the BIOS has been seen to use the first alone. */
#define V9X_FIT_CRTC_CONTROL    0x6e70u
#define V9X_FIT_CRTC_H_BLANK    0x6e04u
#define V9X_FIT_CRTC_V_BLANK    0x6e34u
#define V9X_FIT_VIEWPORT_START  0x6d70u
#define V9X_FIT_VIEWPORT_SIZE   0x6d74u
#define V9X_FIT_OVERSCAN_LR     0x6d78u /* EXT_OVERSCAN_LEFT_RIGHT */
#define V9X_FIT_OVERSCAN_TB     0x6d7cu /* EXT_OVERSCAN_TOP_BOTTOM */

/* runtime.asm: one 32-bit access through V9xEngineSel. */
extern unsigned long __far __pascal V9xEngineRead(unsigned short offset);
extern void __far __pascal V9xEngineWrite(unsigned short offset,
                                          unsigned long value);

/* dce_window16.c: describes that selector over the card's registers. */
unsigned short V9X_LEAF_FAR v9x_dce_register_window(
    const V9X_HW16_DEVICE *device);

static unsigned short v9x_dce_fit_armed = 0u;

static unsigned long v9x_dce_fit_pair(v9x_u16 high, v9x_u16 low)
{
    return ((unsigned long)high << 16) | (unsigned long)low;
}

/* After every mode set (V9X_HW16_OPS.after_mode_set). Returns what it did, for
 * V9XHW.INI. */
const char * V9X_LEAF_FAR v9x_dce_fit_after_mode_set(
    const V9X_HW16_DEVICE *device)
{
    struct v9x_image_fit_state state;
    struct v9x_image_border border;
    unsigned long left_right;
    unsigned long top_bottom;

    if (v9x_dce_fit_armed == 0u) {
        return "bios";
    }
    if (v9x_dce_register_window(device) == 0u) {
        return "no-window";
    }
    state.crtc_control = V9xEngineRead(V9X_FIT_CRTC_CONTROL);
    state.h_blank = V9xEngineRead(V9X_FIT_CRTC_H_BLANK);
    state.v_blank = V9xEngineRead(V9X_FIT_CRTC_V_BLANK);
    state.viewport_start = V9xEngineRead(V9X_FIT_VIEWPORT_START);
    state.viewport_size = V9xEngineRead(V9X_FIT_VIEWPORT_SIZE);
    if (v9x_image_fit_registers(&state, &border) == V9X_FALSE) {
        return "refused";
    }
    left_right = v9x_dce_fit_pair(border.left, border.right);
    top_bottom = v9x_dce_fit_pair(border.top, border.bottom);
    if (V9xEngineRead(V9X_FIT_OVERSCAN_LR) == left_right &&
        V9xEngineRead(V9X_FIT_OVERSCAN_TB) == top_bottom) {
        return "fits";
    }
    V9xEngineWrite(V9X_FIT_OVERSCAN_LR, left_right);
    V9xEngineWrite(V9X_FIT_OVERSCAN_TB, top_bottom);
    return "set";
}

/* Whether the BIOS patch is in force, known only after the first mode set, so
 * the mode that is up is fitted here and later ones by the hook. */
const char * V9X_LEAF_FAR v9x_dce_fit_arm(const V9X_HW16_DEVICE *device,
                                          unsigned short armed)
{
    v9x_dce_fit_armed = armed;
    return v9x_dce_fit_after_mode_set(device);
}
