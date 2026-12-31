/*
 * V9XGFCH.EXE: GF108 (GeForce GT 630) host channel and copy engine probe.
 *
 * Phase 3 of docs\plans\nvidia-gf108-gt630.md. Builds one channel with
 * gf108_chan.c, writes it through BAR1 at video memory 96 MiB (GFCH.VXD's
 * window) and runs, stopping at the first stage that fails:
 *
 *   pre      the state the BIOS and the display driver left;
 *   window   does BAR1 + 96 MiB reach video memory 96 MiB? Written through
 *            PRAMIN, the chip's own view, and read through BAR1, then the
 *            other way round. Nothing is written through BAR1 before the
 *            first half has passed;
 *   table    BAR1 given a page table that maps all of it to where it already
 *            pointed. The host unit turned out not to need it;
 *   engine   copy engine 0 switched on, nouveau's microcode loaded into its
 *            microcontroller and started;
 *   fifo     the host unit reset and set up, no interrupt enabled;
 *   channel  the structures written, the channel bound and started, the
 *            runlist submitted;
 *   host     a semaphore released by the host unit alone;
 *   blits    fills and copies at 8, 16 and 32 bpp, overlap included, each
 *            compared over the whole 64 KiB surface, not only the
 *            rectangle;
 *   speed    fills and copies of 64, 256 and 512 pixel squares, 32 bpp,
 *            sent and waited for one at a time, by the card's own clock;
 *   soak     10,000 submissions, alternating fills and copies;
 *   stop     the channel stopped, the runlist emptied, the engine switched
 *            off as the BIOS left it; then everything from the engine on
 *            again from nothing, and stopped.
 *
 * /2d runs Phase 4 instead, the graphics engine and its 2D class, with the
 * same window, host unit, channel and comparisons:
 *
 *   units    graphics switched on, its clusters, shader units and ROPs read;
 *   fecs     its registers set and both microcontrollers started, until FECS
 *            says how large a channel's state is;
 *   state    the first drawing state made and saved by FECS, and copied for
 *            the channel;
 *   then host, blits, speed and soak as above, through class 902Dh.
 * /stop:units, /stop:fecs and /stop:state end it there, and /stop:passes after
 * the blits and the rectangles the driver draws in passes. /align tries, after
 * the blits, which addresses and pitches the class takes, and ends.
 *
 * /stop:pre, /stop:window, /stop:engine, /stop:host, /stop:blits and
 * /stop:speed end the run after that stage, with everything taken down.
 * /latetable leaves BAR1 without its table unless the host misses the first
 * submission, which it no longer does.
 * The host gives a new channel to engine 0, graphics, which is off here:
 * /engine:none starts the channel as nouveau does, /bar0 keeps the host unit
 * off engine 0, /freeze0 has the host leave engine 0 alone and /graph
 * switches the graphics engine on, with nothing loaded into it.
 * /map stops after the window stage and maps BAR1's page table word by word.
 * /freestart starts the engine's processor at once, where nouveau has it
 * wait for the host's first channel. /selftest runs it all against gf108_channel_model.c instead of a card, and
 * /break:colour, /break:stray, /break:doorbell and /break:writes make the
 * model wrong.
 *
 * Writes C:\V9XDIAG\V9XGFCH.INI, and V9XGFCH.LOG through the disk cache, so
 * a hang leaves the step it happened in. Nothing here touches the display
 * or enables an interrupt: the engine's page directory maps only the
 * window, and the VxD refuses every other register.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"
#include "gf108_channel_probe.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_GFCH_PATH        V9X_DIAG_PATH("V9XGFCH.INI")
#define V9X_GFCH_LOG         V9X_DIAG_PATH("V9XGFCH.LOG")
#define V9X_GFCH_VXD         "\\\\.\\GFCH.VXD"
#define V9X_GF108_ID         0x0f0010deul

/* The test surfaces, 512 bytes by 128 lines, in the window's second page. */
#define V9X_SURFACE_A        0x00200000ul
#define V9X_SURFACE_B        0x00210000ul
#define V9X_SCRATCH          0x00220000ul
#define V9X_SURFACE_PITCH    512ul
#define V9X_SURFACE_LINES    128ul
#define V9X_SURFACE_WORDS    0x4000ul

#define V9X_SEMAPHORE_WAIT   1000000ul
/* Pushbuffer slots: every submission is waited for before the next, so
 * fewer than the ring's entries will do. */
#define V9X_PUSH_SLOT_BYTES  256ul
#define V9X_PUSH_SLOTS       (V9X_GF108_PUSH_BYTES / V9X_PUSH_SLOT_BYTES)
#define V9X_PUSH_WORDS       (V9X_PUSH_SLOT_BYTES / 4ul)

/* The graphics engine's memory, in the window's second half. */
#define V9X_GR_STATE_FIRST   0x00400000ul
#define V9X_GR_STATE         0x00480000ul
#define V9X_GR_STATE_ROOM    0x00080000ul
#define V9X_GR_LIST          0x00500000ul
#define V9X_GR_PAGEPOOL      0x00508000ul
#define V9X_GR_BUNDLE        0x00510000ul
#define V9X_GR_ATTRIBUTE     0x00520000ul
#define V9X_GR_FAULT_WRITE   0x00540000ul
#define V9X_GR_FAULT_READ    0x00560000ul
#define V9X_GR_END           0x00580000ul

#define V9X_SOAK_COUNT       10000ul
#define V9X_SOAK_BATCH       80ul
#define V9X_SOAK_CHECK       25ul

typedef char v9x_gfch_header_matches[
    offsetof(struct v9x_gfch_result, results) ==
    sizeof(DWORD) * V9X_GFCH_HEADER ? 1 : -1];
typedef char v9x_gfch_tables_fit[
    V9X_GF108_BAR_WORDS <= V9X_SURFACE_WORDS ? 1 : -1];
typedef char v9x_gfch_slot_fits[
    V9X_GF108_PUSH_MAX_WORDS <= V9X_PUSH_WORDS &&
    V9X_GF108_2D_MAX_WORDS <= V9X_PUSH_WORDS ? 1 : -1];

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

/* The large buffers are allocated as the program starts: in the file they
 * would be 400 KiB of zeros, sent over a slow link with every build. */
static struct v9x_gfch_request *v9x_request_at;
static struct v9x_gfch_result *v9x_result_at;
#define v9x_request (*v9x_request_at)
#define v9x_result (*v9x_result_at)
static v9x_u32 *v9x_region;
/* What each surface should hold, kept by the CPU. */
static v9x_u32 *v9x_expect_a;
static v9x_u32 *v9x_expect_b;
static BYTE *v9x_held;

static HANDLE v9x_device = INVALID_HANDLE_VALUE;
static DWORD v9x_config;
static DWORD v9x_selftest;
static DWORD v9x_model_wrong;
static DWORD v9x_channel_up;
static DWORD v9x_put;
static DWORD v9x_payload;
static DWORD v9x_engine_up;
static DWORD v9x_fifo_up;
static DWORD v9x_free_start;
static DWORD v9x_table_on;
static DWORD v9x_table_late;
/* What to try about the channel being given to the graphics engine. */
static DWORD v9x_start_word = V9X_GF108_CHAN_START;
static DWORD v9x_bar_graph;
static DWORD v9x_freeze_graph;
static DWORD v9x_graph_on;
static DWORD v9x_graph_up;
/* Phase 4: draw with the graphics engine's 2D class. */
static DWORD v9x_two_d;
static struct v9x_gf108_gr v9x_gr;
/* Units to switch on with it, and those of them that were off. /units:
 * names others than the one needed, in hexadecimal; nouveau's choice is
 * FFFFFFFF (nv50_mc_init). */
static DWORD v9x_others;
static DWORD v9x_others_up;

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
    file = CreateFileA(V9X_GFCH_LOG, GENERIC_WRITE, 0, 0, OPEN_ALWAYS,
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

    WritePrivateProfileStringA(section, key, value, V9X_GFCH_PATH);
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
    WritePrivateProfileStringA(0, 0, 0, V9X_GFCH_PATH);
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

/* The hexadecimal number after a switch, or fallback without the switch. */
static DWORD v9x_switch_hex(const char *switch_text, DWORD fallback)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(switch_text);
    DWORD value = 0ul;
    char digit;

    while (*line != '\0') {
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, line,
                           length, switch_text, length) == CSTR_EQUAL) {
            for (line += length; ; ++line) {
                digit = *line;
                if (digit >= '0' && digit <= '9') {
                    value = (value << 4) | (DWORD)(digit - '0');
                } else if ((digit | 0x20) >= 'a' && (digit | 0x20) <= 'f') {
                    value = (value << 4) | (DWORD)((digit | 0x20) - 'a' + 10);
                } else {
                    return value;
                }
            }
        }
        ++line;
    }
    return fallback;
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

    if (at >= V9X_GFCH_OP_MAX) {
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

    if (first + count > V9X_GFCH_DATA) {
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
        v9x_gfch_model_run(&v9x_request, &v9x_result, v9x_model_wrong);
    } else {
        ok = DeviceIoControl(v9x_device, V9X_GFCH_RUN, &v9x_request,
                             sizeof(v9x_request), &v9x_result,
                             sizeof(v9x_result), &returned, 0);
        if (!ok || returned != sizeof(v9x_result) ||
            v9x_result.magic != V9X_GFCH_MAGIC) {
            v9x_text("Report", "Stage", stage);
            v9x_end("DIOC-FAILED", 2u);
        }
        if (v9x_config_read(v9x_config, 0ul) != V9X_GF108_ID) {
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
    { V9X_GF108_PMC_ENABLE, "Enable" },
    { V9X_GF108_PBDMA_ENABLE, "HostUnits" },
    { 0x000100ul, "Interrupts" },
    { V9X_GF108_FIFO_INTR, "FifoIntr" },
    { V9X_GF108_FIFO_CONTROL, "FifoControl" },
    { V9X_GF108_FIFO_PBDMAS, "FifoUnits" },
    { V9X_GF108_USERD_BASE, "UserdBase" },
    { V9X_GF108_RL_ADDRESS, "RunlistAddress" },
    { V9X_GF108_RL_COUNT, "RunlistCount" },
    { V9X_GF108_RL_STATUS, "RunlistStatus" },
    { 0x00252cul, "Fifo252C" },
    { 0x00254cul, "SchedError" },
    { 0x00256cul, "Fifo256C" },
    { 0x00258cul, "Fifo258C" },
    { 0x00259cul, "FaultUnits" },
    { 0x0025a0ul, "HostUnitErrors" },
    { V9X_GF108_FIFO_ASSIGN, "Assign0" },
    { V9X_GF108_FIFO_ASSIGN + 16ul, "Assign4" },
    { V9X_GF108_FIFO_2A04, "Fifo2A04" },
    { 0x002278ul, "Fifo2278" },
    { 0x002630ul, "RunlistBlock" },
    { 0x0025a8ul, "EngineEvents0" },
    { 0x002640ul, "Engine0Status" },
    { 0x002634ul, "Preempt" },
    /* Engine 4 is copy engine 0 (gf100_fifo_runl_ctor). */
    { 0x002650ul, "CopyStatus" },
    /* The faults of graphics (0), BAR1 (4), the host (7) and copy engine
     * 0 (15h). */
    { 0x002800ul, "FaultGraphInst" },
    { 0x002804ul, "FaultGraphLow" },
    { 0x00280cul, "FaultGraphType" },
    { 0x002840ul, "FaultBar1Inst" },
    { 0x002844ul, "FaultBar1Low" },
    { 0x00284cul, "FaultBar1Type" },
    { 0x002870ul, "FaultHostInst" },
    { 0x002874ul, "FaultHostLow" },
    { 0x00287cul, "FaultHostType" },
    { 0x002950ul, "FaultCopyInst" },
    { 0x002954ul, "FaultCopyLow" },
    { 0x00295cul, "FaultCopyType" },
    { 0x002a00ul, "RunlistIntr" },
    { V9X_GF108_CHAN_INST(V9X_CHANNEL), "ChannelInst" },
    { V9X_GF108_CHAN_CONTROL(V9X_CHANNEL), "ChannelControl" },
    { V9X_GF108_MMU_CONTROL, "MmuControl" },
    { 0x121c58ul, "RingErrors0" },
    { 0x121c5cul, "RingErrors1" }
};
#define V9X_STATE_COUNT (sizeof(v9x_state) / sizeof(v9x_state[0]))

/* Read only while their unit is on: a unit that is off answers with an error
 * the card keeps. */
static const DWORD v9x_host_state[] = {
    0x048ul, 0x04cul, 0x054ul, 0x0c0ul, 0x0c4ul, 0x108ul, 0x120ul, 0x13cul
};
#define V9X_HOST_STATE_COUNT \
    (sizeof(v9x_host_state) / sizeof(v9x_host_state[0]))
static const DWORD v9x_copy_state[] = {
    0x008ul, 0x018ul, 0x01cul, 0x040ul, 0x044ul, 0x048ul, 0x050ul, 0x054ul,
    0x100ul, 0x108ul, 0x128ul, 0x12cul
};
#define V9X_COPY_STATE_COUNT \
    (sizeof(v9x_copy_state) / sizeof(v9x_copy_state[0]))

/* The graphics engine: what nouveau's interrupt handler reads
 * (gf100_gr_intr, gf100_gr_trap_intr, gf100_gr_ctxctl_debug_unit), and FECS's
 * own channel registers. Not its command register, 409504h: one read of it
 * and nothing in FECS answered again on M-WR8B90. */
static const DWORD v9x_graph_state[] = {
    0x400100ul, 0x400108ul, 0x400110ul, 0x400118ul, 0x400500ul, 0x40060cul,
    0x400700ul, 0x400704ul, 0x400708ul, 0x404000ul, 0x404154ul, 0x404160ul,
    0x404170ul, 0x40420cul, 0x404490ul, 0x404600ul, 0x405840ul, 0x40601cul,
    0x408030ul, 0x409100ul, 0x409400ul, 0x409604ul, 0x409614ul,
    0x409800ul, 0x409804ul, 0x409808ul, 0x40980cul, 0x409810ul, 0x409814ul,
    0x409818ul, 0x40981cul, 0x409a0cul, 0x409a10ul, 0x409b00ul, 0x409b04ul,
    0x409b0cul, 0x409c00ul, 0x409c18ul, 0x410070ul, 0x410144ul, 0x500420ul,
    0x500900ul, 0x501028ul, 0x500824ul, 0x502100ul, 0x502400ul, 0x502608ul,
    0x502800ul, 0x502804ul, 0x502814ul, 0x50281cul, 0x502c90ul, 0x504508ul,
    0x504d08ul
};
#define V9X_GRAPH_STATE_COUNT \
    (sizeof(v9x_graph_state) / sizeof(v9x_graph_state[0]))

static DWORD v9x_host_units;

static void v9x_report_state(const char *section)
{
    DWORD ops[V9X_STATE_COUNT];
    DWORD host[V9X_PBDMA_MAX * V9X_HOST_STATE_COUNT];
    DWORD copy[V9X_COPY_STATE_COUNT];
    DWORD graph[V9X_GRAPH_STATE_COUNT];
    DWORD get;
    DWORD put;
    DWORD semaphore;
    DWORD unit;
    DWORD index;
    char key[16];

    v9x_begin();
    for (index = 0ul; index < V9X_STATE_COUNT; ++index) {
        ops[index] = v9x_read(v9x_state[index].offset);
    }
    for (unit = 0ul; unit < V9X_PBDMA_MAX; ++unit) {
        for (index = 0ul; index < V9X_HOST_STATE_COUNT; ++index) {
            if ((v9x_host_units & (1ul << unit)) != 0ul) {
                host[unit * V9X_HOST_STATE_COUNT + index] =
                    v9x_read(V9X_PBDMA(unit) + v9x_host_state[index]);
            }
        }
    }
    for (index = 0ul; index < V9X_COPY_STATE_COUNT; ++index) {
        if (v9x_engine_up != 0ul) {
            copy[index] = v9x_read(V9X_CE + v9x_copy_state[index]);
        }
    }
    for (index = 0ul; index < V9X_GRAPH_STATE_COUNT; ++index) {
        if (v9x_graph_up != 0ul) {
            graph[index] = v9x_read(v9x_graph_state[index]);
        }
    }
    get = v9x_op(V9X_OP_VRAM_READ, V9X_USERD_AT + V9X_GF108_USERD_GP_GET,
                 0ul, 0ul);
    put = v9x_op(V9X_OP_VRAM_READ, V9X_USERD_AT + V9X_GF108_USERD_GP_PUT,
                 0ul, 0ul);
    semaphore = v9x_op(V9X_OP_VRAM_READ, V9X_GF108_SEMAPHORE, 0ul, 0ul);
    if (!v9x_run(section)) {
        return;
    }
    for (index = 0ul; index < V9X_STATE_COUNT; ++index) {
        v9x_key(section, v9x_state[index].name, v9x_value(ops[index]));
    }
    for (unit = 0ul; unit < V9X_PBDMA_MAX; ++unit) {
        for (index = 0ul; index < V9X_HOST_STATE_COUNT; ++index) {
            if ((v9x_host_units & (1ul << unit)) != 0ul) {
                lstrcpyA(key, "Host");
                v9x_hex(key + 4, V9X_PBDMA(unit) + v9x_host_state[index], 6);
                v9x_key(section, key, v9x_value(
                    host[unit * V9X_HOST_STATE_COUNT + index]));
            }
        }
    }
    for (index = 0ul; index < V9X_COPY_STATE_COUNT; ++index) {
        if (v9x_engine_up != 0ul) {
            lstrcpyA(key, "Copy");
            v9x_hex(key + 4, v9x_copy_state[index], 3);
            v9x_key(section, key, v9x_value(copy[index]));
        }
    }
    for (index = 0ul; index < V9X_GRAPH_STATE_COUNT; ++index) {
        if (v9x_graph_up != 0ul) {
            lstrcpyA(key, "Graph");
            v9x_hex(key + 5, v9x_graph_state[index], 6);
            v9x_key(section, key, v9x_value(graph[index]));
        }
    }
    v9x_key(section, "GpGet", v9x_value(get));
    v9x_key(section, "GpPut", v9x_value(put));
    v9x_key(section, "Semaphore", v9x_value(semaphore));
}

/* gf100_bar_bar1_wait: the BAR flush, twice, before BAR1 is used again. */
static void v9x_table_settle(void)
{
    v9x_write(V9X_BAR_FLUSH, 1ul);
    v9x_wait(V9X_BAR_FLUSH, 2ul, 0ul);
    v9x_write(V9X_BAR_FLUSH, 1ul);
    v9x_wait(V9X_BAR_FLUSH, 2ul, 0ul);
}

/* gf100_chan_stop, the preempt, an empty runlist and the unbind; then the
 * host unit and the engine as the BIOS left them. Each wait is a list of its
 * own, because one that runs out ends its list. Returns 1 if both ended. */
static int v9x_stop_channel(const char *section)
{
    DWORD wait;
    int good = 1;

    v9x_log("run", section);
    if (v9x_channel_up != 0ul) {
        v9x_channel_up = 0ul;
        v9x_begin();
        v9x_write(V9X_GF108_CHAN_CONTROL(V9X_CHANNEL), V9X_GF108_CHAN_STOP);
        v9x_write(V9X_GF108_PREEMPT, V9X_CHANNEL);
        wait = v9x_wait(V9X_GF108_PREEMPT, V9X_GF108_PREEMPT_PENDING, 0ul);
        if (!v9x_run(section)) {
            return 0;
        }
        v9x_key(section, "PreemptWait", v9x_value(wait));
        if (v9x_value(wait) == V9X_OP_TIMEOUT) {
            good = 0;
        }
        v9x_begin();
        v9x_write(V9X_GF108_RL_COUNT, V9X_GF108_RL_COUNT_BASE);
        wait = v9x_wait(V9X_GF108_RL_STATUS, V9X_GF108_RL_PENDING, 0ul);
        if (!v9x_run(section)) {
            return 0;
        }
        v9x_key(section, "EmptyWait", v9x_value(wait));
        if (v9x_value(wait) == V9X_OP_TIMEOUT) {
            good = 0;
        }
        v9x_begin();
        v9x_write(V9X_GF108_CHAN_INST(V9X_CHANNEL), 0ul);
        if (!v9x_run(section)) {
            return 0;
        }
        v9x_report_state(section);
    }
    v9x_begin();
    if (v9x_fifo_up != 0ul) {
        v9x_write(V9X_GF108_FIFO_CONTROL, 0ul);
        v9x_write(V9X_GF108_USERD_BASE, 0ul);
        v9x_write(V9X_GF108_PBDMA_ENABLE, 0ul);
        v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_FIFO, 0ul, 0ul);
        v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_FIFO, V9X_GF108_PMC_FIFO, 0ul);
    }
    if (v9x_engine_up != 0ul) {
        v9x_write(V9X_CE_ACCESS, 0ul);
        v9x_write(V9X_CE_INTR_MASK, 0xfffffffful);
        v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_COPY0, 0ul, 0ul);
    }
    if (v9x_graph_up != 0ul) {
        v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_GRAPH, 0ul, 0ul);
        v9x_graph_up = 0ul;
    }
    if (v9x_others_up != 0ul) {
        v9x_op(V9X_OP_ENABLE, v9x_others_up, 0ul, 0ul);
        v9x_others_up = 0ul;
    }
    if (v9x_table_on != 0ul) {
        v9x_op(V9X_OP_BAR1_TABLE, 0ul, 0ul, 0ul);
        v9x_table_settle();
    }
    v9x_fifo_up = 0ul;
    v9x_engine_up = 0ul;
    v9x_table_on = 0ul;
    v9x_host_units = 0ul;
    if (!v9x_run(section)) {
        return 0;
    }
    return good;
}

/* Every register of the host unit's that is not zero, for a channel that
 * does not run and does not say why. */
static void v9x_report_all(const char *section)
{
    static const DWORD ranges[][2] = {
        { 0x002200ul, 0x002220ul }, { 0x002390ul, 0x00239cul },
        { 0x0025a0ul, 0x0025c0ul }, { 0x002628ul, 0x002658ul },
        { 0x002680ul, 0x0026a0ul }, { 0x0026c0ul, 0x0026c4ul },
        { 0x002790ul, 0x002800ul }, { 0x002a00ul, 0x002a30ul },
        { 0x003000ul, 0x003010ul }, { 0x040000ul, 0x040150ul }
    };
    DWORD ops[256];
    DWORD count = 0ul;
    DWORD range;
    DWORD at;
    char key[16];

    v9x_begin();
    for (range = 0ul; range < sizeof(ranges) / sizeof(ranges[0]); ++range) {
        for (at = ranges[range][0]; at < ranges[range][1]; at += 4ul) {
            ops[count++] = v9x_read(at);
        }
    }
    if (!v9x_run(section)) {
        return;
    }
    count = 0ul;
    for (range = 0ul; range < sizeof(ranges) / sizeof(ranges[0]); ++range) {
        for (at = ranges[range][0]; at < ranges[range][1]; at += 4ul) {
            if (v9x_value(ops[count]) != 0ul) {
                lstrcpyA(key, "R");
                v9x_hex(key + 1, at, 6);
                v9x_key(section, key, v9x_value(ops[count]));
            }
            ++count;
        }
    }
}

/* A failed stage: what the chip says, then the channel taken down. */
static void v9x_fail(const char *result, UINT code)
{
    v9x_report_state("AtFailure");
    if (v9x_fifo_up != 0ul) {
        v9x_report_all("AllAtFailure");
    }
    v9x_stop_channel("StopAfterFailure");
    v9x_end(result, code);
}

/* ---- The stages. ---- */

static void v9x_stage_pre(void)
{
    DWORD intr;
    DWORD table;

    /* The VxD reports the BARs and the chip only on the run that maps the
     * card, the first. */
    v9x_begin();
    intr = v9x_read(V9X_PMC_INTR_ENABLE);
    table = v9x_read(0x001704ul);
    if (!v9x_run("pre")) {
        v9x_end("PRE-REFUSED", 4u);
    }
    v9x_key("Report", "Bar0", v9x_result.bar0);
    v9x_key("Report", "Bar1", v9x_result.bar1);
    v9x_key("Report", "Boot0", v9x_result.boot0);
    v9x_key("Before", "InterruptEnable", v9x_value(intr));
    v9x_key("Before", "Bar1Table", v9x_value(table));
    v9x_report_state("Before");
}

/* The places tried: the ends of the structures, of the surfaces and of the
 * window. */
static const DWORD v9x_places[] = {
    0ul, V9X_GF108_SEMAPHORE, 0x81000ul, 0xffffcul, V9X_SURFACE_A, V9X_SCRATCH,
    V9X_WINDOW_BYTES - 4ul
};
#define V9X_PLACE_COUNT (sizeof(v9x_places) / sizeof(v9x_places[0]))

/* One direction: written by one road and read by the other. The PRAMIN
 * window is moved and put back in one list, so nothing runs between. */
static DWORD v9x_window_way(int through_bar, DWORD pattern, DWORD old_window)
{
    DWORD ops[V9X_PLACE_COUNT];
    DWORD restored;
    DWORD index;
    DWORD inside;
    DWORD bad = 0ul;
    char key[16];

    v9x_begin();
    for (index = 0ul; index < V9X_PLACE_COUNT; ++index) {
        inside = V9X_PRAMIN + (v9x_places[index] & 0xffffful);
        v9x_write(V9X_PRAMIN_WINDOW,
                  (V9X_WINDOW_VRAM + (v9x_places[index] & 0x700000ul)) >> 16);
        if (through_bar) {
            v9x_op(V9X_OP_VRAM_FILL, v9x_places[index], 1ul,
                   pattern | v9x_places[index]);
            v9x_op(V9X_OP_VRAM_READ, v9x_places[index], 0ul, 0ul);
            ops[index] = v9x_read(inside);
        } else {
            v9x_write(inside, pattern | v9x_places[index]);
            v9x_read(inside);
            ops[index] = v9x_op(V9X_OP_VRAM_READ, v9x_places[index], 0ul,
                                0ul);
        }
    }
    v9x_write(V9X_PRAMIN_WINDOW, old_window);
    restored = v9x_read(V9X_PRAMIN_WINDOW);
    if (!v9x_run("window")) {
        v9x_end("WINDOW-REFUSED", 6u);
    }
    for (index = 0ul; index < V9X_PLACE_COUNT; ++index) {
        lstrcpyA(key, through_bar ? "Inside" : "Direct");
        v9x_hex(key + 6, v9x_places[index], 6);
        v9x_key("Window", key, v9x_value(ops[index]));
        if (v9x_value(ops[index]) != (pattern | v9x_places[index])) {
            ++bad;
        }
    }
    if (v9x_value(restored) != old_window) {
        ++bad;
    }
    return bad;
}

static void v9x_stage_window(void)
{
    DWORD old_window;
    DWORD first;
    DWORD bad;

    v9x_log("run", "window");
    v9x_begin();
    first = v9x_read(V9X_PRAMIN_WINDOW);
    if (!v9x_run("window")) {
        v9x_end("WINDOW-REFUSED", 6u);
    }
    old_window = v9x_value(first);
    v9x_key("Window", "PraminWindow", old_window);
    bad = v9x_window_way(0, 0x5a000000ul, old_window);
    if (bad == 0ul) {
        bad = v9x_window_way(1, 0xa5000000ul, old_window);
    }
    v9x_number("Window", "Bad", bad);
    if (bad != 0ul) {
        v9x_end("WINDOW-FAILED", 6u);
    }
}

#define V9X_CE_TAG_WORDS     64ul

/* A copy of a constant array where the op list can take it. */
static void v9x_stream(DWORD port, const v9x_u32 *words, DWORD count)
{
    DWORD first = v9x_request.data_count;
    DWORD index;

    if (first + count > V9X_GFCH_DATA) {
        v9x_end("TOO-MUCH-DATA", 9u);
    }
    for (index = 0ul; index < count; ++index) {
        v9x_request.data[first + index] = words == 0 ? 0ul : words[index];
    }
    v9x_request.data_count = first + count;
    v9x_op(V9X_OP_STREAM_WRITE, port, first, count);
}

/* The microcode routes its interrupts as its first act. */
static void v9x_running_check(const char *section)
{
    DWORD wait;

    v9x_begin();
    wait = v9x_wait(V9X_CE_INTR_ROUTE, 0xfffffffful, V9X_CE_ROUTE_RUNNING);
    if (!v9x_run(section)) {
        v9x_fail("ENGINE-REFUSED", 5u);
    }
    wait = v9x_value(wait);
    v9x_key(section, "StartWait", wait);
    if (wait == V9X_OP_TIMEOUT) {
        v9x_fail("ENGINE-NOT-RUNNING", 5u);
    }
}

/* engine/falcon.c nvkm_falcon_init, for microcode with its own data. */
static void v9x_stage_engine(const char *section)
{
    DWORD enable;
    DWORD sizes;
    DWORD version;
    DWORD code_limit;
    DWORD data_limit;
    DWORD index;
    DWORD bad_code = 0ul;
    DWORD bad_data = 0ul;

    v9x_log("run", section);
    v9x_engine_up = 1ul;
    v9x_begin();
    v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_COPY0, 0ul, 0ul);
    enable = v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_COPY0, V9X_GF108_PMC_COPY0,
                    0ul);
    v9x_op(V9X_OP_DELAY, 100ul, 0ul, 0ul);
    sizes = v9x_read(V9X_CE_SIZES);
    version = v9x_read(V9X_CE_VERSION);
    if (!v9x_run(section)) {
        v9x_fail("ENGINE-REFUSED", 5u);
    }
    v9x_key(section, "EnableNow", v9x_value(enable));
    sizes = v9x_value(sizes);
    version = v9x_value(version);
    v9x_key(section, "Sizes", sizes);
    v9x_key(section, "Version", version);
    code_limit = (sizes & 0x1fful) << 8;
    data_limit = (sizes & 0x3fe00ul) >> 1;
    v9x_number(section, "CodeBytes", code_limit);
    v9x_number(section, "DataBytes", data_limit);
    /* The upload below is version 3's, for a processor that takes unsigned
     * code. Anything else is not the engine nouveau describes. */
    if ((sizes & 0xffff0000ul) == 0xbadf0000ul || (version & 0xful) < 3ul ||
        (version & 0x30ul) != 0ul ||
        code_limit < V9X_GF108_CE_CODE_WORDS * 4ul ||
        data_limit < V9X_GF108_CE_DATA_WORDS * 4ul ||
        data_limit > 0x4000ul) {
        v9x_fail("ENGINE-UNEXPECTED", 5u);
    }

    v9x_begin();
    v9x_write(V9X_CE_INTR_MASK, 0xfffffffful);
    v9x_write(V9X_CE_CODE_AT, V9X_CE_STEP_WRITE);
    for (index = 0ul; index < V9X_GF108_CE_CODE_WORDS;
         index += V9X_CE_TAG_WORDS) {
        v9x_write(V9X_CE_CODE_TAG, index / V9X_CE_TAG_WORDS);
        v9x_stream(V9X_CE_CODE_PORT, v9x_gf108_ce_code + index,
                   V9X_CE_TAG_WORDS);
    }
    v9x_write(V9X_CE_DATA_AT, V9X_CE_STEP_WRITE);
    v9x_stream(V9X_CE_DATA_PORT, v9x_gf108_ce_data, V9X_GF108_CE_DATA_WORDS);
    v9x_stream(V9X_CE_DATA_PORT, 0,
               data_limit / 4ul - V9X_GF108_CE_DATA_WORDS);
    v9x_write(V9X_CE_CODE_AT, V9X_CE_STEP_READ);
    v9x_op(V9X_OP_STREAM_READ, V9X_CE_CODE_PORT, V9X_GF108_CE_CODE_WORDS,
           0ul);
    v9x_write(V9X_CE_DATA_AT, V9X_CE_STEP_READ);
    v9x_op(V9X_OP_STREAM_READ, V9X_CE_DATA_PORT, V9X_GF108_CE_DATA_WORDS,
           0ul);
    if (!v9x_run(section)) {
        v9x_fail("ENGINE-REFUSED", 5u);
    }
    for (index = 0ul; index < V9X_GF108_CE_CODE_WORDS; ++index) {
        if (v9x_result.block[index] != v9x_gf108_ce_code[index]) {
            ++bad_code;
        }
    }
    for (index = 0ul; index < V9X_GF108_CE_DATA_WORDS; ++index) {
        if (v9x_result.block[V9X_GF108_CE_CODE_WORDS + index] !=
            v9x_gf108_ce_data[index]) {
            ++bad_data;
        }
    }
    v9x_number(section, "CodeReadBackBad", bad_code);
    v9x_number(section, "DataReadBackBad", bad_data);
    v9x_key(section, "CodeFirst", v9x_result.block[0]);
    /* Code that did not arrive is not started. */
    if (bad_code != 0ul || bad_data != 0ul) {
        v9x_fail("ENGINE-LOAD-FAILED", 5u);
    }

    v9x_log("start", section);
    v9x_begin();
    v9x_write(V9X_CE_BLOCK, v9x_free_start != 0ul ? 0ul : 1ul);
    v9x_write(V9X_CE_ENTRY, 0ul);
    v9x_write(V9X_CE_START, 2ul);
    v9x_write(V9X_CE_ACCESS, 3ul);
    v9x_write(V9X_CE_NUMBER, 0ul);
    if (!v9x_run(section)) {
        v9x_fail("ENGINE-REFUSED", 5u);
    }
    v9x_report_state(section);
    /* nouveau's start waits for the host's first channel: control then reads
     * 12h, asked to start and halted, on M-WR8B90. */
    if (v9x_free_start != 0ul) {
        v9x_running_check(section);
    }
}

/* nvkm_fifo_preinit's reset, gf100_fifo_runq_nr, gf100_fifo_init_pbdmas,
 * gf100_runq_init and gf100_fifo_init, without the interrupt enables. */
static void v9x_stage_fifo(const char *section)
{
    static const DWORD assignment[] = {
        ~1ul, ~2ul, ~2ul, ~2ul, ~4ul, ~2ul
    };
    DWORD units;
    DWORD other;
    DWORD state[V9X_PBDMA_MAX];
    DWORD unit;

    v9x_log("run", section);
    v9x_fifo_up = 1ul;
    v9x_begin();
    if (v9x_graph_on != 0ul) {
        v9x_graph_up = 1ul;
        v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_GRAPH, V9X_GF108_PMC_GRAPH, 0ul);
    }
    v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_FIFO, 0ul, 0ul);
    v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_FIFO, V9X_GF108_PMC_FIFO, 0ul);
    v9x_op(V9X_OP_DELAY, 100ul, 0ul, 0ul);
    v9x_write(V9X_GF108_PBDMA_ENABLE, 0xfffffffful);
    units = v9x_read(V9X_GF108_PBDMA_ENABLE);
    other = v9x_read(V9X_GF108_FIFO_2A04);
    if (!v9x_run(section)) {
        v9x_fail("FIFO-REFUSED", 7u);
    }
    v9x_host_units = v9x_value(units);
    v9x_key(section, "Units", v9x_host_units);
    if (v9x_host_units == 0ul || v9x_host_units >= (1ul << V9X_PBDMA_MAX)) {
        v9x_host_units = 0ul;
        v9x_fail("FIFO-UNEXPECTED", 7u);
    }

    other = v9x_value(other);
    v9x_begin();
    v9x_write(V9X_GF108_PBDMA_ENABLE, v9x_host_units);
    v9x_write(V9X_GF108_FIFO_PBDMAS, v9x_host_units);
    if ((v9x_host_units & 7ul) == 7ul) {
        for (unit = 0ul; unit < 6ul; ++unit) {
            v9x_write(V9X_GF108_FIFO_ASSIGN + unit * 4ul, assignment[unit]);
        }
    }
    if (v9x_bar_graph != 0ul) {
        v9x_write(V9X_GF108_FIFO_ASSIGN, 0xfffffffful);
    }
    if (v9x_freeze_graph != 0ul) {
        v9x_write(V9X_GF108_RL_BLOCK, 1ul);
    }
    v9x_write(V9X_GF108_FIFO_2A04, other | V9X_GF108_FIFO_2A04_VALUE);
    for (unit = 0ul; unit < V9X_PBDMA_MAX; ++unit) {
        state[unit] = 0ul;
        if ((v9x_host_units & (1ul << unit)) != 0ul) {
            state[unit] = v9x_read(V9X_PBDMA(unit) + V9X_PBDMA_13C);
        }
    }
    if (!v9x_run(section)) {
        v9x_fail("FIFO-REFUSED", 7u);
    }
    for (unit = 0ul; unit < V9X_PBDMA_MAX; ++unit) {
        state[unit] = v9x_value(state[unit]);
    }

    v9x_begin();
    for (unit = 0ul; unit < V9X_PBDMA_MAX; ++unit) {
        if ((v9x_host_units & (1ul << unit)) != 0ul) {
            v9x_write(V9X_PBDMA(unit) + V9X_PBDMA_13C,
                      state[unit] & ~V9X_PBDMA_13C_CLEAR);
            v9x_write(V9X_PBDMA(unit) + V9X_PBDMA_INTR, 0xfffffffful);
        }
    }
    v9x_write(V9X_GF108_FIFO_CONTROL, 1ul);
    v9x_write(V9X_GF108_USERD_BASE, V9X_GF108_USERD_BASE_ON |
              ((V9X_WINDOW_VRAM + V9X_GF108_USERD) >> 12));
    v9x_write(V9X_GF108_FIFO_INTR, 0xfffffffful);
    if (!v9x_run(section)) {
        v9x_fail("FIFO-REFUSED", 7u);
    }
    v9x_report_state(section);
}

/* The structures and the page table flush. */
static void v9x_channel_build(const char *section)
{
    DWORD bar;
    DWORD before;
    DWORD flush;
    DWORD index;
    DWORD bad = 0ul;

    v9x_log("run", section);
    /* The engine reaches the window and nothing else. */
    if (v9x_gf108_chan_build(V9X_WINDOW_VRAM, V9X_CHANNEL,
                             v9x_region, V9X_GF108_STRUCT_WORDS) !=
        V9X_STATUS_OK) {
        v9x_fail("BUILD-FAILED", 7u);
    }
    v9x_begin();
    v9x_op(V9X_OP_VRAM_FILL, V9X_GF108_USERD, V9X_GF108_USERD_BYTES / 4ul,
           0ul);
    v9x_op(V9X_OP_VRAM_FILL, V9X_GF108_SPT, V9X_GF108_TABLE_BYTES / 4ul,
           0ul);
    v9x_gf108_pages(V9X_WINDOW_VRAM, V9X_WINDOW_BYTES / V9X_GF108_PAGE_BYTES,
                    v9x_expect_b);
    v9x_vram_data(V9X_GF108_SPT + V9X_GF108_PTE_OFFSET(V9X_WINDOW_VRAM),
                  v9x_expect_b, V9X_WINDOW_BYTES / V9X_GF108_PAGE_BYTES *
                  2ul);
    v9x_vram_data(0ul, v9x_region, V9X_GF108_STRUCT_WORDS);
    v9x_op(V9X_OP_VRAM_BLOCK, 0ul, V9X_GF108_STRUCT_WORDS, 0ul);
    if (!v9x_run(section)) {
        v9x_fail("CHANNEL-REFUSED", 7u);
    }
    for (index = 0ul; index < V9X_GF108_STRUCT_WORDS; ++index) {
        if (v9x_result.block[index] != v9x_region[index]) {
            ++bad;
        }
    }
    v9x_number(section, "ReadBackBad", bad);
    if (bad != 0ul) {
        v9x_fail("CHANNEL-FAILED", 7u);
    }
    v9x_put = 0ul;

    v9x_begin();
    v9x_write(V9X_BAR_FLUSH, 1ul);
    bar = v9x_wait(V9X_BAR_FLUSH, 2ul, 0ul);
    before = v9x_read(V9X_GF108_MMU_CONTROL);
    v9x_write(V9X_GF108_MMU_FLUSH_PDB,
              (V9X_WINDOW_VRAM + V9X_GF108_PGD) >> 8);
    v9x_write(V9X_GF108_MMU_FLUSH_GO, V9X_GF108_MMU_FLUSH_ALL);
    flush = v9x_wait(V9X_GF108_MMU_CONTROL, V9X_GF108_MMU_FLUSH_SENT,
                     V9X_GF108_MMU_FLUSH_SENT);
    if (!v9x_run(section)) {
        v9x_fail("CHANNEL-REFUSED", 7u);
    }
    v9x_key(section, "BarFlushWait", v9x_value(bar));
    v9x_key(section, "MmuBefore", v9x_value(before));
    v9x_key(section, "TableFlushWait", v9x_value(flush));
    if ((v9x_result.status & V9X_ST_TIMEOUT) != 0ul) {
        v9x_fail("CHANNEL-FAILED", 7u);
    }

}

/* The channel bound and started, and the runlist, in nouveau's order
 * (nvkm_uchan_init). */
static void v9x_channel_start(const char *section)
{
    DWORD submit;

    v9x_log("start", section);
    v9x_channel_up = 1ul;
    v9x_begin();
    v9x_write(V9X_GF108_CHAN_INST(V9X_CHANNEL), V9X_GF108_CHAN_BOUND |
              ((V9X_WINDOW_VRAM + V9X_GF108_INST) >> 12));
    v9x_write(V9X_GF108_CHAN_CONTROL(V9X_CHANNEL), v9x_start_word);
    v9x_write(V9X_GF108_RL_ADDRESS,
              (V9X_WINDOW_VRAM + V9X_GF108_RUNLIST) >> 12);
    v9x_write(V9X_GF108_RL_COUNT,
              V9X_GF108_RL_COUNT_BASE | V9X_GF108_RUNLIST_COUNT);
    submit = v9x_wait(V9X_GF108_RL_STATUS, V9X_GF108_RL_PENDING, 0ul);
    /* The event for it, acknowledged (gf100_fifo_intr_runlist). */
    v9x_write(V9X_GF108_RL_INTR, 0x10000000ul);
    v9x_write(V9X_GF108_FIFO_INTR, 0x40000000ul);
    if (!v9x_run(section)) {
        v9x_fail("CHANNEL-REFUSED", 7u);
    }
    v9x_key(section, "SubmitWait", v9x_value(submit));
    if (v9x_value(submit) == V9X_OP_TIMEOUT) {
        v9x_fail("CHANNEL-FAILED", 7u);
    }
    v9x_report_state(section);
}

static void v9x_stage_channel(const char *section)
{
    v9x_channel_build(section);
    v9x_channel_start(section);
}

/* ---- Phase 4: the graphics engine. ---- */

/* What gf108_gr.c is given for a card: an op list that is run when it fills,
 * and before anything whose answer decides what follows. */
static void v9x_card_run(void)
{
    if (v9x_request.count != 0ul && !v9x_run("graphics")) {
        v9x_fail("GRAPHICS-REFUSED", 15u);
    }
}

static v9x_u32 v9x_card_read(v9x_u32 offset)
{
    DWORD op;

    if (v9x_request.count >= V9X_GFCH_OP_MAX) {
        v9x_card_run();
        v9x_begin();
    }
    op = v9x_read(offset);
    v9x_card_run();
    v9x_begin();
    return v9x_value(op);
}

static void v9x_card_write(v9x_u32 offset, v9x_u32 value)
{
    if (v9x_request.count >= V9X_GFCH_OP_MAX) {
        v9x_card_run();
        v9x_begin();
    }
    v9x_write(offset, value);
}

static v9x_u16 v9x_card_wait(v9x_u32 offset, v9x_u32 mask, v9x_u32 value)
{
    DWORD op;

    if (v9x_request.count >= V9X_GFCH_OP_MAX) {
        v9x_card_run();
        v9x_begin();
    }
    op = v9x_wait(offset, mask, value);
    v9x_card_run();
    v9x_begin();
    if (v9x_value(op) == V9X_OP_TIMEOUT) {
        v9x_key("Report", "WaitedFor", offset);
        return V9X_FALSE;
    }
    return V9X_TRUE;
}

static void v9x_card_pause(void)
{
    if (v9x_request.count >= V9X_GFCH_OP_MAX) {
        v9x_card_run();
        v9x_begin();
    }
    /* PTIMER reads, each a trip over the bus. */
    v9x_op(V9X_OP_DELAY, 200ul, 0ul, 0ul);
}

static void v9x_card_note(const char *step)
{
    v9x_card_run();
    v9x_begin();
    v9x_log("graphics", step);
}

static const struct v9x_gf108_card v9x_card = {
    v9x_card_read, v9x_card_write, v9x_card_wait, v9x_card_pause,
    v9x_card_note
};
static const struct v9x_gf108_gr_buffers v9x_gr_buffers = {
    V9X_WINDOW_VRAM + V9X_GR_PAGEPOOL, V9X_WINDOW_VRAM + V9X_GR_BUNDLE,
    V9X_WINDOW_VRAM + V9X_GR_ATTRIBUTE,
    V9X_WINDOW_VRAM + V9X_GR_FAULT_WRITE,
    V9X_WINDOW_VRAM + V9X_GR_FAULT_READ
};

/* What a step of gf108_gr.c returned, after the last of its writes. */
static void v9x_graphics_check(const char *section, const char *bad,
                               const char *result)
{
    v9x_card_run();
    if (bad != 0) {
        v9x_text(section, "Bad", bad);
        v9x_fail(result, 15u);
    }
}

/* The register ring keeps the first access that failed until it is told to
 * go on (gf100_privring_intr). */
static void v9x_ring_errors(const char *section)
{
    static const DWORD places[] = {
        0x121c58ul, 0x121c5cul, 0x122120ul, 0x122124ul, 0x122128ul,
        0x124120ul, 0x124124ul, 0x124128ul, 0x128120ul, 0x128124ul,
        0x128128ul
    };
    DWORD ops[sizeof(places) / sizeof(places[0])];
    DWORD index;
    char key[16];

    v9x_begin();
    for (index = 0ul; index < sizeof(places) / sizeof(places[0]); ++index) {
        ops[index] = v9x_read(places[index]);
    }
    if (!v9x_run(section)) {
        return;
    }
    for (index = 0ul; index < sizeof(places) / sizeof(places[0]); ++index) {
        lstrcpyA(key, "Ring");
        v9x_hex(key + 4, places[index], 6);
        v9x_key(section, key, v9x_value(ops[index]));
    }
    if ((v9x_value(ops[0]) | v9x_value(ops[1])) != 0ul) {
        v9x_begin();
        v9x_write(0x121c4cul, 2ul);
        v9x_wait(0x121c4cul, 0x3ful, 0ul);
        v9x_run(section);
    }
}

/* Which of the start-up's registers did not keep what was written: of the
 * first list, and two set by themselves. */
static void v9x_report_kept(const char *section)
{
    const struct v9x_gf108_list *list = &v9x_gf108_lists[V9X_GF108_LIST_INIT];
    DWORD ops[256];
    DWORD count = 0ul;
    DWORD other = 0ul;
    DWORD row;
    DWORD step;
    DWORD access;
    char key[16];

    v9x_begin();
    for (row = 0ul; row < list->count; ++row) {
        for (step = 0ul; step < list->rows[row].count && count < 256ul;
             ++step) {
            ops[count++] = v9x_read(list->rows[row].address +
                                    step * list->rows[row].pitch);
        }
    }
    access = v9x_read(0x400500ul);
    if (!v9x_run(section)) {
        return;
    }
    v9x_key(section, "Kept400500", v9x_value(access));
    count = 0ul;
    for (row = 0ul; row < list->count; ++row) {
        for (step = 0ul; step < list->rows[row].count && count < 256ul;
             ++step) {
            if (v9x_value(ops[count]) != list->rows[row].value) {
                ++other;
                lstrcpyA(key, "Other");
                v9x_hex(key + 5, list->rows[row].address +
                        step * list->rows[row].pitch, 6);
                v9x_key(section, key, v9x_value(ops[count]));
            }
            ++count;
        }
    }
    v9x_number(section, "Registers", count);
    v9x_number(section, "Others", other);
}

static void v9x_stage_units(const char *section)
{
    DWORD enable;
    const char *bad;

    v9x_log("run", section);
    if (v9x_others != 0ul) {
        v9x_begin();
        enable = v9x_read(V9X_GF108_PMC_ENABLE);
        if (!v9x_run(section)) {
            v9x_fail("GRAPHICS-REFUSED", 15u);
        }
        v9x_others_up = v9x_others & ~v9x_value(enable) &
                        ~V9X_ENABLE_BITS;
        v9x_key(section, "OthersOn", v9x_others_up);
        if (v9x_others_up != 0ul) {
            v9x_begin();
            v9x_op(V9X_OP_ENABLE, v9x_others_up, v9x_others_up, 0ul);
            if (!v9x_run(section)) {
                v9x_fail("GRAPHICS-REFUSED", 15u);
            }
        }
    }
    v9x_graph_up = 1ul;
    v9x_begin();
    v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_GRAPH, 0ul, 0ul);
    enable = v9x_op(V9X_OP_ENABLE, V9X_GF108_PMC_GRAPH, V9X_GF108_PMC_GRAPH,
                    0ul);
    v9x_op(V9X_OP_DELAY, 1000ul, 0ul, 0ul);
    if (!v9x_run(section)) {
        v9x_fail("GRAPHICS-REFUSED", 15u);
    }
    v9x_key(section, "EnableNow", v9x_value(enable));
    v9x_begin();
    bad = v9x_gf108_gr_units(&v9x_card, &v9x_gr);
    v9x_number(section, "ShaderUnits", v9x_gr.tpcs);
    v9x_number(section, "Rops", v9x_gr.rops);
    v9x_graphics_check(section, bad, "GRAPHICS-UNEXPECTED");
    v9x_report_state(section);
}

static void v9x_stage_fecs(const char *section)
{
    const char *bad;

    v9x_log("run", section);
    v9x_begin();
    v9x_op(V9X_OP_VRAM_FILL, V9X_GR_STATE_FIRST,
           (V9X_GR_END - V9X_GR_STATE_FIRST) / 4ul, 0ul);
    bad = v9x_gf108_gr_start(&v9x_card, &v9x_gr, &v9x_gr_buffers);
    v9x_card_run();
    v9x_ring_errors(section);
    v9x_report_kept(section);
    v9x_key(section, "LoadPort", v9x_gr.load_port);
    v9x_number(section, "LoadWord", v9x_gr.load_word);
    v9x_key(section, "LoadValue", v9x_gr.load_value);
    v9x_begin();
    v9x_graphics_check(section, bad, "FECS-FAILED");
    v9x_number(section, "StateBytes", v9x_gr.context_bytes);
    v9x_report_state(section);
    if (v9x_gr.context_bytes < 0x1000ul ||
        v9x_gr.context_bytes > V9X_GR_STATE_ROOM ||
        (v9x_gr.context_bytes & 3ul) != 0ul) {
        v9x_fail("FECS-UNEXPECTED", 15u);
    }
}

/* Points the channel's instance block at a state. */
static void v9x_point_at_state(const char *section, DWORD state)
{
    v9x_gf108_gr_instance(v9x_region, V9X_WINDOW_VRAM + state);
    v9x_begin();
    v9x_vram_data(V9X_GF108_INST_CONTEXT,
                  v9x_region + V9X_GF108_INST_CONTEXT / 4ul, 2ul);
    v9x_table_settle();
    if (!v9x_run(section)) {
        v9x_fail("GRAPHICS-REFUSED", 15u);
    }
}

static void v9x_stage_state(const char *section)
{
    v9x_u32 list[V9X_GF108_BUFFER_PAIRS * 2ul];
    v9x_u32 head[2];
    const char *bad;
    DWORD words = v9x_gr.context_bytes / 4ul;
    DWORD pairs;
    DWORD at;
    DWORD some;
    DWORD index;
    DWORD used = 0ul;
    DWORD sum = 0ul;

    v9x_log("run", section);
    v9x_point_at_state(section, V9X_GR_STATE_FIRST);
    v9x_begin();
    bad = v9x_gf108_gr_first_context(&v9x_card, &v9x_gr, &v9x_gr_buffers,
                                     V9X_WINDOW_VRAM + V9X_GF108_INST);
    v9x_graphics_check(section, bad, "STATE-FAILED");

    for (at = 0ul; at < words; at += some) {
        some = words - at < V9X_SURFACE_WORDS ? words - at :
                                                V9X_SURFACE_WORDS;
        v9x_begin();
        v9x_op(V9X_OP_VRAM_BLOCK, V9X_GR_STATE_FIRST + at * 4ul, some, 0ul);
        if (!v9x_run(section)) {
            v9x_fail("GRAPHICS-REFUSED", 15u);
        }
        for (index = 0ul; index < some; ++index) {
            v9x_expect_a[index] = v9x_result.block[index];
            sum = ((sum << 1) | (sum >> 31)) ^ v9x_expect_a[index];
            if (v9x_expect_a[index] != 0ul) {
                ++used;
            }
        }
        v9x_begin();
        v9x_vram_data(V9X_GR_STATE + at * 4ul, v9x_expect_a, some);
        if (!v9x_run(section)) {
            v9x_fail("GRAPHICS-REFUSED", 15u);
        }
    }
    v9x_number(section, "WordsUsed", used);
    v9x_key(section, "Sum", sum);
    v9x_report_state(section);
    /* FECS answered; that it also saved is this. */
    if (used < 64ul) {
        v9x_fail("STATE-EMPTY", 15u);
    }

    pairs = v9x_gf108_gr_buffer_list(&v9x_gr, &v9x_gr_buffers, list);
    v9x_gf108_gr_context_head(head, V9X_WINDOW_VRAM + V9X_GR_LIST, pairs);
    v9x_begin();
    v9x_vram_data(V9X_GR_LIST, list, pairs * 2ul);
    v9x_vram_data(V9X_GR_STATE, head, 2ul);
    if (!v9x_run(section)) {
        v9x_fail("GRAPHICS-REFUSED", 15u);
    }
    v9x_point_at_state(section, V9X_GR_STATE);
}

/* Queues words method words: pushbuffer, ring entry, GP_PUT, which the host
 * sees by itself, and a wait for the payload. Returns the wait's op. */
static DWORD v9x_kick(const v9x_u32 *push, DWORD words, DWORD payload)
{
    DWORD slot = V9X_GF108_PUSH + (v9x_put % V9X_PUSH_SLOTS) *
                 V9X_PUSH_SLOT_BYTES;
    v9x_u32 entry[2];

    v9x_vram_data(slot, push, words);
    v9x_gf108_gp_entry(V9X_WINDOW_VRAM + slot, words, entry);
    v9x_vram_data(V9X_GF108_GPFIFO + v9x_put * 8ul, entry, 2ul);
    /* A read back, so the words are in memory before GP_PUT moves. */
    v9x_op(V9X_OP_VRAM_READ, V9X_GF108_GPFIFO + v9x_put * 8ul, 0ul, 0ul);
    v9x_put = (v9x_put + 1ul) % V9X_GF108_GPFIFO_ENTRIES;
    v9x_op(V9X_OP_VRAM_FILL, V9X_USERD_AT + V9X_GF108_USERD_GP_PUT, 1ul,
           v9x_put);
    return v9x_op(V9X_OP_WAIT_VRAM, V9X_GF108_SEMAPHORE, payload,
                  V9X_SEMAPHORE_WAIT);
}

/* BAR1's page table. First on, a look through it, and off again in one list,
 * so a wrong table is gone before anything else touches BAR1; the desktop is
 * written through BAR1 too. Only then on to stay. */
static void v9x_table_build(const char *section)
{
    DWORD flush;
    DWORD page;
    DWORD pages = V9X_SURFACE_WORDS / 2ul;
    DWORD total = V9X_GF108_BAR_SPAN_MAX / V9X_GF108_PAGE_BYTES;

    /* Both page tables, a list for every 8,192 pages. */
    for (page = 0ul; page < total; page += pages) {
        v9x_gf108_pages(page * V9X_GF108_PAGE_BYTES, pages, v9x_expect_b);
        v9x_begin();
        v9x_vram_data(V9X_BAR_TABLES + V9X_GF108_BAR_SPT + page * 8ul,
                      v9x_expect_b, V9X_SURFACE_WORDS);
        if (!v9x_run(section)) {
            v9x_fail("TABLE-REFUSED", 7u);
        }
    }
    if (v9x_gf108_bar_build(V9X_WINDOW_VRAM + V9X_BAR_TABLES,
                            V9X_GF108_BAR_SPAN_MAX, v9x_expect_b,
                            V9X_GF108_BAR_WORDS) != V9X_STATUS_OK) {
        v9x_fail("BUILD-FAILED", 7u);
    }
    v9x_begin();
    v9x_vram_data(V9X_BAR_TABLES, v9x_expect_b, V9X_GF108_BAR_WORDS);
    v9x_write(V9X_BAR_FLUSH, 1ul);
    v9x_wait(V9X_BAR_FLUSH, 2ul, 0ul);
    v9x_write(V9X_GF108_MMU_FLUSH_PDB,
              (V9X_WINDOW_VRAM + V9X_BAR_TABLES + V9X_GF108_BAR_PGD) >> 8);
    v9x_write(V9X_GF108_MMU_FLUSH_GO, V9X_GF108_MMU_FLUSH_BAR);
    flush = v9x_wait(V9X_GF108_MMU_CONTROL, V9X_GF108_MMU_FLUSH_SENT,
                     V9X_GF108_MMU_FLUSH_SENT);
    if (!v9x_run(section) || v9x_value(flush) == V9X_OP_TIMEOUT) {
        v9x_fail("TABLE-FAILED", 7u);
    }
}

/* Every word of the window holding its own address, read through the table:
 * where does each page of BAR1 really lead? Alone, by /map; no engine and no
 * channel. The table is on only inside each list. */
static void v9x_stage_map(void)
{
    DWORD at;
    DWORD index;
    DWORD got;
    DWORD want;
    DWORD bad;
    DWORD pages = 0ul;
    DWORD total = 0ul;
    char key[16];

    v9x_log("run", "map");
    for (at = 0ul; at < V9X_WINDOW_BYTES; at += V9X_SURFACE_WORDS * 4ul) {
        for (index = 0ul; index < V9X_SURFACE_WORDS; ++index) {
            v9x_expect_a[index] = V9X_WINDOW_VRAM + at + index * 4ul;
        }
        v9x_begin();
        v9x_vram_data(at, v9x_expect_a, V9X_SURFACE_WORDS);
        if (!v9x_run("map")) {
            v9x_end("MAP-REFUSED", 14u);
        }
    }
    v9x_table_build("Map");
    for (at = 0ul; at < V9X_WINDOW_BYTES; at += V9X_SURFACE_WORDS * 4ul) {
        v9x_begin();
        v9x_op(V9X_OP_BAR1_TABLE, 1ul, V9X_BAR_TABLES, 0ul);
        v9x_table_settle();
        v9x_op(V9X_OP_VRAM_BLOCK, at, V9X_SURFACE_WORDS, 0ul);
        v9x_op(V9X_OP_BAR1_TABLE, 0ul, 0ul, 0ul);
        v9x_table_settle();
        if (!v9x_run("map")) {
            v9x_end("MAP-REFUSED", 14u);
        }
        bad = 0ul;
        for (index = 0ul; index < V9X_SURFACE_WORDS; ++index) {
            got = v9x_result.block[index];
            want = at + index * 4ul;
            if (want >= V9X_BAR_TABLES &&
                want < V9X_BAR_TABLES + V9X_GF108_BAR_SPT +
                       2ul * V9X_GF108_TABLE_BYTES) {
                continue;
            }
            want += V9X_WINDOW_VRAM;
            if (got != want) {
                /* The first wrong word of a page, and the last. */
                if (bad == 0ul && pages < 24ul) {
                    lstrcpyA(key, "At");
                    v9x_hex(key + 2, at + index * 4ul, 6);
                    v9x_key("Map", key, got);
                }
                ++bad;
            }
        }
        if (bad != 0ul) {
            if (pages < 24ul) {
                lstrcpyA(key, "Bad");
                v9x_hex(key + 3, at, 6);
                v9x_number("Map", key, bad);
            }
            ++pages;
            total += bad;
        }
    }
    v9x_number("Map", "PagesWrong", pages);
    v9x_number("Map", "WordsWrong", total);
}

static void v9x_table_start(const char *section)
{
    DWORD early[V9X_PLACE_COUNT];
    DWORD seen[V9X_PLACE_COUNT];
    DWORD plain[V9X_PLACE_COUNT];
    DWORD early_bad = 0ul;
    DWORD table;
    DWORD after;
    DWORD index;
    DWORD bad = 0ul;
    char key[16];

    v9x_log("run table", section);
    v9x_table_build(section);

    v9x_begin();
    for (index = 0ul; index < V9X_PLACE_COUNT; ++index) {
        plain[index] = v9x_op(V9X_OP_VRAM_READ, v9x_places[index], 0ul, 0ul);
    }
    table = v9x_op(V9X_OP_BAR1_TABLE, 1ul, V9X_BAR_TABLES, 0ul);
    /* Without the flushes below the second read after the switch was wrong
     * on M-WR8B90; what these read is reported and not judged. */
    for (index = 0ul; index < V9X_PLACE_COUNT; ++index) {
        early[index] = v9x_op(V9X_OP_VRAM_READ, v9x_places[index], 0ul, 0ul);
    }
    v9x_table_settle();
    for (index = 0ul; index < V9X_PLACE_COUNT; ++index) {
        seen[index] = v9x_op(V9X_OP_VRAM_READ, v9x_places[index], 0ul, 0ul);
    }
    after = v9x_op(V9X_OP_BAR1_TABLE, 0ul, 0ul, 0ul);
    v9x_table_settle();
    if (!v9x_run(section)) {
        v9x_fail("TABLE-REFUSED", 7u);
    }
    v9x_key(section, "TableOn", v9x_value(table));
    v9x_key(section, "TableOff", v9x_value(after));
    for (index = 0ul; index < V9X_PLACE_COUNT; ++index) {
        if (v9x_value(early[index]) != v9x_value(plain[index])) {
            ++early_bad;
        }
        if (v9x_value(seen[index]) != v9x_value(plain[index])) {
            ++bad;
            lstrcpyA(key, "Table");
            v9x_hex(key + 5, v9x_places[index], 6);
            v9x_key(section, key, v9x_value(seen[index]));
        }
    }
    v9x_number(section, "TableEarlyBad", early_bad);
    v9x_number(section, "TableBad", bad);
    if (bad != 0ul) {
        v9x_fail("TABLE-FAILED", 7u);
    }

    v9x_table_on = 1ul;
    v9x_begin();
    v9x_op(V9X_OP_BAR1_TABLE, 1ul, V9X_BAR_TABLES, 0ul);
    v9x_table_settle();
    if (!v9x_run(section)) {
        v9x_fail("TABLE-REFUSED", 7u);
    }
}

static void v9x_stage_host(const char *section)
{
    v9x_u32 push[V9X_PUSH_WORDS];
    DWORD wait;

    v9x_log("run", section);
    ++v9x_payload;
    v9x_begin();
    wait = v9x_kick(push, v9x_gf108_push_host_release(
                        push, V9X_WINDOW_VRAM + V9X_GF108_SEMAPHORE,
                        v9x_payload),
                    v9x_payload);
    if (!v9x_run(section)) {
        v9x_fail("HOST-REFUSED", 8u);
    }
    wait = v9x_value(wait);
    v9x_key(section, "Wait", wait);
    if (wait == V9X_OP_TIMEOUT && v9x_table_on == 0ul &&
        v9x_two_d == 0ul) {
        /* The same GP_PUT again, through the table. */
        v9x_report_state("BeforeTable");
        v9x_table_start(section);
        v9x_begin();
        v9x_op(V9X_OP_VRAM_FILL, V9X_USERD_AT + V9X_GF108_USERD_GP_PUT, 1ul,
               v9x_put);
        wait = v9x_op(V9X_OP_WAIT_VRAM, V9X_GF108_SEMAPHORE, v9x_payload,
                      V9X_SEMAPHORE_WAIT);
        if (!v9x_run(section)) {
            v9x_fail("HOST-REFUSED", 8u);
        }
        wait = v9x_value(wait);
        v9x_key(section, "TableWait", wait);
    }
    if (wait == V9X_OP_TIMEOUT) {
        v9x_fail("HOST-FAILED", 8u);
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
    BYTE *held = v9x_held;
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

/* The surface of an address, for a class that is told both: the test
 * surfaces start on 64 KiB, and only the first 64 KiB of the larger ones is
 * addressed by anything but its start. */
static void v9x_surface_of(DWORD address, DWORD pitch, DWORD size,
                           DWORD height, struct v9x_gf108_surface *surface,
                           DWORD *x, DWORD *y)
{
    DWORD inside = address & 0xfffful;

    surface->address = address - inside;
    surface->pitch = pitch;
    surface->width = pitch / size;
    surface->bytes_per_pixel = size;
    *y = inside / pitch;
    *x = (inside % pitch) / size;
    surface->height = *y + height;
}

/* A fill or a copy with whichever engine is under test, then its payload in
 * the semaphore; semaphore 0 for none, the copy engine only. */
static DWORD v9x_fill_words(v9x_u32 *push, const struct v9x_gf108_blt *blt,
                            DWORD semaphore, DWORD payload)
{
    struct v9x_gf108_surface dest;
    struct v9x_gf108_area area;
    DWORD words;

    if (v9x_two_d == 0ul) {
        return v9x_gf108_push_fill(push, blt, semaphore, payload);
    }
    v9x_surface_of(blt->dest, blt->dest_pitch, blt->bytes_per_pixel,
                   blt->height, &dest, &area.x, &area.y);
    area.width = blt->width;
    area.height = blt->height;
    words = v9x_gf108_push_2d_fill(push, &dest, &area, blt->colour);
    return words + v9x_gf108_push_idle_release(push + words, semaphore,
                                               payload);
}

static DWORD v9x_copy_words(v9x_u32 *push, const struct v9x_gf108_blt *blt,
                            DWORD semaphore, DWORD payload)
{
    struct v9x_gf108_surface source;
    struct v9x_gf108_surface dest;
    struct v9x_gf108_area area;
    DWORD x;
    DWORD y;
    DWORD words;

    if (v9x_two_d == 0ul) {
        return v9x_gf108_push_copy(push, blt, semaphore, payload);
    }
    v9x_surface_of(blt->source, blt->source_pitch, blt->bytes_per_pixel,
                   blt->height, &source, &x, &y);
    v9x_surface_of(blt->dest, blt->dest_pitch, blt->bytes_per_pixel,
                   blt->height, &dest, &area.x, &area.y);
    area.width = blt->width;
    area.height = blt->height;
    words = v9x_gf108_push_2d_copy(push, &source, x, y, &dest, &area);
    return words + v9x_gf108_push_idle_release(push + words, semaphore,
                                               payload);
}

/* One case's words. An overlapping copy goes by way of the scratch
 * surface, both halves in one submission; the 2D class is asked to do it
 * itself. */
static DWORD v9x_case_words(v9x_u32 *push, const struct v9x_blit_case *test,
                            DWORD colour, DWORD payload)
{
    struct v9x_gf108_blt blt;
    DWORD semaphore = V9X_WINDOW_VRAM + V9X_GF108_SEMAPHORE;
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
        return v9x_fill_words(push, &blt, semaphore, payload);
    }
    if (v9x_two_d != 0ul || v9x_ga102_blt_overlaps(&blt) == V9X_FALSE) {
        return v9x_copy_words(push, &blt, semaphore, payload);
    }
    blt.dest = V9X_WINDOW_VRAM + V9X_SCRATCH;
    words = v9x_gf108_push_copy(push, &blt, 0ul, 0ul);
    blt.source = blt.dest;
    blt.dest = dest;
    return words + v9x_gf108_push_copy(push + words, &blt, semaphore,
                                       payload);
}

static void v9x_stage_blits(const char *section)
{
    v9x_u32 push[V9X_PUSH_WORDS];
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
        words = 0ul;
        if (number == 0ul) {
            words = v9x_two_d != 0ul ? v9x_gf108_push_2d_setup(push) :
                                       v9x_gf108_push_bind(push);
        }
        words += v9x_case_words(push + words, test, colour, v9x_payload);
        wait = v9x_kick(push, words, v9x_payload);
        if (!v9x_run(section)) {
            v9x_fail("BLIT-REFUSED", 10u);
        }
        if (v9x_value(wait) == V9X_OP_TIMEOUT) {
            v9x_text(section, "TimedOut", test->name);
            v9x_fail("BLIT-TIMEOUT", 10u);
        }
        if (number == 0ul) {
            if (v9x_two_d == 0ul) {
                v9x_running_check(section);
            }
            v9x_report_state("AfterFirstBlit");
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

/* ---- Which addresses and pitches the 2D class takes. ---- */

/* The words of the builders in gf108_2d.c that hold them. */
#define V9X_WORD_DEST_PITCH    6u
#define V9X_WORD_DEST_WIDTH    7u
#define V9X_WORD_DEST_ADDRESS  10u
#define V9X_WORD_SOURCE_PITCH  8u
#define V9X_WORD_SOURCE_WIDTH  9u
#define V9X_WORD_SOURCE_ADDRESS 12u
#define V9X_WORD_COPY_DEST     13u /* where a copy's destination starts */
#define V9X_ALIGN_FILL         0u
#define V9X_ALIGN_DEST         1u
#define V9X_ALIGN_SOURCE       2u
#define V9X_ALIGN_DEST_AT      0x8000ul
#define V9X_ALIGN_WIDTH        40ul
#define V9X_ALIGN_HEIGHT       30ul

static const struct {
    const char *name;
    DWORD role;
    DWORD pitch;
    DWORD offset;
    DWORD x;
    DWORD width;     /* the surface's, in pixels; past the pitch in two */
} v9x_aligned[] = {
    { "FillPitch64", V9X_ALIGN_FILL, 576ul, 0ul, 8ul, 128ul },
    { "FillPitch32", V9X_ALIGN_FILL, 544ul, 0ul, 8ul, 128ul },
    { "FillPitch16", V9X_ALIGN_FILL, 528ul, 0ul, 8ul, 128ul },
    { "FillPitch8", V9X_ALIGN_FILL, 520ul, 0ul, 8ul, 128ul },
    { "FillAt128", V9X_ALIGN_FILL, 512ul, 128ul, 8ul, 128ul },
    { "FillAt64", V9X_ALIGN_FILL, 512ul, 64ul, 8ul, 128ul },
    { "FillAt32", V9X_ALIGN_FILL, 512ul, 32ul, 8ul, 128ul },
    { "FillAt8", V9X_ALIGN_FILL, 512ul, 8ul, 8ul, 128ul },
    { "FillWide", V9X_ALIGN_FILL, 512ul, 0ul, 110ul, 160ul },
    { "ToPitch64", V9X_ALIGN_DEST, 576ul, 0ul, 8ul, 128ul },
    { "ToPitch32", V9X_ALIGN_DEST, 544ul, 0ul, 8ul, 128ul },
    { "ToPitch16", V9X_ALIGN_DEST, 528ul, 0ul, 8ul, 128ul },
    { "ToPitch8", V9X_ALIGN_DEST, 520ul, 0ul, 8ul, 128ul },
    { "ToAt64", V9X_ALIGN_DEST, 512ul, 64ul, 8ul, 128ul },
    { "ToAt8", V9X_ALIGN_DEST, 512ul, 8ul, 8ul, 128ul },
    { "ToWide", V9X_ALIGN_DEST, 512ul, 0ul, 110ul, 160ul },
    { "FromPitch64", V9X_ALIGN_SOURCE, 576ul, 0ul, 8ul, 128ul },
    { "FromPitch32", V9X_ALIGN_SOURCE, 544ul, 0ul, 8ul, 128ul },
    { "FromPitch16", V9X_ALIGN_SOURCE, 528ul, 0ul, 8ul, 128ul },
    { "FromPitch8", V9X_ALIGN_SOURCE, 520ul, 0ul, 8ul, 128ul },
    { "FromAt128", V9X_ALIGN_SOURCE, 512ul, 128ul, 8ul, 128ul },
    { "FromAt64", V9X_ALIGN_SOURCE, 512ul, 64ul, 8ul, 128ul },
    { "FromAt8", V9X_ALIGN_SOURCE, 512ul, 8ul, 8ul, 128ul },
    { "FromWide", V9X_ALIGN_SOURCE, 512ul, 0ul, 110ul, 160ul }
};
#define V9X_ALIGNED_COUNT (sizeof(v9x_aligned) / sizeof(v9x_aligned[0]))

/* The builders refuse what is tried here, so they build an aligned case and
 * its words are changed. A wrong picture or an error is a result, not the
 * end; an engine that does not go on is, and /from:n starts after it. */
static void v9x_stage_align(void)
{
    v9x_u32 push[V9X_PUSH_WORDS];
    struct v9x_gf108_surface plain;
    struct v9x_gf108_area area;
    DWORD number;
    DWORD words;
    DWORD at;
    DWORD wait;
    DWORD trap[4];
    DWORD late;
    DWORD stops;
    DWORD from_at;
    DWORD to_at;
    DWORD from_pitch;
    DWORD to_pitch;
    DWORD from_x;
    DWORD to_x;
    DWORD colour;
    DWORD x;
    DWORD y;

    for (number = v9x_switch_hex("/from:", 0ul); number < V9X_ALIGNED_COUNT;
         ++number) {
        v9x_log("align", v9x_aligned[number].name);
        for (x = 0ul; x < V9X_SURFACE_WORDS; ++x) {
            v9x_expect_a[x] = v9x_random();
        }
        colour = v9x_random();
        plain.address = V9X_WINDOW_VRAM + V9X_SURFACE_A;
        plain.pitch = 1024ul;
        plain.width = 256ul;
        plain.height = 32ul;
        plain.bytes_per_pixel = 4ul;
        area.x = 8ul;
        area.y = 1ul;
        area.width = V9X_ALIGN_WIDTH;
        area.height = V9X_ALIGN_HEIGHT;
        from_at = 0ul;
        from_pitch = 512ul;
        from_x = 8ul;
        to_at = V9X_ALIGN_DEST_AT;
        to_pitch = 512ul;
        to_x = 8ul;
        if (v9x_aligned[number].role == V9X_ALIGN_SOURCE) {
            from_at += v9x_aligned[number].offset;
            from_pitch = v9x_aligned[number].pitch;
            from_x = v9x_aligned[number].x;
        } else {
            to_at += v9x_aligned[number].offset;
            to_pitch = v9x_aligned[number].pitch;
            to_x = v9x_aligned[number].x;
        }
        area.x = to_x;
        if (v9x_aligned[number].role == V9X_ALIGN_FILL) {
            words = v9x_gf108_push_2d_fill(push, &plain, &area, colour);
            at = 0ul;
        } else {
            words = v9x_gf108_push_2d_copy(push, &plain, from_x, 1ul, &plain,
                                           &area);
            at = V9X_WORD_COPY_DEST;
            push[V9X_WORD_SOURCE_PITCH] = from_pitch;
            push[V9X_WORD_SOURCE_WIDTH] = v9x_aligned[number].width;
            push[V9X_WORD_SOURCE_ADDRESS] = plain.address + from_at;
        }
        push[at + V9X_WORD_DEST_PITCH] = to_pitch;
        push[at + V9X_WORD_DEST_WIDTH] = v9x_aligned[number].width;
        push[at + V9X_WORD_DEST_ADDRESS] = plain.address + to_at;
        ++v9x_payload;
        words += v9x_gf108_push_idle_release(push + words, V9X_WINDOW_VRAM +
                                             V9X_GF108_SEMAPHORE,
                                             v9x_payload);
        v9x_begin();
        v9x_vram_data(V9X_SURFACE_A, v9x_expect_a, V9X_SURFACE_WORDS);
        wait = v9x_kick(push, words, v9x_payload);
        if (!v9x_run("align")) {
            v9x_fail("ALIGN-REFUSED", 16u);
        }
        late = v9x_value(wait) == V9X_OP_TIMEOUT ? 1ul : 0ul;
        /* An error stops the engine until it is acknowledged, as nouveau's
         * interrupt handler does (gf100_gr_intr). */
        v9x_begin();
        trap[0] = v9x_read(0x400100ul);
        trap[1] = v9x_read(0x400108ul);
        trap[2] = v9x_read(0x400110ul);
        trap[3] = v9x_read(0x400704ul);
        v9x_write(0x400108ul, 0xfffffffful);
        v9x_write(0x400100ul, 0xfffffffful);
        v9x_write(0x400500ul, 0x00010001ul);
        wait = v9x_op(V9X_OP_WAIT_VRAM, V9X_GF108_SEMAPHORE, v9x_payload,
                      V9X_SEMAPHORE_WAIT);
        if (!v9x_run("align")) {
            v9x_fail("ALIGN-REFUSED", 16u);
        }
        for (x = 0ul; x < 4ul; ++x) {
            trap[x] = v9x_value(trap[x]);
        }
        /* Each later method that depends on the refused one stops it again. */
        stops = 1ul;
        while (v9x_value(wait) == V9X_OP_TIMEOUT && stops < 16ul) {
            v9x_begin();
            v9x_write(0x400108ul, 0xfffffffful);
            v9x_write(0x400100ul, 0xfffffffful);
            v9x_write(0x400500ul, 0x00010001ul);
            wait = v9x_op(V9X_OP_WAIT_VRAM, V9X_GF108_SEMAPHORE, v9x_payload,
                          V9X_SEMAPHORE_WAIT / 10ul);
            if (!v9x_run("align")) {
                v9x_fail("ALIGN-REFUSED", 16u);
            }
            ++stops;
        }
        if (late != 0ul || (trap[0] | trap[1]) != 0ul) {
            v9x_key("AlignIntr", v9x_aligned[number].name,
                    trap[0]);
            v9x_key("AlignTrap", v9x_aligned[number].name,
                    trap[1]);
            v9x_key("AlignCode", v9x_aligned[number].name,
                    trap[2]);
            v9x_number("AlignStops", v9x_aligned[number].name, stops);
            v9x_key("AlignMethod", v9x_aligned[number].name,
                    trap[3]);
        }
        if (v9x_value(wait) == V9X_OP_TIMEOUT) {
            v9x_text("Align", "TimedOut", v9x_aligned[number].name);
            v9x_fail("ALIGN-TIMEOUT", 16u);
        }
        for (y = 1ul; y <= V9X_ALIGN_HEIGHT; ++y) {
            for (x = 0ul; x < V9X_ALIGN_WIDTH; ++x) {
                v9x_expect_a[(to_at + y * to_pitch) / 4ul + to_x + x] =
                    v9x_aligned[number].role == V9X_ALIGN_FILL ? colour :
                    v9x_expect_a[(from_at + y * from_pitch) / 4ul + from_x +
                                 x];
            }
        }
        v9x_compare("Align", v9x_aligned[number].name, V9X_SURFACE_A,
                    v9x_expect_a);
    }
    v9x_text("Align", "Result", "DONE");
}

/* Rectangles in passes, as the driver draws them on a screen whose row is no
 * whole number of 128s (v9x_gf108_2d_passes), each compared over the whole 64
 * KiB: every pitch filled and copied at three pixel sizes, from odd places. */
static void v9x_stage_passes(void)
{
    static const DWORD pitches[] = { 800ul, 1600ul, 320ul, 1000ul };
    v9x_u32 push[V9X_PUSH_WORDS];
    struct v9x_gf108_blt blt;
    DWORD number;
    DWORD size;
    DWORD copy;
    DWORD passes;
    DWORD pass;
    DWORD words;
    DWORD wait = 0ul;
    DWORD from;
    DWORD to;
    DWORD row;
    DWORD at;
    DWORD bad = 0ul;
    char key[24];

    for (number = 0ul; number < 24ul; ++number) {
        copy = number & 1ul;
        size = 1ul << ((number >> 1) % 3ul);
        for (at = 0ul; at < V9X_SURFACE_WORDS; ++at) {
            v9x_expect_a[at] = v9x_random();
        }
        blt.dest_pitch = pitches[number / 6ul];
        blt.source_pitch = blt.dest_pitch;
        /* Odd starts, and at last a whole row from a boundary's middle. */
        from = 3ul * size;
        to = 0x8000ul + 5ul * size;
        blt.width = blt.dest_pitch / size - 7ul;
        blt.height = 0x7000ul / blt.dest_pitch - 1ul;
        if (blt.height > 21ul) {
            blt.height = 21ul;
        }
        if ((number / 2ul) % 3ul == 2ul) {
            from = 0ul;
            to = 0x8000ul + 64ul;
            blt.width = blt.dest_pitch / size;
        }
        blt.source = V9X_WINDOW_VRAM + V9X_SURFACE_A + from;
        blt.dest = V9X_WINDOW_VRAM + V9X_SURFACE_A + to;
        blt.bytes_per_pixel = size;
        blt.colour = v9x_random();
        for (row = 0ul; row < blt.height; ++row) {
            for (at = 0ul; at < blt.width * size; ++at) {
                ((BYTE *)v9x_expect_b)[at] = copy != 0ul ?
                    ((BYTE *)v9x_expect_a)[from + row * blt.source_pitch +
                                           at] :
                    (BYTE)(blt.colour >> ((at % size) * 8ul));
            }
            if (row == 0ul) {
                v9x_begin();
                v9x_vram_data(V9X_SURFACE_A, v9x_expect_a,
                              V9X_SURFACE_WORDS);
            }
            for (at = 0ul; at < blt.width * size; ++at) {
                ((BYTE *)v9x_expect_a)[to + row * blt.dest_pitch + at] =
                    ((BYTE *)v9x_expect_b)[at];
            }
        }
        passes = v9x_gf108_2d_passes(&blt, (v9x_u16)copy);
        if (passes == 0ul) {
            v9x_fail("PASSES-REFUSED", 17u);
        }
        for (pass = 0ul; pass < passes; ++pass) {
            words = v9x_gf108_push_2d_pass(push, &blt, (v9x_u16)copy, passes,
                                           pass);
            ++v9x_payload;
            words += v9x_gf108_push_idle_release(push + words,
                                                 V9X_WINDOW_VRAM +
                                                 V9X_GF108_SEMAPHORE,
                                                 v9x_payload);
            wait = v9x_kick(push, words, v9x_payload);
        }
        if (!v9x_run("passes")) {
            v9x_fail("PASSES-REFUSED", 17u);
        }
        lstrcpyA(key, copy != 0ul ? "Copy" : "Fill");
        v9x_decimal(key + 4, blt.dest_pitch);
        lstrcatA(key, size == 1ul ? "x8x" : size == 2ul ? "x16x" : "x32x");
        v9x_decimal(key + lstrlenA(key), passes);
        if (v9x_value(wait) == V9X_OP_TIMEOUT) {
            v9x_text("Passes", "TimedOut", key);
            v9x_fail("PASSES-TIMEOUT", 17u);
        }
        bad += v9x_compare("Passes", key, V9X_SURFACE_A, v9x_expect_a);
    }
    v9x_number("Passes", "BadWords", bad);
    if (bad != 0ul) {
        v9x_fail("PASSES-FAILED", 17u);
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
    v9x_u32 push[V9X_PUSH_WORDS];
    struct v9x_gf108_blt blt;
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
                    v9x_fill_words(push, &blt, V9X_WINDOW_VRAM +
                                   V9X_GF108_SEMAPHORE, v9x_payload) :
                    v9x_copy_words(push, &blt, V9X_WINDOW_VRAM +
                                   V9X_GF108_SEMAPHORE, v9x_payload);
                waits[index] = v9x_kick(push, words, v9x_payload);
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
    v9x_u32 push[V9X_PUSH_WORDS];
    struct v9x_gf108_blt blt;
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
                words = v9x_fill_words(push, &blt, V9X_WINDOW_VRAM +
                                       V9X_GF108_SEMAPHORE,
                                       v9x_payload);
                v9x_expect_fill(v9x_expect_a, offset, 64ul, 16ul,
                                blt.colour, 4ul);
            } else {
                blt.source = V9X_WINDOW_VRAM + V9X_SURFACE_A + offset;
                blt.dest = V9X_WINDOW_VRAM + V9X_SURFACE_B + offset;
                words = v9x_copy_words(push, &blt, V9X_WINDOW_VRAM +
                                       V9X_GF108_SEMAPHORE,
                                       v9x_payload);
                v9x_expect_copy(v9x_expect_b, offset, v9x_expect_a, offset,
                                64ul, 16ul);
            }
            waits[index] = v9x_kick(push, words, v9x_payload);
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

static void v9x_stop_after(const char *switch_text, const char *result)
{
    if (v9x_switch_given(switch_text)) {
        v9x_stop_or_fail("Stop");
        v9x_end(result, 0u);
    }
}

/* Phase 4, twice from nothing, the second time without speed and soak. */
static void v9x_two_d_run(void)
{
    v9x_stage_units("Units");
    v9x_stop_after("/stop:units", "STOPPED-AFTER-UNITS");
    v9x_stage_fecs("Fecs");
    v9x_stop_after("/stop:fecs", "STOPPED-AFTER-FECS");
    v9x_stage_fifo("Fifo");
    v9x_channel_build("Channel");
    v9x_stage_state("State");
    v9x_stop_after("/stop:state", "STOPPED-AFTER-STATE");
    v9x_channel_start("Channel");
    v9x_stage_host("Host");
    v9x_stop_after("/stop:host", "STOPPED-AFTER-HOST");
    v9x_stage_blits("Blits");
    v9x_stop_after("/stop:blits", "STOPPED-AFTER-BLITS");
    v9x_stage_passes();
    v9x_stop_after("/stop:passes", "STOPPED-AFTER-PASSES");
    if (v9x_switch_given("/align")) {
        v9x_stage_align();
        v9x_stop_after("/align", "STOPPED-AFTER-ALIGN");
    }
    v9x_stage_speed();
    v9x_stop_after("/stop:speed", "STOPPED-AFTER-SPEED");
    v9x_stage_soak();
    v9x_stop_or_fail("Stop");

    v9x_stage_units("Units2");
    v9x_stage_fecs("Fecs2");
    v9x_stage_fifo("Fifo2");
    v9x_channel_build("Channel2");
    v9x_stage_state("State2");
    v9x_channel_start("Channel2");
    v9x_stage_host("Host2");
    v9x_stage_blits("Blits2");
    v9x_stop_or_fail("Stop2");
    v9x_end("COMPLETE", 0u);
}

static void *v9x_buffer(DWORD bytes)
{
    void *at = VirtualAlloc(0, bytes, MEM_COMMIT, PAGE_READWRITE);

    if (at == 0) {
        v9x_text("Report", "Result", "NO-MEMORY");
        ExitProcess(9u);
    }
    return at;
}

static void v9x_open(void)
{
    DWORD bus;
    DWORD slot;
    DWORD address;

    for (bus = 0ul; bus < 16ul && v9x_config == 0ul; ++bus) {
        for (slot = 0ul; slot < 32ul; ++slot) {
            address = 0x80000000ul | (bus << 16) | (slot << 11);
            if (v9x_config_read(address, 0ul) == V9X_GF108_ID) {
                v9x_config = address;
                break;
            }
        }
    }
    if (v9x_config == 0ul) {
        v9x_end("NO-GF108", 1u);
    }
    v9x_key("Report", "Config", v9x_config);
    v9x_device = CreateFileA(V9X_GFCH_VXD, 0, 0, 0, CREATE_NEW,
                             FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (v9x_device == INVALID_HANDLE_VALUE) {
        v9x_key("Report", "LoadError", GetLastError());
        v9x_end("VXD-LOAD-FAILED", 2u);
    }
}

void __stdcall V9xGf108ChannelEntry(void)
{
    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_GFCH_PATH);
    DeleteFileA(V9X_GFCH_LOG);
    v9x_text("Report", "Tool", "V9XGFCH");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_request_at = (struct v9x_gfch_request *)
        v9x_buffer(sizeof(struct v9x_gfch_request));
    v9x_result_at = (struct v9x_gfch_result *)
        v9x_buffer(sizeof(struct v9x_gfch_result));
    v9x_region = (v9x_u32 *)v9x_buffer(V9X_GF108_STRUCT_BYTES);
    v9x_expect_a = (v9x_u32 *)v9x_buffer(V9X_SURFACE_WORDS * 4ul);
    v9x_expect_b = (v9x_u32 *)v9x_buffer(V9X_SURFACE_WORDS * 4ul);
    v9x_held = (BYTE *)v9x_buffer(V9X_SURFACE_WORDS * 4ul);
    v9x_selftest = v9x_switch_given("/selftest") ? 1ul : 0ul;
    if (v9x_switch_given("/break:colour")) {
        v9x_model_wrong = V9X_MODEL_COLOUR;
    } else if (v9x_switch_given("/break:doorbell")) {
        v9x_model_wrong = V9X_MODEL_DOORBELL;
    } else if (v9x_switch_given("/break:writes")) {
        v9x_model_wrong = V9X_MODEL_WRITES;
    } else if (v9x_switch_given("/break:stray")) {
        v9x_model_wrong = V9X_MODEL_STRAY;
    } else if (v9x_switch_given("/break:fecs")) {
        v9x_model_wrong = V9X_MODEL_FECS;
    } else if (v9x_switch_given("/break:state")) {
        v9x_model_wrong = V9X_MODEL_STATE;
    }
    v9x_free_start = v9x_switch_given("/freestart") ? 1ul : 0ul;
    v9x_number("Report", "FreeStart", v9x_free_start);
    /* nouveau's start word, which leaves a channel to graphics. */
    v9x_two_d = v9x_switch_given("/2d") ? 1ul : 0ul;
    v9x_others = v9x_switch_hex("/units:", V9X_GF108_PMC_FFB);
    if (v9x_two_d != 0ul || v9x_switch_given("/engine:none")) {
        v9x_start_word = V9X_GF108_CHAN_START_NONE;
    }
    v9x_bar_graph = v9x_switch_given("/bar0") ? 1ul : 0ul;
    v9x_freeze_graph = v9x_switch_given("/freeze0") ? 1ul : 0ul;
    v9x_graph_on = v9x_switch_given("/graph") ? 1ul : 0ul;
    v9x_key("Report", "StartWord", v9x_start_word);
    v9x_number("Report", "TwoD", v9x_two_d);
    v9x_number("Report", "BarGraph", v9x_bar_graph);
    v9x_number("Report", "FreezeGraph", v9x_freeze_graph);
    v9x_number("Report", "GraphOn", v9x_graph_on);
    v9x_table_late = v9x_switch_given("/latetable") ? 1ul : 0ul;
    v9x_text("Report", "Card", v9x_selftest != 0ul ? "model" : "GF108");
    if (v9x_selftest == 0ul) {
        v9x_open();
    }

    v9x_stage_pre();
    if (v9x_switch_given("/stop:pre")) {
        v9x_end("STOPPED-AFTER-PRE", 0u);
    }
    v9x_stage_window();
    if (v9x_switch_given("/stop:window")) {
        v9x_end("STOPPED-AFTER-WINDOW", 0u);
    }
    if (v9x_switch_given("/map")) {
        v9x_stage_map();
        v9x_end("MAP-DONE", 0u);
    }
    if (v9x_two_d != 0ul) {
        v9x_two_d_run();
    }
    if (v9x_table_late == 0ul) {
        v9x_table_start("Table");
    }
    v9x_stage_engine("Engine");
    if (v9x_switch_given("/stop:engine")) {
        v9x_stop_or_fail("Stop");
        v9x_end("STOPPED-AFTER-ENGINE", 0u);
    }
    v9x_stage_fifo("Fifo");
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
    v9x_table_start("Table2");
    v9x_stage_engine("Engine2");
    v9x_stage_fifo("Fifo2");
    v9x_stage_channel("Channel2");
    v9x_stage_host("Host2");
    v9x_stage_blits("Blits2");
    v9x_stop_or_fail("Stop2");
    v9x_end("COMPLETE", 0u);
}
