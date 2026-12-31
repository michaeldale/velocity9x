/*
 * Source colour-keyed copies (blt_key.h).
 *
 * The HAL calls this for DDBLT_KEYSRC and DDBLT_KEYSRCOVERRIDE through the
 * mapped aperture or the screen shadow. It is plain arithmetic on two
 * buffers so the host tests can pin it, including the overlapping case a
 * sprite scrolled within one surface makes.
 */
#include "velocity9x/blt_key.h"

/*
 * How much of a row is read at once. A whole number of pixels at every depth
 * (1 to 4 bytes), and small enough for the caller's stack.
 */
#define V9X_BLT_KEY_CHUNK_BYTES 240ul
/*
 * The chunk with the rest of its first and last 16-byte block around it, and
 * room to start on a 16-byte boundary: the stack only promises four.
 */
#define V9X_BLT_KEY_CHUNK_WORDS ((V9X_BLT_KEY_CHUNK_BYTES >> 2) + 4ul + 3ul)

/*
 * Read `bytes` of a row into `chunk`, by the reader's blocks or by whole
 * aligned DWORDs, and return where the row's first byte landed.
 *
 * The source is usually a sprite in video memory, which the CPU reads
 * uncached: each load is a trip across the bus whatever its size. Comparing
 * and copying straight from there a byte at a time cost up to four loads a
 * 16-bit pixel, and 97.7% of Moorfrosch XXL's time
 * (docs\issues\2026-12-29-keyed-blits-read-video-memory-by-the-byte.md).
 * One DWORD is two such pixels, and nothing is read twice. The bytes read
 * beyond the row share a DWORD or a block with it, so they are in the same
 * page.
 */
static const v9x_u8 *v9x_blt_key_fetch(v9x_u32 *chunk, const v9x_u8 *source,
                                       v9x_u32 bytes,
                                       v9x_blt_key_reader reader)
{
    v9x_u32 lead;
    const v9x_u32 *from;
    v9x_u32 words;
    v9x_u32 index;

    if (reader != 0) {
        v9x_u8 *to = (v9x_u8 *)(((v9x_u32)chunk + 15ul) & ~15ul);

        lead = (v9x_u32)source & 15ul;
        reader(to, source - lead, (lead + bytes + 15ul) >> 4);
        return to + lead;
    }
    lead = (v9x_u32)source & 3ul;
    from = (const v9x_u32 *)(source - lead);
    words = (lead + bytes + 3ul) >> 2;
    for (index = 0ul; index < words; ++index) {
        chunk[index] = from[index];
    }
    return (const v9x_u8 *)chunk + lead;
}

/* One pixel of 1 to 4 bytes, little-endian, as a DWORD. */
static v9x_u32 v9x_blt_key_read(const v9x_u8 *pixel, v9x_u32 bytes)
{
    v9x_u32 value = pixel[0];

    if (bytes > 1ul) {
        value |= (v9x_u32)pixel[1] << 8;
    }
    if (bytes > 2ul) {
        value |= (v9x_u32)pixel[2] << 16;
    }
    if (bytes > 3ul) {
        value |= (v9x_u32)pixel[3] << 24;
    }
    return value;
}

/* The pixel back out, in one store where the depth has one. */
static void v9x_blt_key_write(v9x_u8 *pixel, v9x_u32 value, v9x_u32 bytes)
{
    if (bytes == 2ul) {
        *(v9x_u16 *)pixel = (v9x_u16)value;
    } else if (bytes == 4ul) {
        *(v9x_u32 *)pixel = value;
    } else {
        pixel[0] = (v9x_u8)value;
        if (bytes == 3ul) {
            pixel[1] = (v9x_u8)(value >> 8);
            pixel[2] = (v9x_u8)(value >> 16);
        }
    }
}

static void v9x_blt_key_row(v9x_u8 *destination, const v9x_u8 *source,
                            v9x_u32 width, v9x_u32 bytes, v9x_u32 key,
                            v9x_blt_key_reader reader)
{
    v9x_u32 chunk[V9X_BLT_KEY_CHUNK_WORDS];
    v9x_u32 chunk_pixels = V9X_BLT_KEY_CHUNK_BYTES / bytes;
    v9x_u32 done = 0ul;

    /*
     * The last chunk first when the destination lies after the source in the
     * same buffer, so each source pixel is read before the copy overwrites
     * it. Within a chunk the order is free: it is all read before any of it
     * is written. Unrelated buffers compare in whatever order; either walk
     * is correct.
     */
    while (done < width) {
        v9x_u32 count = width - done;
        v9x_u32 first;
        v9x_u32 index;
        const v9x_u8 *from;

        if (count > chunk_pixels) {
            count = chunk_pixels;
        }
        first = destination > source ? width - done - count : done;
        from = v9x_blt_key_fetch(chunk, source + first * bytes,
                                 count * bytes, reader);
        for (index = 0ul; index < count; ++index) {
            v9x_u32 value = v9x_blt_key_read(from + index * bytes, bytes);

            if (value != key) {
                v9x_blt_key_write(destination + (first + index) * bytes,
                                  value, bytes);
            }
        }
        done += count;
    }
}

/* `bytes` from the chunk, by DWORDs once the destination is on a boundary. */
static void v9x_blt_row_store(v9x_u8 *destination, const v9x_u8 *from,
                              v9x_u32 bytes)
{
    while (bytes != 0ul && ((v9x_u32)destination & 3ul) != 0ul) {
        *destination++ = *from++;
        --bytes;
    }
    while (bytes >= 4ul) {
        /* `from` need not be aligned: it is the chunk, in cached memory. */
        *(v9x_u32 *)destination = *(const v9x_u32 *)from;
        destination += 4;
        from += 4;
        bytes -= 4ul;
    }
    while (bytes != 0ul) {
        *destination++ = *from++;
        --bytes;
    }
}

void v9x_blt_row_copy(v9x_u8 *destination, const v9x_u8 *source,
                      v9x_u32 bytes, v9x_blt_key_reader reader)
{
    v9x_u32 chunk[V9X_BLT_KEY_CHUNK_WORDS];
    v9x_u32 done = 0ul;

    if (destination == source) {
        return;
    }
    /* The chunks in the order v9x_blt_key_row takes them, for its reason. */
    while (done < bytes) {
        v9x_u32 count = bytes - done;
        v9x_u32 first;

        if (count > V9X_BLT_KEY_CHUNK_BYTES) {
            count = V9X_BLT_KEY_CHUNK_BYTES;
        }
        first = destination > source ? bytes - done - count : done;
        v9x_blt_row_store(destination + first,
                          v9x_blt_key_fetch(chunk, source + first, count,
                                            reader),
                          count);
        done += count;
    }
}

void v9x_blt_key_copy(v9x_u8 *destination, v9x_s32 destination_pitch,
                      const v9x_u8 *source, v9x_s32 source_pitch,
                      v9x_u32 width, v9x_u32 height,
                      v9x_u32 bytes_per_pixel, v9x_u32 key,
                      v9x_blt_key_reader reader)
{
    v9x_u32 row;

    if (width == 0ul || height == 0ul || bytes_per_pixel == 0ul ||
        bytes_per_pixel > 4ul) {
        return;
    }
    /* The key as the depth sees it: DirectDraw passes a whole DWORD, and
     * bits the pixel does not have must not stop a match. */
    if (bytes_per_pixel < 4ul) {
        key &= (1ul << (bytes_per_pixel * 8ul)) - 1ul;
    }
    /* Bottom row first when the destination lies below the source in the
     * same buffer, for the same reason the row runs right to left. */
    if (destination > source) {
        for (row = height; row-- != 0ul;) {
            v9x_blt_key_row(destination + (v9x_s32)row * destination_pitch,
                            source + (v9x_s32)row * source_pitch,
                            width, bytes_per_pixel, key, reader);
        }
        return;
    }
    for (row = 0ul; row < height; ++row) {
        v9x_blt_key_row(destination + (v9x_s32)row * destination_pitch,
                        source + (v9x_s32)row * source_pitch,
                        width, bytes_per_pixel, key, reader);
    }
}
