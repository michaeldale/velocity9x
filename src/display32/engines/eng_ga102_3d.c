/*
 * NVIDIA GA102 (GeForce RTX 3080): when the graphics engine is started, for
 * V9XHAL.DLL. Step 4 of docs\plans\nvidia-ga102-3d.md. How is
 * src\chipsets\nvidia\ga102\ga102_start.c, host-tested against a model of
 * the card; this file finds the owner's files, lends the memory and keeps
 * the answer.
 *
 * It runs at the first Direct3D use, never at boot, and once in a Windows
 * start: the protected region it makes stays until a restart, and what
 * failed half way cannot be begun again. The answer is therefore kept in
 * the mini-VDD's buffer (V9XMINI_FN_GA102_3D_MAP), which outlasts this DLL;
 * a static here is gone when the last DirectDraw program ends.
 *
 * NVIDIA's twelve signed files are the owner's to fetch: we name them, we
 * do not ship them. Without all twelve, each the very file, the card is not
 * touched and the driver stays as it is, in 2D. That may be tried again,
 * so putting the files there needs no restart.
 *
 * Later uses draw a rectangle with each class and compare it, which shows
 * whether a mode change or a DOS box in between took the channel away.
 *
 * The second half is the channel's daily life, for d3d\d3d_ga102.c: which
 * memory it sees, and the ring that words are given to it through.
 */
#include "../ddhal_internal.h"
#include "velocity9x/ga102_d3d.h"
#include "velocity9x/ga102_start.h"
#include "velocity9x/diagpaths.h"

/* In the Windows folder, under linux-firmware's own names. */
#define V9X_GA102_3D_FOLDER      "\\V9XGA102\\"
#define V9X_GA102_3D_LOG         V9X_DIAG_PATH("V9XGA3D.TXT")

static HANDLE v9x_ga102_3d_log = INVALID_HANDLE_VALUE;

/* text after to[at], and where it ends; limit is to's size. */
static DWORD v9x_ga102_3d_append(char *to, DWORD at, DWORD limit,
                                 const char *text)
{
    while (*text != '\0' && at + 1ul < limit) {
        to[at++] = *text++;
    }
    to[at] = '\0';
    return at;
}

/* key=text, one write a line. */
static void v9x_ga102_3d_say(const char *key, const char *text)
{
    char line[128];
    DWORD at;
    DWORD written;

    if (v9x_ga102_3d_log == INVALID_HANDLE_VALUE) {
        return;
    }
    at = v9x_ga102_3d_append(line, 0ul, sizeof(line) - 2ul, key);
    at = v9x_ga102_3d_append(line, at, sizeof(line) - 2ul, "=");
    at = v9x_ga102_3d_append(line, at, sizeof(line) - 2ul, text);
    at = v9x_ga102_3d_append(line, at, sizeof(line), "\r\n");
    (void)WriteFile(v9x_ga102_3d_log, line, at, &written, 0);
}

static void v9x_ga102_3d_note(const char *name, v9x_u32 value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[9];
    DWORD index;

    for (index = 0ul; index < 8ul; ++index) {
        text[index] = digits[(value >> ((7ul - index) * 4ul)) & 0xful];
    }
    text[8] = '\0';
    v9x_ga102_3d_say(name, text);
}

/* Written through, so a stop of the machine leaves the last stage. */
static void v9x_ga102_3d_log_open(int fresh)
{
    v9x_ga102_3d_log = v9x_debug_file(V9X_GA102_3D_LOG, FILE_SHARE_READ,
                                      fresh ? CREATE_ALWAYS : OPEN_ALWAYS,
                                      FILE_ATTRIBUTE_NORMAL |
                                      FILE_FLAG_WRITE_THROUGH);
    if (v9x_ga102_3d_log != INVALID_HANDLE_VALUE) {
        SetFilePointer(v9x_ga102_3d_log, 0l, 0, FILE_END);
    }
}

static void v9x_ga102_3d_log_close(void)
{
    if (v9x_ga102_3d_log != INVALID_HANDLE_VALUE) {
        CloseHandle(v9x_ga102_3d_log);
        v9x_ga102_3d_log = INVALID_HANDLE_VALUE;
    }
}

static v9x_u32 v9x_ga102_3d_read(v9x_u32 offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_ga102_3d_write(v9x_u32 offset, v9x_u32 value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) =
        value;
}

/* The file into words, and whether it is NVIDIA's, byte for byte. */
static int v9x_ga102_3d_file(const struct v9x_ga102_file *file,
                             v9x_u32 *words)
{
    char path[MAX_PATH + 40];
    HANDLE handle;
    DWORD length = GetWindowsDirectoryA(path, MAX_PATH);
    DWORD bytes = 0ul;
    int good;

    if (length == 0ul || length >= MAX_PATH) {
        return 0;
    }
    length = v9x_ga102_3d_append(path, length, sizeof(path),
                                 V9X_GA102_3D_FOLDER);
    (void)v9x_ga102_3d_append(path, length, sizeof(path), file->name);
    handle = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (handle == INVALID_HANDLE_VALUE) {
        v9x_ga102_3d_say("MissingFile", file->name);
        return 0;
    }
    good = GetFileSize(handle, 0) == file->bytes &&
           ReadFile(handle, words, file->bytes, &bytes, 0) &&
           v9x_ga102_file_check(file, (const v9x_u8 *)words, bytes) ==
               V9X_GA102_FILE_GOOD;
    CloseHandle(handle);
    if (!good) {
        v9x_ga102_3d_say("WrongFile", file->name);
    }
    return good;
}

/* All twelve, one after another from words on. */
static int v9x_ga102_3d_files(struct v9x_ga102_start *start, v9x_u32 *words)
{
    const struct v9x_ga102_file *file;
    DWORD index;

    for (index = 0ul; index < V9X_GA102_FILE_COUNT; ++index) {
        file = v9x_ga102_file(index);
        if (!v9x_ga102_3d_file(file, words)) {
            return 0;
        }
        start->file[index].words = words;
        start->file[index].bytes = file->bytes;
        words += (file->bytes + 3ul) / 4ul;
    }
    return 1;
}

static DWORD v9x_ga102_3d_file_bytes(void)
{
    DWORD bytes = 0ul;
    DWORD index;

    for (index = 0ul; index < V9X_GA102_FILE_COUNT; ++index) {
        bytes += (v9x_ga102_file(index)->bytes + 3ul) & ~3ul;
    }
    return bytes;
}

static void v9x_ga102_3d_first(struct v9x_ga102_start *start,
                               volatile DWORD *record)
{
    const char *bad;
    DWORD ticks;

    v9x_ga102_3d_log_open(1);
    if (!v9x_ga102_3d_files(start, (v9x_u32 *)(start + 1))) {
        v9x_ga102_3d_say("Result", "no-files");
        return;
    }
    record[V9X_GA102_RECORD_AT_STATE] = V9X_GA102_3D_STARTING;
    ticks = GetTickCount();
    bad = v9x_ga102_start_run(start);
    v9x_ga102_3d_note("Milliseconds", GetTickCount() - ticks);
    if (bad != 0) {
        v9x_ga102_3d_say("Reason", bad);
    }
    v9x_ga102_3d_say("Result", bad == 0 ? "running" : "failed");
    record[V9X_GA102_RECORD_AT_STATE] = bad == 0 ? V9X_GA102_3D_RUNNING :
                                                   V9X_GA102_3D_FAILED;
}

static void v9x_ga102_3d_again(struct v9x_ga102_start *start,
                               volatile DWORD *record)
{
    const char *bad;

    v9x_ga102_3d_log_open(0);
    v9x_ga102_3d_note("Check", ++record[V9X_GA102_RECORD_AT_CHECKS]);
    v9x_ga102_3d_note("Mode", (v9x_hal->fb.width << 16) |
                              v9x_hal->fb.height);
    bad = v9x_ga102_start_check(start);
    v9x_ga102_3d_say("CheckResult", bad == 0 ? "draws" : bad);
    if (bad != 0) {
        record[V9X_GA102_RECORD_AT_STATE] = V9X_GA102_3D_FAILED;
    }
}

/* The driver's page of the mini-VDD's buffer, null without that buffer. */
static volatile DWORD *v9x_ga102_3d_record(void)
{
    volatile DWORD *record;

    if (v9x_hal == 0 || v9x_hal->engine.gtt_linear_base == 0ul ||
        v9x_hal->engine.ring_linear_base == 0ul ||
        v9x_hal->engine.ring_bytes != V9X_GA102_BUFFER_BYTES) {
        return 0;
    }
    record = (volatile DWORD *)(v9x_hal->engine.ring_linear_base +
                                V9X_GA102_RECORD);
    return record[V9X_GA102_RECORD_AT_MAGIC] == V9X_GA102_RECORD_MAGIC ?
           record : 0;
}

/* Name and size only: DriverInit asks, and the start reads them whole. */
static int v9x_ga102_3d_files_there(void)
{
    char path[MAX_PATH + 40];
    const struct v9x_ga102_file *file;
    HANDLE handle;
    DWORD folder = GetWindowsDirectoryA(path, MAX_PATH);
    DWORD index;
    int good;

    if (folder == 0ul || folder >= MAX_PATH) {
        return 0;
    }
    folder = v9x_ga102_3d_append(path, folder, sizeof(path),
                                 V9X_GA102_3D_FOLDER);
    for (index = 0ul; index < V9X_GA102_FILE_COUNT; ++index) {
        file = v9x_ga102_file(index);
        (void)v9x_ga102_3d_append(path, folder, sizeof(path), file->name);
        handle = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
        if (handle == INVALID_HANDLE_VALUE) {
            return 0;
        }
        good = GetFileSize(handle, 0) == file->bytes;
        CloseHandle(handle);
        if (!good) {
            return 0;
        }
    }
    return 1;
}

int v9x_ga102_3d_possible(void)
{
    volatile DWORD *record = v9x_ga102_3d_record();

    if (record == 0) {
        return 0;
    }
    if (record[V9X_GA102_RECORD_AT_STATE] == V9X_GA102_3D_RUNNING) {
        return 1;
    }
    return record[V9X_GA102_RECORD_AT_STATE] == V9X_GA102_3D_UNTRIED &&
           v9x_ga102_3d_files_there();
}

/* ---- The channel once it runs. ---- */

/* The channel's own runlist and its doorbell (ga102_start.c). */
#define V9X_GA102_3D_DOORBELL    (0xc00000ul + V9X_GA102_RL_DOORBELL)
#define V9X_GA102_3D_CHANNEL     1ul
#define V9X_GA102_3D_BAR_FLUSH   0x070000ul
#define V9X_GA102_3D_BAR_BUSY    0x00000002ul
/* Reads of about 1 us each, as eng_ga102.c's. */
#define V9X_GA102_3D_SPINS       3000000ul
#define V9X_GA102_3D_REG_SPINS   200000ul
/* In the work area, past what the start uses (ga102_start.h): the
 * programs, and where pixel counts are written. */
#define V9X_GA102_3D_CODE        0x00d00000ul
#define V9X_GA102_3D_REPORTS     0x00dc0000ul
#define V9X_GA102_3D_LARGE       0x00200000ul
/* Behind the work area, where only the CPU and the page walk go: the
 * directories after the first, 512 MiB each, and the window's tables of
 * small pages. Offsets from the work area, as its parts have. */
#define V9X_GA102_3D_DIRECTORY   0x20000000ul
#define V9X_GA102_3D_DIRECTORIES 0x00e00000ul
#define V9X_GA102_3D_MORE        2ul
#define V9X_GA102_3D_TABLES \
    (V9X_GA102_3D_DIRECTORIES + V9X_GA102_3D_MORE * V9X_GA102_SMALL_PAGE)
/* A directory's own entry, in the one above: 8 bytes, address >> 4 and the
 * target, video memory (ga102_chan.c, V9X_GA102_PDE_VRAM). */
#define V9X_GA102_3D_ENTRY_VIDEO 0x00000002ul
typedef char v9x_ga102_3d_assert_reports[
    (V9X_GA102_3D_CODE + V9X_GA102_3D_CODE_BYTES <= V9X_GA102_3D_REPORTS &&
     V9X_GA102_3D_REPORTS + V9X_GA102_3D_REPORTS_BYTES <=
         V9X_GA102_3D_WORK_BYTES &&
     V9X_GA102_3D_DIRECTORIES >= V9X_GA102_3D_WORK_BYTES &&
     V9X_GA102_3D_WORK + V9X_GA102_3D_TABLES +
         V9X_GA102_VM_BLOCK_BYTES / V9X_GA102_3D_LARGE *
         V9X_GA102_SMALL_TABLE_BYTES <=
         V9X_GA102_3D_MEMORY + V9X_GA102_3D_MAPPED_BYTES) ? 1 : -1];
/* Nothing over anything else. The first directory has the work area and the
 * slots, the second the window, the third the pool, which is video memory of
 * the same address, as the slots are: past the tables above too. */
typedef char v9x_ga102_3d_assert_map[
    (V9X_GA102_VM_WINDOW == V9X_GA102_3D_DIRECTORY &&
     V9X_GA102_MAP_BYTES <= V9X_GA102_VM_WINDOW_BYTES &&
     V9X_GA102_VM_WINDOW + V9X_GA102_VM_BLOCK_BYTES <=
         V9X_GA102_VM_SCREEN &&
     V9X_GA102_VM_SCREEN + V9X_GA102_VM_SCREEN_BYTES ==
         V9X_GA102_VM_WINDOW + V9X_GA102_VM_WINDOW_BYTES &&
     V9X_GA102_VM_WINDOW_BYTES <= V9X_GA102_3D_DIRECTORY &&
     V9X_GA102_VM_POOL == 2ul * V9X_GA102_3D_DIRECTORY &&
     V9X_GA102_VM_POOL_BYTES <= V9X_GA102_3D_DIRECTORY &&
     V9X_GA102_3D_MEMORY + V9X_GA102_3D_MAPPED_BYTES <=
         V9X_GA102_VM_ZETA16 &&
     V9X_GA102_VM_ZETA16 + V9X_GA102_VM_SLOTS * V9X_GA102_VM_ZETA16_BYTES <=
         V9X_GA102_VM_COLOUR &&
     V9X_GA102_VM_COLOUR + V9X_GA102_VM_SLOTS * V9X_GA102_VM_SLOT_BYTES <=
         V9X_GA102_VM_ZETA &&
     V9X_GA102_VM_ZETA + V9X_GA102_VM_SLOTS * V9X_GA102_VM_SLOT_BYTES <=
         V9X_GA102_3D_DIRECTORY) ? 1 : -1];
/* The mini-VDD's page list has room for a whole block. */
typedef char v9x_ga102_3d_assert_pages[
    V9X_GA102_PAGES + V9X_GA102_VM_BLOCK_BYTES / V9X_GA102_SMALL_PAGE * 4ul <=
    V9X_GA102_BUFFER_BYTES ? 1 : -1];
/* Past any number an earlier load of this DLL can still have in flight. */
#define V9X_GA102_3D_NUMBER_STEP 0x00010000ul

/* Shared by every process, as the engine is. attached: the rest holds. */
static DWORD v9x_ga102_3d_attached;
static DWORD v9x_ga102_3d_generation;
static DWORD v9x_ga102_3d_put;
static DWORD v9x_ga102_3d_done;
/* The last of the drawing of the frame shown last (v9x_ga102_3d_pace). */
static DWORD v9x_ga102_3d_shown;
static struct v9x_ga102_stream v9x_ga102_3d_stream;
/* What the window shows: 0 nothing yet, else video memory or a block of
 * system memory, by its address and the serial of its page list. */
#define V9X_GA102_3D_WINDOW_VIDEO 1ul
static DWORD v9x_ga102_3d_window;
static DWORD v9x_ga102_3d_window_serial;

static volatile DWORD *v9x_ga102_3d_work(DWORD offset)
{
    return (volatile DWORD *)(v9x_hal->engine.gtt_linear_base +
                              (V9X_GA102_3D_WORK - V9X_GA102_3D_MEMORY) +
                              offset);
}

/*
 * What the engine was given and did not finish, for tools on another machine:
 * its GPFIFO places, then the entry it stands at and the one before, the
 * segment of the stream that entry's words are in, whole, and the shader
 * programs. The words name each address they use.
 */
#define V9X_GA102_3D_STUCK_WORDS 8ul

static void v9x_ga102_3d_dump(void)
{
    static DWORD header[V9X_GA102_3D_STUCK_WORDS];
    DWORD get = *v9x_ga102_3d_work(V9X_GA102_USERD + V9X_GA102_USERD_GP_GET) %
                V9X_GA102_GPFIFO_ENTRIES;
    DWORD before = (get + V9X_GA102_GPFIFO_ENTRIES - 1ul) %
                   V9X_GA102_GPFIFO_ENTRIES;
    DWORD first = V9X_GA102_3D_WORK + V9X_GA102_3D_FIRST;
    DWORD segment;
    DWORD written;
    HANDLE file;

    header[0] = 0x4b545347ul;           /* "GSTK" */
    header[1] = get;
    header[2] = v9x_ga102_3d_put;
    header[3] = *v9x_ga102_3d_work(V9X_GA102_GPFIFO + get * 8ul);
    header[4] = *v9x_ga102_3d_work(V9X_GA102_GPFIFO + get * 8ul + 4ul);
    header[5] = *v9x_ga102_3d_work(V9X_GA102_GPFIFO + before * 8ul);
    header[6] = *v9x_ga102_3d_work(V9X_GA102_GPFIFO + before * 8ul + 4ul);
    segment = (header[3] & ~3ul) >= first ?
              ((header[3] & ~3ul) - first) / V9X_GA102_STREAM_SEGMENT : 0ul;
    header[7] = first + segment * V9X_GA102_STREAM_SEGMENT;
    if (segment >= V9X_GA102_STREAM_SEGMENTS) {
        return;
    }
    file = v9x_debug_file("C:\\V9XDIAG\\V9XGASTK.BIN", 0ul, CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    (void)WriteFile(file, header, sizeof(header), &written, 0);
    (void)WriteFile(file, (const void *)v9x_ga102_3d_work(
                              V9X_GA102_3D_FIRST +
                              segment * V9X_GA102_STREAM_SEGMENT),
                    V9X_GA102_STREAM_SEGMENT, &written, 0);
    (void)WriteFile(file, (const void *)v9x_ga102_3d_work(V9X_GA102_3D_CODE),
                    V9X_GA102_3D_CODE_BYTES, &written, 0);
    CloseHandle(file);
}

/* The engine is not used again until Windows restarts, by any program. */
static void v9x_ga102_3d_fail(const char *reason)
{
    static const struct {
        const char *name;
        DWORD reg;
    } regs[] = {
        { "GraphicsIntr", 0x400100ul },
        { "GraphicsTrap", 0x400108ul },
        /* A class error (bit 20 above): its code, then the subchannel and
         * method (bits 18-16 and 13-2) and the data refused, as nouveau's
         * gf100_gr_intr reads them. */
        { "GraphicsCode", 0x400110ul },
        { "GraphicsMethod", 0x400704ul },
        { "GraphicsData", 0x400708ul },
        { "GraphicsDataHigh", 0x40070cul },
        /* What of it is busy, and where the two units that read the channel
         * stand (dev_pbdma.h: entries, words, the method at hand). */
        { "GraphicsStatus", 0x400700ul },
        { "GraphicsActive0", 0x400380ul },
        { "GraphicsActive1", 0x400384ul },
        { "GraphicsActive2", 0x400388ul },
        { "GraphicsActive4", 0x400390ul },
        { "HostAGpPut", 0x040000ul },
        { "HostAGpGet", 0x040014ul },
        { "HostAGet", 0x040018ul },
        { "HostAPut", 0x04005cul },
        { "HostAHeader", 0x040084ul },
        { "HostAMethod", 0x0400c0ul },
        { "HostAData", 0x0400c4ul },
        { "HostAStatus", 0x040100ul },
        { "HostAChannel", 0x040120ul },
        { "HostBGpPut", 0x040800ul },
        { "HostBGpGet", 0x040814ul },
        { "HostBGet", 0x040818ul },
        { "HostBMethod", 0x0408c0ul },
        { "HostBStatus", 0x040900ul },
        { "HostAIntr0", 0x040108ul },
        { "HostAIntr1", 0x040148ul },
        { "HostBIntr0", 0x040908ul },
        { "HostBIntr1", 0x040948ul },
        { "Fault80", 0xb83080ul },
        { "Fault84", 0xb83084ul },
        { "Fault88", 0xb83088ul },
        { "Fault8C", 0xb8308cul },
        { "Fault90", 0xb83090ul },
        { "Fault94", 0xb83094ul }
    };
    volatile DWORD *record = v9x_ga102_3d_record();
    DWORD index;

    v9x_ga102_3d_attached = 0ul;
    if (record == 0) {
        return;
    }
    record[V9X_GA102_RECORD_AT_STATE] = V9X_GA102_3D_FAILED;
    v9x_ga102_3d_log_open(0);
    v9x_ga102_3d_say("Stopped", reason);
    v9x_ga102_3d_note("Submitted", v9x_ga102_3d_stream.submitted);
    v9x_ga102_3d_note("Done", *v9x_ga102_3d_work(V9X_GA102_SEMAPHORE));
    v9x_ga102_3d_note("GpPut", v9x_ga102_3d_put);
    v9x_ga102_3d_note("GpGet", *v9x_ga102_3d_work(
        V9X_GA102_USERD + V9X_GA102_USERD_GP_GET));
    for (index = 0ul; index < sizeof(regs) / sizeof(regs[0]); ++index) {
        v9x_ga102_3d_note(regs[index].name,
                          v9x_ga102_3d_read(regs[index].reg));
    }
    v9x_ga102_3d_log_close();
    v9x_ga102_3d_dump();
}

static int v9x_ga102_3d_clear(DWORD offset, DWORD mask)
{
    DWORD spins = V9X_GA102_3D_REG_SPINS;

    while ((v9x_ga102_3d_read(offset) & mask) != 0ul) {
        if (spins-- == 0ul) {
            return 0;
        }
    }
    return 1;
}

static void v9x_ga102_3d_ring(DWORD address, DWORD count);

/* A release of number behind whatever is on the ring. */
static void v9x_ga102_3d_put_release(DWORD number)
{
    v9x_u32 words[V9X_GA102_3D_RELEASE_WORDS];
    volatile DWORD *place = v9x_ga102_3d_work(V9X_GA102_3D_WORDS);
    struct v9x_ga102_push push;
    DWORD index;

    v9x_ga102_push_init(&push, words, V9X_GA102_3D_RELEASE_WORDS);
    v9x_ga102_push_release(&push, V9X_GA102_3D_WORK + V9X_GA102_SEMAPHORE,
                           number);
    for (index = 0ul; index < push.count; ++index) {
        place[index] = words[index];
    }
    v9x_ga102_3d_ring(V9X_GA102_3D_WORK + V9X_GA102_3D_WORDS, push.count);
}

/*
 * A program ended by force can stop between taking a number and ringing the
 * doorbell for it: the engine then waits for work, and the next program for
 * the engine (M-Y594FB, 2027-01-01: put 121h, the host's 120h, no fault). So
 * one more release goes in before the engine is given up; it brings the
 * number whether or not the work before it was whole. One that is truly
 * stuck does not reach it.
 */
static int v9x_ga102_3d_wait(DWORD number)
{
    DWORD spins = V9X_GA102_3D_SPINS;
    int again = 0;

    while (!v9x_ga102_stream_done(number, v9x_ga102_3d_done)) {
        v9x_ga102_3d_done = *v9x_ga102_3d_work(V9X_GA102_SEMAPHORE);
        if (spins-- == 0ul) {
            if (again) {
                v9x_ga102_3d_fail("the engine did not finish");
                return 0;
            }
            again = 1;
            spins = V9X_GA102_3D_SPINS;
            v9x_ga102_3d_log_open(0);
            v9x_ga102_3d_note("RangAgainFor", v9x_ga102_3d_stream.submitted);
            v9x_ga102_3d_log_close();
            v9x_ga102_3d_put_release(v9x_ga102_3d_stream.submitted);
        }
    }
    return 1;
}

/* What was written to a page table is what the engine goes by. */
static int v9x_ga102_3d_flush(void)
{
    v9x_wc_drain();
    v9x_ga102_3d_write(V9X_GA102_3D_BAR_FLUSH, 1ul);
    if (!v9x_ga102_3d_clear(V9X_GA102_3D_BAR_FLUSH,
                            V9X_GA102_3D_BAR_BUSY)) {
        return 0;
    }
    v9x_ga102_3d_write(V9X_GA102_FLUSH_PDB_LOW,
                       (V9X_GA102_3D_WORK + V9X_GA102_PD3) >> 8);
    v9x_ga102_3d_write(V9X_GA102_FLUSH_PDB_HIGH, 0ul);
    v9x_ga102_3d_write(V9X_GA102_FLUSH_TRIGGER,
                       V9X_GA102_FLUSH_GO | V9X_GA102_FLUSH_PAGE_ALL);
    return v9x_ga102_3d_clear(V9X_GA102_FLUSH_TRIGGER, V9X_GA102_FLUSH_GO);
}

static void v9x_ga102_3d_page(DWORD address, const v9x_u32 *words)
{
    DWORD at = V9X_GA102_PD0_ENTRY(address);
    volatile DWORD *entry;
    DWORD index;

    if (address >= V9X_GA102_3D_DIRECTORY) {
        at = at - V9X_GA102_PD0 + V9X_GA102_3D_DIRECTORIES +
             (address / V9X_GA102_3D_DIRECTORY - 1ul) * V9X_GA102_SMALL_PAGE;
    }
    entry = v9x_ga102_3d_work(at);
    for (index = 0ul; index < 4ul; ++index) {
        entry[index] = words[index];
    }
}

/* The directories after the first, empty, and named in the one above them.
 * The start (ga102_chan.c) made the first alone. The channel is idle. */
static void v9x_ga102_3d_directories(void)
{
    volatile DWORD *more = v9x_ga102_3d_work(V9X_GA102_3D_DIRECTORIES);
    volatile DWORD *above;
    DWORD index;

    for (index = 0ul; index < V9X_GA102_3D_MORE * V9X_GA102_SMALL_PAGE / 4ul;
         ++index) {
        more[index] = 0ul;
    }
    for (index = 0ul; index < V9X_GA102_3D_MORE; ++index) {
        above = v9x_ga102_3d_work(V9X_GA102_PD1 + (index + 1ul) * 8ul);
        above[0] = ((V9X_GA102_3D_WORK + V9X_GA102_3D_DIRECTORIES +
                     index * V9X_GA102_SMALL_PAGE) >> 4) |
                   V9X_GA102_3D_ENTRY_VIDEO;
        above[1] = 0ul;
    }
}

/* Video memory at its own address, in the kind its tiled surfaces want. */
static void v9x_ga102_3d_tiled(DWORD address, DWORD bytes, DWORD kind)
{
    v9x_u32 words[4];
    DWORD at;

    for (at = 0ul; at < bytes; at += V9X_GA102_3D_LARGE) {
        v9x_ga102_page_large(address + at, kind, words);
        v9x_ga102_3d_page(address + at, words);
    }
}

/*
 * DirectDraw's surfaces in the window: the BIOS's 16 MiB of video memory and
 * the second heap (ga102_fb.h), each at its own offset; or the block a
 * copied or converted mode keeps them in, page by page as the mini-VDD
 * listed it, and the screen such a mode shows. What is past either is not
 * mapped. The channel is idle.
 */
static int v9x_ga102_3d_show(DWORD window, DWORD serial, DWORD pages)
{
    volatile DWORD *entries = (volatile DWORD *)(
        v9x_hal->engine.ring_linear_base + V9X_GA102_PAGES);
    volatile DWORD *table = v9x_ga102_3d_work(V9X_GA102_3D_TABLES);
    v9x_u32 words[4];
    DWORD index;

    if (window != V9X_GA102_3D_WINDOW_VIDEO) {
        for (index = 0ul; index < V9X_GA102_VM_BLOCK_BYTES /
                                  V9X_GA102_SMALL_PAGE; ++index) {
            words[0] = 0ul;
            words[1] = 0ul;
            if (index < pages) {
                /* Bit 0 of an x86 page table entry: present. */
                if ((entries[index] & 1ul) == 0ul) {
                    return 0;
                }
                v9x_ga102_page_host(entries[index], words);
            }
            table[index * 2ul] = words[0];
            table[index * 2ul + 1ul] = words[1];
        }
    }
    for (index = 0ul; index < V9X_GA102_VM_WINDOW_BYTES /
                              V9X_GA102_3D_LARGE; ++index) {
        DWORD at = index * V9X_GA102_3D_LARGE;

        words[0] = 0ul;
        words[1] = 0ul;
        words[2] = 0ul;
        words[3] = 0ul;
        if (window == V9X_GA102_3D_WINDOW_VIDEO) {
            if (at < V9X_GA102_FB_BYTES ||
                (at >= V9X_GA102_HEAP_START &&
                 at - V9X_GA102_HEAP_START < V9X_GA102_HEAP_BYTES)) {
                v9x_ga102_page_large(at, 0ul, words);
            }
        } else if (at < V9X_GA102_VM_BLOCK_BYTES) {
            v9x_ga102_page_table(V9X_GA102_3D_WORK + V9X_GA102_3D_TABLES +
                                 index * V9X_GA102_SMALL_TABLE_BYTES, words);
        } else if (at >= V9X_GA102_VM_SCREEN - V9X_GA102_VM_WINDOW) {
            v9x_ga102_page_large(at - (V9X_GA102_VM_SCREEN -
                                       V9X_GA102_VM_WINDOW), 0ul, words);
        }
        v9x_ga102_3d_page(V9X_GA102_VM_WINDOW + index * V9X_GA102_3D_LARGE,
                          words);
    }
    v9x_ga102_3d_window = window;
    v9x_ga102_3d_window_serial = serial;
    return 1;
}

/* One ring entry for words already in place. */
static void v9x_ga102_3d_ring(DWORD address, DWORD count)
{
    volatile DWORD *ring = v9x_ga102_3d_work(V9X_GA102_GPFIFO +
                                             v9x_ga102_3d_put * 8ul);
    volatile DWORD *put = v9x_ga102_3d_work(V9X_GA102_USERD +
                                            V9X_GA102_USERD_GP_PUT);
    v9x_u32 entry[2];

    v9x_ga102_gp_entry(address, count, entry);
    ring[0] = entry[0];
    ring[1] = entry[1];
    v9x_wc_drain();
    v9x_ga102_3d_put = (v9x_ga102_3d_put + 1ul) % V9X_GA102_GPFIFO_ENTRIES;
    *put = v9x_ga102_3d_put;
    v9x_wc_drain();
    /* Read back, so the engine cannot see the doorbell first. */
    (void)*put;
    v9x_ga102_3d_write(V9X_GA102_3D_DOORBELL, V9X_GA102_3D_CHANNEL);
}

/*
 * This load of the DLL takes the channel over. An earlier one may have left
 * work on it, whose numbers only that one knew, so a release past all of
 * them goes in behind it and is waited for.
 */
static int v9x_ga102_3d_attach(void)
{
    DWORD number;

    v9x_ga102_3d_put = *v9x_ga102_3d_work(V9X_GA102_USERD +
                                          V9X_GA102_USERD_GP_PUT) %
                       V9X_GA102_GPFIFO_ENTRIES;
    v9x_ga102_3d_done = *v9x_ga102_3d_work(V9X_GA102_SEMAPHORE);
    number = v9x_ga102_3d_done + V9X_GA102_3D_NUMBER_STEP;
    v9x_ga102_stream_reset(&v9x_ga102_3d_stream, number);
    v9x_ga102_3d_put_release(number);
    if (!v9x_ga102_3d_wait(number)) {
        return 0;
    }
    v9x_ga102_3d_directories();
    v9x_ga102_3d_tiled(V9X_GA102_VM_POOL, V9X_GA102_VM_POOL_BYTES,
                       V9X_GA102_KIND_GENERIC);
    v9x_ga102_3d_tiled(V9X_GA102_VM_COLOUR,
                       V9X_GA102_VM_SLOTS * V9X_GA102_VM_SLOT_BYTES,
                       V9X_GA102_KIND_GENERIC);
    v9x_ga102_3d_tiled(V9X_GA102_VM_ZETA,
                       V9X_GA102_VM_SLOTS * V9X_GA102_VM_SLOT_BYTES,
                       V9X_GA102_KIND_S8Z24);
    v9x_ga102_3d_tiled(V9X_GA102_VM_ZETA16,
                       V9X_GA102_VM_SLOTS * V9X_GA102_VM_ZETA16_BYTES,
                       V9X_GA102_KIND_Z16);
    v9x_ga102_3d_shown = number;
    v9x_ga102_3d_window = 0ul;
    v9x_ga102_3d_attached = 1ul;
    return 1;
}

int v9x_ga102_3d_ready(DWORD *generation)
{
    volatile DWORD *record = v9x_ga102_3d_record();
    DWORD window = V9X_GA102_3D_WINDOW_VIDEO;
    DWORD serial = 0ul;
    DWORD pages = 0ul;

    if (record == 0 ||
        record[V9X_GA102_RECORD_AT_STATE] != V9X_GA102_3D_RUNNING) {
        return 0;
    }
    if (v9x_hal->convert_screen != 0ul) {
        window = v9x_hal->fb.linear_base;
        serial = record[V9X_GA102_RECORD_AT_PAGES_SERIAL];
        pages = record[V9X_GA102_RECORD_AT_PAGES_COUNT];
        if (record[V9X_GA102_RECORD_AT_PAGES_LINEAR] != window ||
            pages < (v9x_hal->fb.vram_bytes + V9X_GA102_SMALL_PAGE - 1ul) /
                    V9X_GA102_SMALL_PAGE) {
            return 0;
        }
    }
    if (v9x_ga102_3d_attached == 0ul && !v9x_ga102_3d_attach()) {
        return 0;
    }
    if (v9x_ga102_3d_window != window ||
        v9x_ga102_3d_window_serial != serial) {
        if (!v9x_ga102_3d_idle()) {
            return 0;
        }
        v9x_ga102_3d_window = 0ul;
        ++v9x_ga102_3d_generation;
        if (!v9x_ga102_3d_show(window, serial, pages)) {
            return 0;
        }
        if (!v9x_ga102_3d_flush()) {
            v9x_ga102_3d_fail("a page table flush never ended");
            return 0;
        }
    }
    *generation = v9x_ga102_3d_generation;
    return 1;
}

int v9x_ga102_3d_take(DWORD bytes, volatile DWORD **memory, DWORD *address)
{
    v9x_u32 offset;
    v9x_u32 number;
    DWORD outcome;

    if (v9x_ga102_3d_attached == 0ul) {
        return 0;
    }
    for (;;) {
        outcome = v9x_ga102_stream_take(&v9x_ga102_3d_stream, bytes,
                                        v9x_ga102_3d_done, &offset, &number);
        if (outcome == V9X_GA102_STREAM_OK) {
            break;
        }
        if (outcome != V9X_GA102_STREAM_WAIT || !v9x_ga102_3d_wait(number)) {
            return 0;
        }
    }
    *memory = v9x_ga102_3d_work(V9X_GA102_3D_FIRST + offset);
    *address = V9X_GA102_3D_WORK + V9X_GA102_3D_FIRST + offset;
    return 1;
}

int v9x_ga102_3d_submit(volatile DWORD *memory, DWORD address,
                        struct v9x_ga102_push *push, int settle)
{
    DWORD semaphore = V9X_GA102_3D_WORK + V9X_GA102_SEMAPHORE;
    DWORD number = v9x_ga102_3d_stream.submitted + 1ul;
    DWORD index;

    if (settle) {
        v9x_ga102_push_release(push, semaphore, number);
    } else {
        v9x_ga102_push_3d_release(push, semaphore, number);
    }
    /* Nothing went out, so its number is not used up either. */
    if (v9x_ga102_3d_attached == 0ul || push->overflow != 0ul) {
        return 0;
    }
    for (index = 0ul; index < push->count; ++index) {
        memory[index] = push->words[index];
    }
    (void)v9x_ga102_stream_note(&v9x_ga102_3d_stream);
    v9x_ga102_3d_ring(address, push->count);
    return 1;
}

int v9x_ga102_3d_idle(void)
{
    return v9x_ga102_3d_attached == 0ul ||
           v9x_ga102_3d_wait(v9x_ga102_3d_stream.submitted);
}

int v9x_ga102_3d_pace(void)
{
    if (v9x_ga102_3d_attached == 0ul ||
        !v9x_ga102_3d_wait(v9x_ga102_3d_shown)) {
        return 0;
    }
    v9x_ga102_3d_shown = v9x_ga102_3d_stream.submitted;
    return 1;
}

DWORD v9x_ga102_3d_last(void)
{
    return v9x_ga102_3d_stream.submitted;
}

int v9x_ga102_3d_reached(DWORD number)
{
    if (v9x_ga102_3d_attached == 0ul) {
        return 1;
    }
    if (!v9x_ga102_stream_done(number, v9x_ga102_3d_done)) {
        v9x_ga102_3d_done = *v9x_ga102_3d_work(V9X_GA102_SEMAPHORE);
    }
    return v9x_ga102_stream_done(number, v9x_ga102_3d_done);
}

volatile DWORD *v9x_ga102_3d_reports(DWORD *address)
{
    *address = V9X_GA102_3D_WORK + V9X_GA102_3D_REPORTS;
    return v9x_ga102_3d_work(V9X_GA102_3D_REPORTS);
}

volatile DWORD *v9x_ga102_3d_code(DWORD *address)
{
    *address = V9X_GA102_3D_WORK + V9X_GA102_3D_CODE;
    return v9x_ga102_3d_work(V9X_GA102_3D_CODE);
}

/* ---- At each new Direct3D context. ---- */

void v9x_ga102_3d_use(void)
{
    struct v9x_ga102_card card;
    struct v9x_ga102_start *start;
    volatile DWORD *record = v9x_ga102_3d_record();
    DWORD state;

    if (record == 0) {
        return;
    }
    /* The check counts with numbers of its own on the same ring. */
    if (!v9x_ga102_3d_idle()) {
        return;
    }
    v9x_ga102_3d_attached = 0ul;
    state = record[V9X_GA102_RECORD_AT_STATE];
    if (state == V9X_GA102_3D_FAILED) {
        return;
    }
    if (state == V9X_GA102_3D_STARTING) {
        /* The program that started it ended before it was done. */
        record[V9X_GA102_RECORD_AT_STATE] = V9X_GA102_3D_FAILED;
        v9x_ga102_3d_log_open(0);
        v9x_ga102_3d_say("Result", "interrupted");
        v9x_ga102_3d_log_close();
        return;
    }

    /* The files go behind the start's own memory. */
    start = (struct v9x_ga102_start *)VirtualAlloc(
        0, sizeof(*start) + v9x_ga102_3d_file_bytes(), MEM_COMMIT,
        PAGE_READWRITE);
    if (start == 0) {
        return;
    }
    card.read = v9x_ga102_3d_read;
    card.write = v9x_ga102_3d_write;
    card.memory = (volatile v9x_u32 *)v9x_hal->engine.gtt_linear_base;
    card.buffer = (volatile v9x_u32 *)v9x_hal->engine.ring_linear_base;
    card.buffer_physical = record[V9X_GA102_RECORD_AT_PHYSICAL];
    card.note = v9x_ga102_3d_note;
    start->card = &card;
    if (state == V9X_GA102_3D_RUNNING) {
        v9x_ga102_3d_again(start, record);
    } else {
        v9x_ga102_3d_first(start, record);
    }
    v9x_ga102_3d_log_close();
    (void)VirtualFree(start, 0ul, MEM_RELEASE);
}
