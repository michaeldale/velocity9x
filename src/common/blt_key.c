/*
 * Source colour-keyed copies (blt_key.h).
 *
 * The HAL calls this for DDBLT_KEYSRC and DDBLT_KEYSRCOVERRIDE through the
 * mapped aperture or the screen shadow. It is plain arithmetic on two
 * buffers so the host tests can pin it, including the overlapping case a
 * sprite scrolled within one surface makes.
 */
#include "velocity9x/blt_key.h"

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

static void v9x_blt_key_row(v9x_u8 *destination, const v9x_u8 *source,
                            v9x_u32 width, v9x_u32 bytes, v9x_u32 key)
{
    v9x_u32 index;
    v9x_u32 k;

    /*
     * Right to left when the destination lies after the source in the same
     * buffer, so each source pixel is read before the copy overwrites it.
     * Unrelated buffers compare in whatever order; either walk is correct.
     */
    if (destination > source) {
        for (index = width; index-- != 0ul;) {
            const v9x_u8 *from = source + index * bytes;

            if (v9x_blt_key_read(from, bytes) != key) {
                for (k = 0ul; k < bytes; ++k) {
                    destination[index * bytes + k] = from[k];
                }
            }
        }
        return;
    }
    for (index = 0ul; index < width; ++index) {
        const v9x_u8 *from = source + index * bytes;

        if (v9x_blt_key_read(from, bytes) != key) {
            for (k = 0ul; k < bytes; ++k) {
                destination[index * bytes + k] = from[k];
            }
        }
    }
}

void v9x_blt_key_copy(v9x_u8 *destination, v9x_s32 destination_pitch,
                      const v9x_u8 *source, v9x_s32 source_pitch,
                      v9x_u32 width, v9x_u32 height,
                      v9x_u32 bytes_per_pixel, v9x_u32 key)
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
                            width, bytes_per_pixel, key);
        }
        return;
    }
    for (row = 0ul; row < height; ++row) {
        v9x_blt_key_row(destination + (v9x_s32)row * destination_pitch,
                        source + (v9x_s32)row * source_pitch,
                        width, bytes_per_pixel, key);
    }
}
