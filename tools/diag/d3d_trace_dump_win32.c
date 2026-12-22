/*
 * Velocity9x HAL trace dump (Hellbender plan H1).
 *
 * Reads the bounded callback trace out of the driver's shared block with
 * the project-private V9X_DDGETTRACE DCICOMMAND escape and writes it to
 * C:\V9XDIAG\V9XSNAP.INI. The HAL reserves C:\V9XDIAG\V9XTRACE.INI for
 * automatic fault and
 * engine-timeout captures, so a manual snapshot cannot erase crash evidence. It
 * reports the last completed HAL callbacks, per-callback counts, and engine
 * timeout counters. The tool follows the diagnostic-suite rule of runtime-
 * free static imports (KERNEL32/USER32/GDI32 only).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"
#include "velocity9x/win9x_ddraw_abi.h"
#include "velocity9x/intel_gma.h"
#include "velocity9x/trace_fold.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif
/* After the fallback above, so build.h keeps this tool's: for
 * V9X_VERSION_STRING. */
#include "velocity9x/build.h"

#define V9X_SECTION      "Velocity9xTrace"

/*
 * Where this snapshot goes, which is NOT always the same file.
 *
 * The counters in the shared block are cumulative from the boot: nothing
 * resets them per application, and DriverInit resets only the flip and
 * completion state. So a trace taken after one game and then another after
 * a second game describe the two games ADDED TOGETHER, and the second used
 * to overwrite the first - the section is cleared before writing - which
 * left no way to attribute anything to either.
 *
 * Rolling over fixes both at once. Each run takes the first free name, so
 * the traces survive side by side and the second game's own numbers are
 * the difference between them. Monotonic counters subtract; the "last",
 * "min" and "max" fields do not, and describe whichever run wrote them.
 *
 * Eight is the limit and the last one is reused after that, because a
 * machine reached by carrying a USB stick should not silently stop
 * recording, and because eight runs is more than one sitting.
 */
#define V9X_RESULT_MAX_FILES 8u
static char v9x_result_path[] = V9X_DIAG_SNAP_INI;
/* Set when every name was taken and the last is being written over: the
 * file then says so itself (SnapshotReused). */
static int v9x_result_reused = 0;
/* The digit sits where the final P of V9XSNAP does: V9XSNAP.INI becomes
 * V9XSNA1.INI and so on, which stays inside 8.3. */
#define V9X_RESULT_DIGIT (sizeof(v9x_result_path) - 6u)

static const char *v9x_result_file(void)
{
    static int chosen = 0;
    unsigned int index;

    if (chosen) {
        return v9x_result_path;
    }
    chosen = 1;
    for (index = 0u; index < V9X_RESULT_MAX_FILES; ++index) {
        if (index == 0u) {
            v9x_result_path[V9X_RESULT_DIGIT] = 'P';
        } else {
            v9x_result_path[V9X_RESULT_DIGIT] = (char)('0' + index);
        }
        if (GetFileAttributesA(v9x_result_path) == 0xFFFFFFFFul) {
            return v9x_result_path;
        }
    }
    /*
     * All taken: reuse the last rather than stop recording - emptied first.
     * Written over through the profile API, it was not: on TOMMOHP every
     * run after the eighth file stopped inside the first
     * WritePrivateProfileString on V9XSNA7.INI (1,400 lines; the stage file
     * said "start" and nothing after), and the cached writes of a process
     * that never ends never reach the disk, so the file kept its old
     * DumpTime and looked like a fresh snapshot. A run onto an empty file is
     * the case that has always worked.
     */
    v9x_result_reused = 1;
    v9x_result_path[V9X_RESULT_DIGIT] =
        (char)('0' + (V9X_RESULT_MAX_FILES - 1u));
    {
        HANDLE file = CreateFileA(v9x_result_path, GENERIC_WRITE, 0, 0,
                                  CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);

        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
        }
    }
    return v9x_result_path;
}

#define V9X_RESULT_PATH  v9x_result_file()

/*
 * V9XSNAL.TXT: the name of the file this run writes, on one line. The
 * rollover above means a reader cannot know which of eight names the run
 * took; on the Ironlake (0.32.0 checks) that took eight stat calls over
 * the relay to find. Written before the snapshot, so a run that dies
 * part-way still points at its own partial file.
 */
static void v9x_write_latest(void)
{
    const char *path = V9X_RESULT_PATH;
    HANDLE file = CreateFileA(V9X_DIAG_SNAP_LATEST, GENERIC_WRITE, 0, 0,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    DWORD written = 0ul;

    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    WriteFile(file, path, (DWORD)lstrlenA(path), &written, 0);
    WriteFile(file, "\r\n", 2ul, &written, 0);
    CloseHandle(file);
}

static void v9x_uint_text(char *text, DWORD value)
{
    char reverse[12];
    int count = 0;
    int index;

    do {
        reverse[count++] = (char)('0' + (value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    for (index = 0; index < count; ++index) {
        text[index] = reverse[count - index - 1];
    }
    text[count] = '\0';
}

static void v9x_hex_text(char *text, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    int index;

    text[0] = '0';
    text[1] = 'x';
    for (index = 0; index < 8; ++index) {
        text[2 + index] = digits[(value >> ((7 - index) * 4)) & 0xful];
    }
    text[10] = '\0';
}

static void v9x_write_text(const char *key, const char *value)
{
    WritePrivateProfileStringA(V9X_SECTION, key, value, V9X_RESULT_PATH);
}

static void v9x_write_uint(const char *key, DWORD value)
{
    char text[12];

    v9x_uint_text(text, value);
    v9x_write_text(key, text);
}

static void v9x_write_hex(const char *key, DWORD value)
{
    char text[11];

    v9x_hex_text(text, value);
    v9x_write_text(key, text);
}

/*
 * "Census<nn><field>" for the command-word table, assembled rather than
 * listed: five fields times up to thirty-two rows is too many names to spell
 * out, and this tool links no runtime string routines.
 */
static void v9x_census_name(char *out, DWORD index, const char *field)
{
    DWORD at = 0ul;
    const char *prefix = "Census";

    while (*prefix != 0) {
        out[at++] = *prefix++;
    }
    out[at++] = (char)('0' + (index / 10ul));
    out[at++] = (char)('0' + (index % 10ul));
    while (*field != 0) {
        out[at++] = *field++;
    }
    out[at] = 0;
}

/* A text field of the shared block, cut at its own size: the 16-bit side
 * copies the bytes, and a terminator is not something to trust across it. */
static void v9x_write_bounded(const char *key, const char *value,
                              DWORD capacity)
{
    char text[V9X_WATCH_TEXT_BYTES + 1];
    DWORD index;

    for (index = 0ul; index < capacity && index < V9X_WATCH_TEXT_BYTES &&
                      value[index] != '\0'; ++index) {
        text[index] = value[index];
    }
    text[index] = '\0';
    v9x_write_text(key, text);
}

/* "Watch<n><field>", assembled as v9x_census_name does. */
static void v9x_watch_name(char *out, DWORD index, const char *field)
{
    DWORD at = 0ul;
    const char *prefix = "Watch";

    while (*prefix != 0) {
        out[at++] = *prefix++;
    }
    out[at++] = (char)('0' + index);
    while (*field != 0) {
        out[at++] = *field++;
    }
    out[at] = 0;
}

/*
 * How each program using the HAL ended (V9X_WATCH, ddhal_watch.c): the
 * last four processes it attached to, then the latest exit, message box,
 * filter replacement and fault. Caller and module together give an offset
 * into the program to disassemble.
 */
static void v9x_write_watch(const V9X_WATCH *watch)
{
    char key[32];
    DWORD index;

    for (index = 0ul; index < V9X_WATCH_PROCESS_SLOTS; ++index) {
        const V9X_WATCH_PROCESS *process = &watch->processes[index];

        if (process->pid == 0ul) {
            continue;
        }
        v9x_watch_name(key, index, "Name");
        v9x_write_bounded(key, process->name, V9X_WATCH_NAME_BYTES);
        v9x_watch_name(key, index, "Pid");
        v9x_write_hex(key, process->pid);
        v9x_watch_name(key, index, "Image");
        v9x_write_hex(key, process->image);
        v9x_watch_name(key, index, "Hooks");
        v9x_write_hex(key, process->hooks);
        v9x_watch_name(key, index, "AttachTick");
        v9x_write_uint(key, process->attach_tick);
        v9x_watch_name(key, index, "Ended");
        v9x_write_uint(key, process->ended);
        v9x_watch_name(key, index, "EndedTick");
        v9x_write_uint(key, process->ended_tick);
        v9x_watch_name(key, index, "MemoryLoad");
        v9x_write_uint(key, process->memory_load);
        v9x_watch_name(key, index, "TotalPhys");
        v9x_write_uint(key, process->total_phys);
        v9x_watch_name(key, index, "AvailPhys");
        v9x_write_uint(key, process->avail_phys);
        v9x_watch_name(key, index, "TotalPageFile");
        v9x_write_uint(key, process->total_page_file);
        v9x_watch_name(key, index, "AvailPageFile");
        v9x_write_uint(key, process->avail_page_file);
        v9x_watch_name(key, index, "TotalVirtual");
        v9x_write_uint(key, process->total_virtual);
        v9x_watch_name(key, index, "AvailVirtual");
        v9x_write_uint(key, process->avail_virtual);
    }
    v9x_write_uint("WatchExitVia", watch->exit_via);
    v9x_write_hex("WatchExitPid", watch->exit_pid);
    v9x_write_hex("WatchExitCode", watch->exit_code);
    v9x_write_hex("WatchExitCaller", watch->exit_caller);
    v9x_write_hex("WatchExitCallerModule", watch->exit_caller_module);
    v9x_write_uint("WatchExitTick", watch->exit_tick);
    v9x_write_uint("WatchMessageCount", watch->message_count);
    v9x_write_hex("WatchMessagePid", watch->message_pid);
    v9x_write_hex("WatchMessageType", watch->message_type);
    v9x_write_hex("WatchMessageCaller", watch->message_caller);
    v9x_write_hex("WatchMessageCallerModule", watch->message_caller_module);
    v9x_write_uint("WatchMessageTick", watch->message_tick);
    v9x_write_bounded("WatchMessageCaption", watch->message_caption,
                      V9X_WATCH_CAPTION_BYTES);
    v9x_write_bounded("WatchMessageText", watch->message_text,
                      V9X_WATCH_TEXT_BYTES);
    v9x_write_uint("WatchFilterCount", watch->filter_count);
    v9x_write_hex("WatchFilterPid", watch->filter_pid);
    v9x_write_hex("WatchFilterLast", watch->filter_last);
    v9x_write_hex("WatchFilterCaller", watch->filter_caller);
    v9x_write_hex("WatchFaultPid", watch->fault_pid);
    v9x_write_hex("WatchFaultCode", watch->fault_code);
    v9x_write_hex("WatchFaultAddress", watch->fault_address);
    v9x_write_hex("WatchFaultModule", watch->fault_module);
    v9x_write_uint("WatchFaultTick", watch->fault_tick);
}

/*
 * Whether a pipe is running and an enabled plane is routed to it: the pipe
 * the picture is on, by the rule the HAL flips by (i9xx_scanout.c). Running
 * alone is not enough. The desktop 915GV of GitHub issue 56 leaves pipe B on
 * with no plane, and this tool sampled that one instead of the monitor's.
 */
static int v9x_i9xx_pipe_shown(DWORD base, DWORD pipe)
{
    DWORD conf = pipe == 0ul ? V9X_I9XX_REG_PIPEA_CONF
                             : V9X_I9XX_REG_PIPEB_CONF;
    DWORD plane_a = *(volatile DWORD *)(base + V9X_I9XX_REG_DSPA_CNTR);
    DWORD plane_b = *(volatile DWORD *)(base + V9X_I9XX_REG_DSPB_CNTR);

    if ((*(volatile DWORD *)(base + conf) & V9X_I9XX_PIPECONF_ENABLE) ==
        0ul) {
        return 0;
    }
    return ((plane_a & V9X_I9XX_DSPCNTR_ENABLE) != 0ul &&
            ((plane_a & V9X_I9XX_DSPCNTR_PIPE_MASK) >> 24) == pipe) ||
           ((plane_b & V9X_I9XX_DSPCNTR_ENABLE) != 0ul &&
            ((plane_b & V9X_I9XX_DSPCNTR_PIPE_MASK) >> 24) == pipe);
}

/*
 * The Gen3 display layout as it stands NOW, read by this tool straight from
 * the BAR0 window the mini-VDD mapped.
 *
 * Why here and not in the driver: every other capture of these registers is
 * taken at a moment that disturbs them. INTELMM.TXT is written at enable and
 * mode switch - and a mode switch is what repairs the netbook's DOS-VM
 * scanout corruption (docs\issues\2026-09-12-netbook-dos-box-return-
 * hardlock.md) - and the HAL's ScanReg set is sampled only at a flip, inside
 * a DirectDraw session. Neither can say what the display is doing while the
 * panel is wrong. This can, because running it changes nothing: it is a
 * Win32 process, it starts no DOS VM, and it only reads.
 *
 * The window is a system-arena linear address, global to every process on
 * Windows 9x; the HAL reads the same registers through it from ring 3 in
 * DirectDraw's process. IsBadReadPtr is checked anyway, so a descriptor this
 * tool misreads costs a LiveRegError key rather than the process.
 *
 * The list is the HAL's own (i9xx_scanout.c, review H4), so a live capture
 * and a flip-time capture compare register for register. Its last two
 * slots are the display line and frame counter of a pipe that is ON and
 * shown (v9x_i9xx_pipe_shown), and are left out when neither is: reading
 * them on a disabled pipe hard-locks the 945. This tool read pipe B's
 * unconditionally and locked GitHub issue 6's board, whose only live pipe is
 * A, the first time its "Send report..." ran after a game
 * (docs\decisions\2026-10-15-a-disabled-pipes-counters-hang-the-945.md).
 */
static void v9x_write_live_display(const V9X_DD_ENGINE *engine)
{
    static const DWORD regs[V9X_I9XX_SCAN_REG_COUNT] = {
        V9X_I9XX_REG_PIPEA_CONF, V9X_I9XX_REG_PIPEA_HTOTAL,
        V9X_I9XX_REG_PIPEA_VTOTAL, V9X_I9XX_REG_PIPEA_SRC,
        V9X_I9XX_REG_DSPA_CNTR, V9X_I9XX_REG_DSPA_ADDR,
        V9X_I9XX_REG_DSPA_STRIDE, V9X_I9XX_REG_DSPA_POS,
        V9X_I9XX_REG_DSPA_SIZE,
        V9X_I9XX_REG_PIPEB_CONF, V9X_I9XX_REG_PIPEB_HTOTAL,
        V9X_I9XX_REG_PIPEB_VTOTAL, V9X_I9XX_REG_PIPEB_SRC,
        V9X_I9XX_REG_DSPB_CNTR, V9X_I9XX_REG_DSPB_ADDR,
        V9X_I9XX_REG_DSPB_STRIDE, V9X_I9XX_REG_DSPB_POS,
        V9X_I9XX_REG_DSPB_SIZE,
        V9X_I9XX_REG_PFIT_CONTROL, V9X_I9XX_REG_PFIT_PGM_RATIOS,
        V9X_I9XX_REG_LVDS, V9X_I9XX_REG_VGACNTRL,
        /* Replaced below by the live pipe's pair, or not read at all. */
        V9X_I9XX_REG_PIPEB_DSL, V9X_I9XX_REG_PIPEB_FRAMEHIGH
    };
    DWORD offsets[V9X_I9XX_SCAN_REG_COUNT];
    DWORD count = V9X_I9XX_SCAN_REG_COUNT;
    DWORD index;
    char key[16];

    v9x_write_hex("LiveControlBase", engine->control_linear_base);
    if (engine->engine_type != V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        v9x_write_text("LiveRegError", "not-gen3");
        return;
    }
    if (engine->control_linear_base == 0ul) {
        v9x_write_text("LiveRegError", "no-control-window");
        return;
    }
    /* Ironlake: the list names Gen3 fitter, LVDS and VGACNTRL offsets that
     * are not this part's registers (engine_abi.h, I9XX_GEN5). Nothing is
     * read rather than half a list. */
    if ((engine->engine_caps & V9X_DD_ENGINE_CAP_I9XX_GEN5) != 0ul) {
        v9x_write_text("LiveRegError", "gen5-layout");
        return;
    }
    if (IsBadReadPtr((const void *)(engine->control_linear_base +
                                    V9X_I9XX_REG_VGACNTRL),
                     sizeof(DWORD))) {
        v9x_write_text("LiveRegError", "window-unreadable");
        return;
    }

    for (index = 0ul; index < V9X_I9XX_SCAN_REG_COUNT; ++index) {
        offsets[index] = regs[index];
    }
    /* Pipe B first, as the netbook's panel is: the pipe a captured value
     * has always come from when it is the one shown. */
    if (v9x_i9xx_pipe_shown(engine->control_linear_base, 1ul)) {
        v9x_write_text("LiveCounterPipe", "B");
    } else if (v9x_i9xx_pipe_shown(engine->control_linear_base, 0ul)) {
        offsets[V9X_I9XX_SCAN_REG_COUNT - 2ul] = V9X_I9XX_REG_PIPEA_DSL;
        offsets[V9X_I9XX_SCAN_REG_COUNT - 1ul] = V9X_I9XX_REG_PIPEA_FRAMEHIGH;
        v9x_write_text("LiveCounterPipe", "A");
    } else {
        count = V9X_I9XX_SCAN_REG_COUNT - 2ul;
        v9x_write_text("LiveCounterPipe", "none");
    }

    for (index = 0ul; index < count; ++index) {
        key[0] = 'L'; key[1] = 'i'; key[2] = 'v'; key[3] = 'e';
        key[4] = 'R'; key[5] = 'e'; key[6] = 'g';
        key[7] = (char)('0' + index / 10ul);
        key[8] = (char)('0' + index % 10ul);
        key[9] = 'O'; key[10] = 'f'; key[11] = 'f'; key[12] = '\0';
        v9x_write_hex(key, offsets[index]);
        key[9] = 'V'; key[10] = 'a'; key[11] = 'l'; key[12] = '\0';
        v9x_write_hex(key, *(volatile DWORD *)(engine->control_linear_base +
                                               offsets[index]));
    }
}

/*
 * The Gen4/Gen5 engine's last commands, as the parser read them: the ring's
 * dwords, then the batch each MI_BATCH_BUFFER_START in it names, both read
 * through the aperture the HAL published. Memory reads only, no register.
 *
 * Batches are GTT offsets; the LFB is the aperture from GTT offset 0, so a
 * batch is at linear_base plus its address, and RingGtt (ring_linear_base
 * less linear_base) says whether that holds - it must equal the ring START
 * a register snapshot reads. Ironlake's ESR instruction error on the D3D path
 * (docs\decisions\2026-10-22-ironlake-direct3d.md) is why this exists.
 */
#define V9X_RING_DUMP_MAX_DWORDS  256ul
#define V9X_RING_DUMP_BATCHES     4ul
#define V9X_RING_DUMP_BATCH_DWORDS 160ul
#define V9X_RING_MI_BATCH_START   0x18800180ul
#define V9X_RING_MI_BATCH_END     0x05000000ul

static void v9x_write_dword_key(const char *prefix, DWORD index, DWORD value)
{
    char key[24];

    wsprintf(key, "%s%03lu", prefix, (unsigned long)index);
    v9x_write_hex(key, value);
}

static void v9x_write_ring_dump(const V9X_DD_ENGINE *engine,
                                DWORD fb_linear)
{
    const volatile DWORD *ring;
    DWORD ring_dwords;
    DWORD batches[V9X_RING_DUMP_BATCHES];
    DWORD batch_count = 0ul;
    DWORD index;
    DWORD known;
    char prefix[8];

    if ((engine->engine_caps & V9X_DD_ENGINE_CAPS_I9XX_G4_3D) == 0ul ||
        engine->ring_linear_base == 0ul || engine->ring_bytes == 0ul ||
        fb_linear == 0ul) {
        return;
    }
    v9x_write_hex("RingGtt", engine->ring_linear_base - fb_linear);
    ring_dwords = engine->ring_bytes / 4ul;
    if (ring_dwords > V9X_RING_DUMP_MAX_DWORDS) {
        ring_dwords = V9X_RING_DUMP_MAX_DWORDS;
    }
    ring = (const volatile DWORD *)engine->ring_linear_base;
    if (IsBadReadPtr((const void *)ring, ring_dwords * 4ul)) {
        v9x_write_text("RingDumpError", "ring-unreadable");
        return;
    }
    for (index = 0ul; index < ring_dwords; ++index) {
        v9x_write_dword_key("Ring", index, ring[index]);
        if (ring[index] == V9X_RING_MI_BATCH_START && index + 1ul < ring_dwords &&
            batch_count < V9X_RING_DUMP_BATCHES) {
            for (known = 0ul; known < batch_count; ++known) {
                if (batches[known] == ring[index + 1ul]) {
                    break;
                }
            }
            if (known == batch_count) {
                batches[batch_count++] = ring[index + 1ul];
            }
        }
    }

    for (known = 0ul; known < batch_count; ++known) {
        const volatile DWORD *batch;

        wsprintf(prefix, "B%lu_", (unsigned long)known);
        v9x_write_dword_key(prefix, 999ul, batches[known]);
        /* The reserve the ring and batches live in is above fb.vram_bytes,
         * which ends at the heap; the mapping is checked page by page
         * instead. */
        batch = (const volatile DWORD *)(fb_linear + batches[known]);
        if (IsBadReadPtr((const void *)batch,
                         V9X_RING_DUMP_BATCH_DWORDS * 4ul)) {
            continue;
        }
        for (index = 0ul; index < V9X_RING_DUMP_BATCH_DWORDS; ++index) {
            v9x_write_dword_key(prefix, index, batch[index]);
            if (batch[index] == V9X_RING_MI_BATCH_END) {
                break;
            }
        }
    }
}

/*
 * The mode-set state the video BIOS left: the live pipe's DPLL and its two
 * FP divisors, the panel power sequencer and backlight when the LVDS port is
 * on, and Pineview's DSPFW watermarks. Read-only, like the dump above.
 *
 * Only the live pipe's clock registers are read; the other pipe's, as with
 * its counters, are not touched (2026-10-15-a-disabled-pipes-counters-hang-
 * the-945.md). DSPFW1-3 are read only on a part whose descriptor says its
 * watermarks are there (I9XX_NO_FW_BLC, Pineview): on the 945 those offsets
 * are undocumented. These are the measured inputs a driver mode set would
 * need (docs\plans\intel-pineview-gma3150.md, Phase 4).
 */
static void v9x_write_display_clocks(const V9X_DD_ENGINE *engine)
{
    DWORD base = engine->control_linear_base;
    DWORD dpll;
    DWORD fp0;
    DWORD fp1;
    DWORD lvds;

    if (engine->engine_type != V9X_DD_ENGINE_TYPE_INTEL_GEN3 || base == 0ul ||
        IsBadReadPtr((const void *)(base + V9X_I9XX_REG_VGACNTRL),
                     sizeof(DWORD))) {
        return;
    }

    /* Pipe B first, as in the dump above. */
    if (v9x_i9xx_pipe_shown(base, 1ul)) {
        dpll = V9X_I9XX_REG_DPLL_B;
        fp0 = V9X_I9XX_REG_FPB0;
        fp1 = V9X_I9XX_REG_FPB1;
        v9x_write_text("ClockPipe", "B");
    } else if (v9x_i9xx_pipe_shown(base, 0ul)) {
        dpll = V9X_I9XX_REG_DPLL_A;
        fp0 = V9X_I9XX_REG_FPA0;
        fp1 = V9X_I9XX_REG_FPA1;
        v9x_write_text("ClockPipe", "A");
    } else {
        v9x_write_text("ClockPipe", "none");
        dpll = 0ul;
        fp0 = 0ul;
        fp1 = 0ul;
    }
    if (dpll != 0ul) {
        v9x_write_hex("ClockDpll", *(volatile DWORD *)(base + dpll));
        v9x_write_hex("ClockFp0", *(volatile DWORD *)(base + fp0));
        v9x_write_hex("ClockFp1", *(volatile DWORD *)(base + fp1));
    }

    lvds = *(volatile DWORD *)(base + V9X_I9XX_REG_LVDS);
    if ((lvds & V9X_I9XX_LVDS_PORT_EN) != 0ul) {
        v9x_write_hex("PanelPpStatus",
                      *(volatile DWORD *)(base + V9X_I9XX_REG_PP_STATUS));
        v9x_write_hex("PanelPpControl",
                      *(volatile DWORD *)(base + V9X_I9XX_REG_PP_CONTROL));
        v9x_write_hex("PanelPpOnDelays",
                      *(volatile DWORD *)(base + V9X_I9XX_REG_PP_ON_DELAYS));
        v9x_write_hex("PanelPpOffDelays",
                      *(volatile DWORD *)(base + V9X_I9XX_REG_PP_OFF_DELAYS));
        v9x_write_hex("PanelPpDivisor",
                      *(volatile DWORD *)(base + V9X_I9XX_REG_PP_DIVISOR));
        v9x_write_hex("PanelBlcPwmCtl",
                      *(volatile DWORD *)(base + V9X_I9XX_REG_BLC_PWM_CTL));
    }

    if ((engine->engine_caps & V9X_DD_ENGINE_CAP_I9XX_NO_FW_BLC) != 0ul) {
        v9x_write_hex("WmDspfw1",
                      *(volatile DWORD *)(base + V9X_I9XX_REG_DSPFW1));
        v9x_write_hex("WmDspfw2",
                      *(volatile DWORD *)(base + V9X_I9XX_REG_DSPFW2));
        v9x_write_hex("WmDspfw3",
                      *(volatile DWORD *)(base + V9X_I9XX_REG_DSPFW3));
    }
}

/*
 * "-vbios": the shadowed video BIOS, C0000h for as many 512-byte blocks as
 * its header's third byte says, to C:\V9XDIAG\V9XVBIOS.BIN. A Win32
 * process on Windows 98 reads the first megabyte of linear space, which is
 * the system VM's. Opt-in only: a report should not carry 64 KiB of ROM.
 * The image holds the mode tables and, on Intel parts, the VBT with the
 * panel's timing (docs\plans\intel-pineview-gma3150.md, Phase 4).
 */
#define V9X_VBIOS_LINEAR    0x000c0000ul
#define V9X_VBIOS_MAX_BYTES 0x00010000ul
#define V9X_VBIOS_BLOCK     512ul

static void v9x_write_vbios(void)
{
    const unsigned char *rom = (const unsigned char *)V9X_VBIOS_LINEAR;
    DWORD bytes;
    DWORD written = 0ul;
    HANDLE file;

    if (IsBadReadPtr(rom, V9X_VBIOS_MAX_BYTES)) {
        v9x_write_text("VbiosDump", "unreadable");
        return;
    }
    v9x_write_hex("VbiosSignature", (DWORD)rom[0] | ((DWORD)rom[1] << 8));
    if (rom[0] != 0x55u || rom[1] != 0xaau) {
        v9x_write_text("VbiosDump", "no-signature");
        return;
    }
    bytes = (DWORD)rom[2] * V9X_VBIOS_BLOCK;
    if (bytes == 0ul || bytes > V9X_VBIOS_MAX_BYTES) {
        bytes = V9X_VBIOS_MAX_BYTES;
    }
    v9x_write_hex("VbiosBytes", bytes);
    file = CreateFileA(V9X_DIAG_PATH("V9XVBIOS.BIN"), GENERIC_WRITE, 0, 0,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        v9x_write_text("VbiosDump", "file-failed");
        return;
    }
    if (!WriteFile(file, rom, bytes, &written, 0) || written != bytes) {
        CloseHandle(file);
        v9x_write_text("VbiosDump", "write-failed");
        return;
    }
    CloseHandle(file);
    v9x_write_text("VbiosDump", "written");
}

/*
 * "Present<nn><field>" for the present trace, assembled for the same reason
 * the census names are: four fields times thirty-two rows is too many names
 * to spell out in a tool that links no runtime string routines.
 */
static void v9x_present_name(char *out, DWORD index, const char *field)
{
    DWORD at = 0ul;
    const char *prefix = "Present";

    while (*prefix != 0) {
        out[at++] = *prefix++;
    }
    out[at++] = (char)('0' + (index / 10ul));
    out[at++] = (char)('0' + (index % 10ul));
    while (*field != 0) {
        out[at++] = *field++;
    }
    out[at] = 0;
}

/* "Wm<n><field>" for the per-mode watermark log, assembled like the census
 * and present names because this tool links no runtime string routines. */
static void v9x_wm_name(char *out, DWORD index, const char *field)
{
    DWORD at = 0ul;
    const char *prefix = "Wm";

    while (*prefix != 0) {
        out[at++] = *prefix++;
    }
    out[at++] = (char)('0' + (index % 10ul));
    while (*field != 0) {
        out[at++] = *field++;
    }
    out[at] = 0;
}

/* How many times a ring entry happened: the HAL counts a repeat on the entry
 * already there (trace_fold.h). Decoded from the header's encoding here
 * because this tool builds from one source file. */
static DWORD v9x_trace_times(WORD id)
{
    return (DWORD)((id >> V9X_TRACE_FOLD_COUNT_SHIFT) &
                   V9X_TRACE_FOLD_COUNT_MAX) + 1ul;
}

static const char *v9x_trace_name(WORD id)
{
    switch (id & V9X_TRACE_FOLD_ID_MASK) {
    case V9X_TRACE_DRIVERINIT:           return "DriverInit";
    case V9X_TRACE_DD16_CREATEOBJECT:    return "Dd16CreateObject";
    case V9X_TRACE_DD16_DESTROYDRIVER:   return "Dd16DestroyDriver";
    case V9X_TRACE_DD16_NEWCALLBACKFNS:  return "Dd16NewCallbackFns";
    case V9X_TRACE_DD16_GET32BITNAME:    return "Dd16Get32BitName";
    case V9X_TRACE_DD16_OPENGL_QUERY:    return "Dd16OpenGLQuery";
    case V9X_TRACE_DD16_OPENGL_GETINFO:  return "Dd16OpenGLGetInfo";
    case V9X_TRACE_FLIP:                 return "Flip";
    case V9X_TRACE_GETFLIPSTATUS:        return "GetFlipStatus";
    case V9X_TRACE_LOCK:                 return "Lock";
    case V9X_TRACE_UNLOCK:               return "Unlock";
    case V9X_TRACE_BLT:                  return "Blt";
    case V9X_TRACE_GETBLTSTATUS:         return "GetBltStatus";
    case V9X_TRACE_WAITFORVBLANK:        return "WaitForVerticalBlank";
    case V9X_TRACE_SETEXCLUSIVE:         return "SetExclusiveMode";
    case V9X_TRACE_FLIPTOGDI:            return "FlipToGDISurface";
    case V9X_TRACE_GETDRIVERINFO:        return "GetDriverInfo";
    case V9X_TRACE_CANCREATESURFACE:     return "CanCreateSurface";
    case V9X_TRACE_CREATESURFACE:        return "CreateSurface";
    case V9X_TRACE_DESTROYSURFACE:       return "DestroySurface";
    case V9X_TRACE_ADDATTACHEDSURFACE:   return "AddAttachedSurface";
    case V9X_TRACE_BLT_ENGINE:           return "BltEngine";
    case V9X_TRACE_D3D_CTXCREATE:        return "D3dContextCreate";
    case V9X_TRACE_D3D_CTXDESTROY:       return "D3dContextDestroy";
    case V9X_TRACE_D3D_CTXDESTROYALL:    return "D3dContextDestroyAll";
    case V9X_TRACE_D3D_RENDERSTATE:      return "D3dRenderState";
    case V9X_TRACE_D3D_RENDERPRIM:       return "D3dRenderPrimitive";
    case V9X_TRACE_D3D_EXECUTE:          return "D3dExecute";
    case V9X_TRACE_EXEBUF_CANCREATE:     return "ExeBufCanCreate";
    case V9X_TRACE_EXEBUF_CREATE:        return "ExeBufCreate";
    case V9X_TRACE_EXEBUF_DESTROY:       return "ExeBufDestroy";
    case V9X_TRACE_EXEBUF_LOCK:          return "ExeBufLock";
    case V9X_TRACE_EXEBUF_UNLOCK:        return "ExeBufUnlock";
    case V9X_TRACE_D3D_SETRENDERTARGET:  return "D3dSetRenderTarget";
    case V9X_TRACE_D3D_DRAWONEPRIM:      return "D3dDrawOnePrimitive";
    case V9X_TRACE_D3D_DRAWPRIMS:        return "D3dDrawPrimitives";
    case V9X_TRACE_D3D_DRAWONEINDEXED:   return "D3dDrawOneIndexed";
    case V9X_TRACE_D3D_TARGET_LAYOUT:    return "D3dTargetLayout";
    case V9X_TRACE_D3D_TEXTURECREATE:    return "D3dTextureCreate";
    case V9X_TRACE_D3D_TEXTUREDESTROY:   return "D3dTextureDestroy";
    case V9X_TRACE_D3D_TEXTURESWAP:      return "D3dTextureSwap";
    case V9X_TRACE_D3D_TEXTUREGETSURF:   return "D3dTextureGetSurf";
    case V9X_TRACE_D3D_PRIMREJECT:       return "D3dPrimitiveReject";
    case V9X_TRACE_D3D_RENDERLOOP:       return "D3dRenderLoop";
    default:                             return "Unknown";
    }
}

/*
 * The reject reason as a name as well as a number. The number is the durable
 * record; the name is so a result file can be read without the header open
 * beside it, which is how the last two of these runs were actually read.
 */
static const char *v9x_depth_reject_name(DWORD reason)
{
    switch (reason) {
    case V9X_D3D_ZREJECT_NONE:          return "none-offered";
    case V9X_D3D_ZREJECT_ACCEPTED:      return "accepted";
    case V9X_D3D_ZREJECT_NO_LCL:        return "no-lcl";
    case V9X_D3D_ZREJECT_NO_GBL:        return "no-gbl";
    case V9X_D3D_ZREJECT_NOT_ZBUFFER:   return "not-zbuffer";
    case V9X_D3D_ZREJECT_SYSTEM_MEMORY: return "system-memory";
    case V9X_D3D_ZREJECT_DIMENSIONS:    return "dimensions";
    case V9X_D3D_ZREJECT_UNALIGNED:     return "unaligned";
    case V9X_D3D_ZREJECT_OVERLAPS_FB:   return "overlaps-framebuffer";
    case V9X_D3D_ZREJECT_PITCH:         return "pitch";
    case V9X_D3D_ZREJECT_BOUNDS:        return "bounds";
    case V9X_D3D_ZREJECT_FORMAT:        return "format";
    default:                            return "unknown";
    }
}

static int v9x_append_text(char *buffer, int offset, const char *text)
{
    while (*text != '\0') {
        buffer[offset++] = *text++;
    }
    buffer[offset] = '\0';
    return offset;
}

/*
 * When this dump was taken, and how long the machine had been up.
 *
 * The rollover tells two runs of one boot apart; it does nothing across
 * boots, and a counter that RESETS is how intel95's two snapshots were
 * first read as one boot's before-and-after when they were two separate
 * ones. The tick count settles that - it only ever climbs within a boot, so
 * a lower one in a later file means a different boot, with no inference
 * required. The wall clock orders the files for a reader.
 */
static void v9x_write_dump_identity(void)
{
    SYSTEMTIME now;
    char text[32];

    GetLocalTime(&now);
    wsprintf(text, "%04u-%02u-%02u %02u:%02u:%02u",
             (unsigned)now.wYear, (unsigned)now.wMonth, (unsigned)now.wDay,
             (unsigned)now.wHour, (unsigned)now.wMinute,
             (unsigned)now.wSecond);
    v9x_write_text("DumpTime", text);
    v9x_write_uint("DumpUptimeMs", GetTickCount());
}

static void v9x_write_ring(const V9X_DD_TRACE *trace)
{
    char key[16];
    char value[96];
    char number[12];
    DWORD slot;
    DWORD emitted = 0ul;
    DWORD index;

    /* Emit oldest-first: the ring head is the next slot to overwrite. */
    for (index = 0ul; index < V9X_DD_TRACE_RING_COUNT; ++index) {
        const V9X_DD_TRACE_ENTRY *entry;
        int offset = 0;

        slot = trace->head + index;
        if (slot >= V9X_DD_TRACE_RING_COUNT) {
            slot -= V9X_DD_TRACE_RING_COUNT;
        }
        entry = &trace->ring[slot];
        if (entry->id == 0u && entry->detail == 0ul && entry->seq == 0u) {
            continue;
        }
        key[0] = 'R'; key[1] = 'i'; key[2] = 'n'; key[3] = 'g';
        key[4] = (char)('0' + (emitted / 10ul));
        key[5] = (char)('0' + (emitted % 10ul));
        key[6] = '\0';
        v9x_uint_text(number, entry->seq);
        offset = v9x_append_text(value, offset, number);
        offset = v9x_append_text(value, offset, " ");
        offset = v9x_append_text(value, offset, v9x_trace_name(entry->id));
        offset = v9x_append_text(
            value, offset,
            (entry->id & V9X_DD_TRACE_EXIT_FLAG) != 0u ? " exit "
                                                       : " enter ");
        v9x_hex_text(number, entry->detail);
        offset = v9x_append_text(value, offset, number);
        if (v9x_trace_times(entry->id) > 1ul) {
            offset = v9x_append_text(value, offset, " x");
            v9x_uint_text(number, v9x_trace_times(entry->id));
            offset = v9x_append_text(value, offset, number);
        }
        v9x_write_text(key, value);
        ++emitted;
    }
    v9x_write_uint("RingEntries", emitted);
}

static void v9x_write_counters(const V9X_DD_TRACE *trace)
{
    char key[48];
    WORD id;

    for (id = 0u; id < V9X_DD_TRACE_ID_COUNT; ++id) {
        int offset = 0;

        if (trace->counters[id] == 0u) {
            continue;
        }
        offset = v9x_append_text(key, offset, "Count");
        offset = v9x_append_text(key, offset, v9x_trace_name(id));
        v9x_write_uint(key, trace->counters[id]);
    }
}

/*
 * Parse "-inject" / "-inject=N" off the command line.
 *
 * Returns the number of engine waits to force into their timeout path, or 0
 * when the switch is absent. Arming is a separate step from dumping on
 * purpose: nothing in this tool issues a blit, so the count is consumed by
 * whatever real workload runs between the arming call and the next dump.
 */
/* Is this switch on the command line? Same hand-rolled scan as the parser
 * below, because this tool links no C runtime. */
static int v9x_has_switch(const char *match)
{
    const char *cmd = GetCommandLineA();
    int index;

    if (cmd == 0) {
        return 0;
    }
    for (; *cmd != '\0'; ++cmd) {
        for (index = 0; match[index] != '\0'; ++index) {
            if (cmd[index] != match[index]) {
                break;
            }
        }
        if (match[index] == '\0') {
            return 1;
        }
    }

    return 0;
}

static DWORD v9x_parse_inject(void)
{
    const char *cmd = GetCommandLineA();
    const char *match = "-inject";
    int index;

    if (cmd == 0) {
        return 0ul;
    }
    for (; *cmd != '\0'; ++cmd) {
        for (index = 0; match[index] != '\0'; ++index) {
            if (cmd[index] != match[index]) {
                break;
            }
        }
        if (match[index] != '\0') {
            continue;
        }
        cmd += index;
        if (*cmd != '=') {
            return 1ul;
        }
        ++cmd;
        {
            DWORD value = 0ul;

            while (*cmd >= '0' && *cmd <= '9') {
                value = value * 10ul + (DWORD)(*cmd - '0');
                ++cmd;
            }
            return value;
        }
    }
    return 0ul;
}

/*
 * "-omit:<decimal>": the shared measurement mask (V9X_DDFLUSHVARIANT):
 * the HD 4600 batch builder's omit bits, for the variant runs of
 * docs\plans\intel-haswell-batch-cost.md; the RS690's classes of draw to
 * drop (d3d_rs690.c); and V9X_DD_MEASURE_CENSUS (2147483648), which arms
 * the state census. "-omit:0" restores the shipped driver. Non-zero when
 * the switch is present.
 */
static int v9x_parse_omit(DWORD *mask)
{
    const char *cmd = GetCommandLineA();
    const char *match = "-omit:";
    int index;

    *mask = 0ul;
    if (cmd == 0) {
        return 0;
    }
    for (; *cmd != '\0'; ++cmd) {
        for (index = 0; match[index] != '\0'; ++index) {
            if (cmd[index] != match[index]) {
                break;
            }
        }
        if (match[index] != '\0') {
            continue;
        }
        cmd += index;
        while (*cmd >= '0' && *cmd <= '9') {
            *mask = *mask * 10ul + (DWORD)(*cmd - '0');
            ++cmd;
        }
        return 1;
    }
    return 0;
}

/*
 * "-grab:<interval>x<count>": arm the flip-path frame grab (frame_grab.h),
 * every interval-th flip, count times. 1 and the switch's numbers, or 0
 * when the switch is absent. "-grab" alone is every flip, ten times.
 */
static int v9x_parse_grab(DWORD *interval, DWORD *count)
{
    const char *cmd = GetCommandLineA();
    const char *match = "-grab";
    int index;

    *interval = 1ul;
    *count = (DWORD)V9X_D3D_FRAME_GRAB_FILES;
    if (cmd == 0) {
        return 0;
    }
    for (; *cmd != '\0'; ++cmd) {
        for (index = 0; match[index] != '\0'; ++index) {
            if (cmd[index] != match[index]) {
                break;
            }
        }
        if (match[index] != '\0') {
            continue;
        }
        cmd += index;
        if (*cmd != ':') {
            return 1;
        }
        ++cmd;
        *interval = 0ul;
        while (*cmd >= '0' && *cmd <= '9') {
            *interval = *interval * 10ul + (DWORD)(*cmd - '0');
            ++cmd;
        }
        if (*cmd == 'x' || *cmd == 'X') {
            ++cmd;
            *count = 0ul;
            while (*cmd >= '0' && *cmd <= '9') {
                *count = *count * 10ul + (DWORD)(*cmd - '0');
                ++cmd;
            }
        }
        return 1;
    }
    return 0;
}

/*
 * "-dd": hold a DirectDraw object open across the snapshot.
 *
 * The engine descriptor - and with it the BAR0 window the live display
 * capture reads through - is stamped into the shared block when a DirectDraw
 * session is set up, and a mode switch leaves control_linear_base zero until
 * the next one. Creating the object is enough to stamp it; no cooperative
 * level is set, so nothing here changes the mode, which is what would repair
 * the state being captured.
 *
 * DDRAW is loaded at run time rather than imported, keeping this tool's
 * three-DLL import contract (build-trace-dump.ps1). The object is released
 * through its IUnknown vtable, slot 2, so no DirectDraw header is needed.
 */
typedef HRESULT (WINAPI *V9X_DIRECTDRAWCREATE)(void *guid, void **object,
                                              void *outer);

static void *v9x_dd_hold_open(void)
{
    HMODULE ddraw;
    V9X_DIRECTDRAWCREATE create;
    void *object = 0;
    HRESULT hr;

    ddraw = LoadLibraryA("DDRAW.DLL");
    if (ddraw == 0) {
        v9x_write_text("DdHold", "load-failed");
        return 0;
    }
    create = (V9X_DIRECTDRAWCREATE)GetProcAddress(ddraw, "DirectDrawCreate");
    if (create == 0) {
        v9x_write_text("DdHold", "no-entry");
        return 0;
    }
    hr = create(0, &object, 0);
    if (hr != 0 || object == 0) {
        v9x_write_hex("DdHoldHresult", (DWORD)hr);
        v9x_write_text("DdHold", "create-failed");
        return 0;
    }
    v9x_write_text("DdHold", "open");
    return object;
}

static void v9x_dd_release(void *object)
{
    typedef ULONG (WINAPI *V9X_RELEASE)(void *self);
    V9X_RELEASE release;

    if (object == 0) {
        return;
    }
    release = (V9X_RELEASE)(*(void ***)object)[2];
    release(object);
}

/*
 * The machine and the installation, written before the driver is asked for
 * anything: a snapshot refused for an ABI mismatch still says what is
 * installed, which is the case a mismatch most needs explained.
 *
 * Each section is cleared at the start of a run, because the eighth file is
 * reused and a section left by an earlier run would read as this one's.
 */
#define V9X_SECTION_SYSTEM    "System"
#define V9X_SECTION_INSTALLED "Installed"
#define V9X_SECTION_CARD      "Card"
#define V9X_SECTION_HARDWARE  "Hardware"
#define V9X_SECTION_SETTINGS  "Settings"
#define V9X_SECTION_FILES     "DiagFiles"
/* The HAL's clock record, from the engines that change clocks (the G96's,
 * eng_nv50.c); Present=0 elsewhere. */
#define V9X_SECTION_CLOCK     "EngineClock"
#define V9X_DIAG_CLOCK_INI    V9X_DIAG_PATH("V9XN5CLK.INI")

static const char *const v9x_identity_sections[] = {
    V9X_SECTION_SYSTEM, V9X_SECTION_INSTALLED, V9X_SECTION_CARD,
    V9X_SECTION_HARDWARE, V9X_SECTION_SETTINGS, V9X_SECTION_FILES,
    V9X_SECTION_CLOCK
};

static void v9x_write_in(const char *section, const char *key,
                         const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_RESULT_PATH);
}

static void v9x_clear_identity_sections(void)
{
    unsigned index;

    for (index = 0u; index < sizeof(v9x_identity_sections) /
                             sizeof(v9x_identity_sections[0]); ++index) {
        WritePrivateProfileStringA(v9x_identity_sections[index], 0, 0,
                                   V9X_RESULT_PATH);
    }
}

/*
 * The registry, through ADVAPI32 loaded at run time: this tool's import
 * contract is KERNEL32, USER32 and GDI32 only (build-trace-dump.ps1), and a
 * machine whose ADVAPI32 will not load still gets every other section.
 */
#ifndef HKEY_DYN_DATA
#define HKEY_DYN_DATA ((HKEY)0x80000006ul)
#endif

typedef LONG (WINAPI *V9X_REG_OPEN)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
typedef LONG (WINAPI *V9X_REG_ENUM_KEY)(HKEY, DWORD, LPSTR, DWORD);
typedef LONG (WINAPI *V9X_REG_ENUM_VALUE)(HKEY, DWORD, LPSTR, LPDWORD,
                                          LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LONG (WINAPI *V9X_REG_QUERY)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE,
                                     LPDWORD);
typedef LONG (WINAPI *V9X_REG_CLOSE)(HKEY);

static V9X_REG_OPEN v9x_reg_open;
static V9X_REG_ENUM_KEY v9x_reg_enum_key;
static V9X_REG_ENUM_VALUE v9x_reg_enum_value;
static V9X_REG_QUERY v9x_reg_query;
static V9X_REG_CLOSE v9x_reg_close;

static int v9x_reg_load(void)
{
    HMODULE module;

    if (v9x_reg_open != 0) {
        return 1;
    }
    module = LoadLibraryA("ADVAPI32.DLL");
    if (module == 0) {
        return 0;
    }
    v9x_reg_enum_key = (V9X_REG_ENUM_KEY)GetProcAddress(module, "RegEnumKeyA");
    v9x_reg_enum_value =
        (V9X_REG_ENUM_VALUE)GetProcAddress(module, "RegEnumValueA");
    v9x_reg_query = (V9X_REG_QUERY)GetProcAddress(module, "RegQueryValueExA");
    v9x_reg_close = (V9X_REG_CLOSE)GetProcAddress(module, "RegCloseKey");
    if (v9x_reg_enum_key == 0 || v9x_reg_enum_value == 0 ||
        v9x_reg_query == 0 || v9x_reg_close == 0) {
        return 0;
    }
    /* Last, so a partial load is never taken for a complete one. */
    v9x_reg_open = (V9X_REG_OPEN)GetProcAddress(module, "RegOpenKeyExA");
    return v9x_reg_open != 0;
}

static int v9x_reg_open_key(HKEY parent, const char *name, HKEY *key)
{
    return v9x_reg_open(parent, name, 0ul, KEY_READ, key) == ERROR_SUCCESS;
}

/* A string value, or an empty one when it is missing or not a string. */
static int v9x_reg_text(HKEY key, const char *name, char *out, DWORD bytes)
{
    DWORD type = 0ul;
    DWORD size = bytes - 1ul;

    out[0] = '\0';
    if (v9x_reg_query(key, name, 0, &type, (LPBYTE)out, &size) !=
            ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ)) {
        out[0] = '\0';
        return 0;
    }
    out[size < bytes ? size : bytes - 1ul] = '\0';
    return 1;
}

/* A DWORD value as Configuration Manager stores one: four binary bytes. */
static int v9x_reg_dword(HKEY key, const char *name, DWORD *out)
{
    DWORD type = 0ul;
    DWORD size = sizeof(*out);

    *out = 0ul;
    return v9x_reg_query(key, name, 0, &type, (LPBYTE)out, &size) ==
               ERROR_SUCCESS && size == sizeof(*out);
}

static void v9x_indexed_key(char *out, const char *prefix, DWORD index,
                            const char *field)
{
    wsprintfA(out, "%s%lu%s", prefix, index, field);
}

/*
 * Whether Configuration Manager has a devnode for this hardware key this
 * boot, and its problem code. Enum\PCI keeps every card the machine has
 * ever held - marxveix's swapped between several Rages - so the registry
 * alone cannot say which one is in the slot; HKEY_DYN_DATA can.
 */
static int v9x_card_present(const char *hardware_key, DWORD *problem)
{
    HKEY nodes;
    HKEY node;
    char name[64];
    char value[200];
    DWORD index;
    int found = 0;

    *problem = 0ul;
    if (!v9x_reg_open_key(HKEY_DYN_DATA, "Config Manager\\Enum", &nodes)) {
        return 0;
    }
    for (index = 0ul; !found &&
         v9x_reg_enum_key(nodes, index, name, sizeof(name)) == ERROR_SUCCESS;
         ++index) {
        if (!v9x_reg_open_key(nodes, name, &node)) {
            continue;
        }
        if (v9x_reg_text(node, "HardWareKey", value, sizeof(value)) &&
            lstrcmpiA(value, hardware_key) == 0) {
            found = 1;
            v9x_reg_dword(node, "Problem", problem);
        }
        v9x_reg_close(node);
    }
    v9x_reg_close(nodes);
    return found;
}

/*
 * Every display-class PCI device Windows has enumerated: its id string,
 * which carries vendor, device, subsystem and revision, its bus location,
 * and whether it is the one present.
 *
 * Every present card is listed; cards no longer in the machine only up to
 * V9X_CARD_ABSENT_MAX, the rest counted in Unlisted. The cap once applied
 * to all of them, in Enum\PCI order, and A8U4I5's six old cards filled it
 * before the one in the slot (0.28.0 snapshots: six cards, none present).
 * The release runner reads the present card from here before installing.
 */
#define V9X_CARD_ABSENT_MAX 6ul

static void v9x_write_cards(void)
{
    HKEY pci;
    HKEY device;
    HKEY instance;
    char device_name[128];
    char instance_name[64];
    char hardware_key[200];
    char value[200];
    char key[40];
    DWORD device_index;
    DWORD instance_index;
    DWORD count = 0ul;
    DWORD absent = 0ul;
    DWORD unlisted = 0ul;
    DWORD problem;
    int present;

    if (!v9x_reg_load()) {
        v9x_write_in(V9X_SECTION_CARD, "Error", "no-advapi32");
        return;
    }
    if (!v9x_reg_open_key(HKEY_LOCAL_MACHINE, "Enum\\PCI", &pci)) {
        v9x_write_in(V9X_SECTION_CARD, "Error", "no-enum-pci");
        return;
    }
    for (device_index = 0ul;
         v9x_reg_enum_key(pci, device_index, device_name,
                          sizeof(device_name)) == ERROR_SUCCESS;
         ++device_index) {
        if (!v9x_reg_open_key(pci, device_name, &device)) {
            continue;
        }
        for (instance_index = 0ul;
             v9x_reg_enum_key(device, instance_index, instance_name,
                              sizeof(instance_name)) == ERROR_SUCCESS;
             ++instance_index) {
            if (!v9x_reg_open_key(device, instance_name, &instance)) {
                continue;
            }
            if (v9x_reg_text(instance, "Class", value, sizeof(value)) &&
                lstrcmpiA(value, "DISPLAY") == 0) {
                wsprintfA(hardware_key, "PCI\\%s\\%s", device_name,
                          instance_name);
                present = v9x_card_present(hardware_key, &problem);
                if (!present && absent >= V9X_CARD_ABSENT_MAX) {
                    ++unlisted;
                    v9x_reg_close(instance);
                    continue;
                }
                if (!present) {
                    ++absent;
                }
                ++count;
                v9x_indexed_key(key, "Card", count, "Id");
                v9x_write_in(V9X_SECTION_CARD, key, device_name);
                v9x_indexed_key(key, "Card", count, "Location");
                v9x_write_in(V9X_SECTION_CARD, key, instance_name);
                v9x_reg_text(instance, "DeviceDesc", value, sizeof(value));
                v9x_indexed_key(key, "Card", count, "Desc");
                v9x_write_in(V9X_SECTION_CARD, key, value);
                v9x_reg_text(instance, "Driver", value, sizeof(value));
                v9x_indexed_key(key, "Card", count, "Driver");
                v9x_write_in(V9X_SECTION_CARD, key, value);
                v9x_indexed_key(key, "Card", count, "Present");
                v9x_write_in(V9X_SECTION_CARD, key, present ? "1" : "0");
                v9x_indexed_key(key, "Card", count, "Problem");
                v9x_uint_text(value, problem);
                v9x_write_in(V9X_SECTION_CARD, key, value);
            }
            v9x_reg_close(instance);
        }
        v9x_reg_close(device);
    }
    v9x_reg_close(pci);
    v9x_uint_text(value, count);
    v9x_write_in(V9X_SECTION_CARD, "Count", value);
    v9x_uint_text(value, unlisted);
    v9x_write_in(V9X_SECTION_CARD, "Unlisted", value);
}

/*
 * Every display driver Windows has installed, one line each. Reinstalling
 * adds an entry rather than replacing one, so a machine installed several
 * times - marxveix's - shows them all, and CardNDriver above says which is
 * in use.
 */
#define V9X_DISPLAY_CLASS_MAX 12ul

static void v9x_write_display_classes(void)
{
    HKEY classes;
    HKEY entry;
    HKEY defaults;
    char name[32];
    char key[48];
    char desc[128];
    char drv[32];
    char vdd[32];
    char inf[32];
    char section[64];
    char date[32];
    char line[400];
    DWORD index;

    if (!v9x_reg_open_key(HKEY_LOCAL_MACHINE,
                          "System\\CurrentControlSet\\Services\\Class\\Display",
                          &classes)) {
        v9x_write_in(V9X_SECTION_INSTALLED, "DisplayClass", "unreadable");
        return;
    }
    for (index = 0ul; index < V9X_DISPLAY_CLASS_MAX &&
         v9x_reg_enum_key(classes, index, name, sizeof(name)) ==
             ERROR_SUCCESS;
         ++index) {
        if (!v9x_reg_open_key(classes, name, &entry)) {
            continue;
        }
        v9x_reg_text(entry, "DriverDesc", desc, sizeof(desc));
        v9x_reg_text(entry, "InfPath", inf, sizeof(inf));
        v9x_reg_text(entry, "InfSection", section, sizeof(section));
        v9x_reg_text(entry, "DriverDate", date, sizeof(date));
        drv[0] = '\0';
        vdd[0] = '\0';
        if (v9x_reg_open_key(entry, "DEFAULT", &defaults)) {
            v9x_reg_text(defaults, "drv", drv, sizeof(drv));
            v9x_reg_text(defaults, "minivdd", vdd, sizeof(vdd));
            v9x_reg_close(defaults);
        }
        v9x_reg_close(entry);
        wsprintfA(line, "%s; drv=%s; minivdd=%s; inf=%s; section=%s; date=%s",
                  desc, drv, vdd, inf, section, date);
        wsprintfA(key, "Display\\%s", name);
        v9x_write_in(V9X_SECTION_INSTALLED, key, line);
    }
    v9x_reg_close(classes);
}

/* Which OpenGL ICDs are registered, by name: the ICD Velocity9x installs
 * and any other one that would be loaded instead. */
static void v9x_write_opengl_drivers(void)
{
    HKEY drivers;
    char name[64];
    char data[MAX_PATH];
    char key[80];
    DWORD index;
    DWORD name_bytes;
    DWORD data_bytes;
    DWORD type;

    if (!v9x_reg_open_key(HKEY_LOCAL_MACHINE,
                          "Software\\Microsoft\\Windows\\CurrentVersion\\"
                          "OpenGLDrivers", &drivers)) {
        v9x_write_in(V9X_SECTION_INSTALLED, "OpenGLDrivers", "none");
        return;
    }
    for (index = 0ul; index < 8ul; ++index) {
        name_bytes = sizeof(name);
        data_bytes = sizeof(data) - 1ul;
        if (v9x_reg_enum_value(drivers, index, name, &name_bytes, 0, &type,
                               (LPBYTE)data, &data_bytes) != ERROR_SUCCESS) {
            break;
        }
        if (type != REG_SZ) {
            continue;
        }
        data[data_bytes < sizeof(data) ? data_bytes : sizeof(data) - 1u] =
            '\0';
        wsprintfA(key, "OpenGL\\%s", name);
        v9x_write_in(V9X_SECTION_INSTALLED, key, data);
    }
    v9x_reg_close(drivers);
}

/*
 * The build a driver file carries, found by its text: every Velocity9x
 * binary embeds "build=" and its V9X_BUILD_ID ("V9XHAL build=",
 * "V9XGL build=", the 16-bit "V9X-DRV load build="). Reading the file
 * rather than its version resource needs no VERSION.DLL, and finds a stale
 * DLL that the running build alone would not show.
 *
 * The first MiB only: the largest driver file, V9XGL.DLL, is 404 KiB, and
 * every build string sits in the data section well inside that. Allocated
 * on first use: a static array this size is written into the executable by
 * wlink, and the tool has to fit the floppy.
 */
#define V9X_SCAN_BYTES 0x00100000ul
static char *v9x_scan_buffer;

static int v9x_build_char(char value)
{
    return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') ||
           (value >= '0' && value <= '9') || value == '.' || value == '_' ||
           value == '+' || value == '-';
}

static void v9x_file_build(const char *path, char *out, DWORD bytes)
{
    static const char marker[] = "build=";
    const DWORD marker_bytes = sizeof(marker) - 1u;
    HANDLE file;
    DWORD read = 0ul;
    DWORD index;
    DWORD at;
    DWORD length;

    lstrcpyA(out, "unknown");
    if (v9x_scan_buffer == 0) {
        v9x_scan_buffer = (char *)VirtualAlloc(0, V9X_SCAN_BYTES, MEM_COMMIT,
                                               PAGE_READWRITE);
        if (v9x_scan_buffer == 0) {
            return;
        }
    }
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        lstrcpyA(out, "unreadable");
        return;
    }
    if (!ReadFile(file, v9x_scan_buffer, V9X_SCAN_BYTES, &read, 0)) {
        read = 0ul;
    }
    CloseHandle(file);

    /* The first marker followed by an id; "build=" with nothing after it
     * is some other text. */
    for (index = 0ul; index + marker_bytes < read; ++index) {
        for (at = 0ul; at < marker_bytes &&
                       v9x_scan_buffer[index + at] == marker[at]; ++at) {
        }
        if (at != marker_bytes) {
            continue;
        }
        at = index + marker_bytes;
        length = 0ul;
        while (at < read && length + 1ul < bytes &&
               v9x_build_char(v9x_scan_buffer[at])) {
            out[length++] = v9x_scan_buffer[at++];
        }
        if (length != 0ul) {
            out[length] = '\0';
            return;
        }
    }
}

/* One line per file matching `pattern` in `directory`: size, local
 * modification time, and with `scan` the build the file carries. */
/*
 * Where the dump has got to, in a file of its own written with WriteFile
 * and closed at once. The INI goes through the profile API, which Windows
 * 98 caches and flushes when the process ends - so a dump that never ends
 * leaves the INI as it was, and only this file says how far it came.
 */
static void v9x_stage(const char *stage, DWORD count)
{
    char text[96];
    HANDLE file;
    DWORD written = 0ul;

    wsprintfA(text, "Stage=%s Count=%lu Uptime=%lu\r\n", stage, count,
              GetTickCount());
    file = CreateFileA(V9X_DIAG_PATH("V9XTRSTG.TXT"), GENERIC_WRITE, 0, 0,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    WriteFile(file, text, (DWORD)lstrlenA(text), &written, 0);
    CloseHandle(file);
}

static void v9x_write_file_list(const char *section, const char *directory,
                                const char *pattern, int scan)
{
    WIN32_FIND_DATAA found;
    HANDLE search;
    FILETIME local;
    SYSTEMTIME time;
    char path[MAX_PATH + 16];
    char build[48];
    char line[160];
    DWORD count = 0ul;

    wsprintfA(path, "%s\\%s", directory, pattern);
    search = FindFirstFileA(path, &found);
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0ul) {
                continue;
            }
            ++count;
            v9x_stage(found.cFileName, count);
            FileTimeToLocalFileTime(&found.ftLastWriteTime, &local);
            FileTimeToSystemTime(&local, &time);
            wsprintfA(line, "size=%lu date=%04u-%02u-%02u %02u:%02u:%02u",
                      found.nFileSizeLow, (unsigned)time.wYear,
                      (unsigned)time.wMonth, (unsigned)time.wDay,
                      (unsigned)time.wHour, (unsigned)time.wMinute,
                      (unsigned)time.wSecond);
            if (scan) {
                wsprintfA(path, "%s\\%s", directory, found.cFileName);
                v9x_file_build(path, build, sizeof(build));
                lstrcatA(line, " build=");
                lstrcatA(line, build);
            }
            v9x_write_in(section, found.cFileName, line);
        } while (FindNextFileA(search, &found));
        FindClose(search);
    }
    if (count == 0ul) {
        v9x_write_in(section, "Files", "none");
    }
}

/* Windows, DirectX and memory: the three things a report's first reply
 * otherwise has to ask for. */
static void v9x_write_system(void)
{
    OSVERSIONINFOA version;
    MEMORYSTATUS memory;
    HKEY directx;
    char text[192];

    version.dwOSVersionInfoSize = sizeof(version);
    if (GetVersionExA(&version)) {
        wsprintfA(text, "%lu.%lu.%lu %s", version.dwMajorVersion,
                  version.dwMinorVersion, version.dwBuildNumber & 0xfffful,
                  version.szCSDVersion);
        v9x_write_in(V9X_SECTION_SYSTEM, "Windows", text);
    }
    memory.dwLength = sizeof(memory);
    GlobalMemoryStatus(&memory);
    v9x_uint_text(text, memory.dwTotalPhys / 1024ul);
    v9x_write_in(V9X_SECTION_SYSTEM, "MemoryKB", text);
    if (v9x_reg_load() &&
        v9x_reg_open_key(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\DirectX",
                         &directx)) {
        v9x_reg_text(directx, "Version", text, sizeof(text));
        v9x_write_in(V9X_SECTION_SYSTEM, "DirectX", text);
        v9x_reg_close(directx);
    }
}

/* A whole INI section copied across, or Present=0 when it is empty. On the
 * stack, which is 64 KiB, rather than in the executable's image. */
static void v9x_copy_section(const char *section, const char *source_section,
                             const char *source_file)
{
    char buffer[8192];
    DWORD length;

    length = GetPrivateProfileSectionA(source_section, buffer, sizeof(buffer),
                                       source_file);
    if (length == 0ul) {
        v9x_write_in(section, "Present", "0");
        return;
    }
    WritePrivateProfileSectionA(section, buffer, V9X_RESULT_PATH);
}

static void v9x_write_machine_identity(void)
{
    char directory[MAX_PATH];

    v9x_stage("clear-identity", 0ul);
    v9x_clear_identity_sections();
    v9x_stage("system", 0ul);
    v9x_write_system();
    if (GetSystemDirectoryA(directory, sizeof(directory)) != 0u) {
        v9x_write_in(V9X_SECTION_INSTALLED, "SystemDir", directory);
        v9x_write_file_list(V9X_SECTION_INSTALLED, directory, "V9X*.*", 1);
    }
    v9x_stage("registry", 0ul);
    if (v9x_reg_load()) {
        v9x_write_display_classes();
        v9x_write_opengl_drivers();
    }
    v9x_stage("cards", 0ul);
    v9x_write_cards();
    /* What the driver wrote at boot and what the user set: the card's
     * name and memory, and the [Velocity9x] keys from SYSTEM.INI. */
    v9x_stage("copy-sections", 0ul);
    v9x_copy_section(V9X_SECTION_HARDWARE, "Velocity9xHardware",
                     V9X_DIAG_HW_INI);
    v9x_copy_section(V9X_SECTION_SETTINGS, "Velocity9x", "SYSTEM.INI");
    v9x_copy_section(V9X_SECTION_CLOCK, "Nv50Clock", V9X_DIAG_CLOCK_INI);
    /* The other files a report should carry, so the reader knows which
     * exist without asking. */
    v9x_write_file_list(V9X_SECTION_FILES, V9X_DIAG_DIR, "*.*", 0);
    v9x_stage("identity-done", 0ul);
}

/*
 * The driver's half, from the snapshot: the builds that wrote the counters,
 * the boot they belong to, and the programs that drew.
 */
static void v9x_identity_text(char *out, const char *field, DWORD bytes)
{
    DWORD index;

    for (index = 0ul; index + 1ul < bytes && field[index] != '\0'; ++index) {
        out[index] = field[index];
    }
    out[index] = '\0';
}

static void v9x_write_driver_identity(const struct v9x_diag_identity *identity)
{
    static const char trace_build[] = V9X_VERSION_STRING " " V9X_BUILD_ID;
    char driver[V9X_DIAG_BUILD_BYTES];
    char hal[V9X_DIAG_BUILD_BYTES];
    char name[V9X_DIAG_PROCESS_NAME_BYTES];
    char text[128];
    char key[24];
    DWORD index;
    DWORD date = identity->block_date;
    DWORD time = identity->block_time;
    const struct v9x_diag_process *process;

    v9x_identity_text(driver, identity->driver_build, sizeof(driver));
    v9x_identity_text(hal, identity->hal_build, sizeof(hal));
    v9x_write_text("DriverBuild", driver);
    /* Empty until DriverInit has run once this boot - nothing has used
     * DirectDraw yet - which is not a disagreement. */
    v9x_write_text("HalBuild", hal);
    v9x_write_text("TraceBuild", trace_build);
    v9x_write_uint("BuildsAgree",
                   (lstrcmpA(driver, trace_build) == 0 &&
                    (hal[0] == '\0' || lstrcmpA(driver, hal) == 0))
                       ? 1ul : 0ul);
    /*
     * An identifier for the boot, not the time it started: the DOS clock
     * when the driver made its shared block, which is the first DirectDraw
     * use or the first V9XTRACE run, whichever came first. The same id in
     * two files means the same boot; only those subtract.
     */
    wsprintfA(text, "%04lu-%02lu-%02lu %02lu:%02lu:%02lu.%02lu",
              date >> 16, (date >> 8) & 0xfful, date & 0xfful,
              time >> 24, (time >> 16) & 0xfful, (time >> 8) & 0xfful,
              time & 0xfful);
    v9x_write_text("BootId", text);
    v9x_write_uint("Processes", identity->process_count);
    v9x_write_uint("ProcessesUnrecorded", identity->process_unrecorded);
    for (index = 0ul; index < identity->process_count &&
                      index < (DWORD)V9X_DIAG_PROCESS_SLOTS; ++index) {
        process = &identity->processes[index];
        v9x_identity_text(name, process->name, sizeof(name));
        wsprintfA(text, "%s d3d-contexts=%lu gl-describes=%lu "
                  "first-uptime-ms=%lu", name, process->d3d_contexts,
                  process->gl_describes, process->first_uptime_ms);
        v9x_indexed_key(key, "Process", index + 1ul, "");
        v9x_write_text(key, text);
    }
}

/*
 * "-beat": only the counters that move while a 3D program renders, to the
 * fixed C:\V9XDIAG\V9XBEAT.INI. A full snapshot takes one of the eight
 * rollover names and writes about 1,600 profile lines; polling one every 20
 * seconds through a benchmark would use the names up and slow the machine
 * it is measuring. scripts\run-release-checks.ps1 reads this to tell a
 * benchmark that is still flipping from one that has stopped. Tick changes
 * on every run, so a reader can also tell a fresh file from a stale one.
 */
#define V9X_BEAT_SECTION "Velocity9xBeat"

static void v9x_beat_uint(const char *key, DWORD value)
{
    char text[12];

    v9x_uint_text(text, value);
    WritePrivateProfileStringA(V9X_BEAT_SECTION, key, text, V9X_DIAG_BEAT_INI);
}

static void v9x_write_beat(void)
{
    V9X_DCICMD command;
    V9X_DD_TRACE_SNAPSHOT snapshot;
    HDC screen;
    unsigned char *bytes;
    unsigned index;
    int result = 0;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    bytes = (unsigned char *)&snapshot;
    for (index = 0u; index < sizeof(snapshot); ++index) {
        bytes[index] = 0u;
    }

    screen = GetDC(0);
    if (screen != 0) {
        command.dwCommand = V9X_DDGETTRACE;
        command.dwParam1 = 0ul;
        command.dwParam2 = 0ul;
        command.dwVersion = V9X_DD_VERSION;
        command.dwReserved = 0ul;
        result = ExtEscape(screen, V9X_DCICOMMAND, sizeof(command),
                           (LPCSTR)&command, sizeof(snapshot),
                           (LPSTR)&snapshot);
        ReleaseDC(0, screen);
    }

    WritePrivateProfileStringA(V9X_BEAT_SECTION, 0, 0, V9X_DIAG_BEAT_INI);
    v9x_beat_uint("Tick", GetTickCount());
    if (result <= 0 || snapshot.dwSize != sizeof(V9X_DD_TRACE_SNAPSHOT) ||
        snapshot.abi != V9X_DD_SHARED_ABI) {
        v9x_beat_uint("Ok", 0ul);
    } else {
        v9x_beat_uint("Ok", 1ul);
        v9x_beat_uint("FlipHandled", snapshot.d3d.flip_handled);
        v9x_beat_uint("D3dRenderPrimitiveCalls",
                      snapshot.d3d.render_primitive_calls);
        v9x_beat_uint("D3dExecuteCalls", snapshot.d3d.execute_calls);
    }
    /* Flush the profile cache before the process exits. */
    WritePrivateProfileStringA(0, 0, 0, V9X_DIAG_BEAT_INI);
}

void __stdcall V9xTraceDumpEntry(void)
{
    V9X_DCICMD command;
    V9X_DD_TRACE_SNAPSHOT snapshot;
    HDC screen;
    DWORD escape = V9X_DCICOMMAND;
    DWORD inject;
    int result;
    unsigned index;
    unsigned char *bytes;
    void *dd_object = 0;

    /* Before anything picks a rollover name or writes the stage file. */
    if (v9x_has_switch("-beat")) {
        v9x_write_beat();
        ExitProcess(0ul);
    }

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    v9x_stage("start", 0ul);
    WritePrivateProfileStringA(V9X_SECTION, 0, 0, V9X_RESULT_PATH);
    v9x_write_text("Build", "V9XTRACEDUMP build=" V9X_BUILD_ID);
    v9x_write_dump_identity();
    v9x_write_text("SnapshotFile", V9X_RESULT_PATH);
    v9x_write_latest();
    v9x_write_uint("SnapshotReused", (DWORD)v9x_result_reused);
    v9x_write_machine_identity();
    if (v9x_has_switch("-dd")) {
        dd_object = v9x_dd_hold_open();
    }
    if (v9x_has_switch("-vbios")) {
        v9x_write_vbios();
    }

    v9x_stage("escape", 0ul);
    screen = GetDC(0);
    if (screen == 0) {
        v9x_write_uint("Ok", 0ul);
        v9x_write_text("Error", "no-screen-dc");
        ExitProcess(1ul);
    }
    result = ExtEscape(screen, V9X_QUERYESCSUPPORT, sizeof(escape),
                       (LPCSTR)&escape, 0, 0);
    v9x_write_uint("DciEscapeSupported", result > 0 ? 1ul : 0ul);

    inject = v9x_parse_inject();
    if (inject != 0ul) {
        command.dwCommand = V9X_DDFAULTINJECT;
        command.dwParam1 = inject;
        command.dwParam2 = 0ul;
        command.dwVersion = V9X_DD_VERSION;
        command.dwReserved = 0ul;
        result = ExtEscape(screen, V9X_DCICOMMAND, sizeof(command),
                           (LPCSTR)&command, 0, 0);
        v9x_write_uint("InjectRequested", inject);
        v9x_write_uint("InjectArmed", result > 0 ? 1ul : 0ul);
    }

    /*
     * "-arm" asks the scanout to capture the next sampled frame, image and
     * all. The automatic trigger fires on a mode change, which cannot reach
     * a later scene in a benchmark that runs every test at one resolution -
     * so run to the scene that is wrong, run this, and the next capture is
     * of that. The retained image is replaced only once the new one is
     * written, so an -arm that never gets a flip costs nothing.
     */
    if (v9x_has_switch("-arm")) {
        command.dwCommand = V9X_DDARMFRAME;
        command.dwParam1 = 0ul;
        command.dwParam2 = 0ul;
        command.dwVersion = V9X_DD_VERSION;
        command.dwReserved = 0ul;
        result = ExtEscape(screen, V9X_DCICOMMAND, sizeof(command),
                           (LPCSTR)&command, 0, 0);
        v9x_write_uint("FrameArmRequested", 1ul);
        v9x_write_uint("FrameArmAccepted", result > 0 ? 1ul : 0ul);
    }

    /* "-grab:<interval>x<count>": the next flips' frames, whole, as
     * C:\V9XDIAG\V9XGRAB<n>.BMP. Run it, then start the program. */
    {
        DWORD grab_interval;
        DWORD grab_count;

        if (v9x_parse_grab(&grab_interval, &grab_count)) {
            command.dwCommand = V9X_DDGRABFRAMES;
            command.dwParam1 = grab_interval;
            command.dwParam2 = grab_count;
            command.dwVersion = V9X_DD_VERSION;
            command.dwReserved = 0ul;
            result = ExtEscape(screen, V9X_DCICOMMAND, sizeof(command),
                               (LPCSTR)&command, 0, 0);
            v9x_write_uint("GrabRequestedInterval", grab_interval);
            v9x_write_uint("GrabRequestedCount", grab_count);
            v9x_write_uint("GrabArmAccepted", result > 0 ? 1ul : 0ul);
        }
    }

    /* "-omit:<mask>": the HD 4600 batch variant for the runs that follow. */
    {
        DWORD omit;

        if (v9x_parse_omit(&omit)) {
            command.dwCommand = V9X_DDFLUSHVARIANT;
            command.dwParam1 = omit;
            command.dwParam2 = 0ul;
            command.dwVersion = V9X_DD_VERSION;
            command.dwReserved = 0ul;
            result = ExtEscape(screen, V9X_DCICOMMAND, sizeof(command),
                               (LPCSTR)&command, 0, 0);
            v9x_write_uint("OmitRequested", omit);
            v9x_write_uint("OmitAccepted", result > 0 ? 1ul : 0ul);
        }
    }

    bytes = (unsigned char *)&snapshot;
    for (index = 0u; index < sizeof(snapshot); ++index) {
        bytes[index] = 0u;
    }
    command.dwCommand = V9X_DDGETTRACE;
    command.dwParam1 = 0ul;
    command.dwParam2 = 0ul;
    command.dwVersion = V9X_DD_VERSION;
    command.dwReserved = 0ul;
    result = ExtEscape(screen, V9X_DCICOMMAND, sizeof(command),
                       (LPCSTR)&command, sizeof(snapshot),
                       (LPSTR)&snapshot);
    ReleaseDC(0, screen);
    v9x_stage("snapshot", (DWORD)result);
    if (result <= 0) {
        v9x_write_uint("Ok", 0ul);
        v9x_write_text("Error", "escape-rejected");
        ExitProcess(2ul);
    }
    if (snapshot.dwSize != sizeof(V9X_DD_TRACE_SNAPSHOT) ||
        snapshot.abi != V9X_DD_SHARED_ABI) {
        v9x_write_uint("Ok", 0ul);
        v9x_write_text("Error", "abi-mismatch");
        v9x_write_uint("SnapshotSize", snapshot.dwSize);
        v9x_write_uint("SnapshotAbi", snapshot.abi);
        ExitProcess(3ul);
    }

    v9x_write_uint("Ok", 1ul);
    v9x_write_driver_identity(&snapshot.identity);
    v9x_write_uint("DriverInitDone", snapshot.driver_init_done);
    v9x_write_uint("ModeWidth", snapshot.fb.width);
    v9x_write_uint("ModeHeight", snapshot.fb.height);
    v9x_write_uint("ModeBpp", snapshot.fb.bits_per_pixel);
    v9x_write_uint("ModePitch", snapshot.fb.pitch);
    v9x_write_hex("ScreenSelector", snapshot.fb.screen_selector);
    v9x_write_uint("EnableCount", snapshot.fb.enable_count);
    v9x_write_uint("DisableCount", snapshot.fb.disable_count);
    /* EngineFlags is now runtime state only: VALID plus the STATUS_VALIDATED
     * latch. Chip identity moved to EngineType, and what that chip will do to
     * EngineCaps, so both have to be dumped or retiring the old identity bits
     * would leave the diagnostics unable to say which engine ran. */
    v9x_write_uint("EngineFlags", snapshot.engine.flags);
    v9x_write_uint("EngineType", snapshot.engine.engine_type);
    v9x_write_hex("EngineCaps", snapshot.engine.engine_caps);
    v9x_write_uint("EngineFifoTimeouts", snapshot.engine.fifo_timeouts);
    v9x_write_uint("EngineIdleTimeouts", snapshot.engine.idle_timeouts);
    v9x_write_uint("EngineResets", snapshot.engine.reset_count);
    v9x_write_uint("EngineFaultInjectRemaining", snapshot.engine.fault_inject);
    v9x_write_uint("D3dContextCreates", snapshot.d3d.context_creates);
    v9x_write_uint("D3dContextDestroys", snapshot.d3d.context_destroys);
    v9x_write_uint("D3dContextDestroyAlls",
                   snapshot.d3d.context_destroy_alls);
    v9x_write_uint("D3dContextRejects", snapshot.d3d.context_rejects);
    v9x_write_uint("D3dRenderStateCalls", snapshot.d3d.render_state_calls);
    v9x_write_uint("D3dRenderPrimitiveCalls",
                   snapshot.d3d.render_primitive_calls);
    v9x_write_uint("D3dExecuteCalls", snapshot.d3d.execute_calls);
    v9x_write_uint("D3dTextureCreates", snapshot.d3d.texture_creates);
    v9x_write_uint("D3dTextureDestroys", snapshot.d3d.texture_destroys);
    v9x_write_uint("D3dTextureSwaps", snapshot.d3d.texture_swaps);
    v9x_write_uint("D3dTextureGetSurfs", snapshot.d3d.texture_get_surfs);
    /*
     * Depth-surface plumbing. D3dDepthOffered is the key that separates "the
     * runtime never passed a depth surface" from "the driver refused the one
     * it passed": zero means the question is about the runtime and nothing in
     * the driver's depth validation is implicated.
     */
    v9x_write_uint("D3dDepthOffered", snapshot.d3d.depth_offered);
    v9x_write_uint("D3dDepthAccepted", snapshot.d3d.depth_accepted);
    v9x_write_uint("D3dMipChainChecks", snapshot.d3d.mip_chain_checks);
    v9x_write_uint("D3dMipChainGaps", snapshot.d3d.mip_chain_gaps);
    v9x_write_uint("D3dMipChainLevels", snapshot.d3d.mip_chain_levels);
    v9x_write_uint("D3dMipChainDelta", snapshot.d3d.mip_chain_delta);
    v9x_write_uint("D3dTextureRefusedFormat",
                   snapshot.d3d.texture_refused_format);
    v9x_write_uint("D3dTextureRefusedShape",
                   snapshot.d3d.texture_refused_shape);
    v9x_write_hex("D3dTextureRefusedLast", snapshot.d3d.texture_refused_last);
    /*
     * The Gen3 engine's own draw accounting. The first question intel52 could
     * not answer was what became of the RenderPrimitive calls that submitted
     * nothing, and I9xxRefuseLast is the answer: the reason code of the last
     * refusal, beside the counts.
     */
    v9x_write_uint("I9xxDrawsSubmitted", snapshot.d3d.i9xx_draws_submitted);
    v9x_write_uint("I9xxDrawsRefused", snapshot.d3d.i9xx_draws_refused);
    v9x_write_uint("I9xxRefuseLast", snapshot.d3d.i9xx_refuse_last);
    v9x_write_uint("I9xxTextureDraws", snapshot.d3d.i9xx_texture_draws);
    v9x_write_uint("I9xxDepthDraws", snapshot.d3d.i9xx_depth_draws);
    v9x_write_uint("I9xxDepthSkipped", snapshot.d3d.i9xx_depth_skipped);
    v9x_write_uint("SurfaceIntRejected", snapshot.d3d.surface_int_rejected);
    v9x_write_hex("SurfaceIntLast", snapshot.d3d.surface_int_last);
    v9x_write_uint("SurfaceIntSite", snapshot.d3d.surface_int_site);
    v9x_write_hex("SurfaceIntSites", snapshot.d3d.surface_int_sites);
    /* The scanout watch: per pipe, the display line's range and how often it
     * changed across the samples, and frames elapsed. See the ABI header. */
    v9x_write_uint("ScanSamples", snapshot.d3d.scan_samples);
    v9x_write_uint("ScanALineMin", snapshot.d3d.scan_a_line_min);
    v9x_write_uint("ScanALineMax", snapshot.d3d.scan_a_line_max);
    v9x_write_uint("ScanALineChanges", snapshot.d3d.scan_a_line_changes);
    v9x_write_uint("ScanAFrames", snapshot.d3d.scan_a_frames);
    v9x_write_uint("ScanBLineMin", snapshot.d3d.scan_b_line_min);
    v9x_write_uint("ScanBLineMax", snapshot.d3d.scan_b_line_max);
    v9x_write_uint("ScanBLineChanges", snapshot.d3d.scan_b_line_changes);
    v9x_write_uint("ScanBFrames", snapshot.d3d.scan_b_frames);
    v9x_write_uint("D3dTextureCreateSysmem",
                   snapshot.d3d.texture_create_sysmem);
    v9x_write_hex("D3dTextureCreateLastCaps",
                  snapshot.d3d.texture_create_last_caps);
    v9x_write_uint("I9xxDepthLastFunc", snapshot.d3d.i9xx_depth_last_func);
    v9x_write_uint("FlipHandled", snapshot.d3d.flip_handled);
    v9x_write_uint("FlipStillDrawing", snapshot.d3d.flip_still_drawing);
    v9x_write_uint("FlipWindowClosed", snapshot.d3d.flip_window_closed);
    v9x_write_uint("FlipDeclined", snapshot.d3d.flip_declined);
    v9x_write_uint("FlipVSyncOverridden",
                   snapshot.d3d.flip_vsync_overridden);
    v9x_write_uint("FlipForcedIdle", snapshot.d3d.flip_forced_idle);
    v9x_write_uint("ScanoutUnresolved", snapshot.d3d.scanout_unresolved);
    v9x_write_uint("ScanATickLine", snapshot.d3d.scan_a_tick_line);
    v9x_write_uint("ScanATickSeen", snapshot.d3d.scan_a_tick_seen);
    v9x_write_uint("ScanBTickLine", snapshot.d3d.scan_b_tick_line);
    v9x_write_uint("ScanBTickSeen", snapshot.d3d.scan_b_tick_seen);
    v9x_write_uint("FlipRingIssued", snapshot.d3d.flip_ring_issued);
    v9x_write_uint("FlipRingRefused", snapshot.d3d.flip_ring_refused);
    v9x_write_uint("FlipBaseImmediate", snapshot.d3d.flip_base_immediate);
    v9x_write_uint("FlipBaseDeferred", snapshot.d3d.flip_base_deferred);
    v9x_write_uint("FlipTakenAtDone", snapshot.d3d.flip_taken_at_done);
    v9x_write_uint("FlipNotTakenAtDone",
                   snapshot.d3d.flip_not_taken_at_done);
    v9x_write_uint("FlipRingPendingSeen",
                   snapshot.d3d.flip_ring_pending_seen);
    v9x_write_hex("IsrAfterFlipOr", snapshot.d3d.isr_after_flip_or);
    v9x_write_hex("IsrBeforeFlipOr", snapshot.d3d.isr_before_flip_or);
    v9x_write_uint("FlipFramesInSubmit", snapshot.d3d.flip_frames_in_submit);
    v9x_write_uint("DrawsToFront", snapshot.d3d.draws_to_front);
    v9x_write_uint("DrawsToBack", snapshot.d3d.draws_to_back);
    v9x_write_hex("DrawsTargetLast", snapshot.d3d.draws_target_last);
    v9x_write_hex("DrawsDisplayedLast", snapshot.d3d.draws_displayed_last);
    v9x_write_uint("DrawsFlipWaited", snapshot.d3d.draws_flip_waited);
    v9x_write_uint("DrawsFlipWaitTimeouts",
                   snapshot.d3d.draws_flip_wait_timeouts);
    v9x_write_uint("BltFlipWaited", snapshot.d3d.blt_flip_waited);
    v9x_write_uint("BltFlipWaitTimeouts",
                   snapshot.d3d.blt_flip_wait_timeouts);
    v9x_write_uint("LockFlipWaited", snapshot.d3d.lock_flip_waited);
    v9x_write_uint("LockFlipWaitTimeouts",
                   snapshot.d3d.lock_flip_wait_timeouts);
    v9x_write_uint("Dp2ForeignDropped", snapshot.d3d.dp2_foreign_dropped);
    v9x_write_uint("Nv50PoolSize", snapshot.d3d.nv50_pool_size);
    v9x_write_uint("Nv50PoolUsed", snapshot.d3d.nv50_pool_used);
    v9x_write_uint("Nv50PoolPeak", snapshot.d3d.nv50_pool_peak);
    v9x_write_uint("Nv50PoolRefused", snapshot.d3d.nv50_pool_refused);
    /* Float bits: 0xC59C4000 is -5000.0. */
    v9x_write_uint("ClipGuardDropped", snapshot.d3d.clip_guard_dropped);
    v9x_write_hex("ClipGuardLastX", snapshot.d3d.clip_guard_last_x);
    v9x_write_hex("ClipGuardLastY", snapshot.d3d.clip_guard_last_y);
    v9x_write_uint("FlipCloneMoves", snapshot.d3d.flip_clone_moves);
    v9x_write_uint("TargetPoolPlaced", snapshot.d3d.target_pool_placed);
    v9x_write_uint("TargetPoolRefused", snapshot.d3d.target_pool_refused);
    v9x_write_uint("TargetPoolBound", snapshot.d3d.target_pool_bound);
    v9x_write_uint("IndexedEngineCalls", snapshot.d3d.indexed_engine_calls);
    v9x_write_uint("IndexedEngineDeclined",
                   snapshot.d3d.indexed_engine_declined);
    {
        static const char *decline_names[V9X_D3D_INDEXED_DECLINE_REASONS] = {
            "Shape", "Index", "Range", "State", "Vertex", "Space", "Fog",
            "Guard" };
        char key[48];
        DWORD reason;

        for (reason = 0ul; reason < V9X_D3D_INDEXED_DECLINE_REASONS;
             ++reason) {
            wsprintf(key, "IndexedDecline%s", decline_names[reason]);
            v9x_write_uint(key, snapshot.d3d.indexed_decline[reason]);
        }
    }
    v9x_write_uint("IndexedDeclineRangeMax",
                   snapshot.d3d.indexed_decline_range_max);
    v9x_write_uint("IndexedDrawnRangeMax",
                   snapshot.d3d.indexed_drawn_range_max);
    {
        static const char *lock_names[V9X_D3D_LOCK_KINDS] = {
            "Primary", "Back", "Texture", "Depth", "Video", "System" };
        char key[48];
        DWORD kind;

        for (kind = 0ul; kind < V9X_D3D_LOCK_KINDS; ++kind) {
            wsprintf(key, "LockKind%s", lock_names[kind]);
            v9x_write_uint(key, snapshot.d3d.lock_kind[kind]);
        }
    }
    v9x_write_uint("TwoUnitBatches", snapshot.d3d.two_unit_batches);
    v9x_write_uint("TwoUnitDeclined", snapshot.d3d.two_unit_declined);
    v9x_write_uint("TwoUnitValidateRefused",
                   snapshot.d3d.two_unit_validate_refused);
    v9x_write_uint("Ps11KernelsBuilt", snapshot.d3d.ps11_kernels_built);
    v9x_write_uint("Ps11KernelsRefused", snapshot.d3d.ps11_kernels_refused);
    v9x_write_uint("Ps11TrianglesDropped",
                   snapshot.d3d.ps11_triangles_dropped);
    v9x_write_uint("Ps11Fogged", snapshot.d3d.ps11_fogged);
    v9x_write_uint("AlphaDiffuseDraws", snapshot.d3d.alpha_diffuse_draws);
    /* The state census, a line per used slot: Census<nn><Field>; the key's
     * bits are in d3d_state.h, v9x_d3d_state_census_key. */
    {
        static const char * const fields[14] = {
            "Key", "Count", "FogColor", "Diffuse", "Specular", "TexRMask",
            "TexAMask", "SpecularOr", "Tu", "Tv", "TexSize", "Texel",
            "SpecularMax", "SpecularReddest"
        };
        char key[32];
        DWORD slot;
        DWORD field;
        DWORD value;

        for (slot = 0ul; slot < V9X_D3D_STATE_CENSUS_SLOTS; ++slot) {
            if (snapshot.d3d.census_count[slot] == 0ul) {
                continue;
            }
            for (field = 0ul; field < 14ul; ++field) {
                switch (field) {
                case 0ul: value = snapshot.d3d.census_key[slot]; break;
                case 1ul: value = snapshot.d3d.census_count[slot]; break;
                case 2ul: value = snapshot.d3d.census_fog_color[slot]; break;
                case 3ul: value = snapshot.d3d.census_diffuse[slot]; break;
                case 4ul: value = snapshot.d3d.census_specular[slot]; break;
                case 5ul: value = snapshot.d3d.census_texture_rmask[slot];
                          break;
                case 6ul: value = snapshot.d3d.census_texture_amask[slot];
                          break;
                case 7ul: value = snapshot.d3d.census_specular_or[slot];
                          break;
                case 8ul: value = snapshot.d3d.census_tu[slot]; break;
                case 9ul: value = snapshot.d3d.census_tv[slot]; break;
                case 10ul: value = snapshot.d3d.census_texture_size[slot];
                           break;
                case 11ul: value = snapshot.d3d.census_texel[slot]; break;
                case 12ul: value = snapshot.d3d.census_specular_max[slot];
                           break;
                default:  value = snapshot.d3d.census_specular_reddest[slot];
                          break;
                }
                wsprintfA(key, "Census%02lu%s", slot, fields[field]);
                if (field == 1ul) {
                    v9x_write_uint(key, value);
                } else {
                    v9x_write_hex(key, value);
                }
            }
        }
        v9x_write_uint("CensusOverflow", snapshot.d3d.census_overflow);
    }
    v9x_write_uint("I9xxVertexRefusedXy", snapshot.d3d.i9xx_vertex_refused_xy);
    v9x_write_uint("I9xxVertexRefusedZ", snapshot.d3d.i9xx_vertex_refused_z);
    v9x_write_uint("I9xxVertexRefusedRhw",
                   snapshot.d3d.i9xx_vertex_refused_rhw);
    v9x_write_uint("I9xxVertexRefusedUv", snapshot.d3d.i9xx_vertex_refused_uv);
    v9x_write_uint("I9xxVertexRefusedCheckLast",
                   snapshot.d3d.i9xx_vertex_refused_check_last);
    v9x_write_hex("I9xxVertexRefusedX", snapshot.d3d.i9xx_vertex_refused_last[0]);
    v9x_write_hex("I9xxVertexRefusedY", snapshot.d3d.i9xx_vertex_refused_last[1]);
    v9x_write_hex("I9xxVertexRefusedZBits",
                  snapshot.d3d.i9xx_vertex_refused_last[2]);
    v9x_write_hex("I9xxVertexRefusedRhwBits",
                  snapshot.d3d.i9xx_vertex_refused_last[3]);
    v9x_write_uint("I9xxUvZeroed", snapshot.d3d.i9xx_uv_zeroed);
    v9x_write_uint("I9xxGuardCut", snapshot.d3d.i9xx_guard_cut);
    v9x_write_uint("I9xxGuardDropped", snapshot.d3d.i9xx_guard_dropped);
    v9x_write_uint("I9xxZEdged", snapshot.d3d.i9xx_z_edged);
    v9x_write_uint("FlipUnsyncedHeld", snapshot.d3d.flip_unsynced_held);
    v9x_write_hex("FlipStrideLast", snapshot.d3d.flip_stride_last);
    v9x_write_hex("FlipDspCntrLast", snapshot.d3d.flip_dspcntr_last);
    v9x_write_hex("FlipPipeSrcLast", snapshot.d3d.flip_pipesrc_last);
    v9x_write_hex("DrawsPitchLast", snapshot.d3d.draws_pitch_last);
    v9x_write_hex("DrawsExtentLast", snapshot.d3d.draws_extent_last);
    v9x_write_uint("BreadcrumbSubmits", snapshot.d3d.breadcrumb_submits);
    v9x_write_uint("BreadcrumbLagPollsMax",
                   snapshot.d3d.breadcrumb_lag_polls_max);
    v9x_write_uint("BreadcrumbLagPollsTotal",
                   snapshot.d3d.breadcrumb_lag_polls_total);
    v9x_write_uint("BreadcrumbTimeouts", snapshot.d3d.breadcrumb_timeouts);
    v9x_write_hex("HwsPgaBefore", snapshot.d3d.hws_pga_before);
    v9x_write_hex("HwsPgaWritten", snapshot.d3d.hws_pga_written);
    v9x_write_hex("HwsPgaAfter", snapshot.d3d.hws_pga_after);
    v9x_write_uint("HwsCpuProbe", snapshot.d3d.hws_cpu_probe);
    v9x_write_hex("HwsValueLast", snapshot.d3d.hws_value_last);
    v9x_write_uint("BreadcrumbLate", snapshot.d3d.breadcrumb_late);
    v9x_write_uint("HwsSelfTest", snapshot.d3d.hws_selftest);
    v9x_write_uint("HwsSelfTestPolls", snapshot.d3d.hws_selftest_polls);
    v9x_write_uint("BreadcrumbOutstanding",
                   snapshot.d3d.breadcrumb_outstanding);
    v9x_write_uint("BreadcrumbAbandoned", snapshot.d3d.breadcrumb_abandoned);
    v9x_write_uint("RenderDrainWaits", snapshot.d3d.render_drain_waits);
    v9x_write_uint("RenderDrainStalls", snapshot.d3d.render_drain_stalls);
    v9x_write_uint("AsyncEnabled", snapshot.d3d.async_enabled);
    v9x_write_uint("AsyncSubmits", snapshot.d3d.async_submits);
    v9x_write_uint("RingSpaceWaits", snapshot.d3d.ring_space_waits);
    v9x_write_uint("RingSpacePollsTotal",
                   snapshot.d3d.ring_space_polls_total);
    v9x_write_uint("RingSpacePollsMax",
                   snapshot.d3d.ring_space_polls_max);
    v9x_write_uint("RingSpaceTimeouts", snapshot.d3d.ring_space_timeouts);
    v9x_write_uint("SyncSubmits", snapshot.d3d.sync_submits);
    v9x_write_hex("BreadcrumbObservedLast",
                  snapshot.d3d.breadcrumb_observed_last);
    v9x_write_hex("BreadcrumbIssuedLast",
                  snapshot.d3d.breadcrumb_issued_last);
    v9x_write_hex("TailLast", snapshot.d3d.tail_last);
    v9x_write_hex("ScanSampleOffset", snapshot.d3d.scan_sample_offset);
    v9x_write_uint("ScanSampleFrame", snapshot.d3d.scan_sample_frame);
    v9x_write_uint("ScanLayoutSamples", snapshot.d3d.scan_layout_samples);
    {
        DWORD index;
        char key[16];

        for (index = 0ul; index < 24ul; ++index) {
            if (snapshot.d3d.scan_reg_offset[index] == 0ul) {
                continue;
            }
            key[0] = 'S'; key[1] = 'c'; key[2] = 'a'; key[3] = 'n';
            key[4] = 'R'; key[5] = 'e'; key[6] = 'g';
            key[7] = (char)('0' + index / 10ul);
            key[8] = (char)('0' + index % 10ul);
            key[9] = 'O'; key[10] = 'f'; key[11] = 'f'; key[12] = '\0';
            v9x_write_hex(key, snapshot.d3d.scan_reg_offset[index]);
            key[9] = 'V'; key[10] = 'a'; key[11] = 'l'; key[12] = '\0';
            v9x_write_hex(key, snapshot.d3d.scan_reg_value[index]);
        }
    }
    v9x_write_live_display(&snapshot.engine);
    v9x_write_display_clocks(&snapshot.engine);
    v9x_write_ring_dump(&snapshot.engine, snapshot.fb.linear_base);
    /* Released only after the live read, so the window is read while the
     * session that published it is still open. */
    v9x_dd_release(dd_object);
    v9x_write_uint("D3dBlendSkipped", snapshot.d3d.blend_skipped);
    v9x_write_hex("D3dBlendLastPair", snapshot.d3d.blend_last_pair);
    v9x_write_uint("D3dColorKeySets", snapshot.d3d.color_key_sets);
    v9x_write_hex("D3dColorKeyRaw0", snapshot.d3d.color_key_raw[0]);
    v9x_write_hex("D3dColorKeyRaw1", snapshot.d3d.color_key_raw[1]);
    v9x_write_hex("D3dColorKeyRaw2", snapshot.d3d.color_key_raw[2]);
    v9x_write_hex("D3dColorKeyRaw3", snapshot.d3d.color_key_raw[3]);
    v9x_write_hex("D3dColorKeyRaw4", snapshot.d3d.color_key_raw[4]);
    v9x_write_hex("D3dColorKeyRaw5", snapshot.d3d.color_key_raw[5]);
    v9x_write_uint("D3dColorKeyDraws", snapshot.d3d.color_key_draws);
    v9x_write_uint("D3dColorKeyRewrites", snapshot.d3d.color_key_rewrites);
    v9x_write_uint("D3dLclTailCaptures", snapshot.d3d.lcl_tail_captures);
    v9x_write_uint("D3dTextureRefusedOther",
                   snapshot.d3d.texture_refused_other);
    v9x_write_hex("D3dTextureLastOffset", snapshot.d3d.texture_last_offset);
    v9x_write_uint("D3dTextureLastSize", snapshot.d3d.texture_last_size);
    v9x_write_hex("D3dTextureLastCaps", snapshot.d3d.texture_last_caps);
    v9x_write_hex("D3dTextureLastTexels", snapshot.d3d.texture_last_texels);
    v9x_write_uint("D3dTextureGreenDraws", snapshot.d3d.texture_green_draws);
    v9x_write_uint("D3dTextureAlphaDraws", snapshot.d3d.texture_alpha_draws);
    v9x_write_uint("D3dTextureTableFull", snapshot.d3d.texture_table_full);
    v9x_write_uint("D3dTextureRefusedSysmem",
                   snapshot.d3d.texture_refused_sysmem);
    v9x_write_uint("D3dTextureRefusedNoCap",
                   snapshot.d3d.texture_refused_nocap);
    v9x_write_uint("D3dTextureRefusedBounds",
                   snapshot.d3d.texture_refused_bounds);
    v9x_write_hex("D3dTextureRefusedCaps", snapshot.d3d.texture_refused_caps);
    v9x_write_hex("D3dTextureRefusedVidMem",
                  snapshot.d3d.texture_refused_vidmem);
    v9x_write_uint("D3dDoneSeen", snapshot.d3d.done_seen);
    v9x_write_uint("D3dDoneMissing", snapshot.d3d.done_missing);
    v9x_write_uint("D3dDoneSkipped", snapshot.d3d.done_skipped);
    /*
     * The command-word census. One row per distinct S3D command word the run
     * used, with the texture-size field masked out of the key and carried in
     * SizeMask instead. Read it beside a picture: the bits of a word say what
     * state produced the draws that look wrong.
     */
    v9x_write_uint("CensusSlots", snapshot.census.slots_used);
    v9x_write_uint("CensusOverflow", snapshot.census.overflow);
    {
        DWORD census_index;
        char census_name[24];

        for (census_index = 0ul; census_index < snapshot.census.slots_used &&
                                 census_index < (DWORD)V9X_D3D_CENSUS_SLOTS;
             ++census_index) {
            const V9X_D3D_CENSUS_ENTRY *entry =
                &snapshot.census.entries[census_index];

            v9x_census_name(census_name, census_index, "Cmd");
            v9x_write_hex(census_name, entry->command);
            v9x_census_name(census_name, census_index, "Draws");
            v9x_write_uint(census_name, entry->draws);
            v9x_census_name(census_name, census_index, "SizeMask");
            v9x_write_hex(census_name, entry->size_mask);
            v9x_census_name(census_name, census_index, "TexOffset");
            v9x_write_hex(census_name, entry->tex_offset);
            v9x_census_name(census_name, census_index, "TexCaps");
            v9x_write_hex(census_name, entry->tex_caps);
        }
    }
    {
        DWORD tail_index;
        char tail_name[16];

        for (tail_index = 0ul; tail_index < 16ul; ++tail_index) {
            tail_name[0] = 'D'; tail_name[1] = '3'; tail_name[2] = 'd';
            tail_name[3] = 'L'; tail_name[4] = 'c'; tail_name[5] = 'l';
            tail_name[6] = 'T'; tail_name[7] = 'a'; tail_name[8] = 'i';
            tail_name[9] = 'l';
            tail_name[10] = (char)('0' + (tail_index / 10ul));
            tail_name[11] = (char)('0' + (tail_index % 10ul));
            tail_name[12] = 0;
            v9x_write_hex(tail_name, snapshot.d3d.lcl_tail_raw[tail_index]);
        }
    }
    v9x_write_uint("D3dDepthReject", snapshot.d3d.depth_reject);
    v9x_write_text("D3dDepthRejectName",
                   v9x_depth_reject_name(snapshot.d3d.depth_reject));
    v9x_write_hex("D3dDepthCaps", snapshot.d3d.depth_caps);
    v9x_write_hex("D3dDepthOffset", snapshot.d3d.depth_offset);
    v9x_write_uint("D3dDepthPitch", snapshot.d3d.depth_pitch);
    /* The render target as the engine last programmed it - DEST_BASE and the
     * high half of DEST_SRC_STRIDE - so it can be held against the surface's
     * own address and pitch. */
    v9x_write_hex("D3dTargetOffset", snapshot.d3d.target_offset);
    v9x_write_uint("VirgeDrawsFlipPending",
                   snapshot.d3d.virge_draws_flip_pending);
    v9x_write_uint("DrawsIntoPresented", snapshot.d3d.draws_into_presented);
    v9x_write_uint("FlipDoneFirstPoll", snapshot.d3d.flip_done_first_poll);
    v9x_write_uint("FlipArmedInBlank", snapshot.d3d.flip_armed_in_blank);
    v9x_write_uint("VblankSamples", snapshot.d3d.vblank_samples);
    v9x_write_uint("VblankInBlank", snapshot.d3d.vblank_in_blank);
    v9x_write_hex("Ecoskpd", snapshot.d3d.ecoskpd);
    v9x_write_uint("FlipIssueLineLast", snapshot.d3d.flip_issue_line_last);
    v9x_write_uint("FlipIssueLineMin", snapshot.d3d.flip_issue_line_min);
    v9x_write_uint("FlipIssueLineMax", snapshot.d3d.flip_issue_line_max);
    v9x_write_uint("FlipIssueVactive", snapshot.d3d.flip_issue_vactive);
    v9x_write_uint("FlipIssueDeltaLast", snapshot.d3d.flip_issue_delta_last);
    v9x_write_uint("FlipIssueDeltaMax", snapshot.d3d.flip_issue_delta_max);
    v9x_write_hex("PipestatAOr", snapshot.d3d.pipestat_a_or);
    v9x_write_hex("PipestatBOr", snapshot.d3d.pipestat_b_or);
    v9x_write_hex("PipestatAFirst", snapshot.d3d.pipestat_a_first);
    v9x_write_hex("PipestatBFirst", snapshot.d3d.pipestat_b_first);
    v9x_write_uint("PipestatCleared", snapshot.d3d.pipestat_cleared);
    v9x_write_hex("FwBlc", snapshot.d3d.fw_blc);
    v9x_write_hex("FwBlc2", snapshot.d3d.fw_blc2);
    v9x_write_hex("FwBlcSelf", snapshot.d3d.fw_blc_self);
    /*
     * The per-mode watermark log. Written flat rather than through a name
     * assembler: four entries of four fields is few enough to spell out,
     * and each line reads as one mode's answer.
     */
    v9x_write_uint("WmLogCount", snapshot.d3d.wm_log_count);
    v9x_write_uint("WmWrites", snapshot.d3d.wm_writes);
    v9x_write_hex("WmWritten", snapshot.d3d.wm_written);
    v9x_write_uint("DrawsNoHandle", snapshot.d3d.draws_no_handle);
    v9x_write_uint("DrawsHandleUnresolved",
                   snapshot.d3d.draws_handle_unresolved);
    v9x_write_uint("NoHandleBlendOff", snapshot.d3d.no_handle_blend_off);
    v9x_write_uint("NoHandleBlendModulate",
                   snapshot.d3d.no_handle_blend_modulate);
    v9x_write_uint("NoHandleBlendOther", snapshot.d3d.no_handle_blend_other);
    v9x_write_uint("NoHandleWithUv", snapshot.d3d.no_handle_with_uv);
    v9x_write_uint("NoHandleWhite", snapshot.d3d.no_handle_white);
    v9x_write_hex("NoHandleLastState", snapshot.d3d.no_handle_last_state);
    v9x_write_hex("NoHandleLastColor", snapshot.d3d.no_handle_last_color);
    v9x_write_uint("RenderStateDropped", snapshot.d3d.render_state_dropped);
    v9x_write_uint("TextureHandleSets", snapshot.d3d.texture_handle_sets);
    v9x_write_hex("TextureHandleLast", snapshot.d3d.texture_handle_last);
    v9x_write_hex("FilterMagSeen", snapshot.d3d.filter_mag_seen);
    v9x_write_hex("FilterMinSeen", snapshot.d3d.filter_min_seen);
    v9x_write_uint("DrawsMagLinear", snapshot.d3d.draws_mag_linear);
    v9x_write_uint("DrawsMinLinear", snapshot.d3d.draws_min_linear);
    v9x_write_uint("StateDropReason", snapshot.d3d.state_drop_reason);
    v9x_write_hex("StateDropContext", snapshot.d3d.state_drop_context);
    v9x_write_uint("StateDropCount", snapshot.d3d.state_drop_count);
    v9x_write_hex("StateDropOffset", snapshot.d3d.state_drop_offset);
    v9x_write_hex("StateDropHandle", snapshot.d3d.state_drop_handle);
    v9x_write_uint("BltFlipLogCount", snapshot.d3d.blt_flip_log_count);
    {
        DWORD index;

        for (index = 0ul; index < (DWORD)V9X_D3D_BLT_FLIP_LOG; ++index) {
            char key[32];
            const V9X_D3D_BLT_FLIP_RECORD *record =
                &snapshot.d3d.blt_flip_log[index];

            wsprintf(key, "BltFlip%02luSeq", index);
            v9x_write_uint(key, record->sequence);
            wsprintf(key, "BltFlip%02luOp", index);
            v9x_write_uint(key, record->operation);
            wsprintf(key, "BltFlip%02luOutcome", index);
            v9x_write_uint(key, record->outcome);
            wsprintf(key, "BltFlip%02luDest", index);
            v9x_write_hex(key, record->destination);
            wsprintf(key, "BltFlip%02luSource", index);
            v9x_write_hex(key, record->source);
            wsprintf(key, "BltFlip%02luRetiring", index);
            v9x_write_hex(key, record->retiring);
            wsprintf(key, "BltFlip%02luPending", index);
            v9x_write_hex(key, record->pending);
        }
    }
    v9x_write_uint("DriverInfoCalls", snapshot.d3d.driver_info_calls);
    v9x_write_uint("DriverInfoDeclined", snapshot.d3d.driver_info_declined);
    v9x_write_hex("DriverInfoLast", snapshot.d3d.driver_info_last);
    v9x_write_uint("DriverInfoGuidCount",
                   snapshot.d3d.driver_info_guid_count);
    {
        DWORD guid;
        char key[32];

        for (guid = 0ul; guid < 16ul &&
                         guid < snapshot.d3d.driver_info_guid_count; ++guid) {
            wsprintf(key, "DriverInfoGuid%02u", (unsigned)guid);
            v9x_write_hex(key, snapshot.d3d.driver_info_guids[guid]);
        }
    }
    /* DrawPrimitives2 (DDI 6); d3d_dp2.h. Dp2Ops0/1 are one bit per
     * D3DHAL_DP2OPERATION value consumed. */
    v9x_write_uint("Dp2Callbacks3Served",
                   snapshot.d3d.dp2_callbacks3_served);
    v9x_write_uint("Dp2ZFormatsServed", snapshot.d3d.dp2_zformats_served);
    v9x_write_uint("Dp2Calls", snapshot.d3d.dp2_calls);
    v9x_write_hex("Dp2FlagsSeen", snapshot.d3d.dp2_flags_seen);
    v9x_write_uint("Dp2Records", snapshot.d3d.dp2_records);
    v9x_write_uint("Dp2Triangles", snapshot.d3d.dp2_triangles);
    v9x_write_uint("Dp2States", snapshot.d3d.dp2_states);
    v9x_write_uint("Dp2StageStates", snapshot.d3d.dp2_stage_states);
    v9x_write_uint("Dp2Undrawn", snapshot.d3d.dp2_undrawn);
    v9x_write_hex("Dp2Ops0", snapshot.d3d.dp2_ops_seen[0]);
    v9x_write_hex("Dp2Ops1", snapshot.d3d.dp2_ops_seen[1]);
    v9x_write_uint("Dp2Unparsed", snapshot.d3d.dp2_unparsed);
    v9x_write_uint("Dp2UnparsedOpLast", snapshot.d3d.dp2_unparsed_op_last);
    v9x_write_uint("Dp2Malformed", snapshot.d3d.dp2_malformed);
    v9x_write_uint("Dp2MalformedOpLast",
                   snapshot.d3d.dp2_malformed_op_last);
    v9x_write_uint("Dp2RefusedFvf", snapshot.d3d.dp2_refused_fvf);
    v9x_write_hex("Dp2FvfLast", snapshot.d3d.dp2_fvf_last);
    v9x_write_uint("Dp2RefusedBuffers", snapshot.d3d.dp2_refused_buffers);
    v9x_write_uint("Dp2Stage0Approximated",
                   snapshot.d3d.dp2_stage0_approximated);
    v9x_write_uint("Dp2Stage1States", snapshot.d3d.dp2_stage1_states);
    v9x_write_uint("Dp2Clear2Calls", snapshot.d3d.dp2_clear2_calls);
    v9x_write_uint("Dp2Clear2Refused", snapshot.d3d.dp2_clear2_refused);
    v9x_write_uint("Dp2ParsedByRuntime", snapshot.d3d.dp2_parsed_by_runtime);
    v9x_write_uint("Dp2FlushesExternal", snapshot.d3d.dp2_flushes_external);
    v9x_write_uint("Dp2SettleFlushes", snapshot.d3d.dp2_settle_flushes);
    v9x_write_hex("Dp2SettleRs0", snapshot.d3d.dp2_settle_rs_mask[0]);
    v9x_write_hex("Dp2SettleRs1", snapshot.d3d.dp2_settle_rs_mask[1]);
    v9x_write_hex("Dp2SettleTss", snapshot.d3d.dp2_settle_tss_mask);
    v9x_write_uint("Dp2ConvertedCalls", snapshot.d3d.dp2_converted_calls);
    v9x_write_uint("Dp2Clear2EngineDepth",
                   snapshot.d3d.dp2_clear2_engine_depth);
    v9x_write_uint("Dp2Clear2EngineColor",
                   snapshot.d3d.dp2_clear2_engine_color);
    /* Refused blend pairs, key (src << 16) | (dst << 8) | textured. */
    {
        static char key_name[] = "BlendRefusedKey0";
        static char count_name[] = "BlendRefusedCount0";
        unsigned int slot;

        for (slot = 0u; slot < V9X_D3D_BLEND_REFUSED_SLOTS; ++slot) {
            if (snapshot.d3d.blend_refused_count[slot] == 0ul) {
                break;
            }
            key_name[sizeof(key_name) - 2u] = (char)('0' + slot);
            count_name[sizeof(count_name) - 2u] = (char)('0' + slot);
            v9x_write_hex(key_name, snapshot.d3d.blend_refused_key[slot]);
            v9x_write_uint(count_name,
                           snapshot.d3d.blend_refused_count[slot]);
        }
    }
    v9x_write_uint("BlendRefusedOverflow",
                   snapshot.d3d.blend_refused_overflow);
    v9x_write_uint("MgaSetupRefusedVertex",
                   snapshot.d3d.mga_setup_refused[V9X_D3D_MGA_SETUP_VERTEX]);
    v9x_write_uint("MgaSetupRefusedRhw",
                   snapshot.d3d.mga_setup_refused[V9X_D3D_MGA_SETUP_RHW]);
    v9x_write_uint("MgaSetupRefusedSplit",
                   snapshot.d3d.mga_setup_refused[V9X_D3D_MGA_SETUP_SPLIT]);
    v9x_write_uint("MgaSetupRefusedBuild",
                   snapshot.d3d.mga_setup_refused[V9X_D3D_MGA_SETUP_BUILD]);
    v9x_write_uint("MgaTexRefusedSurface",
                   snapshot.d3d.mga_texture_refused[V9X_D3D_MGA_TEXREF_SURFACE]);
    v9x_write_uint("MgaTexRefusedFormat",
                   snapshot.d3d.mga_texture_refused[V9X_D3D_MGA_TEXREF_FORMAT]);
    v9x_write_uint("MgaTexRefusedPlace",
                   snapshot.d3d.mga_texture_refused[V9X_D3D_MGA_TEXREF_PLACE]);
    v9x_write_uint("MgaTexRefusedSize",
                   snapshot.d3d.mga_texture_refused[V9X_D3D_MGA_TEXREF_SIZE]);
    v9x_write_uint("MgaTexRefusedPitch",
                   snapshot.d3d.mga_texture_refused[V9X_D3D_MGA_TEXREF_PITCH]);
    v9x_write_uint("MgaTexRefusedLastBits",
                   snapshot.d3d.mga_texture_refused_last_bits);
    v9x_write_hex("MgaTexRefusedLastAlpha",
                  snapshot.d3d.mga_texture_refused_last_alpha);
    v9x_write_hex("MgaTexRefusedLastSize",
                  snapshot.d3d.mga_texture_refused_last_size);
    v9x_write_uint("MgaTexRefusedLastPitch",
                   snapshot.d3d.mga_texture_refused_last_pitch);
    v9x_write_hex("MgaTexRefusedLastVidMem",
                  snapshot.d3d.mga_texture_refused_last_vidmem);
    v9x_write_hex("MgaTexRefusedLastFlags",
                  snapshot.d3d.mga_texture_refused_last_flags);
    v9x_write_hex("MgaTexRefusedLastGlobal",
                  snapshot.d3d.mga_texture_refused_last_global);
    v9x_write_hex("FbLinearBase", snapshot.fb.linear_base);
    v9x_write_watch(&snapshot.d3d.watch);
    v9x_write_uint("AlphaTestSets", snapshot.d3d.alpha_test_sets);
    v9x_write_hex("AlphaTestFuncSeen", snapshot.d3d.alpha_test_func_seen);
    v9x_write_hex("AlphaTestRefLast", snapshot.d3d.alpha_test_ref_last);
    v9x_write_uint("AlphaTestUnexpressed",
                   snapshot.d3d.alpha_test_unexpressed);
    v9x_write_uint("MipTreeAllocs", snapshot.d3d.mip_tree_allocs);
    v9x_write_uint("MipTreeFrees", snapshot.d3d.mip_tree_frees);
    v9x_write_uint("MipTreeDeclined", snapshot.d3d.mip_tree_declined);
    v9x_write_uint("MipTreeDeclinedLast",
                   snapshot.d3d.mip_tree_declined_last);
    v9x_write_hex("MipTreeLastOffset", snapshot.d3d.mip_tree_last_offset);
    v9x_write_hex("MipTreeLastShape", snapshot.d3d.mip_tree_last_shape);
    v9x_write_uint("MipDraws", snapshot.d3d.mip_draws);
    v9x_write_uint("ZPlaced", snapshot.d3d.z_placed);
    v9x_write_uint("ZPlacedPitch", snapshot.d3d.z_placed_pitch);
    v9x_write_uint("TexturePlaced", snapshot.d3d.texture_placed);
    v9x_write_uint("TexturePlacedBytes", snapshot.d3d.texture_placed_bytes);
    /* Clipped blits (2026-09-26): what the runtime's Blt requests carried. */
    v9x_write_uint("BltClipped", snapshot.d3d.blt_clipped);
    v9x_write_uint("BltClippedRectsMax", snapshot.d3d.blt_clipped_rects_max);
    v9x_write_uint("BltClippedRectsLast", snapshot.d3d.blt_clipped_rects_last);
    v9x_write_hex("BltClippedLastDest", snapshot.d3d.blt_clipped_last_dest);
    /* The Mach64 engine (2026-09-29): batches that reached the FIFO, the
     * features they used, and the last refusal's reasons. */
    v9x_write_uint("M64Draws", snapshot.d3d.m64_draws);
    v9x_write_uint("M64Triangles", snapshot.d3d.m64_triangles);
    v9x_write_uint("M64Degenerate", snapshot.d3d.m64_degenerate);
    v9x_write_uint("M64Refused", snapshot.d3d.m64_refused);
    v9x_write_uint("M64RefuseLast", snapshot.d3d.m64_refuse_last);
    v9x_write_uint("M64PolicyLast", snapshot.d3d.m64_policy_last);
    v9x_write_uint("M64TextureDraws", snapshot.d3d.m64_texture_draws);
    v9x_write_uint("M64DepthDraws", snapshot.d3d.m64_depth_draws);
    v9x_write_uint("M64BlendDraws", snapshot.d3d.m64_blend_draws);
    v9x_write_uint("M64FogDraws", snapshot.d3d.m64_fog_draws);
    v9x_write_uint("FogTableBatches", snapshot.d3d.fog_table_batches);
    v9x_write_uint("FogTableLastMode", snapshot.d3d.fog_table_last_mode);
    v9x_write_uint("M64FogDropped", snapshot.d3d.m64_fog_dropped);
    v9x_write_uint("M64FogDecal", snapshot.d3d.m64_fog_decal);
    v9x_write_hex("FogTableLastStart", snapshot.d3d.fog_table_last_start);
    v9x_write_hex("FogTableLastEnd", snapshot.d3d.fog_table_last_end);
    v9x_write_hex("FogTableLastDensity",
                  snapshot.d3d.fog_table_last_density);
    v9x_write_uint("M64Unrenderable", snapshot.d3d.m64_unrenderable);
    v9x_write_uint("R3dListCalls", snapshot.d3d.r3d_list_calls);
    v9x_write_uint("R3dListTrianglesIn",
                   snapshot.d3d.r3d_list_triangles_in);
    v9x_write_uint("R3dListCulled", snapshot.d3d.r3d_list_culled);
    v9x_write_uint("R3dListClipped", snapshot.d3d.r3d_list_clipped);
    v9x_write_uint("R3dListSinkBatches",
                   snapshot.d3d.r3d_list_sink_batches);
    v9x_write_uint("DpRecords", snapshot.d3d.dp_records);
    v9x_write_uint("DpRecordTriangles", snapshot.d3d.dp_record_triangles);
    v9x_write_uint("DpRecordRuns", snapshot.d3d.dp_record_runs);
    v9x_write_uint("DpRecordStateBreaks",
                   snapshot.d3d.dp_record_state_breaks);
    v9x_write_uint("DpStateRecords", snapshot.d3d.dp_state_records);
    v9x_write_uint("DpStateRecordsNoop", snapshot.d3d.dp_state_records_noop);
    v9x_write_uint("DpStateRecordsTexture",
                   snapshot.d3d.dp_state_records_texture);
    v9x_write_uint("DpRecordRunsNoopJoined",
                   snapshot.d3d.dp_record_runs_noop_joined);
    v9x_write_uint("FlipWaitCyclesLo", snapshot.d3d.flip_wait_cycles[0]);
    v9x_write_uint("FlipWaitCyclesHi", snapshot.d3d.flip_wait_cycles[1]);
    v9x_write_uint("FlipWaitCalls", snapshot.d3d.flip_wait_calls);
    v9x_write_uint("FlipIntervalCyclesLo",
                   snapshot.d3d.flip_interval_cycles[0]);
    v9x_write_uint("FlipIntervalCyclesHi",
                   snapshot.d3d.flip_interval_cycles[1]);
    v9x_write_uint("FlipIntervalCount", snapshot.d3d.flip_interval_count);
    v9x_write_uint("FlipIntervalMax", snapshot.d3d.flip_interval_max);
    {
        char key[24];
        DWORD reason;

        for (reason = 0ul; reason < 20ul; ++reason) {
            wsprintf(key, "M64Policy%02lu", reason);
            v9x_write_uint(key, snapshot.d3d.m64_policy_counts[reason]);
        }
    }
    v9x_write_hex("M64TexOpRefused", snapshot.d3d.m64_texop_refused_mask);
    v9x_write_uint("I9xxStateDwordsLo", snapshot.d3d.i9xx_state_dwords[0]);
    v9x_write_uint("I9xxStateDwordsHi", snapshot.d3d.i9xx_state_dwords[1]);
    v9x_write_uint("I9xxPrimDwordsLo", snapshot.d3d.i9xx_prim_dwords[0]);
    v9x_write_uint("I9xxPrimDwordsHi", snapshot.d3d.i9xx_prim_dwords[1]);
    v9x_write_uint("I9xxStateCompared", snapshot.d3d.i9xx_state_compared);
    v9x_write_uint("I9xxStateRepeats", snapshot.d3d.i9xx_state_repeats);
    v9x_write_uint("I9xxStateChangedDwords",
                   snapshot.d3d.i9xx_state_changed_dwords);
    v9x_write_uint("R3dDrawCyclesLo", snapshot.d3d.r3d_draw_cycles[0]);
    v9x_write_uint("R3dDrawCyclesHi", snapshot.d3d.r3d_draw_cycles[1]);
    v9x_write_uint("R3dDrawCalls", snapshot.d3d.r3d_draw_calls);
    v9x_write_hex("M64AddressRefused",
                  snapshot.d3d.m64_address_refused_mask);
    v9x_write_hex("M64AddressRefusedSize",
                  snapshot.d3d.m64_address_refused_last_size);
    v9x_write_hex("M64ShapeRefusedSize",
                  snapshot.d3d.m64_shape_refused_last_size);
    v9x_write_hex("AddressSeen", snapshot.d3d.address_seen[0]);
    v9x_write_hex("AddressSeenU", snapshot.d3d.address_seen[1]);
    v9x_write_hex("AddressSeenV", snapshot.d3d.address_seen[2]);
    v9x_write_uint("RingPlanInvalid", snapshot.d3d.ring_plan_invalid);
    v9x_write_hex("RingPlanInvalidHead",
                  snapshot.d3d.ring_plan_invalid_head);
    v9x_write_hex("RingPlanInvalidTail",
                  snapshot.d3d.ring_plan_invalid_tail);
    v9x_write_hex("RingOccupiedMax", snapshot.d3d.ring_occupied_max);
    {
        static const char *const stage_names[9] = {
            "R2SkipSplit", "R2SkipSetup", "R2SkipTrapSplit",
            "R2SkipCapacity", "R2SkipColor", "R2SkipAlpha", "R2SkipDepth",
            "R2SkipTexture", "R2SkipTrap"
        };
        char name[24];
        DWORD k;

        for (k = 0ul; k < 9ul; ++k) {
            v9x_write_uint(stage_names[k], snapshot.d3d.r2_piece_skipped[k]);
        }
        for (k = 0ul; k < 17ul; ++k) {
            name[0] = 'R';
            name[1] = '2';
            name[2] = 'L';
            name[3] = 'a';
            name[4] = 's';
            name[5] = 't';
            name[6] = (char)('0' + k / 10ul);
            name[7] = (char)('0' + k % 10ul);
            name[8] = '\0';
            v9x_write_hex(name, snapshot.d3d.r2_piece_last[k]);
        }
    }
    {
        /* Names follow V9X_R2_COST_* and V9X_R2_WORK_*. */
        static const char *const cost_names[8] = {
            "R2CyclesPrepareLo", "R2CyclesPrepareHi",
            "R2CyclesSplitLo", "R2CyclesSplitHi",
            "R2CyclesBuildLo", "R2CyclesBuildHi",
            "R2CyclesEmitLo", "R2CyclesEmitHi"
        };
        static const char *const work_names[6] = {
            "R2Batches", "R2Pieces", "R2Writes", "R2FifoReads", "R2Pixels",
            "R2Traps"
        };
        DWORD k;

        for (k = 0ul; k < 8ul; ++k) {
            v9x_write_hex(cost_names[k], snapshot.d3d.r2_cycles[k]);
        }
        for (k = 0ul; k < 6ul; ++k) {
            v9x_write_uint(work_names[k], snapshot.d3d.r2_work[k]);
        }
    }
    {
        /* Names follow V9X_R2_SURFACE_*. */
        static const char *const surface_names[7] = {
            "R2SurfaceCalls", "R2SurfaceSingle", "R2SurfaceChain",
            "R2SurfaceNoShape", "R2SurfaceNoLevel", "R2SurfaceNoPlace",
            "R2SurfaceMipAlone"
        };
        DWORD k;

        for (k = 0ul; k < 7ul; ++k) {
            v9x_write_uint(surface_names[k], snapshot.d3d.r2_surface[k]);
        }
        v9x_write_hex("R2SurfaceLastRefused",
                      snapshot.d3d.r2_surface[V9X_R2_SURFACE_LAST_REFUSED]);
    }
    /* The alpha test: the last refusal, packed as V9X_R2_ALPHA_* says,
     * and the 4444 rewrites. */
    v9x_write_hex("R2AlphaLastTest",
                  snapshot.d3d.r2_alpha[V9X_R2_ALPHA_LAST_TEST]);
    v9x_write_hex("R2AlphaLastBlend",
                  snapshot.d3d.r2_alpha[V9X_R2_ALPHA_LAST_BLEND]);
    v9x_write_hex("R2AlphaLastFilter",
                  snapshot.d3d.r2_alpha[V9X_R2_ALPHA_LAST_FILTER]);
    v9x_write_uint("R2AlphaRefusedUnblended",
                   snapshot.d3d.r2_alpha[V9X_R2_ALPHA_REFUSED_UNBLENDED]);
    v9x_write_uint("R2AlphaRewrites",
                   snapshot.d3d.r2_alpha[V9X_R2_ALPHA_REWRITES]);
    v9x_write_uint("R2AlphaRewriteFailed",
                   snapshot.d3d.r2_alpha[V9X_R2_ALPHA_REWRITE_FAILED]);
    {
        char key[24];
        DWORD reason;

        for (reason = 0ul; reason < 20ul; ++reason) {
            wsprintf(key, "M64AcceptPolicy%02lu", reason);
            v9x_write_uint(key, snapshot.d3d.m64_accept_policy[reason]);
        }
    }
    /* The Win16 mutex measurement (2026-09-26): what _ConfirmWin16Lock
     * answered at each callback entry. Names match V9X_WIN16_SITE_*. */
    v9x_write_hex("Win16Resolved", snapshot.d3d.win16_resolved);
    {
        static const char *site_names[V9X_WIN16_SITE_COUNT] = {
            "Blt", "Lock", "CreateSurface", "D3dDrawPrims", "Flip",
            "DestroySurface", "D3dDrawOne", "D3dDrawIndexed",
            "D3dRenderPrim" };
        char key[48];
        DWORD site;

        for (site = 0ul; site < V9X_WIN16_SITE_COUNT; ++site) {
            wsprintf(key, "Win16%sCalls", site_names[site]);
            v9x_write_uint(key, snapshot.d3d.win16_calls[site]);
            wsprintf(key, "Win16%sHeld", site_names[site]);
            v9x_write_uint(key, snapshot.d3d.win16_held[site]);
            wsprintf(key, "Win16%sUnheld", site_names[site]);
            v9x_write_uint(key, snapshot.d3d.win16_unheld[site]);
            wsprintf(key, "Win16%sDepthMax", site_names[site]);
            v9x_write_uint(key, snapshot.d3d.win16_depth_max[site]);
            wsprintf(key, "Win16%sLast", site_names[site]);
            v9x_write_hex(key, snapshot.d3d.win16_last[site]);
        }
    }
    /* The timing buckets as raw TSC pairs and call counts, with the two
     * calibration readings; the host converts, so this tool assumes no
     * clock rate. Names match V9X_TIME_* in ddhal_internal.h. */
    {
        static const char *time_names[12] = {
            "D3dCalls", "EngineDraw", "Decode", "RingWrite", "RingWait",
            "RenderDrain", "Flip", "Lock", "BltCopy", "BltFill",
            "CreateSurface", "LockHeld" };
        char key[48];
        DWORD bucket;

        for (bucket = 0ul; bucket < 12ul; ++bucket) {
            wsprintf(key, "Time%sCyclesLo", time_names[bucket]);
            v9x_write_hex(key, snapshot.d3d.time_cycles[bucket * 2ul]);
            wsprintf(key, "Time%sCyclesHi", time_names[bucket]);
            v9x_write_hex(key, snapshot.d3d.time_cycles[bucket * 2ul + 1ul]);
            wsprintf(key, "Time%sCalls", time_names[bucket]);
            v9x_write_uint(key, snapshot.d3d.time_calls[bucket]);
        }
        v9x_write_hex("TimeTscFirstLo", snapshot.d3d.time_tsc_first[0]);
        v9x_write_hex("TimeTscFirstHi", snapshot.d3d.time_tsc_first[1]);
        v9x_write_uint("TimeTickFirst", snapshot.d3d.time_tick_first);
        v9x_write_hex("TimeTscLastLo", snapshot.d3d.time_tsc_last[0]);
        v9x_write_hex("TimeTscLastHi", snapshot.d3d.time_tsc_last[1]);
        v9x_write_uint("TimeTickLast", snapshot.d3d.time_tick_last);
        /* The head wait by batch shape: triangle-count class t by area
         * class a, as in V9X_D3D_DIAGNOSTICS.batch_cells. */
        for (bucket = 0ul; bucket < 36ul; ++bucket) {
            wsprintf(key, "BatchT%uA%uCyclesLo", (unsigned)(bucket / 6ul),
                     (unsigned)(bucket % 6ul));
            v9x_write_hex(key, snapshot.d3d.batch_cells[bucket * 3ul]);
            wsprintf(key, "BatchT%uA%uCyclesHi", (unsigned)(bucket / 6ul),
                     (unsigned)(bucket % 6ul));
            v9x_write_hex(key, snapshot.d3d.batch_cells[bucket * 3ul + 1ul]);
            wsprintf(key, "BatchT%uA%uCalls", (unsigned)(bucket / 6ul),
                     (unsigned)(bucket % 6ul));
            v9x_write_uint(key, snapshot.d3d.batch_cells[bucket * 3ul + 2ul]);
        }
    }
    v9x_write_uint("WmDeclined", snapshot.d3d.wm_declined);
    v9x_write_uint("BltEngineFlipPending",
                   snapshot.d3d.blt_engine_flip_pending);
    v9x_write_hex("BltEngineFlipLastDest",
                  snapshot.d3d.blt_engine_flip_last_dest);
    v9x_write_hex("D3dPidFirst", snapshot.d3d.d3d_pid_first);
    v9x_write_hex("D3dPidLast", snapshot.d3d.d3d_pid_last);
    v9x_write_uint("D3dPidDistinct", snapshot.d3d.d3d_pid_distinct);
    v9x_write_uint("StateMaxCount", snapshot.d3d.state_max_count);
    v9x_write_uint("StateClamped", snapshot.d3d.state_clamped);
    v9x_write_uint("StateClampedCount", snapshot.d3d.state_clamped_count);
    v9x_write_uint("StateExeBytesLast", snapshot.d3d.state_exe_bytes_last);
    v9x_write_uint("UptimeDriverInit", snapshot.d3d.uptime_driver_init);
    v9x_write_uint("UptimeFirstD3d", snapshot.d3d.uptime_first_d3d);
    v9x_write_uint("UptimeFirstFlip", snapshot.d3d.uptime_first_flip);
    v9x_write_uint("MipGapShape", snapshot.d3d.mip_gap_shape);
    v9x_write_uint("MipGapOffset", snapshot.d3d.mip_gap_offset);
    v9x_write_uint("MipGapBounds", snapshot.d3d.mip_gap_bounds);
    v9x_write_hex("MipGapExpected", snapshot.d3d.mip_gap_expected);
    v9x_write_hex("MipGapActual", snapshot.d3d.mip_gap_actual);
    v9x_write_uint("MipLevelsMax", snapshot.d3d.mip_levels_max);
    v9x_write_uint("IndexedCalls", snapshot.d3d.indexed_calls);
    v9x_write_uint("IndexedDrawn", snapshot.d3d.indexed_drawn);
    v9x_write_uint("IndexedRefusedShape",
                   snapshot.d3d.indexed_refused_shape);
    v9x_write_uint("IndexedRefusedIndex",
                   snapshot.d3d.indexed_refused_index);
    v9x_write_uint("IndexedTriangles", snapshot.d3d.indexed_triangles);
    v9x_write_hex("IndexedPrimTypeSeen", snapshot.d3d.indexed_primtype_seen);
    v9x_write_hex("IndexedVertTypeSeen",
                  snapshot.d3d.indexed_vertextype_seen);
    v9x_write_uint("IndexedRefusedPrimType",
                   snapshot.d3d.indexed_refused_primtype);
    v9x_write_uint("IndexedRefusedVertType",
                   snapshot.d3d.indexed_refused_vertextype);
    v9x_write_uint("IndexedRefusedCount",
                   snapshot.d3d.indexed_refused_count);
    v9x_write_uint("IndexedRefusedNull", snapshot.d3d.indexed_refused_null);
    v9x_write_uint("OnePrimCalls", snapshot.d3d.oneprim_calls);
    v9x_write_uint("OnePrimDrawn", snapshot.d3d.oneprim_drawn);
    v9x_write_hex("OnePrimPrimTypeSeen", snapshot.d3d.oneprim_primtype_seen);
    v9x_write_hex("OnePrimVertTypeSeen",
                  snapshot.d3d.oneprim_vertextype_seen);
    v9x_write_uint("OnePrimRefusedPrimType",
                   snapshot.d3d.oneprim_refused_primtype);
    v9x_write_uint("OnePrimRefusedVertType",
                   snapshot.d3d.oneprim_refused_vertextype);
    v9x_write_uint("OnePrimRefusedCount",
                   snapshot.d3d.oneprim_refused_count);
    v9x_write_uint("OnePrimCountLast", snapshot.d3d.oneprim_count_last);
    v9x_write_uint("OnePrimTriangles", snapshot.d3d.oneprim_triangles);
    v9x_write_hex("DpPrimTypeSeen", snapshot.d3d.dp_primtype_seen);
    v9x_write_hex("DpVertTypeSeen", snapshot.d3d.dp_verttype_seen);
    v9x_write_uint("DpRefusedPrimType", snapshot.d3d.dp_refused_primtype);
    v9x_write_uint("DpRefusedVertType", snapshot.d3d.dp_refused_verttype);
    v9x_write_uint("DpRefusedCount", snapshot.d3d.dp_refused_count);
    v9x_write_uint("DpRefusedVerticesLast",
                   snapshot.d3d.dp_refused_vertices_last);
    v9x_write_uint("DpDrawnBeforeRefusal",
                   snapshot.d3d.dp_drawn_before_refusal);
    v9x_write_uint("TrianglesDeclined", snapshot.d3d.triangles_declined);
    v9x_write_uint("BatchesEngineRefused",
                   snapshot.d3d.batches_engine_refused);
    /* The flip-path frame grab: GrabStatus is V9X_D3D_IMAGE_* of the last
     * grab (1 written), and GrabSeq<n> and GrabOffset<n> say which flip
     * V9XGRAB<n>.BMP holds. */
    v9x_write_uint("GrabInterval", snapshot.d3d.frame_grab_interval);
    v9x_write_uint("GrabRemaining", snapshot.d3d.frame_grab_remaining);
    v9x_write_uint("GrabWritten", snapshot.d3d.frame_grab_written);
    v9x_write_uint("GrabStatus", snapshot.d3d.frame_grab_status);
    for (index = 0u; index < snapshot.d3d.frame_grab_written &&
                     index < V9X_D3D_FRAME_GRAB_FILES; ++index) {
        char key[24];

        wsprintfA(key, "GrabSeq%u", index);
        v9x_write_uint(key, snapshot.d3d.frame_grab_sequence[index]);
        wsprintfA(key, "GrabOffset%u", index);
        v9x_write_hex(key, snapshot.d3d.frame_grab_offset[index]);
    }
    v9x_write_uint("FrameCoverFrames", snapshot.d3d.frame_cover_frames);
    v9x_write_uint("FrameCoverRecords", snapshot.d3d.frame_cover_records);
    /* Anything but 1 (WRITTEN) means V9XFRAME.PPM is absent, stale or
     * truncated: 2 open failed, 3 write failed, 4 unsupported format,
     * 5 too wide. The sequence and offset identify which frame it holds. */
    v9x_write_uint("FrameImageStatus",
                   snapshot.d3d.frame_cover_image_status);
    v9x_write_uint("FrameImageAttempts",
                   snapshot.d3d.frame_cover_image_attempts);
    v9x_write_uint("FrameImageSeq",
                   snapshot.d3d.frame_cover_image_sequence);
    v9x_write_hex("FrameImageOffset",
                  snapshot.d3d.frame_cover_image_offset);
    v9x_write_uint("FrameImageSession",
                   snapshot.d3d.frame_cover_image_session);
    v9x_write_uint("FrameImageLastError",
                   snapshot.d3d.frame_cover_image_last_error);
    v9x_write_uint("FrameCoverSession", snapshot.d3d.frame_cover_session);
    v9x_write_uint("FrameCoverRequest", snapshot.d3d.frame_cover_request);
    /* Where the draws went, as a set. A last value sampled after teardown
     * cannot tell a run's behaviour from its shutdown. */
    v9x_write_uint("DrawTargetCount", snapshot.d3d.draw_target_count);
    v9x_write_uint("DrawTargetOther", snapshot.d3d.draw_target_other);
    {
        DWORD target;
        char key[40];

        for (target = 0ul; target < (DWORD)V9X_D3D_TARGET_SLOTS &&
                           target < snapshot.d3d.draw_target_count;
             ++target) {
            wsprintf(key, "DrawTarget%lu", target);
            {
                char text[64];

                wsprintf(text, "offset %08lx draws %lu",
                         snapshot.d3d.draw_target_offset[target],
                         snapshot.d3d.draw_target_draws[target]);
                v9x_write_text(key, text);
            }
        }
    }
    {
        /*
         * One line per identified frame. These are COLOUR DIFFERENCES from
         * the surface's top-left pixel - not a measure of scene
         * completeness - and V9XFRAME.PPM beside this file is the image
         * that says what the frame actually looks like.
         */
        DWORD cover;
        char key[40];

        for (cover = 0ul; cover < (DWORD)V9X_D3D_FRAME_COVER_SLOTS &&
                          cover < snapshot.d3d.frame_cover_records; ++cover) {
            const V9X_D3D_FRAME_COVER *record =
                &snapshot.d3d.frame_cover[cover];

            wsprintf(key, "Cover%luSession", cover);
            v9x_write_uint(key, record->session);
            wsprintf(key, "Cover%luSeq", cover);
            v9x_write_uint(key, record->sequence);
            wsprintf(key, "Cover%luOffset", cover);
            v9x_write_hex(key, record->offset);
            wsprintf(key, "Cover%luGeom", cover);
            {
                char text[64];

                wsprintf(text, "%lux%lu pitch %lu cpp %lu step %lu",
                         record->width, record->height, record->pitch,
                         record->bytes_per_pixel, record->step);
                v9x_write_text(key, text);
            }
            wsprintf(key, "Cover%luSampled", cover);
            v9x_write_uint(key, record->sampled);
            wsprintf(key, "Cover%luDrawn", cover);
            v9x_write_uint(key, record->drawn);
            wsprintf(key, "Cover%luReference", cover);
            v9x_write_hex(key, record->reference);
            /* The same buffer read again one flip later. "now" above
             * "then" means the first read was early; equal is consistent
             * with the buffer holding what was read and proves nothing.
             * A zero offset means the second read never happened. */
            wsprintf(key, "Cover%luRecheck", cover);
            {
                char text[64];

                wsprintf(text, "offset %08lx then %lu now %lu",
                         record->recheck_offset, record->recheck_then,
                         record->recheck_now);
                v9x_write_text(key, text);
            }
            wsprintf(key, "Cover%luBox", cover);
            {
                char text[64];

                wsprintf(text, "%lu,%lu %lu,%lu",
                         record->x0, record->y0, record->x1, record->y1);
                v9x_write_text(key, text);
            }
        }
    }
    {
        DWORD index;

        for (index = 0ul; index < (DWORD)V9X_D3D_WM_LOG; ++index) {
            char key[24];

            v9x_wm_name(key, index, "Src");
            v9x_write_hex(key, snapshot.d3d.wm_log_pipesrc[index]);
            v9x_wm_name(key, index, "Blc");
            v9x_write_hex(key, snapshot.d3d.wm_log_fw_blc[index]);
            v9x_wm_name(key, index, "Blc2");
            v9x_write_hex(key, snapshot.d3d.wm_log_fw_blc2[index]);
            v9x_wm_name(key, index, "Self");
            v9x_write_hex(key, snapshot.d3d.wm_log_fw_blc_self[index]);
            v9x_wm_name(key, index, "Dsparb");
            v9x_write_hex(key, snapshot.d3d.wm_log_dsparb[index]);
            v9x_wm_name(key, index, "Want");
            v9x_write_hex(key, snapshot.d3d.wm_log_computed[index]);
            v9x_wm_name(key, index, "RateKhz");
            v9x_write_uint(key, snapshot.d3d.wm_log_rate_khz[index]);
        }
    }
    v9x_write_uint("BltFlipPending", snapshot.d3d.blt_flip_pending);
    v9x_write_uint("LockFlipPending", snapshot.d3d.lock_flip_pending);
    v9x_write_uint("VirgeIdleFalseSettle",
                   snapshot.d3d.virge_idle_false_settle);
    v9x_write_uint("VirgeFlipIdleFalse",
                   snapshot.d3d.virge_flip_idle_false);
    /*
     * The present trace, oldest of the kept records first. The ring holds
     * the last V9X_D3D_PRESENT_TRACE; PresentTraceCount is every record
     * written, so a count above that says older ones were dropped.
     */
    {
        DWORD total = snapshot.d3d.present_trace_count;
        DWORD kept = (DWORD)V9X_D3D_PRESENT_TRACE;
        DWORD shown = total < kept ? total : kept;
        DWORD first = total - shown;
        DWORD index;
        char key[24];

        v9x_write_uint("PresentTraceCount", total);
        for (index = 0ul; index < shown; ++index) {
            DWORD slot = (first + index) % kept;

            v9x_present_name(key, index, "Kind");
            v9x_write_uint(key, snapshot.d3d.present_trace_kind[slot]);
            v9x_present_name(key, index, "Context");
            v9x_write_hex(key, snapshot.d3d.present_trace_context[slot]);
            v9x_present_name(key, index, "Offset");
            v9x_write_hex(key, snapshot.d3d.present_trace_offset[slot]);
            v9x_present_name(key, index, "Seq");
            v9x_write_uint(key, snapshot.d3d.present_trace_seq[slot]);
        }
    }
    v9x_write_uint("D3dTargetPitch", snapshot.d3d.target_pitch);
    v9x_write_uint("D3dTargetWidth", snapshot.d3d.target_width);
    v9x_write_uint("D3dTargetHeight", snapshot.d3d.target_height);
    /*
     * Stage markers, so the file says how far the tool got.
     *
     * They exist because this tool faults in KRNL386 on the final flush after
     * a DirectDraw run (docs/issues/2026-08-30-trace-dump-krnl386-flush-gpf.md),
     * which made "wrote nothing" and "wrote everything and died on the last
     * call" indistinguishable. Markers rather than intermediate flushes: the
     * flush is the call that faults, so adding more of them truncates the
     * output instead of preserving it, and ordinary key writes reach the file
     * without one.
     */
    v9x_write_uint("StageScalars", 1ul);
    v9x_write_uint("TraceEvents", snapshot.trace.seq);
    v9x_write_text("LastEnter", v9x_trace_name(
        (WORD)snapshot.trace.last_enter_id));
    v9x_write_hex("LastEnterDetail", snapshot.trace.last_enter_detail);
    v9x_write_text("LastExit", v9x_trace_name(
        (WORD)snapshot.trace.last_exit_id));
    v9x_write_hex("LastExitResult", snapshot.trace.last_exit_result);
    v9x_write_uint("StageLast", 1ul);
    v9x_write_counters(&snapshot.trace);
    v9x_write_uint("StageCounters", 1ul);
    v9x_write_ring(&snapshot.trace);
    v9x_write_uint("StageRing", 1ul);
    v9x_stage("done", 0ul);
    /* Kept despite the fault above: it is the documented way to force the
     * cached tail out, the fault costs only the exit code, and every key is
     * already on disk by the time it runs. */
    WritePrivateProfileStringA(0, 0, 0, V9X_RESULT_PATH);
    ExitProcess(0ul);
}
