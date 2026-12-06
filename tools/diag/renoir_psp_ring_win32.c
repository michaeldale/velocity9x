/*
 * V9XRNPS.EXE: create the Cezanne PSP's kernel-mode ring and destroy it
 * again, through RNPS.VXD (renoir_psp_ring.asm, which says exactly what it
 * writes and why).
 *
 * Phase 1 of docs\plans\ati-cezanne-psp-loading.md: does the PSP's secure
 * OS take a GPCOM ring from Windows 98 without Linux's IH reroute, and give
 * it back? No command goes through the ring. Usage: V9XRNPS (no
 * arguments). Results: C:\V9XDIAG\V9XRNPS.INI.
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
#define V9X_RNPS_DWORDS      28u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_CEZANNE   0x1638ul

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
    "Msg81After", "RingFirstDword", "FenceFirstDword"
};

/* Status bits, as renoir_psp_ring.asm. */
#define V9X_RNPS_CREATED     0x00000100ul
#define V9X_RNPS_DESTROYED   0x00000400ul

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

static void v9x_finish(UINT code)
{
    WritePrivateProfileStringA(0, 0, 0, V9X_RNPS_PATH);
    ExitProcess(code);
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

void __stdcall V9xRenoirPspRingEntry(void)
{
    HANDLE device;
    DWORD config;
    DWORD returned;
    DWORD index;
    BOOL ok;
    char text[12];

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_RNPS_PATH);
    v9x_text("Tool", "V9XRNPS");
    v9x_text("Build", V9X_BUILD_ID);

    config = v9x_find_cezanne();
    if (config == 0ul) {
        v9x_text("Result", "NO-CEZANNE");
        v9x_finish(1u);
    }
    v9x_hex(text, config);
    v9x_text("Config", text);

    device = CreateFileA(V9X_RNPS_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Result", "VXD-LOAD-FAILED");
        v9x_finish(2u);
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_RNPS_RUN, &config, sizeof(config),
                         v9x_result, sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result[0] != V9X_RNPS_MAGIC) {
        v9x_text("Result", "DIOC-FAILED");
        v9x_finish(3u);
    }
    for (index = 1ul; index < V9X_RNPS_DWORDS; ++index) {
        v9x_hex(text, v9x_result[index]);
        v9x_text(v9x_rnps_keys[index], text);
    }
    if ((v9x_result[1] & V9X_RNPS_CREATED) != 0ul &&
        (v9x_result[1] & V9X_RNPS_DESTROYED) != 0ul) {
        v9x_text("Result", "RING-CREATED-AND-DESTROYED");
        v9x_finish(0u);
    }
    v9x_text("Result", "SEE-STATUS");
    v9x_finish(4u);
}
