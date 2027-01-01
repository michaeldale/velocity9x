/*
 * The vertex shader functions a DirectX 9 context was given, kept as the
 * tokens they came as until a draw pairs one with a declaration
 * (d3d_core.c, v9x_d3d_vs9_pair). The code lies in blocks the caller
 * allocates when it is told that one is wanted, so a program is not held
 * to a size guessed beforehand: one level of Portal names 587 functions
 * of 143,841 DWORDs, and the 49,152 there were before had no room past
 * about the 211th (docs\issues\2026-12-30-vertex-shaders-past-the-
 * pool.md). Pure; host tested in tests\host\test_d3d_vs9_funcs.c.
 */
#ifndef VELOCITY9X_D3D_VS9_FUNCS_H
#define VELOCITY9X_D3D_VS9_FUNCS_H

#include "velocity9x/types.h"

/* Half-Life 2: Episode One makes at least 4,903. */
#define V9X_VS9_FUNC_SLOTS   8192u
#define V9X_VS9_FUNC_BLOCKS  64u
#define V9X_VS9_BLOCK_DWORDS 65536ul    /* 256 KiB */
/* DWORDs of one function: vs_3_0's 512 slots, its dcls, labels and as many
 * defs as fit beside them. */
#define V9X_VS9_FUNC_MAX     4096ul

/* A run of a block. handle 0 with room is one given up, for another
 * function no longer than it; without, a slot never used. */
typedef struct v9x_vs9_func {
    v9x_u32 handle;
    v9x_u32 block;
    v9x_u32 at;
    v9x_u32 dwords;
    v9x_u32 room;
} V9X_VS9_FUNC;

typedef struct v9x_vs9_block {
    v9x_u32 *words;
    v9x_u32 used;
    v9x_u32 live;       /* functions in it; at 0 it starts over */
} V9X_VS9_BLOCK;

/* All zero to begin with. The caller frees each block's words. */
typedef struct v9x_vs9_funcs {
    V9X_VS9_FUNC func[V9X_VS9_FUNC_SLOTS];
    V9X_VS9_BLOCK block[V9X_VS9_FUNC_BLOCKS];
    v9x_u32 blocks;
    v9x_u32 count;
} V9X_VS9_FUNCS;

#define V9X_VS9_KEPT       0ul
#define V9X_VS9_WANT_BLOCK 1ul  /* give one, then ask again */
#define V9X_VS9_FULL       2ul  /* no slot, or longer than a function is */

/* A copy of code under handle, which must not be 0 and must not be kept
 * already (v9x_vs9_funcs_forget first). One of the V9X_VS9_ values. */
v9x_u32 v9x_vs9_funcs_keep(V9X_VS9_FUNCS *funcs, v9x_u32 handle,
                           const v9x_u32 *code, v9x_u32 dwords);

/* Another block, V9X_VS9_BLOCK_DWORDS at words; 0 when there is no place
 * for one. */
int v9x_vs9_funcs_give(V9X_VS9_FUNCS *funcs, v9x_u32 *words);

/* A function's code and its length, good until it is forgotten; null for
 * a handle not kept. */
const v9x_u32 *v9x_vs9_funcs_find(const V9X_VS9_FUNCS *funcs, v9x_u32 handle,
                                  v9x_u32 *dwords);

/* 1 when handle was kept, and is no more. */
int v9x_vs9_funcs_forget(V9X_VS9_FUNCS *funcs, v9x_u32 handle);

#endif
