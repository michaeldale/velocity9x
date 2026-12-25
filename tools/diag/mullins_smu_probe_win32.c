/*
 * V9XMLSMU.EXE: the engine clock of an AMD Mullins (Radeon R3E, GCN 2), its
 * voltage and temperature, and a way to set the clock by hand.
 *
 * Usage: V9XMLSMU [/sclk:XX | /count]
 *   (none)     read only;
 *   /count     only count engine cycles for 200 ms; also on GFX8, as a
 *              control where the clock is known. Writes the GRBM's
 *              performance-counter registers and puts them back.
 *   /sclk:XX   write divider ID XX: 44 (200 MHz), 36 (266.67), 30 (300) or
 *              29 (351.22), the four of the VBIOS's own table, or 28 (360),
 *              which M-JJN1ZZ was found running at.
 *
 * The clock is a dentist divider ID in SMC register C050008Ch, ready when
 * C0500090h bit 0 is set. That is what M-JJN1ZZ's VBIOS does: its
 * GetEngineClock reads the first, its SetEngineClock waits for the second,
 * writes the ID and waits again, as Trinity's does at 600h and 604h
 * (docs\decisions\2026-11-19-trinity-engine-clock-200mhz.md). Neither sets a
 * voltage, so an ID is refused unless the voltage the SMU reports now is at
 * least the one the VBIOS lists for it.
 *
 * It uses the driver's own mapping of the register BAR, which is a
 * system-arena linear address every Windows 9x process shares, found through
 * V9XTRACE's snapshot escape. A DirectDraw object is held open for the run:
 * the mapping's address is in the shared block only while a session is set
 * up. Refused unless the engine is the Mullins one.
 *
 * Reading the SMC takes a write of its index register, 200h, which is put
 * back. The other addresses are Linux radeon's (cikd.h; the temperature is
 * the one cik.c reads).
 *
 * Writes C:\V9XDIAG\V9XMLSMU.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"
#include "velocity9x/win9x_ddraw_abi.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_MLSMU_PATH          V9X_DIAG_PATH("V9XMLSMU.TXT")

#define V9X_MLSMU_IND_INDEX     0x0200ul
#define V9X_MLSMU_IND_DATA      0x0204ul

#define V9X_MLSMU_GENERAL_PWR   0xc0200000ul
#define V9X_MLSMU_SCLK_PWR      0xc0200008ul
#define V9X_MLSMU_PROFILE       0xc0200014ul
/* The VID the regulator is at now, bits 8:1; a lower VID is a higher
 * voltage (kv_convert_8bit_index_to_voltage: 1.55 V less 6.25 mV each). */
#define V9X_MLSMU_VOLTAGE       0xc0200094ul
#define V9X_MLSMU_TEMPERATURE   0xc0300e0cul
#define V9X_MLSMU_SCLK_CNTL     0xc050008cul
#define V9X_MLSMU_SCLK_STATUS   0xc0500090ul
#define V9X_MLSMU_SCLK_ID_MASK  0x7ful
#define V9X_MLSMU_SCLK_READY    0x1ul

#define V9X_MLSMU_PERF_LO       0x34100ul
#define V9X_MLSMU_PERF_HI       0x34104ul
#define V9X_MLSMU_PERF_CNTL     0x36020ul
#define V9X_MLSMU_PERF_SELECT   0x36100ul
#define V9X_MLSMU_PERF_RESET    0ul
#define V9X_MLSMU_PERF_START    1ul
#define V9X_MLSMU_PERF_STOP     2ul
#define V9X_MLSMU_PERF_SAMPLE   0x400ul

#define V9X_MLSMU_POLLS         200000ul

static DWORD v9x_mlsmu_mmio;
static HANDLE v9x_mlsmu_file;

static DWORD v9x_mlsmu_read(DWORD offset)
{
    return *(volatile DWORD *)(v9x_mlsmu_mmio + offset);
}

static void v9x_mlsmu_write(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_mlsmu_mmio + offset) = value;
}

static DWORD v9x_mlsmu_smc(DWORD address)
{
    DWORD index = v9x_mlsmu_read(V9X_MLSMU_IND_INDEX);
    DWORD value;

    v9x_mlsmu_write(V9X_MLSMU_IND_INDEX, address);
    value = v9x_mlsmu_read(V9X_MLSMU_IND_DATA);
    v9x_mlsmu_write(V9X_MLSMU_IND_INDEX, index);
    return value;
}

static void v9x_mlsmu_line(const char *format, DWORD a, DWORD b)
{
    char text[128];
    DWORD written;
    int length;

    length = wsprintfA(text, format, a, b);
    (void)WriteFile(v9x_mlsmu_file, text, (DWORD)length, &written, 0);
}

static void v9x_mlsmu_smc_write(DWORD address, DWORD value)
{
    DWORD index = v9x_mlsmu_read(V9X_MLSMU_IND_INDEX);

    v9x_mlsmu_write(V9X_MLSMU_IND_INDEX, address);
    v9x_mlsmu_write(V9X_MLSMU_IND_DATA, value);
    v9x_mlsmu_write(V9X_MLSMU_IND_INDEX, index);
}

/* The command line past an option, 0 when it is not there. */
static const char *v9x_mlsmu_after(const char *option)
{
    const char *line = GetCommandLineA();
    int i;

    for (; *line != '\0'; ++line) {
        for (i = 0; option[i] != '\0' && line[i] == option[i]; ++i) {
        }
        if (option[i] == '\0') {
            return line + i;
        }
    }
    return 0;
}

static void *v9x_mlsmu_hold_ddraw(void)
{
    typedef HRESULT (WINAPI *V9X_CREATE)(void *, void **, void *);
    HMODULE ddraw = LoadLibraryA("DDRAW.DLL");
    V9X_CREATE create;
    void *object = 0;

    if (ddraw == 0) {
        return 0;
    }
    create = (V9X_CREATE)GetProcAddress(ddraw, "DirectDrawCreate");
    if (create == 0 || create(0, &object, 0) != 0) {
        return 0;
    }
    return object;
}

static int v9x_mlsmu_find(void)
{
    static V9X_DD_TRACE_SNAPSHOT snapshot;
    V9X_DCICMD command;
    HDC screen = GetDC(0);
    int result;

    command.dwCommand = V9X_DDGETTRACE;
    command.dwParam1 = 0ul;
    command.dwParam2 = 0ul;
    command.dwVersion = V9X_DD_VERSION;
    command.dwReserved = 0ul;
    result = ExtEscape(screen, V9X_DCICOMMAND, sizeof(command),
                       (LPCSTR)&command, sizeof(snapshot),
                       (LPSTR)&snapshot);
    ReleaseDC(0, screen);
    if (result <= 0 || snapshot.dwSize != sizeof(snapshot) ||
        snapshot.abi != V9X_DD_SHARED_ABI) {
        v9x_mlsmu_line("Error=no-snapshot %ld\r\n", (DWORD)result, 0ul);
        return 0;
    }
    v9x_mlsmu_line("Engine=%lX Caps=%08lX\r\n", snapshot.engine.engine_type,
                   snapshot.engine.engine_caps);
    if (snapshot.engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_VI ||
        ((snapshot.engine.engine_caps & V9X_DD_ENGINE_CAP_VI_MULLINS) ==
             0ul && (v9x_mlsmu_after("/count") == 0 ||
                     snapshot.engine.pci_device != 0x9874ul)) ||
        snapshot.engine.control_linear_base == 0ul) {
        v9x_mlsmu_line("Error=not-mullins\r\n", 0ul, 0ul);
        return 0;
    }
    v9x_mlsmu_mmio = snapshot.engine.control_linear_base;
    if (IsBadReadPtr((const void *)(v9x_mlsmu_mmio + V9X_MLSMU_IND_INDEX),
                     8u)) {
        v9x_mlsmu_line("Error=window-unreadable\r\n", 0ul, 0ul);
        return 0;
    }
    return 1;
}

/*
 * The engine clock counted: GRBM performance counter 0 on event 0, every
 * engine cycle, against the performance counter for about 200 ms. Offsets
 * and states are Linux's gfx_7_2_d.h and gfx_7_2_enum.h, the same on GFX8.
 */
static void v9x_mlsmu_count(void)
{
    LARGE_INTEGER frequency;
    LARGE_INTEGER start;
    LARGE_INTEGER now;
    DWORD control = v9x_mlsmu_read(V9X_MLSMU_PERF_CNTL);
    DWORD select = v9x_mlsmu_read(V9X_MLSMU_PERF_SELECT);
    DWORD high;
    DWORD low;

    v9x_mlsmu_line("PerfCntl=%08lX Select=%08lX\r\n", control, select);
    QueryPerformanceFrequency(&frequency);
    v9x_mlsmu_write(V9X_MLSMU_PERF_CNTL, V9X_MLSMU_PERF_RESET);
    v9x_mlsmu_write(V9X_MLSMU_PERF_SELECT, 0ul);
    v9x_mlsmu_write(V9X_MLSMU_PERF_CNTL, V9X_MLSMU_PERF_START);
    (void)v9x_mlsmu_read(V9X_MLSMU_PERF_CNTL);
    QueryPerformanceCounter(&start);
    do {
        QueryPerformanceCounter(&now);
    } while (now.LowPart - start.LowPart < frequency.LowPart / 5ul);
    v9x_mlsmu_write(V9X_MLSMU_PERF_CNTL,
                    V9X_MLSMU_PERF_STOP | V9X_MLSMU_PERF_SAMPLE);
    QueryPerformanceCounter(&now);
    (void)v9x_mlsmu_read(V9X_MLSMU_PERF_CNTL);
    low = v9x_mlsmu_read(V9X_MLSMU_PERF_LO);
    high = v9x_mlsmu_read(V9X_MLSMU_PERF_HI);
    v9x_mlsmu_write(V9X_MLSMU_PERF_SELECT, select);
    v9x_mlsmu_write(V9X_MLSMU_PERF_CNTL, control);
    v9x_mlsmu_line("Cycles=%lu High=%lu\r\n", low, high);
    v9x_mlsmu_line("Ticks=%lu TicksPerSecond=%lu\r\n",
                   now.LowPart - start.LowPart, frequency.LowPart);
}

static void v9x_mlsmu_report(void)
{
    static const DWORD addresses[] = {
        V9X_MLSMU_GENERAL_PWR, V9X_MLSMU_SCLK_PWR, V9X_MLSMU_PROFILE,
        V9X_MLSMU_VOLTAGE, V9X_MLSMU_TEMPERATURE, V9X_MLSMU_SCLK_CNTL,
        V9X_MLSMU_SCLK_STATUS
    };
    DWORD i;

    for (i = 0ul; i < sizeof(addresses) / sizeof(addresses[0]); ++i) {
        v9x_mlsmu_line("Smc.%08lX=%08lX\r\n", addresses[i],
                       v9x_mlsmu_smc(addresses[i]));
    }
}

static int v9x_mlsmu_ready(void)
{
    DWORD polls;

    for (polls = 0ul; polls < V9X_MLSMU_POLLS; ++polls) {
        if ((v9x_mlsmu_smc(V9X_MLSMU_SCLK_STATUS) &
             V9X_MLSMU_SCLK_READY) != 0ul) {
            v9x_mlsmu_line("ReadyPolls=%lu\r\n", polls, 0ul);
            return 1;
        }
    }
    v9x_mlsmu_line("Error=not-ready\r\n", 0ul, 0ul);
    return 0;
}

/* The ID after "/sclk:", 0 when absent. All the IDs are two decimal
 * digits read as hex. */
static DWORD v9x_mlsmu_requested(void)
{
    const char *line = v9x_mlsmu_after("/sclk:");
    DWORD value = 0ul;

    if (line != 0) {
        for (; *line >= '0' && *line <= '9'; ++line) {
            value = value * 16ul + (DWORD)(*line - '0');
        }
    }
    return value;
}

static void v9x_mlsmu_set(DWORD id)
{
    /* The VBIOS's IntegratedSystemInfo levels: divider ID and VID. */
    static const DWORD levels[][2] = {
        { 0x44ul, 0x7cul }, { 0x36ul, 0x7aul }, { 0x30ul, 0x74ul },
        { 0x29ul, 0x70ul },
        /* 360 MHz: not listed, but what M-JJN1ZZ was found running at, at
         * this VID; here so the clock can be put back as found. */
        { 0x28ul, 0x70ul }
    };
    DWORD vid = (v9x_mlsmu_smc(V9X_MLSMU_VOLTAGE) >> 1) & 0xfful;
    DWORD value;
    DWORD i;

    for (i = 0ul; i < sizeof(levels) / sizeof(levels[0]); ++i) {
        if (levels[i][0] == id) {
            break;
        }
    }
    if (i == sizeof(levels) / sizeof(levels[0])) {
        v9x_mlsmu_line("Error=unknown-id %lX\r\n", id, 0ul);
        return;
    }
    /* A VID of 0 is no reading, not 1.55 V. */
    if (vid == 0ul || vid > levels[i][1]) {
        v9x_mlsmu_line("Error=voltage vid %lX needs %lX\r\n", vid,
                       levels[i][1]);
        return;
    }
    if (!v9x_mlsmu_ready()) {
        return;
    }
    value = v9x_mlsmu_smc(V9X_MLSMU_SCLK_CNTL);
    v9x_mlsmu_smc_write(V9X_MLSMU_SCLK_CNTL,
                        (value & ~V9X_MLSMU_SCLK_ID_MASK) | id);
    if (v9x_mlsmu_ready()) {
        v9x_mlsmu_line("Set=%lX\r\n", id, 0ul);
    }
}

void __stdcall V9xMullinsSmuEntry(void)
{
    DWORD id;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    v9x_mlsmu_file = CreateFileA(V9X_MLSMU_PATH, GENERIC_WRITE,
                                 FILE_SHARE_READ, 0, CREATE_ALWAYS,
                                 FILE_ATTRIBUTE_NORMAL, 0);
    if (v9x_mlsmu_file == INVALID_HANDLE_VALUE) {
        ExitProcess(1u);
    }
    v9x_mlsmu_line("Build=" V9X_BUILD_ID "\r\n", 0ul, 0ul);
    if (v9x_mlsmu_hold_ddraw() == 0 || !v9x_mlsmu_find()) {
        CloseHandle(v9x_mlsmu_file);
        ExitProcess(2u);
    }
    if (v9x_mlsmu_after("/count") != 0) {
        v9x_mlsmu_count();
    } else {
        v9x_mlsmu_report();
        id = v9x_mlsmu_requested();
        if (id != 0ul) {
            v9x_mlsmu_set(id);
            v9x_mlsmu_report();
        }
    }
    v9x_mlsmu_line("Done=1\r\n", 0ul, 0ul);
    CloseHandle(v9x_mlsmu_file);
    ExitProcess(0u);
}
