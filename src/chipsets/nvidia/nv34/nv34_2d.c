/*
 * NVIDIA GeForce FX 5200 (NV34) 2D engine builders; see nv34_2d.h.
 *
 * The bring-up follows xf86-video-nv's NVLoadStateExt (nv_hw.c, commit
 * 8234bcee) for NV_ARCH_30, in its order; the line numbers below are that
 * file's. The PTIMER writes at 949-952 are left out: they index a 32-bit
 * pointer with byte offsets, so they land at 9800h, 9840h, 9500h and
 * 9400h, and 2D needs neither reading
 * (docs\decisions\2026-12-06-nv34-2d-engine-writes.md).
 *
 * xf86-video-nv, nv_hw.c and nv_xaa.c, carry NVIDIA's notice:
 *
 *   Copyright (c) 2003 NVIDIA, Corporation
 *
 *   Permission is hereby granted, free of charge, to any person obtaining
 *   a copy of this software and associated documentation files (the
 *   "Software"), to deal in the Software without restriction, including
 *   without limitation the rights to use, copy, modify, merge, publish,
 *   distribute, sublicense, and/or sell copies of the Software, and to
 *   permit persons to whom the Software is furnished to do so, subject to
 *   the following conditions: The above copyright notice and this
 *   permission notice shall be included in all copies or substantial
 *   portions of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT
 *   WARRANTY OF ANY KIND.
 */
#include "velocity9x/nv34_2d.h"

/* Method tags (nv_dma.h): subchannel << 13 | method. Subchannels as
 * NVResetGraphics binds them: 0 surfaces, 1 ROP, 2 pattern, 3 clip,
 * 4 line, 5 blit, 6 GDI rectangle, 7 image from CPU. */
#define V9X_NV34_SURFACE_FORMAT     0x00000300ul
#define V9X_NV34_ROP_SET            0x00002300ul
#define V9X_NV34_PATTERN_FORMAT     0x00004300ul
#define V9X_NV34_PATTERN_COLOR_0    0x00004310ul
#define V9X_NV34_CLIP_POINT         0x00006300ul
#define V9X_NV34_LINE_FORMAT        0x00008300ul
#define V9X_NV34_BLIT_POINT_SRC     0x0000a300ul
#define V9X_NV34_RECT_FORMAT        0x0000c300ul
#define V9X_NV34_RECT_COLOR         0x0000c3fcul
#define V9X_NV34_RECT_RECTS         0x0000c400ul
#define V9X_NV34_SUBCHANNELS        8ul
#define V9X_NV34_SUBCHANNEL_SHIFT   13u
#define V9X_NV34_BIND               0x00040000ul
#define V9X_NV34_COUNT_SHIFT        18u
#define V9X_NV34_ROP_COPY           0x000000ccul
#define V9X_NV34_CLIP_NONE          0x7fff7ffful

/* Coordinates and sizes are 16-bit fields; 7FFFh keeps them positive. */
#define V9X_NV34_COORD_MAX          0x7ffful
#define V9X_NV34_PITCH_MAX          0xfffful
#define V9X_NV34_ALIGN_MASK         0x3ful
#define V9X_NV34_PAGE_MASK          0x0ffful

/* The instance word for xf86-video-nv's PRAMIN index i: 10000h + 4i. */
#define V9X_NV34_PRAMIN_WORD(i)     (V9X_NV34_RAMHT_INSTANCE + (i) * 4ul)

unsigned long V9X_NV34_FAR v9x_nv34_header(unsigned long tag,
                                           unsigned long count)
{
    return (count << V9X_NV34_COUNT_SHIFT) | tag;
}

/*
 * The bring-up is the HAL's alone (eng_nv34.c); the 16-bit driver's GDI arm
 * only draws on the channel the HAL built, so its build of this file leaves
 * the bring-up and its tables out.
 */
#if !V9X_NV34_16BIT

static void v9x_nv34_step(struct v9x_nv34_setup *setup, unsigned long kind,
                          unsigned long offset, unsigned long value,
                          unsigned long mask)
{
    struct v9x_nv34_step *step;

    if (setup->step_count >= V9X_NV34_SETUP_MAX) {
        return;
    }
    step = &setup->steps[setup->step_count++];
    step->kind = kind;
    step->offset = offset;
    step->value = value;
    step->mask = mask;
}

static void v9x_nv34_write(struct v9x_nv34_setup *setup, unsigned long offset,
                           unsigned long value)
{
    v9x_nv34_step(setup, V9X_NV34_STEP_WRITE, offset, value, 0ul);
}

static void v9x_nv34_copy_reg(struct v9x_nv34_setup *setup,
                              unsigned long from, unsigned long to)
{
    v9x_nv34_step(setup, V9X_NV34_STEP_COPY, to, from, 0ul);
}

static void v9x_nv34_pramin(struct v9x_nv34_setup *setup, unsigned long index,
                            unsigned long value)
{
    v9x_nv34_step(setup, V9X_NV34_STEP_PRAMIN, V9X_NV34_PRAMIN_WORD(index),
                  value, 0ul);
}

static void v9x_nv34_open(struct v9x_nv34_setup *setup, unsigned long word)
{
    if (setup->opening_count < V9X_NV34_OPENING_MAX) {
        setup->opening[setup->opening_count++] = word;
    }
}

/* The objects xf86-video-nv writes at PRAMIN index 800h-827h (nv_hw.c
 * 1084-1129, the pre-NV40 branch, NV10 and later, WaitVSyncPossible):
 * index and value, with the three that name memory sizes filled in. */
struct v9x_nv34_word {
    unsigned long index;
    unsigned long value;
};

static const struct v9x_nv34_word v9x_nv34_objects[] = {
    { 0x800ul, 0x00003000ul },  /* DMA object over all of video memory */
    { 0x802ul, 0x00000002ul },  /* (801h, its limit, filled in below)  */
    { 0x803ul, 0x00000002ul },
    { 0x804ul, 0x01008062ul },  /* surfaces 2D, class 62h              */
    { 0x805ul, 0x00000000ul },
    { 0x806ul, 0x12001200ul },
    { 0x807ul, 0x00000000ul },
    { 0x808ul, 0x01008043ul },  /* ROP                                 */
    { 0x809ul, 0x00000000ul },
    { 0x80aul, 0x00000000ul },
    { 0x80bul, 0x00000000ul },
    { 0x80cul, 0x01008044ul },  /* pattern                             */
    { 0x80dul, 0x00000002ul },
    { 0x80eul, 0x00000000ul },
    { 0x80ful, 0x00000000ul },
    { 0x810ul, 0x01008019ul },  /* clip                                */
    { 0x811ul, 0x00000000ul },
    { 0x812ul, 0x00000000ul },
    { 0x813ul, 0x00000000ul },
    { 0x814ul, 0x0100a05cul },  /* line                                */
    { 0x815ul, 0x00000000ul },
    { 0x816ul, 0x00000000ul },
    { 0x817ul, 0x00000000ul },
    { 0x818ul, 0x0100809ful },  /* image blit, class 9Fh               */
    { 0x819ul, 0x00000000ul },
    { 0x81aul, 0x12001200ul },
    { 0x81bul, 0x00000000ul },
    { 0x81cul, 0x0100804aul },  /* GDI rectangle                       */
    { 0x81dul, 0x00000002ul },
    { 0x81eul, 0x00000000ul },
    { 0x81ful, 0x00000000ul },
    { 0x820ul, 0x01018077ul },  /* image from CPU                      */
    { 0x821ul, 0x00000000ul },
    { 0x822ul, 0x12001200ul },
    { 0x823ul, 0x00000000ul },
    { 0x824ul, 0x00003002ul },  /* the push buffer's DMA object        */
    { 0x825ul, 0x00007ffful },  /* (826h, its base, filled in below)   */
    { 0x827ul, 0x00000002ul }
};

/* PGRAPH, NV10 and later then NV_ARCH_30 (nv_hw.c 1166-1175, 1265-1271),
 * after the read-modify of 710h, which v9x_nv34_build_setup places. */
static const struct v9x_nv34_word v9x_nv34_pgraph_30[] = {
    { 0x400084ul, 0x40108700ul },
    { 0x400890ul, 0x00140000ul },
    { 0x40008cul, 0xf00e0431ul },
    { 0x400090ul, 0x00008000ul },
    { 0x400610ul, 0xf04b1f36ul },
    { 0x400b80ul, 0x1002d888ul },
    { 0x400b88ul, 0x62ff007ful }
};

/* PFIFO (nv_hw.c 1384-1419, pre-NV40 values): channel 0 in DMA mode on
 * the DMA object at instance 1209h; RAMHT at 10000h (search 128), RAMFC
 * 11000h, RAMRO 11200h. */
static const struct v9x_nv34_word v9x_nv34_pfifo[] = {
    { 0x002500ul, 0x00000000ul },
    { 0x002504ul, 0x00000001ul },
    { 0x003200ul, 0x00000000ul },
    { 0x003250ul, 0x00000000ul },
    { 0x003204ul, 0x00000100ul },
    { 0x003240ul, 0x00000000ul },
    { 0x003244ul, 0x00000000ul },
    { 0x00322cul, 0x00001209ul },
    { 0x003000ul, 0x00000000ul },
    { 0x003050ul, 0x00000000ul },
    { 0x002210ul, 0x03000100ul },
    { 0x002214ul, 0x00000110ul },
    { 0x002218ul, 0x00000112ul },
    { 0x00250cul, 0x0000fffful },
    { 0x003258ul, 0x0000fffful },
    { 0x002140ul, 0x00000000ul },
    { 0x002100ul, 0xfffffffful },
    { 0x003054ul, 0x00000001ul },
    { 0x003230ul, 0x00000000ul },
    { 0x003280ul, 0x00000000ul },
    { 0x003224ul, 0x000f0078ul },
    { 0x003220ul, 0x00000001ul },
    { 0x003200ul, 0x00000001ul },
    { 0x003250ul, 0x00000001ul },
    { 0x003254ul, 0x00000001ul },
    { 0x002500ul, 0x00000001ul }
};

#define V9X_NV34_COUNT(a) (sizeof(a) / sizeof((a)[0]))

v9x_status v9x_nv34_build_setup(unsigned long vram_bytes,
                                unsigned long push_offset,
                                struct v9x_nv34_setup *setup)
{
    unsigned long i;

    if (setup == 0 || vram_bytes == 0ul ||
        (push_offset & V9X_NV34_PAGE_MASK) != 0ul ||
        push_offset >= vram_bytes ||
        vram_bytes - push_offset < V9X_NV34_PUSH_BYTES) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    setup->step_count = 0ul;
    setup->opening_count = 0ul;

    /* 945-947: interrupts off; the toggle resets PFIFO and PGRAPH. */
    v9x_nv34_write(setup, 0x000140ul, 0x00000000ul);
    v9x_nv34_write(setup, V9X_NV34_PMC_ENABLE, 0xffff00fful);
    v9x_nv34_write(setup, V9X_NV34_PMC_ENABLE, 0xfffffffful);

    /* 961-964: the eight tile regions off, limit the whole memory. */
    for (i = 0ul; i < 8ul; ++i) {
        v9x_nv34_write(setup, 0x100240ul + i * 0x10ul, 0x00000000ul);
        v9x_nv34_write(setup, 0x100244ul + i * 0x10ul, vram_bytes - 1ul);
    }

    /* 1068-1083: RAMHT, handles 80000010h-17h on channel 0, objects at
     * instance 1201h-1208h. */
    for (i = 0ul; i < 8ul; ++i) {
        v9x_nv34_pramin(setup, i * 2ul, V9X_NV34_RAMHT_FIRST + i);
        v9x_nv34_pramin(setup, i * 2ul + 1ul, 0x80011201ul + i);
    }
    for (i = 0ul; i < V9X_NV34_COUNT(v9x_nv34_objects); ++i) {
        v9x_nv34_pramin(setup, v9x_nv34_objects[i].index,
                        v9x_nv34_objects[i].value);
    }
    v9x_nv34_pramin(setup, 0x801ul, vram_bytes - 1ul);
    v9x_nv34_pramin(setup, 0x826ul, push_offset | 0x00000002ul);

    /* 1166-1175. */
    v9x_nv34_write(setup, 0x400080ul, 0xfffffffful);
    v9x_nv34_write(setup, 0x400080ul, 0x00000000ul);
    v9x_nv34_write(setup, 0x400140ul, 0x00000000ul);
    v9x_nv34_write(setup, 0x400100ul, 0xfffffffful);
    v9x_nv34_write(setup, 0x400144ul, 0x10010100ul);
    v9x_nv34_write(setup, 0x400714ul, 0xfffffffful);
    v9x_nv34_write(setup, 0x400720ul, 0x00000001ul);
    v9x_nv34_step(setup, V9X_NV34_STEP_MODIFY, 0x400710ul, 0x0007ff00ul,
                  0x00020100ul);
    for (i = 0ul; i < V9X_NV34_COUNT(v9x_nv34_pgraph_30); ++i) {
        v9x_nv34_write(setup, v9x_nv34_pgraph_30[i].index,
                       v9x_nv34_pgraph_30[i].value);
    }

    /* 1301-1303: PGRAPH's two copies of the PFB tile registers. */
    for (i = 0ul; i < 32ul; ++i) {
        v9x_nv34_copy_reg(setup, 0x100240ul + i * 4ul, 0x400900ul + i * 4ul);
        v9x_nv34_copy_reg(setup, 0x100240ul + i * 4ul, 0x406900ul + i * 4ul);
    }

    /* 1362-1376: PFB_CONFIG into PGRAPH, directly and through the pipe
     * port; offsets and limits. */
    v9x_nv34_copy_reg(setup, 0x100200ul, 0x4009a4ul);
    v9x_nv34_copy_reg(setup, 0x100204ul, 0x4009a8ul);
    v9x_nv34_write(setup, 0x400750ul, 0x00ea0000ul);
    v9x_nv34_copy_reg(setup, 0x100200ul, 0x400754ul);
    v9x_nv34_write(setup, 0x400750ul, 0x00ea0004ul);
    v9x_nv34_copy_reg(setup, 0x100204ul, 0x400754ul);
    v9x_nv34_write(setup, 0x400820ul, 0x00000000ul);
    v9x_nv34_write(setup, 0x400824ul, 0x00000000ul);
    v9x_nv34_write(setup, 0x400864ul, vram_bytes - 1ul);
    v9x_nv34_write(setup, 0x400868ul, vram_bytes - 1ul);
    v9x_nv34_write(setup, 0x400b20ul, 0x00000000ul);
    v9x_nv34_write(setup, 0x400b04ul, 0xfffffffful);

    /* 1379-1382: clipping. */
    v9x_nv34_write(setup, 0x40053cul, 0x00000000ul);
    v9x_nv34_write(setup, 0x400540ul, 0x00000000ul);
    v9x_nv34_write(setup, 0x400544ul, 0x00007ffful);
    v9x_nv34_write(setup, 0x400548ul, 0x00007ffful);

    for (i = 0ul; i < V9X_NV34_COUNT(v9x_nv34_pfifo); ++i) {
        v9x_nv34_write(setup, v9x_nv34_pfifo[i].index,
                       v9x_nv34_pfifo[i].value);
    }

    /* nv_xaa.c NVResetGraphics: skips, binds, then the defaults a solid
     * fill and a copy rely on - a solid pattern, ROP CCh, clipping off.
     * The formats depend on the depth and go with each operation. */
    for (i = 0ul; i < V9X_NV34_PUSH_SKIPS; ++i) {
        v9x_nv34_open(setup, 0x00000000ul);
    }
    for (i = 0ul; i < V9X_NV34_SUBCHANNELS; ++i) {
        v9x_nv34_open(setup, V9X_NV34_BIND |
                             (i << V9X_NV34_SUBCHANNEL_SHIFT));
        v9x_nv34_open(setup, V9X_NV34_RAMHT_FIRST + i);
    }
    v9x_nv34_open(setup, v9x_nv34_header(V9X_NV34_PATTERN_COLOR_0, 4ul));
    v9x_nv34_open(setup, 0xfffffffful);
    v9x_nv34_open(setup, 0xfffffffful);
    v9x_nv34_open(setup, 0xfffffffful);
    v9x_nv34_open(setup, 0xfffffffful);
    v9x_nv34_open(setup, v9x_nv34_header(V9X_NV34_ROP_SET, 1ul));
    v9x_nv34_open(setup, V9X_NV34_ROP_COPY);
    v9x_nv34_open(setup, v9x_nv34_header(V9X_NV34_CLIP_POINT, 2ul));
    v9x_nv34_open(setup, 0x00000000ul);
    v9x_nv34_open(setup, V9X_NV34_CLIP_NONE);

    if (setup->step_count >= V9X_NV34_SETUP_MAX ||
        setup->opening_count >= V9X_NV34_OPENING_MAX) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    return V9X_STATUS_OK;
}

#endif /* !V9X_NV34_16BIT */

/*
 * 32 bpp: what each surface format does to the top byte, measured on
 * M-28DFMK (docs\decisions\2026-12-06-nv34-2d-engine-writes.md). Format 6
 * (X8R8G8B8, xf86-video-nv's) writes it as 00 in fills and copies alike,
 * which failed V9XBLTX's copies between surfaces with a top byte; format
 * 0Ah (A8R8G8B8) keeps it in copies and writes FF in fills. So copies use
 * 0Ah, and a fill uses 6 for a colour whose top byte is 00, 0Ah for FF,
 * and goes to the CPU otherwise.
 */
#define V9X_NV34_SURFACE_X8R8G8B8   0x06ul
#define V9X_NV34_SURFACE_A8R8G8B8   0x0aul
#define V9X_NV34_TOP_BYTE           0xff000000ul

/* Surface, pattern, rectangle and line formats for a depth (nv_xaa.c
 * NVResetGraphics, nv_dma.h): 8 bpp Y8, 16 bpp R5G6B5, 32 bpp X8R8G8B8 -
 * which the fill and copy builders below replace at 32 bpp. */
static int v9x_nv34_formats(unsigned long bytes_per_pixel,
                            unsigned long *surface, unsigned long *rect)
{
    if (bytes_per_pixel == 1ul) {
        *surface = 1ul;
        *rect = 3ul;
        return 1;
    }
    if (bytes_per_pixel == 2ul) {
        *surface = 4ul;
        *rect = 1ul;
        return 1;
    }
    if (bytes_per_pixel == 4ul) {
        *surface = 6ul;
        *rect = 3ul;
        return 1;
    }
    return 0;
}

static void v9x_nv34_put(struct v9x_nv34_op *op, unsigned long word)
{
    if (op->count < V9X_NV34_OP_MAX) {
        op->words[op->count++] = word;
    }
}

/*
 * a times b, b at most 7FFFh, by shifts of one and adds. The 16-bit
 * driver links these builders into NV34CODE, and a 32-bit multiply there
 * would call Open Watcom's __U4M helper in _TEXT, a near call that cannot
 * cross the segment (nv50_chan.h has the same rule).
 */
static unsigned long v9x_nv34_mul(unsigned long a, unsigned long b)
{
    unsigned long product = 0ul;

    while (b != 0ul) {
        if ((b & 1ul) != 0ul) {
            product += a;
        }
        a <<= 1;
        b >>= 1;
    }
    return product;
}

/* A surface and rectangle inside limit_bytes, at the engine's limits.
 * Returns the byte just past the rectangle's last pixel, or 0. */
static unsigned long v9x_nv34_rect_end(unsigned long limit_bytes,
                                       unsigned long offset,
                                       unsigned long pitch,
                                       unsigned long bytes_per_pixel,
                                       unsigned long left, unsigned long top,
                                       unsigned long width,
                                       unsigned long height)
{
    unsigned long last_row;
    unsigned long row_end;

    if (width == 0ul || height == 0ul ||
        (offset & V9X_NV34_ALIGN_MASK) != 0ul ||
        (pitch & V9X_NV34_ALIGN_MASK) != 0ul || pitch == 0ul ||
        pitch > V9X_NV34_PITCH_MAX ||
        left > V9X_NV34_COORD_MAX || top > V9X_NV34_COORD_MAX ||
        width > V9X_NV34_COORD_MAX || height > V9X_NV34_COORD_MAX ||
        left + width > V9X_NV34_COORD_MAX + 1ul ||
        top + height > V9X_NV34_COORD_MAX + 1ul ||
        v9x_nv34_mul(bytes_per_pixel, left + width) > pitch ||
        offset >= limit_bytes) {
        return 0ul;
    }
    last_row = top + height - 1ul;
    /* last_row < 8000h and pitch < 10000h, so the product fits. */
    row_end = v9x_nv34_mul(pitch, last_row) +
              v9x_nv34_mul(bytes_per_pixel, left + width);
    if (row_end > limit_bytes - offset) {
        return 0ul;
    }
    return offset + row_end;
}

v9x_status V9X_NV34_FAR v9x_nv34_build_fill(const struct v9x_nv34_fill *fill,
                               struct v9x_nv34_op *op)
{
    unsigned long surface;
    unsigned long rect;

    if (fill == 0 || op == 0 ||
        !v9x_nv34_formats(fill->bytes_per_pixel, &surface, &rect) ||
        v9x_nv34_rect_end(fill->limit_bytes, fill->target_offset,
                          fill->pitch_bytes, fill->bytes_per_pixel,
                          fill->left, fill->top, fill->width,
                          fill->height) == 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (fill->bytes_per_pixel == 4ul) {
        if ((fill->color & V9X_NV34_TOP_BYTE) == 0ul) {
            surface = V9X_NV34_SURFACE_X8R8G8B8;
        } else if ((fill->color & V9X_NV34_TOP_BYTE) == V9X_NV34_TOP_BYTE) {
            surface = V9X_NV34_SURFACE_A8R8G8B8;
        } else {
            return V9X_STATUS_UNSUPPORTED;
        }
    }
    op->count = 0ul;
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_SURFACE_FORMAT, 4ul));
    v9x_nv34_put(op, surface);
    v9x_nv34_put(op, fill->pitch_bytes | (fill->pitch_bytes << 16));
    v9x_nv34_put(op, fill->target_offset);
    v9x_nv34_put(op, fill->target_offset);
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_RECT_FORMAT, 1ul));
    v9x_nv34_put(op, rect);
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_RECT_COLOR, 1ul));
    v9x_nv34_put(op, fill->color);
    /* NVSubsequentSolidFillRect: x << 16 | y, w << 16 | h. */
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_RECT_RECTS, 2ul));
    v9x_nv34_put(op, (fill->left << 16) | fill->top);
    v9x_nv34_put(op, (fill->width << 16) | fill->height);
    return V9X_STATUS_OK;
}

v9x_status V9X_NV34_FAR v9x_nv34_build_copy(const struct v9x_nv34_copy *copy,
                               struct v9x_nv34_op *op)
{
    unsigned long surface;
    unsigned long rect;
    unsigned long source_start;
    unsigned long source_end;
    unsigned long destination_start;
    unsigned long destination_end;

    if (copy == 0 || op == 0 ||
        !v9x_nv34_formats(copy->bytes_per_pixel, &surface, &rect)) {
        return V9X_STATUS_UNSUPPORTED;
    }
    source_end = v9x_nv34_rect_end(copy->limit_bytes, copy->source_offset,
                                   copy->source_pitch_bytes,
                                   copy->bytes_per_pixel, copy->source_left,
                                   copy->source_top, copy->width,
                                   copy->height);
    destination_end = v9x_nv34_rect_end(
        copy->limit_bytes, copy->destination_offset,
        copy->destination_pitch_bytes, copy->bytes_per_pixel,
        copy->destination_left, copy->destination_top, copy->width,
        copy->height);
    if (source_end == 0ul || destination_end == 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    /*
     * Overlap within one surface (same offset, same pitch) is the engine's:
     * V9XN34WR /overlap measured six overlapping blits, one per direction,
     * exact at 8, 16 and 32 bpp. Overlapping byte spans between surfaces
     * that differ in offset or pitch were not measured and go to the CPU,
     * which may refuse rectangles that never share a pixel.
     */
    source_start = copy->source_offset +
                   v9x_nv34_mul(copy->source_pitch_bytes, copy->source_top) +
                   v9x_nv34_mul(copy->bytes_per_pixel, copy->source_left);
    destination_start = copy->destination_offset +
                        v9x_nv34_mul(copy->destination_pitch_bytes,
                                     copy->destination_top) +
                        v9x_nv34_mul(copy->bytes_per_pixel,
                                     copy->destination_left);
    if (source_start < destination_end && destination_start < source_end &&
        (copy->source_offset != copy->destination_offset ||
         copy->source_pitch_bytes != copy->destination_pitch_bytes)) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (copy->bytes_per_pixel == 4ul) {
        surface = V9X_NV34_SURFACE_A8R8G8B8;
    }
    op->count = 0ul;
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_SURFACE_FORMAT, 4ul));
    v9x_nv34_put(op, surface);
    v9x_nv34_put(op, copy->source_pitch_bytes |
                     (copy->destination_pitch_bytes << 16));
    v9x_nv34_put(op, copy->source_offset);
    v9x_nv34_put(op, copy->destination_offset);
    /* NVSubsequentScreenToScreenCopy: y << 16 | x. */
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_BLIT_POINT_SRC, 3ul));
    v9x_nv34_put(op, (copy->source_top << 16) | copy->source_left);
    v9x_nv34_put(op, (copy->destination_top << 16) | copy->destination_left);
    v9x_nv34_put(op, (copy->height << 16) | copy->width);
    return V9X_STATUS_OK;
}

/*
 * The GDI rectangle's expansion methods (xf86-video-nv nv_dma.h), and its
 * MONOCHROME_FORMAT: 1 CGA6, 2 LE (envytools rnndb NV4_GROBJ_1, which the
 * object's instance word 81Dh sets to 2).
 */
#define V9X_NV34_RECT_MONO_FORMAT   0x0000c304ul
#define V9X_NV34_MONO_CGA6          1ul
#define V9X_NV34_EXPAND_ONE_CLIP    0x0000c7ecul
#define V9X_NV34_EXPAND_ONE_DATA    0x0000c800ul
#define V9X_NV34_EXPAND_TWO_CLIP    0x0000cbe4ul
#define V9X_NV34_EXPAND_TWO_DATA    0x0000cc00ul

unsigned long V9X_NV34_FAR v9x_nv34_expand_data(unsigned long transparent,
                                                unsigned long count)
{
    return v9x_nv34_header(transparent != 0ul ? V9X_NV34_EXPAND_ONE_DATA
                                              : V9X_NV34_EXPAND_TWO_DATA,
                           count);
}

v9x_status V9X_NV34_FAR v9x_nv34_build_expand(
    const struct v9x_nv34_expand *expand, struct v9x_nv34_op *op)
{
    unsigned long surface;
    unsigned long rect;
    unsigned long width;
    unsigned long mask;
    unsigned long clip_0;
    unsigned long clip_1;

    if (expand == 0 || op == 0 ||
        !v9x_nv34_formats(expand->bytes_per_pixel, &surface, &rect) ||
        expand->row_dwords == 0ul || expand->height == 0ul ||
        expand->row_dwords > (V9X_NV34_COORD_MAX >> 5)) {
        return V9X_STATUS_UNSUPPORTED;
    }
    width = expand->row_dwords << 5;
    /* left is signed; the clip is not, and rect_end keeps it below 8000h,
     * so the comparisons below are in long. */
    if (expand->left < -(long)V9X_NV34_COORD_MAX ||
        expand->left + (long)width > (long)V9X_NV34_COORD_MAX + 1l ||
        expand->height > V9X_NV34_COORD_MAX ||
        expand->top + expand->height > V9X_NV34_COORD_MAX + 1ul ||
        expand->clip_left > V9X_NV34_COORD_MAX ||
        expand->clip_right > V9X_NV34_COORD_MAX + 1ul ||
        (long)expand->clip_left < expand->left ||
        expand->clip_top < expand->top ||
        (long)expand->clip_right > expand->left + (long)width ||
        expand->clip_bottom > expand->top + expand->height ||
        expand->clip_left >= expand->clip_right ||
        expand->clip_top >= expand->clip_bottom ||
        v9x_nv34_rect_end(expand->limit_bytes, expand->offset,
                          expand->pitch_bytes, expand->bytes_per_pixel,
                          expand->clip_left, expand->clip_top,
                          expand->clip_right - expand->clip_left,
                          expand->clip_bottom - expand->clip_top) == 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    /* The pixel alone; at 32 bpp X8R8G8B8, as the ROP builder. */
    mask = expand->bytes_per_pixel == 1ul ? 0x000000fful
         : expand->bytes_per_pixel == 2ul ? 0x0000fffful : 0x00fffffful;
    clip_0 = (expand->clip_top << 16) | expand->clip_left;
    clip_1 = (expand->clip_bottom << 16) | expand->clip_right;

    op->count = 0ul;
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_SURFACE_FORMAT, 4ul));
    v9x_nv34_put(op, surface);
    v9x_nv34_put(op, expand->pitch_bytes | (expand->pitch_bytes << 16));
    v9x_nv34_put(op, expand->offset);
    v9x_nv34_put(op, expand->offset);
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_RECT_FORMAT, 1ul));
    v9x_nv34_put(op, rect);
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_RECT_MONO_FORMAT, 1ul));
    v9x_nv34_put(op, V9X_NV34_MONO_CGA6);
    if (expand->transparent != 0ul) {
        v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_EXPAND_ONE_CLIP, 5ul));
        v9x_nv34_put(op, clip_0);
        v9x_nv34_put(op, clip_1);
        v9x_nv34_put(op, expand->foreground & mask);
        v9x_nv34_put(op, (expand->height << 16) | width);
    } else {
        v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_EXPAND_TWO_CLIP, 7ul));
        v9x_nv34_put(op, clip_0);
        v9x_nv34_put(op, clip_1);
        v9x_nv34_put(op, expand->background & mask);
        v9x_nv34_put(op, expand->foreground & mask);
        v9x_nv34_put(op, (expand->height << 16) | width);
        v9x_nv34_put(op, (expand->height << 16) | width);
    }
    v9x_nv34_put(op, (expand->top << 16) |
                     ((unsigned long)expand->left & 0x0000fffful));
    return V9X_STATUS_OK;
}

/*
 * The pattern object's methods (envytools graph/2d/pattern.rst, NV4_PATTERN
 * on subchannel 2): TYPE 2 selects the colour pattern, 64 cells in raster
 * order, loaded through the method array for the depth's format.
 */
#define V9X_NV34_PATTERN_TYPE       0x0000430cul
#define V9X_NV34_PATTERN_TYPE_COLOR 2ul
#define V9X_NV34_PATTERN_Y8         0x00004400ul
#define V9X_NV34_PATTERN_R5G6B5     0x00004500ul
#define V9X_NV34_PATTERN_X8R8G8B8   0x00004700ul
#define V9X_NV34_PATTERN_CELLS      64ul
#define V9X_NV34_RGB_MASK           0x00fffffful

/* The ternary ROP index is 4P + 2S + D, so the high nibble is P set and
 * bits 2, 3, 6 and 7 are S set. */
static int v9x_nv34_rop_reads_pattern(unsigned long rop)
{
    return (((rop >> 4) ^ rop) & 0x0ful) != 0ul;
}

static int v9x_nv34_rop_reads_source(unsigned long rop)
{
    return (((rop >> 2) ^ rop) & 0x33ul) != 0ul;
}

/*
 * A ROP that reads no source, rewritten so the source takes the pattern's
 * place: bit 4p + 2s + d of the result is bit 4s + d of rop. PATCOPY
 * becomes SRCCOPY, PATINVERT SRCINVERT. Shifts by a variable amount are
 * on 16-bit values here and below: on a 32-bit one the 16-bit compiler may
 * call a helper in _TEXT, which NV34CODE cannot reach (as for the multiply
 * above).
 */
static unsigned long v9x_nv34_rop_pattern_as_source(unsigned long rop)
{
    unsigned int code = (unsigned int)rop;
    unsigned int result = 0u;
    unsigned int index;

    for (index = 0u; index < 8u; ++index) {
        if (((code >> ((((index >> 1) & 1u) << 2) | (index & 1u))) & 1u) !=
                0u) {
            result |= 1u << index;
        }
    }
    return (unsigned long)result;
}

/* One pattern cell's pixel, for the solid and mono kinds. */
static unsigned long v9x_nv34_pattern_cell(const struct v9x_nv34_rop *rop,
                                           unsigned int cell)
{
    unsigned int row;

    if (rop->pattern_kind == V9X_NV34_PATTERN_SOLID) {
        return rop->pattern_one;
    }
    row = (unsigned int)rop->pattern[(cell >> 3) << 2];
    return ((row >> (7u - (cell & 7u))) & 1u) != 0u ? rop->pattern_one
                                                    : rop->pattern_zero;
}

/* The 8x8 colour pattern: TYPE, then 16, 32 or 64 words of cells packed
 * as the depth packs pixels, low cell in the low bits. */
static void v9x_nv34_put_pattern(const struct v9x_nv34_rop *rop,
                                 unsigned int bpp_shift,
                                 struct v9x_nv34_op *op)
{
    unsigned int cells_per_word = 4u >> bpp_shift;
    unsigned int words = (unsigned int)V9X_NV34_PATTERN_CELLS >>
                         (2u - bpp_shift);
    unsigned long method = bpp_shift == 0u ? V9X_NV34_PATTERN_Y8
                         : bpp_shift == 1u ? V9X_NV34_PATTERN_R5G6B5
                                           : V9X_NV34_PATTERN_X8R8G8B8;
    unsigned long mask = bpp_shift == 0u ? 0x000000fful
                       : bpp_shift == 1u ? 0x0000fffful
                                         : V9X_NV34_RGB_MASK;
    unsigned int word;
    unsigned int index;

    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_PATTERN_TYPE, 1ul));
    v9x_nv34_put(op, V9X_NV34_PATTERN_TYPE_COLOR);
    v9x_nv34_put(op, v9x_nv34_header(method, (unsigned long)words));
    for (word = 0u; word < words; ++word) {
        unsigned long value = 0ul;

        if (rop->pattern_kind == V9X_NV34_PATTERN_COLOR) {
            const unsigned char *bytes = rop->pattern + (word << 2);

            value = (unsigned long)bytes[0] |
                    ((unsigned long)bytes[1] << 8) |
                    ((unsigned long)bytes[2] << 16) |
                    ((unsigned long)bytes[3] << 24);
            if (bpp_shift == 2u) {
                value &= V9X_NV34_RGB_MASK;
            }
        } else {
            /* Highest cell first, so each shift is by a constant. */
            for (index = cells_per_word; index-- > 0u;) {
                if (bpp_shift == 0u) {
                    value <<= 8;
                } else if (bpp_shift == 1u) {
                    value <<= 16;
                }
                value |= v9x_nv34_pattern_cell(
                             rop, (word << (2u - bpp_shift)) + index) &
                         mask;
            }
        }
        v9x_nv34_put(op, value);
    }
}

v9x_status V9X_NV34_FAR v9x_nv34_build_rop(const struct v9x_nv34_rop *rop,
                                           struct v9x_nv34_op *op)
{
    unsigned long surface;
    unsigned long rect;
    unsigned int bpp_shift;
    unsigned long code;
    unsigned long color = 0ul;
    int pattern = 0;

    if (rop == 0 || op == 0 || rop->rop > 0xfful ||
        !v9x_nv34_formats(rop->bytes_per_pixel, &surface, &rect) ||
        v9x_nv34_rect_end(rop->limit_bytes, rop->offset, rop->pitch_bytes,
                          rop->bytes_per_pixel, rop->left, rop->top,
                          rop->width, rop->height) == 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    bpp_shift = rop->bytes_per_pixel == 1ul ? 0u
              : rop->bytes_per_pixel == 2ul ? 1u : 2u;
    code = rop->rop;
    if (rop->copy != 0ul) {
        /* The source is the same surface, where overlap is the engine's
         * (V9XN34WR /overlap, for SRCCOPY). */
        if (!v9x_nv34_rop_reads_source(code) ||
            v9x_nv34_rect_end(rop->limit_bytes, rop->offset,
                              rop->pitch_bytes, rop->bytes_per_pixel,
                              rop->source_left, rop->source_top,
                              rop->width, rop->height) == 0ul) {
            return V9X_STATUS_UNSUPPORTED;
        }
    } else if (v9x_nv34_rop_reads_source(code)) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (v9x_nv34_rop_reads_pattern(code)) {
        if (rop->pattern_kind == V9X_NV34_PATTERN_SOLID &&
            rop->copy == 0ul) {
            code = v9x_nv34_rop_pattern_as_source(code);
            color = rop->pattern_one;
        } else if (rop->pattern_kind == V9X_NV34_PATTERN_SOLID ||
                   ((rop->pattern_kind == V9X_NV34_PATTERN_COLOR ||
                     rop->pattern_kind == V9X_NV34_PATTERN_MONO) &&
                    rop->pattern != 0)) {
            pattern = 1;
        } else {
            return V9X_STATUS_UNSUPPORTED;
        }
    }
    /* The pixel alone (a brush replicates it across the dword). 32 bpp:
     * X8R8G8B8, whose top byte the engine writes as 00 (measured for fills
     * and copies); GDI's screen never shows it. */
    color &= bpp_shift == 0u ? 0x000000fful
           : bpp_shift == 1u ? 0x0000fffful : V9X_NV34_RGB_MASK;

    op->count = 0ul;
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_SURFACE_FORMAT, 4ul));
    v9x_nv34_put(op, surface);
    v9x_nv34_put(op, rop->pitch_bytes | (rop->pitch_bytes << 16));
    v9x_nv34_put(op, rop->offset);
    v9x_nv34_put(op, rop->offset);
    if (pattern) {
        v9x_nv34_put_pattern(rop, bpp_shift, op);
    }
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_ROP_SET, 1ul));
    v9x_nv34_put(op, code);
    if (rop->copy != 0ul) {
        v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_BLIT_POINT_SRC, 3ul));
        v9x_nv34_put(op, (rop->source_top << 16) | rop->source_left);
        v9x_nv34_put(op, (rop->top << 16) | rop->left);
        v9x_nv34_put(op, (rop->height << 16) | rop->width);
    } else {
        v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_RECT_FORMAT, 1ul));
        v9x_nv34_put(op, rect);
        v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_RECT_COLOR, 1ul));
        v9x_nv34_put(op, color);
        v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_RECT_RECTS, 2ul));
        v9x_nv34_put(op, (rop->left << 16) | rop->top);
        v9x_nv34_put(op, (rop->width << 16) | rop->height);
    }
    v9x_nv34_put(op, v9x_nv34_header(V9X_NV34_ROP_SET, 1ul));
    v9x_nv34_put(op, V9X_NV34_ROP_COPY);
    return V9X_STATUS_OK;
}
