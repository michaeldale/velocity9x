/*
 * V9XRNPS.EXE: the Cezanne PSP's kernel-mode ring, and through it the TMR
 * and SDMA0's microcode, through RNPS.VXD (renoir_psp_ring.asm, which says
 * exactly what it writes and why).
 *
 * docs\plans\ati-cezanne-psp-loading.md. Usage:
 *
 *   V9XRNPS            Phase 1: create the ring and destroy it again
 *   V9XRNPS sdma FILE  Phase 2: the ring, GFX_CMD_ID_SETUP_TMR, then
 *                      GFX_CMD_ID_LOAD_IP_FW SDMA0 with FILE's payload
 *                      (linux-firmware's green_sardine_sdma.bin), SDMA0's
 *                      state read, the ring destroyed
 *   V9XRNPS run FILE   as sdma, then, if the load answered status 0,
 *                      SDMA0 started on its gfx ring for a write, a 4 KiB
 *                      fill, a 4 KiB copy and a fence, compared byte for
 *                      byte through BAR0, and halted again
 *   V9XRNPS test       that SDMA0 test alone (the image already loaded
 *                      earlier in this boot)
 *   V9XRNPS gfx        the PSP plan's Phase 4, first half: the ring,
 *                      SETUP_TMR, then LOAD_IP_FW for Linux's whole GC 9.3
 *                      set in psp_load_non_psp_fw's order, from the
 *                      current directory: GSSDMA.BIN (SDMA0), GSCE.BIN
 *                      (CP_CE), GSPFP.BIN (CP_PFP), GSME.BIN (CP_ME),
 *                      GSMEC.BIN (CP_MEC and its jump table), GSRLC.BIN
 *                      (the restore lists CNTL, GPM, SRM, then RLC_G);
 *                      nothing started; GC registers read before and after
 *   V9XRNPS cp         after gfx in the same boot: the CP's gfx ring set up
 *                      as gfx_v9_0_cp_gfx_resume, CE/PFP/ME unhalted, and
 *                      gfx_v9_0_ring_test_ring (SET_UCONFIG_REG
 *                      SCRATCH_REG0 = DEADBEEFh); then halted again
 *
 * For gfx, each payload is cut as amdgpu_ucode_init_single_fw does for
 * PSP loading: the MEC without its jump table (ucode_size_bytes - jt_size
 * * 4) and the table alone (jt_size * 4 from jt_offset * 4 into the
 * array); the restore lists from rlc_firmware_header_v2_1's sizes and
 * offsets; everything else ucode_size_bytes from ucode_array_offset_bytes.
 *
 * FILE is an amdgpu image: a little-endian common_firmware_header (Linux
 * amdgpu_ucode.h: size_bytes at 0, ucode_version at 10h, ucode_size_bytes
 * at 14h, ucode_array_offset_bytes at 18h); the PSP gets ucode_size_bytes
 * from ucode_array_offset_bytes, as amdgpu_ucode_init_single_fw hands it
 * over. Results: C:\V9XDIAG\V9XRNPS.INI.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_RNPS_PATH        V9X_DIAG_PATH("V9XRNPS.INI")
#define V9X_RNPS_VXD         "\\\\.\\RNPS.VXD"
#define V9X_RNPS_MAGIC       0x53504e52ul
#define V9X_RNPS_RUN         1u
#define V9X_RNPS_DWORDS      186u
#define V9X_RNPS_BASE_KEYS   64u
#define V9X_RNPS_MODE_RING   1ul
#define V9X_RNPS_MODE_SDMA   2ul
#define V9X_RNPS_MODE_RUN    3ul
#define V9X_RNPS_MODE_TEST   4ul
#define V9X_RNPS_MODE_GFX    5ul
#define V9X_RNPS_MODE_CP     6ul
#define V9X_R_CP             148u
#define V9X_CP_KEY_COUNT     12u
#define V9X_R_CP_EXTRA       160u
#define V9X_CP_EXTRA_COUNT   26u
/* cp's switches, the mode dword's bits 8 up (renoir_psp_ring.asm). */
#define V9X_CPF_GOLDEN       0x100ul
#define V9X_CPF_CONSTANTS    0x200ul
#define V9X_CPF_RLC_RESTART  0x400ul
#define V9X_CPF_CSB          0x800ul
#define V9X_CPF_BROADCAST    0x1000ul
#define V9X_CPF_HUB          0x2000ul
#define V9X_CPF_MEC          0x4000ul

static const char * const v9x_cp_extra_keys[V9X_CP_EXTRA_COUNT] = {
    "CpStalledStat1", "CpStalledStat2", "CpStalledStat3", "CpBusyStat",
    "CpCpfStatus", "CpCpfBusyStat", "CpCpfStalledStat1", "CpRoqRbStat",
    "CpCeHeaderDump", "CpFlags", "CpGbAddrConfigBefore",
    "CpGbAddrConfigAfter", "CpGrbmCntlAfter", "CpShMemConfigAfter",
    "CpRlcCntlAfterSteps", "CpGrbmGfxIndexBefore", "CpGcFaultStatus",
    "CpGcFaultAddrLow", "CpGcFaultAddrHigh", "CpGcVmL2Status",
    "CpGcFaultStatusBefore", "CpHubInvalidatePolls", "CpHubInvalidateAck",
    "CpMecCntlBefore", "CpMecCntlRunning", "CpHubPtBaseReadBack"
};

static const char * const v9x_cp_keys[V9X_CP_KEY_COUNT] = {
    "CpPolls", "CpScratchAfter", "CpRb0Rptr", "CpRptrWriteback",
    "CpGrbmStatus", "CpStatRun", "CpMeCntlRunning", "CpRlcCntl",
    "CpRb0CntlReadBack", "CpMeCntlHalted", "CpRlcStat", "CpRb0BaseReadBack"
};
#define V9X_FW_MAX           0x80000ul
#define V9X_FILE_MAX         0x48000ul

/* Mode 5's table, as renoir_psp_ring.asm: a count, then type/bytes
 * pairs; the payloads follow it. Result dwords from 64 on. */
#define V9X_GFX_MAX_ENTRIES  12u
#define V9X_GFX_TABLE_BYTES  (4ul + V9X_GFX_MAX_ENTRIES * 8ul)
#define V9X_R_GFX_LOADED     64u
#define V9X_R_GFX_STATUS     65u
#define V9X_R_GFX_POLLS      77u
#define V9X_R_GC_BEFORE      90u
#define V9X_R_GC_AFTER       119u
#define V9X_GC_REG_COUNT     29u

/* psp_gfx_if.h enum psp_gfx_fw_type. */
#define V9X_FW_CP_ME         1ul
#define V9X_FW_CP_PFP        2ul
#define V9X_FW_CP_CE         3ul
#define V9X_FW_CP_MEC        4ul
#define V9X_FW_CP_MEC_ME1    5ul
#define V9X_FW_RLC_G         8ul
#define V9X_FW_SDMA0         9ul
#define V9X_FW_RLC_GPM_MEM   20ul
#define V9X_FW_RLC_SRM_MEM   21ul
#define V9X_FW_RLC_SRM_CNTL  22ul

/* gfx_firmware_header_v1_0 after the common header; rlc v2_1's restore
 * list fields (amdgpu_ucode.h: v2_0 ends at 68h). */
#define V9X_HDR_JT_OFFSET    0x24u
#define V9X_HDR_JT_SIZE      0x28u
#define V9X_RLC_CNTL_SIZE    0x74u
#define V9X_RLC_CNTL_OFFSET  0x78u
#define V9X_RLC_GPM_SIZE     0x84u
#define V9X_RLC_GPM_OFFSET   0x88u
#define V9X_RLC_SRM_SIZE     0x94u
#define V9X_RLC_SRM_OFFSET   0x98u
#define V9X_RLC_V21_MIN      0x9cu
#define V9X_HDR_VERSION      0x08u   /* major (16 bits), minor (16 bits) */

static const char * const v9x_gc_keys[V9X_GC_REG_COUNT] = {
    "GcFbLocationBase", "GcFbLocationTop", "GcFbOffset",
    "GcSysApertureLow", "GcSysApertureHigh", "GcMxL1TlbCntl",
    "GcVmContext0Cntl", "GcVmL2Cntl", "GcAgpBase", "GcAgpBot", "GcAgpTop",
    "GrbmStatus", "GrbmStatus2", "CpStat", "CpMeCntl", "CpMecCntl",
    "CpCpcStatus", "CpRb0Cntl", "CpMeHeaderDump", "CpPfpHeaderDump",
    "RlcCntl", "RlcStat", "RlcGpmStat", "RlcGpmGeneral6",
    "RlcCgcgCglsCtrl", "RlcSrmCntl", "ScratchReg0", "CpPfpUcodeAddr",
    "RlcGpmUcodeAddr"
};
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_CEZANNE   0x1638ul

/* common_firmware_header fields. */
#define V9X_HDR_SIZE_BYTES   0x00u
#define V9X_HDR_UCODE_VER    0x10u
#define V9X_HDR_UCODE_BYTES  0x14u
#define V9X_HDR_ARRAY_OFFSET 0x18u
#define V9X_HDR_MIN          0x20u

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

/* RNPS.VXD's output, dword for dword (renoir_psp_ring.asm PSResult). */
static const char * const v9x_rnps_keys[V9X_RNPS_BASE_KEYS] = {
    "Magic", "Status", "Id", "Bar0", "Bar0High", "Bar5", "Cf8",
    "FbLocationBase", "RingLow", "RingHigh",
    "Msg64Before", "Msg67Before", "Msg69Before", "Msg70Before",
    "Msg71Before", "Msg81Before",
    "Msg64AfterCreate", "CreatePolls", "Msg67AfterCreate",
    "Msg69AfterCreate", "Msg70AfterCreate", "Msg71AfterCreate",
    "Msg64AfterDestroy", "DestroyPolls", "Msg67AfterDestroy",
    "Msg81After", "RingFirstDword", "FenceAfter",
    "Mode", "FbOffset", "TmrLow", "TmrHigh", "TmrSystemLow",
    "TmrSystemHigh", "TmrFencePolls", "TmrStatus", "Msg67AfterTmr",
    "ImageBytes", "LoadFencePolls", "LoadStatus", "LoadFwAddrLow",
    "LoadFwAddrHigh", "Sdma0UcodeAddrBefore", "Sdma0F32CntlBefore",
    "Sdma0UcodeAddrAfter", "Sdma0StatusAfter", "Sdma0F32CntlAfter",
    "Sdma0VersionAfter",
    "TestStatusBefore", "TestRbCntl", "TestFencePolls", "TestWriteSlot",
    "TestFenceSlot", "TestFillWrong", "TestFillFirstWrong", "TestCopyWrong",
    "TestCopyFirstWrong", "TestRbRptr", "TestRbWptr", "TestStatusAfter",
    "TestF32Running", "TestRptrWriteback", "TestContextStatus",
    "TestF32Halted"
};

/* Status bits, as renoir_psp_ring.asm. */
#define V9X_RNPS_CREATED     0x00000100ul
#define V9X_RNPS_DESTROYED   0x00000400ul
#define V9X_RNPS_TMR_OK      0x00004000ul
#define V9X_RNPS_LOAD_OK     0x00010000ul
#define V9X_RNPS_SDMA_EXACT  0x00100000ul
#define V9X_RNPS_GFX_LOADED  0x00200000ul
#define V9X_RNPS_CP_RAN      0x01000000ul

struct v9x_rnps_request {
    DWORD config;
    DWORD mode;
    DWORD fw_bytes;
    BYTE fw[V9X_FW_MAX];
};

/* Mode 5: one table entry being appended. */
static DWORD v9x_gfx_count;
static DWORD v9x_gfx_fill;

static struct v9x_rnps_request v9x_request;
static BYTE v9x_file[V9X_FILE_MAX];
static DWORD v9x_result[V9X_RNPS_DWORDS];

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

static void v9x_hex(char *text, DWORD value)
{
    static const char hex[] = "0123456789ABCDEF";
    int index;

    for (index = 0; index < 8; ++index) {
        text[index] = hex[(value >> ((7 - index) * 4)) & 15ul];
    }
    text[8] = '\0';
}

static void v9x_text(const char *key, const char *value)
{
    WritePrivateProfileStringA("Report", key, value, V9X_RNPS_PATH);
}

static void v9x_key(const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value);
    v9x_text(key, text);
}

static void v9x_finish(UINT code)
{
    WritePrivateProfileStringA(0, 0, 0, V9X_RNPS_PATH);
    ExitProcess(code);
}

static DWORD v9x_le32(const BYTE *at)
{
    return (DWORD)at[0] | ((DWORD)at[1] << 8) | ((DWORD)at[2] << 16) |
           ((DWORD)at[3] << 24);
}

/* Function 0 of the first 1002:1638 on buses 0-15; 0 if none. */
static DWORD v9x_find_cezanne(void)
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
                (id >> 16) == V9X_DEVICE_CEZANNE) {
                return config;
            }
        }
    }
    return 0ul;
}

/* Skips the program name; returns the first argument. */
static const char *v9x_first_arg(void)
{
    const char *at;
    int quoted;

    at = GetCommandLineA();
    quoted = 0;
    while (*at != '\0' && (quoted || (*at != ' ' && *at != '\t'))) {
        if (*at == '"') {
            quoted = !quoted;
        }
        ++at;
    }
    while (*at == ' ' || *at == '\t') {
        ++at;
    }
    return at;
}

/* Reads FILE (the argument after "sdma") and puts its payload in the
 * request. Returns nonzero on success, after recording the header. */
static int v9x_load_image(const char *args)
{
    char path[MAX_PATH];
    HANDLE file;
    DWORD got;
    DWORD size;
    DWORD ucode_bytes;
    DWORD offset;
    DWORD index;
    int at;

    while (*args != '\0' && *args != ' ' && *args != '\t') {
        ++args;
    }
    while (*args == ' ' || *args == '\t') {
        ++args;
    }
    for (at = 0; at < MAX_PATH - 1 && args[at] != '\0' && args[at] != ' ' &&
                 args[at] != '\t'; ++at) {
        path[at] = args[at];
    }
    path[at] = '\0';
    if (at == 0) {
        v9x_text("Result", "USAGE: V9XRNPS | V9XRNPS sdma FILE");
        return 0;
    }
    v9x_text("Image", path);

    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING,
                       0, 0);
    if (file == INVALID_HANDLE_VALUE) {
        v9x_text("Result", "IMAGE-NOT-FOUND");
        return 0;
    }
    got = 0ul;
    if (!ReadFile(file, v9x_file, sizeof(v9x_file), &got, 0)) {
        got = 0ul;
    }
    CloseHandle(file);
    if (got < V9X_HDR_MIN) {
        v9x_text("Result", "IMAGE-TOO-SHORT");
        return 0;
    }
    size = v9x_le32(v9x_file + V9X_HDR_SIZE_BYTES);
    ucode_bytes = v9x_le32(v9x_file + V9X_HDR_UCODE_BYTES);
    offset = v9x_le32(v9x_file + V9X_HDR_ARRAY_OFFSET);
    v9x_key("ImageFileBytes", got);
    v9x_key("ImageSizeBytes", size);
    v9x_key("ImageUcodeVersion", v9x_le32(v9x_file + V9X_HDR_UCODE_VER));
    v9x_key("ImageUcodeBytes", ucode_bytes);
    v9x_key("ImageArrayOffset", offset);
    if (size != got || ucode_bytes == 0ul || (ucode_bytes & 3ul) != 0ul ||
        ucode_bytes > V9X_FW_MAX || offset > got ||
        ucode_bytes > got - offset) {
        v9x_text("Result", "IMAGE-HEADER-INCONSISTENT");
        return 0;
    }
    for (index = 0ul; index < ucode_bytes; ++index) {
        v9x_request.fw[index] = v9x_file[offset + index];
    }
    v9x_request.fw_bytes = ucode_bytes;
    return 1;
}

static void v9x_put32(BYTE *at, DWORD value)
{
    at[0] = (BYTE)value;
    at[1] = (BYTE)(value >> 8);
    at[2] = (BYTE)(value >> 16);
    at[3] = (BYTE)(value >> 24);
}

/* Reads NAME whole into v9x_file; returns its size, 0 on failure (after
 * recording why). The size must match the header's size_bytes. */
static DWORD v9x_read_image(const char *name)
{
    HANDLE file;
    DWORD got;

    file = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING,
                       0, 0);
    if (file == INVALID_HANDLE_VALUE) {
        v9x_text("Result", "IMAGE-NOT-FOUND");
        v9x_text("MissingImage", name);
        return 0ul;
    }
    got = 0ul;
    if (!ReadFile(file, v9x_file, sizeof(v9x_file), &got, 0)) {
        got = 0ul;
    }
    CloseHandle(file);
    if (got < V9X_HDR_MIN || v9x_le32(v9x_file + V9X_HDR_SIZE_BYTES) != got) {
        v9x_text("Result", "IMAGE-HEADER-INCONSISTENT");
        v9x_text("BadImage", name);
        return 0ul;
    }
    return got;
}

/* Appends BYTES of v9x_file from OFFSET as fw TYPE. Returns nonzero on
 * success. KEY names the entry in the report. */
static int v9x_gfx_add(const char *key, DWORD type, DWORD offset,
                       DWORD bytes, DWORD file_bytes)
{
    char name[32];
    DWORD index;
    int at;

    if (bytes == 0ul || (bytes & 3ul) != 0ul || offset > file_bytes ||
        bytes > file_bytes - offset ||
        v9x_gfx_count >= V9X_GFX_MAX_ENTRIES ||
        bytes > V9X_FW_MAX - v9x_gfx_fill) {
        v9x_text("Result", "IMAGE-HEADER-INCONSISTENT");
        v9x_text("BadEntry", key);
        return 0;
    }
    for (index = 0ul; index < bytes; ++index) {
        v9x_request.fw[v9x_gfx_fill + index] = v9x_file[offset + index];
    }
    v9x_put32(v9x_request.fw + 4ul + v9x_gfx_count * 8ul, type);
    v9x_put32(v9x_request.fw + 8ul + v9x_gfx_count * 8ul, bytes);

    /* Fw<n>Name / Type / Bytes in the report. */
    name[0] = 'F';
    name[1] = 'w';
    name[2] = (char)('0' + (int)(v9x_gfx_count / 10ul));
    name[3] = (char)('0' + (int)(v9x_gfx_count % 10ul));
    for (at = 0; "Name"[at] != '\0'; ++at) {
        name[4 + at] = "Name"[at];
    }
    name[4 + at] = '\0';
    v9x_text(name, key);
    name[4] = 'T'; name[5] = 'y'; name[6] = 'p'; name[7] = 'e'; name[8] = '\0';
    v9x_key(name, type);
    name[4] = 'B'; name[5] = 'y'; name[6] = 't'; name[7] = 'e';
    name[8] = 's'; name[9] = '\0';
    v9x_key(name, bytes);

    v9x_gfx_fill += bytes;
    ++v9x_gfx_count;
    return 1;
}

/* The common case: ucode_size_bytes from ucode_array_offset_bytes. */
static int v9x_gfx_add_plain(const char *key, DWORD type, DWORD got)
{
    return v9x_gfx_add(key, type, v9x_le32(v9x_file + V9X_HDR_ARRAY_OFFSET),
                       v9x_le32(v9x_file + V9X_HDR_UCODE_BYTES), got);
}

/* Mode 5's request: the table, then every payload, in Linux's order. */
static int v9x_build_gfx(void)
{
    DWORD got;
    DWORD array;
    DWORD ucode;
    DWORD jt_offset;
    DWORD jt_size;

    v9x_gfx_count = 0ul;
    v9x_gfx_fill = V9X_GFX_TABLE_BYTES;

    got = v9x_read_image("GSSDMA.BIN");
    if (got == 0ul || !v9x_gfx_add_plain("SDMA0", V9X_FW_SDMA0, got)) {
        return 0;
    }
    got = v9x_read_image("GSCE.BIN");
    if (got == 0ul || !v9x_gfx_add_plain("CP_CE", V9X_FW_CP_CE, got)) {
        return 0;
    }
    got = v9x_read_image("GSPFP.BIN");
    if (got == 0ul || !v9x_gfx_add_plain("CP_PFP", V9X_FW_CP_PFP, got)) {
        return 0;
    }
    got = v9x_read_image("GSME.BIN");
    if (got == 0ul || !v9x_gfx_add_plain("CP_ME", V9X_FW_CP_ME, got)) {
        return 0;
    }

    got = v9x_read_image("GSMEC.BIN");
    if (got == 0ul) {
        return 0;
    }
    array = v9x_le32(v9x_file + V9X_HDR_ARRAY_OFFSET);
    ucode = v9x_le32(v9x_file + V9X_HDR_UCODE_BYTES);
    jt_offset = v9x_le32(v9x_file + V9X_HDR_JT_OFFSET);
    jt_size = v9x_le32(v9x_file + V9X_HDR_JT_SIZE);
    if (jt_size * 4ul >= ucode) {
        v9x_text("Result", "IMAGE-HEADER-INCONSISTENT");
        v9x_text("BadEntry", "CP_MEC");
        return 0;
    }
    if (!v9x_gfx_add("CP_MEC", V9X_FW_CP_MEC, array, ucode - jt_size * 4ul,
                     got) ||
        !v9x_gfx_add("CP_MEC_JT", V9X_FW_CP_MEC_ME1,
                     array + jt_offset * 4ul, jt_size * 4ul, got)) {
        return 0;
    }

    got = v9x_read_image("GSRLC.BIN");
    if (got == 0ul) {
        return 0;
    }
    /* rlc_firmware_header v2.1 or later carries the restore lists. */
    if (got < V9X_RLC_V21_MIN ||
        (v9x_le32(v9x_file + V9X_HDR_VERSION) & 0xfffful) != 2ul ||
        (v9x_le32(v9x_file + V9X_HDR_VERSION) >> 16) < 1ul) {
        v9x_text("Result", "IMAGE-HEADER-INCONSISTENT");
        v9x_text("BadEntry", "RLC header not v2.1");
        return 0;
    }
    if (!v9x_gfx_add("RLC_SRM_CNTL", V9X_FW_RLC_SRM_CNTL,
                     v9x_le32(v9x_file + V9X_RLC_CNTL_OFFSET),
                     v9x_le32(v9x_file + V9X_RLC_CNTL_SIZE), got) ||
        !v9x_gfx_add("RLC_GPM_MEM", V9X_FW_RLC_GPM_MEM,
                     v9x_le32(v9x_file + V9X_RLC_GPM_OFFSET),
                     v9x_le32(v9x_file + V9X_RLC_GPM_SIZE), got) ||
        !v9x_gfx_add("RLC_SRM_MEM", V9X_FW_RLC_SRM_MEM,
                     v9x_le32(v9x_file + V9X_RLC_SRM_OFFSET),
                     v9x_le32(v9x_file + V9X_RLC_SRM_SIZE), got) ||
        !v9x_gfx_add_plain("RLC_G", V9X_FW_RLC_G, got)) {
        return 0;
    }

    v9x_put32(v9x_request.fw, v9x_gfx_count);
    v9x_request.fw_bytes = v9x_gfx_fill;
    v9x_key("GfxEntries", v9x_gfx_count);
    v9x_key("GfxBytes", v9x_gfx_fill);
    return 1;
}

static int v9x_word_is(const char *at, const char *word)
{
    while (*word != '\0') {
        if ((*at | 0x20) != *word) {
            return 0;
        }
        ++at;
        ++word;
    }
    return *at == '\0' || *at == ' ' || *at == '\t';
}

void __stdcall V9xRenoirPspRingEntry(void)
{
    const char *args;
    HANDLE device;
    DWORD config;
    DWORD returned;
    DWORD index;
    DWORD want;
    BOOL ok;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_RNPS_PATH);
    v9x_text("Tool", "V9XRNPS");
    v9x_text("Build", V9X_BUILD_ID);

    args = v9x_first_arg();
    v9x_request.mode = V9X_RNPS_MODE_RING;
    if (v9x_word_is(args, "sdma") || v9x_word_is(args, "run")) {
        v9x_request.mode = v9x_word_is(args, "run") ? V9X_RNPS_MODE_RUN :
                                                      V9X_RNPS_MODE_SDMA;
        if (!v9x_load_image(args)) {
            v9x_finish(5u);
        }
    } else if (v9x_word_is(args, "test")) {
        v9x_request.mode = V9X_RNPS_MODE_TEST;
    } else if (v9x_word_is(args, "gfx")) {
        v9x_request.mode = V9X_RNPS_MODE_GFX;
        if (!v9x_build_gfx()) {
            v9x_finish(5u);
        }
    } else if (v9x_word_is(args, "cp")) {
        const char *word;

        v9x_request.mode = V9X_RNPS_MODE_CP;
        /* Switch words after "cp", in any order. */
        word = args + 2;
        for (;;) {
            while (*word == ' ' || *word == '\t') {
                ++word;
            }
            if (*word == '\0') {
                break;
            }
            if (v9x_word_is(word, "golden")) {
                v9x_request.mode |= V9X_CPF_GOLDEN;
            } else if (v9x_word_is(word, "consts")) {
                v9x_request.mode |= V9X_CPF_CONSTANTS;
            } else if (v9x_word_is(word, "rlc")) {
                v9x_request.mode |= V9X_CPF_RLC_RESTART;
            } else if (v9x_word_is(word, "csb")) {
                v9x_request.mode |= V9X_CPF_CSB;
            } else if (v9x_word_is(word, "bcast")) {
                v9x_request.mode |= V9X_CPF_BROADCAST;
            } else if (v9x_word_is(word, "hub")) {
                v9x_request.mode |= V9X_CPF_HUB;
            } else if (v9x_word_is(word, "mec")) {
                v9x_request.mode |= V9X_CPF_MEC;
            } else {
                v9x_text("Result",
                         "USAGE: V9XRNPS cp [golden] [consts] [rlc] [csb] [bcast] [hub] [mec]");
                v9x_finish(5u);
            }
            while (*word != '\0' && *word != ' ' && *word != '\t') {
                ++word;
            }
        }
    } else if (*args != '\0') {
        v9x_text("Result",
                 "USAGE: V9XRNPS | V9XRNPS sdma FILE | V9XRNPS run FILE | V9XRNPS test | V9XRNPS gfx | V9XRNPS cp");
        v9x_finish(5u);
    }

    config = v9x_find_cezanne();
    if (config == 0ul) {
        v9x_text("Result", "NO-CEZANNE");
        v9x_finish(1u);
    }
    v9x_key("Config", config);
    v9x_request.config = config;

    device = CreateFileA(V9X_RNPS_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Result", "VXD-LOAD-FAILED");
        v9x_finish(2u);
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_RNPS_RUN, &v9x_request,
                         (DWORD)(offsetof(struct v9x_rnps_request, fw) +
                                 v9x_request.fw_bytes),
                         v9x_result, sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result[0] != V9X_RNPS_MAGIC) {
        v9x_text("Result", "DIOC-FAILED");
        v9x_finish(3u);
    }
    for (index = 1ul; index < V9X_RNPS_BASE_KEYS; ++index) {
        v9x_key(v9x_rnps_keys[index], v9x_result[index]);
    }
    if ((v9x_request.mode & 0xfful) == V9X_RNPS_MODE_GFX ||
        (v9x_request.mode & 0xfful) == V9X_RNPS_MODE_CP) {
        char name[40];
        int at;
        int from;
        DWORD entry;

        for (entry = 0ul; entry < V9X_CP_KEY_COUNT &&
                          (v9x_request.mode & 0xfful) == V9X_RNPS_MODE_CP; ++entry) {
            v9x_key(v9x_cp_keys[entry], v9x_result[V9X_R_CP + entry]);
        }
        for (entry = 0ul; entry < V9X_CP_EXTRA_COUNT &&
                          (v9x_request.mode & 0xfful) == V9X_RNPS_MODE_CP; ++entry) {
            v9x_key(v9x_cp_extra_keys[entry],
                    v9x_result[V9X_R_CP_EXTRA + entry]);
        }
        v9x_key("GfxLoaded", v9x_result[V9X_R_GFX_LOADED]);
        for (entry = 0ul; entry < v9x_gfx_count; ++entry) {
            name[0] = 'F';
            name[1] = 'w';
            name[2] = (char)('0' + (int)(entry / 10ul));
            name[3] = (char)('0' + (int)(entry % 10ul));
            name[4] = 'S'; name[5] = 't'; name[6] = 'a'; name[7] = 't';
            name[8] = 'u'; name[9] = 's'; name[10] = '\0';
            v9x_key(name, v9x_result[V9X_R_GFX_STATUS + entry]);
            name[4] = 'P'; name[5] = 'o'; name[6] = 'l'; name[7] = 'l';
            name[8] = 's'; name[9] = '\0';
            v9x_key(name, v9x_result[V9X_R_GFX_POLLS + entry]);
        }
        for (entry = 0ul; entry < V9X_GC_REG_COUNT; ++entry) {
            for (at = 0; v9x_gc_keys[entry][at] != '\0'; ++at) {
                name[at] = v9x_gc_keys[entry][at];
            }
            from = at;
            name[at++] = 'B'; name[at++] = 'e'; name[at++] = 'f';
            name[at++] = 'o'; name[at++] = 'r'; name[at++] = 'e';
            name[at] = '\0';
            v9x_key(name, v9x_result[V9X_R_GC_BEFORE + entry]);
            at = from;
            name[at++] = 'A'; name[at++] = 'f'; name[at++] = 't';
            name[at++] = 'e'; name[at++] = 'r';
            name[at] = '\0';
            v9x_key(name, v9x_result[V9X_R_GC_AFTER + entry]);
        }
    }
    want = V9X_RNPS_CREATED | V9X_RNPS_DESTROYED;
    if ((v9x_request.mode & 0xfful) == V9X_RNPS_MODE_GFX) {
        want |= V9X_RNPS_TMR_OK | V9X_RNPS_GFX_LOADED;
    }
    if ((v9x_request.mode & 0xfful) == V9X_RNPS_MODE_SDMA ||
        (v9x_request.mode & 0xfful) == V9X_RNPS_MODE_RUN) {
        want |= V9X_RNPS_TMR_OK | V9X_RNPS_LOAD_OK;
    }
    if ((v9x_request.mode & 0xfful) == V9X_RNPS_MODE_RUN) {
        want |= V9X_RNPS_SDMA_EXACT;
    }
    if ((v9x_request.mode & 0xfful) == V9X_RNPS_MODE_TEST) {
        want = V9X_RNPS_SDMA_EXACT;
    }
    if ((v9x_request.mode & 0xfful) == V9X_RNPS_MODE_CP) {
        want = V9X_RNPS_CP_RAN;
    }
    if ((v9x_result[1] & want) == want) {
        v9x_text("Result",
                 (v9x_request.mode & 0xfful) == V9X_RNPS_MODE_RING ?
                     "RING-CREATED-AND-DESTROYED" :
                 (v9x_request.mode & 0xfful) == V9X_RNPS_MODE_SDMA ?
                     "SDMA0-LOADED-THROUGH-PSP" :
                 (v9x_request.mode & 0xfful) == V9X_RNPS_MODE_GFX ?
                     "GFX-SET-LOADED-THROUGH-PSP" :
                 (v9x_request.mode & 0xfful) == V9X_RNPS_MODE_CP ?
                     "CP-RAN-SCRATCH-DEADBEEF" :
                     "SDMA0-RAN-BYTE-EXACT");
        v9x_finish(0u);
    }
    v9x_text("Result", "SEE-STATUS");
    v9x_finish(4u);
}
