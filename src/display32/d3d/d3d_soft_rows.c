/*
 * The software rasterizer's rows shared with VelocityCore workers; see
 * d3d_soft_rows.h.
 *
 * What runs on a worker is v9x_soft_rows_worker and the rasterizer, which
 * call nothing of Windows. They touch only the job block (vcAlloc memory),
 * video memory (registered) and this module's code and constants, which
 * vcOpen registers.
 *
 * The HAL is one instance in every process, so the state here is a table by
 * process: one client each, opened and closed in that process.
 */
#include "d3d_soft_rows.h"
#include "d3d_share_heap.h"

#include "velocitycore/velcore.h"

#define V9X_ROWS_SECTION "Velocity9x"
#define V9X_ROWS_SYSTEM_INI "SYSTEM.INI"
#define V9X_ROWS_REPORT "C:\\V9XDIAG\\V9XVC.INI"

#define V9X_ROWS_PROCESSES 8ul
/* Room for every worker VelocityCore can have. How many there are is its
 * answer; VelocityCoreWorkers lowers it. */
#define V9X_ROWS_HELPERS ((DWORD)VC_INFO_WORKERS)
#define V9X_ROWS_CACHE_LINE 64ul
/* Triangles handed over and not yet drawn by every worker; a power of two. */
#define V9X_ROWS_QUEUE 64ul
/*
 * Pixels below which a batch is not worth the handover, and pixels its average
 * triangle must cover, since one batch can be a whole DP2 buffer of small
 * draws. VelocityCoreMinPixels and VelocityCoreMinTrianglePixels override them.
 *
 * They were 1000 and 128, from triangles of 16 and 64 pixels that lost 8% and
 * 4% on the Atom's hyperthread (2026-12-18). In Half-Life these are better on
 * both: 65 frames a second for 56 on the i5-4570, and no more with every batch
 * shared; 2.96 for 2.92 on the Atom (docs\decisions\2026-12-30-velocitycore-in-
 * every-build.md).
 */
#define V9X_ROWS_MIN_PIXELS 100
#define V9X_ROWS_MIN_TRIANGLE_PIXELS 16
/* Pixels from which a batch also asks for the worker the library keeps for
 * jobs. Each time costs calls into the driver, several microseconds, so the
 * bar is higher; not measured. VelocityCoreJobPixels overrides it. */
#define V9X_ROWS_JOB_PIXELS 20000
/* Texture storage is taken from VelocityCore this much at a time. It gives a
 * program 32 pieces, and the heap keeps V9X_SHARE_HEAP_CHUNKS. */
#define V9X_ROWS_STORAGE_CHUNK 0x00800000ul
/* How often the wait looks whether the worker is still alive, and how long
 * it may take for one queue before it is given up. */
#define V9X_ROWS_LOOK 4096ul
#define V9X_ROWS_LIMIT_MS 2000ul

struct v9x_soft_rows_job;

/* One worker's own word, on a cache line no other processor writes. */
typedef struct v9x_soft_rows_part {
    volatile v9x_u32 drawn;  /* written by the worker alone */
    v9x_u32 phase;
    struct v9x_soft_rows_job *job;
    volatile v9x_u32 claim;  /* spare part only: who raises it from 0 draws */
    v9x_u32 stack;           /* spare part only: this processor's stack */
    v9x_u8 rest[V9X_ROWS_CACHE_LINE - 20ul];
} V9X_SOFT_ROWS_PART;

/* In memory from vcAlloc. This processor writes everything but `drawn`.
 *
 * `ready` and `drawn` are raised with vcAdd, never a plain store. Video
 * memory is write-combining, and a processor's combined writes may reach it
 * after its later writes to ordinary memory. A locked instruction empties
 * them first, so whoever sees the count also sees the pixels. */
typedef struct v9x_soft_rows_job {
    volatile v9x_u32 ready;
    volatile v9x_u32 closed; /* no more triangles come in this batch */
    v9x_u8 rest[V9X_ROWS_CACHE_LINE - 8ul];
    V9X_SOFT_ROWS_PART part[V9X_ROWS_HELPERS + 1ul]; /* the spare is last */
    v9x_u32 stride;          /* the workers and this processor */
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_TEXTURE texture1;
    V9X_D3D_RASTER_ALPHA alpha;
    V9X_D3D_RASTER_ALPHA_TEST alpha_test;
    V9X_D3D_RASTER_FOG fog;
    V9X_D3D_RASTER_LEVEL mips[V9X_D3D_RASTER_MIPS_MAX];
    V9X_D3D_RASTER_LEVEL mips1[V9X_D3D_RASTER_MIPS_MAX];
    /* The same as pointers into this block, null where the batch has none. */
    V9X_SOFT_ROWS_STATE use;
    V9X_D3D_RASTER_VERTEX triangle[V9X_ROWS_QUEUE][3];
} V9X_SOFT_ROWS_JOB;

typedef char v9x_soft_rows_assert_part[
    sizeof(V9X_SOFT_ROWS_PART) == V9X_ROWS_CACHE_LINE ? 1 : -1];

struct v9x_soft_rows {
    DWORD pid;
    DWORD contexts;
    VC_CLIENT *client;
    VC_THREAD *thread[V9X_ROWS_HELPERS];
    DWORD helpers;           /* threads running; 0: draw alone from here on */
    /* The worker kept for jobs draws a part of a large batch as a job, and is
     * free again after it. */
    VC_JOB spare_job;
    int spare_free;          /* there is such a worker */
    DWORD spare;             /* 1: it has a part of this batch */
    int spare_mine;          /* it did not begin: this processor draws it */
    int spare_asked;         /* the claim was tried */
    float spare_pixels;
    DWORD spare_batches;
    DWORD spare_late;        /* batches it did not begin in time */
    V9X_SOFT_ROWS_JOB *job;
    DWORD fb_base;
    DWORD fb_bytes;          /* 0: it could not be shared */
    DWORD fb_asked;
    float min_pixels;
    float min_triangle_pixels;
    DWORD workers;
    DWORD reason;
    DWORD shared;            /* batches shared */
    DWORD shared_triangles;
    DWORD small;             /* batches drawn alone: too few pixels */
    DWORD unreachable;       /* ... or memory a worker cannot reach */
    DWORD lost;              /* a worker failed, and all were stopped */
    DWORD lost_result;
    /* The render interface keeps no context, so its first draw or storage
     * counts as one until the program ends. */
    int held;
    V9X_SHARE_HEAP storage;  /* its callers' textures */
    DWORD storage_bytes;
    int storage_full;        /* no more is asked for */
};

static V9X_SOFT_ROWS v9x_soft_rows_table[V9X_ROWS_PROCESSES];

/* ---- on the worker ---- */

/* Draws one part's rows of every triangle it has not drawn. Also run on this
 * processor for a worker that failed. */
static void v9x_soft_rows_catch_up(V9X_SOFT_ROWS_PART *part)
{
    const V9X_SOFT_ROWS_JOB *job = part->job;

    while (part->drawn != job->ready) {
        (void)v9x_d3d_raster_triangle_rows(
            job->use.target, job->use.depth, job->use.texture,
            job->use.texture1, job->use.alpha, job->use.alpha_test,
            job->use.fog, job->use.specular,
            job->triangle[part->drawn & (V9X_ROWS_QUEUE - 1ul)], job->stride,
            part->phase);
        (void)vcAdd(&part->drawn, 1ul);
    }
}

static void __cdecl v9x_soft_rows_worker(VC_THREAD *self, void *argument)
{
    while (vcThreadWait(self)) {
        v9x_soft_rows_catch_up((V9X_SOFT_ROWS_PART *)argument);
    }
}

/* The same for one batch, as a job. The library runs a job on this processor,
 * before vcSubmit returns, if no worker can take it. Then nobody would hand
 * over triangles while this waits for them, so it leaves at once. A worker's
 * stack is far from this one's. */
static void __cdecl v9x_soft_rows_spare(void *argument)
{
    V9X_SOFT_ROWS_PART *part = (V9X_SOFT_ROWS_PART *)argument;
    v9x_u32 closed;

    if (part->stack - (v9x_u32)&closed < 0x10000ul ||
        vcAdd(&part->claim, 1ul) != 0ul) {
        return;
    }
    do {
        /* Read first: what is ready when it is set is all there is. */
        closed = part->job->closed;
        v9x_soft_rows_catch_up(part);
        vcRelax();
    } while (closed == 0ul);
}

/* ---- the report ---- */

static void v9x_soft_rows_note(const char *key, DWORD value)
{
    char text[12];
    int at = 11;

    text[at] = '\0';
    do {
        text[--at] = (char)('0' + (char)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    (void)WritePrivateProfileStringA("SoftwareRows", key, &text[at],
                                     V9X_ROWS_REPORT);
}

/* Nothing for a PC without VelocityCore, or with debug output off. */
static void v9x_soft_rows_report(const V9X_SOFT_ROWS *rows)
{
    if (rows->workers == 0ul || !v9x_debug_on()) {
        return;
    }
    (void)WritePrivateProfileStringA("SoftwareRows", "Reason",
                                     vcReason(rows->reason), V9X_ROWS_REPORT);
    v9x_soft_rows_note("Workers", rows->workers);
    v9x_soft_rows_note("Running", rows->helpers);
    v9x_soft_rows_note("Shared", rows->shared);
    v9x_soft_rows_note("SharedTriangles", rows->shared_triangles);
    v9x_soft_rows_note("SpareBatches", rows->spare_batches);
    v9x_soft_rows_note("SpareLate", rows->spare_late);
    v9x_soft_rows_note("Small", rows->small);
    v9x_soft_rows_note("Unreachable", rows->unreachable);
    v9x_soft_rows_note("StorageBytes", rows->storage_bytes);
    v9x_soft_rows_note("StorageFull", (DWORD)rows->storage_full);
    v9x_soft_rows_note("Lost", rows->lost);
    v9x_soft_rows_note("LostResult", rows->lost_result);
}

/* ---- opening and closing ---- */

static V9X_SOFT_ROWS *v9x_soft_rows_find(DWORD pid)
{
    DWORD index;

    for (index = 0ul; index < V9X_ROWS_PROCESSES; ++index) {
        if (v9x_soft_rows_table[index].pid == pid) {
            return &v9x_soft_rows_table[index];
        }
    }
    return 0;
}

static DWORD v9x_soft_rows_stop(V9X_SOFT_ROWS *rows)
{
    DWORD worst = VC_DONE;
    DWORD index;

    for (index = 0ul; index < rows->helpers; ++index) {
        DWORD result = vcThreadStop(rows->thread[index], V9X_ROWS_LIMIT_MS);

        if (result != VC_DONE) {
            worst = result;
        }
        rows->thread[index] = 0;
    }
    rows->helpers = 0ul;
    return worst;
}

static float v9x_soft_rows_setting(const char *key, int otherwise)
{
    return (float)(int)GetPrivateProfileIntA(V9X_ROWS_SECTION, key, otherwise,
                                             V9X_ROWS_SYSTEM_INI);
}

static void v9x_soft_rows_start(V9X_SOFT_ROWS *rows)
{
    VC_INFO info;
    DWORD wanted;

    rows->client = vcOpen(VC_API_VERSION);
    if (rows->client == 0) {
        return;
    }
    info.bytes = sizeof(info);
    if (!vcGetInfo(rows->client, &info)) {
        return;
    }
    rows->workers = info.workers;
    rows->reason = info.reason;
    /* With no worker the library would give a Windows thread on this
     * processor, which can only cost. */
    if (info.workers == 0ul) {
        return;
    }
    rows->min_pixels = v9x_soft_rows_setting("VelocityCoreMinPixels",
                                             V9X_ROWS_MIN_PIXELS);
    rows->min_triangle_pixels = v9x_soft_rows_setting(
        "VelocityCoreMinTrianglePixels", V9X_ROWS_MIN_TRIANGLE_PIXELS);
    rows->spare_pixels = v9x_soft_rows_setting("VelocityCoreJobPixels",
                                               V9X_ROWS_JOB_PIXELS);
    rows->fb_base = v9x_hal->fb.linear_base;
    rows->fb_bytes = v9x_hal->fb.vram_bytes;
    rows->fb_asked = rows->fb_bytes;
    rows->job = (V9X_SOFT_ROWS_JOB *)vcAlloc(rows->client, sizeof(*rows->job));
    if (rows->job == 0 ||
        !vcRegister(rows->client, (void *)rows->fb_base, rows->fb_bytes)) {
        rows->lost_result = GetLastError();
        return;
    }
    wanted = GetPrivateProfileIntA(V9X_ROWS_SECTION, "VelocityCoreWorkers",
                                   (int)V9X_ROWS_HELPERS, V9X_ROWS_SYSTEM_INI);
    if (wanted > V9X_ROWS_HELPERS) {
        wanted = V9X_ROWS_HELPERS;
    }
    rows->job->ready = 0ul;
    /* The library keeps one worker for jobs when it has two or more, so
     * fewer may start than there are. */
    while (rows->helpers < wanted) {
        V9X_SOFT_ROWS_PART *part = &rows->job->part[rows->helpers];
        VC_THREAD *thread;

        part->drawn = 0ul;
        part->phase = rows->helpers + 1ul;
        part->job = rows->job;
        thread = vcThreadStart(rows->client, v9x_soft_rows_worker, part, 0ul);
        if (thread == 0) {
            break;
        }
        if (!vcThreadOnWorker(thread)) {
            (void)vcThreadStop(thread, V9X_ROWS_LIMIT_MS);
            break;
        }
        rows->thread[rows->helpers++] = thread;
    }
    rows->spare_free = rows->helpers != 0ul && rows->helpers < wanted &&
                       rows->helpers < info.workers;
}

/* An entry whose process has ended without a word, killed in OpenGL or Glide:
 * nothing calls process_gone for those. Null when every process lives. */
static V9X_SOFT_ROWS *v9x_soft_rows_sweep(void)
{
    V9X_SOFT_ROWS *found = 0;
    DWORD index;

    for (index = 0ul; index < V9X_ROWS_PROCESSES; ++index) {
        V9X_SOFT_ROWS *rows = &v9x_soft_rows_table[index];
        HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE,
                                     rows->pid);

        if (process != 0) {
            (void)CloseHandle(process);
        } else {
            rows->pid = 0ul;
            found = rows;
        }
    }
    return found;
}

void v9x_soft_rows_context_open(void)
{
    static const V9X_SOFT_ROWS empty;
    DWORD pid = GetCurrentProcessId();
    V9X_SOFT_ROWS *rows = v9x_soft_rows_find(pid);

    if (v9x_hal == 0 || v9x_d3d_engine() != &v9x_d3d_engine_soft) {
        return;
    }
    if (rows != 0) {
        ++rows->contexts;
        return;
    }
    rows = v9x_soft_rows_find(0ul);
    if (rows == 0) {
        rows = v9x_soft_rows_sweep();
    }
    if (rows == 0) {
        return;
    }
    *rows = empty;
    rows->pid = pid;
    rows->contexts = 1ul;
    /* Off: the entry stays, so that nobody asks the file again. */
    if (GetPrivateProfileIntA(V9X_ROWS_SECTION, "VelocityCore", 1,
                              V9X_ROWS_SYSTEM_INI) == 0u) {
        return;
    }
    v9x_soft_rows_start(rows);
    v9x_soft_rows_report(rows);
    /* No use keeping it open, and on a PC without it, its memory. */
    if (rows->helpers == 0ul && rows->client != 0) {
        vcClose(rows->client);
        rows->client = 0;
    }
}

void v9x_soft_rows_context_close(void)
{
    V9X_SOFT_ROWS *rows = v9x_soft_rows_find(GetCurrentProcessId());

    if (rows == 0 || --rows->contexts != 0ul) {
        return;
    }
    v9x_soft_rows_report(rows);
    (void)v9x_soft_rows_stop(rows);
    if (rows->client != 0) {
        /* Unregisters and frees what the client still has. */
        vcClose(rows->client);
    }
    rows->pid = 0ul;
}

void v9x_soft_rows_process_gone(DWORD pid)
{
    V9X_SOFT_ROWS *rows = pid != 0ul ? v9x_soft_rows_find(pid) : 0;

    if (rows == 0) {
        return;
    }
    if (pid == GetCurrentProcessId()) {
        /* What the render interface holds outlives its Direct3D contexts. */
        rows->contexts = rows->held ? 2ul : 1ul;
        v9x_soft_rows_context_close();
        return;
    }
    /* The driver ended its jobs when Windows closed the dead process's
     * handle; the client's block went with the process. */
    rows->pid = 0ul;
}

/* An entry of this number is a killed program's: Windows gives a number out
 * again, and what the entry points at went with that program. */
void v9x_soft_rows_loading(void)
{
    V9X_SOFT_ROWS *rows = v9x_soft_rows_find(GetCurrentProcessId());

    if (rows != 0) {
        rows->pid = 0ul;
    }
}

void v9x_soft_rows_unloading(int terminating)
{
    V9X_SOFT_ROWS *rows = v9x_soft_rows_find(GetCurrentProcessId());

    if (rows == 0) {
        return;
    }
    if (terminating) {
        v9x_soft_rows_report(rows);
        rows->pid = 0ul;
        return;
    }
    rows->contexts = 1ul;
    v9x_soft_rows_context_close();
}

/* ---- the render interface's draws, OpenGL's, Glide's and 3DCIF's ---- */

void v9x_soft_rows_hold(void)
{
    V9X_SOFT_ROWS *rows = v9x_soft_rows_find(GetCurrentProcessId());

    if (rows == 0) {
        v9x_soft_rows_context_open();
        rows = v9x_soft_rows_find(GetCurrentProcessId());
        if (rows != 0) {
            rows->held = 1;
        }
    } else if (!rows->held) {
        ++rows->contexts;
        rows->held = 1;
    }
}

void *v9x_soft_rows_storage_alloc(DWORD bytes)
{
    V9X_SOFT_ROWS *rows;
    MEMORYSTATUS memory;
    void *storage;
    void *chunk;
    DWORD room = v9x_share_heap_room(bytes);

    v9x_soft_rows_hold();
    rows = v9x_soft_rows_find(GetCurrentProcessId());
    if (rows == 0 || rows->helpers == 0ul || room == 0ul) {
        return 0;
    }
    storage = v9x_share_heap_alloc(&rows->storage, bytes);
    if (storage != 0 || rows->storage_full) {
        return storage;
    }
    /* The memory stays in RAM while it is shared, so a program gets no more
     * than a quarter of it. What does not fit is drawn on one processor. */
    if (room < V9X_ROWS_STORAGE_CHUNK) {
        room = V9X_ROWS_STORAGE_CHUNK;
    }
    memory.dwLength = sizeof(memory);
    GlobalMemoryStatus(&memory);
    if (room > memory.dwTotalPhys / 4ul ||
        rows->storage_bytes > memory.dwTotalPhys / 4ul - room) {
        rows->storage_full = 1;
        return 0;
    }
    chunk = vcAlloc(rows->client, room);
    if (chunk == 0) {
        rows->storage_full = 1;
        return 0;
    }
    if (!v9x_share_heap_add(&rows->storage, chunk, room)) {
        (void)vcFree(rows->client, chunk);
        rows->storage_full = 1;
        return 0;
    }
    rows->storage_bytes += room;
    return v9x_share_heap_alloc(&rows->storage, bytes);
}

int v9x_soft_rows_storage_free(void *storage)
{
    V9X_SOFT_ROWS *rows = v9x_soft_rows_find(GetCurrentProcessId());

    return rows != 0 && v9x_share_heap_free(&rows->storage, storage);
}

/* ---- a batch ---- */

/* The rows not drawn when a worker failed, drawn here. It stopped somewhere
 * in a triangle, so that one's finished rows are drawn twice: right for an
 * opaque batch, and for one batch a little off for a blended one. The healthy
 * workers finish what they have and stop too. */
static void v9x_soft_rows_give_up(V9X_SOFT_ROWS *rows)
{
    DWORD count = rows->helpers;
    DWORD index;

    ++rows->lost;
    /* Ended for certain before this processor draws in their rows. */
    rows->lost_result = v9x_soft_rows_stop(rows);
    for (index = 0ul; index < count; ++index) {
        v9x_soft_rows_catch_up(&rows->job->part[index]);
    }
    if (rows->spare != 0ul) {
        rows->job->closed = 1ul;
        if (vcWait(rows->client, &rows->spare_job, V9X_ROWS_LIMIT_MS) ==
            VC_PENDING) {
            (void)vcCancel(rows->client, &rows->spare_job);
        }
        v9x_soft_rows_catch_up(&rows->job->part[count]);
        rows->spare = 0ul;
    }
    v9x_soft_rows_report(rows);
}

/* Waits until at most `behind` triangles are left to every worker. One that
 * fails ends the sharing: helpers and spare are then 0, and so is this loop.
 * The spare worker may be busy with somebody's job. If it has not begun when
 * its triangles are needed, this processor claims its part for the batch. */
static void v9x_soft_rows_wait(V9X_SOFT_ROWS *rows, DWORD behind)
{
    V9X_SOFT_ROWS_JOB *job = rows->job;
    DWORD spins = 0ul;
    DWORD began = 0ul;
    DWORD index = 0ul;

    while (index < rows->helpers + rows->spare) {
        int spare = index == rows->helpers;
        int ended;

        if (job->ready - job->part[index].drawn <= behind) {
            ++index;
            continue;
        }
        if (spare && rows->spare_mine) {
            v9x_soft_rows_catch_up(&job->part[index]);
            continue;
        }
        vcRelax();
        if (++spins % V9X_ROWS_LOOK != 0ul) {
            continue;
        }
        if (spins == V9X_ROWS_LOOK) {
            began = GetTickCount();
        }
        if (spare && !rows->spare_asked) {
            rows->spare_asked = 1;
            if (vcAdd(&job->part[index].claim, 1ul) == 0ul) {
                rows->spare_mine = 1;
                ++rows->spare_late;
                continue;
            }
        }
        ended = spare ? vcWait(rows->client, &rows->spare_job, 0ul) !=
                            VC_PENDING
                      : vcThreadResult(rows->thread[index]) != VC_PENDING;
        /* A spare that ended after its last triangle is no failure. */
        if ((ended && job->ready - job->part[index].drawn > behind) ||
            GetTickCount() - began > V9X_ROWS_LIMIT_MS) {
            v9x_soft_rows_give_up(rows);
        }
    }
}

static int v9x_soft_rows_reaches(const V9X_SOFT_ROWS *rows, const void *memory)
{
    return (DWORD)memory - rows->fb_base < rows->fb_bytes ||
           v9x_share_heap_holds(&rows->storage, memory);
}

/* The surfaces' memory moved with a change of mode: OpenGL and Glide hold on
 * across one, where a Direct3D context ends. No worker runs between batches. */
static void v9x_soft_rows_follow_surfaces(V9X_SOFT_ROWS *rows)
{
    if (v9x_hal->fb.linear_base == rows->fb_base &&
        v9x_hal->fb.vram_bytes == rows->fb_asked) {
        return;
    }
    if (rows->fb_bytes != 0ul) {
        (void)vcUnregister(rows->client, (void *)rows->fb_base);
    }
    rows->fb_base = v9x_hal->fb.linear_base;
    rows->fb_asked = v9x_hal->fb.vram_bytes;
    rows->fb_bytes = vcRegister(rows->client, (void *)rows->fb_base,
                                rows->fb_asked) ? rows->fb_asked : 0ul;
}

static int v9x_soft_rows_texture_reaches(const V9X_SOFT_ROWS *rows,
                                         const V9X_D3D_RASTER_TEXTURE *texture)
{
    DWORD level;

    if (texture == 0) {
        return 1;
    }
    if (!v9x_soft_rows_reaches(rows, texture->pixels)) {
        return 0;
    }
    for (level = 0ul; level < texture->mip_count; ++level) {
        if (!v9x_soft_rows_reaches(rows, texture->mips[level].pixels)) {
            return 0;
        }
    }
    return 1;
}

static void v9x_soft_rows_copy_texture(const V9X_D3D_RASTER_TEXTURE *from,
                                       V9X_D3D_RASTER_TEXTURE *to,
                                       V9X_D3D_RASTER_LEVEL *mips,
                                       const V9X_D3D_RASTER_TEXTURE **use)
{
    DWORD level;

    *use = 0;
    if (from == 0) {
        return;
    }
    *to = *from;
    for (level = 0ul; level < from->mip_count; ++level) {
        mips[level] = from->mips[level];
    }
    if (from->mip_count != 0ul) {
        to->mips = mips;
    }
    *use = to;
}

/* Twice the pixels the batch covers: each triangle's cross product. */
static float v9x_soft_rows_area(const V9X_R3D_VERTEX *vertices,
                                DWORD triangle_count)
{
    float area = 0.0f;
    DWORD index;

    for (index = 0ul; index < triangle_count; ++index) {
        const V9X_R3D_VERTEX *v = &vertices[index * 3ul];
        float cross = (v[1].sx - v[0].sx) * (v[2].sy - v[0].sy) -
                      (v[2].sx - v[0].sx) * (v[1].sy - v[0].sy);

        area += cross < 0.0f ? -cross : cross;
    }
    return area;
}

/* Asks the worker kept for jobs to draw a part of this batch too. */
static void v9x_soft_rows_ask_spare(V9X_SOFT_ROWS *rows)
{
    static const VC_JOB empty;
    V9X_SOFT_ROWS_PART *part = &rows->job->part[rows->helpers];

    /* One from an earlier batch that never began still names this part. */
    if (rows->spare_batches != 0ul &&
        vcWait(rows->client, &rows->spare_job, 0ul) == VC_PENDING) {
        return;
    }
    rows->job->closed = 0ul;
    part->drawn = rows->job->ready;
    part->phase = rows->helpers + 1ul;
    part->job = rows->job;
    part->claim = 0ul;
    part->stack = (v9x_u32)&part;
    rows->spare_mine = 0;
    rows->spare_asked = 0;
    rows->spare_job = empty;
    rows->spare_job.fn = v9x_soft_rows_spare;
    rows->spare_job.arg = part;
    rows->spare_job.limit_ms = V9X_ROWS_LIMIT_MS * 2ul;
    ++rows->spare_batches;
    if (vcSubmit(rows->client, &rows->spare_job) == VC_PENDING) {
        rows->spare = 1ul;
        rows->job->stride = rows->helpers + 2ul;
    }
}

V9X_SOFT_ROWS *v9x_soft_rows_begin(const V9X_SOFT_ROWS_STATE *state,
                                   const V9X_R3D_VERTEX *vertices,
                                   DWORD triangle_count)
{
    V9X_SOFT_ROWS *rows = v9x_soft_rows_find(GetCurrentProcessId());
    V9X_SOFT_ROWS_JOB *job;
    float area;

    if (rows == 0 || rows->helpers == 0ul) {
        return 0;
    }
    /* Enough pixels in all, and an average triangle that pays for its
     * handover. The whole batch is read: a total alone let a DP2 buffer of
     * thousands of 16-pixel draws through. */
    area = v9x_soft_rows_area(vertices, triangle_count);
    if (area < rows->min_pixels * 2.0f ||
        area < rows->min_triangle_pixels * 2.0f * (float)triangle_count) {
        ++rows->small;
        return 0;
    }
    v9x_soft_rows_follow_surfaces(rows);
    if (!v9x_soft_rows_reaches(rows, state->target->pixels) ||
        (state->depth != 0 &&
         !v9x_soft_rows_reaches(rows, state->depth->pixels)) ||
        !v9x_soft_rows_texture_reaches(rows, state->texture) ||
        !v9x_soft_rows_texture_reaches(rows, state->texture1)) {
        ++rows->unreachable;
        return 0;
    }
    /* The workers are idle: every batch waits for them in end. */
    job = rows->job;
    job->target = *state->target;
    job->use.target = &job->target;
    job->use.depth = 0;
    if (state->depth != 0) {
        job->depth = *state->depth;
        job->use.depth = &job->depth;
    }
    v9x_soft_rows_copy_texture(state->texture, &job->texture, job->mips,
                               &job->use.texture);
    v9x_soft_rows_copy_texture(state->texture1, &job->texture1, job->mips1,
                               &job->use.texture1);
    job->use.alpha = 0;
    if (state->alpha != 0) {
        job->alpha = *state->alpha;
        job->use.alpha = &job->alpha;
    }
    job->use.alpha_test = 0;
    if (state->alpha_test != 0) {
        job->alpha_test = *state->alpha_test;
        job->use.alpha_test = &job->alpha_test;
    }
    job->use.fog = 0;
    if (state->fog != 0) {
        job->fog = *state->fog;
        job->use.fog = &job->fog;
    }
    job->use.specular = state->specular;
    /* The spare may start before vcSubmit returns, but reads the stride only
     * once a triangle is ready. */
    job->stride = rows->helpers + 1ul;
    rows->spare = 0ul;
    if (rows->spare_free && area >= rows->spare_pixels * 2.0f) {
        v9x_soft_rows_ask_spare(rows);
    }
    ++rows->shared;
    rows->shared_triangles += triangle_count;
    return rows;
}

V9X_D3D_RASTER_VERTEX *v9x_soft_rows_next(V9X_SOFT_ROWS *rows)
{
    v9x_soft_rows_wait(rows, V9X_ROWS_QUEUE - 1ul);
    return rows->job->triangle[rows->job->ready & (V9X_ROWS_QUEUE - 1ul)];
}

int v9x_soft_rows_draw(V9X_SOFT_ROWS *rows)
{
    V9X_SOFT_ROWS_JOB *job = rows->job;
    const V9X_D3D_RASTER_VERTEX *triangle =
        job->triangle[job->ready & (V9X_ROWS_QUEUE - 1ul)];
    v9x_u32 stride = rows->helpers != 0ul ? job->stride : 1ul;
    v9x_u32 before = vcAdd(&job->ready, 1ul);
    DWORD index;

    /* A worker still behind looks at `ready` again after it raises `drawn`,
     * so only one that had caught up needs the signal. Both words are raised
     * by locked instructions, which keeps either side from missing the
     * other. After a failure helpers is 0 and stride 1 draws every row. */
    for (index = 0ul; index < rows->helpers; ++index) {
        if (job->part[index].drawn == before) {
            vcThreadSignal(rows->thread[index]);
        }
    }
    return v9x_d3d_raster_triangle_rows(
        job->use.target, job->use.depth, job->use.texture, job->use.texture1,
        job->use.alpha, job->use.alpha_test, job->use.fog, job->use.specular,
        triangle, stride, 0ul);
}

void v9x_soft_rows_end(V9X_SOFT_ROWS *rows)
{
    DWORD spins;

    v9x_soft_rows_wait(rows, 0ul);
    if (rows->spare == 0ul) {
        return;
    }
    rows->job->closed = 1ul;
    rows->spare = 0ul;
    /* It leaves within a moment, and the next batch can have it. */
    for (spins = 0ul; spins < V9X_ROWS_LOOK && !rows->spare_mine &&
         vcWait(rows->client, &rows->spare_job, 0ul) == VC_PENDING; ++spins) {
        vcRelax();
    }
}
