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
#define V9X_RNPS_DWORDS      64u
#define V9X_RNPS_MODE_RING   1ul
#define V9X_RNPS_MODE_SDMA   2ul
#define V9X_RNPS_MODE_RUN    3ul
#define V9X_RNPS_MODE_TEST   4ul
#define V9X_FW_MAX           0x8000ul
#define V9X_FILE_MAX         0x10000ul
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
static const char * const v9x_rnps_keys[V9X_RNPS_DWORDS] = {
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

struct v9x_rnps_request {
    DWORD config;
    DWORD mode;
    DWORD fw_bytes;
    BYTE fw[V9X_FW_MAX];
};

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
    } else if (*args != '\0') {
        v9x_text("Result",
                 "USAGE: V9XRNPS | V9XRNPS sdma FILE | V9XRNPS run FILE | V9XRNPS test");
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
    for (index = 1ul; index < V9X_RNPS_DWORDS; ++index) {
        v9x_key(v9x_rnps_keys[index], v9x_result[index]);
    }
    want = V9X_RNPS_CREATED | V9X_RNPS_DESTROYED;
    if (v9x_request.mode == V9X_RNPS_MODE_SDMA ||
        v9x_request.mode == V9X_RNPS_MODE_RUN) {
        want |= V9X_RNPS_TMR_OK | V9X_RNPS_LOAD_OK;
    }
    if (v9x_request.mode == V9X_RNPS_MODE_RUN) {
        want |= V9X_RNPS_SDMA_EXACT;
    }
    if (v9x_request.mode == V9X_RNPS_MODE_TEST) {
        want = V9X_RNPS_SDMA_EXACT;
    }
    if ((v9x_result[1] & want) == want) {
        v9x_text("Result",
                 v9x_request.mode == V9X_RNPS_MODE_RING ?
                     "RING-CREATED-AND-DESTROYED" :
                 v9x_request.mode == V9X_RNPS_MODE_SDMA ?
                     "SDMA0-LOADED-THROUGH-PSP" :
                     "SDMA0-RAN-BYTE-EXACT");
        v9x_finish(0u);
    }
    v9x_text("Result", "SEE-STATUS");
    v9x_finish(4u);
}
