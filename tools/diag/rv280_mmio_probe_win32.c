/*
 * V9XR2MM.EXE: ATI Radeon 9250 / 9200SE (RV280, 1002:5960 / 5964)
 * read-only register snapshot.
 *
 * Phase 2 of docs\plans\ati-rv280-radeon-9250.md, after the RS690's
 * V9XRSMM. Finds the card by a PCI scan (configuration mechanism #1, CF8h
 * restored after each read), loads R2MM.VXD, and asks it for register
 * offsets through the 64 KiB register BAR, each read twice. Writes
 * C:\V9XDIAG\V9XR2MM.INI:
 *
 *   [Report]  build, the device found, its BARs, the VxD's status;
 *   [Mmio]    every offset read, as R<offset>=first[,second if it moved],
 *             with Name.<offset> from xf86-video-ati's radeon_reg.h;
 *   [Decode]  memory size, where the frame buffer sits in the GPU's
 *             address space (MC_FB_LOCATION), the 2D engine's state, the
 *             CP's mode, and the CRTC's scanout: depth, pitch, offset.
 *
 * What the plan needs from it: whether the 2D engine is idle as the BIOS
 * left it, the GPU address of the VBE scanout, and the card's real memory.
 * Nothing on the device is written.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_R2MM_PATH        V9X_DIAG_PATH("V9XR2MM.INI")
#define V9X_R2MM_VXD         "\\\\.\\R2MM.VXD"
#define V9X_R2MM_MAGIC       0x4d4d3252ul
#define V9X_R2MM_CAPTURE     1u
#define V9X_R2MM_OFFSET_MAX  256u
#define V9X_R2MM_HEADER      16u
#define V9X_R2MM_MMIO_BYTES  0x00010000ul
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_9250      0x5960ul
#define V9X_DEVICE_9200SE    0x5964ul
#define V9X_DEVICE_X600      0x5b62ul

#define V9X_ST_SNAPSHOT_TAKEN  0x00000020ul

/* Register offsets the decode reads back (radeon_reg.h). */
#define V9X_R2_CRTC_GEN_CNTL      0x0050ul
#define V9X_R2_CRTC_STATUS        0x005cul
#define V9X_R2_CONFIG_MEMSIZE     0x00f8ul
#define V9X_R2_CONFIG_APER_0_BASE 0x0100ul
#define V9X_R2_CONFIG_APER_SIZE   0x0108ul
#define V9X_R2_MC_FB_LOCATION     0x0148ul
#define V9X_R2_MC_AGP_LOCATION    0x014cul
#define V9X_R2_CRTC_H_TOTAL_DISP  0x0200ul
#define V9X_R2_CRTC_V_TOTAL_DISP  0x0208ul
#define V9X_R2_CRTC_OFFSET        0x0224ul
#define V9X_R2_CRTC_OFFSET_CNTL   0x0228ul
#define V9X_R2_CRTC_PITCH         0x022cul
#define V9X_R2_DISPLAY_BASE_ADDR  0x023cul
#define V9X_R2_CP_CSQ_CNTL        0x0740ul
#define V9X_R2_RBBM_STATUS        0x0e40ul
#define V9X_R2_PCI_COPY           0x0f00ul
#define V9X_R2_DST_PITCH_OFFSET   0x142cul
#define V9X_R2_SRC_PITCH_OFFSET   0x1428ul
#define V9X_R2_DEFAULT_OFFSET     0x16e0ul
#define V9X_R2_DEFAULT_PITCH      0x16e4ul
#define V9X_R2_RB3D_DSTCACHE      0x325cul

/*
 * Field layouts, same source. MC_FB_LOCATION 15:0 the frame buffer's
 * start >> 16, 31:16 its last byte >> 16 (radeon_driver.c:1528). RBBM_STATUS
 * 6:0 free FIFO entries, bit 31 active. CP_CSQ_CNTL 31:28 the CP's mode.
 * A pitch-offset register: offset >> 10 in 21:0, pitch / 64 in 29:22.
 * CRTC_GEN_CNTL 11:8 the pixel width code (2 = 8 bpp, 3 = 15, 4 = 16,
 * 6 = 32), bit 25 CRTC_EN, bit 26 display disable. CRTC_PITCH 10:0 the
 * pitch in units of 8 pixels. CRTC_STATUS bit 0 in vertical blank.
 * CRTC_H_TOTAL_DISP 24:16 (h display / 8) - 1; CRTC_V_TOTAL_DISP 26:16
 * v display - 1. CRTC_OFFSET 26:0 the scanout's byte offset.
 */
#define V9X_R2_FB_MASK            0x0000fffful
#define V9X_R2_FB_SHIFT           16u
#define V9X_R2_FIFO_MASK          0x0000007ful
#define V9X_R2_ACTIVE             0x80000000ul
#define V9X_R2_CSQ_SHIFT          28u
#define V9X_R2_PO_OFFSET_MASK     0x003ffffful
#define V9X_R2_PO_OFFSET_SHIFT    10u
#define V9X_R2_PO_PITCH_SHIFT     22u
#define V9X_R2_PO_PITCH_MASK      0xfful
#define V9X_R2_PO_PITCH_UNIT      64ul
#define V9X_R2_PIX_WIDTH_SHIFT    8u
#define V9X_R2_PIX_WIDTH_MASK     0xful
#define V9X_R2_CRTC_EN            0x02000000ul
#define V9X_R2_PITCH_MASK         0x7fful
#define V9X_R2_PITCH_UNIT         8ul
#define V9X_R2_IN_VBLANK          0x00000001ul
#define V9X_R2_H_DISP_SHIFT       16u
#define V9X_R2_H_DISP_MASK        0x1fful
#define V9X_R2_V_DISP_SHIFT       16u
#define V9X_R2_V_DISP_MASK        0x7fful
#define V9X_R2_OFFSET_MASK        0x07fffffful

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_r2mm_register {
    DWORD offset;
    const char *name;
};

static const struct v9x_r2mm_register v9x_registers[] = {
    { 0x0010ul, "BIOS_0_SCRATCH" },
    { 0x0014ul, "BIOS_1_SCRATCH" },
    { 0x0018ul, "BIOS_2_SCRATCH" },
    { 0x001cul, "BIOS_3_SCRATCH" },
    { 0x0020ul, "BIOS_4_SCRATCH" },
    { 0x0024ul, "BIOS_5_SCRATCH" },
    { 0x0028ul, "BIOS_6_SCRATCH" },
    { 0x002cul, "BIOS_7_SCRATCH" },
    { 0x0030ul, "BUS_CNTL" },
    { 0x0040ul, "GEN_INT_CNTL" },
    { 0x0044ul, "GEN_INT_STATUS" },
    { 0x0050ul, "CRTC_GEN_CNTL" },
    { 0x0054ul, "CRTC_EXT_CNTL" },
    { 0x0058ul, "DAC_CNTL" },
    { 0x005cul, "CRTC_STATUS" },
    { 0x00e0ul, "CONFIG_CNTL" },
    { 0x00e4ul, "CONFIG_XSTRAP" },
    { 0x00f0ul, "RBBM_SOFT_RESET" },
    { 0x00f8ul, "CONFIG_MEMSIZE" },
    { 0x0100ul, "CONFIG_APER_0_BASE" },
    { 0x0104ul, "CONFIG_APER_1_BASE" },
    { 0x0108ul, "CONFIG_APER_SIZE" },
    { 0x0130ul, "HOST_PATH_CNTL" },
    { 0x0140ul, "MEM_CNTL" },
    { 0x0148ul, "MC_FB_LOCATION" },
    { 0x014cul, "MC_AGP_LOCATION" },
    { 0x0200ul, "CRTC_H_TOTAL_DISP" },
    { 0x0204ul, "CRTC_H_SYNC_STRT_WID" },
    { 0x0208ul, "CRTC_V_TOTAL_DISP" },
    { 0x020cul, "CRTC_V_SYNC_STRT_WID" },
    { 0x0210ul, "CRTC_VLINE_CRNT_VLINE" },
    { 0x0214ul, "CRTC_CRNT_FRAME" },
    { 0x0218ul, "CRTC_GUI_TRIG_VLINE" },
    { 0x0224ul, "CRTC_OFFSET" },
    { 0x0228ul, "CRTC_OFFSET_CNTL" },
    { 0x022cul, "CRTC_PITCH" },
    { 0x023cul, "DISPLAY_BASE_ADDR" },
    { 0x0700ul, "CP_RB_BASE" },
    { 0x0704ul, "CP_RB_CNTL" },
    { 0x0710ul, "CP_RB_RPTR" },
    { 0x0714ul, "CP_RB_WPTR" },
    { 0x0740ul, "CP_CSQ_CNTL" },
    { 0x0b00ul, "SURFACE_CNTL" },
    { 0x0e40ul, "RBBM_STATUS" },
    { 0x0f00ul, "PCI_COPY_ID" },
    { 0x0f04ul, "PCI_COPY_COMMAND" },
    { 0x0f08ul, "PCI_COPY_CLASS" },
    { 0x1428ul, "SRC_PITCH_OFFSET" },
    { 0x142cul, "DST_PITCH_OFFSET" },
    { 0x146cul, "DP_GUI_MASTER_CNTL" },
    { 0x147cul, "DP_BRUSH_FRGD_CLR" },
    { 0x15c0ul, "SRC_SC_BOTTOM_RIGHT" },
    { 0x16c0ul, "DP_CNTL" },
    { 0x16c4ul, "DP_DATATYPE" },
    { 0x16ccul, "DP_WRITE_MASK" },
    { 0x16e0ul, "DEFAULT_OFFSET" },
    { 0x16e4ul, "DEFAULT_PITCH" },
    { 0x16e8ul, "DEFAULT_SC_BOTTOM_RIGHT" },
    { 0x1714ul, "DSTCACHE_CTLSTAT" }
};

/* The R100/R200 destination-cache registers, read on the RV280 only. */
static const struct v9x_r2mm_register v9x_registers_rv280[] = {
    { 0x325cul, "RB3D_DSTCACHE_CTLSTAT" },
    { 0x3428ul, "RB2D_DSTCACHE_MODE" },
    { 0x342cul, "RB2D_DSTCACHE_CTLSTAT" }
};

/*
 * The X600 (RV380, R300 class) instead: the R300 register set the RS690
 * and RV515 probes read, which xf86-video-ati 6.14.6's radeon_reg.h names
 * (R300_DST_PIPE_CONFIG, R300_GB_*, R400_GB_PIPE_SELECT, R300_RB3D_
 * DSTCACHE_CTLSTAT, VAP_*). 325Ch and 3428h are left out: RADEONEngine
 * Flush uses them only up to the RV280, and the R300-class probes never
 * read them.
 */
static const struct v9x_r2mm_register v9x_registers_rv380[] = {
    { 0x170cul, "DST_PIPE_CONFIG" },
    { 0x2080ul, "VAP_CNTL" },
    { 0x2084ul, "VAP_VF_CNTL" },
    { 0x2140ul, "VAP_CNTL_STATUS" },
    { 0x342cul, "RB2D_DSTCACHE_CTLSTAT" },
    { 0x4008ul, "GB_ENABLE" },
    { 0x4018ul, "GB_TILE_CONFIG" },
    { 0x401cul, "GB_SELECT" },
    { 0x4020ul, "GB_AA_CONFIG" },
    { 0x4024ul, "GB_FIFO_SIZE" },
    { 0x402cul, "GB_PIPE_SELECT" },
    { 0x4e4cul, "RB3D_DSTCACHE_CTLSTAT_R300" }
};

#define V9X_REGISTER_COUNT (sizeof(v9x_registers) / sizeof(v9x_registers[0]))
#define V9X_RV280_EXTRA_COUNT \
    (sizeof(v9x_registers_rv280) / sizeof(v9x_registers_rv280[0]))
#define V9X_RV380_EXTRA_COUNT \
    (sizeof(v9x_registers_rv380) / sizeof(v9x_registers_rv380[0]))

typedef char v9x_r2mm_list_fits[
    V9X_REGISTER_COUNT + V9X_RV380_EXTRA_COUNT + 6u <= V9X_R2MM_OFFSET_MAX ?
    1 : -1];

/* CRTC_GEN_CNTL's pixel width code, as bits per pixel; 0 = not one this
 * driver uses. */
static const DWORD v9x_pix_widths[16] = {
    0ul, 0ul, 8ul, 15ul, 16ul, 24ul, 32ul, 0ul,
    0ul, 0ul, 0ul, 0ul, 0ul, 0ul, 0ul, 0ul
};

struct v9x_r2mm_request {
    DWORD config;
    DWORD count;
    DWORD offsets[V9X_R2MM_OFFSET_MAX];
};

struct v9x_r2mm_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar2;
    DWORD accepted;
    DWORD memsize;
    DWORD cf8;
    DWORD refused_offset;
    DWORD config;
    DWORD bar2_high;
    DWORD pci_copy;
    DWORD reserved[5];
    DWORD offsets[V9X_R2MM_OFFSET_MAX];
    DWORD first[V9X_R2MM_OFFSET_MAX];
    DWORD second[V9X_R2MM_OFFSET_MAX];
};

/* The header must be the VxD's RS_HEADER_DWORDS long. */
typedef char v9x_r2mm_header_matches[
    offsetof(struct v9x_r2mm_result, offsets) ==
    sizeof(DWORD) * V9X_R2MM_HEADER ? 1 : -1];

static struct v9x_r2mm_request v9x_request;
static struct v9x_r2mm_result v9x_result;
static DWORD v9x_values[V9X_R2MM_MMIO_BYTES / 4u];

/*
 * /pll: PLL registers by index, read by the VxD through CLOCK_CNTL_INDEX /
 * CLOCK_CNTL_DATA with PLL_WR_EN clear (radeon_reg.h, xf86-video-ati
 * 6.14.6 RADEONINPLL). Asked for as V9X_R2MM_PLL_FLAG + index.
 */
#define V9X_R2MM_PLL_FLAG          0x00010000ul
#define V9X_R2MM_PLL_MASK          0x0000003ful
#define V9X_PLL_CLK_PIN_CNTL       0x01ul
#define V9X_PLL_M_SPLL_REF_FB_DIV  0x0aul
#define V9X_PLL_SPLL_CNTL          0x0cul
#define V9X_PLL_SCLK_CNTL          0x0dul
#define V9X_PLL_MPLL_CNTL          0x0eul
#define V9X_PLL_MCLK_CNTL          0x12ul

static const struct v9x_r2mm_register v9x_pll_registers[] = {
    { V9X_PLL_CLK_PIN_CNTL, "CLK_PIN_CNTL" },
    { V9X_PLL_M_SPLL_REF_FB_DIV, "M_SPLL_REF_FB_DIV" },
    { V9X_PLL_SPLL_CNTL, "SPLL_CNTL" },
    { V9X_PLL_SCLK_CNTL, "SCLK_CNTL" },
    { V9X_PLL_MPLL_CNTL, "MPLL_CNTL" },
    { V9X_PLL_MCLK_CNTL, "MCLK_CNTL" }
};

#define V9X_PLL_COUNT \
    (sizeof(v9x_pll_registers) / sizeof(v9x_pll_registers[0]))

static DWORD v9x_pll_values[V9X_R2MM_PLL_MASK + 1ul];

/* Non-zero when the command line holds the word. */
static int v9x_has_switch(const char *word)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(word);

    for (; *line != '\0'; ++line) {
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, line,
                           length, word, length) == CSTR_EQUAL) {
            return 1;
        }
        if (line[1] == '\0') {
            break;
        }
    }
    return 0;
}

static DWORD v9x_config_read(DWORD device, DWORD offset)
{
    DWORD saved;
    DWORD value;

    saved = v9x_inpd(V9X_PCI_ADDRESS);
    v9x_outpd(V9X_PCI_ADDRESS, device | (offset & 0xfcul));
    value = v9x_inpd(V9X_PCI_DATA);
    v9x_outpd(V9X_PCI_ADDRESS, saved);
    return value;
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

static void v9x_decimal(char *text, DWORD value)
{
    char digits[11];
    int count;
    int at;

    count = 0;
    do {
        digits[count++] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    at = 0;
    while (count != 0) {
        text[at++] = digits[--count];
    }
    text[at] = '\0';
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    WritePrivateProfileStringA(section, key, text, V9X_R2MM_PATH);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_decimal(text, value);
    WritePrivateProfileStringA(section, key, text, V9X_R2MM_PATH);
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_R2MM_PATH);
}

static void v9x_yes_no(const char *section, const char *key, int value)
{
    v9x_text(section, key, value ? "yes" : "no");
}

/* Offsets stay below 10000h, so four hex digits. */
static void v9x_offset_key(char *key, const char *prefix, DWORD offset)
{
    lstrcpyA(key, prefix);
    v9x_hex(key + lstrlenA(prefix), offset, 4);
}

static void v9x_request_add(const struct v9x_r2mm_register *list,
                            DWORD count)
{
    char key[24];
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        v9x_request.offsets[v9x_request.count++] = list[index].offset;
        v9x_offset_key(key, "Name.", list[index].offset);
        v9x_text("Mmio", key, list[index].name);
    }
}

static void v9x_request_build(int r300, int pll)
{
    DWORD index;

    v9x_request.count = 0ul;
    v9x_request_add(v9x_registers, V9X_REGISTER_COUNT);
    if (r300) {
        v9x_request_add(v9x_registers_rv380, V9X_RV380_EXTRA_COUNT);
    } else {
        v9x_request_add(v9x_registers_rv280, V9X_RV280_EXTRA_COUNT);
    }
    if (pll) {
        for (index = 0ul; index < V9X_PLL_COUNT; ++index) {
            v9x_request.offsets[v9x_request.count++] =
                V9X_R2MM_PLL_FLAG | v9x_pll_registers[index].offset;
        }
    }
}

/* One DIOC capture of v9x_request. Returns nonzero on a snapshot. */
static int v9x_capture(void)
{
    HANDLE device;
    DWORD returned;
    BOOL ok;

    device = CreateFileA(V9X_R2MM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Report", "Result", "VXD-LOAD-FAILED");
        v9x_key("Report", "LoadError", GetLastError());
        return 0;
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_R2MM_CAPTURE, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_R2MM_MAGIC) {
        v9x_text("Report", "Result", "DIOC-FAILED");
        v9x_key("Report", "Returned", returned);
        return 0;
    }
    return (v9x_result.status & V9X_ST_SNAPSHOT_TAKEN) != 0ul;
}

static void v9x_publish_mmio(void)
{
    char key[24];
    char text[24];
    DWORD index;
    DWORD offset;

    for (index = 0ul; index < v9x_result.accepted; ++index) {
        offset = v9x_result.offsets[index];
        v9x_hex(text, v9x_result.first[index], 8);
        if (v9x_result.second[index] != v9x_result.first[index]) {
            text[8] = ',';
            v9x_hex(text + 9, v9x_result.second[index], 8);
        }
        if ((offset & V9X_R2MM_PLL_FLAG) != 0ul) {
            offset &= V9X_R2MM_PLL_MASK;
            lstrcpyA(key, "Pll");
            v9x_hex(key + 3, offset, 2);
            v9x_text("Pll", key, text);
            v9x_pll_values[offset] = v9x_result.first[index];
            continue;
        }
        v9x_offset_key(key, "R", offset);
        v9x_text("Mmio", key, text);
        v9x_values[offset >> 2] = v9x_result.first[index];
    }
}

/*
 * The video BIOS shadow at C0000h, as a Win32 process on Windows 9x sees
 * the first megabyte, and the legacy (COMBIOS) PLL information block
 * xf86-video-ati 6.14.6 RADEONGetClockInfoFromBIOS reads
 * (radeon_bios.c:983-1021): the ROM header at the word at 48h, the PLL
 * block at the header's word 30h; in it, in units of 10 kHz, the memory
 * clock at 08h, the engine clock at 0Ah, the reference frequency at 0Eh,
 * the reference divider at 10h. An ATOM BIOS ("ATOM" at header + 4) keeps
 * these elsewhere and is only named. Writes C:\V9XDIAG\V9XROM.BIN.
 */
#define V9X_ROM_LINEAR      0x000c0000ul
#define V9X_ROM_BYTES       0x00010000ul
#define V9X_ROM_HEADER_PTR  0x48u
#define V9X_ROM_PLL_PTR     0x30u
#define V9X_ROM_PATH        V9X_DIAG_PATH("V9XROM.BIN")

static DWORD v9x_rom_reference;
static DWORD v9x_rom_reference_div;

static DWORD v9x_rom16(const BYTE *rom, DWORD at)
{
    if (at + 1ul >= V9X_ROM_BYTES) {
        return 0ul;
    }
    return (DWORD)rom[at] | ((DWORD)rom[at + 1ul] << 8);
}

static void v9x_rom_report(void)
{
    const BYTE *rom = (const BYTE *)V9X_ROM_LINEAR;
    HANDLE file;
    DWORD written;
    DWORD header;
    DWORD pll;

    if (IsBadReadPtr(rom, V9X_ROM_BYTES)) {
        v9x_text("Rom", "Result", "NOT-READABLE");
        return;
    }
    file = CreateFileA(V9X_ROM_PATH, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file != INVALID_HANDLE_VALUE) {
        WriteFile(file, rom, V9X_ROM_BYTES, &written, 0);
        CloseHandle(file);
    }
    v9x_key("Rom", "Signature", v9x_rom16(rom, 0ul));
    header = v9x_rom16(rom, V9X_ROM_HEADER_PTR);
    v9x_key("Rom", "HeaderStart", header);
    if (header + 8ul < V9X_ROM_BYTES && rom[header + 4ul] == 'A' &&
        rom[header + 5ul] == 'T' && rom[header + 6ul] == 'O' &&
        rom[header + 7ul] == 'M') {
        v9x_text("Rom", "Result", "ATOMBIOS");
        return;
    }
    pll = v9x_rom16(rom, header + V9X_ROM_PLL_PTR);
    v9x_key("Rom", "PllBlock", pll);
    if (pll == 0ul || pll + 0x12ul >= V9X_ROM_BYTES) {
        v9x_text("Rom", "Result", "NO-PLL-BLOCK");
        return;
    }
    v9x_number("Rom", "PllBlockRevision", rom[pll]);
    v9x_number("Rom", "MemoryClock10kHz", v9x_rom16(rom, pll + 0x08ul));
    v9x_number("Rom", "EngineClock10kHz", v9x_rom16(rom, pll + 0x0aul));
    v9x_rom_reference = v9x_rom16(rom, pll + 0x0eul);
    v9x_rom_reference_div = v9x_rom16(rom, pll + 0x10ul);
    v9x_number("Rom", "ReferenceFreq10kHz", v9x_rom_reference);
    v9x_number("Rom", "ReferenceDiv", v9x_rom_reference_div);
    v9x_text("Rom", "Result", "COMBIOS");
}

/*
 * The engine and memory clocks from the PLL, as xf86-video-ati 6.14.6's
 * calc_eng_mem_clock inverts them (radeon_pm.c:43-76): clock =
 * 2 x feedback divider x reference / reference divider / post divider.
 * M_SPLL_REF_FB_DIV (PLL 0Ah): 7:0 the reference divider, 15:8 the memory
 * PLL's feedback divider, 23:16 the engine PLL's. SCLK_CNTL (0Dh) and
 * MCLK_CNTL (12h) 2:0 the source select, 1/2/3/4 for a post divider of
 * 1/2/4/8 (RADEONSetEngineClock's switch). The reference comes from the
 * BIOS (/rom); without it only the dividers are published.
 */
static DWORD v9x_post_divider(DWORD select)
{
    switch (select & 7ul) {
    case 1ul:
        return 1ul;
    case 2ul:
        return 2ul;
    case 3ul:
        return 4ul;
    case 4ul:
        return 8ul;
    default:
        return 0ul;
    }
}

static void v9x_pll_decode(void)
{
    DWORD divs = v9x_pll_values[V9X_PLL_M_SPLL_REF_FB_DIV];
    DWORD ref_div = divs & 0xfful;
    DWORD mfb = (divs >> 8) & 0xfful;
    DWORD sfb = (divs >> 16) & 0xfful;
    DWORD spost = v9x_post_divider(v9x_pll_values[V9X_PLL_SCLK_CNTL]);
    DWORD mpost = v9x_post_divider(v9x_pll_values[V9X_PLL_MCLK_CNTL]);

    v9x_number("Clocks", "RefDiv", ref_div);
    v9x_number("Clocks", "EngineFbDiv", sfb);
    v9x_number("Clocks", "MemoryFbDiv", mfb);
    v9x_number("Clocks", "EnginePostDiv", spost);
    v9x_number("Clocks", "MemoryPostDiv", mpost);
    if (v9x_rom_reference == 0ul || ref_div == 0ul) {
        v9x_text("Clocks", "Result", "NO-REFERENCE");
        return;
    }
    if (spost != 0ul) {
        v9x_number("Clocks", "Engine10kHz",
                   2ul * sfb * v9x_rom_reference / ref_div / spost);
    }
    if (mpost != 0ul) {
        v9x_number("Clocks", "Memory10kHz",
                   2ul * mfb * v9x_rom_reference / ref_div / mpost);
    }
    v9x_text("Clocks", "Result", "COMPLETE");
}

static DWORD v9x_value(DWORD offset)
{
    return v9x_values[offset >> 2];
}

/* The first RV280 or X600 on buses 0-15, function 0; 0 if none. An AGP or
 * PCIe card sits behind a bridge, so not on bus 0. */
static DWORD v9x_find_device(void)
{
    DWORD bus;
    DWORD slot;
    DWORD config;
    DWORD id;

    for (bus = 0ul; bus < V9X_PCI_BUSES; ++bus) {
        for (slot = 0ul; slot < V9X_PCI_DEVICES; ++slot) {
            config = V9X_PCI_ENABLE | (bus << 16) | (slot << 11);
            id = v9x_config_read(config, 0ul);
            if ((id & 0xfffful) == V9X_VENDOR_ATI &&
                ((id >> 16) == V9X_DEVICE_9250 ||
                 (id >> 16) == V9X_DEVICE_9200SE ||
                 (id >> 16) == V9X_DEVICE_X600)) {
                return config;
            }
        }
    }
    return 0ul;
}

static DWORD v9x_fb_start(void)
{
    return (v9x_value(V9X_R2_MC_FB_LOCATION) & V9X_R2_FB_MASK) <<
           V9X_R2_FB_SHIFT;
}

/* A pitch-offset register as its byte offset and byte pitch. */
static void v9x_decode_pitch_offset(const char *name, DWORD value)
{
    char key[40];

    lstrcpyA(key, name);
    lstrcatA(key, "Offset");
    v9x_key("Decode", key,
            (value & V9X_R2_PO_OFFSET_MASK) << V9X_R2_PO_OFFSET_SHIFT);
    lstrcpyA(key, name);
    lstrcatA(key, "PitchBytes");
    v9x_number("Decode", key,
               ((value >> V9X_R2_PO_PITCH_SHIFT) & V9X_R2_PO_PITCH_MASK) *
               V9X_R2_PO_PITCH_UNIT);
}

static void v9x_decode(void)
{
    DWORD value;
    DWORD width;
    DWORD bpp;

    value = v9x_value(V9X_R2_CONFIG_MEMSIZE);
    v9x_key("Decode", "MemoryBytes", value);
    v9x_number("Decode", "MemoryMiB", value >> 20);
    v9x_key("Decode", "Aperture0Base", v9x_value(V9X_R2_CONFIG_APER_0_BASE));
    v9x_key("Decode", "ApertureSize", v9x_value(V9X_R2_CONFIG_APER_SIZE));
    v9x_key("Decode", "FbStart", v9x_fb_start());
    v9x_key("Decode", "FbLast",
            (v9x_value(V9X_R2_MC_FB_LOCATION) & 0xffff0000ul) | 0xfffful);
    v9x_key("Decode", "AgpLocation", v9x_value(V9X_R2_MC_AGP_LOCATION));
    value = v9x_value(V9X_R2_RBBM_STATUS);
    v9x_yes_no("Decode", "GuiActive", (value & V9X_R2_ACTIVE) != 0ul);
    v9x_number("Decode", "CmdFifoFree", value & V9X_R2_FIFO_MASK);
    v9x_number("Decode", "CpCsqMode",
               v9x_value(V9X_R2_CP_CSQ_CNTL) >> V9X_R2_CSQ_SHIFT);
    v9x_decode_pitch_offset("Dst", v9x_value(V9X_R2_DST_PITCH_OFFSET));
    v9x_decode_pitch_offset("Src", v9x_value(V9X_R2_SRC_PITCH_OFFSET));
    v9x_key("Decode", "DefaultOffset", v9x_value(V9X_R2_DEFAULT_OFFSET));
    v9x_key("Decode", "DefaultPitch", v9x_value(V9X_R2_DEFAULT_PITCH));
    v9x_key("Decode", "Rb3dDstcache", v9x_value(V9X_R2_RB3D_DSTCACHE));
    v9x_key("Decode", "PciCopyId", v9x_value(V9X_R2_PCI_COPY));

    value = v9x_value(V9X_R2_CRTC_GEN_CNTL);
    v9x_yes_no("Crtc", "Enabled", (value & V9X_R2_CRTC_EN) != 0ul);
    bpp = v9x_pix_widths[(value >> V9X_R2_PIX_WIDTH_SHIFT) &
                         V9X_R2_PIX_WIDTH_MASK];
    v9x_number("Crtc", "BitsPerPixel", bpp);
    width = (((v9x_value(V9X_R2_CRTC_H_TOTAL_DISP) >> V9X_R2_H_DISP_SHIFT) &
              V9X_R2_H_DISP_MASK) + 1ul) * 8ul;
    v9x_number("Crtc", "Width", width);
    v9x_number("Crtc", "Height",
               ((v9x_value(V9X_R2_CRTC_V_TOTAL_DISP) >> V9X_R2_V_DISP_SHIFT) &
                V9X_R2_V_DISP_MASK) + 1ul);
    v9x_number("Crtc", "PitchPixels",
               (v9x_value(V9X_R2_CRTC_PITCH) & V9X_R2_PITCH_MASK) *
               V9X_R2_PITCH_UNIT);
    v9x_key("Crtc", "Offset",
            v9x_value(V9X_R2_CRTC_OFFSET) & V9X_R2_OFFSET_MASK);
    v9x_key("Crtc", "OffsetCntl", v9x_value(V9X_R2_CRTC_OFFSET_CNTL));
    v9x_key("Crtc", "DisplayBaseAddr", v9x_value(V9X_R2_DISPLAY_BASE_ADDR));
    v9x_yes_no("Crtc", "InVblank",
               (v9x_value(V9X_R2_CRTC_STATUS) & V9X_R2_IN_VBLANK) != 0ul);
}

void __stdcall V9xRv280MmioEntry(void)
{
    DWORD config;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_R2MM_PATH);
    v9x_text("Report", "Tool", "V9XR2MM");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_text("Report", "Access", "mmio-read-only");

    config = v9x_find_device();
    if (config == 0ul) {
        v9x_text("Report", "Result", "NO-RV280");
        WritePrivateProfileStringA(0, 0, 0, V9X_R2MM_PATH);
        ExitProcess(1u);
    }
    v9x_key("Report", "Config", config);
    v9x_key("Report", "Id", v9x_config_read(config, 0x00ul));
    v9x_key("Report", "CommandStatus", v9x_config_read(config, 0x04ul));
    v9x_key("Report", "ClassRevision", v9x_config_read(config, 0x08ul));
    v9x_key("Report", "Bar0", v9x_config_read(config, 0x10ul));
    v9x_key("Report", "Bar1", v9x_config_read(config, 0x14ul));
    v9x_key("Report", "Bar2", v9x_config_read(config, 0x18ul));
    v9x_key("Report", "Subsystem", v9x_config_read(config, 0x2cul));
    v9x_key("Report", "RomBase", v9x_config_read(config, 0x30ul));
    /* The card's other functions: a second head (class 0380) or an
     * audio controller (class 0403) would show here. Read only. */
    {
        DWORD function;
        char key[16];

        for (function = 1ul; function < 8ul; ++function) {
            DWORD at = config | (function << 8);

            lstrcpyA(key, "Function");
            key[8] = (char)('0' + (int)function);
            key[9] = '\0';
            v9x_key("Report", key, v9x_config_read(at, 0x00ul));
            if ((v9x_config_read(at, 0x00ul) & 0xfffful) != 0xfffful) {
                lstrcatA(key, "Class");
                v9x_key("Report", key, v9x_config_read(at, 0x08ul));
            }
        }
    }
    if (v9x_has_switch("/rom")) {
        v9x_rom_report();
    }

    v9x_request.config = config;
    v9x_request_build((v9x_config_read(config, 0x00ul) >> 16) ==
                      V9X_DEVICE_X600, v9x_has_switch("/pll"));
    if (!v9x_capture()) {
        v9x_key("Report", "Status", v9x_result.status);
        v9x_key("Report", "MemSize", v9x_result.memsize);
        v9x_key("Report", "PciCopy", v9x_result.pci_copy);
        v9x_key("Report", "RefusedOffset", v9x_result.refused_offset);
        WritePrivateProfileStringA(0, 0, 0, V9X_R2MM_PATH);
        ExitProcess(2u);
    }
    v9x_key("Report", "Status", v9x_result.status);
    v9x_key("Report", "MemSize", v9x_result.memsize);
    v9x_key("Report", "PciCopy", v9x_result.pci_copy);
    v9x_number("Report", "Accepted", v9x_result.accepted);
    v9x_publish_mmio();
    v9x_decode();
    if (v9x_has_switch("/pll")) {
        v9x_pll_decode();
    }
    v9x_text("Report", "Result", "COMPLETE");
    WritePrivateProfileStringA(0, 0, 0, V9X_R2MM_PATH);
    ExitProcess(0u);
}
