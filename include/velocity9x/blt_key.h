/*
 * Source colour-keyed copies: the pixel loop behind DDBLT_KEYSRC and
 * DDBLT_KEYSRCOVERRIDE.
 *
 * The driver advertises DDCAPS_COLORKEY and DDCKEYCAPS_SRCBLT (DDRAW.H:1714,
 * 2366) because DirectDraw otherwise refuses any video-memory surface that
 * carries a source colour key (DDERR_NOCOLORKEYHW), and the runtime's
 * video-memory copy of a keyed DirectX 6 managed texture then fails without
 * a word: Croc drew every surface untextured on every family
 * (docs\issues\2026-11-29-colour-keyed-managed-textures-never-upload.md).
 * Claiming the cap hands keyed blits to the Blt callback, and with
 * DDCAPS_BLT advertised a blit the callback declines is DDERR_UNSUPPORTED,
 * not emulated - so the callback must do them. No engine is asked to key;
 * this is the CPU path every family shares.
 *
 * A source pixel equal to the key, compared at the surface's depth, is not
 * written. Only the low key value is used: DDCKEYCAPS_SRCBLTCLRSPACE is not
 * claimed, so DirectDraw does not pass a key range here.
 */
#ifndef VELOCITY9X_BLT_KEY_H
#define VELOCITY9X_BLT_KEY_H

#include "velocity9x/types.h"

typedef void (*v9x_blt_key_reader)(v9x_u8 *to, const v9x_u8 *from,
                                   v9x_u32 blocks);

/*
 * Copy width x height pixels of bytes_per_pixel (1 to 4) from source to
 * destination, skipping source pixels equal to key. Pitches are in bytes.
 * Source and destination may overlap inside one buffer: rows and pixels
 * are walked in the order that reads each source pixel before it is
 * overwritten, as a plain overlapping copy is.
 *
 * reader copies the source out of video memory before it is compared:
 * `blocks` of 16 bytes, both ends on a 16-byte boundary. 0 reads by aligned
 * DWORDs, which every CPU can do. Either may read a few bytes beside the
 * rectangle, never past the 16-byte block they share with it.
 */
void v9x_blt_key_copy(v9x_u8 *destination, v9x_s32 destination_pitch,
                      const v9x_u8 *source, v9x_s32 source_pitch,
                      v9x_u32 width, v9x_u32 height,
                      v9x_u32 bytes_per_pixel, v9x_u32 key,
                      v9x_blt_key_reader reader);

/*
 * Copy one row of `bytes`, whatever the two ends' alignment, reading the
 * source as v9x_blt_key_copy does. The two may overlap: the row lands as the
 * source stood before the copy. Here because it is the same read.
 */
void v9x_blt_row_copy(v9x_u8 *destination, const v9x_u8 *source,
                      v9x_u32 bytes, v9x_blt_key_reader reader);

#endif
