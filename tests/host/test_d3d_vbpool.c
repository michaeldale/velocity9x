/*
 * Tests for the resident buffer pool (src\display32\d3d\d3d_vbpool.c,
 * step 2 of docs\plans\ati-gcn-resident-vertex-buffers.md).
 *
 * The cases that matter: a DISCARD lock while the GPU may read the buffer
 * moves it and leaves the old block alone until its reader passes; a
 * NOOVERWRITE lock never moves or waits; a plain lock waits; the block
 * space comes back and joins up; and two processes' equal handles are two
 * buffers. The sizes are the ones 3DMark03 asked for on the t630 (64 KiB
 * vertex buffers, 4 KiB index buffers, V9XEXB.LOG, 2026-12-22).
 */
#include <stdio.h>

#include "../../src/display32/d3d/d3d_vbpool.h"

static unsigned int vbpool_failures;

#define BCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #condition); \
        ++vbpool_failures; \
    } \
} while (0)

static V9X_VBPOOL pool;

#define PROC_A 0xFFF95F8Bul
#define PROC_B 0xFFF90001ul

static void test_create_and_find(void)
{
    v9x_u32 a = 1ul;
    v9x_u32 b = 1ul;
    const V9X_VBPOOL_BUFFER *buffer;

    v9x_vbpool_init(&pool, 0x00100000ul);
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 5ul, 0x10000ul, 0ul, &a) ==
           V9X_TRUE);
    BCHECK(a == 0ul);
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 6ul, 12ul, 0ul, &b) ==
           V9X_TRUE);
    BCHECK(b == 0x10000ul);
    /* The same handle twice, and nothing at all, are refused. */
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 5ul, 16ul, 0ul, &b) ==
           V9X_FALSE);
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 7ul, 0ul, 0ul, &b) ==
           V9X_FALSE);

    buffer = v9x_vbpool_find(&pool, PROC_A, 6ul);
    BCHECK(buffer != 0);
    if (buffer != 0) {
        BCHECK(buffer->bytes == 12ul);
        BCHECK(buffer->offset == 0x10000ul);
    }
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 7ul) == 0);
    /* Another process's handle 5 is another buffer. */
    BCHECK(v9x_vbpool_find(&pool, PROC_B, 5ul) == 0);
    BCHECK(v9x_vbpool_create(&pool, PROC_B, 5ul, 16ul, 0ul, &b) ==
           V9X_TRUE);
    BCHECK(b == 0x10100ul);
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 5ul)->offset == 0ul);
}

static void test_lock_idle(void)
{
    v9x_u32 at = 1ul;
    v9x_u32 wait = 0ul;
    v9x_u32 version;

    v9x_vbpool_init(&pool, 0x00100000ul);
    (void)v9x_vbpool_create(&pool, PROC_A, 5ul, 0x10000ul, 0ul, &at);
    version = v9x_vbpool_find(&pool, PROC_A, 5ul)->version;

    /* Never read: written in place under any flags. */
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 5ul, 0ul, 0ul, &at, &wait) ==
           V9X_VBPOOL_READY);
    BCHECK(at == 0ul);
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 5ul)->version != version);

    /* Read under 10, and the GPU has passed 10: in place again. */
    BCHECK(v9x_vbpool_used(&pool, PROC_A, 5ul, 10ul) == V9X_TRUE);
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 5ul, V9X_VBPOOL_LOCK_DISCARD,
                           10ul, &at, &wait) == V9X_VBPOOL_READY);
    BCHECK(at == 0ul);
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 9ul, 0ul, 10ul, &at, &wait) ==
           V9X_VBPOOL_UNKNOWN);
    BCHECK(v9x_vbpool_used(&pool, PROC_A, 9ul, 10ul) == V9X_FALSE);
}

static void test_lock_busy(void)
{
    v9x_u32 at = 0ul;
    v9x_u32 old;
    v9x_u32 wait = 0ul;
    v9x_u32 fresh = 0ul;

    v9x_vbpool_init(&pool, 0x00100000ul);
    (void)v9x_vbpool_create(&pool, PROC_A, 5ul, 0x10000ul, 0ul, &at);
    old = at;
    (void)v9x_vbpool_used(&pool, PROC_A, 5ul, 20ul);

    /* A plain lock while the GPU may read it waits for its reader. */
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 5ul, 0ul, 19ul, &at, &wait) ==
           V9X_VBPOOL_WAIT);
    BCHECK(wait == 20ul);

    /* NOOVERWRITE writes in place without waiting. */
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 5ul,
                           V9X_VBPOOL_LOCK_NOOVERWRITE, 19ul, &at, &wait) ==
           V9X_VBPOOL_READY);
    BCHECK(at == old);

    /* DISCARD moves it; the old block stays out of use until 20 passes. */
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 5ul, V9X_VBPOOL_LOCK_DISCARD,
                           19ul, &at, &wait) == V9X_VBPOOL_READY);
    BCHECK(at != old);
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 5ul)->offset == at);
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 5ul)->read == 0ul);
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 6ul, 0x10000ul, 19ul,
                             &fresh) == V9X_TRUE);
    BCHECK(fresh != old);

    /* Once 20 has passed, the old block is given out again. */
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 7ul, 0x10000ul, 20ul,
                             &fresh) == V9X_TRUE);
    BCHECK(fresh == old);
}

static void test_discard_full(void)
{
    v9x_u32 at = 0ul;
    v9x_u32 wait = 0ul;

    /* Room for one 64 KiB buffer only: a DISCARD with the GPU busy has
     * nowhere to rename to, and waits instead. */
    v9x_vbpool_init(&pool, 0x10000ul);
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 5ul, 0x10000ul, 0ul, &at) ==
           V9X_TRUE);
    (void)v9x_vbpool_used(&pool, PROC_A, 5ul, 30ul);
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 5ul, V9X_VBPOOL_LOCK_DISCARD,
                           29ul, &at, &wait) == V9X_VBPOOL_WAIT);
    BCHECK(wait == 30ul);
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 5ul, V9X_VBPOOL_LOCK_DISCARD,
                           30ul, &at, &wait) == V9X_VBPOOL_READY);
    BCHECK(at == 0ul);
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 6ul, 4ul, 30ul, &at) ==
           V9X_FALSE);
}

static void test_destroy_and_join(void)
{
    v9x_u32 at = 0ul;
    v9x_u32 handle;

    /* Four 64 KiB buffers fill 256 KiB. */
    v9x_vbpool_init(&pool, 0x40000ul);
    for (handle = 1ul; handle <= 4ul; ++handle) {
        BCHECK(v9x_vbpool_create(&pool, PROC_A, handle, 0x10000ul, 0ul,
                                 &at) == V9X_TRUE);
    }
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 5ul, 4ul, 0ul, &at) ==
           V9X_FALSE);

    /* Buffers 2 and 3 go; 2 was read under 40. */
    (void)v9x_vbpool_used(&pool, PROC_A, 2ul, 40ul);
    BCHECK(v9x_vbpool_destroy(&pool, PROC_A, 2ul) == V9X_TRUE);
    BCHECK(v9x_vbpool_destroy(&pool, PROC_A, 3ul) == V9X_TRUE);
    BCHECK(v9x_vbpool_destroy(&pool, PROC_A, 3ul) == V9X_FALSE);
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 2ul) == 0);

    /* Before 40 passes only 3's block is free: 128 KiB will not fit. */
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 6ul, 0x20000ul, 39ul, &at) ==
           V9X_FALSE);
    /* After, 2's and 3's blocks join into one. */
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 6ul, 0x20000ul, 40ul, &at) ==
           V9X_TRUE);
    BCHECK(at == 0x10000ul);
    /* A handle destroyed and created again is found past the slot it
     * left. */
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 4ul) != 0);
}

static void test_drop_process(void)
{
    v9x_u32 at = 0ul;

    v9x_vbpool_init(&pool, 0x40000ul);
    (void)v9x_vbpool_create(&pool, PROC_A, 1ul, 0x20000ul, 0ul, &at);
    (void)v9x_vbpool_create(&pool, PROC_B, 1ul, 0x10000ul, 0ul, &at);
    (void)v9x_vbpool_create(&pool, PROC_A, 2ul, 0x10000ul, 0ul, &at);
    v9x_vbpool_drop_process(&pool, PROC_A);
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 1ul) == 0);
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 2ul) == 0);
    BCHECK(v9x_vbpool_find(&pool, PROC_B, 1ul) != 0);
    BCHECK(v9x_vbpool_create(&pool, PROC_B, 2ul, 0x20000ul, 0ul, &at) ==
           V9X_TRUE);
    BCHECK(at == 0ul);
}

static void test_forget_stamps(void)
{
    v9x_u32 at = 0ul;
    v9x_u32 wait = 0ul;
    v9x_u32 old;

    /* The engine restarted: stamps begin again at small numbers, so a
     * block retired under 500 must not wait for 500 to come round. */
    v9x_vbpool_init(&pool, 0x20000ul);
    (void)v9x_vbpool_create(&pool, PROC_A, 5ul, 0x10000ul, 0ul, &at);
    old = at;
    (void)v9x_vbpool_used(&pool, PROC_A, 5ul, 500ul);
    (void)v9x_vbpool_lock(&pool, PROC_A, 5ul, V9X_VBPOOL_LOCK_DISCARD,
                          499ul, &at, &wait);
    (void)v9x_vbpool_used(&pool, PROC_A, 5ul, 501ul);
    v9x_vbpool_forget_stamps(&pool);
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 5ul, 0ul, 1ul, &at, &wait) ==
           V9X_VBPOOL_READY);
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 6ul, 0x10000ul, 1ul, &at) ==
           V9X_TRUE);
    BCHECK(at == old);
}

static void test_stamp_wrap(void)
{
    BCHECK(v9x_vbpool_passed(5ul, 5ul) == V9X_TRUE);
    BCHECK(v9x_vbpool_passed(4ul, 5ul) == V9X_FALSE);
    BCHECK(v9x_vbpool_passed(2ul, 0xFFFFFFF0ul) == V9X_TRUE);
    BCHECK(v9x_vbpool_passed(0xFFFFFFF0ul, 2ul) == V9X_FALSE);
}

static void test_many_buffers(void)
{
    v9x_u32 at = 0ul;
    v9x_u32 handle;
    v9x_u32 made = 0ul;

    /* Small buffers by the slot count: each found again, and the one
     * past the table refused. Handles a table's length apart share a
     * home slot. */
    v9x_vbpool_init(&pool, 0x01000000ul);
    for (handle = 0ul; handle < V9X_VBPOOL_BUFFERS; ++handle) {
        if (v9x_vbpool_create(&pool, PROC_A,
                              handle * V9X_VBPOOL_BUFFERS + 3ul, 12ul, 0ul,
                              &at) == V9X_TRUE) {
            ++made;
        }
    }
    BCHECK(made == V9X_VBPOOL_BUFFERS);
    /* AquaMark 3 was refused 102 at 1,024. */
    BCHECK(made > 1126ul);
    BCHECK(v9x_vbpool_find(&pool, PROC_A,
                           (V9X_VBPOOL_BUFFERS - 1ul) * V9X_VBPOOL_BUFFERS +
                               3ul) != 0);
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 1ul, 12ul, 0ul, &at) ==
           V9X_FALSE);
}

/*
 * Where a buffer lives: moved to cached memory only at a DISCARD lock and
 * only once the CPU has read it, never when a vertex shader draw reads it,
 * and back to its own block when one starts to. A cached buffer's lock
 * never waits, though a draw of its block is still in flight.
 */
static void test_cached(void)
{
    v9x_u32 at = 0ul;
    v9x_u32 block = 0ul;
    v9x_u32 wait = 0ul;

    v9x_vbpool_init(&pool, 0x10000ul);
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 7ul, 0x1000ul, 0ul, &block) ==
           V9X_TRUE);
    BCHECK(v9x_vbpool_move(&pool, PROC_A, 7ul, V9X_VBPOOL_LOCK_DISCARD) ==
           V9X_VBPOOL_STAY);
    v9x_vbpool_cpu_read(&pool, PROC_A, 7ul);
    BCHECK(v9x_vbpool_move(&pool, PROC_A, 7ul, 0ul) == V9X_VBPOOL_STAY);
    BCHECK(v9x_vbpool_move(&pool, PROC_A, 7ul,
                           V9X_VBPOOL_LOCK_NOOVERWRITE) == V9X_VBPOOL_STAY);
    BCHECK(v9x_vbpool_move(&pool, PROC_A, 7ul,
                           V9X_VBPOOL_LOCK_DISCARD |
                               V9X_VBPOOL_LOCK_NOOVERWRITE) ==
           V9X_VBPOOL_STAY);
    BCHECK(v9x_vbpool_move(&pool, PROC_A, 7ul, V9X_VBPOOL_LOCK_DISCARD) ==
           V9X_VBPOOL_TO_CACHED);
    BCHECK(v9x_vbpool_move(&pool, PROC_B, 7ul, V9X_VBPOOL_LOCK_DISCARD) ==
           V9X_VBPOOL_STAY);

    (void)v9x_vbpool_used(&pool, PROC_A, 7ul, 9ul);
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 7ul, 0ul, 8ul, &at, &wait) ==
           V9X_VBPOOL_WAIT);
    v9x_vbpool_set_cached(&pool, PROC_A, 7ul, 0x00401000ul);
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 7ul)->cached == 0x00401000ul);
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 7ul, 0ul, 8ul, &at, &wait) ==
           V9X_VBPOOL_READY);
    BCHECK(v9x_vbpool_move(&pool, PROC_A, 7ul, V9X_VBPOOL_LOCK_DISCARD) ==
           V9X_VBPOOL_STAY);

    /* A vertex shader draw wants it: back, still under its old reader. */
    v9x_vbpool_shader_read(&pool, PROC_A, 7ul);
    BCHECK(v9x_vbpool_move(&pool, PROC_A, 7ul, 0ul) == V9X_VBPOOL_STAY);
    BCHECK(v9x_vbpool_move(&pool, PROC_A, 7ul, V9X_VBPOOL_LOCK_DISCARD) ==
           V9X_VBPOOL_TO_SPAN);
    v9x_vbpool_set_cached(&pool, PROC_A, 7ul, 0ul);
    BCHECK(v9x_vbpool_lock(&pool, PROC_A, 7ul, V9X_VBPOOL_LOCK_DISCARD, 8ul,
                           &at, &wait) == V9X_VBPOOL_READY);
    BCHECK(at != block);
    BCHECK(v9x_vbpool_move(&pool, PROC_A, 7ul, V9X_VBPOOL_LOCK_DISCARD) ==
           V9X_VBPOOL_STAY);

    /* The slot used again starts afresh. */
    v9x_vbpool_set_cached(&pool, PROC_A, 7ul, 0x00401000ul);
    BCHECK(v9x_vbpool_destroy(&pool, PROC_A, 7ul) == V9X_TRUE);
    BCHECK(v9x_vbpool_create(&pool, PROC_A, 7ul, 0x1000ul, 9ul, &at) ==
           V9X_TRUE);
    BCHECK(v9x_vbpool_find(&pool, PROC_A, 7ul)->cached == 0ul);
    BCHECK(v9x_vbpool_move(&pool, PROC_A, 7ul, V9X_VBPOOL_LOCK_DISCARD) ==
           V9X_VBPOOL_STAY);
}

unsigned int v9x_run_d3d_vbpool_tests(void)
{
    vbpool_failures = 0u;
    test_create_and_find();
    test_lock_idle();
    test_lock_busy();
    test_discard_full();
    test_destroy_and_join();
    test_drop_process();
    test_forget_stamps();
    test_stamp_wrap();
    test_many_buffers();
    test_cached();
    return vbpool_failures;
}
