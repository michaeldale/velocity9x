/*
 * Texture storage VelocityCore's workers can read, for the DLLs that keep
 * their textures in the program's memory: OpenGL, Glide and 3DCIF.
 *
 * VelocityCore takes 32 pieces of memory from a program, and a game has
 * hundreds of textures, so those are cut from a few large chunks here. Pure:
 * d3d_soft_rows.c gets the chunks, and tests\host\test_d3d_share_heap.c holds
 * this to its rules.
 */
#ifndef VELOCITY9X_D3D_SHARE_HEAP_H
#define VELOCITY9X_D3D_SHARE_HEAP_H

#include "velocity9x/types.h"

#define V9X_SHARE_HEAP_CHUNKS 8ul
/* Every block starts on, and is a multiple of, this many bytes. */
#define V9X_SHARE_HEAP_ALIGN 16ul

typedef struct v9x_share_chunk {
    v9x_u8 *base;
    v9x_u32 bytes;
    /* No free block is larger, as far as the last search saw. */
    v9x_u32 largest;
} V9X_SHARE_CHUNK;

typedef struct v9x_share_heap {
    V9X_SHARE_CHUNK chunk[V9X_SHARE_HEAP_CHUNKS];
    v9x_u32 chunks;
} V9X_SHARE_HEAP;

/* Room a chunk must have to serve one block of `bytes`; 0 when that is more
 * than 32 bits hold. */
v9x_u32 v9x_share_heap_room(v9x_u32 bytes);
/* Adds memory, aligned to V9X_SHARE_HEAP_ALIGN. 0 when the table is full or
 * the memory too small or unaligned. */
int v9x_share_heap_add(V9X_SHARE_HEAP *heap, void *base, v9x_u32 bytes);
/* Null for no bytes, or no block that large. */
void *v9x_share_heap_alloc(V9X_SHARE_HEAP *heap, v9x_u32 bytes);
/* Whether an address lies in the heap's memory. */
int v9x_share_heap_holds(const V9X_SHARE_HEAP *heap, const void *memory);
/* 1 when the memory was the heap's, which is then free; 0 leaves it to its
 * owner. */
int v9x_share_heap_free(V9X_SHARE_HEAP *heap, void *memory);

#endif
