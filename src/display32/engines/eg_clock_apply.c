/*
 * The discrete Evergreen and Northern Islands rows (Cedar, Redwood,
 * Juniper, Caicos, Turks): the VDDC, engine and memory clocks the VBIOS
 * allows, set at engine validation (docs\decisions\2026-12-04-turks-
 * clocks-from-the-vbios.md).
 *
 * Issue 36's HD 7570 (Turks) runs at its BIOS's 100 MHz engine and 150 MHz
 * memory at 900 mV (V9XCLK.TXT from this module's read-only predecessor),
 * where its PowerPlay performance state goes to 650/800 at 1000 mV; the
 * HD 5450 (Cedar) boots at its 700/800 and is left there
 * (docs\decisions\2026-12-03-hd5450-clocks-at-vbios-default.md).
 *
 * What to set is eg_clocks.c's policy; how is the card's own SetVoltage,
 * SetEngineClock and SetMemoryClock, run by the AtomBIOS interpreter
 * (src\common\atombios.c) against BAR2's register window, as Linux's
 * radeon_pm sets a power state on these chips: when raising, the voltage
 * first and PowerPlay's voltage response time waited out, then the engine,
 * then the memory. Turks's SetMemoryClock reaches the memory controller's
 * sequencer through the VBIOS's indirect I/O programs, which the
 * interpreter runs. The HAL holds the Win16 lock, so GDI does not draw
 * while the memory clock changes.
 *
 * On the HD 7570 the first build reached 650 MHz engine but left the
 * memory at 150 MHz: Turks's SetMemoryClock ends at once above 400 MHz
 * unless the memory controller's sequencer microcode has run, and the BIOS
 * does not start it. So on a Turks, before anything is raised, the
 * sequencer is started as Linux's ni_mc_load_microcode does
 * (eg_mc_seq.c), when the memory is GDDR5 and the sequencer is stopped; if
 * its training does not finish, the memory clock is left alone. The
 * sequencer registers before and after go to the record.
 *
 * Only before the graphics CP has started, as si_clock_apply.c: the clocks
 * are read first through GetEngineClock and GetMemoryClock (which only
 * read), and a clock already at its target is not set again, so a mode
 * change's revalidation leaves them alone.
 *
 * The outcome goes to C:\V9XDIAG\V9XCLK.TXT whenever this runs.
 */
#include "ddhal_internal.h"
#include "velocity9x/ati_mach64.h"
#include "velocity9x/atombios.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/eg_clocks.h"
#include "velocity9x/eg_mc_seq.h"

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
#define V9X_EG_CLK_10KHZ_MASK   0x00fffffful

/* PowerPlay's voltage response time, bounded: Turks gives 1000 us. */
#define V9X_EG_CLK_VOLTAGE_WAIT_MAX_US 10000ul

/* A clock within 0.1 MHz of its target is at it (the Cedar's own readback
 * of 700 MHz was 69,999). */
#define V9X_EG_CLK_SLACK 10ul

/* The interpreter and its parameter space: static, past the HAL's
 * stack-frame limit, and serialised by the Win16 lock. */
static struct v9x_atom v9x_eg_clk_atom;
static v9x_u32 v9x_eg_clk_params[16];
static int v9x_eg_clk_bad_offset;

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

static void v9x_eg_clk_write(void *context, v9x_u32 offset, v9x_u32 value)
{
    (void)context;
    if (offset >= V9X_EG_CLK_MMIO_BYTES) {
        v9x_eg_clk_bad_offset = 1;
        return;
    }
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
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

/* The outcome of one validation's look at the clocks. */
struct v9x_eg_clk_report {
    const char *result;
    DWORD device;
    v9x_status plan_status;
    struct v9x_eg_clock_plan plan;
    DWORD before_sclk;
    DWORD before_mclk;
    DWORD after_sclk;
    DWORD after_mclk;
    v9x_status vddc_status;
    v9x_status sclk_status;
    v9x_status mclk_status;
    /* The memory sequencer (Turks only): MC_SEQ_MISC0, MC_SEQ_SUP_CNTL,
     * SetMemoryClock's gate register and MC_IO_PAD_CNTL_D0, before the
     * load and after it, and the load's outcome. */
    const char *mc_seq;
    DWORD mc_misc0;
    DWORD mc_sup_cntl_before;
    DWORD mc_gate_before;
    DWORD mc_sup_cntl_after;
    DWORD mc_gate_after;
    DWORD mc_pad_after;
};

static struct v9x_eg_clk_report v9x_eg_clk_last;

/* The last validation that set a clock, kept for as long as the HAL is
 * loaded, since a later revalidation rewrites the record. */
static const char *v9x_eg_clk_last_set = "none";
static DWORD v9x_eg_clk_last_set_sclk;
static DWORD v9x_eg_clk_last_set_mclk;
static DWORD v9x_eg_clk_last_set_vddc;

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
    v9x_eg_clk_number(file, "PlanStatus=", report->plan_status);
    v9x_eg_clk_number(file, "DefaultSclk10kHz=", report->plan.default_sclk);
    v9x_eg_clk_number(file, "DefaultMclk10kHz=", report->plan.default_mclk);
    v9x_eg_clk_number(file, "BootVddcMv=", report->plan.boot_vddc);
    v9x_eg_clk_number(file, "Levels=", report->plan.levels);
    v9x_eg_clk_number(file, "LevelsAtBootVddc=",
                      report->plan.levels_allowed);
    v9x_eg_clk_number(file, "PerfSclk10kHz=", report->plan.perf_sclk);
    v9x_eg_clk_number(file, "PerfMclk10kHz=", report->plan.perf_mclk);
    v9x_eg_clk_number(file, "PerfVddcMv=", report->plan.perf_vddc);
    v9x_eg_clk_number(file, "VddcSettable=", report->plan.vddc_settable);
    v9x_eg_clk_number(file, "TargetSclk10kHz=", report->plan.sclk);
    v9x_eg_clk_number(file, "TargetMclk10kHz=", report->plan.mclk);
    v9x_eg_clk_number(file, "TargetVddcMv=", report->plan.vddc);
    v9x_eg_clk_number(file, "VoltageTimeUs=", report->plan.voltage_time_us);
    v9x_eg_clk_number(file, "BeforeSclk10kHz=", report->before_sclk);
    v9x_eg_clk_number(file, "BeforeMclk10kHz=", report->before_mclk);
    v9x_eg_clk_number(file, "SetVddcStatus=", report->vddc_status);
    v9x_eg_clk_number(file, "SetSclkStatus=", report->sclk_status);
    v9x_eg_clk_number(file, "SetMclkStatus=", report->mclk_status);
    v9x_eg_clk_number(file, "AfterSclk10kHz=", report->after_sclk);
    v9x_eg_clk_number(file, "AfterMclk10kHz=", report->after_mclk);
    v9x_eg_clk_text(file, "McSeq=");
    v9x_eg_clk_text(file, report->mc_seq);
    v9x_eg_clk_text(file, "\r\n");
    v9x_eg_clk_number(file, "McSeqMisc0=", report->mc_misc0);
    v9x_eg_clk_number(file, "McSeqSupCntlBefore=",
                      report->mc_sup_cntl_before);
    v9x_eg_clk_number(file, "McSeqGateBefore=", report->mc_gate_before);
    v9x_eg_clk_number(file, "McSeqSupCntlAfter=", report->mc_sup_cntl_after);
    v9x_eg_clk_number(file, "McSeqGateAfter=", report->mc_gate_after);
    v9x_eg_clk_number(file, "McIoPadCntlAfter=", report->mc_pad_after);
    v9x_eg_clk_number(file, "BadOffset=", (DWORD)v9x_eg_clk_bad_offset);
    v9x_eg_clk_number(file, "FaultOpcode=", v9x_eg_clk_atom.fault_opcode);
    v9x_eg_clk_number(file, "FaultOffset=", v9x_eg_clk_atom.fault_offset);
    v9x_eg_clk_text(file, "LastSet=");
    v9x_eg_clk_text(file, v9x_eg_clk_last_set);
    v9x_eg_clk_text(file, "\r\n");
    v9x_eg_clk_number(file, "LastSetSclk10kHz=", v9x_eg_clk_last_set_sclk);
    v9x_eg_clk_number(file, "LastSetMclk10kHz=", v9x_eg_clk_last_set_mclk);
    v9x_eg_clk_number(file, "LastSetVddcMv=", v9x_eg_clk_last_set_vddc);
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

/* A table run with param0 as its first parameter dword; params[0] after. */
static v9x_status v9x_eg_clk_run(v9x_u32 table, DWORD param0)
{
    DWORD index;

    for (index = 0ul; index < 16ul; ++index) {
        v9x_eg_clk_params[index] = 0ul;
    }
    v9x_eg_clk_params[0] = param0;
    return v9x_atom_execute(&v9x_eg_clk_atom, table, v9x_eg_clk_params, 16ul);
}

/* A Get*Clock table's answer in 10 kHz units, 0 on failure. */
static DWORD v9x_eg_clk_get(v9x_u32 table)
{
    if (v9x_eg_clk_run(table, 0ul) != V9X_STATUS_OK) {
        return 0ul;
    }
    return v9x_eg_clk_params[0] & V9X_EG_CLK_10KHZ_MASK;
}

/* Whether a clock reads at least its target, within the slack: a clock
 * that was already above its target is left there. */
static int v9x_eg_clk_reached(DWORD clock, DWORD target)
{
    return clock + V9X_EG_CLK_SLACK >= target;
}

static void v9x_eg_clk_report_reset(struct v9x_eg_clk_report *report,
                                    DWORD device)
{
    report->result = "not-run";
    report->device = device;
    report->plan_status = V9X_STATUS_OK;
    report->plan.default_sclk = 0ul;
    report->plan.default_mclk = 0ul;
    report->plan.boot_vddc = 0ul;
    report->plan.perf_sclk = 0ul;
    report->plan.perf_mclk = 0ul;
    report->plan.perf_vddc = 0ul;
    report->plan.vddc_settable = 0ul;
    report->plan.levels = 0ul;
    report->plan.levels_allowed = 0ul;
    report->plan.sclk = 0ul;
    report->plan.mclk = 0ul;
    report->plan.vddc = 0ul;
    report->plan.voltage_time_us = 0ul;
    report->before_sclk = 0ul;
    report->before_mclk = 0ul;
    report->after_sclk = 0ul;
    report->after_mclk = 0ul;
    report->vddc_status = V9X_STATUS_OK;
    report->sclk_status = V9X_STATUS_OK;
    report->mclk_status = V9X_STATUS_OK;
    report->mc_seq = "not-run";
    report->mc_misc0 = 0ul;
    report->mc_sup_cntl_before = 0ul;
    report->mc_gate_before = 0ul;
    report->mc_sup_cntl_after = 0ul;
    report->mc_gate_after = 0ul;
    report->mc_pad_after = 0ul;
}

/* Turks: start the memory sequencer if it is stopped, recording its
 * registers around the load. Whether the memory clock may then be
 * raised. */
static int v9x_eg_clk_mc_seq(struct v9x_eg_clk_report *report)
{
    int outcome;

    report->mc_misc0 = v9x_eg_clk_read(0, V9X_EG_MC_SEQ_MISC0);
    report->mc_sup_cntl_before = v9x_eg_clk_read(0, V9X_EG_MC_SEQ_SUP_CNTL);
    report->mc_gate_before = v9x_eg_clk_read(0, V9X_EG_MC_SEQ_CLOCK_GATE);
    outcome = v9x_eg_mc_seq_start(&v9x_eg_clk_io);
    report->mc_sup_cntl_after = v9x_eg_clk_read(0, V9X_EG_MC_SEQ_SUP_CNTL);
    report->mc_gate_after = v9x_eg_clk_read(0, V9X_EG_MC_SEQ_CLOCK_GATE);
    report->mc_pad_after = v9x_eg_clk_read(0, V9X_EG_MC_IO_PAD_CNTL_D0);

    if (outcome == V9X_EG_MC_SEQ_LOADED) {
        report->mc_seq = "loaded";
        return 1;
    }
    if (outcome == V9X_EG_MC_SEQ_ALREADY_RUNNING) {
        report->mc_seq = "already-running";
        return 1;
    }
    if (outcome == V9X_EG_MC_SEQ_NOT_GDDR5) {
        report->mc_seq = "not-gddr5";
        return 1;
    }
    report->mc_seq = "train-timeout";
    return 0;
}

/* Caicos: whether the memory clock may be raised. Linux loads CAICOS_mc.bin
 * into a stopped sequencer when the memory is GDDR5, as it loads Turks's;
 * that microcode is not in this driver and Turks's is another chip's, so
 * such a board keeps its BIOS's memory clock. The HD 7470 measured is not
 * GDDR5 (docs\decisions\2026-10-31-caicos-register-probe.md); HD 6450
 * boards were sold with it. Only reads. */
static int v9x_eg_clk_caicos_mclk(struct v9x_eg_clk_report *report)
{
    report->mc_misc0 = v9x_eg_clk_read(0, V9X_EG_MC_SEQ_MISC0);
    report->mc_sup_cntl_before = v9x_eg_clk_read(0, V9X_EG_MC_SEQ_SUP_CNTL);
    report->mc_sup_cntl_after = report->mc_sup_cntl_before;
    if (v9x_eg_mc_seq_needs_load(report->mc_misc0,
                                 report->mc_sup_cntl_before)) {
        report->mc_seq = "no-caicos-microcode";
        return 0;
    }
    report->mc_seq = "not-needed";
    return 1;
}

int v9x_eg_clocks_apply(DWORD device)
{
    struct v9x_eg_clk_report *report = &v9x_eg_clk_last;
    const v9x_u8 *rom;
    DWORD rom_bytes = 0ul;
    DWORD wait;
    int raise_sclk;
    int raise_mclk;
    int changed = 0;

    v9x_eg_clk_report_reset(report, device);
    v9x_eg_clk_bad_offset = 0;

    rom = v9x_eg_clk_rom(device, &rom_bytes);
    if (rom == 0 || v9x_atom_init(&v9x_eg_clk_atom, rom, rom_bytes,
                                  &v9x_eg_clk_io) != V9X_STATUS_OK) {
        report->result = "no-vbios";
        v9x_eg_clk_record(report);
        return 1;
    }
    report->plan_status = v9x_eg_clocks_plan(&v9x_eg_clk_atom,
                                             &report->plan);
    report->before_sclk = v9x_eg_clk_get(V9X_ATOM_CMD_GET_ENGINE_CLOCK);
    report->before_mclk = v9x_eg_clk_get(V9X_ATOM_CMD_GET_MEMORY_CLOCK);
    report->after_sclk = report->before_sclk;
    report->after_mclk = report->before_mclk;
    if (report->plan_status != V9X_STATUS_OK || report->before_sclk == 0ul ||
        report->before_mclk == 0ul) {
        report->result = "not-understood";
        v9x_eg_clk_record(report);
        return 1;
    }

    /* Only raised, never lowered: a clock at or above its target is left. */
    raise_sclk = !v9x_eg_clk_reached(report->before_sclk, report->plan.sclk);
    raise_mclk = !v9x_eg_clk_reached(report->before_mclk, report->plan.mclk);
    if (!raise_sclk && !raise_mclk) {
        report->result = "already-set";
        v9x_eg_clk_record(report);
        return 1;
    }
    if (v9x_eg_cp_running()) {
        report->result = "cp-running";
        v9x_eg_clk_record(report);
        return 1;
    }

    /* The memory sequencer first, as Linux starts it at startup, before
     * any clock changes. A sequencer that did not train leaves the memory
     * clock where it is. */
    if (raise_mclk && device == (DWORD)V9X_PCI_DEVICE_TURKS_675D) {
        raise_mclk = v9x_eg_clk_mc_seq(report);
        changed = 1;
    }
    if (raise_mclk && (device == (DWORD)V9X_PCI_DEVICE_CAICOS_6778 ||
                       device == (DWORD)V9X_PCI_DEVICE_CAICOS_6779)) {
        raise_mclk = v9x_eg_clk_caicos_mclk(report);
    }

    /* The voltage the faster level needs, before any clock rises. */
    if (report->plan.vddc > report->plan.boot_vddc) {
        report->vddc_status = v9x_eg_clk_run(
            V9X_ATOM_CMD_SET_VOLTAGE,
            v9x_eg_clocks_set_vddc_param(report->plan.vddc));
        changed = 1;
        wait = report->plan.voltage_time_us;
        if (wait > V9X_EG_CLK_VOLTAGE_WAIT_MAX_US) {
            wait = V9X_EG_CLK_VOLTAGE_WAIT_MAX_US;
        }
        v9x_eg_clk_delay(0, wait);
    }
    if (report->vddc_status == V9X_STATUS_OK && !v9x_eg_clk_bad_offset &&
        raise_sclk) {
        report->sclk_status = v9x_eg_clk_run(V9X_ATOM_CMD_SET_ENGINE_CLOCK,
                                             report->plan.sclk);
        changed = 1;
    }
    if (report->vddc_status == V9X_STATUS_OK &&
        report->sclk_status == V9X_STATUS_OK && !v9x_eg_clk_bad_offset &&
        raise_mclk) {
        report->mclk_status = v9x_eg_clk_run(V9X_ATOM_CMD_SET_MEMORY_CLOCK,
                                             report->plan.mclk);
        changed = 1;
    }
    report->after_sclk = v9x_eg_clk_get(V9X_ATOM_CMD_GET_ENGINE_CLOCK);
    report->after_mclk = v9x_eg_clk_get(V9X_ATOM_CMD_GET_MEMORY_CLOCK);

    if (report->vddc_status != V9X_STATUS_OK ||
        report->sclk_status != V9X_STATUS_OK ||
        report->mclk_status != V9X_STATUS_OK || v9x_eg_clk_bad_offset) {
        /* A table stopped part way: the hardware may be half set. The
         * engine is not claimed on it. */
        report->result = "set-failed";
    } else if (v9x_eg_clk_reached(report->after_sclk, report->plan.sclk) &&
               v9x_eg_clk_reached(report->after_mclk, report->plan.mclk)) {
        report->result = "set";
    } else {
        report->result = "set-not-read-back";
    }
    if (changed) {
        v9x_eg_clk_last_set = report->result;
        v9x_eg_clk_last_set_sclk = report->after_sclk;
        v9x_eg_clk_last_set_mclk = report->after_mclk;
        v9x_eg_clk_last_set_vddc = report->plan.vddc;
    }
    v9x_eg_clk_record(report);
    return report->vddc_status == V9X_STATUS_OK &&
           report->sclk_status == V9X_STATUS_OK &&
           report->mclk_status == V9X_STATUS_OK && !v9x_eg_clk_bad_offset;
}
