/*
 * GDI's pointer on the display engine of the Radeons with DCE 4 to 11, in
 * LEAFCODE (leaf16.h). velocity9x\dce_cursor.h says what was measured.
 *
 * The DIB Engine draws the pointer into the screen shadow and the frame
 * buffer, where it is part of the picture: a DirectDraw program that copies
 * onto the page shown wipes it out, and one that keeps a piece of the
 * screen and puts it back carries it along (docs\issues\
 * 2026-12-31-software-pointer-lost-or-copied-by-directdraw.md). Here the
 * display engine lays it over the picture instead.
 *
 * shadow16.c asks here first with every shape. One that can be shown is, and
 * GDI's DIB Engine and the HAL are told there is no pointer; any other goes on
 * to them as before. Every position comes here too, from the mouse
 * interrupt: two registers under the pointer's own update lock.
 *
 * The software pointer stays where a second controller is on: this one shows
 * its pointer on the first only, and a cloned monitor would have none.
 *
 * Off while the screen is not this driver's (V9xCursorHide: Disable, a
 * full-screen DOS box). A mode set may clear the image and the registers, so
 * V9xCursorRestore writes both again.
 */
#include "velocity9x/dce_cursor.h"
#include "velocity9x/dce_lut.h"
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"
#include "../../display16/cursor16.h"

/* runtime.asm, ati family: one 32-bit store through V9xEngineSel, with every
 * register kept, as the mouse interrupt needs; a run of bytes into the frame
 * buffer, way 2 with bit 2 for an offset from its start. */
extern void __far __pascal V9xPointerWrite(v9x_u16 offset, v9x_u32 value);
extern v9x_u32 __far __pascal V9xEngineRead(v9x_u16 offset);
extern void __far __pascal V9xShadowRow(v9x_u32 offset, v9x_u16 bytes, void __far *row,
                                    v9x_u16 way);
#define V9X_POINTER_ROW_WAY 6u

/* ddi.c. */
extern v9x_u32 v9x_active_visible_bytes;
/* shadow16.c: whose the screen is. */
extern v9x_u16 V9X_LEAF_FAR v9x_pointer_screen(void);

/* ati_gamma16.c: the active chip when it has this display engine, else 0,
 * where its second controller's registers are from the first's, and whether
 * the image's lines are 128 pixels long. */
extern const V9X_HW16_DEVICE * V9X_LEAF_FAR v9x_ati_dce_display(
    v9x_u16 *second, v9x_u16 *wide);
/* dce_window16.c: V9xEngineSel over the register window; task time only. */
extern unsigned v9x_s16 V9X_LEAF_FAR v9x_dce_register_window(
    const V9X_HW16_DEVICE *device);

/* CURSORSHAPE as GDI passes it, the AND mask and the XOR image behind. */
typedef struct {
    v9x_s16 hot_x;
    v9x_s16 hot_y;
    v9x_s16 width;
    v9x_s16 height;
    v9x_s16 width_bytes;
    v9x_u8 planes;
    v9x_u8 bits_pixel;
} V9X_POINTER_HEADER;

typedef char v9x_pointer_header_is_12_bytes[
    sizeof(V9X_POINTER_HEADER) == 12u ? 1 : -1];

/* The shape, kept for a mode set that clears the image. */
static struct v9x_flip_cursor v9x_pointer_shape;
/* The current shape is the display engine's, not the DIB Engine's. */
static v9x_u16 v9x_pointer_ours;
/* It is on the screen now. */
static v9x_u16 v9x_pointer_shown;
/* The screen is someone else's (V9xCursorHide). */
static v9x_u16 v9x_pointer_away;
/* Its registers are being written outside the interrupt. */
static volatile v9x_u16 v9x_pointer_busy;
static volatile v9x_s16 v9x_pointer_x;
static volatile v9x_s16 v9x_pointer_y;
static v9x_u32 v9x_pointer_row[V9X_DCE_CURSOR_SIDE];
static v9x_u16 v9x_pointer_wide;
static const char *v9x_pointer_state = "none";

const char __far * V9X_LEAF_FAR v9x_cursor_state_text(void)
{
    return v9x_pointer_state;
}

/* The position and the cut, for wherever the mouse is now. */
static void v9x_pointer_write_place(void)
{
    v9x_u32 position;
    v9x_u32 hot_spot;

    v9x_dce_cursor_place(
        (v9x_s16)(v9x_pointer_x - (v9x_s16)v9x_pointer_shape.hot_x),
        (v9x_s16)(v9x_pointer_y - (v9x_s16)v9x_pointer_shape.hot_y),
        &position, &hot_spot);
    V9xPointerWrite(V9X_DCE_CUR_UPDATE, V9X_DCE_CUR_UPDATE_LOCK);
    V9xPointerWrite(V9X_DCE_CUR_POSITION, position);
    V9xPointerWrite(V9X_DCE_CUR_HOT_SPOT, hot_spot);
    V9xPointerWrite(V9X_DCE_CUR_UPDATE, 0ul);
}

static void v9x_pointer_off(void)
{
    if (v9x_pointer_shown != 0u) {
        v9x_pointer_shown = 0u;
        V9xPointerWrite(V9X_DCE_CUR_CONTROL,
                        V9xEngineRead(V9X_DCE_CUR_CONTROL) &
                            ~V9X_DCE_CUR_ENABLE);
    }
}

/*
 * The registers in reach, the first controller on, the second off. The
 * chip's other controllers lie past this window and are not looked at.
 */
static v9x_u16 v9x_pointer_ready(void)
{
    v9x_u16 second;
    const V9X_HW16_DEVICE *device = v9x_ati_dce_display(&second,
                                                        &v9x_pointer_wide);

    if (device == 0 || v9x_dce_register_window(device) == 0u) {
        v9x_pointer_state = "no-engine";
        return 0u;
    }
    if ((V9xEngineRead(V9X_DCE_CRTC_CONTROL) & V9X_DCE_ENABLED) == 0ul) {
        v9x_pointer_state = "no-controller";
        return 0u;
    }
    if ((V9xEngineRead((v9x_u16)(V9X_DCE_CRTC_CONTROL + second)) &
         V9X_DCE_ENABLED) != 0ul) {
        v9x_pointer_state = "second-output";
        return 0u;
    }
    return 1u;
}

/* The kept shape onto the screen: image, then registers. */
static void v9x_pointer_on(void)
{
    v9x_u32 image = v9x_dce_cursor_offset(v9x_active_visible_bytes);
    v9x_u32 line = image;
    v9x_u16 row;
    v9x_s16 x;
    v9x_s16 y;

    v9x_pointer_off();
    for (row = 0u; row < V9X_DCE_CURSOR_SIDE; ++row) {
        v9x_dce_cursor_row(&v9x_pointer_shape, row, v9x_pointer_row);
        V9xShadowRow(line, V9X_DCE_CURSOR_ROW_BYTES,
                     (void __far *)v9x_pointer_row, V9X_POINTER_ROW_WAY);
        line += V9X_DCE_CURSOR_ROW_BYTES;
        if (v9x_pointer_wide != 0u) {
            /* The line's other half: a row past the shape is clear. */
            v9x_dce_cursor_row(&v9x_pointer_shape, V9X_DCE_CURSOR_SIDE,
                               v9x_pointer_row);
            V9xShadowRow(line, V9X_DCE_CURSOR_ROW_BYTES,
                         (void __far *)v9x_pointer_row, V9X_POINTER_ROW_WAY);
            line += V9X_DCE_CURSOR_ROW_BYTES;
        }
    }

    v9x_pointer_busy = 1u;
    V9xPointerWrite(V9X_DCE_CUR_UPDATE, V9X_DCE_CUR_UPDATE_LOCK);
    V9xPointerWrite(V9X_DCE_CUR_SURFACE_HIGH,
                    V9xEngineRead(V9X_DCE_GRPH_PRIMARY_HIGH));
    V9xPointerWrite(V9X_DCE_CUR_SURFACE_ADDRESS,
                    (V9xEngineRead(V9X_DCE_GRPH_PRIMARY) &
                     V9X_DCE_FRAME_BUFFER_MASK) + image);
    V9xPointerWrite(V9X_DCE_CUR_SIZE,
                    v9x_pointer_wide != 0u ? V9X_DCE_CURSOR_SIZE_WIDE
                                           : V9X_DCE_CURSOR_SIZE_VALUE);
    V9xPointerWrite(V9X_DCE_CUR_UPDATE, 0ul);
    /* The mouse interrupt leaves the registers alone meanwhile, so again
     * when it moved. */
    do {
        x = v9x_pointer_x;
        y = v9x_pointer_y;
        v9x_pointer_write_place();
    } while (x != v9x_pointer_x || y != v9x_pointer_y);
    V9xPointerWrite(V9X_DCE_CUR_CONTROL,
                    (V9xEngineRead(V9X_DCE_CUR_CONTROL) &
                     ~V9X_DCE_CUR_MODE_BITS) | V9X_DCE_CUR_ON);
    v9x_pointer_shown = 1u;
    v9x_pointer_busy = 0u;
    v9x_pointer_state = "on";
}

/*
 * GDI's new shape, or none. 1 when it is shown here and no one else is to
 * draw it. shadow16.c calls this only while the shadow is on, which
 * V9xShadowRow goes by.
 */
v9x_u16 V9X_LEAF_FAR v9x_pointer_set(const void __far *shape)
{
    const V9X_POINTER_HEADER __far *header =
        (const V9X_POINTER_HEADER __far *)shape;

    /* A new Enable, with no word that the screen is back. In a DOS box the
     * screen stays busy. */
    if (v9x_pointer_screen() == V9X_POINTER_SCREEN_OURS) {
        v9x_pointer_away = 0u;
    }
    v9x_pointer_ours = 0u;
    if (shape == 0) {
        v9x_pointer_off();
        return 0u;
    }
    if (header->height <= 0 ||
        header->height > (v9x_s16)V9X_FLIP_CURSOR_SIDE ||
        header->width_bytes <= 0 ||
        header->width_bytes > (v9x_s16)V9X_FLIP_CURSOR_COLOR_ROW_BYTES ||
        v9x_flip_cursor_take(&v9x_pointer_shape, header->hot_x,
                             header->hot_y, header->width, header->height,
                             header->width_bytes, header->planes,
                             header->bits_pixel,
                             (const v9x_u8 __far *)(header + 1)) !=
            V9X_STATUS_OK ||
        v9x_dce_cursor_can_show(&v9x_pointer_shape) == 0u) {
        v9x_pointer_off();
        v9x_pointer_state = "shape";
        return 0u;
    }
    if (v9x_pointer_ready() == 0u) {
        v9x_pointer_off();
        return 0u;
    }
    v9x_pointer_ours = 1u;
    if (v9x_pointer_away == 0u) {
        v9x_pointer_on();
    }
    return 1u;
}

/* The mouse's new place, from its interrupt. */
void V9X_LEAF_FAR v9x_pointer_move(v9x_u16 x, v9x_u16 y)
{
    v9x_pointer_x = (v9x_s16)x;
    v9x_pointer_y = (v9x_s16)y;
    if (v9x_pointer_shown != 0u && v9x_pointer_busy == 0u) {
        v9x_pointer_write_place();
    }
}

void __far __pascal V9xCursorHide(void)
{
    v9x_pointer_away = 1u;
    v9x_pointer_off();
}

/* After a mode set: the BIOS may have turned the pointer off and wiped its
 * image, and the image's place follows the mode. */
void __far __pascal V9xCursorRestore(void)
{
    v9x_pointer_away = 0u;
    if (v9x_pointer_ours != 0u &&
        v9x_pointer_screen() != V9X_POINTER_SCREEN_NONE &&
        v9x_pointer_ready() != 0u) {
        v9x_pointer_on();
    }
}

/* dd16.c: where DirectDraw's memory starts for a screen of VISIBLE bytes:
 * after the image on a chip that has one, whether or not it is shown. */
v9x_u32 V9X_LEAF_FAR v9x_pointer_heap_start(v9x_u32 visible)
{
    v9x_u16 second;
    v9x_u16 wide;

    if (v9x_ati_dce_display(&second, &wide) == 0) {
        return visible;
    }
    return v9x_dce_cursor_offset(visible) + V9X_DCE_CURSOR_BYTES;
}
