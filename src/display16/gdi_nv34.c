/*
 * GDI fills and copies on the GeForce FX 5200's engine (NV34): the channel
 * test and the submission for gdi_accel.c's NV34 arm.
 *
 * The HAL builds the channel (engines\eng_nv34.c) and this side only draws
 * on it, as the GT218's arm does. Both sides wait for idle, then write at
 * PFIFO's PUT and wait for PUT to show the kick, so neither keeps a
 * position of its own; both run under the Win16 mutex, as the GT218's and
 * Gen3's producers do (gdi_gen3.c).
 *
 * NV34CODE, with nv34_2d.c's builders: _TEXT has no room (the nvidia
 * driver's went 1,007 bytes past its budget with the arm in gdi_accel.c).
 * Nothing here calls into _TEXT, only runtime.asm's far entries, and
 * nothing multiplies or divides 32-bit values (no clibc helper).
 */
#include "gdi_nv34.h"
#include "velocity9x/leaf16.h"

/* runtime.asm, nvidia family only (gdi_accel.c says what they reach). */
extern DWORD FAR PASCAL V9xNv3Read(DWORD offset);
extern void FAR PASCAL V9xNv3Write(DWORD offset, DWORD value);
extern void FAR PASCAL V9xNv3FbWrite(DWORD offset, DWORD value);
extern void FAR PASCAL V9xWcDrain(void);

/* A kick shows in PFIFO's PUT at once on the GT218 (gdi_accel.c), and the
 * wrap's idle wait is one jump and eight zero words; these only have to
 * end. */
#define V9X_GDI_NV34_PUT_SPINS  0x00010000ul
#define V9X_GDI_NV34_IDLE_SPINS 0x00100000ul

/* The four ROPs gdi_accel.c's gate 5 names (BLACKNESS, SRCCOPY, PATCOPY,
 * WHITENESS), which keep the fill and copy they had. */
#define V9X_GDI_NV34_BLACKNESS  0x00u
#define V9X_GDI_NV34_SRCCOPY    0xccu
#define V9X_GDI_NV34_PATCOPY    0xf0u
#define V9X_GDI_NV34_WHITENESS  0xffu

WORD V9X_NV34_FAR v9x_gdi_nv34_classify(WORD rop256,
                                        const V9X_DIB_BRUSH FAR *brush)
{
    if (rop256 == V9X_GDI_NV34_SRCCOPY) {
        return V9X_GDI_NV34_PLAIN_COPY;
    }
    if (rop256 == V9X_GDI_NV34_BLACKNESS ||
        rop256 == V9X_GDI_NV34_WHITENESS ||
        (rop256 == V9X_GDI_NV34_PATCOPY && brush != 0 &&
         brush->BrushStyle == V9X_BRUSH_STYLE_SOLID &&
         (brush->BrushFlags & V9X_BRUSH_COLORSOLID) != 0u)) {
        return 0u;
    }
    /* The ternary index is 4P + 2S + D: bits 2, 3, 6, 7 are S set. */
    return (((rop256 >> 2) ^ rop256) & 0x33u) != 0u
               ? (WORD)(V9X_GDI_NV34_ROP_COPY | rop256)
               : (WORD)(V9X_GDI_NV34_ROP_FILL | rop256);
}

/* Any other ROP: nv34_2d.c's v9x_nv34_build_rop, the brush as its
 * pattern. */
static WORD v9x_gdi_nv34_prepare_rop(DWORD base, DWORD pitch,
                                     DWORD surface_bytes,
                                     WORD bytes_per_pixel, WORD rop_class,
                                     WORD source_x, WORD source_y,
                                     WORD destination_x, WORD destination_y,
                                     WORD width, WORD height,
                                     const V9X_DIB_BRUSH FAR *brush,
                                     LPVOID draw_mode,
                                     struct v9x_nv34_op *op)
{
    struct v9x_nv34_rop request;
    const V9X_DIB_BRUSH8 FAR *brush8 = (const V9X_DIB_BRUSH8 FAR *)brush;

    request.limit_bytes = surface_bytes;
    request.offset = base;
    request.pitch_bytes = pitch;
    request.bytes_per_pixel = bytes_per_pixel;
    request.rop = (unsigned long)(rop_class & 0x00ffu);
    request.copy = (rop_class & V9X_GDI_NV34_ROP_COPY) != 0u ? 1ul : 0ul;
    request.source_left = source_x;
    request.source_top = source_y;
    request.left = destination_x;
    request.top = destination_y;
    request.width = width;
    request.height = height;
    request.pattern = 0;
    request.pattern_zero = 0ul;
    request.pattern_one = 0ul;

    /*
     * The brush as the reference driver reads it (98DDK s3v S3BLT.ASM
     * PatternBlt): a COLORSOLID brush is the first dword of its rendered
     * pattern; any other BS_SOLID (dithered) and a colour BS_PATTERN are
     * the rendered 8x8 pattern at the screen's depth; a PATTERNMONO
     * BS_PATTERN is the mono bits, a byte every 4, coloured at draw time
     * by the DC's physical colours, a set bit the background. Hollow and
     * hatched brushes carry no pattern here: a ROP that reads one goes to
     * the DIB Engine (s3v draws hatches from FgColor, which this driver
     * found holds a logical colour).
     */
    request.pattern_kind = V9X_NV34_PATTERN_NONE;
    if (brush == 0) {
        /* No brush: only ROPs that read none are built. */
    } else if (brush->BrushStyle == V9X_BRUSH_STYLE_SOLID &&
               (brush->BrushFlags & V9X_BRUSH_COLORSOLID) != 0u) {
        request.pattern_kind = V9X_NV34_PATTERN_SOLID;
        request.pattern_one =
            ((const V9X_DIB_BRUSH_SOLID FAR *)brush)->Bits;
    } else if (brush->BrushStyle == V9X_BRUSH_STYLE_SOLID ||
               (brush->BrushStyle == V9X_BRUSH_STYLE_PATTERN &&
                (brush->BrushFlags & V9X_BRUSH_PATTERNMONO) == 0u)) {
        request.pattern_kind = V9X_NV34_PATTERN_COLOR;
        request.pattern = brush8->Bits;
    } else if (brush->BrushStyle == V9X_BRUSH_STYLE_PATTERN &&
               draw_mode != 0) {
        const V9X_DRAWMODE FAR *mode = (const V9X_DRAWMODE FAR *)draw_mode;

        request.pattern_kind = V9X_NV34_PATTERN_MONO;
        request.pattern = brush8->Mono;
        request.pattern_zero = mode->TextColor;
        request.pattern_one = mode->bkColor;
    }
    return v9x_nv34_build_rop(&request, op) == V9X_STATUS_OK ? 1u : 0u;
}

WORD V9X_NV34_FAR v9x_gdi_nv34_prepare(DWORD base, DWORD pitch,
                                       DWORD surface_bytes,
                                       WORD bytes_per_pixel, WORD rop_class,
                                       WORD source_x, WORD source_y,
                                       WORD destination_x,
                                       WORD destination_y, WORD width,
                                       WORD height, DWORD color,
                                       const V9X_DIB_BRUSH FAR *brush,
                                       LPVOID draw_mode,
                                       struct v9x_nv34_op *op)
{
    if (rop_class >= V9X_GDI_NV34_ROP_FILL) {
        return v9x_gdi_nv34_prepare_rop(base, pitch, surface_bytes,
                                        bytes_per_pixel, rop_class, source_x,
                                        source_y, destination_x,
                                        destination_y, width, height, brush,
                                        draw_mode, op);
    }
    if (rop_class == V9X_GDI_NV34_PLAIN_COPY) {
        struct v9x_nv34_copy request;

        request.limit_bytes = surface_bytes;
        request.source_offset = base;
        request.source_pitch_bytes = pitch;
        request.destination_offset = base;
        request.destination_pitch_bytes = pitch;
        request.bytes_per_pixel = bytes_per_pixel;
        request.source_left = source_x;
        request.source_top = source_y;
        request.destination_left = destination_x;
        request.destination_top = destination_y;
        request.width = width;
        request.height = height;
        return v9x_nv34_build_copy(&request, op) == V9X_STATUS_OK ? 1u : 0u;
    } else {
        struct v9x_nv34_fill request;

        request.limit_bytes = surface_bytes;
        request.target_offset = base;
        request.pitch_bytes = pitch;
        request.bytes_per_pixel = bytes_per_pixel;
        request.left = destination_x;
        request.top = destination_y;
        request.width = width;
        request.height = height;
        /* A brush, or the DIB Engine's text background, can carry the
         * pixel replicated across the dword; the colour is the pixel
         * alone. At 32 bpp the builder takes a top byte of 00 or FF
         * (WHITENESS's); the text background's was neither on six of
         * V9XGDI's 74 strings at 1024x768x32 (boot 31), so any other
         * goes, which X8R8G8B8 writes as 00 anyway. */
        request.color = bytes_per_pixel == 1u ? color & 0x000000fful
                      : bytes_per_pixel == 2u ? color & 0x0000fffful
                      : (color >> 24) == 0xfful ? color
                                                : color & 0x00fffffful;
        return v9x_nv34_build_fill(&request, op) == V9X_STATUS_OK ? 1u : 0u;
    }
}

WORD V9X_NV34_FAR v9x_gdi_nv34_live(DWORD reserve)
{
    if (reserve == 0ul) {
        return 0u;
    }
    return V9xNv3Read(V9X_NV34_PRAMIN + V9X_NV34_RAMHT_INSTANCE) ==
               V9X_NV34_RAMHT_FIRST &&
           V9xNv3Read(V9X_NV34_PRAMIN + V9X_NV34_PUSH_DMA_INSTANCE) ==
               V9X_NV34_PUSH_DMA_CLASS &&
           V9xNv3Read(V9X_NV34_PRAMIN + V9X_NV34_PUSH_DMA_INSTANCE + 8ul) ==
               (reserve | 2ul) &&
           V9xNv3Read(V9X_NV34_PFIFO_RAMHT) == V9X_NV34_RAMHT_VALUE &&
           V9xNv3Read(V9X_NV34_CACHE1_PUSH1) == V9X_NV34_PUSH1_VALUE &&
           V9xNv3Read(V9X_NV34_CACHE1_DMA_INST) == V9X_NV34_DMA_INST_VALUE &&
           (V9xNv3Read(V9X_NV34_PMC_ENABLE) & V9X_NV34_ENABLE_ENGINES) ==
               V9X_NV34_ENABLE_ENGINES;
}

/* USER PUT, after the write-combining buffers have emptied, then a wait
 * for PFIFO's PUT to show it. put is in dwords. */
static WORD v9x_gdi_nv34_kick(DWORD put)
{
    DWORD bytes = put << 2;
    DWORD spins = V9X_GDI_NV34_PUT_SPINS;

    V9xWcDrain();
    V9xNv3Write(V9X_NV34_USER_PUT, bytes);
    while (V9xNv3Read(V9X_NV34_CACHE1_DMA_PUT) != bytes) {
        if (spins-- == 0ul) {
            return 0u;
        }
    }
    return 1u;
}

/* eng_nv34.c's idle test, bounded. */
static WORD v9x_gdi_nv34_wait_idle(void)
{
    DWORD spins = V9X_GDI_NV34_IDLE_SPINS;

    while (spins-- != 0ul) {
        if (V9xNv3Read(V9X_NV34_USER_GET) ==
                V9xNv3Read(V9X_NV34_CACHE1_DMA_PUT) &&
            V9xNv3Read(V9X_NV34_PGRAPH_STATUS) == 0ul) {
            return 1u;
        }
    }
    return 0u;
}

/* Where count dwords start in the push buffer: at PFIFO's PUT, or at the
 * buffer's start after a jump there when they would not fit before its
 * end (count + 1, the jump's own dword). V9X_GDI_NV34_NO_ROOM when PUT is
 * outside the buffer or the wrap's kick or idle wait failed. */
#define V9X_GDI_NV34_NO_ROOM    0xfffffffful

static DWORD v9x_gdi_nv34_room(DWORD reserve, DWORD count)
{
    DWORD put = V9xNv3Read(V9X_NV34_CACHE1_DMA_PUT) >> 2;

    if (put < V9X_NV34_PUSH_SKIPS || put >= V9X_NV34_PUSH_DWORDS) {
        return V9X_GDI_NV34_NO_ROOM;
    }
    if (put + count + 1ul >= V9X_NV34_PUSH_DWORDS) {
        V9xNv3FbWrite(reserve + (put << 2), V9X_NV34_PUSH_JUMP_0);
        if (v9x_gdi_nv34_kick(V9X_NV34_PUSH_SKIPS) == 0u ||
            v9x_gdi_nv34_wait_idle() == 0u) {
            return V9X_GDI_NV34_NO_ROOM;
        }
        put = V9X_NV34_PUSH_SKIPS;
    }
    return put;
}

WORD V9X_NV34_FAR v9x_gdi_nv34_submit(DWORD reserve,
                                      const struct v9x_nv34_op *op)
{
    DWORD put = v9x_gdi_nv34_room(reserve, op->count);
    DWORD index;

    if (put == V9X_GDI_NV34_NO_ROOM) {
        return V9X_GDI_NV34_FAILED;
    }
    for (index = 0ul; index < op->count; ++index) {
        V9xNv3FbWrite(reserve + ((put + index) << 2), op->words[index]);
    }
    return v9x_gdi_nv34_kick(put + op->count) != 0u ? V9X_GDI_NV34_DONE
                                                    : V9X_GDI_NV34_FAILED;
}

WORD V9X_NV34_FAR v9x_gdi_nv34_text(DWORD reserve, struct v9x_nv34_op *op,
                                    const V9X_GDI_TEXT_OP *text,
                                    const BYTE FAR *bits, WORD rows)
{
    struct v9x_nv34_expand request;
    WORD width_bytes = text->width_bytes;
    WORD height = text->height;
    WORD row_dwords = (WORD)((width_bytes + 3u) >> 2);
    DWORD data;
    DWORD total;
    DWORD put;
    DWORD at;
    DWORD index;
    DWORD chunk = 0ul;
    DWORD left;
    WORD row;
    WORD column;

    /* The pitch is a 16-bit deWidthBytes, so the surface's size is one
     * 16 x 16 multiply. The callback's clip is inclusive. */
    request.limit_bytes = text->base +
                          V9X_LEAF_MUL16((WORD)text->pitch, rows);
    request.offset = text->base;
    request.pitch_bytes = text->pitch;
    request.bytes_per_pixel = text->bytes_per_pixel;
    request.left = (long)(short)text->x;  /* may start left of 0 */
    request.top = text->y;
    request.row_dwords = row_dwords;
    request.height = height;
    request.clip_left = text->clip_left;
    request.clip_top = text->clip_top;
    request.clip_right = (unsigned long)text->clip_right + 1ul;
    request.clip_bottom = (unsigned long)text->clip_bottom + 1ul;
    request.transparent = text->transparent != 0u ? 1ul : 0ul;
    request.foreground = text->foreground;
    request.background = text->background;
    if (v9x_nv34_build_expand(&request, op) != V9X_STATUS_OK) {
        return V9X_GDI_NV34_REFUSED;
    }

    /* The opening, the rows with a header every 128 dwords, the tail: all
     * of it has to fit between the skips and the buffer's end. */
    data = V9X_LEAF_MUL16(row_dwords, height);
    total = op->count + data +
            ((data + V9X_NV34_EXPAND_CHUNK - 1ul) >> 7) + 2ul;
    if (total + 1ul >= V9X_NV34_PUSH_DWORDS - V9X_NV34_PUSH_SKIPS) {
        return V9X_GDI_NV34_REFUSED;
    }
    put = v9x_gdi_nv34_room(reserve, total);
    if (put == V9X_GDI_NV34_NO_ROOM) {
        return V9X_GDI_NV34_FAILED;
    }
    at = reserve + (put << 2);
    for (index = 0ul; index < op->count; ++index) {
        V9xNv3FbWrite(at, op->words[index]);
        at += 4ul;
    }

    /*
     * Each row of the DIB Engine's bitmap is width_bytes, packed; the
     * engine wants whole dwords a row, the bytes in order, so a row's last
     * dword is zero-filled past width_bytes.
     */
    left = data;
    for (row = 0u; row < height; ++row) {
        for (column = 0u; column < width_bytes; column += 4u) {
            DWORD value = (DWORD)bits[column];

            if (column + 1u < width_bytes) {
                value |= (DWORD)bits[column + 1u] << 8;
            }
            if (column + 2u < width_bytes) {
                value |= (DWORD)bits[column + 2u] << 16;
            }
            if (column + 3u < width_bytes) {
                value |= (DWORD)bits[column + 3u] << 24;
            }
            if (chunk == 0ul) {
                chunk = left < V9X_NV34_EXPAND_CHUNK ? left
                                                     : V9X_NV34_EXPAND_CHUNK;
                left -= chunk;
                V9xNv3FbWrite(at, v9x_nv34_expand_data(request.transparent,
                                                       chunk));
                at += 4ul;
            }
            V9xNv3FbWrite(at, value);
            at += 4ul;
            --chunk;
        }
        bits += width_bytes;
    }
    V9xNv3FbWrite(at, V9X_NV34_EXPAND_TAIL_0);
    V9xNv3FbWrite(at + 4ul, V9X_NV34_EXPAND_TAIL_1);
    return v9x_gdi_nv34_kick(put + total) != 0u ? V9X_GDI_NV34_DONE
                                                : V9X_GDI_NV34_FAILED;
}
