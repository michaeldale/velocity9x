/*
 * What V9XGFCH.EXE, its model of the card and GFCH.VXD agree on: the op
 * list and the result layout. The VxD's copy is in gf108_channel_probe.asm.
 */
#ifndef V9X_GF108_CHANNEL_PROBE_H
#define V9X_GF108_CHANNEL_PROBE_H

#include "velocity9x/types.h"
#include "velocity9x/gf108_chan.h"
#include "velocity9x/gf108_gr.h"

#define V9X_GFCH_MAGIC       0x48434647ul
#define V9X_GFCH_RUN         1u
#define V9X_GFCH_OP_MAX      512u
#define V9X_GFCH_BLOCK       0x4000u
#define V9X_GFCH_DATA        0x8000u
#define V9X_GFCH_HEADER      16u

#define V9X_OP_MMIO_READ     1ul
#define V9X_OP_MMIO_WRITE    2ul
#define V9X_OP_VRAM_DATA     3ul
#define V9X_OP_VRAM_READ     4ul
#define V9X_OP_VRAM_FILL     5ul
#define V9X_OP_VRAM_BLOCK    6ul
#define V9X_OP_WAIT_MMIO     7ul
#define V9X_OP_WAIT_VRAM     8ul
#define V9X_OP_DELAY         9ul
/* 000200h: a the bits (of V9X_ENABLE_BITS), b their value. */
#define V9X_OP_ENABLE        10ul
/* The microcontroller's upload ports: a port, b first data dword, c dwords. */
#define V9X_OP_STREAM_WRITE  11ul
/* a port, b dwords, into the block area. */
#define V9X_OP_STREAM_READ   12ul
/* a 1 on or 0 off, b the instance block's window offset. */
#define V9X_OP_BAR1_TABLE    13ul
#define V9X_ENABLE_BITS      (V9X_GF108_PMC_COPY0 | V9X_GF108_PMC_FIFO | \
                              V9X_GF108_PMC_GRAPH)
#define V9X_OP_TIMEOUT       0xfffffffful

#define V9X_ST_FOUND         0x00000001ul
#define V9X_ST_MAPPED        0x00000002ul
#define V9X_ST_IDENTITY      0x00000004ul
#define V9X_ST_REFUSED       0x00000008ul
#define V9X_ST_COMPLETE      0x00000010ul
#define V9X_ST_TIMEOUT       0x00000040ul

/* The VxD's window: BAR1 + 96 MiB, which is video memory 96 MiB, with the
 * channel's region at its start. gf108_engine_test.c gives the model the
 * driver's layout instead. */
#ifndef V9X_WINDOW_VRAM
#define V9X_WINDOW_VRAM      0x06000000ul
#define V9X_WINDOW_BYTES     0x00800000ul
#define V9X_REGION_AT        0x00000000ul
#endif

/* BAR1's page table, between the USERD pages and the test surfaces. */
#define V9X_BAR_TABLES       0x00100000ul

#define V9X_CHANNEL          1ul
#define V9X_USERD_AT         (V9X_REGION_AT + V9X_GF108_USERD + \
                              V9X_CHANNEL * V9X_GF108_USERD_PAGE)

/* Host units, 2000h apart (fifo/gf100.c gf100_runq_init). */
#define V9X_PBDMA(unit)      (0x040000ul + (unit) * 0x2000ul)
#define V9X_PBDMA_MAX        3ul
#define V9X_PBDMA_INTR       0x108ul
#define V9X_PBDMA_13C        0x13cul
#define V9X_PBDMA_13C_CLEAR  0x10000100ul

#define V9X_PMC_INTR_ENABLE  0x000140ul
#define V9X_PRAMIN_WINDOW    0x001700ul
#define V9X_PRAMIN           0x700000ul
#define V9X_PRAMIN_BYTES     0x100000ul
#define V9X_BAR_FLUSH        0x070000ul

/* Copy engine 0's microcontroller (engine/falcon.c), and what its microcode
 * sets as it starts (ce/fuc/com.fuc, main). */
#define V9X_CE               0x104000ul
#define V9X_CE_INTR_ACK      (V9X_CE + 0x004ul)
#define V9X_CE_INTR          (V9X_CE + 0x008ul)
#define V9X_CE_INTR_MASK     (V9X_CE + 0x014ul)
#define V9X_CE_INTR_ROUTE    (V9X_CE + 0x01cul)
#define V9X_CE_ROUTE_RUNNING 0x0000fff3ul
#define V9X_CE_ERROR         (V9X_CE + 0x040ul)
#define V9X_CE_ERROR_DATA    (V9X_CE + 0x044ul)
#define V9X_CE_ACCESS        (V9X_CE + 0x048ul)
#define V9X_CE_CHANNEL       (V9X_CE + 0x050ul)
#define V9X_CE_NEXT          (V9X_CE + 0x054ul)
#define V9X_CE_NUMBER        (V9X_CE + 0x084ul)
#define V9X_CE_START         (V9X_CE + 0x100ul)
#define V9X_CE_ENTRY         (V9X_CE + 0x104ul)
#define V9X_CE_SIZES         (V9X_CE + 0x108ul)
#define V9X_CE_BLOCK         (V9X_CE + 0x10cul)
#define V9X_CE_VERSION       (V9X_CE + 0x12cul)
#define V9X_CE_CODE_AT       (V9X_CE + 0x180ul)
#define V9X_CE_CODE_PORT     (V9X_CE + 0x184ul)
#define V9X_CE_CODE_TAG      (V9X_CE + 0x188ul)
#define V9X_CE_DATA_AT       (V9X_CE + 0x1c0ul)
#define V9X_CE_DATA_PORT     (V9X_CE + 0x1c4ul)
/* The ports step on by themselves: after a write, after a read. */
#define V9X_CE_STEP_WRITE    0x01000000ul
#define V9X_CE_STEP_READ     0x02000000ul

struct v9x_gfch_request {
    v9x_u32 count;
    v9x_u32 ops[V9X_GFCH_OP_MAX][4];
    v9x_u32 data_count;
    v9x_u32 data[V9X_GFCH_DATA];
};

struct v9x_gfch_result {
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
    v9x_u32 results[V9X_GFCH_OP_MAX];
    v9x_u32 block[V9X_GFCH_BLOCK];
};

/* What the model gets wrong on purpose, so a test can show it is seen. */
#define V9X_MODEL_RIGHT      0ul
#define V9X_MODEL_COLOUR     1ul /* one pixel of every fill */
#define V9X_MODEL_DOORBELL   2ul /* GP_PUT is never noticed */
#define V9X_MODEL_WRITES     3ul /* registers ignore the CPU */
#define V9X_MODEL_STRAY      4ul /* a copy writes one byte too many */
#define V9X_MODEL_FECS       5ul /* graphics' controller never answers */
#define V9X_MODEL_STATE      6ul /* the saved state has a wrong word */

/* Runs request as GFCH.VXD would, against a card made of plain memory that
 * walks the runlist, the page directory and the ring itself. */
void v9x_gfch_model_run(const struct v9x_gfch_request *request,
                        struct v9x_gfch_result *result, v9x_u32 wrong);

#endif
