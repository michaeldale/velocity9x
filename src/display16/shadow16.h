/*
 * The vbe screen shadow, 16-bit half (shadow16.c). Built only into families
 * whose manifest defines V9X_SCREEN_SHADOW.
 */
#ifndef V9X_SHADOW16_H
#define V9X_SHADOW16_H

#include "win9x_display_abi.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/shadow.h"
#include "velocity9x/flip_cursor.h"

/*
 * The five entries ddi.c and dd16.c call are far: the ati family compiles
 * this file, and shadow.c with it, into LEAFCODE (velocity9x\leaf16.h).
 */

/*
 * Allocate (or keep) a shadow for a width x height screen at this depth and
 * pitch, clear it and the frame buffer to agree, and return its selector for
 * the screen PDEVICE's bits. 0 when there is no shadow: the PDEVICE then draws
 * to the frame buffer as it always did.
 */
WORD V9X_LEAF_FAR v9x_shadow16_enable(WORD width, WORD height,
                                      WORD bits_per_pixel, DWORD pitch);

#ifdef V9X_CONVERT_16BPP
/*
 * The same for a converted 16 bpp mode (velocity9x\convert16.h): the block
 * is the 5:6:5 frame buffer of GDI and DirectDraw, at `pitch`, and what
 * changes on the page shown is converted to the 32 bpp screen, at
 * screen_pitch. 0 when not even the visible page could be had: there is then
 * nothing to draw to, and the mode is refused.
 */
WORD V9X_LEAF_FAR v9x_shadow16_enable_convert(WORD width, WORD height,
                                              DWORD pitch,
                                              DWORD screen_pitch);

/*
 * The same for a copied mode (velocity9x\convert16.h): one depth and one
 * pitch on both sides. 0 when there is no memory for a back buffer, or when
 * the mode is the one Windows started in: its desktop stays in the card's
 * memory with any engine it has, unless first_too is set and the machine has
 * the RAM (v9x_convert_in_first_mode). The caller then enables the ordinary
 * shadow.
 */
WORD V9X_LEAF_FAR v9x_shadow16_enable_copy(WORD width, WORD height,
                                           WORD bits_per_pixel, DWORD pitch,
                                           WORD first_too);

/* That frame buffer's linear address, 0 in every other mode, and its size
 * with the room for DirectDraw. */
DWORD V9X_LEAF_FAR v9x_shadow16_convert_linear(void);
DWORD V9X_LEAF_FAR v9x_shadow16_convert_bytes(void);
/* And the screen's bits a pixel behind it. */
WORD V9X_LEAF_FAR v9x_shadow16_convert_bits(void);
#endif

/* Free the shadow. GDI draws to the frame buffer again after the next Enable
 * that does not allocate one. */
void V9X_LEAF_FAR v9x_shadow16_disable(void);

/* V9X_TRUE while the screen PDEVICE draws into the shadow. */
WORD V9X_LEAF_FAR v9x_shadow16_active(void);

/* The shadow's linear address for the HAL, 0 when there is none. */
DWORD V9X_LEAF_FAR v9x_shadow16_linear(void);

/* Copy the whole shadow to the frame buffer: after a mode restore, the
 * shadow still holds the desktop the frame buffer has lost. */
void V9X_LEAF_FAR v9x_shadow16_flush_all(void);

/* Where the HAL marks what its engine copies left stale
 * (V9X_DD_SHARED.shadow_stale), cleared here, the event log beside it
 * (shadow_log, shadow_log_count), and the HAL's word that GDI is off the
 * screen (shadow_hold); nulls to detach. dd16.c attaches them with
 * shadow_linear and detaches them with the block. */
void V9X_LEAF_FAR v9x_shadow16_attach_stale(
    struct v9x_shadow_dirty FAR *stale, struct v9x_shadow_event FAR *log,
    DWORD FAR *log_count, DWORD FAR *direction_set, DWORD FAR *hold);

/* The HAL's page on screen and flip count under exclusive mode
 * (V9X_DD_SHARED.present_front_offset, present_flip_serial) and the bytes
 * the screen selector maps; nulls to detach. With them GDI drawing on
 * under a program that has stopped flipping is copied to the page on
 * screen (velocity9x\shadow.h, v9x_shadow_redirect_draw). */
void V9X_LEAF_FAR v9x_shadow16_attach_present(DWORD FAR *front,
                                              DWORD FAR *serial,
                                              DWORD mapped);

/* Where the cursor thunks keep GDI's cursor for the HAL to draw into the
 * pages a full-screen program flips (V9X_DD_SHARED.flip_cursor,
 * velocity9x\flip_cursor.h), and what the drawn cursor covers
 * (V9X_DD_SHARED.flip_cursor_under); null to detach. dd16.c attaches it with the
 * rest of the block, whether or not the shadow itself is on. */
void V9X_LEAF_FAR v9x_shadow16_attach_flip_cursor(
    struct v9x_flip_cursor FAR *cursor,
    struct v9x_flip_cursor_under FAR *under, DWORD FAR *newest,
    DWORD FAR *draws);

/* The screen PDEVICE's deBeginAccess and deEndAccess while the shadow is
 * active. */
WORD __loadds FAR PASCAL V9xShadowBeginAccess(void FAR *device,
                                              WORD left, WORD top,
                                              WORD right, WORD bottom,
                                              WORD flags);
WORD __loadds FAR PASCAL V9xShadowEndAccess(void FAR *device, WORD flags);

/* Output (ordinal 8) on this family; the thunk in dib_thunks.asm jumps here
 * with Output's own frame. */
WORD __loadds FAR PASCAL V9xShadowOutput(void FAR *device, WORD style,
                                         WORD count, void FAR *points,
                                         void FAR *pen, void FAR *brush,
                                         void FAR *draw_mode,
                                         void FAR *clip);

/* Called by the cursor thunks in dib_thunks.asm before the DIB Engine
 * draws or lifts the cursor: an engine's stale pixels under it come back
 * from the frame buffer first. */
#ifdef V9X_DCE_CURSOR
/* With a hardware pointer: returns the shape the DIB Engine is to draw, null
 * when the display engine shows it (src\chipsets\ati\dce_cursor16.c). */
void FAR * __loadds FAR PASCAL V9xShadowBeforeSetCursor(void FAR *shape);
#else
void __loadds FAR PASCAL V9xShadowBeforeSetCursor(void FAR *shape);
#endif
void __loadds FAR PASCAL V9xShadowBeforeMoveCursor(WORD x, WORD y);
void __loadds FAR PASCAL V9xShadowBeforeCheckCursor(void);

/* Called by the cursor thunks in dib_thunks.asm after the DIB Engine has
 * drawn the cursor into the shadow. */
void __loadds FAR PASCAL V9xShadowSetCursor(void FAR *shape);
void __loadds FAR PASCAL V9xShadowMoveCursor(WORD x, WORD y);
void __loadds FAR PASCAL V9xShadowCheckCursor(void);

#endif
