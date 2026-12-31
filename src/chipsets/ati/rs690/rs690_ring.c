/*
 * ATI Radeon X1200 IGP (RS690) command ring: start, stop and packets. See
 * include\velocity9x\rs690_ring.h. Pure values, no I/O.
 */
#include "velocity9x/rs690_ring.h"

/* CP_RB_CNTL, r100_cp_init: the read pointer's update block, the fetch
 * size, no write-back of the read pointer, and the pointer's write enable. */
#define V9X_RS690_RB_BLKSZ           0x00000900ul /* 9 << 8 */
#define V9X_RS690_RB_MAX_FETCH       0x00040000ul /* 1 << 18 */
#define V9X_RS690_RB_NO_UPDATE       0x08000000ul
#define V9X_RS690_RB_RPTR_WR_ENA     0x80000000ul
/* CP_RB_WPTR_DELAY's pre-write timer while the ring is set up. */
#define V9X_RS690_PRE_WRITE_TIMER    0x00000040ul
/* CP_CSQ_MODE's final value there: the queues' split. */
#define V9X_RS690_CSQ_MODE_VALUE     0x00004d4dul

/* ISYNC_CNTL, r300_ring_start: ANY2D_IDLE3D, ANY3D_IDLE2D, WAIT_IDLEGUI,
 * CPSCRATCH_IDLEGUI. */
#define V9X_RS690_ISYNC_VALUE        0x00000033ul

/* PM4, r300d.h. */
#define V9X_RS690_PACKET0_REG_MASK   0x00001ffful
#define V9X_RS690_PACKET_COUNT_MAX   0x3ffful
#define V9X_RS690_PACKET_COUNT_SHIFT 16
#define V9X_RS690_PACKET3_DRAW_IMMD_2 0xc0003500ul

void v9x_rs690_ring_stream_begin(struct v9x_rs690_ring_stream *stream,
                                 v9x_u32 *dwords, v9x_u32 capacity)
{
    stream->dwords = dwords;
    stream->capacity = capacity;
    stream->count = 0ul;
    stream->failed = 0ul;
}

static void v9x_rs690_ring_put(struct v9x_rs690_ring_stream *stream,
                               v9x_u32 value)
{
    if (stream->failed != 0ul) {
        return;
    }
    if (stream->count >= stream->capacity) {
        stream->failed = 1ul;
        return;
    }
    stream->dwords[stream->count] = value;
    ++stream->count;
}

static void v9x_rs690_ring_add(struct v9x_rs690_3d_list *list,
                               v9x_u32 offset, v9x_u32 value)
{
    list->offsets[list->count] = offset;
    list->values[list->count] = value;
    ++list->count;
}

v9x_status v9x_rs690_ring_build_start(v9x_u32 ring_gpu_address,
                                      v9x_u32 ring_dwords,
                                      struct v9x_rs690_3d_list *list)
{
    v9x_u32 control;
    v9x_u32 log2_qwords = 0ul;

    if (list == 0 || (ring_gpu_address & 0xffful) != 0ul ||
        ring_dwords < V9X_RS690_RING_DWORDS_MIN ||
        ring_dwords > V9X_RS690_RING_DWORDS_MAX ||
        (ring_dwords & (ring_dwords - 1ul)) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* RB_BUFSZ is log2 of the size in quadwords. */
    while ((2ul << log2_qwords) < ring_dwords) {
        ++log2_qwords;
    }
    control = log2_qwords | V9X_RS690_RB_BLKSZ | V9X_RS690_RB_MAX_FETCH |
              V9X_RS690_RB_NO_UPDATE;

    list->count = 0ul;
    v9x_rs690_ring_add(list, V9X_RS690_CP_RB_WPTR_DELAY,
                       V9X_RS690_PRE_WRITE_TIMER);
    v9x_rs690_ring_add(list, V9X_RS690_CP_RB_CNTL, control);
    v9x_rs690_ring_add(list, V9X_RS690_CP_RB_BASE, ring_gpu_address);
    v9x_rs690_ring_add(list, V9X_RS690_CP_RB_CNTL,
                       control | V9X_RS690_RB_RPTR_WR_ENA);
    v9x_rs690_ring_add(list, V9X_RS690_CP_RB_RPTR_WR, 0ul);
    v9x_rs690_ring_add(list, V9X_RS690_CP_RB_WPTR, 0ul);
    /* No write-back: nothing in memory is given to the CP to write. */
    v9x_rs690_ring_add(list, V9X_RS690_SCRATCH_UMSK, 0ul);
    v9x_rs690_ring_add(list, V9X_RS690_CP_RB_CNTL, control);
    v9x_rs690_ring_add(list, V9X_RS690_CP_RB_WPTR_DELAY, 0ul);
    v9x_rs690_ring_add(list, V9X_RS690_CP_CSQ_MODE,
                       V9X_RS690_CSQ_MODE_VALUE);
    v9x_rs690_ring_add(list, V9X_RS690_CP_CSQ_CNTL_REG,
                       V9X_RS690_CSQ_PRIBM_INDBM);
    return V9X_STATUS_OK;
}

v9x_status v9x_rs690_ring_build_stop(struct v9x_rs690_3d_list *list)
{
    if (list == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    list->count = 0ul;
    v9x_rs690_ring_add(list, V9X_RS690_CP_CSQ_MODE, 0ul);
    v9x_rs690_ring_add(list, V9X_RS690_CP_CSQ_CNTL_REG, 0ul);
    v9x_rs690_ring_add(list, V9X_RS690_SCRATCH_UMSK, 0ul);
    return V9X_STATUS_OK;
}

v9x_u32 v9x_rs690_ring_free(v9x_u32 read_pointer, v9x_u32 write_pointer,
                            v9x_u32 ring_dwords)
{
    return ((read_pointer - write_pointer - 1ul) & (ring_dwords - 1ul)) &
           ~(V9X_RS690_RING_ALIGN_DWORDS - 1ul);
}

v9x_u32 v9x_rs690_ring_draw_header(v9x_u32 vertex_dwords)
{
    /* A packet's count is its payload less one: the VF_CNTL and the
     * vertices, so the vertices' own count. */
    if (vertex_dwords == 0ul || vertex_dwords > V9X_RS690_PACKET_COUNT_MAX) {
        return 0ul;
    }
    return V9X_RS690_PACKET3_DRAW_IMMD_2 |
           (vertex_dwords << V9X_RS690_PACKET_COUNT_SHIFT);
}

void v9x_rs690_ring_put_writes(struct v9x_rs690_ring_stream *stream,
                               const v9x_u32 *offsets, const v9x_u32 *values,
                               v9x_u32 count)
{
    v9x_u32 at = 0ul;

    while (at < count && stream->failed == 0ul) {
        v9x_u32 first = offsets[at];
        v9x_u32 run = 1ul;
        v9x_u32 index;

        if (first == V9X_RS690_VAP_VF_CNTL) {
            v9x_u32 header;

            while (at + run < count &&
                   offsets[at + run] == V9X_RS690_SE_PORT_DATA0) {
                ++run;
            }
            header = v9x_rs690_ring_draw_header(run - 1ul);
            if (header == 0ul) {
                stream->failed = 1ul;
                return;
            }
            v9x_rs690_ring_put(stream, header);
        } else {
            /* Outside a draw a port write has no meaning, and a register
             * past the field would be cut to another one. */
            if (first == V9X_RS690_SE_PORT_DATA0 || (first & 3ul) != 0ul ||
                (first >> 2) > V9X_RS690_PACKET0_REG_MASK) {
                stream->failed = 1ul;
                return;
            }
            /* A run stops before VF_CNTL, which starts a draw. */
            while (at + run < count &&
                   run <= V9X_RS690_PACKET_COUNT_MAX &&
                   offsets[at + run] == first + run * 4ul &&
                   offsets[at + run] != V9X_RS690_VAP_VF_CNTL) {
                ++run;
            }
            v9x_rs690_ring_put(stream,
                               ((run - 1ul) << V9X_RS690_PACKET_COUNT_SHIFT) |
                               (first >> 2));
        }
        for (index = 0ul; index < run; ++index) {
            v9x_rs690_ring_put(stream, values[at + index]);
        }
        at += run;
    }
}

static void v9x_rs690_ring_put_one(struct v9x_rs690_ring_stream *stream,
                                   v9x_u32 offset, v9x_u32 value)
{
    v9x_rs690_ring_put_writes(stream, &offset, &value, 1ul);
}

void v9x_rs690_ring_put_sync(struct v9x_rs690_ring_stream *stream)
{
    v9x_rs690_ring_put_one(stream, V9X_RS690_ISYNC_CNTL,
                           V9X_RS690_ISYNC_VALUE);
}

void v9x_rs690_ring_put_fence(struct v9x_rs690_ring_stream *stream,
                              v9x_u32 value)
{
    v9x_rs690_ring_put_one(stream, V9X_RS690_DSTCACHE_CTLSTAT,
                           V9X_RS690_DC_FLUSH_ALL);
    v9x_rs690_ring_put_one(stream, V9X_RS690_WAIT_UNTIL,
                           V9X_RS690_WAIT_2D_IDLECLEAN |
                           V9X_RS690_WAIT_3D_IDLECLEAN);
    v9x_rs690_ring_put_one(stream, V9X_RS690_SCRATCH_REG0, value);
}

void v9x_rs690_ring_put_padding(struct v9x_rs690_ring_stream *stream)
{
    while (stream->failed == 0ul &&
           stream->count % V9X_RS690_RING_ALIGN_DWORDS != 0ul) {
        v9x_rs690_ring_put(stream, V9X_RS690_PACKET2);
    }
}
