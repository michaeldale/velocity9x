/*
 * The image the RTX 3080's secure loader checks and copies into protected
 * memory: a table, and for each of three processors a header, its program
 * and its start-up data. Pure arithmetic on files already in memory, so it
 * can be checked on any machine. See ga102_wpr_image.c.
 */
#ifndef V9X_GA102_WPR_IMAGE_H
#define V9X_GA102_WPR_IMAGE_H

#include "velocity9x/types.h"

/* The files, as linux-firmware names them under nvidia/ga102. */
#define V9X_WPR_FECS_BL      0u  /* gr/fecs_bl */
#define V9X_WPR_FECS_SIG     1u  /* gr/fecs_sig */
#define V9X_WPR_GPCCS_BL     2u  /* gr/gpccs_bl */
#define V9X_WPR_GPCCS_SIG    3u  /* gr/gpccs_sig */
#define V9X_WPR_NET          4u  /* gr/NET_img */
#define V9X_WPR_SEC2_IMAGE   5u  /* sec2/image */
#define V9X_WPR_SEC2_DESC    6u  /* sec2/desc */
#define V9X_WPR_SEC2_SIG     7u  /* sec2/sig */
#define V9X_WPR_SEC2_HSBL    8u  /* sec2/hs_bl_sig */
#define V9X_WPR_FILES        9u

/* nouveau rounds the region up to 256 KiB. */
#define V9X_WPR_BYTES        0x40000ul

/* The table: one 32-byte entry for each processor, then one that ends it. */
#define V9X_WPR_ENTRIES      3u
#define V9X_WPR_ENTRY_BYTES  32ul
#define V9X_WPR_ENTRY_FALCON 8ul
#define V9X_WPR_ENTRY_STATUS 28ul

struct v9x_wpr_file {
    const v9x_u32 *words;
    v9x_u32 bytes;
};

struct v9x_wpr_layout {
    v9x_u32 used;                        /* bytes of the image */
    v9x_u32 header[V9X_WPR_ENTRIES];
    v9x_u32 program[V9X_WPR_ENTRIES];
    v9x_u32 start[V9X_WPR_ENTRIES];
    v9x_u32 sec2_signature;              /* which one the fuse chose */
    v9x_u32 sec2_fuse_register;
};

/* Reads where the card's fuse for SEC2's program is; 0 for a bad file. */
v9x_u32 v9x_ga102_wpr_fuse_register(const struct v9x_wpr_file *files);

/*
 * Builds the image for a region at video memory address base, in
 * V9X_WPR_BYTES of image. fuse is what the register above holds. Returns 0,
 * or the text of what is wrong with the files.
 */
const char *v9x_ga102_wpr_build(const struct v9x_wpr_file *files,
                                v9x_u32 base, v9x_u32 fuse,
                                v9x_u32 *image,
                                struct v9x_wpr_layout *layout);

#endif
