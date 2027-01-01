/*
 * Runs the GT 630's DirectDraw engine (src\display32\engines\eng_gf108.c)
 * on the build machine, unchanged but for how it reaches registers, against
 * the card model V9XGFCH.EXE's /selftest uses. The model's host unit is a
 * second thread that sees GP_PUT move, as the chip does.
 *
 * It shows that what the engine draws is what memmove would, that it starts
 * again when its memory or its units are taken away, and that a card that
 * stops answering, or is another chip, leaves the CPU drawing. The model
 * reads the same sources as the driver, so it shows nothing about the chip.
 *
 * scripts\build-gf108-channel-probe.ps1 -EngineTest builds and runs it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The model's memory is the driver's 64 MiB, its region at the end. */
#define V9X_WINDOW_VRAM      0x00000000ul
#define V9X_WINDOW_BYTES     0x04000000ul
#define V9X_REGION_AT        0x03a00000ul
#include "gf108_channel_model.c"

#include <windows.h>
#include "ddhal_internal.h"

static CRITICAL_SECTION card;
static DWORD register_writes;
static DWORD register_reads;
static DWORD boot_word = 0x0c1000a1ul;
static DWORD hung;
static DWORD submissions;
/* MiB in each of the card's two memory partitions. */
static DWORD partition = 0x200ul;

#define ALL_UNITS (V9X_ENABLE_BITS | V9X_GF108_PMC_FFB)

static DWORD v9x_gf108_read32(DWORD offset)
{
    DWORD value;

    EnterCriticalSection(&card);
    ++register_reads;
    value = offset == 0ul ? boot_word :
            offset == 0x11020cul || offset == 0x11120cul ? partition :
            v9x_mmio_read(offset);
    LeaveCriticalSection(&card);
    return value;
}

static void v9x_gf108_write32(DWORD offset, DWORD value)
{
    EnterCriticalSection(&card);
    ++register_writes;
    if (offset == V9X_GF108_PMC_ENABLE) {
        v9x_enable_write(ALL_UNITS, value);
    } else {
        v9x_mmio_write(offset, value);
    }
    LeaveCriticalSection(&card);
}

#define V9X_GF108_REGISTER_ACCESS
#include "eng_gf108.c"

V9X_DD_SHARED *v9x_hal;

/* d3d\d3d_gf108.c's side, which has nothing drawn here. */
static DWORD resolved;
int v9x_d3d_gf108_resolve(void)
{
    ++resolved;
    return 1;
}
void v9x_d3d_gf108_target_written(DWORD offset)
{
    (void)offset;
}
int v9x_d3d_gf108_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                             DWORD value, DWORD mask)
{
    (void)surface;
    (void)rect;
    (void)value;
    (void)mask;
    return V9X_BLT_DECLINED;
}
/* What the card would have stopped at: the model notes it and goes on. */
#define REFUSED() (V9X_GR_AT(0x400100ul) | V9X_GR_AT(0x400108ul))
static V9X_DD_SHARED shared;

void v9x_trace_flush_fault(DWORD code, DWORD address)
{
    (void)code;
    (void)address;
}
HANDLE v9x_debug_file(const char *path, DWORD share, DWORD disposition,
                      DWORD flags)
{
    (void)path;
    (void)share;
    (void)disposition;
    (void)flags;
    return INVALID_HANDLE_VALUE;
}
int v9x_fault_injected(void)
{
    return 0;
}
void v9x_present_note_submission(void)
{
    ++submissions;
}

static DWORD WINAPI host_unit(LPVOID unused)
{
    DWORD put = V9X_USERD_AT + V9X_GF108_USERD_GP_PUT;

    (void)unused;
    for (;;) {
        EnterCriticalSection(&card);
        if (hung == 0ul && v9x_gp_get != v9x_vram[put / 4ul]) {
            v9x_schedule();
        }
        LeaveCriticalSection(&card);
        Sleep(0);
    }
    return 0ul;
}

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL line %u: %s\n", (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* What the heap's first part should hold, moved by memmove. */
#define TESTED_BYTES 0x00800000ul
static BYTE *expect;
static DWORD seed = 0x1234567ul;

static DWORD pick(DWORD below)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % below;
}

static int copy(DWORD from, DWORD from_pitch, DWORD to, DWORD to_pitch,
                LONG sx, LONG sy, LONG dx, LONG dy, LONG width, LONG height,
                DWORD size)
{
    static V9X_DD_SURFACE_GBL source_gbl;
    static V9X_DD_SURFACE_GBL dest_gbl;
    static V9X_DD_SURFACE_LCL source;
    static V9X_DD_SURFACE_LCL dest;
    static V9X_DDHAL_BLTDATA data;

    source_gbl.lPitch = (LONG)from_pitch;
    dest_gbl.lPitch = (LONG)to_pitch;
    source.lpGbl = &source_gbl;
    dest.lpGbl = &dest_gbl;
    data.lpDDSrcSurface = &source;
    data.lpDDDestSurface = &dest;
    data.rSrc[0] = sx;
    data.rSrc[1] = sy;
    data.rSrc[2] = sx + width;
    data.rSrc[3] = sy + height;
    data.rDest[0] = dx;
    data.rDest[1] = dy;
    data.rDest[2] = dx + width;
    data.rDest[3] = dy + height;
    return v9x_engine32_gf108.copy(&data, from, to, size, 1);
}

static int fill(DWORD to, DWORD pitch, LONG x, LONG y, LONG width,
                LONG height, DWORD size, DWORD colour)
{
    static V9X_DD_SURFACE_GBL gbl;
    static V9X_DD_SURFACE_LCL dest;
    static V9X_DDHAL_BLTDATA data;

    gbl.lPitch = (LONG)pitch;
    dest.lpGbl = &gbl;
    data.lpDDDestSurface = &dest;
    data.rDest[0] = x;
    data.rDest[1] = y;
    data.rDest[2] = x + width;
    data.rDest[3] = y + height;
    data.bltFX.dwFillColor = colour;
    return v9x_engine32_gf108.fill(&data, to, size, 1);
}

static void expect_fill(DWORD to, DWORD pitch, LONG x, LONG y, LONG width,
                        LONG height, DWORD size, DWORD colour)
{
    DWORD at;
    LONG row;

    for (row = 0l; row < height; ++row) {
        for (at = 0ul; at < (DWORD)width * size; ++at) {
            expect[to + (DWORD)(y + row) * pitch + (DWORD)x * size + at] =
                (BYTE)(colour >> ((at % size) * 8ul));
        }
    }
}

/* The rectangle by way of a buffer, so overlap cannot matter. */
static void expect_copy(DWORD from, DWORD from_pitch, DWORD to,
                        DWORD to_pitch, LONG sx, LONG sy, LONG dx, LONG dy,
                        LONG width, LONG height, DWORD size)
{
    static BYTE held[TESTED_BYTES];
    DWORD line = (DWORD)width * size;
    LONG y;

    for (y = 0l; y < height; ++y) {
        memcpy(held + (DWORD)y * line, expect + from +
               (DWORD)(sy + y) * from_pitch + (DWORD)sx * size, line);
    }
    for (y = 0l; y < height; ++y) {
        memcpy(expect + to + (DWORD)(dy + y) * to_pitch + (DWORD)dx * size,
               held + (DWORD)y * line, line);
    }
}

static void test_random(DWORD count)
{
    DWORD number;
    DWORD size;
    DWORD pitch;
    DWORD other;
    DWORD from;
    DWORD to;
    LONG width;
    LONG height;
    LONG at[4];
    DWORD overlapped = 0ul;
    DWORD filled = 0ul;
    DWORD colour;

    for (number = 0ul; number < count; ++number) {
        size = 1ul << pick(3ul);
        /* Rows of whole 8s, as a screen's may be, and of whole 128s, as
         * DirectDraw is asked for; starts likewise. */
        pitch = pick(2ul) != 0ul ? (pick(16ul) + 1ul) * 128ul :
                                   (pick(249ul) + 2ul) * 8ul;
        other = pick(2ul) != 0ul ? pitch : (pick(249ul) + 2ul) * 8ul;
        from = pick(2ul) != 0ul ? pick(0x100ul) * 128ul :
                                  pick(0x1000ul) * 8ul;
        to = from;
        if (pick(3ul) != 0ul) {
            to = 0x00100000ul + (pick(2ul) != 0ul ? pick(0x100ul) * 128ul :
                                                    pick(0x1000ul) * 8ul);
        } else {
            other = pitch;
            ++overlapped;
        }
        width = (LONG)pick((pitch < other ? pitch : other) / size) + 1l;
        height = (LONG)pick(60ul) + 1l;
        at[0] = (LONG)pick(pitch / size - (DWORD)width + 1ul);
        at[1] = (LONG)pick(60ul);
        at[2] = (LONG)pick(other / size - (DWORD)width + 1ul);
        at[3] = (LONG)pick(60ul);
        if (pick(3ul) == 0ul) {
            colour = pick(0xfffffffful);
            CHECK(fill(to, other, at[2], at[3], width, height, size,
                       colour) == V9X_BLT_DONE);
            expect_fill(to, other, at[2], at[3], width, height, size,
                        colour);
            ++filled;
            continue;
        }
        CHECK(copy(from, pitch, to, other, at[0], at[1], at[2], at[3], width,
                   height, size) == V9X_BLT_DONE);
        expect_copy(from, pitch, to, other, at[0], at[1], at[2], at[3],
                    width, height, size);
    }
    CHECK(v9x_engine32_gf108.wait_idle(1) == 1);
    CHECK(memcmp(v9x_vram, expect, TESTED_BYTES) == 0);
    printf("%lu operations, %lu fills, %lu on one surface, %lu starts, "
           "errors %lX %lX\n", count, filled, overlapped,
           v9x_hal->engine.reset_count, v9x_intr_1, REFUSED());
    CHECK(v9x_intr_1 == 0ul && REFUSED() == 0ul);
}

/* A screen moved over itself in several bands, both ways. */
static void test_bands(void)
{
    CHECK(copy(0ul, 7680ul, 0ul, 7680ul, 0l, 0l, 3l, 7l, 1900l, 400l, 4ul) ==
          V9X_BLT_DONE);
    expect_copy(0ul, 7680ul, 0ul, 7680ul, 0l, 0l, 3l, 7l, 1900l, 400l, 4ul);
    CHECK(copy(0ul, 7680ul, 0ul, 7680ul, 5l, 9l, 1l, 2l, 1900l, 400l, 4ul) ==
          V9X_BLT_DONE);
    expect_copy(0ul, 7680ul, 0ul, 7680ul, 5l, 9l, 1l, 2l, 1900l, 400l, 4ul);
    /* A screen whose row is no whole number of 128s, 800x600 at 8 and 16
     * bpp and 320x240 at 8: scrolled, which goes through the scratch, copied
     * to an aligned surface and back, and filled. */
    CHECK(copy(0ul, 1600ul, 0ul, 1600ul, 0l, 0l, 1l, 9l, 799l, 591l, 2ul) ==
          V9X_BLT_DONE);
    expect_copy(0ul, 1600ul, 0ul, 1600ul, 0l, 0l, 1l, 9l, 799l, 591l, 2ul);
    CHECK(copy(0ul, 800ul, 0ul, 800ul, 3l, 5l, 0l, 0l, 797l, 595l, 1ul) ==
          V9X_BLT_DONE);
    expect_copy(0ul, 800ul, 0ul, 800ul, 3l, 5l, 0l, 0l, 797l, 595l, 1ul);
    CHECK(copy(0ul, 800ul, 0x200000ul, 896ul, 0l, 0l, 0l, 0l, 800l, 600l,
               1ul) == V9X_BLT_DONE);
    expect_copy(0ul, 800ul, 0x200000ul, 896ul, 0l, 0l, 0l, 0l, 800l, 600l,
                1ul);
    CHECK(copy(0x200000ul, 896ul, 0ul, 320ul, 7l, 7l, 0l, 0l, 320l, 240l,
               1ul) == V9X_BLT_DONE);
    expect_copy(0x200000ul, 896ul, 0ul, 320ul, 7l, 7l, 0l, 0l, 320l, 240l,
                1ul);
    CHECK(fill(0ul, 1600ul, 0l, 300l, 800l, 300l, 2ul, 0x1234ul) ==
          V9X_BLT_DONE);
    expect_fill(0ul, 1600ul, 0l, 300l, 800l, 300l, 2ul, 0x1234ul);
    CHECK(v9x_engine32_gf108.wait_idle(1) == 1);
    CHECK(memcmp(v9x_vram, expect, TESTED_BYTES) == 0);
    CHECK(v9x_intr_1 == 0ul && REFUSED() == 0ul);
}

/* What must be left to the CPU, without a word to the ring. */
static void test_declined(void)
{
    DWORD serial = v9x_gf108_serial;

    CHECK(copy(V9X_GF108_REGION_START - 4096ul, 4096ul, 0ul, 4096ul, 0l, 0l,
               0l, 0l, 1024l, 2l, 4ul) == V9X_BLT_DECLINED);
    CHECK(copy(0ul, 4096ul, V9X_GF108_REGION_START, 4096ul, 0l, 0l, 0l, 0l,
               1l, 1l, 4ul) == V9X_BLT_DECLINED);
    CHECK(copy(0ul, 0x10000ul, 0x100000ul, 0x10000ul, 0l, 0l, 0l, 0l, 1l,
               1l, 4ul) == V9X_BLT_DECLINED);
    CHECK(copy(0ul, 256ul, 0x100000ul, 256ul, 0l, 0l, 0l, 0l, 65l, 1l,
               4ul) == V9X_BLT_DECLINED);
    CHECK(v9x_engine32_gf108.fill(0, 0ul, 4ul, 1) == V9X_BLT_DECLINED);
    CHECK(fill(V9X_GF108_REGION_START, 4096ul, 0l, 0l, 1l, 1l, 4ul,
               1ul) == V9X_BLT_DECLINED);
    CHECK(fill(V9X_GF108_REGION_START - 4096ul, 4096ul, 0l, 0l, 1024l,
               2l, 4ul, 1ul) == V9X_BLT_DECLINED);
    /* Rows of 8 bytes: not 16 of them reach a boundary past a whole row. */
    CHECK(fill(0ul, 8ul, 0l, 0l, 2l, 40l, 4ul, 1ul) == V9X_BLT_DECLINED);
    CHECK(fill(0ul, 260ul, 0l, 0l, 2l, 40l, 4ul, 1ul) == V9X_BLT_DECLINED);
    CHECK(v9x_gf108_serial == serial);
    /* The last bytes below the region are the heap's. */
    CHECK(copy(0ul, 4096ul, V9X_GF108_REGION_START - 4096ul, 4096ul, 0l, 0l,
               0l, 0l, 1024l, 1l, 4ul) == V9X_BLT_DONE);
    CHECK(v9x_engine32_gf108.wait_idle(1) == 1);
    CHECK(memcmp(v9x_vram, (BYTE *)v9x_vram + V9X_GF108_REGION_START -
                 4096ul, 4096u) == 0);
}

/* With nothing queued, what a fill or a lock asks costs no bus access. */
static void test_idle_is_free(void)
{
    DWORD reads = register_reads;
    DWORD writes = register_writes;

    CHECK(v9x_engine32_gf108.validate_status() == 1);
    CHECK(v9x_engine32_gf108.status_validated() == 1);
    CHECK(v9x_engine32_gf108.wait_idle(1) == 1);
    CHECK(v9x_engine32_gf108.can_blt() == 1);
    CHECK(register_reads == reads && register_writes == writes);
}

/* The host unit reset with a copy still queued: the wait starts a channel
 * afresh and does not run out. */
static void test_lost_copies(void)
{
    DWORD starts = v9x_hal->engine.reset_count;

    EnterCriticalSection(&card);
    CHECK(copy(0ul, 256ul, 0x00700000ul, 256ul, 0l, 0l, 0l, 0l, 8l, 8l,
               4ul) == V9X_BLT_DONE);
    v9x_gf108_write32(V9X_GF108_PMC_ENABLE, V9X_GF108_GR_UNITS);
    v9x_gf108_write32(V9X_GF108_PMC_ENABLE, ALL_UNITS);
    /* So that the model does not find the old GP_PUT. */
    v9x_vram[(V9X_USERD_AT + V9X_GF108_USERD_GP_PUT) / 4ul] = 0ul;
    LeaveCriticalSection(&card);
    CHECK(v9x_engine32_gf108.wait_idle(1) == 1);
    CHECK(v9x_hal->engine.reset_count == starts + 1ul);
    CHECK(v9x_hal->engine.idle_timeouts == 0ul);
    test_random(20ul);
}

/*
 * Direct3D's pieces of the stream among DirectDraw's copies: none is handed
 * out again before the channel is done with the submission it went with, and
 * one count serves both.
 */
#define PIECES 1024ul
static void test_stream(DWORD count)
{
    static struct {
        DWORD offset;
        DWORD bytes;
        DWORD number;
    } piece[PIECES];
    v9x_u32 words[32];
    struct v9x_ga102_push push;
    volatile DWORD *memory;
    DWORD generation = 0ul;
    DWORD other = 0ul;
    DWORD address;
    DWORD bytes;
    DWORD done;
    DWORD n;
    DWORD at;

    /* An earlier channel's numbers mean nothing on this one. */
    memset(piece, 0, sizeof piece);
    CHECK(v9x_gf108_3d_ready(&generation) == 1);
    for (n = 0ul; n < count && failures == 0u; ++n) {
        bytes = ((DWORD)rand() * 37ul) % V9X_GA102_STREAM_SEGMENT + 1ul;
        if (!v9x_gf108_3d_take(bytes, &memory, &address)) {
            CHECK(!"no piece");
            return;
        }
        CHECK(address >= V9X_GF108_REGION_START + V9X_GF108_REGION_STREAM &&
              address + bytes <= V9X_GF108_REGION_START +
                                 V9X_GF108_REGION_CODE);
        CHECK((address & 0xfful) == 0ul);
        done = *v9x_gf108_region(V9X_GF108_SEMAPHORE);
        for (at = 0ul; at < PIECES; ++at) {
            CHECK(piece[at].bytes == 0ul || piece[at].number <= done ||
                  address + bytes <= piece[at].offset ||
                  piece[at].offset + piece[at].bytes <= address);
        }
        v9x_ga102_push_init(&push, words, 32ul);
        CHECK(v9x_gf108_3d_submit(memory, address, &push, 1) == 1);
        piece[n % PIECES].offset = address;
        piece[n % PIECES].bytes = bytes;
        piece[n % PIECES].number = v9x_gf108_serial;
        if (n % 5ul == 0ul) {
            test_random(1ul);
            ++other;
        }
    }
    CHECK(v9x_gf108_3d_idle() == 1);
    CHECK(*v9x_gf108_region(V9X_GF108_SEMAPHORE) == v9x_gf108_serial);
    CHECK(v9x_hal->engine.idle_timeouts == 0ul && other != 0ul);
    /* One that would not fit a segment is refused, and one whose words ran
     * out is not sent. */
    CHECK(v9x_gf108_3d_take(V9X_GA102_STREAM_SEGMENT + 1ul, &memory,
                            &address) == 0);
    CHECK(v9x_gf108_3d_take(256ul, &memory, &address) == 1);
    v9x_ga102_push_init(&push, words, 2ul);
    done = v9x_gf108_serial;
    CHECK(v9x_gf108_3d_submit(memory, address, &push, 1) == 0);
    CHECK(v9x_gf108_serial == done);
    test_random(20ul);
}

/* Queries: their memory is the region's own and survives drawing, and a
 * number is done when the channel is, or when it is an earlier channel's. */
static void test_reports(void)
{
    v9x_u32 words[32];
    struct v9x_ga102_push push;
    volatile DWORD *reports;
    volatile DWORD *memory;
    DWORD address;
    DWORD index;
    DWORD last;
    DWORD generation;

    CHECK(v9x_gf108_3d_ready(&generation) == 1);
    reports = v9x_gf108_3d_reports(&address);
    CHECK(reports == v9x_gf108_region(address - V9X_GF108_REGION_START));
    CHECK(address + V9X_GA102_3D_REPORTS_BYTES <= V9X_GF108_MAP_BYTES &&
          (address & 15ul) == 0ul);
    for (index = 0ul; index < V9X_GA102_3D_REPORTS_BYTES / 4ul; ++index) {
        reports[index] = index ^ 0x5a5a5a5aul;
    }
    test_random(50ul);
    EnterCriticalSection(&card);
    CHECK(v9x_gf108_3d_take(4096ul, &memory, &address) == 1);
    v9x_ga102_push_init(&push, words, 32ul);
    /* settle: the model knows the host's release, not the class's. */
    CHECK(v9x_gf108_3d_submit(memory, address, &push, 1) == 1);
    last = v9x_gf108_3d_last();
    CHECK(last == v9x_gf108_serial);
    CHECK(v9x_gf108_3d_reached(last) == 0);
    LeaveCriticalSection(&card);
    CHECK(v9x_gf108_3d_idle() == 1);
    CHECK(v9x_gf108_3d_reached(last) == 1);
    /* More than this channel has counted. */
    CHECK(v9x_gf108_3d_reached(last + 1000ul) == 1);
    /* The tables made again, as after a mode set, leave it alone too. */
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_STATUS_VALIDATED;
    v9x_gf108_write32(V9X_GF108_PMC_ENABLE, V9X_GF108_GR_UNITS);
    v9x_gf108_write32(V9X_GF108_PMC_ENABLE, ALL_UNITS);
    test_random(20ul);
    for (index = 0ul; index < V9X_GA102_3D_REPORTS_BYTES / 4ul; ++index) {
        if (reports[index] != (index ^ 0x5a5a5a5aul)) {
            CHECK(!"a report written over");
            break;
        }
    }
}

/* The tables past the first 64 MiB: each address in a piece to itself, with
 * its kind; the rest to nothing. */
static void test_tables(void)
{
    static const struct {
        DWORD address;
        DWORD low;
        DWORD high;
    } want[] = {
        { 0x04000000ul, 0x00040001ul, 0x00000fe0ul },
        { 0x0bfff000ul, 0x000bfff1ul, 0x00000fe0ul },
        { 0x0c000000ul, 0x000c0001ul, 0x00000010ul },
        { 0x0f0ff000ul, 0x000f0ff1ul, 0x00000000ul },
        { 0x0f100000ul, 0x00000000ul, 0x00000000ul },
        { 0x10000000ul, 0x00100001ul, 0x00000fe0ul },
        { 0x18000000ul, 0x00180001ul, 0x00000110ul },
        { 0x1ffff000ul, 0x001ffff1ul, 0x00000110ul }
    };
    DWORD index;
    DWORD table;
    volatile DWORD *entry;

    for (index = 0ul; index < sizeof(want) / sizeof(want[0]); ++index) {
        table = *v9x_gf108_region(V9X_GF108_PGD + 4ul +
                                  (want[index].address >> 26) * 8ul);
        CHECK((table & 0xful) == 1ul);
        entry = (volatile DWORD *)((BYTE *)v9x_vram +
                                   ((table & ~0xful) << 8) +
                                   V9X_GF108_PTE_OFFSET(want[index].address));
        CHECK(entry[0] == want[index].low && entry[1] == want[index].high);
    }
    CHECK(*v9x_gf108_region(V9X_GF108_PGD + 4ul + 8ul * 8ul) == 0ul);
}

static void test_restarts(void)
{
    DWORD starts = v9x_hal->engine.reset_count;

    /* An Enable clears the flag; a whole channel is kept. */
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_STATUS_VALIDATED;
    CHECK(v9x_engine32_gf108.status_validated() == 0);
    test_random(20ul);
    CHECK(v9x_hal->engine.reset_count == starts);
    /* The region cleared by a mode set, which an Enable follows. */
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_STATUS_VALIDATED;
    memset((BYTE *)v9x_vram + V9X_GF108_REGION_START, 0,
           V9X_GF108_REGION_BYTES);
    test_random(20ul);
    CHECK(v9x_hal->engine.reset_count == starts + 1ul);
    /* Each unit reset behind the driver's back. */
    v9x_gf108_write32(V9X_GF108_PMC_ENABLE, V9X_GF108_GR_UNITS);
    v9x_gf108_write32(V9X_GF108_PMC_ENABLE, ALL_UNITS);
    test_random(20ul);
    CHECK(v9x_hal->engine.reset_count == starts + 2ul);
    v9x_gf108_write32(V9X_GF108_PMC_ENABLE, V9X_GF108_PMC_FIFO);
    test_random(20ul);
    CHECK(v9x_hal->engine.reset_count == starts + 3ul);
    /* Graphics off and on: both units look right again. */
    v9x_gf108_write32(V9X_GF108_PMC_ENABLE, V9X_GF108_PMC_FIFO);
    v9x_gf108_write32(V9X_GF108_PMC_ENABLE, ALL_UNITS);
    test_random(20ul);
    CHECK(v9x_hal->engine.reset_count == starts + 4ul);
    /* The DLL loaded afresh over a running channel. */
    v9x_gf108_up = 0ul;
    v9x_gf108_started = 0ul;
    v9x_gf108_serial = 0ul;
    v9x_gf108_put = 0ul;
    test_random(20ul);
    CHECK(v9x_hal->engine.reset_count == starts + 5ul);
    CHECK(v9x_hal->engine.idle_timeouts == 0ul);
}

/* Last: the engine does not come back from these. */
static void test_failures(void)
{
    DWORD writes;

    /* Stopped by an error: given up at once, not started again and not
     * waited for until the wait runs out. */
    CHECK(v9x_gf108_offered() == 1);
    EnterCriticalSection(&card);
    hung = 1ul;
    LeaveCriticalSection(&card);
    CHECK(copy(0ul, 256ul, 0x100000ul, 256ul, 0l, 0l, 0l, 0l, 8l, 8l,
               4ul) == V9X_BLT_DONE);
    writes = v9x_hal->engine.reset_count;
    EnterCriticalSection(&card);
    V9X_GR_AT(0x400100ul) = 0x00100000ul;
    V9X_GR_AT(0x400500ul) = 0ul;
    LeaveCriticalSection(&card);
    CHECK(v9x_engine32_gf108.wait_idle(0) == 0);
    CHECK(v9x_hal->engine.reset_count == writes);
    CHECK(v9x_hal->engine.idle_timeouts == 1ul);
    CHECK(v9x_gf108_offered() == 0);
    CHECK((v9x_enable & V9X_GF108_GR_UNITS) == 0ul);
    EnterCriticalSection(&card);
    hung = 0ul;
    v9x_vram[(V9X_USERD_AT + V9X_GF108_USERD_GP_PUT) / 4ul] = 0ul;
    v9x_gp_get = 0ul;
    LeaveCriticalSection(&card);
    v9x_gf108_given_up = 0ul;
    v9x_hal->engine.idle_timeouts = 0ul;
    test_random(20ul);

    CHECK(v9x_gf108_offered() == 1);
    EnterCriticalSection(&card);
    hung = 1ul;
    LeaveCriticalSection(&card);
    CHECK(copy(0ul, 256ul, 0x100000ul, 256ul, 0l, 0l, 0l, 0l, 8l, 8l,
               4ul) == V9X_BLT_DONE);
    CHECK(v9x_engine32_gf108.wait_idle(1) == 0);
    CHECK(v9x_hal->engine.idle_timeouts == 1ul);
    CHECK((v9x_enable & V9X_GF108_GR_UNITS) == 0ul);
    CHECK(v9x_gf108_offered() == 0);
    /* Flips go on: the record is still valid. */
    CHECK((v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul);
    CHECK(copy(0ul, 256ul, 0x100000ul, 256ul, 0l, 0l, 0l, 0l, 8l, 8l,
               4ul) == V9X_BLT_DECLINED);

    /* Another chip gets no register write at all. */
    v9x_gf108_given_up = 0ul;
    boot_word = 0x0a8280b1ul;
    writes = register_writes;
    CHECK(v9x_engine32_gf108.validate_status() == 0);
    CHECK(register_writes == writes);
    CHECK(v9x_gf108_offered() == 0);
}

int main(void)
{
    DWORD thread;
    DWORD index;

    v9x_vram = (v9x_u32 *)VirtualAlloc(0, V9X_WINDOW_BYTES, MEM_COMMIT,
                                       PAGE_READWRITE);
    expect = (BYTE *)malloc(TESTED_BYTES);
    if (v9x_vram == 0 || expect == 0 || !v9x_model_graphics()) {
        printf("FAIL no memory\n");
        return 2;
    }
    for (index = 0ul; index < TESTED_BYTES / 4ul; ++index) {
        v9x_vram[index] = index * 0x9e3779b1ul;
    }
    memcpy(expect, v9x_vram, TESTED_BYTES);
    InitializeCriticalSection(&card);
    v9x_hal = &shared;
    shared.fb.flags = V9X_DD_FB_VALID;
    shared.fb.linear_base = (DWORD)v9x_vram;
    shared.engine.flags = V9X_DD_ENGINE_VALID;
    shared.engine.engine_type = V9X_DD_ENGINE_TYPE_GF100;
    shared.engine.engine_caps = V9X_DD_ENGINE_CAP_FLIP |
                                V9X_DD_ENGINE_CAP_SOLID_FILL |
                                V9X_DD_ENGINE_CAP_SCREEN_COPY;
    shared.engine.control_linear_base = 1ul;
    shared.engine.mapped_aperture_bytes = 0x01000000ul;
    shared.engine.reserve_offset = V9X_GF108_REGION_START;
    CreateThread(0, 0ul, host_unit, 0, 0ul, &thread);

    /* No room for the region, or no register window: no engine. */
    shared.engine.reserve_offset = 0ul;
    CHECK(v9x_gf108_offered() == 0);
    shared.engine.reserve_offset = V9X_GF108_REGION_START;
    shared.engine.control_linear_base = 0ul;
    CHECK(v9x_gf108_offered() == 0);
    shared.engine.control_linear_base = 1ul;
    CHECK(register_writes == 0ul);
    /* Less memory than Direct3D wants: DirectDraw's engine alone. */
    partition = 0x100ul;
    CHECK(v9x_gf108_offered() == 1 && v9x_gf108_3d_possible() == 0);
    CHECK(v9x_engine32_gf108.caps_withheld() == V9X_DD_ENGINE_CAP_D3D);
    partition = 0x200ul;
    v9x_gf108_roomy = 0ul;
    CHECK(v9x_gf108_3d_possible() == 1);
    CHECK(v9x_engine32_gf108.caps_withheld() == 0ul);

    test_random(3000ul);
    CHECK(v9x_hal->engine.reset_count == 1ul);
    test_bands();
    test_declined();
    test_idle_is_free();
    test_lost_copies();
    test_tables();
    test_stream(3000ul);
    test_reports();
    test_restarts();
    test_stream(200ul);
    test_failures();
    printf("%s: %u failures\n", failures == 0u ? "PASS" : "FAIL", failures);
    return failures == 0u ? 0 : 1;
}
