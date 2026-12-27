/*
 * V9XGACH.EXE: GA102 (GeForce RTX 3080) host channel and copy engine probe.
 *
 * Phase 3 of docs\plans\nvidia-ga102-rtx3080.md. Builds one channel with
 * ga102_chan.c, writes it through BAR1 at video memory 128 MiB (GACH.VXD's
 * window) and runs, stopping at the first stage that fails:
 *
 *   pre      the state the BIOS left;
 *   regs     do the runlist's registers take a write from the CPU at all?
 *            Each is written, read, and put back;
 *   window   does BAR1 + 128 MiB reach video memory 128 MiB? Written
 *            through BAR1 and read through PRAMIN, the chip's own view;
 *   channel  the structures written, the runlist submitted, the channel
 *            started;
 *   host     a semaphore released by the host unit alone;
 *   blits    fills and copies at 8, 16 and 32 bpp, overlap included, each
 *            compared over the whole 64 KiB surface, not only the
 *            rectangle;
 *   speed    fills and copies of 64, 256 and 512 pixel squares, 32 bpp,
 *            sent and waited for one at a time, by the card's own clock;
 *   soak     10,000 submissions, alternating fills and copies;
 *   stop     the channel stopped, the runlist emptied, the doorbell put
 *            back; then a second channel started from nothing and stopped.
 *
 * /stop:regs, /stop:window, /stop:host, /stop:blits and /stop:speed end
 * the run after that stage, with the channel taken down. /survey runs
 * alone and writes nothing but the PRAMIN window's position, put back: it
 * reads four dwords of every 4 KiB of video memory from 0 to 128 MiB and
 * names each MiB that is not all zero. Memory nobody has used since the
 * boot reads zero on M-Y594FB, so the rest is somebody's. /selftest runs everything
 * against ga102_channel_model.c instead of a card, and /break:colour,
 * /break:stray, /break:doorbell and /break:writes make the model wrong.
 *
 * Writes C:\V9XDIAG\V9XGACH.INI, and V9XGACH.LOG through the disk cache, so
 * a hang leaves the step it happened in. Nothing here touches the display
 * or enables an interrupt: the engine's page directory maps only the
 * window, and the VxD refuses every other register.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"
#include "ga102_channel_probe.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_GACH_PATH        V9X_DIAG_PATH("V9XGACH.INI")
#define V9X_GACH_LOG         V9X_DIAG_PATH("V9XGACH.LOG")
#define V9X_GACH_VXD         "\\\\.\\GACH.VXD"
#define V9X_GA102_ID         0x221610deul

/* The test surfaces, 512 bytes by 128 lines, in the window's second page. */
#define V9X_SURFACE_A        0x00200000ul
#define V9X_SURFACE_B        0x00210000ul
#define V9X_SCRATCH          0x00220000ul
#define V9X_SURFACE_PITCH    512ul
#define V9X_SURFACE_LINES    128ul
#define V9X_SURFACE_WORDS    0x4000ul

#define V9X_SEMAPHORE_WAIT   1000000ul
/* One pushbuffer slot per ring entry. */
#define V9X_PUSH_SLOT_BYTES  128ul

#define V9X_SOAK_COUNT       10000ul
#define V9X_SOAK_BATCH       80ul
#define V9X_SOAK_CHECK       25ul

typedef char v9x_gach_header_matches[
    offsetof(struct v9x_gach_result, results) ==
    sizeof(DWORD) * V9X_GACH_HEADER ? 1 : -1];
typedef char v9x_gach_slot_fits[
    V9X_GA102_PUSH_MAX_WORDS * 4ul <= V9X_PUSH_SLOT_BYTES &&
    V9X_PUSH_SLOT_BYTES * V9X_GA102_GPFIFO_ENTRIES <= V9X_GA102_PUSH_BYTES ?
    1 : -1];

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

static struct v9x_gach_request v9x_request;
static struct v9x_gach_result v9x_result;
static v9x_u32 v9x_region[V9X_GA102_STRUCT_WORDS];
/* What each surface should hold, kept by the CPU. */
static v9x_u32 v9x_expect_a[V9X_SURFACE_WORDS];
static v9x_u32 v9x_expect_b[V9X_SURFACE_WORDS];

static HANDLE v9x_device = INVALID_HANDLE_VALUE;
static DWORD v9x_config;
static DWORD v9x_selftest;
static DWORD v9x_model_wrong;
static DWORD v9x_channel_up;
static DWORD v9x_put;
static DWORD v9x_payload;
static DWORD v9x_vector;

/* ---- Text, the INI and the log. ---- */

static void v9x_hex(char *text, DWORD value, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    int index;

    for (index = 0; index < digits; ++index) {
        text[index] = hex[(value >> ((digits - 1 - index) * 4)) & 15ul];
    }
    text[digits] = '\0';
}

static void v9x_decimal(char *text, DWORD value)
{
    char digits[11];
    int count = 0;
    int at = 0;

    do {
        digits[count++] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    while (count != 0) {
        text[at++] = digits[--count];
    }
    text[at] = '\0';
}

/* Written through and committed: what survives the machine stopping. */
static void v9x_log(const char *what, const char *step)
{
    HANDLE file;
    DWORD written;
    char line[160];
    char tick[12];

    if (lstrlenA(what) + lstrlenA(step) + 16 > (int)sizeof(line)) {
        return;
    }
    file = CreateFileA(V9X_GACH_LOG, GENERIC_WRITE, 0, 0, OPEN_ALWAYS,
                       FILE_FLAG_WRITE_THROUGH, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_decimal(tick, GetTickCount());
    lstrcpyA(line, tick);
    lstrcatA(line, " ");
    lstrcatA(line, what);
    lstrcatA(line, " ");
    lstrcatA(line, step);
    lstrcatA(line, "\r\n");
    SetFilePointer(file, 0, 0, FILE_END);
    WriteFile(file, line, (DWORD)lstrlenA(line), &written, 0);
    FlushFileBuffers(file);
    CloseHandle(file);
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    char name[48];

    WritePrivateProfileStringA(section, key, value, V9X_GACH_PATH);
    if (lstrlenA(section) + lstrlenA(key) + 2 > (int)sizeof(name)) {
        return;
    }
    lstrcpyA(name, section);
    lstrcatA(name, ".");
    lstrcatA(name, key);
    v9x_log(name, value);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_decimal(text, value);
    v9x_text(section, key, text);
}

static void v9x_end(const char *result, UINT code)
{
    v9x_text("Report", "Result", result);
    WritePrivateProfileStringA(0, 0, 0, V9X_GACH_PATH);
    if (v9x_device != INVALID_HANDLE_VALUE) {
        CloseHandle(v9x_device);
    }
    ExitProcess(code);
}

static int v9x_switch_given(const char *switch_text)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(switch_text);

    while (*line != '\0') {
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, line,
                           length, switch_text, length) == CSTR_EQUAL) {
            return 1;
        }
        ++line;
    }
    return 0;
}

static DWORD v9x_config_read(DWORD device, DWORD offset)
{
    DWORD saved;
    DWORD value;

    saved = v9x_inpd(0x0cf8u);
    v9x_outpd(0x0cf8u, device | (offset & 0xfcul));
    value = v9x_inpd(0x0cfcu);
    v9x_outpd(0x0cf8u, saved);
    return value;
}

/* ---- The op list. ---- */

static void v9x_begin(void)
{
    v9x_request.count = 0ul;
    v9x_request.data_count = 0ul;
}

/* Returns the op's index, for reading its result after the run. */
static DWORD v9x_op(DWORD op, DWORD a, DWORD b, DWORD c)
{
    DWORD at = v9x_request.count;

    if (at >= V9X_GACH_OP_MAX) {
        v9x_end("TOO-MANY-OPS", 9u);
    }
    v9x_request.ops[at][0] = op;
    v9x_request.ops[at][1] = a;
    v9x_request.ops[at][2] = b;
    v9x_request.ops[at][3] = c;
    ++v9x_request.count;
    return at;
}

static DWORD v9x_read(DWORD offset)
{
    return v9x_op(V9X_OP_MMIO_READ, offset, 0ul, 0ul);
}

static void v9x_write(DWORD offset, DWORD value)
{
    v9x_op(V9X_OP_MMIO_WRITE, offset, value, 0ul);
}

static DWORD v9x_wait(DWORD offset, DWORD mask, DWORD value)
{
    return v9x_op(V9X_OP_WAIT_MMIO, offset, mask, value);
}

static void v9x_vram_data(DWORD offset, const v9x_u32 *words, DWORD count)
{
    DWORD first = v9x_request.data_count;
    DWORD index;

    if (first + count > V9X_GACH_DATA) {
        v9x_end("TOO-MUCH-DATA", 9u);
    }
    for (index = 0ul; index < count; ++index) {
        v9x_request.data[first + index] = words[index];
    }
    v9x_request.data_count = first + count;
    v9x_op(V9X_OP_VRAM_DATA, offset, first, count);
}

static DWORD v9x_value(DWORD op)
{
    return v9x_result.results[op];
}

/* Runs the list. The step's name reaches the disk first. Returns 0 if the
 * VxD refused an op; ends the program if the card is gone. */
static int v9x_run(const char *stage)
{
    DWORD returned = 0ul;
    BOOL ok;

    if (v9x_selftest != 0ul) {
        v9x_gach_model_run(&v9x_request, &v9x_result, v9x_model_wrong);
    } else {
        ok = DeviceIoControl(v9x_device, V9X_GACH_RUN, &v9x_request,
                             sizeof(v9x_request), &v9x_result,
                             sizeof(v9x_result), &returned, 0);
        if (!ok || returned != sizeof(v9x_result) ||
            v9x_result.magic != V9X_GACH_MAGIC) {
            v9x_text("Report", "Stage", stage);
            v9x_end("DIOC-FAILED", 2u);
        }
        if (v9x_config_read(v9x_config, 0ul) != V9X_GA102_ID) {
            v9x_text("Report", "Stage", stage);
            v9x_end("CARD-LOST", 3u);
        }
    }
    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text("Report", "Stage", stage);
        v9x_key("Report", "Status", v9x_result.status);
        v9x_number("Report", "RefusedAt", v9x_result.refused_at);
        v9x_key("Report", "RefusedOp",
                v9x_request.ops[v9x_result.refused_at][1]);
        return 0;
    }
    return 1;
}

/* ---- The channel's state, and taking it down. ---- */

static const struct {
    DWORD offset;
    const char *name;
} v9x_state[] = {
    { V9X_RUNLIST + 0x080ul, "RunlistAddress" },
    { V9X_RUNLIST + 0x088ul, "RunlistCount" },
    { V9X_RUNLIST + 0x08cul, "RunlistInfo" },
    { V9X_RUNLIST + 0x094ul, "RunlistBlock" },
    { V9X_RUNLIST + 0x098ul, "Preempt" },
    { V9X_RUNLIST + 0x100ul, "RunlistIntr" },
    { V9X_RUNLIST + 0x120ul, "RunlistIntrEnable" },
    { V9X_RUNLIST + 0x200ul, "Engine" },
    { V9X_RUNLIST + 0x224ul, "EngineTimeout" },
    { V9X_RUNLIST + 0x300ul, "DoorbellEnable" },
    { V9X_CHANNEL_ENTRY, "Channel" },
    { V9X_PBDMA + 0x108ul, "HostIntr0" },
    { V9X_PBDMA + 0x120ul, "HostChannel" },
    { V9X_PBDMA + 0x148ul, "HostIntr1" },
    { V9X_PBDMA + 0x15cul, "HostStatus" },
    { 0xb83080ul, "Fault80" },
    { 0xb83084ul, "Fault84" },
    { 0xb83088ul, "Fault88" },
    { 0xb8308cul, "Fault8C" },
    { 0xb83090ul, "Fault90" },
    { 0xb83094ul, "Fault94" },
    { 0xb830b0ul, "FlushTrigger" }
};
#define V9X_STATE_COUNT (sizeof(v9x_state) / sizeof(v9x_state[0]))

static void v9x_report_state(const char *section)
{
    DWORD ops[V9X_STATE_COUNT];
    DWORD get;
    DWORD put;
    DWORD semaphore;
    DWORD index;

    v9x_begin();
    for (index = 0ul; index < V9X_STATE_COUNT; ++index) {
        ops[index] = v9x_read(v9x_state[index].offset);
    }
    get = v9x_op(V9X_OP_VRAM_READ, V9X_GA102_USERD + V9X_GA102_USERD_GP_GET,
                 0ul, 0ul);
    put = v9x_op(V9X_OP_VRAM_READ, V9X_GA102_USERD + V9X_GA102_USERD_GP_PUT,
                 0ul, 0ul);
    semaphore = v9x_op(V9X_OP_VRAM_READ, V9X_GA102_SEMAPHORE, 0ul, 0ul);
    if (!v9x_run(section)) {
        return;
    }
    for (index = 0ul; index < V9X_STATE_COUNT; ++index) {
        v9x_key(section, v9x_state[index].name, v9x_value(ops[index]));
    }
    v9x_key(section, "GpGet", v9x_value(get));
    v9x_key(section, "GpPut", v9x_value(put));
    v9x_key(section, "Semaphore", v9x_value(semaphore));
}

/* ga100_chan_stop, the group's preempt, an empty runlist, unbind, and the
 * doorbell off as the BIOS left it. Returns 1 if both waits ended. */
static int v9x_stop_channel(const char *section)
{
    DWORD preempt;
    DWORD empty;
    DWORD enable;

    if (v9x_channel_up == 0ul) {
        return 1;
    }
    v9x_channel_up = 0ul;
    v9x_log("run", section);
    v9x_begin();
    v9x_write(V9X_CHANNEL_ENTRY, V9X_GA102_CHAN_STOP);
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_PREEMPT,
              V9X_GA102_RL_PREEMPT_GROUP | V9X_CHANNEL);
    preempt = v9x_wait(V9X_RUNLIST + V9X_GA102_RL_PREEMPT,
                       V9X_GA102_RL_PREEMPT_PENDING, 0ul);
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_COUNT, 0ul);
    empty = v9x_wait(V9X_RUNLIST + V9X_GA102_RL_INFO,
                     V9X_GA102_RL_INFO_PENDING, 0ul);
    v9x_write(V9X_CHANNEL_ENTRY, V9X_GA102_CHAN_UNBIND);
    enable = v9x_read(V9X_RUNLIST + V9X_GA102_RL_DOORBELL_EN);
    if (!v9x_run(section)) {
        return 0;
    }
    v9x_key(section, "PreemptWait", v9x_value(preempt));
    v9x_key(section, "EmptyWait", v9x_value(empty));
    preempt = v9x_value(preempt);
    empty = v9x_value(empty);
    enable = v9x_value(enable);

    v9x_begin();
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_DOORBELL_EN,
              enable & ~V9X_GA102_RL_DOORBELL_ON);
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_ADDR_LOW, 0ul);
    v9x_write(V9X_GA102_FLUSH_PDB_LOW, 0ul);
    if (!v9x_run(section)) {
        return 0;
    }
    v9x_report_state(section);
    return preempt != V9X_OP_TIMEOUT && empty != V9X_OP_TIMEOUT;
}

/* A failed stage: what the chip says, then the channel taken down. */
static void v9x_fail(const char *result, UINT code)
{
    v9x_report_state("AtFailure");
    v9x_stop_channel("StopAfterFailure");
    v9x_end(result, code);
}

/* ---- The stages. ---- */

static void v9x_stage_pre(void)
{
    static const DWORD places[] = {
        0ul, 0x10000ul, V9X_SURFACE_A, V9X_WINDOW_BYTES - 4ul
    };
    DWORD ops[4];
    DWORD vector;
    DWORD lock;
    DWORD table;
    DWORD index;
    char key[16];

    /* The VxD reports the BARs and the chip only on the run that maps the
     * card, the first. */
    v9x_report_state("Before");
    v9x_key("Report", "Bar0", v9x_result.bar0);
    v9x_key("Report", "Bar1", v9x_result.bar1);
    v9x_key("Report", "Boot0", v9x_result.boot0);
    v9x_begin();
    vector = v9x_read(0x104524ul);
    lock = v9x_read(0x1fa80cul);
    table = v9x_read(0xb80f40ul);
    for (index = 0ul; index < 4ul; ++index) {
        ops[index] = v9x_op(V9X_OP_VRAM_READ, places[index], 0ul, 0ul);
    }
    if (!v9x_run("pre")) {
        v9x_end("PRE-REFUSED", 4u);
    }
    v9x_vector = v9x_value(vector);
    v9x_key("Before", "CopyVector", v9x_vector);
    v9x_key("Before", "MemoryLock", v9x_value(lock));
    v9x_key("Before", "Bar1Table", v9x_value(table));
    for (index = 0ul; index < 4ul; ++index) {
        lstrcpyA(key, "Vram");
        v9x_hex(key + 4, places[index], 6);
        v9x_key("Before", key, v9x_value(ops[index]));
    }
}

/* One register written with old ^ change and put back. Returns 1 if the
 * write was seen and the old value came back. */
static int v9x_try_register(const char *name, DWORD offset, DWORD change)
{
    DWORD first;
    DWORD during;
    DWORD after;
    DWORD old;
    char key[32];

    v9x_begin();
    first = v9x_read(offset);
    if (!v9x_run(name)) {
        return 0;
    }
    old = v9x_value(first);
    /* BADFxxxx is the chip refusing the read; do not write that back. */
    if ((old & 0xffff0000ul) == 0xbadf0000ul) {
        v9x_key("Regs", name, old);
        return 0;
    }
    v9x_log("try", name);
    v9x_begin();
    v9x_write(offset, old ^ change);
    during = v9x_read(offset);
    v9x_write(offset, old);
    after = v9x_read(offset);
    if (!v9x_run(name)) {
        return 0;
    }
    lstrcpyA(key, name);
    lstrcatA(key, "Old");
    v9x_key("Regs", key, old);
    lstrcpyA(key, name);
    lstrcatA(key, "Wrote");
    v9x_key("Regs", key, old ^ change);
    lstrcpyA(key, name);
    lstrcatA(key, "Read");
    v9x_key("Regs", key, v9x_value(during));
    lstrcpyA(key, name);
    lstrcatA(key, "After");
    v9x_key("Regs", key, v9x_value(after));
    return v9x_value(during) == (old ^ change) && v9x_value(after) == old;
}

static void v9x_stage_regs(void)
{
    int address;
    int doorbell;
    int directory;

    /* The address without a count submits nothing. */
    address = v9x_try_register("RunlistAddress",
                               V9X_RUNLIST + V9X_GA102_RL_ADDR_LOW,
                               V9X_WINDOW_VRAM + V9X_GA102_RUNLIST);
    doorbell = v9x_try_register("DoorbellEnable",
                                V9X_RUNLIST + V9X_GA102_RL_DOORBELL_EN,
                                V9X_GA102_RL_DOORBELL_ON);
    /* The flush directory without a trigger flushes nothing. */
    directory = v9x_try_register("FlushDirectory", V9X_GA102_FLUSH_PDB_LOW,
                                 (V9X_WINDOW_VRAM + V9X_GA102_PD3) >> 8);
    v9x_number("Regs", "AddressTaken", (DWORD)address);
    v9x_number("Regs", "DoorbellTaken", (DWORD)doorbell);
    v9x_number("Regs", "DirectoryTaken", (DWORD)directory);
    if (!address || !doorbell || !directory) {
        v9x_end("WRITES-REFUSED", 5u);
    }
}

static void v9x_stage_window(void)
{
    static const DWORD places[] = {
        0ul, 0x9000ul, 0xffffcul, V9X_SURFACE_A, V9X_SCRATCH, 0x2ffffcul
    };
    DWORD direct[6];
    DWORD inside[6];
    DWORD old_window;
    DWORD restored;
    DWORD first;
    DWORD index;
    DWORD bad = 0ul;
    char key[16];

    v9x_log("run", "window");
    v9x_begin();
    first = v9x_read(V9X_PRAMIN_WINDOW);
    if (!v9x_run("window")) {
        v9x_end("WINDOW-REFUSED", 6u);
    }
    old_window = v9x_value(first);
    v9x_key("Window", "PraminWindow", old_window);

    v9x_begin();
    for (index = 0ul; index < 6ul; ++index) {
        v9x_op(V9X_OP_VRAM_FILL, places[index], 1ul,
               0x5a000000ul | places[index]);
    }
    for (index = 0ul; index < 6ul; ++index) {
        direct[index] = v9x_op(V9X_OP_VRAM_READ, places[index], 0ul, 0ul);
        v9x_write(V9X_PRAMIN_WINDOW,
                  (V9X_WINDOW_VRAM + (places[index] & 0x300000ul)) >> 16);
        inside[index] = v9x_read(V9X_PRAMIN + (places[index] & 0xffffful));
    }
    v9x_write(V9X_PRAMIN_WINDOW, old_window);
    restored = v9x_read(V9X_PRAMIN_WINDOW);
    if (!v9x_run("window")) {
        v9x_end("WINDOW-REFUSED", 6u);
    }
    for (index = 0ul; index < 6ul; ++index) {
        lstrcpyA(key, "Direct");
        v9x_hex(key + 6, places[index], 6);
        v9x_key("Window", key, v9x_value(direct[index]));
        lstrcpyA(key, "Inside");
        v9x_hex(key + 6, places[index], 6);
        v9x_key("Window", key, v9x_value(inside[index]));
        if (v9x_value(direct[index]) != (0x5a000000ul | places[index]) ||
            v9x_value(inside[index]) != (0x5a000000ul | places[index])) {
            ++bad;
        }
    }
    if (v9x_value(restored) != old_window) {
        ++bad;
    }
    v9x_number("Window", "Bad", bad);
    if (bad != 0ul) {
        v9x_end("WINDOW-FAILED", 6u);
    }
}

/* The first 128 MiB, up to the VxD's window. */
#define V9X_SURVEY_MIB       128ul
#define V9X_SURVEY_STEP      1024ul
#define V9X_SURVEY_READS     256ul

static void v9x_stage_survey(void)
{
    DWORD ops[V9X_SURVEY_READS];
    DWORD old_window;
    DWORD first;
    DWORD mib;
    DWORD at;
    DWORD index;
    DWORD used;
    DWORD used_at;
    DWORD used_value;
    DWORD total = 0ul;
    char key[16];

    v9x_log("run", "survey");
    v9x_begin();
    first = v9x_read(V9X_PRAMIN_WINDOW);
    if (!v9x_run("survey")) {
        v9x_end("SURVEY-REFUSED", 14u);
    }
    old_window = v9x_value(first);
    v9x_key("Survey", "PraminWindow", old_window);
    for (mib = 0ul; mib < V9X_SURVEY_MIB; ++mib) {
        used = 0ul;
        used_at = 0ul;
        used_value = 0ul;
        for (at = 0ul; at < V9X_PRAMIN_BYTES;
             at += V9X_SURVEY_READS * V9X_SURVEY_STEP) {
            v9x_begin();
            /* Set and put back in one list, so nothing runs between. */
            v9x_write(V9X_PRAMIN_WINDOW, mib << 4);
            for (index = 0ul; index < V9X_SURVEY_READS; ++index) {
                ops[index] = v9x_read(V9X_PRAMIN + at +
                                      index * V9X_SURVEY_STEP);
            }
            v9x_write(V9X_PRAMIN_WINDOW, old_window);
            if (!v9x_run("survey")) {
                v9x_end("SURVEY-REFUSED", 14u);
            }
            for (index = 0ul; index < V9X_SURVEY_READS; ++index) {
                if (v9x_value(ops[index]) != 0ul) {
                    if (used == 0ul) {
                        used_at = (mib << 20) + at + index * V9X_SURVEY_STEP;
                        used_value = v9x_value(ops[index]);
                    }
                    ++used;
                }
            }
        }
        if (used != 0ul) {
            lstrcpyA(key, "Mib");
            v9x_decimal(key + 3, mib);
            v9x_number("Survey", key, used);
            lstrcatA(key, "At");
            v9x_key("Survey", key, used_at);
            lstrcpyA(key, "Mib");
            v9x_decimal(key + 3, mib);
            lstrcatA(key, "Value");
            v9x_key("Survey", key, used_value);
            ++total;
        }
    }
    v9x_number("Survey", "MibUsed", total);
    v9x_begin();
    first = v9x_read(V9X_PRAMIN_WINDOW);
    if (!v9x_run("survey") || v9x_value(first) != old_window) {
        v9x_end("SURVEY-WINDOW-MOVED", 14u);
    }
}

/* The structures, the page table flush, ga100_runl_init without its
 * interrupt enables, the runlist and the channel's start. */
static void v9x_stage_channel(const char *section)
{
    DWORD preempt;
    DWORD enable;
    DWORD bar;
    DWORD flush;
    DWORD submit;
    DWORD index;
    DWORD bad = 0ul;

    v9x_log("run", section);
    /* The engine reaches the window and nothing else. */
    if (v9x_ga102_chan_build(V9X_WINDOW_VRAM, V9X_WINDOW_VRAM,
                             V9X_WINDOW_BYTES, V9X_CHANNEL, v9x_vector,
                             v9x_region, V9X_GA102_STRUCT_WORDS) !=
        V9X_STATUS_OK) {
        v9x_end("BUILD-FAILED", 7u);
    }
    v9x_begin();
    v9x_vram_data(0ul, v9x_region, V9X_GA102_STRUCT_WORDS);
    v9x_op(V9X_OP_VRAM_BLOCK, 0ul, V9X_GA102_STRUCT_WORDS, 0ul);
    if (!v9x_run(section)) {
        v9x_end("CHANNEL-REFUSED", 7u);
    }
    for (index = 0ul; index < V9X_GA102_STRUCT_WORDS; ++index) {
        if (v9x_result.block[index] != v9x_region[index]) {
            ++bad;
        }
    }
    v9x_number(section, "ReadBackBad", bad);
    if (bad != 0ul) {
        v9x_end("CHANNEL-FAILED", 7u);
    }
    v9x_put = 0ul;

    v9x_channel_up = 1ul;
    v9x_begin();
    v9x_write(V9X_BAR_FLUSH, 1ul);
    bar = v9x_wait(V9X_BAR_FLUSH, 2ul, 0ul);
    v9x_write(V9X_GA102_FLUSH_PDB_LOW,
              (V9X_WINDOW_VRAM + V9X_GA102_PD3) >> 8);
    v9x_write(V9X_GA102_FLUSH_PDB_HIGH, 0ul);
    v9x_write(V9X_GA102_FLUSH_TRIGGER,
              V9X_GA102_FLUSH_GO | V9X_GA102_FLUSH_PAGE_ALL);
    flush = v9x_wait(V9X_GA102_FLUSH_TRIGGER, V9X_GA102_FLUSH_GO, 0ul);
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_COUNT, 0ul);
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_PREEMPT, 0ul);
    preempt = v9x_wait(V9X_RUNLIST + V9X_GA102_RL_PREEMPT,
                       V9X_GA102_RL_PREEMPT_PENDING, 0ul);
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_INTR, 0xfffffffful);
    v9x_write(V9X_PBDMA_INTR_0, 0xfffffffful);
    v9x_write(V9X_PBDMA_INTR_1, 0xfffffffful);
    enable = v9x_read(V9X_RUNLIST + V9X_GA102_RL_DOORBELL_EN);
    if (!v9x_run(section)) {
        v9x_fail("CHANNEL-REFUSED", 7u);
    }
    v9x_key(section, "BarFlushWait", v9x_value(bar));
    v9x_key(section, "TableFlushWait", v9x_value(flush));
    v9x_key(section, "PreemptWait", v9x_value(preempt));
    if (v9x_value(flush) == V9X_OP_TIMEOUT ||
        v9x_value(preempt) == V9X_OP_TIMEOUT) {
        v9x_fail("CHANNEL-FAILED", 7u);
    }
    enable = v9x_value(enable);

    v9x_begin();
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_DOORBELL_EN,
              enable | V9X_GA102_RL_DOORBELL_ON);
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_ADDR_LOW,
              V9X_WINDOW_VRAM + V9X_GA102_RUNLIST);
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_ADDR_HIGH, 0ul);
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_COUNT, V9X_GA102_RUNLIST_COUNT);
    submit = v9x_wait(V9X_RUNLIST + V9X_GA102_RL_INFO,
                      V9X_GA102_RL_INFO_PENDING, 0ul);
    v9x_write(V9X_CHANNEL_ENTRY, V9X_GA102_CHAN_START);
    v9x_write(V9X_RUNLIST + V9X_GA102_RL_DOORBELL, V9X_CHANNEL);
    if (!v9x_run(section)) {
        v9x_fail("CHANNEL-REFUSED", 7u);
    }
    v9x_key(section, "SubmitWait", v9x_value(submit));
    if (v9x_value(submit) == V9X_OP_TIMEOUT) {
        v9x_fail("CHANNEL-FAILED", 7u);
    }
    v9x_report_state(section);
}

/* Queues words method words: pushbuffer, ring entry, GP_PUT, doorbell and
 * a wait for the payload. Returns the wait's op. */
static DWORD v9x_kick(const v9x_u32 *push, DWORD words, DWORD payload,
                      DWORD doorbell)
{
    DWORD slot = V9X_GA102_PUSH + v9x_put * V9X_PUSH_SLOT_BYTES;
    v9x_u32 entry[2];

    v9x_vram_data(slot, push, words);
    v9x_ga102_gp_entry(V9X_WINDOW_VRAM + slot, words, entry);
    v9x_vram_data(V9X_GA102_GPFIFO + v9x_put * 8ul, entry, 2ul);
    v9x_put = (v9x_put + 1ul) % V9X_GA102_GPFIFO_ENTRIES;
    v9x_op(V9X_OP_VRAM_FILL, V9X_GA102_USERD + V9X_GA102_USERD_GP_PUT, 1ul,
           v9x_put);
    /* A read back, so the engine cannot see the doorbell first. */
    v9x_op(V9X_OP_VRAM_READ, V9X_GA102_USERD + V9X_GA102_USERD_GP_PUT, 0ul,
           0ul);
    if (doorbell == V9X_USER_DOORBELL) {
        v9x_write(doorbell, V9X_RUNLIST_DOORBELL | V9X_CHANNEL);
    } else {
        v9x_write(doorbell, V9X_CHANNEL);
    }
    return v9x_op(V9X_OP_WAIT_VRAM, V9X_GA102_SEMAPHORE, payload,
                  V9X_SEMAPHORE_WAIT);
}

static void v9x_stage_host(const char *section)
{
    v9x_u32 push[V9X_GA102_PUSH_MAX_WORDS];
    DWORD wait;
    DWORD second;

    v9x_log("run", section);
    ++v9x_payload;
    v9x_begin();
    wait = v9x_kick(push, v9x_ga102_push_host_release(
                        push, V9X_WINDOW_VRAM + V9X_GA102_SEMAPHORE,
                        v9x_payload),
                    v9x_payload, V9X_RUNLIST + V9X_GA102_RL_DOORBELL);
    if (!v9x_run(section)) {
        v9x_fail("HOST-REFUSED", 8u);
    }
    v9x_key(section, "RunlistDoorbellWait", v9x_value(wait));
    if (v9x_value(wait) == V9X_OP_TIMEOUT) {
        /* The same work again through the user page's doorbell, the one
         * nouveau's clients ring. */
        v9x_report_state("AfterRunlistDoorbell");
        v9x_begin();
        v9x_write(V9X_USER_DOORBELL, V9X_RUNLIST_DOORBELL | V9X_CHANNEL);
        second = v9x_op(V9X_OP_WAIT_VRAM, V9X_GA102_SEMAPHORE, v9x_payload,
                        V9X_SEMAPHORE_WAIT);
        if (!v9x_run(section)) {
            v9x_fail("HOST-REFUSED", 8u);
        }
        v9x_key(section, "UserDoorbellWait", v9x_value(second));
        if (v9x_value(second) == V9X_OP_TIMEOUT) {
            v9x_fail("HOST-FAILED", 8u);
        }
    }
    v9x_report_state(section);
}

/* ---- Fills and copies against the CPU's own. ---- */

static v9x_u32 v9x_seed = 0x2463534ul;

static v9x_u32 v9x_random(void)
{
    v9x_seed ^= v9x_seed << 13;
    v9x_seed ^= v9x_seed >> 17;
    v9x_seed ^= v9x_seed << 5;
    return v9x_seed;
}

static void v9x_expect_fill(v9x_u32 *surface, DWORD offset, DWORD bytes,
                            DWORD lines, DWORD colour, DWORD size)
{
    BYTE *at = (BYTE *)surface + offset;
    DWORD x;
    DWORD y;

    for (y = 0ul; y < lines; ++y) {
        for (x = 0ul; x < bytes; ++x) {
            at[x] = (BYTE)(colour >> ((x % size) * 8ul));
        }
        at += V9X_SURFACE_PITCH;
    }
}

/* By way of a second buffer, so overlap cannot matter. */
static void v9x_expect_copy(v9x_u32 *dest_surface, DWORD dest,
                            const v9x_u32 *source_surface, DWORD source,
                            DWORD bytes, DWORD lines)
{
    static BYTE held[V9X_SURFACE_WORDS * 4ul];
    const BYTE *from = (const BYTE *)source_surface + source;
    BYTE *to = (BYTE *)dest_surface + dest;
    DWORD x;
    DWORD y;

    for (y = 0ul; y < lines; ++y) {
        for (x = 0ul; x < bytes; ++x) {
            held[y * V9X_SURFACE_PITCH + x] =
                from[y * V9X_SURFACE_PITCH + x];
        }
    }
    for (y = 0ul; y < lines; ++y) {
        for (x = 0ul; x < bytes; ++x) {
            to[y * V9X_SURFACE_PITCH + x] =
                held[y * V9X_SURFACE_PITCH + x];
        }
    }
}

/* Reads a surface back and compares every word of it. Returns how many
 * words differ; the first goes in the INI. */
static DWORD v9x_compare(const char *section, const char *name,
                         DWORD offset, const v9x_u32 *expect)
{
    DWORD index;
    DWORD bad = 0ul;
    char key[32];

    v9x_begin();
    v9x_op(V9X_OP_VRAM_BLOCK, offset, V9X_SURFACE_WORDS, 0ul);
    if (!v9x_run(section)) {
        v9x_fail("COMPARE-REFUSED", 10u);
    }
    for (index = 0ul; index < V9X_SURFACE_WORDS; ++index) {
        if (v9x_result.block[index] != expect[index]) {
            if (bad == 0ul) {
                lstrcpyA(key, name);
                lstrcatA(key, "At");
                v9x_key(section, key, index * 4ul);
                lstrcpyA(key, name);
                lstrcatA(key, "Got");
                v9x_key(section, key, v9x_result.block[index]);
                lstrcpyA(key, name);
                lstrcatA(key, "Want");
                v9x_key(section, key, expect[index]);
            }
            ++bad;
        }
    }
    lstrcpyA(key, name);
    lstrcatA(key, "Bad");
    v9x_number(section, key, bad);
    return bad;
}

struct v9x_blit_case {
    const char *name;
    DWORD copy;
    DWORD size;      /* bytes per pixel */
    DWORD sx;
    DWORD sy;
    DWORD dx;
    DWORD dy;
    DWORD width;
    DWORD height;
};

static const struct v9x_blit_case v9x_cases[] = {
    { "Fill32", 0ul, 4ul, 0ul, 0ul, 8ul, 4ul, 64ul, 64ul },
    { "Fill32All", 0ul, 4ul, 0ul, 0ul, 0ul, 0ul, 128ul, 128ul },
    { "Fill16", 0ul, 2ul, 0ul, 0ul, 3ul, 7ul, 101ul, 60ul },
    { "Fill8", 0ul, 1ul, 0ul, 0ul, 13ul, 5ul, 77ul, 50ul },
    { "Fill8One", 0ul, 1ul, 0ul, 0ul, 511ul, 127ul, 1ul, 1ul },
    { "Copy32", 1ul, 4ul, 0ul, 0ul, 70ul, 60ul, 40ul, 30ul },
    { "Copy16", 1ul, 2ul, 5ul, 80ul, 9ul, 1ul, 99ul, 41ul },
    { "Copy8", 1ul, 1ul, 3ul, 1ul, 201ul, 70ul, 61ul, 40ul },
    { "Down32", 1ul, 4ul, 4ul, 4ul, 4ul, 10ul, 60ul, 60ul },
    { "Up32", 1ul, 4ul, 4ul, 10ul, 4ul, 4ul, 60ul, 60ul },
    { "Right32", 1ul, 4ul, 4ul, 4ul, 9ul, 4ul, 60ul, 60ul },
    { "Left32", 1ul, 4ul, 9ul, 4ul, 4ul, 4ul, 60ul, 60ul },
    { "Across8", 1ul, 1ul, 5ul, 5ul, 8ul, 9ul, 200ul, 90ul }
};
#define V9X_CASE_COUNT (sizeof(v9x_cases) / sizeof(v9x_cases[0]))

/* One case's words. An overlapping copy goes by way of the scratch
 * surface, both halves in one submission. */
static DWORD v9x_case_words(v9x_u32 *push, const struct v9x_blit_case *test,
                            DWORD colour, DWORD payload)
{
    struct v9x_ga102_blt blt;
    DWORD semaphore = V9X_WINDOW_VRAM + V9X_GA102_SEMAPHORE;
    DWORD surface = V9X_WINDOW_VRAM + V9X_SURFACE_A;
    DWORD dest;
    DWORD words;

    blt.source_pitch = V9X_SURFACE_PITCH;
    blt.dest_pitch = V9X_SURFACE_PITCH;
    blt.width = test->width;
    blt.height = test->height;
    blt.bytes_per_pixel = test->size;
    blt.colour = colour;
    blt.source = surface + test->sy * V9X_SURFACE_PITCH +
                 test->sx * test->size;
    dest = surface + test->dy * V9X_SURFACE_PITCH + test->dx * test->size;
    blt.dest = dest;
    if (test->copy == 0ul) {
        return v9x_ga102_push_fill(push, &blt, semaphore, payload);
    }
    if (v9x_ga102_blt_overlaps(&blt) == V9X_FALSE) {
        return v9x_ga102_push_copy(push, &blt, semaphore, payload);
    }
    blt.dest = V9X_WINDOW_VRAM + V9X_SCRATCH;
    words = v9x_ga102_push_copy(push, &blt, 0ul, 0ul);
    blt.source = blt.dest;
    blt.dest = dest;
    return words + v9x_ga102_push_copy(push + words, &blt, semaphore,
                                       payload);
}

static void v9x_stage_blits(const char *section)
{
    v9x_u32 push[V9X_GA102_PUSH_MAX_WORDS];
    const struct v9x_blit_case *test;
    DWORD wait;
    DWORD words;
    DWORD colour;
    DWORD number;
    DWORD index;
    DWORD failed = 0ul;
    DWORD dest;

    for (number = 0ul; number < V9X_CASE_COUNT; ++number) {
        test = &v9x_cases[number];
        v9x_log(section, test->name);
        for (index = 0ul; index < V9X_SURFACE_WORDS; ++index) {
            v9x_expect_a[index] = v9x_random();
        }
        colour = v9x_random();
        ++v9x_payload;
        v9x_begin();
        v9x_vram_data(V9X_SURFACE_A, v9x_expect_a, V9X_SURFACE_WORDS);
        /* The class is bound in the first submission and stays bound. */
        words = number == 0ul ? v9x_ga102_push_bind(push) : 0ul;
        words += v9x_case_words(push + words, test, colour, v9x_payload);
        wait = v9x_kick(push, words, v9x_payload,
                        V9X_RUNLIST + V9X_GA102_RL_DOORBELL);
        if (!v9x_run(section)) {
            v9x_fail("BLIT-REFUSED", 10u);
        }
        if (v9x_value(wait) == V9X_OP_TIMEOUT) {
            v9x_text(section, "TimedOut", test->name);
            v9x_fail("BLIT-TIMEOUT", 10u);
        }
        dest = test->dy * V9X_SURFACE_PITCH + test->dx * test->size;
        if (test->copy == 0ul) {
            v9x_expect_fill(v9x_expect_a, dest, test->width * test->size,
                            test->height, colour, test->size);
        } else {
            v9x_expect_copy(v9x_expect_a, dest, v9x_expect_a,
                            test->sy * V9X_SURFACE_PITCH +
                            test->sx * test->size,
                            test->width * test->size, test->height);
        }
        if (v9x_compare(section, test->name, V9X_SURFACE_A, v9x_expect_a) !=
            0ul) {
            ++failed;
        }
    }
    v9x_number(section, "Cases", V9X_CASE_COUNT);
    v9x_number(section, "Failed", failed);
    if (failed != 0ul) {
        v9x_fail("BLITS-FAILED", 10u);
    }
}

/* The speed surfaces: 512 x 512 at 32 bpp, 1 MiB each, over the test ones,
 * and the last 64 KiB of each, the part compared. */
#define V9X_SPEED_A          0x00200000ul
#define V9X_SPEED_B          0x00300000ul
#define V9X_SPEED_PITCH      2048ul
#define V9X_SPEED_TAIL       0x000f0000ul
#define V9X_SPEED_MAX        32ul
/* PTIMER's low half, nanoseconds. */
#define V9X_PTIMER           0x009400ul

static void v9x_stage_speed(void)
{
    static const DWORD sides[] = { 64ul, 256ul, 512ul };
    static const DWORD counts[] = { V9X_SPEED_MAX, V9X_SPEED_MAX, 8ul };
    v9x_u32 push[V9X_GA102_PUSH_MAX_WORDS];
    struct v9x_ga102_blt blt;
    DWORD waits[V9X_SPEED_MAX];
    DWORD start;
    DWORD stop;
    DWORD words;
    DWORD copy;
    DWORD size;
    DWORD index;
    DWORD bad = 0ul;
    char key[24];

    v9x_log("run", "speed");
    blt.source = V9X_WINDOW_VRAM + V9X_SPEED_A;
    blt.source_pitch = V9X_SPEED_PITCH;
    blt.dest_pitch = V9X_SPEED_PITCH;
    blt.bytes_per_pixel = 4ul;
    blt.colour = v9x_random();
    for (copy = 0ul; copy < 2ul; ++copy) {
        /* Fills write A, then copies take it, with a random tail, to B. */
        blt.dest = V9X_WINDOW_VRAM +
                   (copy == 0ul ? V9X_SPEED_A : V9X_SPEED_B);
        if (copy != 0ul) {
            for (index = 0ul; index < V9X_SURFACE_WORDS; ++index) {
                v9x_expect_a[index] = v9x_random();
            }
            v9x_begin();
            v9x_vram_data(V9X_SPEED_A + V9X_SPEED_TAIL, v9x_expect_a,
                          V9X_SURFACE_WORDS);
            if (!v9x_run("speed")) {
                v9x_fail("SPEED-REFUSED", 13u);
            }
        }
        for (size = 0ul; size < 3ul; ++size) {
            blt.width = sides[size];
            blt.height = sides[size];
            v9x_begin();
            start = v9x_read(V9X_PTIMER);
            for (index = 0ul; index < counts[size]; ++index) {
                ++v9x_payload;
                words = copy == 0ul ?
                    v9x_ga102_push_fill(push, &blt, V9X_WINDOW_VRAM +
                                        V9X_GA102_SEMAPHORE, v9x_payload) :
                    v9x_ga102_push_copy(push, &blt, V9X_WINDOW_VRAM +
                                        V9X_GA102_SEMAPHORE, v9x_payload);
                waits[index] = v9x_kick(push, words, v9x_payload,
                                        V9X_RUNLIST +
                                        V9X_GA102_RL_DOORBELL);
            }
            stop = v9x_read(V9X_PTIMER);
            if (!v9x_run("speed")) {
                v9x_fail("SPEED-REFUSED", 13u);
            }
            for (index = 0ul; index < counts[size]; ++index) {
                if (v9x_value(waits[index]) == V9X_OP_TIMEOUT) {
                    v9x_fail("SPEED-TIMEOUT", 13u);
                }
            }
            lstrcpyA(key, copy == 0ul ? "Fill" : "Copy");
            v9x_decimal(key + 4, sides[size]);
            lstrcatA(key, "Ns");
            v9x_number("Speed", key, (v9x_value(stop) - v9x_value(start)) /
                       counts[size]);
        }
        if (copy == 0ul) {
            for (index = 0ul; index < V9X_SURFACE_WORDS; ++index) {
                v9x_expect_a[index] = blt.colour;
            }
        }
        bad += v9x_compare("Speed", copy == 0ul ? "Fill" : "Copy",
                           (blt.dest - V9X_WINDOW_VRAM) + V9X_SPEED_TAIL,
                           v9x_expect_a);
    }
    if (bad != 0ul) {
        v9x_fail("SPEED-FAILED", 13u);
    }
}

/* Even submissions fill 16x16 pixels of surface A, odd ones copy the last
 * filled block to surface B. */
static void v9x_stage_soak(void)
{
    v9x_u32 push[V9X_GA102_PUSH_MAX_WORDS];
    struct v9x_ga102_blt blt;
    LARGE_INTEGER start;
    LARGE_INTEGER stop;
    LARGE_INTEGER rate;
    DWORD waits[V9X_SOAK_BATCH];
    DWORD number = 0ul;
    DWORD batch = 0ul;
    DWORD ticks = 0ul;
    DWORD offset = 0ul;
    DWORD words;
    DWORD index;
    DWORD bad = 0ul;

    v9x_log("run", "soak");
    for (index = 0ul; index < V9X_SURFACE_WORDS; ++index) {
        v9x_expect_a[index] = 0ul;
        v9x_expect_b[index] = 0ul;
    }
    v9x_begin();
    v9x_op(V9X_OP_VRAM_FILL, V9X_SURFACE_A, V9X_SURFACE_WORDS, 0ul);
    v9x_op(V9X_OP_VRAM_FILL, V9X_SURFACE_B, V9X_SURFACE_WORDS, 0ul);
    if (!v9x_run("soak")) {
        v9x_fail("SOAK-REFUSED", 11u);
    }
    blt.source_pitch = V9X_SURFACE_PITCH;
    blt.dest_pitch = V9X_SURFACE_PITCH;
    blt.width = 16ul;
    blt.height = 16ul;
    blt.bytes_per_pixel = 4ul;
    while (number < V9X_SOAK_COUNT) {
        v9x_begin();
        for (index = 0ul; index < V9X_SOAK_BATCH; ++index) {
            ++v9x_payload;
            if ((number & 1ul) == 0ul) {
                offset = ((number * 5ul) % 112ul) * V9X_SURFACE_PITCH +
                         ((number * 7ul) % 112ul) * 4ul;
                blt.colour = v9x_random();
                blt.dest = V9X_WINDOW_VRAM + V9X_SURFACE_A + offset;
                words = v9x_ga102_push_fill(push, &blt, V9X_WINDOW_VRAM +
                                            V9X_GA102_SEMAPHORE,
                                            v9x_payload);
                v9x_expect_fill(v9x_expect_a, offset, 64ul, 16ul,
                                blt.colour, 4ul);
            } else {
                blt.source = V9X_WINDOW_VRAM + V9X_SURFACE_A + offset;
                blt.dest = V9X_WINDOW_VRAM + V9X_SURFACE_B + offset;
                words = v9x_ga102_push_copy(push, &blt, V9X_WINDOW_VRAM +
                                            V9X_GA102_SEMAPHORE,
                                            v9x_payload);
                v9x_expect_copy(v9x_expect_b, offset, v9x_expect_a, offset,
                                64ul, 16ul);
            }
            waits[index] = v9x_kick(push, words, v9x_payload, V9X_RUNLIST +
                                    V9X_GA102_RL_DOORBELL);
            ++number;
        }
        QueryPerformanceCounter(&start);
        if (!v9x_run("soak")) {
            v9x_fail("SOAK-REFUSED", 11u);
        }
        QueryPerformanceCounter(&stop);
        ticks += stop.LowPart - start.LowPart;
        for (index = 0ul; index < V9X_SOAK_BATCH; ++index) {
            if (v9x_value(waits[index]) == V9X_OP_TIMEOUT) {
                v9x_number("Soak", "TimedOutAt",
                           number - V9X_SOAK_BATCH + index);
                v9x_fail("SOAK-TIMEOUT", 11u);
            }
        }
        ++batch;
        if (batch % V9X_SOAK_CHECK == 0ul || number >= V9X_SOAK_COUNT) {
            v9x_number("Soak", "Done", number);
            bad += v9x_compare("Soak", "A", V9X_SURFACE_A, v9x_expect_a);
            bad += v9x_compare("Soak", "B", V9X_SURFACE_B, v9x_expect_b);
        }
    }
    QueryPerformanceFrequency(&rate);
    v9x_number("Soak", "Ticks", ticks);
    v9x_number("Soak", "TicksPerSecond", rate.LowPart);
    v9x_number("Soak", "BadWords", bad);
    v9x_report_state("AfterSoak");
    if (bad != 0ul) {
        v9x_fail("SOAK-FAILED", 11u);
    }
}

static void v9x_stop_or_fail(const char *section)
{
    if (!v9x_stop_channel(section)) {
        v9x_end("STOP-FAILED", 12u);
    }
}

static void v9x_open(void)
{
    DWORD bus;
    DWORD slot;
    DWORD address;

    for (bus = 0ul; bus < 16ul && v9x_config == 0ul; ++bus) {
        for (slot = 0ul; slot < 32ul; ++slot) {
            address = 0x80000000ul | (bus << 16) | (slot << 11);
            if (v9x_config_read(address, 0ul) == V9X_GA102_ID) {
                v9x_config = address;
                break;
            }
        }
    }
    if (v9x_config == 0ul) {
        v9x_end("NO-GA102", 1u);
    }
    v9x_key("Report", "Config", v9x_config);
    v9x_device = CreateFileA(V9X_GACH_VXD, 0, 0, 0, CREATE_NEW,
                             FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (v9x_device == INVALID_HANDLE_VALUE) {
        v9x_key("Report", "LoadError", GetLastError());
        v9x_end("VXD-LOAD-FAILED", 2u);
    }
}

void __stdcall V9xGa102ChannelEntry(void)
{
    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_GACH_PATH);
    DeleteFileA(V9X_GACH_LOG);
    v9x_text("Report", "Tool", "V9XGACH");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_selftest = v9x_switch_given("/selftest") ? 1ul : 0ul;
    if (v9x_switch_given("/break:colour")) {
        v9x_model_wrong = V9X_MODEL_COLOUR;
    } else if (v9x_switch_given("/break:doorbell")) {
        v9x_model_wrong = V9X_MODEL_DOORBELL;
    } else if (v9x_switch_given("/break:writes")) {
        v9x_model_wrong = V9X_MODEL_WRITES;
    } else if (v9x_switch_given("/break:stray")) {
        v9x_model_wrong = V9X_MODEL_STRAY;
    }
    v9x_text("Report", "Card", v9x_selftest != 0ul ? "model" : "GA102");
    if (v9x_selftest == 0ul) {
        v9x_open();
    }

    v9x_stage_pre();
    if (v9x_switch_given("/survey")) {
        v9x_stage_survey();
        v9x_end("SURVEY-DONE", 0u);
    }
    v9x_stage_regs();
    if (v9x_switch_given("/stop:regs")) {
        v9x_end("STOPPED-AFTER-REGS", 0u);
    }
    v9x_stage_window();
    if (v9x_switch_given("/stop:window")) {
        v9x_end("STOPPED-AFTER-WINDOW", 0u);
    }
    v9x_stage_channel("Channel");
    v9x_stage_host("Host");
    if (v9x_switch_given("/stop:host")) {
        v9x_stop_or_fail("Stop");
        v9x_end("STOPPED-AFTER-HOST", 0u);
    }
    v9x_stage_blits("Blits");
    if (v9x_switch_given("/stop:blits")) {
        v9x_stop_or_fail("Stop");
        v9x_end("STOPPED-AFTER-BLITS", 0u);
    }
    v9x_stage_speed();
    if (v9x_switch_given("/stop:speed")) {
        v9x_stop_or_fail("Stop");
        v9x_end("STOPPED-AFTER-SPEED", 0u);
    }
    v9x_stage_soak();
    v9x_stop_or_fail("Stop");
    /* From nothing again: a driver restarts its channel on every mode
     * change and Windows restart. */
    v9x_stage_channel("Channel2");
    v9x_stage_host("Host2");
    v9x_stage_blits("Blits2");
    v9x_stop_or_fail("Stop2");
    v9x_end("COMPLETE", 0u);
}
