/*
 * The twelve files NVIDIA signed for GA102 (GeForce RTX 3080), which 3D
 * needs and we do not ship: their licence lets the owner of a card use
 * them, not us pass them on for Windows 98. This names each one and holds
 * its size and SHA-256, none of its content. Decision 1, option A, of
 * docs\plans\nvidia-ga102-3d.md.
 *
 * The files are linux-firmware's nvidia/ga102 as fetched on 2026-12-27,
 * the set the graphics processors ran with on the card. Pure arithmetic,
 * no I/O.
 */
#ifndef VELOCITY9X_GA102_FILES_H
#define VELOCITY9X_GA102_FILES_H

#include "velocity9x/types.h"

#define V9X_GA102_FILE_COUNT         12ul
/* The largest of them, for a caller's buffer. */
#define V9X_GA102_FILE_MAX_BYTES     146088ul

struct v9x_ga102_file {
    /* The directory under nvidia/ga102 it comes from. */
    const char *folder;
    /* Its name there; no two are the same, so one folder holds them all. */
    const char *name;
    v9x_u32 bytes;
    v9x_u32 sha256[8];
};

/* SHA-256 over data given in pieces (FIPS 180-4). */
struct v9x_ga102_sha256 {
    v9x_u32 state[8];
    v9x_u32 bytes;
    v9x_u8 block[64];
};

/* File index, 0 to 11, or 0 past the end. */
const struct v9x_ga102_file *v9x_ga102_file(v9x_u32 index);

void v9x_ga102_sha256_init(struct v9x_ga102_sha256 *sha);
void v9x_ga102_sha256_add(struct v9x_ga102_sha256 *sha, const v9x_u8 *data,
                          v9x_u32 bytes);
void v9x_ga102_sha256_end(struct v9x_ga102_sha256 *sha, v9x_u32 digest[8]);

#define V9X_GA102_FILE_GOOD          0u
#define V9X_GA102_FILE_WRONG_SIZE    1u
#define V9X_GA102_FILE_WRONG_CONTENT 2u

/* Whether data is the file. */
v9x_u16 v9x_ga102_file_check(const struct v9x_ga102_file *file,
                             const v9x_u8 *data, v9x_u32 bytes);

#endif
