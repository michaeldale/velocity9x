/*
 * Resident vertex and index buffers: the DirectDraw execute-buffer
 * callbacks and the draw path's view of the pool (steps 3 and 4 of
 * docs\plans\ati-gcn-resident-vertex-buffers.md, route A).
 *
 * The runtime asks the driver for each DX9 vertex and index buffer it
 * wants in video memory (docs\decisions\
 * 2026-12-22-gcn-resident-vb-route-a-works.md). Where the engine has
 * buffer ops and a span this boot, each is placed in the span by the pool
 * (d3d_vbpool.c) and DirectDraw is told the memory is the driver's
 * (lpVidMemHeap null, as d3d_place.c's surfaces); the GPU then reads it in
 * place. A buffer the pool cannot hold is placed in DirectDraw's heap as
 * before, and drawn by the copy path.
 *
 * A placed buffer carries the pool's id in its global object's
 * dwReserved1, the field DDRAWI.H reserves for the display driver: the
 * runtime's handle for it arrives only later, at CreateSurfaceEx, which
 * records the id beside it (d3d_core.c). The pool is keyed by process and
 * id, because V9XHAL's statics are shared by every process.
 *
 * Locks go through the pool: DISCARD on a buffer the GPU may still read
 * moves it to another block, NOOVERWRITE and READONLY write or read in
 * place, anything else waits for the GPU. The answer is the block's
 * address in lpSurfData, and fpVidMem follows a move.
 *
 * The span is write-combined, slow for the CPU to read, and not every draw
 * is the GPU's to read: a buffer a draw reads with the CPU lives in cached
 * memory of the process instead (d3d_vbpool.h's v9x_vbpool_move says when),
 * and one of a DirectX 7 or older object does from the start, since those
 * draws are all the CPU's (docs\issues\2026-12-26-gcn-cpu-reads-placed-
 * vertex-buffers.md). It keeps its block, and is copied for the GPU as a
 * system-memory buffer is.
 */
#include "d3d_internal.h"
#include "d3d_vbpool.h"

/* DDLOCK_READONLY (ddraw.h). */
#define V9X_D3D_VBRES_LOCK_READONLY 0x00000010ul

static V9X_VBPOOL v9x_d3d_vbres_pool;
static int v9x_d3d_vbres_inited;
static DWORD v9x_d3d_vbres_linear;
static DWORD v9x_d3d_vbres_span_bytes;
static DWORD v9x_d3d_vbres_starts;
/* The next id: never 0, which marks a buffer the pool does not hold. */
static DWORD v9x_d3d_vbres_next_id;
/*
 * A DrawPrimitives2 call has begun and no draw of it has read the pool yet.
 * A lock is not notice of every write: the DX9 runtime locks the buffer
 * behind DrawPrimitiveUP once and appends to it draw after draw (279 locks
 * for 302,912 draws), so new vertices reach a cache line the GPU fetched
 * with the last draw's. What a call draws was written before the call, so
 * one sync before its first read covers it (docs\decisions\
 * 2026-12-24-oland-hardware-vertex-processing.md).
 */
static int v9x_d3d_vbres_unsynced;

/* What happened, for V9XD7.LOG's summary (v9x_d3d_vbres_log). */
static DWORD v9x_d3d_vbres_created;
static DWORD v9x_d3d_vbres_refused;
static DWORD v9x_d3d_vbres_renamed;
static DWORD v9x_d3d_vbres_waited;
static DWORD v9x_d3d_vbres_locked;
/* Buffers moved to cached memory, moved back, made there, and not given
 * any because the heap had none. */
static DWORD v9x_d3d_vbres_to_cached;
static DWORD v9x_d3d_vbres_to_span;
static DWORD v9x_d3d_vbres_made_cached;
static DWORD v9x_d3d_vbres_cache_failed;

/* The engine's buffer ops, when it draws under a vertex shader too. */
static const V9X_D3D_BUFFER_OPS *v9x_d3d_vbres_ops(void)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (ops == 0 || ops->draw_shader9_vs == 0) {
        return 0;
    }
    return ops->buffers;
}

int v9x_d3d_vbres_claimed(void)
{
    return v9x_d3d_vbres_ops() != 0;
}

/*
 * The pool over this boot's span, made on first use; begun again if the
 * span moved (every buffer in it is then unknown and drawn by copy). The
 * engine's stamps are forgotten when they begin again.
 */
static const V9X_D3D_BUFFER_OPS *v9x_d3d_vbres_ready(void)
{
    const V9X_D3D_BUFFER_OPS *buffers = v9x_d3d_vbres_ops();
    DWORD linear;
    DWORD bytes;
    DWORD starts;

    if (buffers == 0 || !buffers->span(&linear, &bytes)) {
        return 0;
    }
    if (!v9x_d3d_vbres_inited || linear != v9x_d3d_vbres_linear ||
        bytes != v9x_d3d_vbres_span_bytes) {
        v9x_vbpool_init(&v9x_d3d_vbres_pool, bytes);
        v9x_d3d_vbres_linear = linear;
        v9x_d3d_vbres_span_bytes = bytes;
        v9x_d3d_vbres_starts = buffers->starts();
        v9x_d3d_vbres_inited = 1;
    }
    starts = buffers->starts();
    if (starts != v9x_d3d_vbres_starts) {
        v9x_vbpool_forget_stamps(&v9x_d3d_vbres_pool);
        v9x_d3d_vbres_starts = starts;
    }
    return buffers;
}

/* The pool's id for a surface this file placed, else 0. */
DWORD v9x_d3d_vbres_id(const V9X_DD_SURFACE_LCL *surface)
{
    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_EXECUTEBUFFER) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        surface->lpGbl->dwReserved1 == 0ul || !v9x_d3d_vbres_inited ||
        v9x_vbpool_find(&v9x_d3d_vbres_pool, GetCurrentProcessId(),
                        surface->lpGbl->dwReserved1) == 0) {
        return 0ul;
    }
    return surface->lpGbl->dwReserved1;
}

/* A DrawPrimitives2 call begins (v9x_d3d_vbres_unsynced). */
void v9x_d3d_vbres_call(void)
{
    v9x_d3d_vbres_unsynced = 1;
}

/* A buffer's current block, for the GPU to read: its CPU address, its
 * offset in the span and the size asked for. Null when the pool does not
 * hold id, or the buffer is in cached memory. */
const BYTE *v9x_d3d_vbres_memory(DWORD id, DWORD *offset, DWORD *bytes)
{
    const V9X_VBPOOL_BUFFER *buffer;

    if (id == 0ul || !v9x_d3d_vbres_inited) {
        return 0;
    }
    buffer = v9x_vbpool_find(&v9x_d3d_vbres_pool, GetCurrentProcessId(), id);
    if (buffer == 0 || buffer->cached != 0ul) {
        return 0;
    }
    if (v9x_d3d_vbres_unsynced) {
        const V9X_D3D_BUFFER_OPS *buffers = v9x_d3d_vbres_ops();

        if (buffers != 0) {
            buffers->written();
        }
        v9x_d3d_vbres_unsynced = 0;
    }
    *offset = buffer->offset;
    *bytes = buffer->bytes;
    return (const BYTE *)(v9x_d3d_vbres_linear + buffer->offset);
}

/* A buffer's memory for the CPU, wherever it is, and the size asked for.
 * Null when the pool does not hold id. */
const BYTE *v9x_d3d_vbres_read(DWORD id, DWORD *bytes)
{
    const V9X_VBPOOL_BUFFER *buffer;

    if (id == 0ul || !v9x_d3d_vbres_inited) {
        return 0;
    }
    buffer = v9x_vbpool_find(&v9x_d3d_vbres_pool, GetCurrentProcessId(), id);
    if (buffer == 0) {
        return 0;
    }
    *bytes = buffer->bytes;
    return (const BYTE *)(buffer->cached != 0ul
                              ? buffer->cached
                              : v9x_d3d_vbres_linear + buffer->offset);
}

/* A draw reads the buffer with the CPU, or a vertex shader draw wants it
 * in place: what v9x_vbpool_move goes by. */
void v9x_d3d_vbres_cpu_read(DWORD id)
{
    if (id != 0ul && v9x_d3d_vbres_inited) {
        v9x_vbpool_cpu_read(&v9x_d3d_vbres_pool, GetCurrentProcessId(), id);
    }
}

void v9x_d3d_vbres_shader_read(DWORD id)
{
    if (id != 0ul && v9x_d3d_vbres_inited) {
        v9x_vbpool_shader_read(&v9x_d3d_vbres_pool, GetCurrentProcessId(),
                               id);
    }
}

/* Cached memory for the buffer, from the process's own heap: it goes with
 * the process, as the buffer does. Its address, or 0. */
static DWORD v9x_d3d_vbres_cache(DWORD pid, DWORD id, DWORD bytes)
{
    DWORD memory = (DWORD)HeapAlloc(GetProcessHeap(), 0ul, bytes);

    if (memory == 0ul) {
        ++v9x_d3d_vbres_cache_failed;
        return 0ul;
    }
    v9x_vbpool_set_cached(&v9x_d3d_vbres_pool, pid, id, memory);
    return memory;
}

/* A stamp that covers every submission so far: asked after a draw that
 * read resident buffers (vi_cp.c says why after). */
DWORD v9x_d3d_vbres_stamp(void)
{
    const V9X_D3D_BUFFER_OPS *buffers = v9x_d3d_vbres_ops();

    return buffers != 0 ? buffers->stamp() : 0ul;
}

/* A submitted draw read the buffer under stamp. */
void v9x_d3d_vbres_used(DWORD id, DWORD stamp)
{
    if (id != 0ul && v9x_d3d_vbres_inited) {
        (void)v9x_vbpool_used(&v9x_d3d_vbres_pool, GetCurrentProcessId(),
                              id, stamp);
    }
}

/*
 * A lock through the pool under the runtime's flags, waiting for the GPU
 * when the pool says to (unless the caller may not wait). The block's CPU
 * address, or null: *busy says whether that was because the GPU still
 * reads it and the caller may not wait.
 */
static BYTE *v9x_d3d_vbres_take(DWORD id, DWORD flags, int may_wait,
                                int *busy)
{
    const V9X_D3D_BUFFER_OPS *buffers = v9x_d3d_vbres_ready();
    DWORD pid = GetCurrentProcessId();
    DWORD offset = 0ul;
    DWORD wait = 0ul;
    DWORD before;
    const V9X_VBPOOL_BUFFER *buffer;
    v9x_u32 answer;

    *busy = 0;
    if (buffers == 0) {
        return 0;
    }
    buffer = v9x_vbpool_find(&v9x_d3d_vbres_pool, pid, id);
    if (buffer == 0) {
        return 0;
    }
    before = buffer->offset;
    switch (v9x_vbpool_move(&v9x_d3d_vbres_pool, pid, id, flags)) {
    case V9X_VBPOOL_TO_CACHED:
        if (v9x_d3d_vbres_cache(pid, id, buffer->bytes) != 0ul) {
            ++v9x_d3d_vbres_to_cached;
        }
        break;
    case V9X_VBPOOL_TO_SPAN:
        (void)HeapFree(GetProcessHeap(), 0ul, (void *)buffer->cached);
        v9x_vbpool_set_cached(&v9x_d3d_vbres_pool, pid, id, 0ul);
        ++v9x_d3d_vbres_to_span;
        break;
    default:
        break;
    }
    answer = v9x_vbpool_lock(&v9x_d3d_vbres_pool, pid, id, flags,
                             buffers->completed(), &offset, &wait);
    if (answer == V9X_VBPOOL_WAIT) {
        if (!may_wait) {
            *busy = 1;
            return 0;
        }
        ++v9x_d3d_vbres_waited;
        (void)buffers->wait(wait);
        /* Passed now, or the engine gave up and dropped the work: either
         * way nothing reads the block any more. */
        answer = v9x_vbpool_lock(&v9x_d3d_vbres_pool, pid, id, flags, wait,
                                 &offset, &wait);
    }
    if (answer != V9X_VBPOOL_READY) {
        return 0;
    }
    if (offset != before) {
        ++v9x_d3d_vbres_renamed;
    }
    ++v9x_d3d_vbres_locked;
    if (buffer->cached != 0ul) {
        return (BYTE *)buffer->cached;
    }
    return (BYTE *)(v9x_d3d_vbres_linear + offset);
}

/* BUFFERBLT's destination: written by the CPU as a plain lock would be,
 * after the GPU's last read. Null when the pool does not hold id. */
BYTE *v9x_d3d_vbres_write(DWORD id, DWORD *bytes)
{
    const V9X_VBPOOL_BUFFER *buffer;
    const V9X_D3D_BUFFER_OPS *buffers = v9x_d3d_vbres_ops();
    BYTE *memory;
    int busy;

    memory = v9x_d3d_vbres_take(id, 0ul, 1, &busy);
    buffer = v9x_vbpool_find(&v9x_d3d_vbres_pool, GetCurrentProcessId(), id);
    if (memory == 0 || buffer == 0 || buffers == 0) {
        return 0;
    }
    buffers->written();
    *bytes = buffer->bytes;
    return memory;
}

/*
 * CreateExecuteBuffer. A video-memory buffer goes to the pool when the
 * engine has a span (HANDLED, the memory the driver's); otherwise, or when
 * the pool is full, to DirectDraw's heap as a block of its size, which 9x
 * gives in dwWidth and NT in dwLinearSize (lPitch's place). Anything else
 * is DirectDraw's.
 */
DWORD v9x_d3d_vbres_create(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DDSURFACEDESC *desc = (V9X_DDSURFACEDESC *)data->lpDDSurfaceDesc;
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    const V9X_D3D_BUFFER_OPS *buffers;
    DWORD size = 0ul;
    DWORD offset = 0ul;
    DWORD index;
    DWORD id;

    data->ddRVal = V9X_DD_OK;
    if (desc == 0 || list == 0 || data->dwSCnt == 0ul ||
        (desc->ddsCaps.dwCaps & V9X_DDSCAPS_VIDEOMEMORY) == 0ul ||
        (desc->ddsCaps.dwCaps & V9X_DDSCAPS_EXECUTEBUFFER) == 0ul ||
        !v9x_d3d_vbres_claimed()) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    size = (DWORD)desc->lPitch;
    if (size == 0ul && (desc->dwFlags & V9X_DDSD_WIDTH) != 0ul) {
        size = desc->dwWidth;
    }
    if (size == 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    desc->lPitch = (LONG)size;
    desc->dwFlags |= V9X_DDSD_LINEARSIZE;

    /* One buffer a request is all the runtime was seen to ask
     * (V9XEXB.LOG, the t630, 2026-12-22); more go to the heap. */
    buffers = data->dwSCnt == 1ul && list[0] != 0 && list[0]->lpGbl != 0
                  ? v9x_d3d_vbres_ready() : 0;
    if (buffers != 0) {
        id = ++v9x_d3d_vbres_next_id;
        if (id == 0ul) {
            id = ++v9x_d3d_vbres_next_id;
        }
        if (v9x_vbpool_create(&v9x_d3d_vbres_pool, GetCurrentProcessId(), id,
                              size, buffers->completed(), &offset) ==
            V9X_TRUE) {
            V9X_DD_SURFACE_GBL *global = list[0]->lpGbl;

            global->fpVidMem = v9x_d3d_vbres_linear + offset;
            /* No draw of an object before DDI 8 is read in place. */
            if (!v9x_d3d_buffers_in_place()) {
                DWORD memory =
                    v9x_d3d_vbres_cache(GetCurrentProcessId(), id, size);

                if (memory != 0ul) {
                    global->fpVidMem = memory;
                    ++v9x_d3d_vbres_made_cached;
                }
            }
            global->lPitch = (LONG)size;
            /* lpVidMemHeap, in the union DDRAWI.H shares with
             * dwBlockSizeX: NULL is "not DirectDraw's to free". */
            global->dwBlockSizeX = 0ul;
            global->dwReserved1 = id;
            ++v9x_d3d_vbres_created;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        /* Out of slots counted in the high half, out of space in the
         * low. */
        v9x_d3d_vbres_refused +=
            v9x_d3d_vbres_pool.buffer_count >= V9X_VBPOOL_BUFFERS
                ? 0x00010000ul : 1ul;
    }

    for (index = 0ul; index < data->dwSCnt; ++index) {
        V9X_DD_SURFACE_LCL *surface = list[index];

        if (surface == 0 || surface->lpGbl == 0) {
            continue;
        }
        surface->lpGbl->lPitch = (LONG)size;
        surface->lpGbl->dwBlockSizeX = size;
        surface->lpGbl->dwBlockSizeY = 1ul;
        surface->lpGbl->dwReserved1 = 0ul;
        surface->lpGbl->fpVidMem = V9X_DDHAL_PLEASEALLOC_BLOCKSIZE;
    }
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

/* DestroyExecuteBuffer: a pool buffer's block is freed once the GPU has
 * passed its last read. DirectDraw frees nothing of it (lpVidMemHeap
 * null). */
void v9x_d3d_vbres_destroy(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)data->lpDDSurface;
    DWORD id = v9x_d3d_vbres_id(surface);
    const V9X_VBPOOL_BUFFER *buffer;

    if (id == 0ul) {
        return;
    }
    buffer = v9x_vbpool_find(&v9x_d3d_vbres_pool, GetCurrentProcessId(), id);
    if (buffer != 0 && buffer->cached != 0ul) {
        (void)HeapFree(GetProcessHeap(), 0ul, (void *)buffer->cached);
    }
    (void)v9x_vbpool_destroy(&v9x_d3d_vbres_pool, GetCurrentProcessId(), id);
    surface->lpGbl->dwReserved1 = 0ul;
}

/* LockExecuteBuffer: a pool buffer through the pool (HANDLED, its block in
 * lpSurfData); anything else is DirectDraw's. */
DWORD v9x_d3d_vbres_lock(V9X_DDHAL_LOCKDATA *data)
{
    V9X_DD_SURFACE_LCL *surface = data->lpDDSurface;
    const V9X_D3D_BUFFER_OPS *buffers = v9x_d3d_vbres_ops();
    DWORD id = v9x_d3d_vbres_id(surface);
    DWORD flags = data->dwFlags;
    BYTE *memory;
    int busy;

    if (id == 0ul || buffers == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    /* A read: the GPU never writes these buffers, so nothing to wait
     * for and nothing to sync. */
    if ((flags & V9X_D3D_VBRES_LOCK_READONLY) != 0ul) {
        flags |= V9X_VBPOOL_LOCK_NOOVERWRITE;
    }
    memory = v9x_d3d_vbres_take(
        id, flags, (data->dwFlags & V9X_DDLOCK_DONOTWAIT) == 0ul, &busy);
    if (memory == 0) {
        data->ddRVal = busy ? V9X_DDERR_WASSTILLDRAWING
                            : V9X_DDERR_OUTOFVIDEOMEMORY;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if ((data->dwFlags & V9X_D3D_VBRES_LOCK_READONLY) == 0ul) {
        buffers->written();
    }
    surface->lpGbl->fpVidMem = (DWORD)memory;
    data->lpSurfData = (DWORD)memory;
    data->ddRVal = V9X_DD_OK;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* The moves so far, as one log line. */
void v9x_d3d_vbres_moves(DWORD *to_cached, DWORD *to_span, DWORD *made,
                         DWORD *failed)
{
    *to_cached = v9x_d3d_vbres_to_cached;
    *to_span = v9x_d3d_vbres_to_span;
    *made = v9x_d3d_vbres_made_cached;
    *failed = v9x_d3d_vbres_cache_failed;
}

/* The counts so far, as one log line (v9x_d3d_ddi7_log_always). */
void v9x_d3d_vbres_counts(DWORD *created, DWORD *refused, DWORD *renamed,
                          DWORD *waited, DWORD *locked)
{
    *created = v9x_d3d_vbres_created;
    *refused = v9x_d3d_vbres_refused;
    *renamed = v9x_d3d_vbres_renamed;
    *waited = v9x_d3d_vbres_waited;
    *locked = v9x_d3d_vbres_locked;
}
