/*
 * The Gen3 vertex arena (velocity9x\i9xx_vbuf.h): where it is, and which of
 * it the chip has finished with. Arithmetic only; the caller maps it, reads
 * the stored sequence, and waits. 32-bit HAL and host tests only.
 */
#include "velocity9x/i9xx_vbuf.h"
#include "velocity9x/intel_gma.h"

#if V9X_I9XX_TWO_UNITS

v9x_u16 v9x_i9xx_arena_place(v9x_u32 pool_offset, v9x_u32 heap_bytes,
                             v9x_u32 *offset, v9x_u32 *bytes)
{
    if (offset == 0 || bytes == 0) {
        return V9X_FALSE;
    }
    *offset = 0ul;
    *bytes = 0ul;

    /* The published size is the only thing that crosses from the 16-bit
     * side, and this one value of it says the arena is there: a pool is
     * sized to a whole 8, 16 or 32 MiB unless the mapping cuts it short,
     * and one cut to exactly this ends where the mapping does. */
    if (pool_offset == 0ul ||
        heap_bytes != V9X_I9XX_POOL_HEAP_BYTES(V9X_I9XX_ARENA_POOL_BYTES) ||
        pool_offset > V9X_I9XX_ARENA_MAPPED_BYTES -
                          V9X_I9XX_ARENA_POOL_BYTES) {
        return V9X_FALSE;
    }
    *offset = pool_offset + heap_bytes;
    *bytes = V9X_I9XX_ARENA_BYTES;
    return V9X_TRUE;
}

void v9x_i9xx_arena_init(struct v9x_i9xx_arena *arena, v9x_u32 offset,
                         v9x_u32 bytes)
{
    arena->offset = offset;
    arena->bytes = bytes > V9X_I9XX_ARENA_TAIL_BYTES
                       ? bytes - V9X_I9XX_ARENA_TAIL_BYTES : 0ul;
    arena->next = 0ul;
    arena->oldest = 0ul;
    arena->held = 0ul;
    arena->reserved_start = 0ul;
    arena->reserved_end = 0ul;
}

v9x_status v9x_i9xx_arena_reserve(struct v9x_i9xx_arena *arena,
                                  v9x_u32 observed, v9x_u32 bytes,
                                  v9x_u32 *offset, v9x_u32 *wait_for)
{
    v9x_u32 start;
    v9x_u32 front;

    *offset = 0ul;
    *wait_for = 0ul;
    arena->reserved_start = 0ul;
    arena->reserved_end = 0ul;
    if (bytes == 0ul || bytes > arena->bytes) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }

    while (arena->held != 0ul &&
           v9x_i9xx_sequence_reached(
               observed, arena->region[arena->oldest].sequence) !=
               V9X_FALSE) {
        arena->oldest = (arena->oldest + 1ul) % V9X_I9XX_ARENA_REGIONS;
        --arena->held;
    }
    if (arena->held == 0ul) {
        arena->next = 0ul;
    }

    start = (arena->next + V9X_I9XX_ARENA_ALIGN - 1ul) &
            ~(V9X_I9XX_ARENA_ALIGN - 1ul);
    if (arena->held != 0ul) {
        front = arena->region[arena->oldest].start;
        if (arena->next > front) {
            /* What is held lies in one piece: after it, or before it. */
            if (start > arena->bytes || bytes > arena->bytes - start) {
                start = 0ul;
                if (bytes > front) {
                    *wait_for = arena->region[arena->oldest].sequence;
                }
            }
        } else if (start > front || bytes > front - start) {
            /* Wrapped: only the gap up to the oldest is free, and next
             * equal to front is a full arena, not an empty one. */
            *wait_for = arena->region[arena->oldest].sequence;
        }
        if (arena->held == V9X_I9XX_ARENA_REGIONS) {
            *wait_for = arena->region[arena->oldest].sequence;
        }
        if (*wait_for != 0ul) {
            return V9X_STATUS_INSUFFICIENT_MEMORY;
        }
    }

    arena->reserved_start = start;
    arena->reserved_end = start + bytes;
    *offset = arena->offset + start;
    return V9X_STATUS_OK;
}

void v9x_i9xx_arena_commit(struct v9x_i9xx_arena *arena, v9x_u32 sequence)
{
    struct v9x_i9xx_arena_region *region;

    if (arena->reserved_end == 0ul ||
        arena->held >= V9X_I9XX_ARENA_REGIONS) {
        return;
    }
    region = &arena->region[(arena->oldest + arena->held) %
                            V9X_I9XX_ARENA_REGIONS];
    region->start = arena->reserved_start;
    region->end = arena->reserved_end;
    region->sequence = sequence;
    arena->next = arena->reserved_end;
    ++arena->held;
    arena->reserved_start = 0ul;
    arena->reserved_end = 0ul;
}

void v9x_i9xx_wait_begin(struct v9x_i9xx_wait *wait)
{
    wait->still = 0ul;
    wait->total = 0ul;
}

v9x_u16 v9x_i9xx_wait_stopped(struct v9x_i9xx_wait *wait, v9x_u32 observed,
                              v9x_u32 polls, v9x_u32 limit)
{
    wait->total += polls;
    wait->still += polls;
    if (observed != wait->seen) {
        wait->seen = observed;
        wait->still = 0ul;
    }
    return wait->still >= limit ? V9X_TRUE : V9X_FALSE;
}

#endif /* V9X_I9XX_TWO_UNITS */
