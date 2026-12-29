/*
 * 16 bpp modes on a card whose BIOS has none: the pure half
 * (velocity9x\convert16.h). Compiled into the vbe and nvidia families'
 * 16-bit drivers, in LEAFCODE, and into the 32-bit HAL. Nothing here calls outside this file, so
 * no 32-bit multiply or divide in the part the 16-bit driver compiles
 * (velocity9x\leaf16.h).
 */
#include "velocity9x/convert16.h"

/* Blue lowest, then green, then red, a byte each: the one layout the
 * conversion writes. */
static v9x_u16 v9x_convert_can_show(const V9X_HW16_MODE *row,
                                    const struct v9x_mode_masks *masks,
                                    v9x_u8 publication)
{
    return row->bits_per_pixel == 32u &&
           (publication & V9X_MODE_PUB_PUBLISHED) != 0u &&
           masks->red == 0x00ff0000ul && masks->green == 0x0000ff00ul &&
           masks->blue == 0x000000fful
               ? V9X_TRUE : V9X_FALSE;
}

/* The slot of the 16 bpp row of this size, or `count`. */
static v9x_u16 v9x_convert_find_16(const V9X_HW16_MODE *table, v9x_u16 count,
                                   v9x_u16 width, v9x_u16 height)
{
    v9x_u16 index;

    for (index = 0u; index < count; ++index) {
        if (table[index].bits_per_pixel == 16u &&
            table[index].width == width && table[index].height == height) {
            return index;
        }
    }
    return count;
}

v9x_u16 V9X_LEAF_FAR v9x_convert_add_rows(
    V9X_HW16_MODE *table, struct v9x_mode_masks *masks,
    v9x_u8 *publication, v9x_u16 count, v9x_u16 capacity,
    v9x_u16 scan_trusted, v9x_u16 ignore_native)
{
    v9x_u16 total = count;
    v9x_u16 usable = 0u;
    v9x_u16 native = 0u;
    v9x_u16 index;

    /* A scan that may have missed a mode cannot say there is none. */
    if (scan_trusted != V9X_TRUE && ignore_native == V9X_FALSE) {
        return count;
    }

    for (index = 0u; index < count; ++index) {
        if (v9x_convert_can_show(&table[index], &masks[index],
                                 publication[index]) != V9X_FALSE) {
            ++usable;
        }
        if (table[index].bits_per_pixel == 16u &&
            (publication[index] & V9X_MODE_PUB_PUBLISHED) != 0u) {
            ++native;
        }
    }
    if (usable == 0u || (native != 0u && ignore_native == V9X_FALSE)) {
        return count;
    }

    for (index = 0u; index < count; ++index) {
        if (table[index].bits_per_pixel == 16u) {
            publication[index] = V9X_MODE_PUB_HIDE_SCAN;
        }
    }

    for (index = 0u; index < count; ++index) {
        v9x_u16 slot;

        if (v9x_convert_can_show(&table[index], &masks[index],
                                 publication[index]) == V9X_FALSE) {
            continue;
        }
        slot = v9x_convert_find_16(table, total, table[index].width,
                                   table[index].height);
        if (slot == total) {
            if (total >= capacity) {
                continue;
            }
            ++total;
        }
        table[slot] = table[index];
        table[slot].bits_per_pixel = 16u;
        /* Packed, in whole dwords: nothing scans this memory out, so the
         * BIOS's padded stride has no say in it. */
        table[slot].pitch = (v9x_u16)((table[index].width * 2u + 3u) & ~3u);
        masks[slot].red = 0x0000f800ul;
        masks[slot].green = 0x000007e0ul;
        masks[slot].blue = 0x0000001ful;
        publication[slot] =
            (v9x_u8)(V9X_MODE_PUB_PUBLISHED | V9X_MODE_PUB_CONVERT);
    }
    return total;
}

v9x_u16 V9X_LEAF_FAR v9x_convert_screen_row(
    const V9X_HW16_MODE *table, const v9x_u8 *publication, v9x_u16 count,
    v9x_u16 index)
{
    v9x_u16 screen;

    if (index >= count || (publication[index] & V9X_MODE_PUB_CONVERT) == 0u) {
        return count;
    }
    for (screen = 0u; screen < count; ++screen) {
        if (table[screen].bits_per_pixel == 32u &&
            table[screen].vbe_mode == table[index].vbe_mode &&
            table[screen].width == table[index].width &&
            table[screen].height == table[index].height) {
            return screen;
        }
    }
    return count;
}

v9x_u32 V9X_LEAF_FAR v9x_convert_block_limit(v9x_u32 ram_bytes,
                                             v9x_u32 most)
{
    v9x_u32 bytes = (ram_bytes >> 2) & 0xfffff000ul;

    if (ram_bytes == 0ul) {
        return V9X_CONVERT_BLOCK_UNKNOWN_RAM;
    }
    return bytes < most ? bytes : most;
}

v9x_u16 V9X_LEAF_FAR v9x_convert_room_to_flip(v9x_u32 visible_bytes,
                                              v9x_u32 block_bytes)
{
    /* Halved rather than doubled, so that no size can wrap. */
    return visible_bytes != 0ul && visible_bytes <= (block_bytes >> 1)
               ? V9X_TRUE : V9X_FALSE;
}

v9x_u16 V9X_LEAF_FAR v9x_convert_in_first_mode(v9x_u32 ram_bytes)
{
    return ram_bytes >= V9X_CONVERT_FIRST_MODE_RAM ? V9X_TRUE : V9X_FALSE;
}

v9x_u32 V9X_LEAF_FAR v9x_convert_block_bytes(v9x_u32 visible_bytes,
                                             v9x_u32 limit, v9x_u16 attempt)
{
    v9x_u32 bytes = limit;

    if (visible_bytes == 0ul) {
        return 0ul;
    }
    while (attempt != 0u && bytes > visible_bytes) {
        bytes >>= 1;
        --attempt;
    }
    if (bytes > visible_bytes) {
        return bytes;
    }
    return attempt == 0u ? visible_bytes : 0ul;
}

v9x_u16 V9X_LEAF_FAR v9x_convert_gdi_shows(v9x_u32 hold, v9x_u32 front,
                                           v9x_u16 redirect_page)
{
    return hold == 0ul || front == 0ul || redirect_page != 0u
               ? V9X_TRUE : V9X_FALSE;
}

#if !(defined(__WATCOMC__) && defined(_M_I86))
v9x_u32 v9x_convert_565(v9x_u16 pixel)
{
    v9x_u32 value = pixel;

    value = ((value & 0xf800ul) << 8) | ((value & 0x07e0ul) << 5) |
            ((value & 0x001ful) << 3);
    /* Red's and blue's top three bits repeat below them, green's top two. */
    return value | ((value >> 5) & 0x00070007ul) |
           ((value >> 6) & 0x00000300ul);
}

v9x_u16 v9x_convert_rect_span(const struct v9x_convert_page *page,
                              v9x_u32 surface_offset, long left, long top,
                              long right, long bottom,
                              struct v9x_convert_span *span)
{
    v9x_u32 column;
    v9x_u32 row;
    v9x_u32 inside;

    if (left < 0l) {
        left = 0l;
    }
    if (top < 0l) {
        top = 0l;
    }
    if (surface_offset < page->front || page->pitch == 0ul ||
        page->bytes == 0ul ||
        right <= left || bottom <= top) {
        return V9X_FALSE;
    }

    /* Where the surface starts on the page, then where the rectangle does. */
    inside = surface_offset - page->front;
    column = (inside % page->pitch) / page->bytes + (v9x_u32)left;
    row = inside / page->pitch + (v9x_u32)top;
    if (column >= page->width || row >= page->height) {
        return V9X_FALSE;
    }

    span->width = (v9x_u32)(right - left);
    if (span->width > page->width - column) {
        span->width = page->width - column;
    }
    span->rows = (v9x_u32)(bottom - top);
    if (span->rows > page->height - row) {
        span->rows = page->height - row;
    }
    span->source = page->front + row * page->pitch + column * page->bytes;
    span->screen = row * page->screen_pitch + column * page->screen_bytes;
    return V9X_TRUE;
}

/* One row of the same depth on both sides, in order and in dwords: the
 * screen is write-combined, and a byte at a time would fill it slower. */
static void v9x_convert_row_same(const v9x_u8 *source, v9x_u8 *screen,
                                 v9x_u32 bytes)
{
    const v9x_u32 *from = (const v9x_u32 *)source;
    v9x_u32 *to = (v9x_u32 *)screen;

    while (bytes >= 4ul) {
        *to++ = *from++;
        bytes -= 4ul;
    }
    source = (const v9x_u8 *)from;
    screen = (v9x_u8 *)to;
    while (bytes != 0ul) {
        *screen++ = *source++;
        --bytes;
    }
}

void v9x_convert_copy(const v9x_u8 *source, v9x_u8 *screen,
                      const struct v9x_convert_page *page,
                      const struct v9x_convert_span *span)
{
    v9x_u32 row;

    source += span->source;
    screen += span->screen;
    for (row = 0ul; row < span->rows; ++row) {
        const v9x_u16 *from = (const v9x_u16 *)source;
        v9x_u32 *to = (v9x_u32 *)screen;
        v9x_u32 left = span->width;

        if (page->bytes == page->screen_bytes) {
            v9x_convert_row_same(source, screen, left * page->bytes);
            left = 0ul;
        }
        /* Written in order and never read: the screen is write-combined. */
        while (left != 0ul) {
            *to++ = v9x_convert_565(*from++);
            --left;
        }
        source += page->pitch;
        screen += page->screen_pitch;
    }
}
#endif
