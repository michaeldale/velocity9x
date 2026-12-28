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

#ifdef V9X_VELOCITYCORE

#include "velocitycore/velcore.h"

#define V9X_ROWS_SECTION "Velocity9x"
#define V9X_ROWS_SYSTEM_INI "SYSTEM.INI"
#define V9X_ROWS_REPORT "C:\\V9XDIAG\\V9XVC.INI"

#define V9X_ROWS_PROCESSES 8ul
/* Workers used at most; VelocityCoreWorkers lowers it. */
#define V9X_ROWS_HELPERS 7ul
#define V9X_ROWS_CACHE_LINE 64ul
/* Triangles handed over and not yet drawn by every worker; a power of two. */
#define V9X_ROWS_QUEUE 64ul
/* Pixels below which a batch is not worth the handover (measured as about
 * 7 us on the Atom); VelocityCoreMinPixels overrides it. */
#define V9X_ROWS_MIN_PIXELS 1000
/* Pixels the average triangle must cover. Each triangle handed over costs
 * about 1,700 cycles on the Atom, and one batch can be a whole DP2 buffer of
 * small draws: 16- and 64-pixel triangles lost 8% and 4% there, 256-pixel
 * ones gained 10% (2026-12-18). VelocityCoreMinTrianglePixels overrides it. */
#define V9X_ROWS_MIN_TRIANGLE_PIXELS 128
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
    v9x_u8 rest[V9X_ROWS_CACHE_LINE - 12ul];
} V9X_SOFT_ROWS_PART;

/* In memory from vcAlloc. This processor writes everything but `drawn`.
 *
 * `ready` and `drawn` are raised with vcAdd, never a plain store. Video
 * memory is write-combining, and a processor's combined writes may reach it
 * after its later writes to ordinary memory. A locked instruction empties
 * them first, so whoever sees the count also sees the pixels. */
typedef struct v9x_soft_rows_job {
    volatile v9x_u32 ready;
    v9x_u8 rest[V9X_ROWS_CACHE_LINE - 4ul];
    V9X_SOFT_ROWS_PART part[V9X_ROWS_HELPERS];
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
    V9X_SOFT_ROWS_JOB *job;
    DWORD fb_base;
    DWORD fb_bytes;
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
            job->use.fog, job->triangle[part->drawn & (V9X_ROWS_QUEUE - 1ul)],
            job->stride, part->phase);
        (void)vcAdd(&part->drawn, 1ul);
    }
}

static void __cdecl v9x_soft_rows_worker(VC_THREAD *self, void *argument)
{
    while (vcThreadWait(self)) {
        v9x_soft_rows_catch_up((V9X_SOFT_ROWS_PART *)argument);
    }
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

static void v9x_soft_rows_report(const V9X_SOFT_ROWS *rows)
{
    (void)WritePrivateProfileStringA("SoftwareRows", "Reason",
                                     vcReason(rows->reason), V9X_ROWS_REPORT);
    v9x_soft_rows_note("Workers", rows->workers);
    v9x_soft_rows_note("Running", rows->helpers);
    v9x_soft_rows_note("Shared", rows->shared);
    v9x_soft_rows_note("SharedTriangles", rows->shared_triangles);
    v9x_soft_rows_note("Small", rows->small);
    v9x_soft_rows_note("Unreachable", rows->unreachable);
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
    rows->fb_base = v9x_hal->fb.linear_base;
    rows->fb_bytes = v9x_hal->fb.vram_bytes;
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
     * fewer may start than there are. The stride is set when that is known:
     * nothing is drawn before the first batch. */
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
    rows->job->stride = rows->helpers + 1ul;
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
    if (GetPrivateProfileIntA(V9X_ROWS_SECTION, "VelocityCore", 0,
                              V9X_ROWS_SYSTEM_INI) == 0u) {
        return;
    }
    rows = v9x_soft_rows_find(0ul);
    if (rows == 0) {
        return;
    }
    *rows = empty;
    rows->pid = pid;
    rows->contexts = 1ul;
    rows->min_pixels = (float)(int)GetPrivateProfileIntA(
        V9X_ROWS_SECTION, "VelocityCoreMinPixels", V9X_ROWS_MIN_PIXELS,
        V9X_ROWS_SYSTEM_INI);
    rows->min_triangle_pixels = (float)(int)GetPrivateProfileIntA(
        V9X_ROWS_SECTION, "VelocityCoreMinTrianglePixels",
        V9X_ROWS_MIN_TRIANGLE_PIXELS, V9X_ROWS_SYSTEM_INI);
    v9x_soft_rows_start(rows);
    v9x_soft_rows_report(rows);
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
        rows->contexts = 1ul;
        v9x_soft_rows_context_close();
        return;
    }
    /* The driver ended its jobs when Windows closed the dead process's
     * handle; the client's block went with the process. */
    rows->pid = 0ul;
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
    v9x_soft_rows_report(rows);
}

/* Waits until at most `behind` triangles are left to every worker. One that
 * fails ends the sharing: helpers is then 0, and so is this loop. */
static void v9x_soft_rows_wait(V9X_SOFT_ROWS *rows, DWORD behind)
{
    V9X_SOFT_ROWS_JOB *job = rows->job;
    DWORD spins = 0ul;
    DWORD began = 0ul;
    DWORD index = 0ul;

    while (index < rows->helpers) {
        if (job->ready - job->part[index].drawn <= behind) {
            ++index;
            continue;
        }
        vcRelax();
        if (++spins % V9X_ROWS_LOOK != 0ul) {
            continue;
        }
        if (spins == V9X_ROWS_LOOK) {
            began = GetTickCount();
        }
        if (vcThreadResult(rows->thread[index]) != VC_PENDING ||
            GetTickCount() - began > V9X_ROWS_LIMIT_MS) {
            v9x_soft_rows_give_up(rows);
        }
    }
}

static int v9x_soft_rows_reaches(const V9X_SOFT_ROWS *rows, const void *memory)
{
    return (DWORD)memory - rows->fb_base < rows->fb_bytes;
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

/* Whether the batch covers enough pixels in all, and its average triangle
 * enough to pay for its handover. The whole batch is read: a total alone let
 * a DP2 buffer of thousands of 16-pixel draws through. Twice each triangle's
 * area is its cross product. */
static int v9x_soft_rows_large(const V9X_SOFT_ROWS *rows,
                               const V9X_R3D_VERTEX *vertices,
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
    return area >= rows->min_pixels * 2.0f &&
           area >= rows->min_triangle_pixels * 2.0f * (float)triangle_count;
}

V9X_SOFT_ROWS *v9x_soft_rows_begin(const V9X_SOFT_ROWS_STATE *state,
                                   const V9X_R3D_VERTEX *vertices,
                                   DWORD triangle_count)
{
    V9X_SOFT_ROWS *rows = v9x_soft_rows_find(GetCurrentProcessId());
    V9X_SOFT_ROWS_JOB *job;

    if (rows == 0 || rows->helpers == 0ul) {
        return 0;
    }
    if (!v9x_soft_rows_large(rows, vertices, triangle_count)) {
        ++rows->small;
        return 0;
    }
    if (v9x_hal->fb.linear_base != rows->fb_base ||
        !v9x_soft_rows_reaches(rows, state->target->pixels) ||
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
        job->use.alpha, job->use.alpha_test, job->use.fog, triangle, stride,
        0ul);
}

void v9x_soft_rows_end(V9X_SOFT_ROWS *rows)
{
    v9x_soft_rows_wait(rows, 0ul);
}

#else

/* Open Watcom refuses an empty translation unit. */
typedef int v9x_soft_rows_not_built;

#endif
