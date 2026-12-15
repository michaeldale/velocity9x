/* Pages for SVGA3D's memory objects; see velocity9x\svga3d_pool.h. */
#include "velocity9x/svga3d_pool.h"

#define V9X_SVGA3D_POOL_FULL_WORD 0xfffffffful

static void v9x_svga3d_pool_mark(struct v9x_svga3d_pool *pool, v9x_u32 first,
                                 v9x_u32 pages, v9x_u16 taken)
{
    v9x_u32 page;

    for (page = first; page < first + pages; ++page) {
        v9x_u32 bit = 1ul << (page % 32ul);

        if (taken != V9X_FALSE) {
            pool->taken[page / 32ul] |= bit;
        } else {
            pool->taken[page / 32ul] &= ~bit;
        }
    }
}

void v9x_svga3d_pool_init(struct v9x_svga3d_pool *pool, v9x_u32 pages,
                          v9x_u32 reserved)
{
    v9x_u32 index;

    if (pages > V9X_SVGA3D_POOL_PAGES_MAX) {
        pages = V9X_SVGA3D_POOL_PAGES_MAX;
    }
    if (reserved > pages) {
        reserved = pages;
    }
    for (index = 0ul; index < V9X_SVGA3D_POOL_WORDS; ++index) {
        pool->taken[index] = 0ul;
    }
    pool->pages = pages;
    pool->free_pages = pages - reserved;
    v9x_svga3d_pool_mark(pool, 0ul, reserved, V9X_TRUE);
}

v9x_u32 v9x_svga3d_pool_take(struct v9x_svga3d_pool *pool, v9x_u32 pages)
{
    v9x_u32 page = 0ul;
    v9x_u32 run = 0ul;

    if (pages == 0ul || pages > pool->free_pages) {
        return V9X_SVGA3D_POOL_NONE;
    }
    while (page < pool->pages) {
        v9x_u32 word = pool->taken[page / 32ul];

        if (word == V9X_SVGA3D_POOL_FULL_WORD) {
            /* Every page of the word is taken: on to the next word. */
            run = 0ul;
            page = (page / 32ul + 1ul) * 32ul;
            continue;
        }
        if ((word & (1ul << (page % 32ul))) != 0ul) {
            run = 0ul;
        } else {
            ++run;
        }
        ++page;
        if (run == pages) {
            v9x_svga3d_pool_mark(pool, page - run, pages, V9X_TRUE);
            pool->free_pages -= pages;
            return page - run;
        }
    }
    return V9X_SVGA3D_POOL_NONE;
}

void v9x_svga3d_pool_give(struct v9x_svga3d_pool *pool, v9x_u32 first,
                          v9x_u32 pages)
{
    if (first >= pool->pages || pages > pool->pages - first) {
        return;
    }
    v9x_svga3d_pool_mark(pool, first, pages, V9X_FALSE);
    pool->free_pages += pages;
}
