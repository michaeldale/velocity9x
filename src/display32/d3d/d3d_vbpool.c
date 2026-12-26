/*
 * The resident buffer pool (d3d_vbpool.h says what it is for).
 *
 * The span is a list of blocks in address order that covers it exactly:
 * free, live (a buffer's current block) or retired (a buffer's former
 * block that a submitted draw may still read). Allocation is first fit,
 * split at the alignment; a freed block joins its free neighbours, so the
 * list stays as short as the span's real fragmentation.
 *
 * Buffers sit in an open-addressed table, home slot handle & (N - 1) with
 * a linear probe, as the vertex declarations do (d3d_vp.c): a draw finds
 * each of its streams' buffers, so the lookup is on the per-draw path. An
 * emptied slot is marked deleted, not empty, so a probe for a later
 * handle continues past it.
 */
#include "d3d_vbpool.h"

#define V9X_VBPOOL_NONE 0xFFFFFFFFul

v9x_u16 v9x_vbpool_passed(v9x_u32 completed, v9x_u32 stamp)
{
    /* Stamps increase by one per submission and wrap; half the counter
     * apart is further than any submission stays queued. */
    return (completed - stamp) < 0x80000000ul ? V9X_TRUE : V9X_FALSE;
}

static v9x_u32 v9x_vbpool_round(v9x_u32 bytes)
{
    return (bytes + V9X_VBPOOL_ALIGN - 1ul) & ~(V9X_VBPOOL_ALIGN - 1ul);
}

void v9x_vbpool_init(V9X_VBPOOL *pool, v9x_u32 span)
{
    v9x_u32 index;

    pool->span = span & ~(V9X_VBPOOL_ALIGN - 1ul);
    pool->buffer_count = 0ul;
    for (index = 0ul; index < V9X_VBPOOL_BUFFERS; ++index) {
        pool->buffers[index].slot = V9X_VBPOOL_SLOT_EMPTY;
    }
    pool->block_count = 0ul;
    if (pool->span == 0ul) {
        return;
    }
    pool->blocks[0].offset = 0ul;
    pool->blocks[0].bytes = pool->span;
    pool->blocks[0].stamp = 0ul;
    pool->blocks[0].state = V9X_VBPOOL_FREE;
    pool->block_count = 1ul;
}

/* The block at index is free: joined with a free block after it, then
 * with one before it. */
static void v9x_vbpool_join(V9X_VBPOOL *pool, v9x_u32 index)
{
    v9x_u32 at;

    if (index + 1ul < pool->block_count &&
        pool->blocks[index + 1ul].state == V9X_VBPOOL_FREE) {
        pool->blocks[index].bytes += pool->blocks[index + 1ul].bytes;
        for (at = index + 1ul; at + 1ul < pool->block_count; ++at) {
            pool->blocks[at] = pool->blocks[at + 1ul];
        }
        --pool->block_count;
    }
    if (index > 0ul && pool->blocks[index - 1ul].state == V9X_VBPOOL_FREE) {
        pool->blocks[index - 1ul].bytes += pool->blocks[index].bytes;
        for (at = index; at + 1ul < pool->block_count; ++at) {
            pool->blocks[at] = pool->blocks[at + 1ul];
        }
        --pool->block_count;
    }
}

void v9x_vbpool_reclaim(V9X_VBPOOL *pool, v9x_u32 completed)
{
    v9x_u32 index = 0ul;

    /* Joining moves the blocks after one down, so the index is advanced
     * only past a block left as it was; a joined block is looked at
     * again from where it now starts. */
    while (index < pool->block_count) {
        V9X_VBPOOL_BLOCK *block = &pool->blocks[index];

        if (block->state == V9X_VBPOOL_RETIRED &&
            v9x_vbpool_passed(completed, block->stamp) == V9X_TRUE) {
            block->state = V9X_VBPOOL_FREE;
            if (index > 0ul &&
                pool->blocks[index - 1ul].state == V9X_VBPOOL_FREE) {
                v9x_vbpool_join(pool, index);
                --index;
            } else {
                v9x_vbpool_join(pool, index);
            }
            continue;
        }
        ++index;
    }
}

void v9x_vbpool_forget_stamps(V9X_VBPOOL *pool)
{
    v9x_u32 index;

    for (index = 0ul; index < V9X_VBPOOL_BUFFERS; ++index) {
        pool->buffers[index].read = 0ul;
    }
    /* As reclaim, with every retired block passed. */
    index = 0ul;
    while (index < pool->block_count) {
        if (pool->blocks[index].state == V9X_VBPOOL_RETIRED) {
            pool->blocks[index].state = V9X_VBPOOL_FREE;
            if (index > 0ul &&
                pool->blocks[index - 1ul].state == V9X_VBPOOL_FREE) {
                v9x_vbpool_join(pool, index);
                --index;
            } else {
                v9x_vbpool_join(pool, index);
            }
            continue;
        }
        ++index;
    }
}

/* The offset of a new live block of bytes (rounded), or NONE. First fit:
 * the buffers 3DMark03 asked for were a handful of sizes, which first fit
 * packs well, and it keeps the search short. */
static v9x_u32 v9x_vbpool_take(V9X_VBPOOL *pool, v9x_u32 bytes)
{
    v9x_u32 rounded = v9x_vbpool_round(bytes);
    v9x_u32 index;
    v9x_u32 at;

    if (rounded == 0ul) {
        return V9X_VBPOOL_NONE;
    }
    for (index = 0ul; index < pool->block_count; ++index) {
        V9X_VBPOOL_BLOCK *block = &pool->blocks[index];

        if (block->state != V9X_VBPOOL_FREE || block->bytes < rounded) {
            continue;
        }
        if (block->bytes > rounded) {
            /* The rest stays a free block after it: one more entry. */
            if (pool->block_count >= V9X_VBPOOL_BLOCKS) {
                continue;
            }
            for (at = pool->block_count; at > index + 1ul; --at) {
                pool->blocks[at] = pool->blocks[at - 1ul];
            }
            ++pool->block_count;
            pool->blocks[index + 1ul].offset = block->offset + rounded;
            pool->blocks[index + 1ul].bytes = block->bytes - rounded;
            pool->blocks[index + 1ul].stamp = 0ul;
            pool->blocks[index + 1ul].state = V9X_VBPOOL_FREE;
            block->bytes = rounded;
        }
        block->state = V9X_VBPOOL_LIVE;
        block->stamp = 0ul;
        return block->offset;
    }
    return V9X_VBPOOL_NONE;
}

/* The live block at offset leaves use: free now when nothing submitted
 * reads it, else retired until stamp passes. */
static void v9x_vbpool_release(V9X_VBPOOL *pool, v9x_u32 offset,
                               v9x_u32 read, v9x_u32 stamp)
{
    v9x_u32 index;

    for (index = 0ul; index < pool->block_count; ++index) {
        V9X_VBPOOL_BLOCK *block = &pool->blocks[index];

        if (block->offset != offset || block->state != V9X_VBPOOL_LIVE) {
            continue;
        }
        if (read != 0ul) {
            block->state = V9X_VBPOOL_RETIRED;
            block->stamp = stamp;
            return;
        }
        block->state = V9X_VBPOOL_FREE;
        v9x_vbpool_join(pool, index);
        return;
    }
}

static v9x_u32 v9x_vbpool_home(v9x_u32 handle)
{
    return handle & (V9X_VBPOOL_BUFFERS - 1ul);
}

/* The slot index holding process and handle, or NONE. */
static v9x_u32 v9x_vbpool_slot(const V9X_VBPOOL *pool, v9x_u32 process,
                               v9x_u32 handle)
{
    v9x_u32 at = v9x_vbpool_home(handle);
    v9x_u32 probes;

    for (probes = 0ul; probes < V9X_VBPOOL_BUFFERS; ++probes) {
        const V9X_VBPOOL_BUFFER *buffer = &pool->buffers[at];

        if (buffer->slot == V9X_VBPOOL_SLOT_EMPTY) {
            return V9X_VBPOOL_NONE;
        }
        if (buffer->slot == V9X_VBPOOL_SLOT_USED &&
            buffer->handle == handle && buffer->process == process) {
            return at;
        }
        at = (at + 1ul) & (V9X_VBPOOL_BUFFERS - 1ul);
    }
    return V9X_VBPOOL_NONE;
}

const V9X_VBPOOL_BUFFER *v9x_vbpool_find(const V9X_VBPOOL *pool,
                                         v9x_u32 process, v9x_u32 handle)
{
    v9x_u32 at = v9x_vbpool_slot(pool, process, handle);

    if (at == V9X_VBPOOL_NONE) {
        return 0;
    }
    return &pool->buffers[at];
}

v9x_u16 v9x_vbpool_create(V9X_VBPOOL *pool, v9x_u32 process,
                          v9x_u32 handle, v9x_u32 bytes, v9x_u32 completed,
                          v9x_u32 *offset)
{
    V9X_VBPOOL_BUFFER *buffer;
    v9x_u32 at;
    v9x_u32 probes;
    v9x_u32 place;

    if (bytes == 0ul || pool->buffer_count >= V9X_VBPOOL_BUFFERS ||
        v9x_vbpool_slot(pool, process, handle) != V9X_VBPOOL_NONE) {
        return V9X_FALSE;
    }
    /* Reclaimed first, so passed blocks are used again before fresh
     * space: the buffers stay packed at the span's start. Creates and
     * renames are rare beside draws, which never walk the blocks. */
    v9x_vbpool_reclaim(pool, completed);
    place = v9x_vbpool_take(pool, bytes);
    if (place == V9X_VBPOOL_NONE) {
        return V9X_FALSE;
    }

    /* buffer_count is below the table's size, so a slot not in use is
     * reached within it. */
    at = v9x_vbpool_home(handle);
    for (probes = 0ul; probes < V9X_VBPOOL_BUFFERS; ++probes) {
        if (pool->buffers[at].slot != V9X_VBPOOL_SLOT_USED) {
            break;
        }
        at = (at + 1ul) & (V9X_VBPOOL_BUFFERS - 1ul);
    }
    buffer = &pool->buffers[at];
    buffer->slot = V9X_VBPOOL_SLOT_USED;
    buffer->process = process;
    buffer->handle = handle;
    buffer->bytes = bytes;
    buffer->offset = place;
    buffer->version = 0ul;
    buffer->last_use = 0ul;
    buffer->read = 0ul;
    buffer->cached = 0ul;
    buffer->cpu_read = 0ul;
    buffer->shader_read = 0ul;
    ++pool->buffer_count;
    *offset = place;
    return V9X_TRUE;
}

v9x_u16 v9x_vbpool_used(V9X_VBPOOL *pool, v9x_u32 process, v9x_u32 handle,
                        v9x_u32 stamp)
{
    v9x_u32 at = v9x_vbpool_slot(pool, process, handle);

    if (at == V9X_VBPOOL_NONE) {
        return V9X_FALSE;
    }
    pool->buffers[at].last_use = stamp;
    pool->buffers[at].read = 1ul;
    return V9X_TRUE;
}

v9x_u32 v9x_vbpool_lock(V9X_VBPOOL *pool, v9x_u32 process, v9x_u32 handle,
                        v9x_u32 flags, v9x_u32 completed, v9x_u32 *offset,
                        v9x_u32 *wait_stamp)
{
    V9X_VBPOOL_BUFFER *buffer;
    v9x_u32 at = v9x_vbpool_slot(pool, process, handle);
    v9x_u32 place;

    if (at == V9X_VBPOOL_NONE) {
        return V9X_VBPOOL_UNKNOWN;
    }
    buffer = &pool->buffers[at];

    /* In cached memory: no submitted draw reads it. */
    if (buffer->cached != 0ul) {
        ++buffer->version;
        *offset = buffer->offset;
        return V9X_VBPOOL_READY;
    }

    /* The application promises not to write what is in flight. Checked
     * first: the runtime may send both flags, and NOOVERWRITE is the
     * stronger promise. */
    if ((flags & V9X_VBPOOL_LOCK_NOOVERWRITE) != 0ul) {
        ++buffer->version;
        *offset = buffer->offset;
        return V9X_VBPOOL_READY;
    }

    /* Nothing submitted reads it any more: in place. */
    if (buffer->read == 0ul ||
        v9x_vbpool_passed(completed, buffer->last_use) == V9X_TRUE) {
        buffer->read = 0ul;
        ++buffer->version;
        *offset = buffer->offset;
        return V9X_VBPOOL_READY;
    }

    /* DISCARD with the GPU busy: a new block, the old one retired under
     * its reader. With no room even after reclaiming, wait for the
     * reader and write in place, as a plain lock does. */
    if ((flags & V9X_VBPOOL_LOCK_DISCARD) != 0ul) {
        v9x_vbpool_reclaim(pool, completed);
        place = v9x_vbpool_take(pool, buffer->bytes);
        if (place != V9X_VBPOOL_NONE) {
            v9x_vbpool_release(pool, buffer->offset, 1ul, buffer->last_use);
            buffer->offset = place;
            buffer->read = 0ul;
            ++buffer->version;
            *offset = place;
            return V9X_VBPOOL_READY;
        }
    }

    *wait_stamp = buffer->last_use;
    return V9X_VBPOOL_WAIT;
}

void v9x_vbpool_cpu_read(V9X_VBPOOL *pool, v9x_u32 process,
                         v9x_u32 handle)
{
    v9x_u32 at = v9x_vbpool_slot(pool, process, handle);

    if (at != V9X_VBPOOL_NONE) {
        pool->buffers[at].cpu_read = 1ul;
    }
}

void v9x_vbpool_shader_read(V9X_VBPOOL *pool, v9x_u32 process,
                            v9x_u32 handle)
{
    v9x_u32 at = v9x_vbpool_slot(pool, process, handle);

    if (at != V9X_VBPOOL_NONE) {
        pool->buffers[at].shader_read = 1ul;
    }
}

v9x_u32 v9x_vbpool_move(const V9X_VBPOOL *pool, v9x_u32 process,
                        v9x_u32 handle, v9x_u32 flags)
{
    const V9X_VBPOOL_BUFFER *buffer = v9x_vbpool_find(pool, process, handle);

    /* NOOVERWRITE with it keeps what is there, as v9x_vbpool_lock reads
     * the pair. */
    if (buffer == 0 || (flags & V9X_VBPOOL_LOCK_DISCARD) == 0ul ||
        (flags & V9X_VBPOOL_LOCK_NOOVERWRITE) != 0ul) {
        return V9X_VBPOOL_STAY;
    }
    if (buffer->cached != 0ul) {
        return buffer->shader_read != 0ul ? V9X_VBPOOL_TO_SPAN
                                          : V9X_VBPOOL_STAY;
    }
    return buffer->cpu_read != 0ul && buffer->shader_read == 0ul
               ? V9X_VBPOOL_TO_CACHED : V9X_VBPOOL_STAY;
}

void v9x_vbpool_set_cached(V9X_VBPOOL *pool, v9x_u32 process,
                           v9x_u32 handle, v9x_u32 address)
{
    v9x_u32 at = v9x_vbpool_slot(pool, process, handle);

    if (at != V9X_VBPOOL_NONE) {
        pool->buffers[at].cached = address;
    }
}

/* The buffer in slot at leaves the table and its block leaves use. */
static void v9x_vbpool_remove(V9X_VBPOOL *pool, v9x_u32 at)
{
    V9X_VBPOOL_BUFFER *buffer = &pool->buffers[at];

    v9x_vbpool_release(pool, buffer->offset, buffer->read,
                       buffer->last_use);
    buffer->slot = V9X_VBPOOL_SLOT_DELETED;
    --pool->buffer_count;
}

v9x_u16 v9x_vbpool_destroy(V9X_VBPOOL *pool, v9x_u32 process,
                           v9x_u32 handle)
{
    v9x_u32 at = v9x_vbpool_slot(pool, process, handle);

    if (at == V9X_VBPOOL_NONE) {
        return V9X_FALSE;
    }
    v9x_vbpool_remove(pool, at);
    return V9X_TRUE;
}

void v9x_vbpool_drop_process(V9X_VBPOOL *pool, v9x_u32 process)
{
    v9x_u32 at;

    for (at = 0ul; at < V9X_VBPOOL_BUFFERS; ++at) {
        if (pool->buffers[at].slot == V9X_VBPOOL_SLOT_USED &&
            pool->buffers[at].process == process) {
            v9x_vbpool_remove(pool, at);
        }
    }
}
