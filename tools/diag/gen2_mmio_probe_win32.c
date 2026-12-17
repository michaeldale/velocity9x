/*
 * V9XG2MM.EXE: Gen2 (865G) read-only MMIO and GTT snapshot.
 *
 * Phase 1 of docs\plans\intel-gen2-865g.md. Reads the IGD's and the host
 * bridge's config space, loads G2MM.VXD, and asks it for register offsets
 * (each read twice) and the whole GTT. Writes two files:
 *
 * C:\V9XDIAG\V9XG2MM.INI
 *   [Report]  build, stage reached, config words, status;
 *   [Host]    the host bridge's config space from 40h;
 *   [Stolen]  where the host bridge says graphics memory is;
 *   [Mmio]    every offset read, as R<offset>=first[,second if it moved],
 *             with Name.<offset> from Linux 4.4 i915_reg.h;
 *   [Display] whether pipe A and its plane are live;
 *   [Gtt]     what the table maps, and what the entries past it hold.
 * C:\V9XDIAG\V9XG2MM.BIN
 *   the 32768 GTT entries as read, 128 KB.
 *
 * The stages run from the safest read to the least, and each is flushed to
 * disk before it starts, so if one hangs the machine, Stage= names it. The
 * pipe's timings and the plane's registers are read only if PIPEACONF and
 * DSPACNTR say they are on: a disabled pipe's counters hard-locked the 945
 * (docs\decisions\2026-10-15-a-disabled-pipes-counters-hang-the-945.md).
 * The counters themselves are outside the VxD's windows altogether.
 *
 * Nothing on the device is written. The only config access is mechanism
 * #1 reads, CF8h restored after each.
 *
 * Sources: datasheet 252514-005 (82865G/GV); Linux 6.6
 * arch/x86/kernel/early-quirks.c and intel-gtt.c.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_G2MM_PATH        V9X_DIAG_PATH("V9XG2MM.INI")
#define V9X_G2MM_GTT_PATH    V9X_DIAG_PATH("V9XG2MM.BIN")
#define V9X_G2MM_VXD         "\\\\.\\G2MM.VXD"
#define V9X_G2MM_MAGIC       0x4d4d3247ul
#define V9X_G2MM_CAPTURE     1u
#define V9X_G2MM_WANT_GTT    1ul
#define V9X_G2MM_OFFSET_MAX  96u
#define V9X_G2MM_GTT_ENTRIES 32768u
#define V9X_G2MM_HEADER      8u
#define V9X_G2MM_GTT_LISTED  16u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_HOST_CONFIG      0x80000000ul
#define V9X_IGD_CONFIG       0x80001000ul

/* IGD config, 252514-005 3.7. The rehearsal has the 945's MMADR in BAR0. */
#ifdef G2_TEST_945
#define V9X_CFG_MMADR        0x10ul
#else
#define V9X_CFG_MMADR        0x14ul
#endif
#define V9X_MMADR_MASK       0xfff80000ul

/* Host bridge config, 252514-005 3.5. */
#define V9X_CFG_GC           0x52ul /* 6:4 GMS */
#define V9X_CFG_ESMRAMC      0x9eul /* 2:1 TSEG size, 0 TSEG enable */
#define V9X_CFG_TOUD         0xc4ul /* 15:3 address bits 31:19 */
#define V9X_TOUD_MASK        0xfff8ul

#define V9X_ST_SNAPSHOT_TAKEN  0x00000020ul
#define V9X_ST_GTT_READ        0x00000040ul

/* Linux intel-agp.h: bit 0 valid, 2:1 cached system memory. */
#define V9X_PTE_VALID        0x00000001ul
#define V9X_PTE_CACHED       0x00000006ul
#define V9X_PTE_ADDRESS_MASK 0xfffff000ul
#define V9X_PAGE_BYTES       0x1000ul

#define V9X_PGTBL_CTL        0x2020ul
#define V9X_PIPEACONF        0x70008ul
#define V9X_DSPACNTR         0x70180ul
#define V9X_ENABLE_BIT       0x80000000ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_g2mm_register {
    DWORD offset;
    const char *name;
};

/* Memory interface, ring and error state. */
static const struct v9x_g2mm_register v9x_command[] = {
#ifndef G2_TEST_945
    { 0x00070ul, "HIC" },
#endif
    { 0x02000ul, "FENCE0" },
    { 0x02004ul, "FENCE1" },
    { 0x02008ul, "FENCE2" },
    { 0x0200cul, "FENCE3" },
    { 0x02010ul, "FENCE4" },
    { 0x02014ul, "FENCE5" },
    { 0x02018ul, "FENCE6" },
    { 0x0201cul, "FENCE7" },
    { 0x02020ul, "PGTBL_CTL" },
    { 0x02024ul, "PGTBL_ER" },
    { 0x02030ul, "PRB0_TAIL" },
    { 0x02034ul, "PRB0_HEAD" },
    { 0x02038ul, "PRB0_START" },
    { 0x0203cul, "PRB0_CTL" },
    { 0x02080ul, "HWS_PGA" },
    { 0x02088ul, "IPEIR" },
    { 0x0208cul, "IPEHR" },
    { 0x02090ul, "INSTDONE" },
    { 0x02094ul, "NOPID" },
    { 0x020a0ul, "IER" },
    { 0x020a4ul, "IIR" },
    { 0x020a8ul, "IMR" },
    { 0x020acul, "ISR" },
    { 0x020b0ul, "EIR" },
    { 0x020b4ul, "EMR" },
    { 0x020b8ul, "ESR" },
    { 0x020c0ul, "INSTPM" },
    { 0x020c8ul, "ACTHD" },
    { 0x020ccul, "MEM_MODE" },
    { 0x020d0ul, "DMA_FADD" },
    { 0x020d8ul, "FW_BLC" },
    { 0x020e4ul, "MI_STATE" }
};

/* Display state that does not depend on which pipe is on. */
static const struct v9x_g2mm_register v9x_display[] = {
    { 0x06200ul, "DSPCLK_GATE_D" },
    { 0x06204ul, "RENCLK_GATE_D1" },
    { 0x06208ul, "RENCLK_GATE_D2" },
    { 0x61100ul, "ADPA" },
    { 0x61120ul, "DVOA" },
    { 0x61140ul, "DVOB" },
    { 0x61160ul, "DVOC" },
    { V9X_PIPEACONF, "PIPEACONF" },
    { 0x70030ul, "DSPARB" },
    { V9X_DSPACNTR, "DSPACNTR" },
    { 0x71400ul, "VGACNTRL" }
};

/* Read only while pipe A is on. */
static const struct v9x_g2mm_register v9x_pipe[] = {
    { 0x06000ul, "VGA0" },
    { 0x06004ul, "VGA1" },
    { 0x06010ul, "VGA_PD" },
    { 0x06014ul, "DPLL_A" },
    { 0x06040ul, "FPA0" },
    { 0x06044ul, "FPA1" },
    { 0x60000ul, "HTOTAL_A" },
    { 0x60004ul, "HBLANK_A" },
    { 0x60008ul, "HSYNC_A" },
    { 0x6000cul, "VTOTAL_A" },
    { 0x60010ul, "VBLANK_A" },
    { 0x60014ul, "VSYNC_A" },
    { 0x6001cul, "PIPEASRC" },
    { 0x70024ul, "PIPEASTAT" },
    { 0x70080ul, "CURACNTR" },
    { 0x70084ul, "CURABASE" },
    { 0x70088ul, "CURAPOS" },
    { 0x700a0ul, "CURSIZE" }
};

/* Read only while pipe A and plane A are on. */
static const struct v9x_g2mm_register v9x_plane[] = {
    { 0x70184ul, "DSPAADDR" },
    { 0x70188ul, "DSPASTRIDE" },
    { 0x7018cul, "DSPAPOS" },
    { 0x70190ul, "DSPASIZE" }
};

#define V9X_COUNT(table) (sizeof(table) / sizeof((table)[0]))

struct v9x_g2mm_request {
    DWORD base;
    DWORD flags;
    DWORD count;
    DWORD offsets[V9X_G2MM_OFFSET_MAX];
};

struct v9x_g2mm_result {
    DWORD magic;
    DWORD status;
    DWORD igd_id;
    DWORD base;
    DWORD accepted;
    DWORD refused_offset;
    DWORD gtt_entries;
    DWORD gtt_physical;
    DWORD offsets[V9X_G2MM_OFFSET_MAX];
    DWORD first[V9X_G2MM_OFFSET_MAX];
    DWORD second[V9X_G2MM_OFFSET_MAX];
    DWORD gtt[V9X_G2MM_GTT_ENTRIES];
};

/* The header must be the VxD's G2_HEADER_DWORDS long. */
typedef char v9x_g2mm_header_matches[
    offsetof(struct v9x_g2mm_result, offsets) ==
    sizeof(DWORD) * V9X_G2MM_HEADER ? 1 : -1];

static struct v9x_g2mm_request v9x_request;
static struct v9x_g2mm_result v9x_result;

static DWORD v9x_config_read(DWORD device, DWORD offset)
{
    DWORD saved;
    DWORD value;

    saved = v9x_inpd(V9X_PCI_ADDRESS);
    v9x_outpd(V9X_PCI_ADDRESS, device | (offset & 0xfcul));
    value = v9x_inpd(V9X_PCI_DATA);
    v9x_outpd(V9X_PCI_ADDRESS, saved);
    return value >> ((offset & 3ul) * 8ul);
}

static void v9x_hex(char *text, DWORD value, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    int index;

    for (index = 0; index < digits; ++index) {
        text[index] = hex[(value >> ((digits - 1 - index) * 4)) & 15ul];
    }
    text[digits] = '\0';
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_G2MM_PATH);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_flush(void)
{
    WritePrivateProfileStringA(0, 0, 0, V9X_G2MM_PATH);
}

/* Names the stage about to run and puts it on disk before it can hang.
 * WritePrivateProfile's flush reaches VCACHE only, hence the commit. */
static void v9x_stage(const char *name)
{
    HANDLE file;

    v9x_text("Report", "Stage", name);
    v9x_flush();
    file = CreateFileA(V9X_G2MM_PATH, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(file);
        CloseHandle(file);
    }
}

static void v9x_finish(const char *result, UINT code)
{
    v9x_text("Report", "Result", result);
    v9x_flush();
    ExitProcess(code);
}

static void v9x_offset_key(char *key, const char *prefix, DWORD offset)
{
    lstrcpyA(key, prefix);
    v9x_hex(key + lstrlenA(prefix), offset, 6);
}

/* The value the first read of the last capture returned, or 0. */
static DWORD v9x_value(DWORD offset)
{
    DWORD index;

    for (index = 0ul; index < v9x_result.accepted; ++index) {
        if (v9x_result.offsets[index] == offset) {
            return v9x_result.first[index];
        }
    }
    return 0ul;
}

/*
 * One DIOC capture of a register table, with the GTT if asked for. The
 * program ends here on any failure: a later stage has nothing to stand on.
 */
static void v9x_capture(const struct v9x_g2mm_register *table, DWORD count,
                        DWORD flags)
{
    HANDLE device;
    DWORD returned;
    DWORD index;
    BOOL ok;
    char key[24];
    char text[24];

    v9x_request.flags = flags;
    v9x_request.count = count;
    for (index = 0ul; index < count; ++index) {
        v9x_request.offsets[index] = table[index].offset;
    }

    device = CreateFileA(V9X_G2MM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_key("Report", "LoadError", GetLastError());
        v9x_finish("VXD-LOAD-FAILED", 2u);
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_G2MM_CAPTURE, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_G2MM_MAGIC) {
        v9x_key("Report", "Returned", returned);
        v9x_finish("DIOC-FAILED", 2u);
    }
    v9x_key("Report", "Status", v9x_result.status);
    v9x_key("Report", "IgdId", v9x_result.igd_id);
    v9x_key("Report", "Base", v9x_result.base);
    if ((v9x_result.status & V9X_ST_SNAPSHOT_TAKEN) == 0ul) {
        v9x_key("Report", "RefusedOffset", v9x_result.refused_offset);
        v9x_finish("REFUSED", 2u);
    }

    for (index = 0ul; index < v9x_result.accepted; ++index) {
        v9x_offset_key(key, "Name.", table[index].offset);
        v9x_text("Mmio", key, table[index].name);
        v9x_offset_key(key, "R", v9x_result.offsets[index]);
        v9x_hex(text, v9x_result.first[index], 8);
        if (v9x_result.second[index] != v9x_result.first[index]) {
            text[8] = ',';
            v9x_hex(text + 9, v9x_result.second[index], 8);
        }
        v9x_text("Mmio", key, text);
    }
}

/* The host bridge from 40h, four dwords to a line, lowest address first. */
static void v9x_publish_host(void)
{
    char key[4];
    char text[40];
    DWORD offset;
    DWORD word;

    for (offset = 0x40ul; offset < 0x100ul; offset += 16ul) {
        v9x_hex(key, offset, 2);
        for (word = 0ul; word < 4ul; ++word) {
            v9x_hex(text + word * 9ul,
                    v9x_config_read(V9X_HOST_CONFIG, offset + word * 4ul), 8);
            text[word * 9ul + 8ul] = word == 3ul ? '\0' : ' ';
        }
        v9x_text("Host", key, text);
    }
}

/*
 * Where stolen memory should be. There is no base register. Linux takes
 * TOUD plus TSEG's size (i865_stolen_base, with a FIXME asking whether that
 * always holds), and the ESMRAMC description agrees; the datasheet's own
 * worked example under GC puts it at TOUD. Both are published, and the GTT
 * decides.
 */
static void v9x_stolen(DWORD *low, DWORD *high)
{
    /* 252514-005 defines 1, 3 and 4. 2 and 5 are Linux's, for the 855. */
    static const DWORD stolen_mb[8] = { 0ul, 1ul, 4ul, 8ul, 16ul, 32ul,
                                        0ul, 0ul };
    DWORD gc;
    DWORD esmramc;
    DWORD toud;
    DWORD tseg;

    gc = v9x_config_read(V9X_HOST_CONFIG, V9X_CFG_GC) & 0xfful;
    esmramc = v9x_config_read(V9X_HOST_CONFIG, V9X_CFG_ESMRAMC) & 0xfful;
    toud = v9x_config_read(V9X_HOST_CONFIG, V9X_CFG_TOUD) & 0xfffful;
    tseg = 0ul;
    if ((esmramc & 1ul) != 0ul) {
        tseg = (esmramc & 6ul) == 6ul ? 0x100000ul :
               (esmramc & 6ul) == 4ul ? 0x80000ul : 0ul;
    }
    *low = (toud & V9X_TOUD_MASK) << 16;
    *high = *low + tseg;

    v9x_key("Stolen", "Gc", gc);
    v9x_key("Stolen", "Esmramc", esmramc);
    v9x_key("Stolen", "Toud", toud);
    v9x_key("Stolen", "TsegBytes", tseg);
    v9x_key("Stolen", "StolenBytes", stolen_mb[(gc >> 4) & 7ul] << 20);
    v9x_key("Stolen", "BaseIfToud", *low);
    v9x_key("Stolen", "BaseIfToudPlusTseg", *high);
}

/*
 * What the table maps from entry 0, then what the rest of it holds. The
 * rest matters because a texture pool needs entries it can take: a 945's
 * BIOS fills them with one value, a GMA 3150's leaves them unset.
 */
static void v9x_publish_gtt(DWORD low, DWORD high)
{
    char key[16];
    DWORD index;
    DWORD raw;
    DWORD run;
    DWORD valid;
    DWORD cached;
    DWORD zero;
    DWORD same;
    DWORD other;
    DWORD first;

    valid = 0ul;
    cached = 0ul;
    for (index = 0ul; index < V9X_G2MM_GTT_ENTRIES; ++index) {
        raw = v9x_result.gtt[index];
        if ((raw & V9X_PTE_VALID) != 0ul) {
            ++valid;
            if ((raw & V9X_PTE_CACHED) != 0ul) {
                ++cached;
            }
        }
    }

    /* Consecutive valid pages from entry 0. */
    first = v9x_result.gtt[0];
    run = 0ul;
    while (run < V9X_G2MM_GTT_ENTRIES &&
           (v9x_result.gtt[run] & V9X_PTE_VALID) != 0ul &&
           (v9x_result.gtt[run] & V9X_PTE_ADDRESS_MASK) ==
               (first & V9X_PTE_ADDRESS_MASK) + run * V9X_PAGE_BYTES) {
        ++run;
    }

    v9x_key("Gtt", "TableAt", v9x_result.gtt_physical);
    v9x_key("Gtt", "Entries", v9x_result.gtt_entries);
    v9x_key("Gtt", "Valid", valid);
    v9x_key("Gtt", "ValidCached", cached);
    v9x_key("Gtt", "Entry0000", first);
    v9x_key("Gtt", "RunFromZero", run);
    v9x_text("Gtt", "Entry0Is",
             run == 0ul ? "not-valid" :
             (first & V9X_PTE_ADDRESS_MASK) == high ?
                 (low == high ? "toud-no-tseg" : "toud-plus-tseg") :
             (first & V9X_PTE_ADDRESS_MASK) == low ? "toud" : "neither");

    /* The rest, against its own first entry; strays are listed. */
    zero = 0ul;
    same = 0ul;
    other = 0ul;
    for (index = run; index < V9X_G2MM_GTT_ENTRIES; ++index) {
        raw = v9x_result.gtt[index];
        if (raw == v9x_result.gtt[run]) {
            ++same;
        } else {
            if (other < V9X_G2MM_GTT_LISTED) {
                lstrcpyA(key, "Entry");
                v9x_hex(key + 5, index, 4);
                v9x_key("Gtt", key, raw);
            }
            ++other;
        }
        if (raw == 0ul) {
            ++zero;
        }
    }
    if (run < V9X_G2MM_GTT_ENTRIES) {
        v9x_key("Gtt", "RestFirstValue", v9x_result.gtt[run]);
    }
    v9x_key("Gtt", "RestSameAsFirst", same);
    v9x_key("Gtt", "RestDifferent", other);
    v9x_key("Gtt", "RestZero", zero);
}

static void v9x_save_gtt(void)
{
    HANDLE file;
    DWORD written;
    BOOL ok;

    written = 0ul;
    ok = FALSE;
    file = CreateFileA(V9X_G2MM_GTT_PATH, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file != INVALID_HANDLE_VALUE) {
        ok = WriteFile(file, v9x_result.gtt, sizeof(v9x_result.gtt), &written,
                       0);
        CloseHandle(file);
    }
    v9x_text("Gtt", "Saved",
             ok && written == sizeof(v9x_result.gtt) ? "yes" : "no");
}

void __stdcall V9xGen2MmioEntry(void)
{
    DWORD mmadr;
    DWORD low;
    DWORD high;
    DWORD pipe;
    DWORD plane;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_G2MM_PATH);
    DeleteFileA(V9X_G2MM_GTT_PATH);
    v9x_text("Report", "Tool", "V9XG2MM");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_text("Report", "Access", "mmio-read-only");
#ifdef G2_TEST_945
    v9x_text("Report", "Rehearsal", "945");
#endif

    v9x_stage("config");
    mmadr = v9x_config_read(V9X_IGD_CONFIG, V9X_CFG_MMADR);
    v9x_key("Report", "Igd", v9x_config_read(V9X_IGD_CONFIG, 0ul));
    v9x_key("Report", "HostBridge", v9x_config_read(V9X_HOST_CONFIG, 0ul));
    v9x_key("Report", "Mmadr", mmadr);
    v9x_request.base = mmadr & V9X_MMADR_MASK;

    /* The IGD is checked again in the VxD; this names the reason first. */
    v9x_stage("command");
    v9x_capture(v9x_command, V9X_COUNT(v9x_command), 0ul);
    v9x_key("Report", "PgtblCtl", v9x_value(V9X_PGTBL_CTL));
    v9x_publish_host();
    v9x_stolen(&low, &high);

    v9x_stage("display");
    v9x_capture(v9x_display, V9X_COUNT(v9x_display), 0ul);
    pipe = v9x_value(V9X_PIPEACONF) & V9X_ENABLE_BIT;
    plane = v9x_value(V9X_DSPACNTR) & V9X_ENABLE_BIT;
    v9x_text("Display", "PipeA", pipe != 0ul ? "live" : "off");
    v9x_text("Display", "PlaneA", plane != 0ul ? "live" : "off");

    if (pipe != 0ul) {
        v9x_stage("pipe");
        v9x_capture(v9x_pipe, V9X_COUNT(v9x_pipe), 0ul);
        if (plane != 0ul) {
            v9x_stage("plane");
            v9x_capture(v9x_plane, V9X_COUNT(v9x_plane), 0ul);
        }
    }

    v9x_stage("gtt");
    v9x_capture(v9x_command, 0ul, V9X_G2MM_WANT_GTT);
    if ((v9x_result.status & V9X_ST_GTT_READ) == 0ul) {
        v9x_finish("GTT-NOT-READ", 3u);
    }
    v9x_publish_gtt(low, high);
    v9x_save_gtt();

    v9x_stage("done");
    v9x_finish("COMPLETE", 0u);
}
