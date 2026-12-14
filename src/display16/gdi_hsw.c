/* Haswell GDI screen copies, inversion and masked bitmap drawing. GDI and DirectDraw
 * enter under the Win16 mutex. Wait for both HAL engines, append to the
 * existing BCS ring, and use the same sent/completed pair as eng_hsw.c. */
#include "gdi_hsw.h"
#include "velocity9x/i9xx_gdi.h"
#include "velocity9x/intel_hsw.h"
#include "velocity9x/hsw_blt_pack.h"

extern DWORD FAR PASCAL V9xHardwareBase(void);
extern WORD FAR PASCAL V9xEngineSelector(DWORD base, WORD limit);
extern WORD FAR PASCAL V9xI9xxRingSelector(DWORD base, DWORD limit);
extern DWORD FAR PASCAL V9xI9xxRingRead(DWORD offset);
extern WORD FAR PASCAL V9xI9xxRingCopy(DWORD offset, const DWORD FAR *source, WORD count);
extern DWORD FAR PASCAL V9xI9xxMmioRead(WORD offset);
extern WORD FAR PASCAL V9xI9xxRingKick(WORD reg, DWORD tail);

#define HSW_STATUS V9X_INTEL_HSW_RING_BYTES
#define HSW_POLLS 200000ul
#define HSW_BANDS 32u
/* Map the BCS register page into a Win16 selector. */
#define BCS_REG(reg) ((WORD)((reg) & 0xffful))

static DWORD reserve_offset, framebuffer_offset, band_count;
static struct v9x_i9xx_gdi_copy copy;
static DWORD stream[8 * HSW_BANDS + 4];
static const DWORD noop;
static const BYTE FAR *icon_bits;
static const BYTE FAR *pattern_bits;
static WORD icon_pitch, mask_bit, stage_pitch;
static WORD pixel_shift; /* log2(bytes per pixel): 1 for RGB565, 2 for XRGB8888. */
static DWORD blt_depth;  /* BR13 colour depth. */
static const BYTE FAR *mask_bits;
static DWORD mask_offset, mask_colour;
extern WORD FAR PASCAL V9xHswMask(WORD pixel_bytes, DWORD offset, WORD dest_pitch, const BYTE FAR *src,
                                   WORD src_pitch, WORD bit, WORD width, WORD height,
                                   DWORD colour);
static WORD rectangle_words; /* Length of a prepared command, zero for banded copies. */

WORD V9X_LEAF_FAR v9x_gdi_hsw_configure(DWORD mmio, DWORD ring, DWORD bytes,
                                         DWORD reserve)
{
    if (!mmio || !ring || !reserve || bytes != V9X_INTEL_HSW_RING_BYTES ||
        !V9xEngineSelector(mmio + (V9X_INTEL_HSW_BCS_TAIL & ~0xffful), 0xfffu) ||
        !V9xI9xxRingSelector(ring, bytes + 0xffful))
        return 0u;
    reserve_offset = reserve;
    framebuffer_offset = V9xHardwareBase() & 0x0ffffffful;
    return framebuffer_offset < reserve;
}

/* For black text and white background, SRCAND and MERGEPAINT each
 * reduce to replacing only zero bits with a constant. Explorer sends
 * clipped single scanlines for which a GPU kick costs more than stores. */
static WORD hsw_mono_source(const V9X_BITMAP16 FAR *src, WORD sx, WORD sy,
                            WORD width, WORD height, const V9X_DRAWMODE FAR *mode)
{
    DWORD offset, end;
    if (!mode || src->bmType != 0 || src->bmPlanes != 1 || src->bmBitsPixel != 1 ||
        !src->bmBitsSelector || src->bmWidthBytes < ((DWORD)src->bmWidth + 7) / 8 ||
        (mode->TextColor & ~0x40000000ul) != 0 ||
        (mode->bkColor & ~0x40000000ul) != 0x00fffffful)
        return 0;
    offset = src->bmBitsOffset + V9X_LEAF_MUL16(sy, src->bmWidthBytes) + sx / 8;
    end = offset + V9X_LEAF_MUL16(height - 1, src->bmWidthBytes) +
          ((sx & 7) + width + 7) / 8;
    if (offset >= 0x10000ul || end > 0x10000ul || end <= offset)
        return 0;
    mask_bits = (const BYTE FAR *)MAKELP(src->bmBitsSelector, (WORD)offset);
    mask_bit = sx & 7;
    icon_pitch = src->bmWidthBytes;
    return 1;
}

/* A completely transparent strip needs neither cursor exclusion nor an engine fence. */
static WORD hsw_mask_unchanged(WORD width, WORD height)
{
    const BYTE FAR *row = mask_bits;
    WORD y, byte, bytes = (mask_bit + width + 7) / 8;
    BYTE first = (BYTE)(0xffu >> mask_bit);
    BYTE last = (BYTE)(0xffu << ((8 - ((mask_bit + width) & 7)) & 7));
    for (y = 0; y < height; ++y) {
        for (byte = 0; byte < bytes; ++byte) {
            BYTE mask = byte == 0 ? first : 0xffu;
            if (byte + 1 == bytes)
                mask &= last;
            if ((row[byte] & mask) != mask)
                return 0;
        }
        row += icon_pitch;
    }
    return 1;
}

static WORD hsw_icon_source(const V9X_DIB_ENGINE FAR *src, WORD sx, WORD sy,
                            WORD width, WORD height, WORD rop, const V9X_DRAWMODE FAR *mode)
{
    DWORD offset, end;
    WORD expected_flags = V9X_DE_MINIDRIVER;
    if (pixel_shift == 1u)
        expected_flags |= V9X_DE_FIVE6FIVE;
    if (!src || !width || !height || width > 32 || height > 32 ||
        (DWORD)sx + width > src->deWidth || (DWORD)sy + height > src->deHeight)
        return 0;
    if (rop != V9X_HSW_SRCINVERT)
        return hsw_mono_source((const V9X_BITMAP16 FAR *)src, sx, sy, width, height, mode);
    if (src->deType != V9X_TYPE_DIBENG || src->dePlanes != 1 ||
        src->deBitsPixel != (8u << pixel_shift) || src->deFlags != expected_flags ||
        !src->deBitsSelector ||
        src->deDeltaScan != src->deWidthBytes || (src->deWidthBytes & 3) ||
        ((DWORD)src->deWidth << pixel_shift) > src->deWidthBytes || src->deBitsOffset >= 0x10000ul)
        return 0;
    offset = src->deBitsOffset + V9X_LEAF_MUL16(sy, src->deWidthBytes) + ((DWORD)sx << pixel_shift);
    end = offset + V9X_LEAF_MUL16(height - 1, src->deWidthBytes) + ((DWORD)width << pixel_shift);
    if (offset >= 0x10000ul || end > 0x10000ul || end <= offset)
        return 0;
    stage_pitch = ((width << pixel_shift) + 3u) & ~3u;
    icon_bits = (const BYTE FAR *)MAKELP(src->deBitsSelector, (WORD)offset);
    icon_pitch = src->deWidthBytes;
    return 1;
}

static WORD hsw_prepare_surface(V9X_DIB_ENGINE FAR *dev, WORD dx, WORD dy,
                                WORD width, WORD height)
{
    DWORD available = reserve_offset - framebuffer_offset;
    DWORD surface_bytes = V9X_LEAF_MUL16(dev->deWidthBytes, dev->deHeight);

    if (dev->deBitsPixel == 16u && (dev->deFlags & V9X_DE_FIVE6FIVE)) {
        pixel_shift = 1u;
        blt_depth = 1ul;
    } else if (dev->deBitsPixel == 32u) {
        pixel_shift = 2u;
        blt_depth = 3ul;
    } else {
        return 0u;
    }
    if (((dev->deWidthBytes | dev->deBitsOffset) & 3ul) ||
        ((DWORD)dev->deWidth << pixel_shift) > dev->deWidthBytes ||
        dev->deBitsOffset > available || surface_bytes > available - dev->deBitsOffset)
        return 0u;
    copy.x = dx;
    copy.y = dy;
    copy.width = width;
    copy.height = height;
    copy.pitch = dev->deWidthBytes;
    copy.base = framebuffer_offset + dev->deBitsOffset;
    rectangle_words = 0;
    icon_bits = 0;
    mask_bits = 0;
    pattern_bits = 0;
    return 1u;
}

/* Explorer clips its RGB555 icon sheet to individual scanlines. The caller
 * can change a DIB in place, so validate the source bytes on every hit. A
 * zero-initialized entry already contains the correct conversion of black. */
#define ICON_ROW_WIDTH 32u
#define ICON_ROW_SLOTS 24u
static struct icon_row {
    WORD source[ICON_ROW_WIDTH];
    DWORD native[ICON_ROW_WIDTH];
} icon_rows[ICON_ROW_SLOTS];

extern WORD FAR PASCAL V9xHswReadIconRow(WORD selector, DWORD offset, WORD FAR *out);

static DWORD hsw_icon_channel(WORD five_bits)
{
    /* Win98 DIBENG's RGB555 SRCAND extends bit 0 into all three low bits. */
    return ((DWORD)five_bits << 3) | ((five_bits & 1u) ? 7u : 0u);
}

const DWORD FAR * V9X_LEAF_FAR v9x_gdi_hsw_icon_row(
    const V9X_DIB_ENGINE FAR *dev, const BYTE FAR *bits, DWORD stride, WORD row, WORD x)
{
    WORD raw[ICON_ROW_WIDTH], i;
    struct icon_row *cached;
    DWORD available = reserve_offset - framebuffer_offset;
    DWORD source_offset = (WORD)(DWORD)bits + V9X_LEAF_MUL16(row, (WORD)stride) + (DWORD)x * 2u;

    if (((dev->deWidthBytes | dev->deBitsOffset) & 3ul) ||
        (DWORD)dev->deWidth * 4ul > dev->deWidthBytes ||
        dev->deBitsOffset > available ||
        V9X_LEAF_MUL16(dev->deWidthBytes, dev->deHeight) > available - dev->deBitsOffset ||
        !V9xHswReadIconRow((WORD)((DWORD)bits >> 16), source_offset, raw))
        return NULL;

    cached = &icon_rows[(row + (x / ICON_ROW_WIDTH) * 13u) % ICON_ROW_SLOTS];
    for (i = 0; i < ICON_ROW_WIDTH; ++i) {
        if (cached->source[i] != raw[i]) {
            for (; i < ICON_ROW_WIDTH; ++i) {
                WORD pixel = raw[i];
                cached->source[i] = pixel;
                cached->native[i] = (hsw_icon_channel((pixel >> 10) & 31u) << 16) |
                                    (hsw_icon_channel((pixel >> 5) & 31u) << 8) |
                                     hsw_icon_channel(pixel & 31u);
            }
            break;
        }
    }
    return cached->native;
}

extern void FAR PASCAL V9xHswConvert565(const BYTE FAR *src, WORD FAR *dst, WORD width);

/* Convert just the visible rows. Reuse the native-colour icon staging and
 * synchronous XOR submission, including its dword-aligned scratch pitch. */
WORD V9X_LEAF_FAR v9x_gdi_hsw_prepare_icon_dib(V9X_DIB_ENGINE FAR *dev, WORD dx, WORD dy,
                                                WORD width, WORD height, const BYTE FAR *row,
                                                short source_step)
{
    static WORD converted[32 * 32];
    WORD y, pitch_words = (width + 1u) & ~1u;
    if (!hsw_prepare_surface(dev, dx, dy, width, height))
        return 0u;
    for (y = 0; y < height; ++y) {
        V9xHswConvert565(row, converted + y * pitch_words, width);
        if (y + 1u < height)
            row += source_step;
    }
    icon_bits = (const BYTE FAR *)converted;
    icon_pitch = stage_pitch = pitch_words * 2u;
    band_count = height;
    return 1u;
}

WORD V9X_LEAF_FAR v9x_gdi_hsw_prepare(V9X_DIB_ENGINE FAR *dev, WORD dx, WORD dy,
                                       WORD sx, WORD sy, WORD width, WORD height,
                                       WORD rop, const V9X_DIB_ENGINE FAR *source,
                                       const V9X_DIB_BRUSH FAR *brush,
                                       const V9X_DRAWMODE FAR *mode)
{
    if (!hsw_prepare_surface(dev, dx, dy, width, height))
        return 0u;
    copy.source_x = sx;
    copy.source_y = sy;
    if (rop == V9X_HSW_SRCAND || rop == V9X_HSW_MERGEPAINT || rop == V9X_HSW_SRCINVERT) {
        if (!hsw_icon_source(source, sx, sy, width, height, rop, mode))
            return 0;
        if (mask_bits) {
            if (hsw_mask_unchanged(width, height))
                return V9X_HSW_MASK_UNCHANGED;
            mask_offset = dev->deBitsOffset + V9X_LEAF_MUL16(dy, dev->deWidthBytes) +
                          ((DWORD)dx << pixel_shift);
            mask_colour = rop == V9X_HSW_SRCAND ? 0ul : 0x00fffffful;
        } else {
            band_count = height;
        }
        return 1;
    }
    if (rop == V9X_HSW_DSTINVERT || rop == V9X_HSW_PATINVERT) {
        band_count = 1;
        if (rop == V9X_HSW_PATINVERT && brush &&
            brush->BrushStyle == V9X_BRUSH_STYLE_PATTERN &&
            (brush->BrushFlags & V9X_BRUSH_PATTERNMONO) && mode) {
            const BYTE FAR *mono = ((const V9X_DIB_BRUSH_SOLID FAR *)brush)->Mono;
            WORD row;
            /* XY_MONO_PAT_BLT: opaque foreground/background with the eight
             * realized rows supplied inline. DIBENG has aligned the brush. */
            stream[0] = V9X_HSW_XY_MONO_PAT_BLT;
            stream[5] = mode->TextColor;
            stream[6] = mode->bkColor;
            stream[7] = stream[8] = stream[9] = 0ul;
            for (row = 0; row < 8; ++row)
                stream[7 + row / 4] |= (DWORD)mono[row * 4] << ((row % 4) * 8);
            rectangle_words = 10; /* Last word is MI_NOOP for alignment. */
        } else if (rop == V9X_HSW_PATINVERT && pixel_shift == 1u && brush &&
                   brush->BrushStyle == V9X_BRUSH_STYLE_SOLID &&
                   brush->BrushFlags == V9X_BRUSH_DIBENGBRUSH && brush->BrushBpp == 20u) {
            /* DIBENG realizes off-grid solid RGB colours as an aligned
             * 8x8 RGB565 tile (dp16BrushBpp = 20). Preserve its dither. */
            pattern_bits = ((const V9X_DIB_BRUSH16 FAR *)brush)->Bits;
            stream[0] = V9X_HSW_XY_PAT_BLT;
            stream[5] = reserve_offset + HSW_STATUS + V9X_HSW_GDI_ICON_OFFSET;
            rectangle_words = 6;
        } else {
            if (rop == V9X_HSW_PATINVERT &&
                (!brush || brush->BrushStyle != V9X_BRUSH_STYLE_SOLID ||
                 !(brush->BrushFlags & V9X_BRUSH_COLORSOLID)))
                return 0u;
            stream[0] = V9X_HSW_XY_COLOR_BLT;
            stream[5] = rop == V9X_HSW_DSTINVERT ? 0ul :
                        ((const V9X_DIB_BRUSH_SOLID FAR *)brush)->Bits;
            rectangle_words = 6;
        }
        if (pixel_shift == 2u)
            stream[0] |= V9X_HSW_BLT_BYTE_MASK;
        stream[1] = (blt_depth << 24) | ((DWORD)rop << 16) | copy.pitch;
        stream[2] = ((DWORD)dy << 16) | dx;
        stream[3] = ((DWORD)(dy + height) << 16) | (WORD)(dx + width);
        stream[4] = copy.base;
        return 1u;
    }
    /* Haswell PRM vol. 10, Blitter Coordinates: XY_SRC_COPY_BLT chooses
     * the X and Y traversal directions for copies with the same base.
     * With cache-line-aligned scanlines the rows occupy disjoint lines. */
    if (rop == V9X_HSW_BLT_ROP_SRCCOPY && !((copy.base | copy.pitch) & 63ul) &&
        (dx != sx || dy != sy)) {
        v9x_hsw_pack_copy(stream, blt_depth, (WORD)copy.pitch, dx, dy,
                          dx + width, dy + height, copy.base,
                          (WORD)copy.pitch, sx, sy, copy.base);
        rectangle_words = 8;
        band_count = 1;
        return 1u;
    }
    return v9x_i9xx_gdi_band_count(&copy, &band_count) == V9X_STATUS_OK;
}

WORD V9X_LEAF_FAR v9x_gdi_hsw_idle(void)
{
    DWORD polls;
    for (polls = 0; polls < HSW_POLLS; ++polls) {
        if (V9xI9xxRingRead(HSW_STATUS) == V9xI9xxRingRead(HSW_STATUS + 4ul) &&
            V9xI9xxRingRead(HSW_STATUS + 4ul * V9X_INTEL_HSW_STATUS_RCS_DONE) ==
            V9xI9xxRingRead(HSW_STATUS + 4ul * V9X_INTEL_HSW_STATUS_RCS_SENT))
            return 1u;
    }
    return 0u;
}

static WORD hsw_pack_bands(DWORD first, DWORD sequence)
{
    struct v9x_i9xx_gdi_band band;
    WORD count = 0u;
    DWORD i;
    if (rectangle_words) {
        v9x_hsw_pack_flush(stream + rectangle_words, reserve_offset + HSW_STATUS, sequence);
        return rectangle_words + 4u;
    }
    for (i = first; i < band_count && i - first < HSW_BANDS; ++i) {
        WORD x, y;
        v9x_i9xx_gdi_band_at(&copy, i, &band);
        x = (WORD)(copy.x + band.left);
        y = (WORD)(copy.y + band.top);
        v9x_hsw_pack_copy(stream + count, blt_depth, (WORD)copy.pitch, x, y,
                          (WORD)(x + band.width), (WORD)(y + band.height), copy.base,
                          (WORD)copy.pitch, (WORD)(copy.source_x + band.left),
                          (WORD)(copy.source_y + band.top), copy.base);
        count += 8u;
    }
    /* MI_FLUSH_DW makes the writes CPU-visible before signalling completion. */
    v9x_hsw_pack_flush(stream + count, reserve_offset + HSW_STATUS, sequence);
    return count + 4u;
}

static WORD hsw_stage_icon(WORD first, WORD rows)
{
    WORD row;
    DWORD dest = HSW_STATUS + V9X_HSW_GDI_ICON_OFFSET;
    const BYTE FAR *src = icon_bits + first * icon_pitch;
    WORD row_bytes = (WORD)copy.width << pixel_shift;
    WORD dwords = row_bytes / 4;
    /* With no padding on either side, all rows fit in one transfer. */
    if (icon_pitch == row_bytes && stage_pitch == row_bytes) {
        if (!V9xI9xxRingCopy(dest, (const DWORD FAR *)src, dwords * rows))
            return 0;
    } else {
        for (row = 0; row < rows; ++row) {
            if (dwords && !V9xI9xxRingCopy(dest, (const DWORD FAR *)src, dwords))
                return 0;
            /* An odd RGB565 span ends with two bytes. Pad in scratch rather
             * than reading the next pixel (possibly beyond the selector). */
            if (row_bytes & 2u) {
                DWORD last = *(const WORD FAR *)(src + row_bytes - 2);
                if (!V9xI9xxRingCopy(dest + row_bytes - 2, &last, 1))
                    return 0;
            }
            dest += stage_pitch;
            src += icon_pitch;
        }
    }
    v9x_hsw_pack_copy(stream, blt_depth, (WORD)copy.pitch, (WORD)copy.x,
                      (WORD)(copy.y + first), (WORD)(copy.x + copy.width),
                      (WORD)(copy.y + first + rows), copy.base,
                      stage_pitch, 0, 0,
                      reserve_offset + HSW_STATUS + V9X_HSW_GDI_ICON_OFFSET);
    stream[1] = (stream[1] & ~0x00ff0000ul) | ((DWORD)V9X_HSW_SRCINVERT << 16);
    rectangle_words = 8;
    return 1;
}

WORD V9X_LEAF_FAR v9x_gdi_hsw_run(V9X_GDI_STATS FAR *stats)
{
    DWORD first, head, tail, sequence, pad, polls;
    struct v9x_i9xx_ring_plan plan;
    WORD batch = HSW_BANDS, count;
    WORD failure = V9X_GDI_GEN3_FAILED;

    if (!mask_bits &&
        (!(V9xI9xxMmioRead(BCS_REG(V9X_INTEL_HSW_BCS_CTL)) & V9X_INTEL_HSW_CTL_ENABLE) ||
         V9xI9xxMmioRead(BCS_REG(V9X_INTEL_HSW_BCS_START)) != reserve_offset))
        return failure;
    if (!v9x_gdi_hsw_idle()) {
        ++stats->idle_timeouts;
        return failure;
    }
    if (mask_bits)
        return V9xHswMask(1u << pixel_shift, mask_offset, (WORD)copy.pitch, mask_bits, icon_pitch, mask_bit,
                          (WORD)copy.width, (WORD)copy.height, mask_colour) ?
               V9X_GDI_GEN3_DONE : failure;
    if (pattern_bits && !V9xI9xxRingCopy(HSW_STATUS + V9X_HSW_GDI_ICON_OFFSET,
                                        (const DWORD FAR *)pattern_bits, 32u))
        return failure;
    if (icon_bits)
        batch = (WORD)V9X_HSW_GDI_ICON_BYTES / stage_pitch;
    for (first = 0; first < band_count; first += batch) {
        if (icon_bits) {
            WORD rows = (WORD)(band_count - first);
            if (!hsw_stage_icon((WORD)first, rows < batch ? rows : batch))
                return failure;
        }
        sequence = V9xI9xxRingRead(HSW_STATUS + 4ul) + 1ul;
        count = hsw_pack_bands(first, sequence);
        head = V9xI9xxMmioRead(BCS_REG(V9X_INTEL_HSW_BCS_HEAD)) & V9X_INTEL_HSW_HEAD_MASK;
        tail = V9xI9xxMmioRead(BCS_REG(V9X_INTEL_HSW_BCS_TAIL)) & V9X_INTEL_HSW_TAIL_MASK;
        if (v9x_i9xx_ring_plan(head, tail, HSW_STATUS, count, &plan) != V9X_STATUS_OK)
            return failure;
        for (pad = 0; pad < plan.pad_dwords; ++pad) {
            if (!V9xI9xxRingCopy(tail + (pad << 2), &noop, 1u))
                return failure;
        }
        if (!V9xI9xxRingCopy(plan.command_tail, stream, count) ||
            !V9xI9xxRingCopy(HSW_STATUS + 4ul, &sequence, 1u) ||
            !V9xI9xxRingKick(BCS_REG(V9X_INTEL_HSW_BCS_TAIL), plan.next_tail))
            return failure;
        /* Once even one band has run the DIB Engine cannot replay an overlap. */
        failure = V9X_GDI_GEN3_DONE_FAILED;
        stats->last_status_issued = sequence;
        for (polls = 0; polls < HSW_POLLS; ++polls) {
            if (V9xI9xxRingRead(HSW_STATUS) == sequence)
                break;
        }
        if (polls == HSW_POLLS) {
            ++stats->idle_timeouts;
            return failure;
        }
    }
    return V9X_GDI_GEN3_DONE;
}
