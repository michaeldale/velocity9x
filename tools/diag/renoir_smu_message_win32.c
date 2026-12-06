/*
 * V9XRNSM.EXE: send one VBIOS SMU message on an AMD Renoir/Cezanne
 * (1002:1638).
 *
 * GitHub 38 / WDMHDA#104, docs\plans\display-audio-hdmi-dp.md Phase 6. Linux
 * sends UpdatePmeRestore before the first audio stream on Renoir, "to wake
 * AZ from D3" (dce110_hwseq.c dce110_enable_audio_stream ->
 * rn_vbios_smu_enable_pme_wa); under Windows 98 nothing does. Usage:
 *
 *   V9XRNSM version   GetSmuVersion (2): checks the mailbox addresses
 *   V9XRNSM test      TestMessage (1)
 *   V9XRNSM pme       UpdatePmeRestore (0Eh), parameter 0 as Linux
 *
 * and, on the driver's mailbox (C2PMSG_66/82/90, renoir_ppt.c), for the
 * Cezanne PSP plan's SDMA0 start:
 *
 *   V9XRNSM drvversion  GetSmuVersion (2)
 *   V9XRNSM drvtest     TestMessage (1)
 *   V9XRNSM sdmaup      PowerUpSdma (0Eh, smu_v12_0_ppsmc.h), as
 *                       sdma_v4_0_hw_init on an APU
 *   V9XRNSM nogfxoff    DisableGfxOff (8), as Linux holds GFXOFF off
 *                       through init
 *
 * RNSM.VXD accepts only those (renoir_smu_message.asm). Results:
 * C:\V9XDIAG\V9XRNSM.INI. A response of 1 is OK; FEh unknown command;
 * FDh/FCh rejected; FFh failed (rn_clk_mgr_vbios_smu.c VBIOSSMC_Result_*).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_RNSM_PATH        V9X_DIAG_PATH("V9XRNSM.INI")
#define V9X_RNSM_VXD         "\\\\.\\RNSM.VXD"
#define V9X_RNSM_MAGIC       0x4d534e52ul
#define V9X_RNSM_SEND        1u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_CEZANNE   0x1638ul

#define V9X_MSG_TEST         0x1ul
#define V9X_MSG_VERSION      0x2ul
#define V9X_MSG_PME_RESTORE  0xeul
#define V9X_MSG_POWER_UP_SDMA 0xeul
#define V9X_MSG_DISABLE_GFXOFF 0x8ul
#define V9X_MAILBOX_VBIOS    0ul
#define V9X_MAILBOX_DRIVER   1ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_rnsm_request {
    DWORD config;
    DWORD message;
    DWORD mailbox;
};

struct v9x_rnsm_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar5;
    DWORD codec_id;
    DWORD cf8;
    DWORD sent;
    DWORD response_before;
    DWORD param_before;
    DWORD response_after;
    DWORD param_after;
    DWORD polls;
};

static struct v9x_rnsm_request v9x_request;
static struct v9x_rnsm_result v9x_result;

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

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_RNSM_PATH);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_finish(UINT code)
{
    WritePrivateProfileStringA(0, 0, 0, V9X_RNSM_PATH);
    ExitProcess(code);
}

/* The first 1002:1638 on buses 0-15; 0 if none. */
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

void __stdcall V9xRenoirSmuEntry(void)
{
    const char *mode;
    HANDLE device;
    DWORD config;
    DWORD message;
    DWORD mailbox;
    DWORD returned;
    BOOL ok;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_RNSM_PATH);
    v9x_text("Report", "Tool", "V9XRNSM");
    v9x_text("Report", "Build", V9X_BUILD_ID);

    mode = v9x_first_arg();
    mailbox = V9X_MAILBOX_VBIOS;
    if (v9x_word_is(mode, "version")) {
        message = V9X_MSG_VERSION;
    } else if (v9x_word_is(mode, "test")) {
        message = V9X_MSG_TEST;
    } else if (v9x_word_is(mode, "pme")) {
        message = V9X_MSG_PME_RESTORE;
    } else if (v9x_word_is(mode, "drvversion")) {
        message = V9X_MSG_VERSION;
        mailbox = V9X_MAILBOX_DRIVER;
    } else if (v9x_word_is(mode, "drvtest")) {
        message = V9X_MSG_TEST;
        mailbox = V9X_MAILBOX_DRIVER;
    } else if (v9x_word_is(mode, "sdmaup")) {
        message = V9X_MSG_POWER_UP_SDMA;
        mailbox = V9X_MAILBOX_DRIVER;
    } else if (v9x_word_is(mode, "nogfxoff")) {
        message = V9X_MSG_DISABLE_GFXOFF;
        mailbox = V9X_MAILBOX_DRIVER;
    } else {
        v9x_text("Report", "Result",
                 "USAGE: V9XRNSM version | test | pme | drvversion | "
                 "drvtest | sdmaup | nogfxoff");
        v9x_finish(3u);
    }
    v9x_key("Report", "Message", message);
    v9x_key("Report", "Mailbox", mailbox);

    config = v9x_find_cezanne();
    if (config == 0ul) {
        v9x_text("Report", "Result", "NO-CEZANNE");
        v9x_finish(1u);
    }
    v9x_key("Report", "Config", config);
    v9x_request.config = config;
    v9x_request.message = message;
    v9x_request.mailbox = mailbox;

    device = CreateFileA(V9X_RNSM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Report", "Result", "VXD-LOAD-FAILED");
        v9x_key("Report", "LoadError", GetLastError());
        v9x_finish(2u);
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_RNSM_SEND, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_RNSM_MAGIC) {
        v9x_text("Report", "Result", "DIOC-FAILED");
        v9x_finish(4u);
    }
    v9x_key("Report", "Status", v9x_result.status);
    v9x_key("Report", "Bar5", v9x_result.bar5);
    v9x_key("Report", "CodecId", v9x_result.codec_id);
    v9x_key("Report", "Sent", v9x_result.sent);
    v9x_key("Report", "ResponseBefore", v9x_result.response_before);
    v9x_key("Report", "ParamBefore", v9x_result.param_before);
    v9x_key("Report", "ResponseAfter", v9x_result.response_after);
    v9x_key("Report", "ParamAfter", v9x_result.param_after);
    v9x_key("Report", "Polls", v9x_result.polls);
    v9x_text("Report", "Result", "COMPLETE");
    v9x_finish(0u);
}
