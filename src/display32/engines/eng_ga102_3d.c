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
 * Nothing draws with the engine yet; Step 5 brings Direct3D. Later uses
 * draw a rectangle with each class and compare it, which shows whether a
 * mode change or a DOS box in between took the channel away.
 */
#include "../ddhal_internal.h"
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

static void v9x_ga102_3d_begin(struct v9x_ga102_start *start,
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

void v9x_ga102_3d_use(void)
{
    struct v9x_ga102_card card;
    struct v9x_ga102_start *start;
    volatile DWORD *record;
    DWORD state;

    if (v9x_hal->engine.gtt_linear_base == 0ul ||
        v9x_hal->engine.ring_linear_base == 0ul ||
        v9x_hal->engine.ring_bytes != V9X_GA102_BUFFER_BYTES) {
        return;
    }
    record = (volatile DWORD *)(v9x_hal->engine.ring_linear_base +
                                V9X_GA102_RECORD);
    state = record[V9X_GA102_RECORD_AT_STATE];
    if (record[V9X_GA102_RECORD_AT_MAGIC] != V9X_GA102_RECORD_MAGIC ||
        state == V9X_GA102_3D_FAILED) {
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
        v9x_ga102_3d_begin(start, record);
    }
    v9x_ga102_3d_log_close();
    (void)VirtualFree(start, 0ul, MEM_RELEASE);
}
