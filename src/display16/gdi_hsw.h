/*
 * GDI on the Haswell blitter (gdi_hsw.c), called from gdi_accel.c. The
 * run returns gdi_gen3.h's codes, plus V9X_GDI_HSW_NOT_READY.
 */
#ifndef VELOCITY9X_GDI_HSW_H
#define VELOCITY9X_GDI_HSW_H

#include "gdi_gen3.h"

/* prepare: a masked draw whose mask leaves every pixel as it is. */
#define V9X_HSW_MASK_UNCHANGED 2u
/* run: the BCS ring is not on at the reserve (a mode set or a DOS box
 * stopped it). Nothing was drawn and the engine is not at fault, so the
 * DIB Engine draws and acceleration stays on. */
#define V9X_GDI_HSW_NOT_READY  3u

/* The ROPs this path takes, in BitBlt's 256-entry form. */
#define V9X_HSW_SRCAND     0x88u
#define V9X_HSW_MERGEPAINT 0xbbu
#define V9X_HSW_SRCINVERT  0x66u
#define V9X_HSW_DSTINVERT  0x55u
#define V9X_HSW_PATINVERT  0x5au

WORD V9X_LEAF_FAR v9x_gdi_hsw_configure(DWORD mmio, DWORD ring, DWORD bytes,
                                         DWORD reserve);
WORD V9X_LEAF_FAR v9x_gdi_hsw_prepare(V9X_DIB_ENGINE FAR *dev, WORD dx,
                                       WORD dy, WORD sx, WORD sy, WORD width,
                                       WORD height, WORD rop,
                                       const V9X_DIB_ENGINE FAR *source,
                                       const V9X_DIB_BRUSH FAR *brush,
                                       const V9X_DRAWMODE FAR *mode);
WORD V9X_LEAF_FAR v9x_gdi_hsw_prepare_icon_dib(V9X_DIB_ENGINE FAR *dev,
                                                WORD dx, WORD dy, WORD width,
                                                WORD height,
                                                const BYTE FAR *row,
                                                short source_step);
const DWORD FAR * V9X_LEAF_FAR v9x_gdi_hsw_icon_row(
    const V9X_DIB_ENGINE FAR *dev, const BYTE FAR *bits, DWORD stride,
    WORD row, WORD x);
WORD V9X_LEAF_FAR v9x_gdi_hsw_idle(void);
WORD V9X_LEAF_FAR v9x_gdi_hsw_run(V9X_GDI_STATS FAR *stats);

#endif
