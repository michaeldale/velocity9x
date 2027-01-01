/*
 * GA102 (GeForce RTX 3080) 3D start-up: from the card as its BIOS leaves it
 * to a graphics channel that has drawn a rectangle with each class. Step 4
 * of docs\plans\nvidia-ga102-3d.md. No I/O of its own: the caller gives the
 * registers, the memory and the owner's files, so the host tests run it
 * against a model of the card.
 *
 * The order is the one V9XGAFW.EXE /triangle ran on M-Y594FB (docs\
 * decisions\2026-12-28-ga102-3d-triangle-probe.md). It works once in a
 * Windows start: the protected region it makes stays until a restart.
 */
#ifndef VELOCITY9X_GA102_START_H
#define VELOCITY9X_GA102_START_H

#include "velocity9x/types.h"
#include "velocity9x/ga102_fb.h"
#include "velocity9x/ga102_files.h"
#include "velocity9x/ga102_wpr.h"
#include "velocity9x/ga102_gr.h"
#include "velocity9x/ga102_chan.h"

/* ---- Video memory, all of it past what the BIOS reports. ---- */

/* The part mapped for the CPU. Every word of it was zero after a restart
 * (docs\decisions\2026-12-27-ga102-graphics-processors-run.md). */
#define V9X_GA102_3D_MEMORY          0x08000000ul
#define V9X_GA102_3D_MEMORY_BYTES    0x01000000ul
/* The CPU's mapping goes on past it, for what eng_ga102_3d.c keeps there:
 * the page directories and tables of its surfaces. The mini-VDD's
 * V9X_GA102_3D_BYTES. */
#define V9X_GA102_3D_MAPPED_BYTES    0x01100000ul
/* The image, then the protected region it is copied to. */
#define V9X_GA102_3D_IMAGE           V9X_GA102_3D_MEMORY
#define V9X_GA102_3D_REGION          (V9X_GA102_3D_IMAGE + V9X_WPR_BYTES)
/* What the engine may reach: the channel's structures (ga102_chan.h), then
 * these, as offsets from it. */
#define V9X_GA102_3D_WORK            0x08200000ul
#define V9X_GA102_3D_WORK_BYTES      0x00e00000ul
#define V9X_GA102_3D_WORDS           0x00020000ul  /* method words */
#define V9X_GA102_3D_LIST            0x00050000ul  /* registers, first load */
#define V9X_GA102_3D_CHECK_2D        0x00070000ul  /* a surface a class */
#define V9X_GA102_3D_CHECK_3D        0x00090000ul
#define V9X_GA102_3D_FIRST           0x00100000ul  /* the state FECS saves */
#define V9X_GA102_3D_STATE           0x00300000ul  /* the channel's copy */
#define V9X_GA102_3D_UNKNOWN         0x00500000ul
#define V9X_GA102_3D_PAGEPOOL        0x00580000ul
#define V9X_GA102_3D_BUNDLE          0x005a0000ul
#define V9X_GA102_3D_ATTRIBUTE       0x00600000ul
/* In a state's memory, before the state itself (nouveau's ctxgf100.c). */
#define V9X_GA102_3D_RESERVED        0x00080000ul
#define V9X_GA102_3D_STATE_ROOM      0x00180000ul

/* ---- The buffer of system memory the processors read files from. ---- */

/* V9X_GA102_BUFFER_BYTES of it (ga102_fb.h). The page here is the driver's:
 * what lasts until the next restart. */
#define V9X_GA102_RECORD             0x0000f000ul
#define V9X_GA102_RECORD_MAGIC       0x44334147ul  /* "GA3D", mini-VDD */
#define V9X_GA102_RECORD_AT_MAGIC    0u
#define V9X_GA102_RECORD_AT_PHYSICAL 1u            /* mini-VDD */
#define V9X_GA102_RECORD_AT_STATE    2u
#define V9X_GA102_RECORD_AT_CHECKS   3u
/* The page list of a block of system memory (V9XMINI_FN_GA102_PAGES in
 * V9XMAPI.INC), all the mini-VDD's: which block, how many pages, 0 for no
 * list, and a number that moves with every call. The entries themselves, as
 * the page table has them, are past the record's page. */
#define V9X_GA102_RECORD_AT_PAGES_LINEAR 4u
#define V9X_GA102_RECORD_AT_PAGES_COUNT  5u
#define V9X_GA102_RECORD_AT_PAGES_SERIAL 6u
#define V9X_GA102_PAGES              0x00010000ul

#define V9X_GA102_3D_UNTRIED         0ul
#define V9X_GA102_3D_STARTING        1ul  /* also: a start that never ended */
#define V9X_GA102_3D_RUNNING         2ul
#define V9X_GA102_3D_FAILED          3ul  /* until the next restart */

/* ---- The start. ---- */

struct v9x_ga102_card {
    v9x_u32 (*read)(v9x_u32 offset);
    void (*write)(v9x_u32 offset, v9x_u32 value);
    /* V9X_GA102_3D_MEMORY as the CPU sees it. */
    volatile v9x_u32 *memory;
    volatile v9x_u32 *buffer;
    v9x_u32 buffer_physical;
    /* What happened, for the log; may be 0. */
    void (*note)(const char *name, v9x_u32 value);
};

#define V9X_GA102_START_WORDS        256ul
#define V9X_GA102_MESSAGE_WORDS      32ul

struct v9x_ga102_queue {
    v9x_u32 head;            /* registers */
    v9x_u32 tail;
    v9x_u32 offset;
    v9x_u32 bytes;
};

/* About 2 MiB. The caller clears it, then sets card and file. */
struct v9x_ga102_start {
    const struct v9x_ga102_card *card;
    /* In v9x_ga102_file()'s order; the first three are changed in place. */
    struct v9x_wpr_file file[V9X_GA102_FILE_COUNT];

    const char *bad;         /* the first thing that went wrong */
    struct v9x_ga102_gr gr;
    struct v9x_ga102_queue commands;
    struct v9x_ga102_queue messages;
    v9x_u32 message[V9X_GA102_MESSAGE_WORDS];
    v9x_u32 idle_timeouts;
    v9x_u32 state_bytes;
    v9x_u32 words[V9X_GA102_START_WORDS];
    v9x_u32 region[V9X_GA102_STRUCT_WORDS];
    v9x_u32 image[V9X_WPR_BYTES / 4ul];
    v9x_u32 state[V9X_GA102_3D_STATE_ROOM / 4ul];
    struct v9x_ga102_step steps[V9X_GA102_INIT_MAX_STEPS];
};

/*
 * Whether the files can be used, before the card is touched. Returns 0, or
 * the text of what is wrong.
 */
const char *v9x_ga102_start_files(struct v9x_ga102_start *start);

/*
 * The whole start-up, the check below included. Returns 0 with the channel
 * running, or the text of what went wrong, and then the channel, if there
 * was one, is stopped. After a failure nothing here may be tried again
 * before a restart; the display and the copy engine are not involved.
 */
const char *v9x_ga102_start_run(struct v9x_ga102_start *start);

/*
 * Whether a channel this start-up made, in this Windows start, still draws:
 * one rectangle with each class, compared pixel by pixel, and no error on
 * the engine. start needs only its card. Returns as v9x_ga102_start_run.
 */
const char *v9x_ga102_start_check(struct v9x_ga102_start *start);

#endif
