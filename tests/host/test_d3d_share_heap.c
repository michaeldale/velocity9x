/*
 * The texture storage shared with VelocityCore's workers
 * (src\display32\d3d\d3d_share_heap.c): blocks never overlap or leave their
 * chunk, freed room is used again and joined, and foreign memory is left alone.
 */
#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_share_heap.h"

static unsigned int share_failures;

#define HCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++share_failures; \
    } \
} while (0)

#define SHARE_BYTES 8192u
static double share_memory[2][SHARE_BYTES / sizeof(double)];

static v9x_u8 *share_chunk(unsigned int index)
{
    v9x_u8 *base = (v9x_u8 *)share_memory[index];

    return base + ((V9X_SHARE_HEAP_ALIGN -
                    ((v9x_u32)(size_t)base & (V9X_SHARE_HEAP_ALIGN - 1ul))) &
                   (V9X_SHARE_HEAP_ALIGN - 1ul));
}

#define SHARE_USED (SHARE_BYTES - 16u)

static void test_refusals(void)
{
    V9X_SHARE_HEAP heap;
    v9x_u8 *base = share_chunk(0u);
    unsigned int index;

    memset(&heap, 0, sizeof(heap));
    HCHECK(v9x_share_heap_alloc(&heap, 16ul) == 0);
    HCHECK(v9x_share_heap_free(&heap, base) == 0);
    HCHECK(v9x_share_heap_add(&heap, 0, SHARE_USED) == 0);
    HCHECK(v9x_share_heap_add(&heap, base + 4, SHARE_USED - 16u) == 0);
    HCHECK(v9x_share_heap_add(&heap, base, 8ul) == 0);
    HCHECK(heap.chunks == 0ul);
    for (index = 0u; index < V9X_SHARE_HEAP_CHUNKS; ++index) {
        HCHECK(v9x_share_heap_add(&heap, base + index * 64u, 64ul) != 0);
    }
    HCHECK(v9x_share_heap_add(&heap, base + 1024, 64ul) == 0);

    HCHECK(v9x_share_heap_room(0ul) == 0ul);
    HCHECK(v9x_share_heap_room(1ul) >= 17ul);
    HCHECK(v9x_share_heap_room(1ul) % V9X_SHARE_HEAP_ALIGN == 0ul);
    HCHECK(v9x_share_heap_room(0xfffffff0ul) == 0ul);
    HCHECK(v9x_share_heap_room(0xfffffffful) == 0ul);
}

static void test_exact_fit_and_reuse(void)
{
    V9X_SHARE_HEAP heap;
    void *a;
    void *b;
    void *c;

    memset(&heap, 0, sizeof(heap));
    HCHECK(v9x_share_heap_add(&heap, share_chunk(0u),
                              v9x_share_heap_room(100ul) * 3ul) != 0);
    HCHECK(v9x_share_heap_alloc(&heap, 0ul) == 0);
    a = v9x_share_heap_alloc(&heap, 100ul);
    b = v9x_share_heap_alloc(&heap, 100ul);
    c = v9x_share_heap_alloc(&heap, 100ul);
    HCHECK(a != 0 && b != 0 && c != 0);
    HCHECK(((v9x_u32)(size_t)a & (V9X_SHARE_HEAP_ALIGN - 1ul)) == 0ul);
    HCHECK(v9x_share_heap_alloc(&heap, 1ul) == 0);
    /* The middle one's room, and no more than it. */
    HCHECK(v9x_share_heap_free(&heap, b) != 0);
    HCHECK(v9x_share_heap_alloc(&heap, 150ul) == 0);
    HCHECK(v9x_share_heap_alloc(&heap, 100ul) == b);
    /* Two neighbours, freed in either order, serve one larger. */
    HCHECK(v9x_share_heap_free(&heap, b) != 0);
    HCHECK(v9x_share_heap_free(&heap, a) != 0);
    HCHECK(v9x_share_heap_alloc(&heap, 200ul) == a);
    HCHECK(v9x_share_heap_free(&heap, a) != 0);
    HCHECK(v9x_share_heap_free(&heap, c) != 0);
    HCHECK(v9x_share_heap_alloc(&heap, 320ul) == a);
}

static void test_foreign_memory(void)
{
    V9X_SHARE_HEAP heap;
    v9x_u8 *base = share_chunk(0u);
    int outside;

    memset(&heap, 0, sizeof(heap));
    HCHECK(v9x_share_heap_add(&heap, base, 256ul) != 0);
    HCHECK(v9x_share_heap_holds(&heap, base) != 0);
    HCHECK(v9x_share_heap_holds(&heap, base + 255) != 0);
    HCHECK(v9x_share_heap_holds(&heap, base + 256) == 0);
    HCHECK(v9x_share_heap_holds(&heap, &outside) == 0);
    HCHECK(v9x_share_heap_holds(&heap, 0) == 0);
    HCHECK(v9x_share_heap_free(&heap, &outside) == 0);
    HCHECK(v9x_share_heap_free(&heap, 0) == 0);
    /* A second chunk is searched when the first is full. */
    HCHECK(v9x_share_heap_add(&heap, share_chunk(1u), SHARE_USED) != 0);
    {
        v9x_u8 *large = (v9x_u8 *)v9x_share_heap_alloc(&heap, 4000ul);

        HCHECK(large >= share_chunk(1u) &&
               large + 4000 <= share_chunk(1u) + SHARE_USED);
        HCHECK(v9x_share_heap_free(&heap, large) != 0);
    }
}

/* A long run of sizes and frees in no order: each block is filled with its own
 * number, and must still hold it when it is freed. At the end all the room is
 * one block again. */
#define SHARE_SLOTS 40u
static void test_many_blocks(void)
{
    V9X_SHARE_HEAP heap;
    v9x_u8 *slot[SHARE_SLOTS];
    v9x_u32 size[SHARE_SLOTS];
    v9x_u32 seed = 12345ul;
    unsigned int served = 0u;
    unsigned int turn;
    unsigned int index;
    v9x_u32 at;

    memset(&heap, 0, sizeof(heap));
    memset(slot, 0, sizeof(slot));
    HCHECK(v9x_share_heap_add(&heap, share_chunk(0u), SHARE_USED) != 0);
    for (turn = 0u; turn < 20000u; ++turn) {
        seed = seed * 1103515245ul + 12345ul;
        index = (unsigned int)((seed >> 16) % SHARE_SLOTS);
        if (slot[index] == 0) {
            size[index] = (seed >> 8) % 700ul + 1ul;
            slot[index] = (v9x_u8 *)v9x_share_heap_alloc(&heap, size[index]);
            if (slot[index] != 0) {
                ++served;
                HCHECK(slot[index] >= share_chunk(0u) &&
                       slot[index] + size[index] <=
                           share_chunk(0u) + SHARE_USED);
                memset(slot[index], (int)(index + 1u), size[index]);
            }
        } else {
            for (at = 0ul; at < size[index]; ++at) {
                if (slot[index][at] != (v9x_u8)(index + 1u)) {
                    HCHECK(!"a block was written by another");
                    return;
                }
            }
            HCHECK(v9x_share_heap_free(&heap, slot[index]) != 0);
            slot[index] = 0;
        }
    }
    HCHECK(served > 5000u);
    for (index = 0u; index < SHARE_SLOTS; ++index) {
        if (slot[index] != 0) {
            (void)v9x_share_heap_free(&heap, slot[index]);
        }
    }
    HCHECK(v9x_share_heap_alloc(&heap, SHARE_USED - 16u) != 0);
}

unsigned int v9x_run_d3d_share_heap_tests(void)
{
    test_refusals();
    test_exact_fit_and_reuse();
    test_foreign_memory();
    test_many_blocks();
    return share_failures;
}
