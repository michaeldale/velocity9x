/*
 * CreateSurfaceEx handles (DDI 7, docs\plans\hardware-tnl.md step 5).
 *
 * A DirectX 7 runtime names textures (D3DTSS_TEXTUREMAP), render targets
 * (D3DDP2OP_SETRENDERTARGET) and TEXBLT surfaces by a DWORD handle it
 * assigns per DirectDraw local object and announces through
 * CreateSurfaceEx. This table maps (local object, handle) to the surface's
 * local half, and holds one value for its caller beside it: the DX6-style
 * texture record the DDI 6 code draws from, so a texture change does not
 * search the texture table.
 *
 * Pure: no DDHAL header and no HAL state, so scripts\build-host.ps1
 * compiles it and tests\host\test_d3d_handles.c holds it. d3d_core.c owns
 * the tables, one per process, and applies the answers.
 *
 * Open addressing from V9X_D3D_HANDLE_HOME, a slot ever used keeping the
 * probe going after it is freed, so a lookup stops at the first slot never
 * used. The runtime numbers handles from 1 upward per local object. The
 * handle itself was the home, which is its own slot for a program with one
 * local object; a second one's then lay behind all of the first's, and each
 * lookup walked them (Far Cry on an HD 5450: some 80 slots, 2.5 to 3.3 ms a
 * frame). The home scatters both.
 */
#ifndef VELOCITY9X_D3D_HANDLES_H
#define VELOCITY9X_D3D_HANDLES_H

#include "velocity9x/types.h"

/* 16,384 a process: GTA San Andreas holds over 4,096 at once on the
 * Cezanne, 3,108 of them its managed textures' system-memory copies,
 * which the runtime retires almost never while they live (csex-census,
 * M-VEYK4N boot 263: 4,230 entered, 119 retired, handles to 5,449). Its
 * new textures then had no entry and drew white or not at all. About
 * 36 bytes an entry, in each process's VirtualAlloc'd block; held
 * copies cost per live entry, not per slot. */
#define V9X_D3D_SURFACE_HANDLES 16384u

/* The slot (local, handle) is looked for from: the top 14 bits of a product
 * with 2^32 over the golden ratio, which sets consecutive handles far apart;
 * the local object, aligned to 16, moves the whole run. */
#define V9X_D3D_HANDLE_HOME(local, handle) \
    ((unsigned int)(((((v9x_u32)(handle) + \
                       ((v9x_u32)(unsigned long)(local) >> 4) * 40503ul) * \
                      2654435761ul) & 0xfffffffful) >> 18))

typedef struct v9x_d3d_surface_handle {
    v9x_u32 handle;         /* 0: free                               */
    v9x_u32 used;           /* ever held a handle: probing goes on    */
    const void *local;      /* the DirectDraw local object            */
    void *surface;          /* its DDRAWI_DDRAWSURFACE_LCL            */
    v9x_u32 user;           /* the caller's value; 0 when none        */
    /* DDI 8: a vertex or index buffer's memory and size, copied when it
     * is announced. Its local half is the runtime's only for the length of
     * CreateSurfaceEx: by a draw the pointer names some other surface
     * (3DMark 2001 SE, the 4570, boot 113), as vmhal9x's copy-at-
     * registration implies (surfindex.c). Kept, and dropped, as user is. */
    const void *memory;
    v9x_u32 bytes;
    /* Non-zero when surface is the caller's own copy of the surface's
     * halves (DDI 8's held surfaces, d3d_core.c), which it must free when
     * it drops the entry. Kept and dropped as user is. */
    v9x_u32 held;
    /* The surface's DDSCAPS2 as CreateSurfaceEx saw it, when the runtime's
     * DDRAWI_DDRAWSURFACE_MORE is still readable: a held copy has none,
     * so at a draw a cube map is known by this (DDSCAPS2_CUBEMAP). Kept
     * and dropped as user is. */
    v9x_u32 caps2;
    /* A vertex or index buffer the driver placed: its resident pool id
     * (d3d_vbres.c), which a draw reads it by in place of memory, since a
     * DISCARD lock may have moved it. 0 for every other surface. Kept and
     * dropped as user is. */
    v9x_u32 pool;
} V9X_D3D_SURFACE_HANDLE;

/* Chains of entries by surface, for v9x_d3d_handles_drop_surface: every
 * DestroySurface asks it, and reading the whole table, 640 KB, took a third
 * of AquaMark 3's terrain chapter on the HD 4600
 * (docs\issues\2027-01-01-aquamark3-terrain-destroy-scans.md). */
#define V9X_D3D_HANDLE_CHAINS 4096u

/* A table is one process's, so its chains are too. A link is an entry's
 * index plus one, and 0 none. */
typedef struct v9x_d3d_handles {
    V9X_D3D_SURFACE_HANDLE entry[V9X_D3D_SURFACE_HANDLES];
    v9x_u16 chain[V9X_D3D_HANDLE_CHAINS];
    v9x_u16 next[V9X_D3D_SURFACE_HANDLES];
    v9x_u16 previous[V9X_D3D_SURFACE_HANDLES];
} V9X_D3D_HANDLES;

void v9x_d3d_handles_init(V9X_D3D_HANDLES *table);

/* The entry for (local, handle), made if there is none; null when the
 * handle is 0 or the table is full. A new entry's user value is 0; an
 * existing one keeps its own unless its surface changes. */
V9X_D3D_SURFACE_HANDLE *v9x_d3d_handles_set(V9X_D3D_HANDLES *table,
                                            const void *local,
                                            v9x_u32 handle, void *surface);

/* The entry for (local, handle), or null. */
V9X_D3D_SURFACE_HANDLE *v9x_d3d_handles_find(V9X_D3D_HANDLES *table,
                                             const void *local,
                                             v9x_u32 handle);

/* An entry's surface is only ever changed by these functions, which keep
 * the chains. */

/* Frees one entry, every entry of a local object, or every entry naming a
 * surface; each answers how many it freed. */
v9x_u32 v9x_d3d_handles_drop(V9X_D3D_HANDLES *table, const void *local,
                             v9x_u32 handle);
v9x_u32 v9x_d3d_handles_drop_local(V9X_D3D_HANDLES *table,
                                   const void *local);
v9x_u32 v9x_d3d_handles_drop_surface(V9X_D3D_HANDLES *table,
                                     const void *surface);

#endif /* VELOCITY9X_D3D_HANDLES_H */
