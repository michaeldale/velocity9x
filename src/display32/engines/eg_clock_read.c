/*
 * The discrete Evergreen and Northern Islands rows (Cedar, Redwood,
 * Juniper, Caicos, Turks): their engine and memory clocks, read at engine
 * validation and recorded, never set.
 *
 * Every other chip this driver measured ran below its own tables until the
 * driver raised them: the Oland at 300/300 of 1050/1000, Trinity's engine
 * at 200 MHz, the 9500 GT's core and shader at 400/800 of 550/1400, the
 * HD 4600 at 400 of 1150 MHz. No Evergreen clock was ever read
 * (V9XHW.INI's ClockStatus=unavailable on every one), and issue 36's
 * HD 7570 scores well below the same owner's HD 5450
 * (docs\decisions\2026-11-28-turks-hd7570-from-a-survey.md). This says
 * where the BIOS leaves them before anything is changed.
 *
 * How: the card's own GetEngineClock and GetMemoryClock, run by the
 * AtomBIOS interpreter (src\common\atombios.c) against the register window
 * as si_clock_apply.c and tn_clock_apply.c run them, and FirmwareInfo's
 * default (boot) clocks. The Get tables only read the clock registers;
 * nothing else is written.
 *
 * The outcome goes to C:\V9XDIAG\V9XCLK.TXT whenever this runs.
 */
#include "ddhal_internal.h"
#include "velocity9x/atombios.h"
#include "velocity9x/diagpaths.h"

#define V9X_EG_CLK_LOG_PATH V9X_DIAG_PATH("V9XCLK.TXT")

/* The video BIOS the system BIOS shadowed at C0000h, as si_clock_apply.c
 * finds the Oland's: linear C0000h in every Win32 process on Win98, its
 * length from the option ROM header, its device from the PCI data
 * structure. */
#define V9X_EG_CLK_ROM_LINEAR   0x000c0000ul
#define V9X_EG_CLK_ROM_BLOCK    512ul
#define V9X_EG_CLK_PCIR_POINTER 0x18ul
#define V9X_EG_CLK_PCIR         0x52494350ul
#define V9X_EG_CLK_VENDOR_ATI   0x1002ul

/* The register window is BAR2's 128 KiB (eng_eg.c's V9X_EG_MMIO_BYTES). */
#define V9X_EG_CLK_MMIO_BYTES   0x00020000ul

/* A delay is reads of SRBM_STATUS, four a microsecond at least, as
 * si_clock_apply.c's. */
#define V9X_EG_CLK_SRBM_STATUS  0x00000e50ul
#define V9X_EG_CLK_READS_PER_US 4ul

/* ATOM_FIRMWARE_INFO: ulDefaultEngineClock and ulDefaultMemoryClock, 10 kHz
 * units, after the common header and ulFirmwareRevision (atombios.h; the
 * offsets si_clocks.h reads on the Oland). */
#define V9X_EG_CLK_FW_DEFAULT_SCLK 8ul
#define V9X_EG_CLK_FW_DEFAULT_MCLK 12ul
#define V9X_EG_CLK_10KHZ_MASK      0x00fffffful

/* The interpreter and its parameter space: static, past the HAL's
 * stack-frame limit, and serialised by the Win16 lock. */
static struct v9x_atom v9x_eg_clk_atom;
static v9x_u32 v9x_eg_clk_params[16];
static int v9x_eg_clk_bad_offset;
static int v9x_eg_clk_wrote;

static v9x_u32 v9x_eg_clk_read(void *context, v9x_u32 offset)
{
    (void)context;
    if (offset >= V9X_EG_CLK_MMIO_BYTES) {
        v9x_eg_clk_bad_offset = 1;
        return 0ul;
    }
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base +
                               offset);
}

/* A Get table that writes is not what this module expects: the write is
 * dropped and noted, so a VBIOS that does it is seen rather than obeyed. */
static void v9x_eg_clk_write(void *context, v9x_u32 offset, v9x_u32 value)
{
    (void)context;
    (void)offset;
    (void)value;
    v9x_eg_clk_wrote = 1;
}

static void v9x_eg_clk_delay(void *context, v9x_u32 microseconds)
{
    DWORD reads = microseconds * V9X_EG_CLK_READS_PER_US;

    (void)context;
    while (reads-- != 0ul) {
        (void)v9x_eg_clk_read(0, V9X_EG_CLK_SRBM_STATUS);
    }
}

static const struct v9x_atom_io v9x_eg_clk_io = {
    0, v9x_eg_clk_read, v9x_eg_clk_write, v9x_eg_clk_delay
};

/* --- the record ---------------------------------------------------------- */

static void v9x_eg_clk_text(HANDLE file, const char *text)
{
    DWORD written;
    DWORD length = 0ul;

    while (text[length] != '\0') {
        ++length;
    }
    (void)WriteFile(file, text, length, &written, 0);
}

static void v9x_eg_clk_number(HANDLE file, const char *key, DWORD value)
{
    char digits[12];
    int count = 0;

    v9x_eg_clk_text(file, key);
    do {
        digits[count++] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul && count < 11);
    while (count != 0) {
        char one[2];

        one[0] = digits[--count];
        one[1] = '\0';
        v9x_eg_clk_text(file, one);
    }
    v9x_eg_clk_text(file, "\r\n");
}

/* The outcome of one validation's read. */
struct v9x_eg_clk_report {
    const char *result;
    DWORD device;
    DWORD default_sclk;
    DWORD default_mclk;
    DWORD sclk;
    DWORD mclk;
};

static void v9x_eg_clk_record(const struct v9x_eg_clk_report *report)
{
    HANDLE file;

    file = CreateFileA(V9X_EG_CLK_LOG_PATH, GENERIC_WRITE, FILE_SHARE_READ,
                       0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_eg_clk_text(file, "[EvergreenClocks]\r\nResult=");
    v9x_eg_clk_text(file, report->result);
    v9x_eg_clk_text(file, "\r\n");
    v9x_eg_clk_number(file, "Device=", report->device);
    v9x_eg_clk_number(file, "DefaultSclk10kHz=", report->default_sclk);
    v9x_eg_clk_number(file, "DefaultMclk10kHz=", report->default_mclk);
    v9x_eg_clk_number(file, "Sclk10kHz=", report->sclk);
    v9x_eg_clk_number(file, "Mclk10kHz=", report->mclk);
    v9x_eg_clk_number(file, "TableWrote=", (DWORD)v9x_eg_clk_wrote);
    v9x_eg_clk_number(file, "BadOffset=", (DWORD)v9x_eg_clk_bad_offset);
    v9x_eg_clk_number(file, "FaultOpcode=", v9x_eg_clk_atom.fault_opcode);
    v9x_eg_clk_number(file, "FaultOffset=", v9x_eg_clk_atom.fault_offset);
    CloseHandle(file);
}

/* --- the VBIOS ----------------------------------------------------------- */

/* The shadowed image, if it is readable, an option ROM, and the PCI data
 * structure names the device the engine is open on. 0 otherwise. */
static const v9x_u8 *v9x_eg_clk_rom(DWORD device, DWORD *bytes)
{
    const v9x_u8 *rom = (const v9x_u8 *)V9X_EG_CLK_ROM_LINEAR;
    DWORD pcir;
    DWORD length;

    if (IsBadReadPtr(rom, V9X_EG_CLK_ROM_BLOCK) || rom[0] != 0x55u ||
        rom[1] != 0xaau) {
        return 0;
    }
    length = (DWORD)rom[2] * V9X_EG_CLK_ROM_BLOCK;
    if (length < V9X_EG_CLK_ROM_BLOCK || IsBadReadPtr(rom, length)) {
        return 0;
    }
    pcir = (DWORD)rom[V9X_EG_CLK_PCIR_POINTER] |
           ((DWORD)rom[V9X_EG_CLK_PCIR_POINTER + 1ul] << 8);
    if (pcir + 8ul > length ||
        *(const DWORD *)(rom + pcir) != V9X_EG_CLK_PCIR ||
        ((DWORD)rom[pcir + 4ul] | ((DWORD)rom[pcir + 5ul] << 8)) !=
            V9X_EG_CLK_VENDOR_ATI ||
        ((DWORD)rom[pcir + 6ul] | ((DWORD)rom[pcir + 7ul] << 8)) != device) {
        return 0;
    }
    *bytes = length;
    return rom;
}

/* A Get*Clock table's answer in 10 kHz units, 0 on failure. */
static DWORD v9x_eg_clk_get(v9x_u32 table)
{
    DWORD index;

    for (index = 0ul; index < 16ul; ++index) {
        v9x_eg_clk_params[index] = 0ul;
    }
    if (v9x_atom_execute(&v9x_eg_clk_atom, table, v9x_eg_clk_params, 16ul) !=
        V9X_STATUS_OK) {
        return 0ul;
    }
    return v9x_eg_clk_params[0] & V9X_EG_CLK_10KHZ_MASK;
}

void v9x_eg_clocks_report(DWORD device)
{
    struct v9x_eg_clk_report report;
    const v9x_u8 *rom;
    DWORD rom_bytes = 0ul;
    v9x_u32 firmware;

    report.result = "read";
    report.device = device;
    report.default_sclk = 0ul;
    report.default_mclk = 0ul;
    report.sclk = 0ul;
    report.mclk = 0ul;
    v9x_eg_clk_bad_offset = 0;
    v9x_eg_clk_wrote = 0;

    rom = v9x_eg_clk_rom(device, &rom_bytes);
    if (rom == 0 || v9x_atom_init(&v9x_eg_clk_atom, rom, rom_bytes,
                                  &v9x_eg_clk_io) != V9X_STATUS_OK) {
        report.result = "no-vbios";
        v9x_eg_clk_record(&report);
        return;
    }
    firmware = v9x_atom_data_table(&v9x_eg_clk_atom,
                                   V9X_ATOM_DATA_FIRMWARE_INFO);
    if (firmware != 0ul) {
        report.default_sclk = v9x_atom_u32(&v9x_eg_clk_atom,
                                           firmware +
                                               V9X_EG_CLK_FW_DEFAULT_SCLK) &
                              V9X_EG_CLK_10KHZ_MASK;
        report.default_mclk = v9x_atom_u32(&v9x_eg_clk_atom,
                                           firmware +
                                               V9X_EG_CLK_FW_DEFAULT_MCLK) &
                              V9X_EG_CLK_10KHZ_MASK;
    }
    report.sclk = v9x_eg_clk_get(V9X_ATOM_CMD_GET_ENGINE_CLOCK);
    report.mclk = v9x_eg_clk_get(V9X_ATOM_CMD_GET_MEMORY_CLOCK);
    if (report.sclk == 0ul || report.mclk == 0ul) {
        report.result = "not-understood";
    }
    v9x_eg_clk_record(&report);
}
