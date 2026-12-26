/*
 * The resident buffer pool: where the runtime's vertex and index buffers
 * live in memory the GPU reads, and when a block of it may be written
 * again (step 2 of docs\plans\ati-gcn-resident-vertex-buffers.md).
 *
 * Route A (docs\decisions\2026-12-22-gcn-resident-vb-route-a-works.md):
 * the runtime asks the driver for each buffer, locks it to write it, and
 * a draw names it by its CreateSurfaceEx handle. The driver therefore
 * places each buffer in a range it owns, and the GPU reads it there with
 * no copy. What the driver must still do is keep the CPU from writing a
 * block a submitted draw has yet to read:
 *
 * - a DISCARD lock while the GPU may still read the buffer gets a new
 *   block (a rename), and the old one is freed once its last reader's
 *   stamp has passed;
 * - a NOOVERWRITE lock writes in place: the application promises not to
 *   touch what is in flight;
 * - any other lock waits for the buffer's last reader, as Direct3D's
 *   Lock does.
 *
 * Stamps are the engine's: a number that increases with each submission,
 * and the newest one the GPU has passed. The pool compares them allowing
 * for the counter's wrap and knows nothing else of the engine.
 *
 * There is no eviction: under route A the pool's block is the only copy
 * of a buffer, with nothing to evict it to. A create the range cannot hold
 * is refused, and the caller places that buffer as before.
 *
 * Buffers are keyed by process and handle, because V9XHAL's statics are
 * shared by every process and handles are per process.
 *
 * Pure, so it is tested on the host (tests\host\test_d3d_vbpool.c).
 */
#ifndef VELOCITY9X_D3D_VBPOOL_H
#define VELOCITY9X_D3D_VBPOOL_H

#include "velocity9x/types.h"

/* Buffers the pool tracks at once: a power of two, for the home-slot
 * lookup. One past them goes to DirectDraw's heap and is copied for every
 * draw, read by the CPU from write-combined memory: AquaMark 3 was
 * refused 102 at 1,024, which took a third of its time on the t630
 * (2026-12-26). */
#define V9X_VBPOOL_BUFFERS 4096ul

/* Ranges the pool's span is cut into (free, live and retired blocks). */
#define V9X_VBPOOL_BLOCKS  8192ul

/* A block's start and size are multiples of this: a GCN buffer resource
 * takes any dword address, and 256 keeps every buffer on a line of its
 * own for write combining. */
#define V9X_VBPOOL_ALIGN   256ul

/* Lock flags, DDLOCK_* as the runtime sends them. */
#define V9X_VBPOOL_LOCK_NOOVERWRITE 0x00001000ul
#define V9X_VBPOOL_LOCK_DISCARD     0x00002000ul

/* v9x_vbpool_lock's answers. */
#define V9X_VBPOOL_READY   0u
#define V9X_VBPOOL_WAIT    1u
#define V9X_VBPOOL_UNKNOWN 2u

/* A block's state. */
#define V9X_VBPOOL_FREE    0u
#define V9X_VBPOOL_LIVE    1u
#define V9X_VBPOOL_RETIRED 2u

/* A buffer slot's state: never used, in use, or emptied (the probe for a
 * handle continues past it). */
#define V9X_VBPOOL_SLOT_EMPTY   0u
#define V9X_VBPOOL_SLOT_USED    1u
#define V9X_VBPOOL_SLOT_DELETED 2u

typedef struct v9x_vbpool_block {
    v9x_u32 offset;
    v9x_u32 bytes;
    /* RETIRED: the stamp its last reader was submitted under. */
    v9x_u32 stamp;
    v9x_u32 state;
} V9X_VBPOOL_BLOCK;

typedef struct v9x_vbpool_buffer {
    v9x_u32 process;
    v9x_u32 handle;
    /* What the runtime asked for, not the rounded block. */
    v9x_u32 bytes;
    v9x_u32 offset;
    /* Bumped at every lock that may change the contents, and at every
     * rename. */
    v9x_u32 version;
    /* The stamp of the last submission that read the buffer, valid when
     * read is non-zero. */
    v9x_u32 last_use;
    v9x_u32 read;
    v9x_u32 slot;
    /* The buffer's memory outside the span, which the CPU reads fast and
     * the GPU not at all, or 0 when it is its block (v9x_vbpool_move). */
    v9x_u32 cached;
    /* A draw read it with the CPU; a vertex shader draw wanted it in
     * place. Both stay set. */
    v9x_u32 cpu_read;
    v9x_u32 shader_read;
} V9X_VBPOOL_BUFFER;

typedef struct v9x_vbpool {
    v9x_u32 span;
    v9x_u32 block_count;
    v9x_u32 buffer_count;
    V9X_VBPOOL_BLOCK blocks[V9X_VBPOOL_BLOCKS];
    V9X_VBPOOL_BUFFER buffers[V9X_VBPOOL_BUFFERS];
} V9X_VBPOOL;

/* An empty pool over [0, span): span rounded down to the alignment. */
void v9x_vbpool_init(V9X_VBPOOL *pool, v9x_u32 span);

/*
 * A buffer of bytes for process and handle: V9X_TRUE with its offset, or
 * V9X_FALSE when bytes is zero, the handle is already known, or neither a
 * block nor a slot is free (retired blocks whose reader has passed
 * completed are freed first).
 */
v9x_u16 v9x_vbpool_create(V9X_VBPOOL *pool, v9x_u32 process,
                          v9x_u32 handle, v9x_u32 bytes, v9x_u32 completed,
                          v9x_u32 *offset);

/* The buffer, or 0 when the pool does not hold it. */
const V9X_VBPOOL_BUFFER *v9x_vbpool_find(const V9X_VBPOOL *pool,
                                         v9x_u32 process, v9x_u32 handle);

/* A submission under stamp reads the buffer. V9X_FALSE when unknown. */
v9x_u16 v9x_vbpool_used(V9X_VBPOOL *pool, v9x_u32 process, v9x_u32 handle,
                        v9x_u32 stamp);

/*
 * The CPU is about to write the buffer, with the runtime's lock flags and
 * completed, the newest stamp the GPU has passed. READY with the offset to
 * write at; WAIT with the stamp to wait for before asking again; UNKNOWN
 * when the pool does not hold the buffer.
 */
v9x_u32 v9x_vbpool_lock(V9X_VBPOOL *pool, v9x_u32 process, v9x_u32 handle,
                        v9x_u32 flags, v9x_u32 completed, v9x_u32 *offset,
                        v9x_u32 *wait_stamp);

/*
 * Where a buffer should live. The span is write-combined: the GPU reads
 * it, but a CPU read costs a trip to memory for every dword, and software
 * vertex processing's draws are partly the CPU's to read (docs\issues\
 * 2026-12-26-gcn-cpu-reads-placed-vertex-buffers.md). So a buffer a draw
 * has read with the CPU goes to cached memory, unless a vertex shader draw
 * wants it: those are drawn in place or copied whole, with every other
 * stream they name. One slow read costs more than a hundred cached copies
 * of the same bytes, so a single one decides it.
 *
 * It moves only at a DISCARD lock, which throws the contents away and
 * gives the writer a new address: the runtime keeps writing through an
 * old one after any other.
 */
#define V9X_VBPOOL_STAY      0u
#define V9X_VBPOOL_TO_CACHED 1u
#define V9X_VBPOOL_TO_SPAN   2u

void v9x_vbpool_cpu_read(V9X_VBPOOL *pool, v9x_u32 process,
                         v9x_u32 handle);
void v9x_vbpool_shader_read(V9X_VBPOOL *pool, v9x_u32 process,
                            v9x_u32 handle);

/* What the caller does with the buffer before a lock under flags: nothing,
 * give it cached memory, or take that away (v9x_vbpool_set_cached). */
v9x_u32 v9x_vbpool_move(const V9X_VBPOOL *pool, v9x_u32 process,
                        v9x_u32 handle, v9x_u32 flags);

/* The buffer's memory is at address, the caller's, or back in its block
 * (0), which it keeps meanwhile. A lock of a cached buffer is always READY:
 * no submitted draw reads it. */
void v9x_vbpool_set_cached(V9X_VBPOOL *pool, v9x_u32 process,
                           v9x_u32 handle, v9x_u32 address);

/* The buffer is gone; its block is freed once its last reader passes.
 * V9X_FALSE when unknown. */
v9x_u16 v9x_vbpool_destroy(V9X_VBPOOL *pool, v9x_u32 process,
                           v9x_u32 handle);

/* Every buffer of a process that ended, as v9x_vbpool_destroy. */
void v9x_vbpool_drop_process(V9X_VBPOOL *pool, v9x_u32 process);

/* Retired blocks whose reader has passed completed become free. */
void v9x_vbpool_reclaim(V9X_VBPOOL *pool, v9x_u32 completed);

/* The engine's stamps began again and everything before was finished or
 * dropped: every retired block is free and no buffer has a reader. */
void v9x_vbpool_forget_stamps(V9X_VBPOOL *pool);

/* Whether the GPU has passed stamp, given completed, allowing for the
 * counter's wrap. */
v9x_u16 v9x_vbpool_passed(v9x_u32 completed, v9x_u32 stamp);

#endif
