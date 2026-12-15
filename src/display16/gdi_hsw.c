/*
 * GDI on the Haswell blitter, for the intel-gma family's arm of
 * gdi_accel.c's BitBlt and its StretchDIBits entry. Contributed by sdz
 * (GitHub PR 54) and measured on the mobile HD 4600 (Dell Precision M4800,
 * docs\plans\gdi-acceleration.md, "Haswell"): screen copies in every
 * overlap direction, destination inversion, XOR with a solid or patterned
 * brush, and the masked icon draws Explorer issues.
 *
 * The ring is the HAL's (src\display32\engines\eng_hsw.c), which the
 * mini-VDD starts at the reserve at HSW_ENGINE_OPEN. GDI and the HAL both
 * enter under the Win16 mutex, so they are serialized, as they are for
 * Gen3 (gdi_gen3.c). Each submission waits for both HAL engines to be
 * idle, appends to the BCS ring after the hardware's TAIL, and uses the
 * status page's sent/completed pair (dwords 1 and 0) exactly as eng_hsw.c
 * does: the HAL reads the sent dword from the page on every submission,
 * so a sequence GDI used is never reused. The run is synchronous: it
 * returns only when the blitter has stored its sequence, so nothing it
 * started is still running when the DIB Engine next touches the screen.
 *
 * Source pixels the blitter reads (an icon's colour rows, a brush tile)
 * are staged in the upper half of the 4 KiB status page
 * (V9X_HSW_GDI_ICON_OFFSET); d3d_hsw.c asserts its own status dwords stay
 * below it.
 *
 * LEAFCODE (velocity9x\leaf16.h), with hsw_blt_pack.c and i9xx_gdi.c,
 * which it calls near; every multiply has 16-bit operands.
 */
#include "gdi_hsw.h"
#include "velocity9x/i9xx_gdi.h"
#include "velocity9x/intel_hsw.h"
#include "velocity9x/hsw_blt_pack.h"

/* runtime.asm. */
extern DWORD FAR PASCAL V9xHardwareBase(void);
extern WORD FAR PASCAL V9xEngineSelector(DWORD linear_base, WORD limit);
extern WORD FAR PASCAL V9xI9xxRingSelector(DWORD linear_base, DWORD limit);
extern DWORD FAR PASCAL V9xI9xxRingRead(DWORD offset);
extern WORD FAR PASCAL V9xI9xxRingCopy(DWORD offset, const DWORD FAR *source,
                                       WORD dwords);
extern DWORD FAR PASCAL V9xI9xxMmioRead(WORD offset);
extern WORD FAR PASCAL V9xI9xxRingKick(WORD tail_register, DWORD tail);
extern WORD FAR PASCAL V9xHswMask(WORD pixel_bytes, DWORD offset,
                                  WORD dest_pitch, const BYTE FAR *src,
                                  WORD src_pitch, WORD bit, WORD width,
                                  WORD height, DWORD colour);
extern WORD FAR PASCAL V9xHswReadIconRow(WORD selector, DWORD offset,
                                         WORD FAR *out);
extern void FAR PASCAL V9xHswConvert565(const BYTE FAR *src, WORD FAR *dst,
                                        WORD width);

/* The status page follows the ring in the reserve. */
#define V9X_GDI_HSW_STATUS V9X_INTEL_HSW_RING_BYTES
#define V9X_GDI_HSW_STATUS_DONE (V9X_GDI_HSW_STATUS)
#define V9X_GDI_HSW_STATUS_SENT (V9X_GDI_HSW_STATUS + 4ul)
#define V9X_GDI_HSW_STAGE (V9X_GDI_HSW_STATUS + V9X_HSW_GDI_ICON_OFFSET)
/* Status-page reads before the engine is declared dead: each is an
 * uncached bus cycle, so this is of the order of a fifth of a second. */
#define V9X_GDI_HSW_POLLS 200000ul
/* Copy bands per submission when the overlap needs banding. */
#define V9X_GDI_HSW_BANDS 32u
/* The register window is one 4 KiB page around the BCS registers. */
#define V9X_GDI_HSW_BCS_REG(reg) ((WORD)((reg) & 0xffful))
#define V9X_GDI_HSW_PAGE_LIMIT 0xfffu
/* The two inline pattern rows XY_MONO_PAT_BLT takes, eight bytes. */
#define V9X_GDI_HSW_MONO_ROWS 8u
/* A brush tile: 8 x 8 RGB565, 128 bytes. */
#define V9X_GDI_HSW_TILE_DWORDS 32u
/* Explorer's icon sheet rows: 32 pixels, cached by row and column. */
#define V9X_GDI_HSW_ICON_ROW_WIDTH 32u
#define V9X_GDI_HSW_ICON_ROW_SLOTS 24u
#define V9X_GDI_HSW_ICON_ROW_STRIDE 13u
/* The largest icon converted for the 565 XOR: 32 x 32. */
#define V9X_GDI_HSW_ICON_MAX 32u

static DWORD v9x_gdi_hsw_reserve;
static DWORD v9x_gdi_hsw_framebuffer;
static DWORD v9x_gdi_hsw_bands;
static struct v9x_i9xx_gdi_copy v9x_gdi_hsw_copy;
static DWORD v9x_gdi_hsw_stream[8u * V9X_GDI_HSW_BANDS +
                                V9X_HSW_MI_FLUSH_DW_DWORDS];
static const DWORD v9x_gdi_hsw_noop;
static const BYTE FAR *v9x_gdi_hsw_icon_bits;
static const BYTE FAR *v9x_gdi_hsw_pattern_bits;
static const BYTE FAR *v9x_gdi_hsw_mask_bits;
static WORD v9x_gdi_hsw_icon_pitch;
static WORD v9x_gdi_hsw_mask_bit;
static WORD v9x_gdi_hsw_stage_pitch;
/* log2(bytes per pixel): 1 for RGB565, 2 for XRGB8888. */
static WORD v9x_gdi_hsw_pixel_shift;
/* BR13 colour depth. */
static DWORD v9x_gdi_hsw_depth;
static DWORD v9x_gdi_hsw_mask_offset;
static DWORD v9x_gdi_hsw_mask_colour;
/* Length of a prepared single command; zero for a banded copy. */
static WORD v9x_gdi_hsw_command_words;

WORD V9X_LEAF_FAR v9x_gdi_hsw_configure(DWORD mmio, DWORD ring, DWORD bytes,
                                         DWORD reserve)
{
    if (mmio == 0ul || ring == 0ul || reserve == 0ul ||
        bytes != V9X_INTEL_HSW_RING_BYTES) {
        return 0u;
    }
    if (V9xEngineSelector(mmio + (V9X_INTEL_HSW_BCS_TAIL & ~0xffful),
                          V9X_GDI_HSW_PAGE_LIMIT) == 0u) {
        return 0u;
    }
    if (V9xI9xxRingSelector(ring, bytes + 0xffful) == 0u) {
        return 0u;
    }
    v9x_gdi_hsw_reserve = reserve;
    v9x_gdi_hsw_framebuffer = V9xHardwareBase() & 0x0ffffffful;
    return v9x_gdi_hsw_framebuffer < reserve ? 1u : 0u;
}

/*
 * For black text on a white background, SRCAND and MERGEPAINT each reduce
 * to replacing only the zero bits with a constant. Explorer sends clipped
 * single scanlines, for which a GPU submission costs more than the stores,
 * so these are drawn by the CPU (V9xHswMask).
 */
static WORD v9x_gdi_hsw_mono_source(const V9X_BITMAP16 FAR *src, WORD sx,
                                    WORD sy, WORD width, WORD height,
                                    const V9X_DRAWMODE FAR *mode)
{
    DWORD offset;
    DWORD end;

    if (mode == 0 || src->bmType != 0 || src->bmPlanes != 1 ||
        src->bmBitsPixel != 1 || src->bmBitsSelector == 0 ||
        src->bmWidthBytes < ((DWORD)src->bmWidth + 7ul) / 8ul) {
        return 0u;
    }
    if ((mode->TextColor & ~0x40000000ul) != 0ul ||
        (mode->bkColor & ~0x40000000ul) != 0x00fffffful) {
        return 0u;
    }
    offset = src->bmBitsOffset + V9X_LEAF_MUL16(sy, src->bmWidthBytes) +
             sx / 8u;
    end = offset + V9X_LEAF_MUL16(height - 1u, src->bmWidthBytes) +
          ((sx & 7u) + width + 7u) / 8u;
    if (offset >= 0x10000ul || end > 0x10000ul || end <= offset) {
        return 0u;
    }
    v9x_gdi_hsw_mask_bits =
        (const BYTE FAR *)MAKELP(src->bmBitsSelector, (WORD)offset);
    v9x_gdi_hsw_mask_bit = sx & 7u;
    v9x_gdi_hsw_icon_pitch = src->bmWidthBytes;
    return 1u;
}

/* A completely transparent strip needs neither cursor exclusion nor an
 * engine fence. */
static WORD v9x_gdi_hsw_mask_unchanged(WORD width, WORD height)
{
    const BYTE FAR *row = v9x_gdi_hsw_mask_bits;
    WORD bytes = (v9x_gdi_hsw_mask_bit + width + 7u) / 8u;
    BYTE first = (BYTE)(0xffu >> v9x_gdi_hsw_mask_bit);
    BYTE last = (BYTE)(0xffu <<
                       ((8u - ((v9x_gdi_hsw_mask_bit + width) & 7u)) & 7u));
    WORD y;
    WORD byte;

    for (y = 0u; y < height; ++y) {
        for (byte = 0u; byte < bytes; ++byte) {
            BYTE mask = byte == 0u ? first : (BYTE)0xffu;

            if (byte + 1u == bytes) {
                mask &= last;
            }
            if ((row[byte] & mask) != mask) {
                return 0u;
            }
        }
        row += v9x_gdi_hsw_icon_pitch;
    }
    return 1u;
}

static WORD v9x_gdi_hsw_icon_source(const V9X_DIB_ENGINE FAR *src, WORD sx,
                                    WORD sy, WORD width, WORD height,
                                    WORD rop, const V9X_DRAWMODE FAR *mode)
{
    DWORD offset;
    DWORD end;
    WORD expected_flags = V9X_DE_MINIDRIVER;

    if (v9x_gdi_hsw_pixel_shift == 1u) {
        expected_flags |= V9X_DE_FIVE6FIVE;
    }
    if (src == 0 || width == 0u || height == 0u ||
        width > V9X_GDI_HSW_ICON_MAX || height > V9X_GDI_HSW_ICON_MAX ||
        (DWORD)sx + width > src->deWidth ||
        (DWORD)sy + height > src->deHeight) {
        return 0u;
    }
    if (rop != V9X_HSW_SRCINVERT) {
        return v9x_gdi_hsw_mono_source((const V9X_BITMAP16 FAR *)src, sx, sy,
                                       width, height, mode);
    }
    if (src->deType != V9X_TYPE_DIBENG || src->dePlanes != 1 ||
        src->deBitsPixel != (8u << v9x_gdi_hsw_pixel_shift) ||
        src->deFlags != expected_flags || src->deBitsSelector == 0 ||
        src->deDeltaScan != src->deWidthBytes ||
        (src->deWidthBytes & 3u) != 0u ||
        ((DWORD)src->deWidth << v9x_gdi_hsw_pixel_shift) >
            src->deWidthBytes ||
        src->deBitsOffset >= 0x10000ul) {
        return 0u;
    }
    offset = src->deBitsOffset + V9X_LEAF_MUL16(sy, src->deWidthBytes) +
             ((DWORD)sx << v9x_gdi_hsw_pixel_shift);
    end = offset + V9X_LEAF_MUL16(height - 1u, src->deWidthBytes) +
          ((DWORD)width << v9x_gdi_hsw_pixel_shift);
    if (offset >= 0x10000ul || end > 0x10000ul || end <= offset) {
        return 0u;
    }
    v9x_gdi_hsw_stage_pitch =
        ((width << v9x_gdi_hsw_pixel_shift) + 3u) & ~3u;
    v9x_gdi_hsw_icon_bits =
        (const BYTE FAR *)MAKELP(src->deBitsSelector, (WORD)offset);
    v9x_gdi_hsw_icon_pitch = src->deWidthBytes;
    return 1u;
}

/* The destination: RGB565 or XRGB8888, dword-aligned, and wholly inside
 * the memory below the reserve. */
static WORD v9x_gdi_hsw_prepare_surface(V9X_DIB_ENGINE FAR *dev, WORD dx,
                                        WORD dy, WORD width, WORD height)
{
    DWORD available = v9x_gdi_hsw_reserve - v9x_gdi_hsw_framebuffer;
    DWORD surface_bytes = V9X_LEAF_MUL16(dev->deWidthBytes, dev->deHeight);

    if (dev->deBitsPixel == 16u && (dev->deFlags & V9X_DE_FIVE6FIVE) != 0u) {
        v9x_gdi_hsw_pixel_shift = 1u;
        v9x_gdi_hsw_depth = 1ul;
    } else if (dev->deBitsPixel == 32u) {
        v9x_gdi_hsw_pixel_shift = 2u;
        v9x_gdi_hsw_depth = V9X_HSW_BR13_DEPTH_32;
    } else {
        return 0u;
    }
    if (((dev->deWidthBytes | dev->deBitsOffset) & 3ul) != 0ul ||
        ((DWORD)dev->deWidth << v9x_gdi_hsw_pixel_shift) >
            dev->deWidthBytes ||
        dev->deBitsOffset > available ||
        surface_bytes > available - dev->deBitsOffset) {
        return 0u;
    }
    v9x_gdi_hsw_copy.x = dx;
    v9x_gdi_hsw_copy.y = dy;
    v9x_gdi_hsw_copy.width = width;
    v9x_gdi_hsw_copy.height = height;
    v9x_gdi_hsw_copy.pitch = dev->deWidthBytes;
    v9x_gdi_hsw_copy.base = v9x_gdi_hsw_framebuffer + dev->deBitsOffset;
    v9x_gdi_hsw_command_words = 0u;
    v9x_gdi_hsw_icon_bits = 0;
    v9x_gdi_hsw_mask_bits = 0;
    v9x_gdi_hsw_pattern_bits = 0;
    return 1u;
}

/*
 * Explorer clips its RGB555 icon sheet to single scanlines and draws them
 * with SRCAND on the 32 bpp desktop. The caller can change a DIB in place,
 * so the source bytes are compared on every hit. A zero-initialized slot
 * already holds the correct conversion of black.
 */
static struct v9x_gdi_hsw_icon_row {
    WORD source[V9X_GDI_HSW_ICON_ROW_WIDTH];
    DWORD native[V9X_GDI_HSW_ICON_ROW_WIDTH];
} v9x_gdi_hsw_icon_rows[V9X_GDI_HSW_ICON_ROW_SLOTS];

/* Win98 DIBENG's RGB555 SRCAND extends bit 0 into all three low bits. */
static DWORD v9x_gdi_hsw_icon_channel(WORD five_bits)
{
    return ((DWORD)five_bits << 3) | ((five_bits & 1u) != 0u ? 7ul : 0ul);
}

const DWORD FAR * V9X_LEAF_FAR v9x_gdi_hsw_icon_row(
    const V9X_DIB_ENGINE FAR *dev, const BYTE FAR *bits, DWORD stride,
    WORD row, WORD x)
{
    WORD raw[V9X_GDI_HSW_ICON_ROW_WIDTH];
    struct v9x_gdi_hsw_icon_row *cached;
    DWORD available = v9x_gdi_hsw_reserve - v9x_gdi_hsw_framebuffer;
    DWORD source_offset = (WORD)(DWORD)bits +
                          V9X_LEAF_MUL16(row, (WORD)stride) + (DWORD)x * 2ul;
    WORD i;

    if (((dev->deWidthBytes | dev->deBitsOffset) & 3ul) != 0ul ||
        (DWORD)dev->deWidth * 4ul > dev->deWidthBytes ||
        dev->deBitsOffset > available ||
        V9X_LEAF_MUL16(dev->deWidthBytes, dev->deHeight) >
            available - dev->deBitsOffset) {
        return 0;
    }
    if (V9xHswReadIconRow((WORD)((DWORD)bits >> 16), source_offset, raw) ==
        0u) {
        return 0;
    }
    cached = &v9x_gdi_hsw_icon_rows[
        (row + (x / V9X_GDI_HSW_ICON_ROW_WIDTH) *
                   V9X_GDI_HSW_ICON_ROW_STRIDE) %
        V9X_GDI_HSW_ICON_ROW_SLOTS];
    for (i = 0u; i < V9X_GDI_HSW_ICON_ROW_WIDTH; ++i) {
        if (cached->source[i] != raw[i]) {
            break;
        }
    }
    /* From the first difference on, convert the rest of the row. */
    for (; i < V9X_GDI_HSW_ICON_ROW_WIDTH; ++i) {
        WORD pixel = raw[i];

        cached->source[i] = pixel;
        cached->native[i] =
            (v9x_gdi_hsw_icon_channel((pixel >> 10) & 31u) << 16) |
            (v9x_gdi_hsw_icon_channel((pixel >> 5) & 31u) << 8) |
            v9x_gdi_hsw_icon_channel(pixel & 31u);
    }
    return cached->native;
}

/*
 * DrawIcon's 32-bit colour image on an RGB565 desktop: convert just the
 * visible rows, then reuse the native-colour staging and the synchronous
 * XOR submission, with its dword-aligned scratch pitch.
 */
WORD V9X_LEAF_FAR v9x_gdi_hsw_prepare_icon_dib(V9X_DIB_ENGINE FAR *dev,
                                                WORD dx, WORD dy, WORD width,
                                                WORD height,
                                                const BYTE FAR *row,
                                                short source_step)
{
    static WORD converted[V9X_GDI_HSW_ICON_MAX * V9X_GDI_HSW_ICON_MAX];
    WORD pitch_words = (width + 1u) & ~1u;
    WORD y;

    if (v9x_gdi_hsw_prepare_surface(dev, dx, dy, width, height) == 0u) {
        return 0u;
    }
    for (y = 0u; y < height; ++y) {
        V9xHswConvert565(row, converted + y * pitch_words, width);
        if (y + 1u < height) {
            row += source_step;
        }
    }
    v9x_gdi_hsw_icon_bits = (const BYTE FAR *)converted;
    v9x_gdi_hsw_icon_pitch = pitch_words * 2u;
    v9x_gdi_hsw_stage_pitch = v9x_gdi_hsw_icon_pitch;
    v9x_gdi_hsw_bands = height;
    return 1u;
}

/* DSTINVERT and PATINVERT: one fill-type command, BR13 onward common. */
static WORD v9x_gdi_hsw_prepare_invert(WORD dx, WORD dy, WORD width,
                                       WORD height, WORD rop,
                                       const V9X_DIB_BRUSH FAR *brush,
                                       const V9X_DRAWMODE FAR *mode)
{
    DWORD *stream = v9x_gdi_hsw_stream;

    v9x_gdi_hsw_bands = 1ul;
    if (rop == V9X_HSW_PATINVERT && brush != 0 &&
        brush->BrushStyle == V9X_BRUSH_STYLE_PATTERN &&
        (brush->BrushFlags & V9X_BRUSH_PATTERNMONO) != 0u && mode != 0) {
        const BYTE FAR *mono =
            ((const V9X_DIB_BRUSH_SOLID FAR *)brush)->Mono;
        WORD row;

        /* XY_MONO_PAT_BLT: opaque foreground and background with the eight
         * realized rows inline. DIBENG has already aligned the brush. */
        stream[0] = V9X_HSW_XY_MONO_PAT_BLT;
        stream[5] = mode->TextColor;
        stream[6] = mode->bkColor;
        stream[7] = 0ul;
        stream[8] = 0ul;
        stream[9] = 0ul;
        for (row = 0u; row < V9X_GDI_HSW_MONO_ROWS; ++row) {
            stream[7u + row / 4u] |=
                (DWORD)mono[row * 4u] << ((row % 4u) * 8u);
        }
        /* The last word is MI_NOOP, for alignment. */
        v9x_gdi_hsw_command_words = 10u;
    } else if (rop == V9X_HSW_PATINVERT && v9x_gdi_hsw_pixel_shift == 1u &&
               brush != 0 && brush->BrushStyle == V9X_BRUSH_STYLE_SOLID &&
               brush->BrushFlags == V9X_BRUSH_DIBENGBRUSH &&
               brush->BrushBpp == 20u) {
        /* DIBENG realizes an off-grid solid RGB colour as an aligned 8x8
         * RGB565 tile (dp16BrushBpp = 20): keep its dither. */
        v9x_gdi_hsw_pattern_bits =
            ((const V9X_DIB_BRUSH16 FAR *)brush)->Bits;
        stream[0] = V9X_HSW_XY_PAT_BLT;
        stream[5] = v9x_gdi_hsw_reserve + V9X_GDI_HSW_STAGE;
        v9x_gdi_hsw_command_words = 6u;
    } else {
        if (rop == V9X_HSW_PATINVERT &&
            (brush == 0 || brush->BrushStyle != V9X_BRUSH_STYLE_SOLID ||
             (brush->BrushFlags & V9X_BRUSH_COLORSOLID) == 0u)) {
            return 0u;
        }
        stream[0] = V9X_HSW_XY_COLOR_BLT;
        stream[5] = rop == V9X_HSW_DSTINVERT ? 0ul :
                    ((const V9X_DIB_BRUSH_SOLID FAR *)brush)->Bits;
        v9x_gdi_hsw_command_words = 6u;
    }
    if (v9x_gdi_hsw_pixel_shift == 2u) {
        stream[0] |= V9X_HSW_BLT_BYTE_MASK;
    }
    stream[1] = (v9x_gdi_hsw_depth << V9X_HSW_BR13_DEPTH_SHIFT) |
                ((DWORD)rop << V9X_HSW_BR13_ROP_SHIFT) |
                v9x_gdi_hsw_copy.pitch;
    stream[2] = ((DWORD)dy << 16) | dx;
    stream[3] = ((DWORD)(dy + height) << 16) | (WORD)(dx + width);
    stream[4] = v9x_gdi_hsw_copy.base;
    return 1u;
}

WORD V9X_LEAF_FAR v9x_gdi_hsw_prepare(V9X_DIB_ENGINE FAR *dev, WORD dx,
                                       WORD dy, WORD sx, WORD sy, WORD width,
                                       WORD height, WORD rop,
                                       const V9X_DIB_ENGINE FAR *source,
                                       const V9X_DIB_BRUSH FAR *brush,
                                       const V9X_DRAWMODE FAR *mode)
{
    if (v9x_gdi_hsw_prepare_surface(dev, dx, dy, width, height) == 0u) {
        return 0u;
    }
    v9x_gdi_hsw_copy.source_x = sx;
    v9x_gdi_hsw_copy.source_y = sy;
    if (rop == V9X_HSW_SRCAND || rop == V9X_HSW_MERGEPAINT ||
        rop == V9X_HSW_SRCINVERT) {
        if (v9x_gdi_hsw_icon_source(source, sx, sy, width, height, rop,
                                    mode) == 0u) {
            return 0u;
        }
        if (v9x_gdi_hsw_mask_bits == 0) {
            v9x_gdi_hsw_bands = height;
            return 1u;
        }
        if (v9x_gdi_hsw_mask_unchanged(width, height) != 0u) {
            return V9X_HSW_MASK_UNCHANGED;
        }
        v9x_gdi_hsw_mask_offset = dev->deBitsOffset +
                                  V9X_LEAF_MUL16(dy, dev->deWidthBytes) +
                                  ((DWORD)dx << v9x_gdi_hsw_pixel_shift);
        v9x_gdi_hsw_mask_colour =
            rop == V9X_HSW_SRCAND ? 0ul : 0x00fffffful;
        return 1u;
    }
    if (rop == V9X_HSW_DSTINVERT || rop == V9X_HSW_PATINVERT) {
        return v9x_gdi_hsw_prepare_invert(dx, dy, width, height, rop, brush,
                                          mode);
    }
    /*
     * HSW PRM Vol 10, Blitter Coordinates: XY_SRC_COPY_BLT chooses the X
     * and Y traversal directions itself for a copy within one base. With
     * cache-line-aligned scanlines the rows occupy disjoint lines, so an
     * overlapping copy is one command.
     */
    if (rop == V9X_HSW_BLT_ROP_SRCCOPY &&
        ((v9x_gdi_hsw_copy.base | v9x_gdi_hsw_copy.pitch) & 63ul) == 0ul &&
        (dx != sx || dy != sy)) {
        v9x_intel_hsw_pack_copy(v9x_gdi_hsw_stream, v9x_gdi_hsw_depth,
                                (WORD)v9x_gdi_hsw_copy.pitch, dx, dy,
                                dx + width, dy + height,
                                v9x_gdi_hsw_copy.base,
                                (WORD)v9x_gdi_hsw_copy.pitch, sx, sy,
                                v9x_gdi_hsw_copy.base);
        v9x_gdi_hsw_command_words = V9X_HSW_XY_SRC_COPY_DWORDS;
        v9x_gdi_hsw_bands = 1ul;
        return 1u;
    }
    return v9x_i9xx_gdi_band_count(&v9x_gdi_hsw_copy, &v9x_gdi_hsw_bands) ==
           V9X_STATUS_OK ? 1u : 0u;
}

/* Both HAL rings have stored every sequence they were sent. */
WORD V9X_LEAF_FAR v9x_gdi_hsw_idle(void)
{
    DWORD polls;

    for (polls = 0ul; polls < V9X_GDI_HSW_POLLS; ++polls) {
        if (V9xI9xxRingRead(V9X_GDI_HSW_STATUS_DONE) ==
                V9xI9xxRingRead(V9X_GDI_HSW_STATUS_SENT) &&
            V9xI9xxRingRead(V9X_GDI_HSW_STATUS +
                            4ul * V9X_INTEL_HSW_STATUS_RCS_DONE) ==
                V9xI9xxRingRead(V9X_GDI_HSW_STATUS +
                                4ul * V9X_INTEL_HSW_STATUS_RCS_SENT)) {
            return 1u;
        }
    }
    return 0u;
}

/* The commands for bands first.. (or the prepared command), then a flush
 * whose post-sync write stores sequence. Returns the dword count. */
static WORD v9x_gdi_hsw_pack_bands(DWORD first, DWORD sequence)
{
    struct v9x_i9xx_gdi_band band;
    WORD count = 0u;
    DWORD i;

    if (v9x_gdi_hsw_command_words != 0u) {
        v9x_intel_hsw_pack_flush(
            v9x_gdi_hsw_stream + v9x_gdi_hsw_command_words,
            v9x_gdi_hsw_reserve + V9X_GDI_HSW_STATUS_DONE, sequence);
        return v9x_gdi_hsw_command_words + V9X_HSW_MI_FLUSH_DW_DWORDS;
    }
    for (i = first;
         i < v9x_gdi_hsw_bands && i - first < V9X_GDI_HSW_BANDS; ++i) {
        WORD x;
        WORD y;

        v9x_i9xx_gdi_band_at(&v9x_gdi_hsw_copy, i, &band);
        x = (WORD)(v9x_gdi_hsw_copy.x + band.left);
        y = (WORD)(v9x_gdi_hsw_copy.y + band.top);
        v9x_intel_hsw_pack_copy(
            v9x_gdi_hsw_stream + count, v9x_gdi_hsw_depth,
            (WORD)v9x_gdi_hsw_copy.pitch, x, y, (WORD)(x + band.width),
            (WORD)(y + band.height), v9x_gdi_hsw_copy.base,
            (WORD)v9x_gdi_hsw_copy.pitch,
            (WORD)(v9x_gdi_hsw_copy.source_x + band.left),
            (WORD)(v9x_gdi_hsw_copy.source_y + band.top),
            v9x_gdi_hsw_copy.base);
        count += V9X_HSW_XY_SRC_COPY_DWORDS;
    }
    /* MI_FLUSH_DW makes the writes CPU-visible before it signals. */
    v9x_intel_hsw_pack_flush(v9x_gdi_hsw_stream + count,
                             v9x_gdi_hsw_reserve + V9X_GDI_HSW_STATUS_DONE,
                             sequence);
    return count + V9X_HSW_MI_FLUSH_DW_DWORDS;
}

/* Stage rows first.. of the icon into the status page's upper half and
 * prepare the SRCINVERT copy from there. */
static WORD v9x_gdi_hsw_stage_icon(WORD first, WORD rows)
{
    DWORD dest = V9X_GDI_HSW_STAGE;
    const BYTE FAR *src = v9x_gdi_hsw_icon_bits +
                          first * v9x_gdi_hsw_icon_pitch;
    WORD row_bytes = (WORD)v9x_gdi_hsw_copy.width << v9x_gdi_hsw_pixel_shift;
    WORD dwords = row_bytes / 4u;
    WORD row;

    if (v9x_gdi_hsw_icon_pitch == row_bytes &&
        v9x_gdi_hsw_stage_pitch == row_bytes) {
        /* No padding on either side: every row in one transfer. */
        if (V9xI9xxRingCopy(dest, (const DWORD FAR *)src, dwords * rows) ==
            0u) {
            return 0u;
        }
    } else {
        for (row = 0u; row < rows; ++row) {
            if (dwords != 0u &&
                V9xI9xxRingCopy(dest, (const DWORD FAR *)src, dwords) == 0u) {
                return 0u;
            }
            /* An odd RGB565 span ends with two bytes. Pad in the scratch
             * rather than read the next pixel, which may be past the
             * selector. */
            if ((row_bytes & 2u) != 0u) {
                DWORD last = *(const WORD FAR *)(src + row_bytes - 2u);

                if (V9xI9xxRingCopy(dest + row_bytes - 2u, &last, 1u) == 0u) {
                    return 0u;
                }
            }
            dest += v9x_gdi_hsw_stage_pitch;
            src += v9x_gdi_hsw_icon_pitch;
        }
    }
    v9x_intel_hsw_pack_copy(
        v9x_gdi_hsw_stream, v9x_gdi_hsw_depth, (WORD)v9x_gdi_hsw_copy.pitch,
        (WORD)v9x_gdi_hsw_copy.x, (WORD)(v9x_gdi_hsw_copy.y + first),
        (WORD)(v9x_gdi_hsw_copy.x + v9x_gdi_hsw_copy.width),
        (WORD)(v9x_gdi_hsw_copy.y + first + rows), v9x_gdi_hsw_copy.base,
        v9x_gdi_hsw_stage_pitch, 0u, 0u,
        v9x_gdi_hsw_reserve + V9X_GDI_HSW_STAGE);
    v9x_gdi_hsw_stream[1] =
        (v9x_gdi_hsw_stream[1] & ~V9X_HSW_BR13_ROP_MASK) |
        ((DWORD)V9X_HSW_SRCINVERT << V9X_HSW_BR13_ROP_SHIFT);
    v9x_gdi_hsw_command_words = V9X_HSW_XY_SRC_COPY_DWORDS;
    return 1u;
}

/* The BCS ring is on, at the reserve. Off after a mode set or a DOS box
 * until the engine is opened again, which is not a failure of the engine:
 * the caller declines without poisoning. */
static WORD v9x_gdi_hsw_ring_ready(void)
{
    if ((V9xI9xxMmioRead(V9X_GDI_HSW_BCS_REG(V9X_INTEL_HSW_BCS_CTL)) &
         V9X_INTEL_HSW_CTL_ENABLE) == 0ul) {
        return 0u;
    }
    return V9xI9xxMmioRead(V9X_GDI_HSW_BCS_REG(V9X_INTEL_HSW_BCS_START)) ==
           v9x_gdi_hsw_reserve ? 1u : 0u;
}

WORD V9X_LEAF_FAR v9x_gdi_hsw_run(V9X_GDI_STATS FAR *stats)
{
    struct v9x_i9xx_ring_plan plan;
    DWORD first;
    DWORD head;
    DWORD tail;
    DWORD sequence;
    DWORD pad;
    DWORD polls;
    WORD batch = V9X_GDI_HSW_BANDS;
    WORD count;
    WORD failure = V9X_GDI_GEN3_FAILED;

    /* The CPU mask path draws without the ring. */
    if (v9x_gdi_hsw_mask_bits == 0 && v9x_gdi_hsw_ring_ready() == 0u) {
        return V9X_GDI_HSW_NOT_READY;
    }
    if (v9x_gdi_hsw_idle() == 0u) {
        ++stats->idle_timeouts;
        return failure;
    }
    if (v9x_gdi_hsw_mask_bits != 0) {
        return V9xHswMask(1u << v9x_gdi_hsw_pixel_shift,
                          v9x_gdi_hsw_mask_offset,
                          (WORD)v9x_gdi_hsw_copy.pitch,
                          v9x_gdi_hsw_mask_bits, v9x_gdi_hsw_icon_pitch,
                          v9x_gdi_hsw_mask_bit,
                          (WORD)v9x_gdi_hsw_copy.width,
                          (WORD)v9x_gdi_hsw_copy.height,
                          v9x_gdi_hsw_mask_colour) != 0u ?
               V9X_GDI_GEN3_DONE : failure;
    }
    if (v9x_gdi_hsw_pattern_bits != 0 &&
        V9xI9xxRingCopy(V9X_GDI_HSW_STAGE,
                        (const DWORD FAR *)v9x_gdi_hsw_pattern_bits,
                        V9X_GDI_HSW_TILE_DWORDS) == 0u) {
        return failure;
    }
    if (v9x_gdi_hsw_icon_bits != 0) {
        batch = (WORD)V9X_HSW_GDI_ICON_BYTES / v9x_gdi_hsw_stage_pitch;
    }
    for (first = 0ul; first < v9x_gdi_hsw_bands; first += batch) {
        if (v9x_gdi_hsw_icon_bits != 0) {
            WORD rows = (WORD)(v9x_gdi_hsw_bands - first);

            if (v9x_gdi_hsw_stage_icon((WORD)first,
                                       rows < batch ? rows : batch) == 0u) {
                return failure;
            }
        }
        sequence = V9xI9xxRingRead(V9X_GDI_HSW_STATUS_SENT) + 1ul;
        count = v9x_gdi_hsw_pack_bands(first, sequence);
        head = V9xI9xxMmioRead(V9X_GDI_HSW_BCS_REG(V9X_INTEL_HSW_BCS_HEAD)) &
               V9X_INTEL_HSW_HEAD_MASK;
        tail = V9xI9xxMmioRead(V9X_GDI_HSW_BCS_REG(V9X_INTEL_HSW_BCS_TAIL)) &
               V9X_INTEL_HSW_TAIL_MASK;
        if (v9x_i9xx_ring_plan(head, tail, V9X_GDI_HSW_STATUS, count,
                               &plan) != V9X_STATUS_OK) {
            return failure;
        }
        for (pad = 0ul; pad < plan.pad_dwords; ++pad) {
            if (V9xI9xxRingCopy(tail + (pad << 2), &v9x_gdi_hsw_noop, 1u) ==
                0u) {
                return failure;
            }
        }
        if (V9xI9xxRingCopy(plan.command_tail, v9x_gdi_hsw_stream, count) ==
                0u ||
            V9xI9xxRingCopy(V9X_GDI_HSW_STATUS_SENT, &sequence, 1u) == 0u ||
            V9xI9xxRingKick(V9X_GDI_HSW_BCS_REG(V9X_INTEL_HSW_BCS_TAIL),
                            plan.next_tail) == 0u) {
            return failure;
        }
        /* Once one band has run the DIB Engine cannot replay an overlap. */
        failure = V9X_GDI_GEN3_DONE_FAILED;
        stats->last_status_issued = sequence;
        for (polls = 0ul; polls < V9X_GDI_HSW_POLLS; ++polls) {
            if (V9xI9xxRingRead(V9X_GDI_HSW_STATUS_DONE) == sequence) {
                break;
            }
        }
        if (polls == V9X_GDI_HSW_POLLS) {
            ++stats->idle_timeouts;
            return failure;
        }
    }
    return V9X_GDI_GEN3_DONE;
}
