/* Texture storage in a few large chunks; see d3d_share_heap.h. */
#include "d3d_share_heap.h"

/* In front of every block, free or not; the next one's follows its bytes. */
typedef struct v9x_share_block {
    v9x_u32 bytes;              /* with this header */
    v9x_u32 state;
    v9x_u32 rest[2];
} V9X_SHARE_BLOCK;

/* Not 0 and 1: free() checks the word before it believes the address. */
#define V9X_SHARE_BLOCK_FREE 0x45455246ul
#define V9X_SHARE_BLOCK_USED 0x44455355ul

typedef char v9x_share_heap_assert_block[
    sizeof(V9X_SHARE_BLOCK) == V9X_SHARE_HEAP_ALIGN ? 1 : -1];

v9x_u32 v9x_share_heap_room(v9x_u32 bytes)
{
    v9x_u32 extra = V9X_SHARE_HEAP_ALIGN * 2ul - 1ul;

    if (bytes == 0ul || bytes > 0xfffffffful - extra) {
        return 0ul;
    }
    return (bytes + extra) & ~(V9X_SHARE_HEAP_ALIGN - 1ul);
}

int v9x_share_heap_add(V9X_SHARE_HEAP *heap, void *base, v9x_u32 bytes)
{
    V9X_SHARE_CHUNK *chunk;
    V9X_SHARE_BLOCK *block = (V9X_SHARE_BLOCK *)base;

    bytes &= ~(V9X_SHARE_HEAP_ALIGN - 1ul);
    if (base == 0 || heap->chunks >= V9X_SHARE_HEAP_CHUNKS ||
        bytes < V9X_SHARE_HEAP_ALIGN * 2ul ||
        ((v9x_u32)((v9x_u8 *)base - (v9x_u8 *)0) &
         (V9X_SHARE_HEAP_ALIGN - 1ul)) != 0ul) {
        return 0;
    }
    block->bytes = bytes;
    block->state = V9X_SHARE_BLOCK_FREE;
    chunk = &heap->chunk[heap->chunks++];
    chunk->base = (v9x_u8 *)base;
    chunk->bytes = bytes;
    chunk->largest = bytes;
    return 1;
}

/* The first free block of a chunk with room, joining free neighbours on the
 * way: a freed block is only marked, and this is where it finds them. */
static void *v9x_share_chunk_alloc(V9X_SHARE_CHUNK *chunk, v9x_u32 room)
{
    v9x_u32 at = 0ul;
    v9x_u32 largest = 0ul;

    while (at < chunk->bytes) {
        V9X_SHARE_BLOCK *block = (V9X_SHARE_BLOCK *)(chunk->base + at);

        if (block->state != V9X_SHARE_BLOCK_FREE) {
            at += block->bytes;
            continue;
        }
        while (at + block->bytes < chunk->bytes) {
            const V9X_SHARE_BLOCK *next = (const V9X_SHARE_BLOCK *)
                (chunk->base + at + block->bytes);

            if (next->state != V9X_SHARE_BLOCK_FREE) {
                break;
            }
            block->bytes += next->bytes;
        }
        if (block->bytes >= room) {
            v9x_u32 left = block->bytes - room;

            /* A rest too small for a header and a byte stays with it. */
            if (left >= V9X_SHARE_HEAP_ALIGN * 2ul) {
                V9X_SHARE_BLOCK *rest = (V9X_SHARE_BLOCK *)
                    (chunk->base + at + room);

                rest->bytes = left;
                rest->state = V9X_SHARE_BLOCK_FREE;
                block->bytes = room;
            }
            block->state = V9X_SHARE_BLOCK_USED;
            return block + 1;
        }
        if (block->bytes > largest) {
            largest = block->bytes;
        }
        at += block->bytes;
    }
    chunk->largest = largest;
    return 0;
}

void *v9x_share_heap_alloc(V9X_SHARE_HEAP *heap, v9x_u32 bytes)
{
    v9x_u32 room = v9x_share_heap_room(bytes);
    v9x_u32 index;

    if (room == 0ul) {
        return 0;
    }
    for (index = 0ul; index < heap->chunks; ++index) {
        void *memory;

        if (heap->chunk[index].largest < room) {
            continue;
        }
        memory = v9x_share_chunk_alloc(&heap->chunk[index], room);
        if (memory != 0) {
            return memory;
        }
    }
    return 0;
}

static V9X_SHARE_CHUNK *v9x_share_heap_chunk(const V9X_SHARE_HEAP *heap,
                                             const void *memory)
{
    const v9x_u8 *at = (const v9x_u8 *)memory;
    v9x_u32 index;

    for (index = 0ul; index < heap->chunks; ++index) {
        const V9X_SHARE_CHUNK *chunk = &heap->chunk[index];

        if (at >= chunk->base && at < chunk->base + chunk->bytes) {
            return (V9X_SHARE_CHUNK *)chunk;
        }
    }
    return 0;
}

int v9x_share_heap_holds(const V9X_SHARE_HEAP *heap, const void *memory)
{
    return v9x_share_heap_chunk(heap, memory) != 0;
}

int v9x_share_heap_free(V9X_SHARE_HEAP *heap, void *memory)
{
    V9X_SHARE_CHUNK *chunk = v9x_share_heap_chunk(heap, memory);
    V9X_SHARE_BLOCK *block = (V9X_SHARE_BLOCK *)memory - 1;

    if (chunk == 0) {
        return 0;
    }
    /* The heap's address but no block of its: nothing is touched, and nobody
     * else owns it either. */
    if ((const v9x_u8 *)memory < chunk->base + V9X_SHARE_HEAP_ALIGN ||
        block->state != V9X_SHARE_BLOCK_USED) {
        return 1;
    }
    block->state = V9X_SHARE_BLOCK_FREE;
    /* Its free neighbours are not known here: any size may fit again. */
    chunk->largest = chunk->bytes;
    return 1;
}
