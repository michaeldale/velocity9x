/*
 * Whole pages out of one contiguous block of guest RAM, for SVGA3D's
 * memory objects (docs\plans\vm-family.md, Phase 5): first fit over a
 * bitmap, a bit a page, set when taken. Pure, so the host tests hold it.
 *
 * It knows nothing of the host: a page given back may still be named by a
 * command the host has not read, and the caller waits for that before it
 * writes the page again.
 */
#ifndef VELOCITY9X_SVGA3D_POOL_H
#define VELOCITY9X_SVGA3D_POOL_H

#include "velocity9x/types.h"

/* 128 MiB, the most the mini-VDD allocates (V9XMINI_FN_VM_POOL). */
#define V9X_SVGA3D_POOL_PAGES_MAX  32768ul
#define V9X_SVGA3D_POOL_WORDS      (V9X_SVGA3D_POOL_PAGES_MAX / 32ul)
#define V9X_SVGA3D_POOL_NONE       0xfffffffful

struct v9x_svga3d_pool {
    v9x_u32 taken[V9X_SVGA3D_POOL_WORDS];
    v9x_u32 pages;
    v9x_u32 free_pages;
};

/* The first `reserved` of `pages` are taken for good. */
void v9x_svga3d_pool_init(struct v9x_svga3d_pool *pool, v9x_u32 pages,
                          v9x_u32 reserved);
/* `pages` in a row: the first one's number, or V9X_SVGA3D_POOL_NONE. */
v9x_u32 v9x_svga3d_pool_take(struct v9x_svga3d_pool *pool, v9x_u32 pages);
void v9x_svga3d_pool_give(struct v9x_svga3d_pool *pool, v9x_u32 first,
                          v9x_u32 pages);

#endif
