/*
 * What V9XGACH.EXE, its model of the card and GACH.VXD agree on: the op
 * list and the result layout. The VxD's copy is in ga102_channel_probe.asm.
 */
#ifndef V9X_GA102_CHANNEL_PROBE_H
#define V9X_GA102_CHANNEL_PROBE_H

#include "velocity9x/types.h"
#include "velocity9x/ga102_chan.h"

#define V9X_GACH_MAGIC       0x48434147ul
#define V9X_GACH_RUN         1u
#define V9X_GACH_OP_MAX      512u
#define V9X_GACH_BLOCK       0x4000u
#define V9X_GACH_DATA        0x8000u
#define V9X_GACH_HEADER      16u

#define V9X_OP_MMIO_READ     1ul
#define V9X_OP_MMIO_WRITE    2ul
#define V9X_OP_VRAM_DATA     3ul
#define V9X_OP_VRAM_READ     4ul
#define V9X_OP_VRAM_FILL     5ul
#define V9X_OP_VRAM_BLOCK    6ul
#define V9X_OP_WAIT_MMIO     7ul
#define V9X_OP_WAIT_VRAM     8ul
#define V9X_OP_DELAY         9ul
#define V9X_OP_TIMEOUT       0xfffffffful

#define V9X_ST_FOUND         0x00000001ul
#define V9X_ST_MAPPED        0x00000002ul
#define V9X_ST_IDENTITY      0x00000004ul
#define V9X_ST_REFUSED       0x00000008ul
#define V9X_ST_COMPLETE      0x00000010ul
#define V9X_ST_TIMEOUT       0x00000040ul

/* The VxD's window: BAR1 + 128 MiB, which is video memory 128 MiB. */
#define V9X_WINDOW_VRAM      0x08000000ul
#define V9X_WINDOW_BYTES     0x00400000ul

/* The runlist the VxD insists on: one copy engine, no graphics. */
#define V9X_RUNLIST          0xc00400ul
#define V9X_PBDMA            0x041000ul
#define V9X_CHANNEL          1ul
#define V9X_CHANNEL_ENTRY    (0xc22000ul + V9X_CHANNEL * 4ul)
#define V9X_RUNLIST_DOORBELL 0x00010000ul

#define V9X_PBDMA_INTR_0     (V9X_PBDMA + 0x108ul)
#define V9X_PBDMA_INTR_1     (V9X_PBDMA + 0x148ul)
#define V9X_PRAMIN_WINDOW    0x001700ul
#define V9X_PRAMIN           0x700000ul
#define V9X_PRAMIN_BYTES     0x100000ul
#define V9X_BAR_FLUSH        0x070000ul
#define V9X_USER_DOORBELL    0xbb0090ul

struct v9x_gach_request {
    v9x_u32 count;
    v9x_u32 ops[V9X_GACH_OP_MAX][4];
    v9x_u32 data_count;
    v9x_u32 data[V9X_GACH_DATA];
};

struct v9x_gach_result {
    v9x_u32 magic;
    v9x_u32 status;
    v9x_u32 id;
    v9x_u32 bar0;
    v9x_u32 bar1;
    v9x_u32 bar1_high;
    v9x_u32 boot0;
    v9x_u32 done;
    v9x_u32 refused_at;
    v9x_u32 config;
    v9x_u32 block_used;
    v9x_u32 reserved[5];
    v9x_u32 results[V9X_GACH_OP_MAX];
    v9x_u32 block[V9X_GACH_BLOCK];
};

/* What the model gets wrong on purpose, so a test can show it is seen. */
#define V9X_MODEL_RIGHT      0ul
#define V9X_MODEL_COLOUR     1ul /* one pixel of every fill */
#define V9X_MODEL_DOORBELL   2ul /* the doorbell does nothing */
#define V9X_MODEL_WRITES     3ul /* registers ignore the CPU */
#define V9X_MODEL_STRAY      4ul /* a copy writes one byte too many */

/* Runs request as GACH.VXD would, against a card made of plain memory that
 * walks the runlist, the page directory and the ring itself. */
void v9x_gach_model_run(const struct v9x_gach_request *request,
                        struct v9x_gach_result *result, v9x_u32 wrong);

#endif
