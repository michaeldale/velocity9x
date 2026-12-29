/*
 * Surfaces an engine places itself, in blocks from DirectDraw's own heap.
 *
 * DirectDraw's heap gives a texture a pitch rounded to the engine's published
 * texture alignment. An engine that needs a page-aligned base therefore gets a
 * page-wide pitch: 4096 bytes for every texture, measured on Gen3
 * (MipGapActual=0x1000, 2026-09-25) and on the Mach64 (Tex8Pitch=0x1000,
 * 2026-09-29). Neither sampler takes that pitch. So the engine allocates a
 * block through the DDHAL32_VidMemAlloc that DDRAW.DLL exports "for drivers
 * that want to handle their own memory allocation", rounds its start up to
 * the alignment, and points each surface of the list into it at the pitch the
 * engine needs. It is what the Windows 98 DDK's ViRGE driver does for its own
 * chains (src\display\mini\s3v\S3_DD32.C:3046-3116, built with /DMIP).
 *
 * Moved here from d3d_i9xx.c (2026-09-29) so the Mach64 can use it too; the
 * Gen3 behaviour is unchanged. Three choices, each for a reason:
 *
 *  - The exports are looked up at run time, not linked. A DDRAW.DLL without
 *    them - or a process where it is not loaded - declines to the heap as
 *    before, and a link-time import would instead fail to load the HAL.
 *  - The block is aligned by over-asking one alignment's worth of rows and
 *    rounding up, because the heap call takes no alignment. The block's own
 *    start is kept in the first surface's dwReserved1, the field DDRAWI.H
 *    reserves for the display driver, because that is what has to be freed.
 *  - Every surface's lpVidMemHeap is left NULL, which is what tells DirectDraw
 *    the memory is not its to free; v9x_d3d_place_release frees the block
 *    when the first surface goes. The DDK sample's single-heap case leaves it
 *    NULL too.
 */
#include "d3d_internal.h"

/* DDRAWI.H's LPDDHAL_VIDMEMALLOC / _VIDMEMFREE shapes, 32-bit. */
typedef DWORD (WINAPI *V9X_D3D_PLACE_VIDMEMALLOC)(DWORD lpDD, int heap,
                                                  DWORD width, DWORD height);
typedef void (WINAPI *V9X_D3D_PLACE_VIDMEMFREE)(DWORD lpDD, int heap,
                                                DWORD memory);

/* Per process, as the DLL's data is; resolved on first use. */
static V9X_D3D_PLACE_VIDMEMALLOC v9x_d3d_place_vidmem_alloc;
static V9X_D3D_PLACE_VIDMEMFREE v9x_d3d_place_vidmem_free;

static int v9x_d3d_place_vidmem_resolve(void)
{
    HMODULE ddraw;

    if (v9x_d3d_place_vidmem_alloc != 0 && v9x_d3d_place_vidmem_free != 0) {
        return 1;
    }
    ddraw = GetModuleHandleA("DDRAW.DLL");
    if (ddraw == 0) {
        return 0;
    }
    v9x_d3d_place_vidmem_alloc = (V9X_D3D_PLACE_VIDMEMALLOC)GetProcAddress(
        ddraw, "DDHAL32_VidMemAlloc");
    v9x_d3d_place_vidmem_free = (V9X_D3D_PLACE_VIDMEMFREE)GetProcAddress(
        ddraw, "DDHAL32_VidMemFree");
    return (v9x_d3d_place_vidmem_alloc != 0 &&
            v9x_d3d_place_vidmem_free != 0) ? 1 : 0;
}

int v9x_d3d_place_prepare(void)
{
    return v9x_d3d_place_vidmem_resolve();
}

/*
 * The heaps. Heap 0 is stolen memory, [0, fb.vram_bytes) of the aperture.
 * Heap 1, when the engine has a texture pool (engine.pool_bytes, Gen3 on
 * the gated device), is the pool: system RAM the mini-VDD mapped into the
 * aperture past stolen memory, published by dd16.c for textures only
 * (docs\plans\intel-gen3-system-memory-textures.md). Every placement below
 * is bounded by the heap it came from, not by fb.vram_bytes alone.
 */
#define V9X_D3D_PLACE_HEAP_STOLEN 0
#define V9X_D3D_PLACE_HEAP_POOL   1

/* The aperture range one heap covers, as offsets from fb.linear_base. */
static void v9x_d3d_place_region(int heap, DWORD *start, DWORD *end)
{
    if (heap == V9X_D3D_PLACE_HEAP_POOL) {
        *start = v9x_hal->engine.pool_offset;
        *end = v9x_hal->engine.pool_offset + v9x_hal->engine.pool_bytes;
        return;
    }
    *start = 0ul;
    *end = v9x_hal->fb.vram_bytes;
}

/* Which heap a block DirectDraw handed out came from, by its address. */
static int v9x_d3d_place_heap_of(DWORD block)
{
    DWORD offset;

    if (v9x_hal->engine.pool_bytes != 0ul) {
        offset = block - v9x_hal->fb.linear_base;
        if (offset >= v9x_hal->engine.pool_offset &&
            offset - v9x_hal->engine.pool_offset <
                v9x_hal->engine.pool_bytes) {
            return V9X_D3D_PLACE_HEAP_POOL;
        }
    }
    return V9X_D3D_PLACE_HEAP_STOLEN;
}

/*
 * Whether a list may go in the pool: a texture that is neither a render
 * target nor a Z buffer, on an engine with a pool. The pool's restriction
 * in dd16.c says the same to DirectDraw; this says it to the placement,
 * which asks DirectDraw for heaps by number.
 */
static int v9x_d3d_place_pool_wanted(const V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    DWORD caps;

    if (v9x_hal->engine.pool_bytes == 0ul || data->dwSCnt == 0ul ||
        list == 0 || list[0] == 0) {
        return 0;
    }
    caps = list[0]->ddsCaps;
    return (caps & V9X_DDSCAPS_TEXTURE) != 0ul &&
           (caps & (V9X_DDSCAPS_3DDEVICE | V9X_DDSCAPS_ZBUFFER)) == 0ul;
}

/*
 * One block of width x height from a heap DirectDraw manages, rounded up
 * to `align`, holding `footprint` bytes from the rounded start. The pool
 * first when the list may go there, then stolen memory. Returns zero, the
 * block and its offset from fb.linear_base; or a V9X_D3D_PLACE_* reason,
 * having kept nothing.
 */
static DWORD v9x_d3d_place_take(V9X_DDHAL_CREATESURFACEDATA *data,
                                DWORD align, DWORD width, DWORD height,
                                DWORD footprint, int pool_wanted,
                                DWORD *block_out, DWORD *base_out)
{
    int heap = pool_wanted ? V9X_D3D_PLACE_HEAP_POOL
                           : V9X_D3D_PLACE_HEAP_STOLEN;
    DWORD reason = V9X_D3D_PLACE_ALLOC;

    for (;;) {
        DWORD block = v9x_d3d_place_vidmem_alloc(data->lpDD, heap, width,
                                                 height);
        DWORD start;
        DWORD end;
        DWORD base;

        if (block != 0ul) {
            v9x_d3d_place_region(heap, &start, &end);
            reason = V9X_D3D_PLACE_BOUNDS;
            /* Unsigned: VMware's pool is guest RAM below the frame buffer,
             * at offsets that wrap (vm_hw16.c). A block in neither range
             * fails the bounds either way. */
            base = (block - v9x_hal->fb.linear_base + align - 1ul) &
                   ~(align - 1ul);
            if (base >= start && base <= end && footprint <= end - base) {
                *block_out = block;
                *base_out = base;
                return 0ul;
            }
            v9x_d3d_place_vidmem_free(data->lpDD, heap, block);
        }
        if (heap == V9X_D3D_PLACE_HEAP_STOLEN) {
            return reason;
        }
        heap = V9X_D3D_PLACE_HEAP_STOLEN;
    }
}

/*
 * A block of `rows` rows of `row_bytes` from DirectDraw's stolen-memory heap
 * for the driver's own use, no surface attached: its start rounded up to
 * `align` (a power of two). For the Haswell vsync-off copy target
 * (engines\hsw_scanout.c), taken while a game flips unsynced and given
 * back after. 1 with the block (what v9x_d3d_place_raw_free takes) and its
 * offset from fb.linear_base; 0, having kept nothing.
 */
int v9x_d3d_place_raw(DWORD lpDD, DWORD row_bytes, DWORD rows, DWORD align,
                      DWORD *block_out, DWORD *offset_out)
{
    DWORD block;
    DWORD base;

    *block_out = 0ul;
    *offset_out = 0ul;
    if (v9x_hal == 0 || lpDD == 0ul || row_bytes == 0ul || rows == 0ul ||
        align == 0ul || (align & (align - 1ul)) != 0ul ||
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        !v9x_d3d_place_vidmem_resolve()) {
        return 0;
    }
    block = v9x_d3d_place_vidmem_alloc(lpDD, V9X_D3D_PLACE_HEAP_STOLEN,
                                       row_bytes,
                                       rows + (align + row_bytes - 1ul) /
                                                  row_bytes);
    if (block == 0ul) {
        return 0;
    }
    if (block < v9x_hal->fb.linear_base) {
        v9x_d3d_place_vidmem_free(lpDD, V9X_D3D_PLACE_HEAP_STOLEN, block);
        return 0;
    }
    base = (block - v9x_hal->fb.linear_base + align - 1ul) & ~(align - 1ul);
    if (base > v9x_hal->fb.vram_bytes ||
        row_bytes * rows > v9x_hal->fb.vram_bytes - base) {
        v9x_d3d_place_vidmem_free(lpDD, V9X_D3D_PLACE_HEAP_STOLEN, block);
        return 0;
    }
    *block_out = block;
    *offset_out = base;
    return 1;
}

/* Whether stolen memory has a block of `rows` rows of `row_bytes`: taken
 * and given straight back. */
int v9x_d3d_place_room(DWORD lpDD, DWORD row_bytes, DWORD rows)
{
    DWORD block;

    if (v9x_hal == 0 || lpDD == 0ul || row_bytes == 0ul || rows == 0ul ||
        !v9x_d3d_place_vidmem_resolve()) {
        return 0;
    }
    block = v9x_d3d_place_vidmem_alloc(lpDD, V9X_D3D_PLACE_HEAP_STOLEN,
                                       row_bytes, rows);
    if (block == 0ul) {
        return 0;
    }
    v9x_d3d_place_vidmem_free(lpDD, V9X_D3D_PLACE_HEAP_STOLEN, block);
    return 1;
}

/* The largest block a heap can still give, in bytes to the page, found by
 * halving. For a log line when something was refused. */
DWORD v9x_d3d_place_largest(DWORD lpDD, int heap)
{
    DWORD low = 0ul;
    DWORD high;

    if (v9x_hal == 0 || lpDD == 0ul || !v9x_d3d_place_vidmem_resolve() ||
        (heap == V9X_D3D_PLACE_HEAP_POOL &&
         v9x_hal->engine.pool_bytes == 0ul)) {
        return 0ul;
    }
    high = (heap == V9X_D3D_PLACE_HEAP_POOL ? v9x_hal->engine.pool_bytes
                                            : v9x_hal->fb.vram_bytes) /
               0x1000ul + 1ul;
    while (high - low > 1ul) {
        DWORD middle = (low + high) / 2ul;
        DWORD block = v9x_d3d_place_vidmem_alloc(lpDD, heap, 0x1000ul,
                                                 middle);

        if (block != 0ul) {
            v9x_d3d_place_vidmem_free(lpDD, heap, block);
            low = middle;
        } else {
            high = middle;
        }
    }
    return low * 0x1000ul;
}

/*
 * A block of `bytes` from the texture pool (heap 1), for the driver's own
 * use: the Haswell engine's copies of static vertex buffers (2026-12-18),
 * which in stolen memory took the room the render-target shadows and the
 * copy target need. 1 with the block and its offset from fb.linear_base;
 * 0 when there is no pool or no room.
 */
int v9x_d3d_place_pool_raw(DWORD lpDD, DWORD bytes, DWORD *block_out,
                           DWORD *offset_out)
{
    DWORD block;
    DWORD rows = (bytes + 0xffful) / 0x1000ul;
    DWORD start;
    DWORD end;
    DWORD base;

    *block_out = 0ul;
    *offset_out = 0ul;
    if (v9x_hal == 0 || lpDD == 0ul || bytes == 0ul ||
        v9x_hal->engine.pool_bytes == 0ul ||
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        !v9x_d3d_place_vidmem_resolve()) {
        return 0;
    }
    block = v9x_d3d_place_vidmem_alloc(lpDD, V9X_D3D_PLACE_HEAP_POOL,
                                       0x1000ul, rows + 1ul);
    if (block == 0ul) {
        return 0;
    }
    v9x_d3d_place_region(V9X_D3D_PLACE_HEAP_POOL, &start, &end);
    base = block >= v9x_hal->fb.linear_base
               ? (block - v9x_hal->fb.linear_base + 0x3ful) & ~0x3ful
               : 0ul;
    if (block < v9x_hal->fb.linear_base || base < start || base > end ||
        rows * 0x1000ul > end - base) {
        v9x_d3d_place_vidmem_free(lpDD, V9X_D3D_PLACE_HEAP_POOL, block);
        return 0;
    }
    *block_out = block;
    *offset_out = base;
    return 1;
}

void v9x_d3d_place_pool_raw_free(DWORD lpDD, DWORD block)
{
    if (lpDD == 0ul || block == 0ul || !v9x_d3d_place_vidmem_resolve()) {
        return;
    }
    v9x_d3d_place_vidmem_free(lpDD, V9X_D3D_PLACE_HEAP_POOL, block);
}

void v9x_d3d_place_raw_free(DWORD lpDD, DWORD block)
{
    if (lpDD == 0ul || block == 0ul || !v9x_d3d_place_vidmem_resolve()) {
        return;
    }
    v9x_d3d_place_vidmem_free(lpDD, V9X_D3D_PLACE_HEAP_STOLEN, block);
}

/*
 * One block of pitch * rows from DirectDraw's heap, aligned to `align` (a
 * power of two), with surface n of the list pointed at base + offsets[n] at
 * that pitch.
 *
 * The block's own start is kept in the first surface's dwReserved1 and every
 * surface's lpVidMemHeap left NULL, which is the signature
 * v9x_d3d_place_release frees by. Returns zero and the block's graphics
 * offset, or a V9X_D3D_PLACE_* reason having placed nothing.
 */
static DWORD v9x_d3d_place_block_from(V9X_DDHAL_CREATESURFACEDATA *data,
                                      DWORD align, DWORD pitch, DWORD rows,
                                      const v9x_u32 *offsets,
                                      DWORD *base_out, int pool_wanted);

DWORD v9x_d3d_place_block(V9X_DDHAL_CREATESURFACEDATA *data, DWORD align,
                          DWORD pitch, DWORD rows, const v9x_u32 *offsets,
                          DWORD *base_out)
{
    return v9x_d3d_place_block_from(data, align, pitch, rows, offsets,
                                    base_out,
                                    v9x_d3d_place_pool_wanted(data));
}

/*
 * The same in the texture pool, for a surface the pool does not take by
 * itself: Gen3's Z buffer or render-target texture once stolen memory has
 * no room for it (v9x_d3d_i9xx_create_depth, v9x_d3d_i9xx_create_texture).
 * V9X_D3D_PLACE_ALLOC with no pool.
 */
DWORD v9x_d3d_place_block_pool(V9X_DDHAL_CREATESURFACEDATA *data,
                               DWORD align, DWORD pitch, DWORD rows,
                               const v9x_u32 *offsets, DWORD *base_out)
{
    *base_out = 0ul;
    if (v9x_hal == 0 || v9x_hal->engine.pool_bytes == 0ul) {
        return V9X_D3D_PLACE_ALLOC;
    }
    return v9x_d3d_place_block_from(data, align, pitch, rows, offsets,
                                    base_out, 1);
}

static DWORD v9x_d3d_place_block_from(V9X_DDHAL_CREATESURFACEDATA *data,
                                      DWORD align, DWORD pitch, DWORD rows,
                                      const v9x_u32 *offsets,
                                      DWORD *base_out, int pool_wanted)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    DWORD index;
    DWORD block;
    DWORD base;
    DWORD footprint;
    DWORD reason;

    *base_out = 0ul;
    if (align == 0ul || (align & (align - 1ul)) != 0ul || pitch == 0ul) {
        return V9X_D3D_PLACE_BOUNDS;
    }
    if (!v9x_d3d_place_vidmem_resolve()) {
        return V9X_D3D_PLACE_EXPORT;
    }
    if ((v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        (v9x_hal->fb.linear_base & (align - 1ul)) != 0ul) {
        return V9X_D3D_PLACE_BOUNDS;
    }

    /*
     * The block plus an alignment's worth of rows, so it can be rounded up
     * and still hold everything; width is bytes, as the DDK sample passes
     * lPitch.
     */
    footprint = pitch * rows;
    reason = v9x_d3d_place_take(data, align, pitch,
                                rows + (align + pitch - 1ul) / pitch,
                                footprint, pool_wanted, &block, &base);
    if (reason != 0ul) {
        return reason;
    }

    for (index = 0ul; index < data->dwSCnt; ++index) {
        V9X_DD_SURFACE_GBL *surface = list[index]->lpGbl;

        surface->fpVidMem = v9x_hal->fb.linear_base + base + offsets[index];
        surface->lPitch = (LONG)pitch;
        /* lpVidMemHeap, in the union DDRAWI.H shares with dwBlockSizeX:
         * NULL is "not DirectDraw's to free". */
        surface->dwBlockSizeX = 0ul;
        surface->dwReserved1 = 0ul;
    }
    list[0]->lpGbl->dwReserved1 = block;
    *base_out = base;
    return 0ul;
}

/*
 * One block of `bytes` from DirectDraw's heap, aligned to `align`, with
 * surface n of the list at base + offsets[n] and a pitch of pitches[n].
 *
 * For a chain whose levels each have their own pitch; otherwise as
 * v9x_d3d_place_block, whose signature it leaves for the release. The heap
 * is asked for rows of `align` bytes, one more than the rounding can cost.
 */
DWORD v9x_d3d_place_chain(V9X_DDHAL_CREATESURFACEDATA *data, DWORD align,
                          DWORD bytes, const v9x_u32 *offsets,
                          const v9x_u32 *pitches, DWORD *base_out)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    DWORD index;
    DWORD block;
    DWORD base;
    DWORD reason;

    *base_out = 0ul;
    if (align == 0ul || (align & (align - 1ul)) != 0ul || bytes == 0ul) {
        return V9X_D3D_PLACE_BOUNDS;
    }
    if (!v9x_d3d_place_vidmem_resolve()) {
        return V9X_D3D_PLACE_EXPORT;
    }
    if ((v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        (v9x_hal->fb.linear_base & (align - 1ul)) != 0ul) {
        return V9X_D3D_PLACE_BOUNDS;
    }

    reason = v9x_d3d_place_take(data, align, align,
                                (bytes + align - 1ul) / align + 1ul, bytes,
                                v9x_d3d_place_pool_wanted(data), &block,
                                &base);
    if (reason != 0ul) {
        return reason;
    }

    for (index = 0ul; index < data->dwSCnt; ++index) {
        V9X_DD_SURFACE_GBL *surface = list[index]->lpGbl;

        surface->fpVidMem = v9x_hal->fb.linear_base + base + offsets[index];
        surface->lPitch = (LONG)pitches[index];
        surface->dwBlockSizeX = 0ul;
        surface->dwReserved1 = 0ul;
    }
    list[0]->lpGbl->dwReserved1 = block;
    *base_out = base;
    return 0ul;
}

/*
 * Each surface of the list in its own block from DirectDraw's heap, aligned
 * to `align`, surface n at a pitch of pitches[n] for rows[n] rows.
 *
 * For an engine that reads every mip level at its own offset (the Rage
 * IIC's TEX_n_OFF), so a chain needs no contiguous block. Half-Life's
 * textures under Direct3D's texture management found no room for one block
 * in 960 of 1,274 creations on A8U4I5 (2026-10-03), while DirectDraw's heap
 * placed the same chains level by level - at pitches rounded to the
 * texture alignment, which the sampler cannot read below 32 texels. Every
 * surface keeps its block in its own dwReserved1, which
 * v9x_d3d_place_release frees surface by surface. On a failure the blocks
 * already taken are given back and nothing is placed.
 */
DWORD v9x_d3d_place_each(V9X_DDHAL_CREATESURFACEDATA *data, DWORD align,
                         const v9x_u32 *pitches, const v9x_u32 *rows)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    DWORD index;
    int pool_wanted;

    if (align == 0ul || (align & (align - 1ul)) != 0ul) {
        return V9X_D3D_PLACE_BOUNDS;
    }
    if (!v9x_d3d_place_vidmem_resolve()) {
        return V9X_D3D_PLACE_EXPORT;
    }
    if ((v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        (v9x_hal->fb.linear_base & (align - 1ul)) != 0ul) {
        return V9X_D3D_PLACE_BOUNDS;
    }
    pool_wanted = v9x_d3d_place_pool_wanted(data);
    for (index = 0ul; index < data->dwSCnt; ++index) {
        V9X_DD_SURFACE_GBL *surface = list[index]->lpGbl;
        DWORD pitch = pitches[index];
        DWORD block = 0ul;
        DWORD base = 0ul;
        DWORD reason = V9X_D3D_PLACE_BOUNDS;

        if (pitch != 0ul) {
            reason = v9x_d3d_place_take(
                data, align, pitch,
                rows[index] + (align + pitch - 1ul) / pitch,
                pitch * rows[index], pool_wanted, &block, &base);
        }
        if (reason != 0ul) {
            DWORD undo;

            for (undo = 0ul; undo < index; ++undo) {
                V9X_DD_SURFACE_GBL *placed = list[undo]->lpGbl;

                v9x_d3d_place_vidmem_free(
                    data->lpDD, v9x_d3d_place_heap_of(placed->dwReserved1),
                    placed->dwReserved1);
                placed->dwReserved1 = 0ul;
                placed->fpVidMem = 0ul;
            }
            return reason;
        }
        surface->fpVidMem = v9x_hal->fb.linear_base + base;
        surface->lPitch = (LONG)pitch;
        surface->dwBlockSizeX = 0ul;
        surface->dwReserved1 = block;
    }
    return 0ul;
}

/*
 * Flip-chain back buffers placed by v9x_d3d_place_flip_chain.
 *
 * The X1300's D1GRPH_PRIMARY_SURFACE_ADDRESS keeps only bits 31:12: a flip
 * to D00EA600, an 800x600x16 back buffer straight after the primary, read
 * back D00EA000 (M-5CAPM3, 2026-11-21), so every other frame was shown
 * 1,536 bytes early and the owner saw the picture jitter.
 *
 * DirectDraw rotates the memory among a chain's surface objects as it
 * flips, so which surface is destroyed holding a block is not known, and
 * dwReserved1 is not relied on to travel with it. Each block is recorded
 * here with the object that took it and the address it serves, and freed
 * by that address when a chain surface holding it is destroyed. The HAL's
 * statics are shared by every process, so each record keeps the object
 * that took it, and only that object frees it.
 */
#define V9X_D3D_PLACE_FLIP_SLOTS 8u

typedef struct v9x_d3d_place_flip_record {
    DWORD dd;
    DWORD block;
    DWORD vidmem;
} V9X_D3D_PLACE_FLIP_RECORD;

static V9X_D3D_PLACE_FLIP_RECORD v9x_d3d_place_flips[V9X_D3D_PLACE_FLIP_SLOTS];

static int v9x_d3d_place_flip_free_slots(void)
{
    unsigned int slot;
    int free_slots = 0;

    for (slot = 0u; slot < V9X_D3D_PLACE_FLIP_SLOTS; ++slot) {
        if (v9x_d3d_place_flips[slot].block == 0ul) {
            ++free_slots;
        }
    }
    return free_slots;
}

static void v9x_d3d_place_flip_record(DWORD dd, DWORD block, DWORD vidmem)
{
    unsigned int slot;

    for (slot = 0u; slot < V9X_D3D_PLACE_FLIP_SLOTS; ++slot) {
        if (v9x_d3d_place_flips[slot].block == 0ul) {
            v9x_d3d_place_flips[slot].dd = dd;
            v9x_d3d_place_flips[slot].block = block;
            v9x_d3d_place_flips[slot].vidmem = vidmem;
            return;
        }
    }
}

DWORD v9x_d3d_place_flip_chain(V9X_DDHAL_CREATESURFACEDATA *data, DWORD align)
{
    V9X_DD_SURFACE_LCL **list;
    DWORD taken[V9X_D3D_PLACE_FLIP_SLOTS];
    DWORD bases[V9X_D3D_PLACE_FLIP_SLOTS];
    DWORD pitch;
    DWORD backs = 0ul;
    DWORD index;

    if (v9x_hal == 0 || data == 0 || data->lplpSList == 0 ||
        data->dwSCnt < 2ul || align == 0ul || (align & (align - 1ul)) != 0ul ||
        v9x_hal->info.vmiData.lDisplayPitch <= 0l ||
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        (v9x_hal->fb.linear_base & (align - 1ul)) != 0ul) {
        return V9X_D3D_PLACE_BOUNDS;
    }
    list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    pitch = (DWORD)v9x_hal->info.vmiData.lDisplayPitch;

    /*
     * Only a whole primary chain at the mode's size: the primary first,
     * and every other surface a video-memory flip buffer of the screen's
     * size. Anything else is the heap's, as before. A primary without its
     * address yet is given the one DirectDraw scans out, vmiData's
     * fpPrimary, since a handled call leaves no surface for the heap to
     * fill.
     */
    if (v9x_hal->info.vmiData.fpPrimary == 0ul) {
        return V9X_D3D_PLACE_BOUNDS;
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        const V9X_DD_SURFACE_LCL *surface = list[index];
        DWORD caps;

        if (surface == 0 || surface->lpGbl == 0) {
            return V9X_D3D_PLACE_BOUNDS;
        }
        caps = surface->ddsCaps;
        if (index == 0ul) {
            if ((caps & V9X_DDSCAPS_PRIMARYSURFACE) == 0ul ||
                (caps & V9X_DDSCAPS_FLIP) == 0ul) {
                return V9X_D3D_PLACE_BOUNDS;
            }
            continue;
        }
        if ((caps & V9X_DDSCAPS_FLIP) == 0ul ||
            (caps & (V9X_DDSCAPS_PRIMARYSURFACE |
                     V9X_DDSCAPS_SYSTEMMEMORY)) != 0ul ||
            (DWORD)surface->lpGbl->wWidth != v9x_hal->fb.width ||
            (DWORD)surface->lpGbl->wHeight != v9x_hal->fb.height) {
            return V9X_D3D_PLACE_BOUNDS;
        }
        ++backs;
    }
    if (backs > (DWORD)v9x_d3d_place_flip_free_slots()) {
        return V9X_D3D_PLACE_ALLOC;
    }
    if (!v9x_d3d_place_vidmem_resolve()) {
        return V9X_D3D_PLACE_EXPORT;
    }

    for (index = 1ul; index < data->dwSCnt; ++index) {
        DWORD rows = (DWORD)list[index]->lpGbl->wHeight;
        DWORD block = 0ul;
        DWORD base = 0ul;
        DWORD reason = v9x_d3d_place_take(data, align, pitch,
                                          rows + (align + pitch - 1ul) / pitch,
                                          pitch * rows, 0, &block, &base);

        if (reason != 0ul) {
            DWORD undo;

            for (undo = 1ul; undo < index; ++undo) {
                v9x_d3d_place_vidmem_free(data->lpDD,
                                          V9X_D3D_PLACE_HEAP_STOLEN,
                                          taken[undo - 1ul]);
            }
            return reason;
        }
        taken[index - 1ul] = block;
        bases[index - 1ul] = base;
    }

    /* Placed: point the buffers at their blocks and record them. A NULL
     * lpVidMemHeap (dwBlockSizeX) tells DirectDraw the memory is not its
     * to free. */
    if (list[0]->lpGbl->fpVidMem == 0ul) {
        list[0]->lpGbl->fpVidMem = v9x_hal->info.vmiData.fpPrimary;
        list[0]->lpGbl->lPitch = (LONG)pitch;
    }
    for (index = 1ul; index < data->dwSCnt; ++index) {
        V9X_DD_SURFACE_GBL *surface = list[index]->lpGbl;

        surface->fpVidMem = v9x_hal->fb.linear_base + bases[index - 1ul];
        surface->lPitch = (LONG)pitch;
        surface->dwBlockSizeX = 0ul;
        surface->dwReserved1 = 0ul;
        v9x_d3d_place_flip_record(data->lpDD, taken[index - 1ul],
                                  surface->fpVidMem);
    }
    return 0ul;
}

int v9x_d3d_place_flip_release(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL *surface;
    DWORD vidmem;
    unsigned int slot;

    if (v9x_hal == 0 || data == 0) {
        return 0;
    }
    surface = (V9X_DD_SURFACE_LCL *)data->lpDDSurface;
    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & (V9X_DDSCAPS_FLIP | V9X_DDSCAPS_PRIMARYSURFACE |
                             V9X_DDSCAPS_BACKBUFFER)) == 0ul) {
        return 0;
    }
    vidmem = surface->lpGbl->fpVidMem;
    for (slot = 0u; slot < V9X_D3D_PLACE_FLIP_SLOTS; ++slot) {
        V9X_D3D_PLACE_FLIP_RECORD *record = &v9x_d3d_place_flips[slot];

        if (record->block != 0ul && record->dd == data->lpDD &&
            record->vidmem == vidmem) {
            if (v9x_d3d_place_vidmem_resolve()) {
                v9x_d3d_place_vidmem_free(data->lpDD,
                                          V9X_D3D_PLACE_HEAP_STOLEN,
                                          record->block);
            }
            record->dd = 0ul;
            record->block = 0ul;
            record->vidmem = 0ul;
            return 1;
        }
    }
    return 0;
}

void v9x_d3d_place_flip_forget(void)
{
    unsigned int slot;

    for (slot = 0u; slot < V9X_D3D_PLACE_FLIP_SLOTS; ++slot) {
        v9x_d3d_place_flips[slot].dd = 0ul;
        v9x_d3d_place_flips[slot].block = 0ul;
        v9x_d3d_place_flips[slot].vidmem = 0ul;
    }
}

/*
 * The first surface of a list v9x_d3d_place_block placed is going; free the
 * block. Returns 1 when it freed one.
 *
 * Recognised by the signature the placement leaves and the heap never does:
 * a texture, mip level, Z buffer or offscreen render target whose
 * lpVidMemHeap is NULL, whose
 * dwReserved1 holds a block start, and whose fpVidMem lies within the
 * alignment that start was rounded up across. A surface DirectDraw placed has
 * its heap set and is ignored, and so is every later surface of a list, whose
 * dwReserved1 is zero. Cleared after the free, so a second destroy of the
 * same surface frees nothing.
 */
int v9x_d3d_place_release(V9X_DDHAL_DESTROYSURFACEDATA *data, DWORD align)
{
    V9X_DD_SURFACE_LCL *surface;
    V9X_DD_SURFACE_GBL *global;
    DWORD block;

    if (v9x_hal == 0 || data == 0) {
        return 0;
    }
    surface = (V9X_DD_SURFACE_LCL *)data->lpDDSurface;
    if (surface == 0 || surface->lpGbl == 0) {
        return 0;
    }
    global = surface->lpGbl;
    block = global->dwReserved1;
    /* 3DDEVICE: an offscreen render target an engine placed for its pitch
     * (d3d_eg.c, d3d_vi.c and others) has the same signature and leaked
     * its block when only the other three were freed (V9XRTLK on the
     * Oland, 2026-11-23). A flip chain's surfaces carry no block in
     * dwReserved1, and a surface DirectDraw placed has its heap set, so
     * neither passes the checks below. */
    if ((surface->ddsCaps & (V9X_DDSCAPS_MIPMAP | V9X_DDSCAPS_ZBUFFER |
                             V9X_DDSCAPS_TEXTURE |
                             V9X_DDSCAPS_3DDEVICE)) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        block == 0ul || global->dwBlockSizeX != 0ul ||
        global->fpVidMem < block ||
        global->fpVidMem - block >= align) {
        return 0;
    }
    if (!v9x_d3d_place_vidmem_resolve()) {
        return 0;
    }
    v9x_d3d_place_vidmem_free(data->lpDD, v9x_d3d_place_heap_of(block),
                              block);
    global->dwReserved1 = 0ul;
    return 1;
}
