/*
 * The software renderer's batch counts in the HAL; see d3d_soft_census.h.
 *
 * The HAL is one instance in every process, so these statics are shared. One
 * 3D program is measured at a time: a batch from another process starts the
 * counts again.
 */
#include "d3d_soft_census.h"

#ifdef V9X_SOFT_CENSUS_BUILD

#include "velocity9x/soft_census.h"

#define V9X_SOFT_CENSUS_REPORT "C:\\V9XDIAG\\V9XSOFTQ.INI"
/* A program may be ended without closing its context, so the counts are
 * written as it runs. */
#define V9X_SOFT_CENSUS_EVERY_MS 10000ul

static V9X_SOFT_CENSUS v9x_soft_census;
static char v9x_soft_census_buffer[V9X_SOFT_CENSUS_TEXT];
static DWORD v9x_soft_census_pid;
static DWORD v9x_soft_census_written;    /* tick of the last report */
static DWORD v9x_soft_census_first_tick;
static DWORD v9x_soft_census_first_tsc[2];
static DWORD v9x_soft_census_first_flips;
static DWORD v9x_soft_census_reports;
static DWORD v9x_soft_census_report_k;   /* thousands of cycles in them */

static void v9x_d3d_soft_census_report(DWORD now)
{
    DWORD started = v9x_rdtsc_low();
    DWORD tsc[2];
    DWORD length = 0ul;
    DWORD done = 0ul;
    HANDLE file;

    v9x_rdtsc_pair(tsc);
    length = v9x_soft_census_line(v9x_soft_census_buffer, length,
                                  V9X_SOFT_CENSUS_TEXT, "Pid",
                                  v9x_soft_census_pid);
    length = v9x_soft_census_line(v9x_soft_census_buffer, length,
                                  V9X_SOFT_CENSUS_TEXT, "Milliseconds",
                                  now - v9x_soft_census_first_tick);
    length = v9x_soft_census_line(
        v9x_soft_census_buffer, length, V9X_SOFT_CENSUS_TEXT, "Flips",
        v9x_hal->d3d_diagnostics.flip_handled - v9x_soft_census_first_flips);
    length = v9x_soft_census_line(v9x_soft_census_buffer, length,
                                  V9X_SOFT_CENSUS_TEXT, "TscFirstHigh",
                                  v9x_soft_census_first_tsc[1]);
    length = v9x_soft_census_line(v9x_soft_census_buffer, length,
                                  V9X_SOFT_CENSUS_TEXT, "TscFirstLow",
                                  v9x_soft_census_first_tsc[0]);
    length = v9x_soft_census_line(v9x_soft_census_buffer, length,
                                  V9X_SOFT_CENSUS_TEXT, "TscLastHigh",
                                  tsc[1]);
    length = v9x_soft_census_line(v9x_soft_census_buffer, length,
                                  V9X_SOFT_CENSUS_TEXT, "TscLastLow", tsc[0]);
    length = v9x_soft_census_line(v9x_soft_census_buffer, length,
                                  V9X_SOFT_CENSUS_TEXT, "Reports",
                                  v9x_soft_census_reports);
    length = v9x_soft_census_line(v9x_soft_census_buffer, length,
                                  V9X_SOFT_CENSUS_TEXT, "ReportKCycles",
                                  v9x_soft_census_report_k);
    length = v9x_soft_census_text(&v9x_soft_census, v9x_soft_census_buffer,
                                  length, V9X_SOFT_CENSUS_TEXT);
    /* Last, so that a reader can tell a whole report from a cut one. */
    length = v9x_soft_census_line(v9x_soft_census_buffer, length,
                                  V9X_SOFT_CENSUS_TEXT, "Complete", 1ul);
    file = v9x_debug_file(V9X_SOFT_CENSUS_REPORT, FILE_SHARE_READ,
                          CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL);
    if (file != INVALID_HANDLE_VALUE) {
        (void)WriteFile(file, v9x_soft_census_buffer, length, &done, 0);
        (void)CloseHandle(file);
    }
    ++v9x_soft_census_reports;
    v9x_soft_census_report_k += (v9x_rdtsc_low() - started) / 1000ul;
}

void v9x_d3d_soft_census_call_begin(void)
{
    v9x_soft_census_call_begin(&v9x_soft_census);
}

void v9x_d3d_soft_census_call_end(void)
{
    DWORD now;

    v9x_soft_census_call_end(&v9x_soft_census);
    if (v9x_soft_census_pid == 0ul || v9x_hal == 0 ||
        v9x_soft_census_pid != GetCurrentProcessId()) {
        return;
    }
    now = GetTickCount();
    if (now - v9x_soft_census_written < V9X_SOFT_CENSUS_EVERY_MS) {
        return;
    }
    v9x_soft_census_written = now;
    v9x_d3d_soft_census_report(now);
}

/* Twice the batch's pixels: each triangle's cross product. The core has cut
 * the triangles to the target already (limits clip_in_core). */
static DWORD v9x_d3d_soft_census_pixels(const V9X_R3D_VERTEX *vertices,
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
    area *= 0.5f;
    if (area > 2000000000.0f) {
        return 2000000000ul;
    }
    return (DWORD)v9x_float_to_long(area);
}

/* A worker reaches video memory only. */
static DWORD v9x_d3d_soft_census_reached(const V9X_R3D_DRAW *draw)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)draw->texture.object;

    if (draw->texture.levels != 0 || draw->texcoords1 != 0) {
        return 0ul;
    }
    return surface == 0 ||
           (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) == 0ul;
}

void v9x_d3d_soft_census_batch(const V9X_R3D_DRAW *draw,
                               const V9X_R3D_VERTEX *vertices,
                               DWORD triangle_count, DWORD whole,
                               DWORD convert)
{
    V9X_SOFT_CENSUS_BATCH batch;
    DWORD pid = GetCurrentProcessId();

    if (pid != v9x_soft_census_pid) {
        DWORD in_call = v9x_soft_census.in_call;

        v9x_soft_census_clear(&v9x_soft_census);
        v9x_soft_census.in_call = in_call;
        v9x_soft_census_pid = pid;
        v9x_soft_census_first_tick = GetTickCount();
        v9x_soft_census_written = v9x_soft_census_first_tick;
        v9x_rdtsc_pair(v9x_soft_census_first_tsc);
        v9x_soft_census_first_flips = v9x_hal->d3d_diagnostics.flip_handled;
        v9x_soft_census_reports = 0ul;
        v9x_soft_census_report_k = 0ul;
    }
    batch.triangles = triangle_count;
    batch.pixels = v9x_d3d_soft_census_pixels(vertices, triangle_count);
    batch.whole = whole;
    batch.convert = convert;
    batch.reached = v9x_d3d_soft_census_reached(draw);
    v9x_soft_census_add(&v9x_soft_census, &batch);
}

#else

/* Open Watcom refuses an empty translation unit. */
typedef int v9x_d3d_soft_census_not_built;

#endif
