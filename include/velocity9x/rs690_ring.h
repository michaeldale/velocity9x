#ifndef VELOCITY9X_RS690_RING_H
#define VELOCITY9X_RS690_RING_H

/*
 * ATI Radeon X1200 IGP (RS690) command ring: the register writes that
 * start and stop the command processor (CP), and the PM4 packets that carry
 * the register lists of rs690_2d.c and rs690_3d.c. Values only, no I/O.
 *
 * Sources: Linux radeon r100.c (r100_cp_init, r100_cp_load_microcode,
 * r100_cp_disable, r100_ring_test), r300.c (r300_ring_start), r300d.h for
 * the packets, xf86-video-ati 6.14.6 radeon_exa_render.c for the immediate
 * draw. Plan: docs\plans\ati-rs690-command-ring.md. V9XRING.EXE ran all
 * of it on an HP t5730 (2026-12-28); rs690_cp.c is the driver's use.
 */
#include "velocity9x/rs690_2d.h"
#include "velocity9x/rs690_3d.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

/* CP registers, radeon_reg.h. */
#define V9X_RS690_BUS_CNTL           0x0030ul
#define V9X_RS690_CP_RB_BASE         0x0700ul
#define V9X_RS690_CP_RB_CNTL         0x0704ul
#define V9X_RS690_CP_RB_RPTR         0x0710ul
#define V9X_RS690_CP_RB_WPTR         0x0714ul
#define V9X_RS690_CP_RB_WPTR_DELAY   0x0718ul
#define V9X_RS690_CP_RB_RPTR_WR      0x071cul
#define V9X_RS690_CP_CSQ_CNTL_REG    0x0740ul
#define V9X_RS690_CP_CSQ_MODE        0x0744ul
#define V9X_RS690_SCRATCH_UMSK       0x0770ul
#define V9X_RS690_CP_STAT            0x07c0ul
#define V9X_RS690_CP_ME_RAM_ADDR     0x07d4ul
#define V9X_RS690_CP_ME_RAM_DATAH    0x07dcul
#define V9X_RS690_CP_ME_RAM_DATAL    0x07e0ul
#define V9X_RS690_CP_CSQ_STAT        0x07f8ul
#define V9X_RS690_SCRATCH_REG0       0x15e0ul
#define V9X_RS690_ISYNC_CNTL         0x1724ul

/* BUS_CNTL's bus-master disable on RS600, RS690 and RS740 (rs400.c:155);
 * bit 6, the other Radeons', is not it here. */
#define V9X_RS690_BUS_MASTER_DIS     0x00004000ul

/* The write that starts the CP belongs after the ring's memory is ready:
 * CP_CSQ_CNTL PRIBM_INDBM, both queues fetched by the CP. */
#define V9X_RS690_CSQ_PRIBM_INDBM    0x40000000ul

/* A packet that does nothing, one dword. */
#define V9X_RS690_PACKET2            0x80000000ul

/* CP_RB_WPTR moves in steps of 16 dwords (r100_cp_init align_mask). */
#define V9X_RS690_RING_ALIGN_DWORDS  16ul

/* Ring sizes taken: 4 KiB to 1 MiB, Linux's. */
#define V9X_RS690_RING_DWORDS_MIN    1024ul
#define V9X_RS690_RING_DWORDS_MAX    262144ul

/* Dwords written before they are copied to the ring. The caller owns the
 * memory; failed is set, and stays set, by anything that did not fit or
 * could not be a packet. */
struct v9x_rs690_ring_stream {
    v9x_u32 *dwords;
    v9x_u32 capacity;
    v9x_u32 count;
    v9x_u32 failed;
};

void v9x_rs690_ring_stream_begin(struct v9x_rs690_ring_stream *stream,
                                 v9x_u32 *dwords, v9x_u32 capacity);

/*
 * The writes that start the CP on a ring of ring_dwords (a power of two) at
 * ring_gpu_address (4 KiB aligned), both pointers at 0, the read pointer
 * polled and never written back to memory. The microcode must be loaded
 * and the engine idle first. The last write is the one that enables it.
 */
v9x_status v9x_rs690_ring_build_start(v9x_u32 ring_gpu_address,
                                      v9x_u32 ring_dwords,
                                      struct v9x_rs690_3d_list *list);

/* The writes that stop the CP, once it is idle, or to give up on it. */
v9x_status v9x_rs690_ring_build_stop(struct v9x_rs690_3d_list *list);

/*
 * A register list as packets. Neighbouring registers share one PACKET0.
 * VAP_VF_CNTL and the SE_PORT_DATA0 writes after it become one
 * 3D_DRAW_IMMD_2; port writes without a VF_CNTL before them in the same
 * list are refused.
 */
void v9x_rs690_ring_put_writes(struct v9x_rs690_ring_stream *stream,
                               const v9x_u32 *offsets, const v9x_u32 *values,
                               v9x_u32 count);

/* Dwords that may be written behind write_pointer before the read pointer
 * is met, in whole steps of the write pointer, so that a full ring never
 * looks like an empty one. ring_dwords is a power of two. */
v9x_u32 v9x_rs690_ring_free(v9x_u32 read_pointer, v9x_u32 write_pointer,
                            v9x_u32 ring_dwords);

/* The first packet after a start: 2D and 3D wait for one another
 * (r300_ring_start's ISYNC_CNTL). */
void v9x_rs690_ring_put_sync(struct v9x_rs690_ring_stream *stream);

/* The 2D cache flushed (r100_copy_blit's end; a 3D list ends with its
 * own flush), both engines idle and clean, then value into
 * SCRATCH_REG0. */
void v9x_rs690_ring_put_fence(struct v9x_rs690_ring_stream *stream,
                              v9x_u32 value);

/* PACKET2 up to the next multiple of V9X_RS690_RING_ALIGN_DWORDS. */
void v9x_rs690_ring_put_padding(struct v9x_rs690_ring_stream *stream);

/* The header of a 3D_DRAW_IMMD_2 that carries vertex_dwords after its
 * VF_CNTL, or 0 when that is none or more than a packet holds. */
v9x_u32 v9x_rs690_ring_draw_header(v9x_u32 vertex_dwords);

#endif
