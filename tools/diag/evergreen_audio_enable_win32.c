/*
 * V9XEGAE.EXE: turn on HDMI audio on an AMD Evergreen (Radeon HD 5450,
 * Cedar, DCE4) the way Linux radeon does, for one test.
 *
 * docs\plans\display-audio-hdmi-dp.md Phase 0. The read-only dump
 * (docs\decisions\2026-12-02-hd5450-wdmhda-26d-silent.md) found the VBIOS
 * mode set leaving the encoder that drives the screen (DIG3 on the i5-4570)
 * with no infoframes, no audio clock regeneration packets, no audio
 * samples, no audio DTO, and the azalia pin told of no connection. This
 * writes what Linux writes, in Linux's order, to the encoder whose front
 * end runs on CRTC0:
 *
 *   radeon_audio_hdmi_mode_set (radeon_audio.c): mute (dce4_set_mute);
 *   speaker allocation, HDMI connection (dce4_afmt_hdmi_write_speaker_
 *   allocation); the LPCM short audio descriptor (evergreen_hdmi_write_
 *   sad_regs); lip-sync latency 255/255 (dce4_afmt_write_latency_fields,
 *   no latency in the EDID); the audio DTO from the pixel clock
 *   (dce4_hdmi_audio_set_dto); null and general control packets
 *   (dce4_set_vbi_packet); deep colour off (dce4_hdmi_set_color_depth,
 *   8 bpc); ACR N/CTS (evergreen_hdmi_update_acr with radeon_audio_acr's
 *   table); the 60958 channel status and audio packet setup
 *   (dce4_set_audio_packet); the AVI infoframe (evergreen_set_avi_packet,
 *   built here for the CEA mode the CRTC timing names); unmute;
 *   then radeon_audio_enable's AZ_HOT_PLUG_CONTROL bits (dce4_audio_enable,
 *   mask 0Fh) and evergreen_hdmi_enable's infoframe and sample-send bits.
 *
 * Modes: state (read only), on, off (evergreen_hdmi_enable(false) and
 * dce4_audio_enable(0)), test / testoff (the formatter's built-in test
 * signal, v9x_build_test), hdmi / dvi (the encoder mode the VBIOS's
 * DIGxEncoderControl sets, v9x_build_mode), rate (CRTC0's refresh and
 * pixel clock counted over 10 s or /ms:<n>, read only), pll (400h-4FCh dumped, read
 * only, v9x_dump_pll). Options: /clock:<kHz> (default from the CRTC
 * timing: 25175 for 800x525, 74250 for 1650x750; refused unless
 * radeon_audio_acr's table has it),
 * /speaker:<hex> (CEA speaker allocation, default 01h, FL/FR),
 * /noavi (leave the AVI infoframe alone).
 *
 * Writes C:\V9XDIAG\V9XEGAE.INI: [Report], [Before] and [After] (the
 * registers read before and after), [Ops] (each operation's name, offset,
 * value before, value read back after). EGAE.VXD refuses anything
 * outside its register windows (evergreen_audio_enable.asm). A reboot
 * puts every register back as the VBIOS sets it.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_EGAE_PATH        V9X_DIAG_PATH("V9XEGAE.INI")
#define V9X_EGAE_VXD         "\\\\.\\EGAE.VXD"
#define V9X_EGAE_MAGIC       0x45414745ul
#define V9X_EGAE_RUN         1u
#define V9X_EGAE_OP_MAX      64u
#define V9X_EGAE_HEADER      8u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_CEDAR     0x68f9ul

#define V9X_OP_READ          0ul
#define V9X_OP_RMW           1ul

#define V9X_ST_IDENTITY_MATCH 0x00000008ul
#define V9X_ST_OPS_REFUSED    0x00000010ul
#define V9X_ST_OPS_RUN        0x00000020ul

/* Registers: Linux radeon evergreend.h / evergreen_reg.h; the CRTC totals
 * amdgpu dce_6_0_d.h (mmCRTC_H_TOTAL 1B80h, mmCRTC_V_TOTAL 1B87h, dword
 * indices; DCE6 matches DCE4 wherever both name a register). */
#define V9X_DCCG_DTO_SOURCE      0x05acul
#define V9X_DCCG_DTO0_PHASE      0x05b0ul
#define V9X_DCCG_DTO0_MODULE     0x05b4ul
#define V9X_DCCG_DTO0_CNTL       0x05bcul
#define V9X_AZ_HOT_PLUG          0x5e78ul
#define V9X_AZ_CHANNEL_SPEAKER   0x5f78ul
#define V9X_AZ_DESCRIPTOR0       0x5f84ul
#define V9X_AZ_LIPSYNC           0x5fe8ul
#define V9X_CRTC0_H_TOTAL        0x6e00ul
#define V9X_CRTC0_V_TOTAL        0x6e1cul
#define V9X_CRTC0_CONTROL        0x6e70ul
#define V9X_CRTC0_H_BLANK        0x6e04ul
#define V9X_CRTC0_V_BLANK        0x6e34ul
#define V9X_CRTC0_FRAME_COUNT    0x6e98ul
#define V9X_RATE_WAIT_MS         10000ul
#define V9X_FRAME_COUNT_MASK     0x00fffffful
#define V9X_DIG_FE_CNTL          0x7000ul
#define V9X_DIG_CLOCK_PATTERN    0x700cul
#define V9X_TMDS_CNTL            0x71f0ul
#define V9X_TMDS_CTL_BITS        0x720cul
#define V9X_HDMI_CONTROL         0x7030ul
#define V9X_HDMI_STATUS          0x7034ul
#define V9X_HDMI_AUDIO_PACKET    0x7038ul
#define V9X_HDMI_ACR_PACKET      0x703cul
#define V9X_HDMI_VBI_PACKET      0x7040ul
#define V9X_HDMI_INFOFRAME0      0x7044ul
#define V9X_HDMI_INFOFRAME1      0x7048ul
#define V9X_HDMI_GC              0x7058ul
#define V9X_AFMT_PACKET2         0x705cul
#define V9X_AFMT_AVI_INFO0       0x7084ul
#define V9X_HDMI_ACR_32_0        0x70dcul
#define V9X_HDMI_ACR_STATUS_0    0x70f4ul
#define V9X_HDMI_ACR_STATUS_1    0x70f8ul
#define V9X_AFMT_60958_0         0x7104ul
#define V9X_AFMT_60958_1         0x7108ul
#define V9X_AFMT_60958_2         0x7120ul
#define V9X_AFMT_STATUS          0x7128ul
#define V9X_AFMT_AUDIO_PACKET    0x712cul
#define V9X_AFMT_INFOFRAME0      0x7134ul

/* Fields, same sources. */
#define V9X_HDMI_GC_AVMUTE           0x00000001ul
#define V9X_HDMI_CONNECTION          0x00010000ul
#define V9X_DP_CONNECTION            0x00020000ul
#define V9X_SPEAKER_MASK             0x0000007ful
#define V9X_DTO_WALLCLOCK_MASK       0x00000007ul
#define V9X_DTO1_USE_512FBR          0x00000008ul
#define V9X_DTO_SEL                  0x00000010ul
#define V9X_HDMI_NULL_SEND           0x00000001ul
#define V9X_HDMI_GC_SEND             0x00000010ul
#define V9X_HDMI_GC_CONT             0x00000020ul
#define V9X_HDMI_DEEP_COLOR_ENABLE   0x01000000ul
#define V9X_HDMI_DEEP_COLOR_DEPTH    0x30000000ul
#define V9X_HDMI_ACR_SOURCE          0x00000100ul
#define V9X_HDMI_ACR_AUTO_SEND       0x00001000ul
#define V9X_AFMT_AUDIO_INFO_UPDATE   0x00000080ul
#define V9X_AFMT_SAMPLE_SEND         0x00000001ul
#define V9X_AFMT_RESET_FIFO          0x00000800ul
#define V9X_AFMT_60958_CS_UPDATE     0x04000000ul
#define V9X_HDMI_AVI_INFO_SEND       0x00000001ul
#define V9X_HDMI_AVI_INFO_CONT       0x00000002ul
#define V9X_HDMI_AUDIO_INFO_SEND     0x00000010ul
#define V9X_HDMI_AUDIO_INFO_CONT     0x00000020ul
#define V9X_HDMI_AVI_LINE_MASK       0x0000003ful
#define V9X_AZ_AUDIO_ENABLED         0x80000000ul
#define V9X_AZ_PIN_AUDIO_ENABLED     0x0f000000ul
#define V9X_DIG_SOURCE_MASK          0x00000007ul
#define V9X_DIG_SYMCLK_FE_ON         0x01000000ul

/* dce4_set_audio_packet's values: 60958 channel numbers L=1, R=2, then
 * 3-8; channel enable FFh; HDMI_AUDIO_DELAY_EN(1) and
 * HDMI_AUDIO_PACKETS_PER_LINE(3). */
#define V9X_60958_0_VALUE   0x00100000ul
#define V9X_60958_1_VALUE   0x00200000ul
#define V9X_60958_2_VALUE   0x00876543ul
#define V9X_PACKET2_VALUE   0x0000ff00ul
#define V9X_HDMI_AUDIO_PACKET_VALUE 0x00030010ul
/* The LPCM descriptor for a 2-channel 32/44.1/48 kHz, 16/20/24-bit sink
 * (MAX_CHANNELS(1) | SUPPORTED_FREQUENCIES(07h) | DESCRIPTOR_BYTE_2(07h)
 * | SUPPORTED_FREQUENCIES_STEREO(07h)): the HDMI baseline every sink
 * accepts, since the capture's EDID was not read. */
#define V9X_LPCM_DESCRIPTOR 0x07070701ul
#define V9X_LIPSYNC_UNKNOWN 0x0000fffful

#define V9X_DIG_COUNT 6u
static const DWORD v9x_dig_offsets[V9X_DIG_COUNT] = {
    0x00000ul, 0x00c00ul, 0x09800ul, 0x0a400ul, 0x0b000ul, 0x0bc00ul
};

/* radeon_audio.c hdmi_predefined_acr. */
struct v9x_acr {
    DWORD clock;
    DWORD n32;
    DWORD cts32;
    DWORD n44;
    DWORD cts44;
    DWORD n48;
    DWORD cts48;
};
static const struct v9x_acr v9x_acr_table[] = {
    {  25175ul, 4096ul,  25175ul, 28224ul, 125875ul, 6144ul,  25175ul },
    {  25200ul, 4096ul,  25200ul,  6272ul,  28000ul, 6144ul,  25200ul },
    {  27000ul, 4096ul,  27000ul,  6272ul,  30000ul, 6144ul,  27000ul },
    {  27027ul, 4096ul,  27027ul,  6272ul,  30030ul, 6144ul,  27027ul },
    {  54000ul, 4096ul,  54000ul,  6272ul,  60000ul, 6144ul,  54000ul },
    {  54054ul, 4096ul,  54054ul,  6272ul,  60060ul, 6144ul,  54054ul },
    {  74176ul, 4096ul,  74176ul,  5733ul,  75335ul, 6144ul,  74176ul },
    {  74250ul, 4096ul,  74250ul,  6272ul,  82500ul, 6144ul,  74250ul },
    { 148352ul, 4096ul, 148352ul,  5733ul, 150670ul, 6144ul, 148352ul },
    { 148500ul, 4096ul, 148500ul,  6272ul, 165000ul, 6144ul, 148500ul }
};
#define V9X_ACR_COUNT (sizeof(v9x_acr_table) / sizeof(v9x_acr_table[0]))

struct v9x_egae_op {
    DWORD kind;
    DWORD offset;
    DWORD keep;
    DWORD set;
};

struct v9x_egae_request {
    DWORD config;
    DWORD count;
    struct v9x_egae_op ops[V9X_EGAE_OP_MAX];
};

struct v9x_egae_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar2;
    DWORD run;
    DWORD memsize;
    DWORD cf8;
    DWORD refused;
    DWORD before[V9X_EGAE_OP_MAX];
    DWORD after[V9X_EGAE_OP_MAX];
};

typedef char v9x_egae_header_matches[
    offsetof(struct v9x_egae_result, before) ==
    sizeof(DWORD) * V9X_EGAE_HEADER ? 1 : -1];

static struct v9x_egae_request v9x_request;
static struct v9x_egae_result v9x_result;
static const char *v9x_names[V9X_EGAE_OP_MAX];

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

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

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_EGAE_PATH);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_decimal(text, value);
    v9x_text(section, key, text);
}

static void v9x_finish(UINT code)
{
    WritePrivateProfileStringA(0, 0, 0, V9X_EGAE_PATH);
    ExitProcess(code);
}

/* Nonzero when the command line holds name. */
static const char *v9x_find(const char *name)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(name);

    for (; line != 0 && *line != '\0'; ++line) {
        int index = 0;

        while (index < length && line[index] == name[index]) {
            ++index;
        }
        if (index == length) {
            return line + length;
        }
    }
    return 0;
}

/* The number after name, decimal or (hex) hexadecimal; fallback if absent
 * or empty. */
static DWORD v9x_option(const char *name, DWORD fallback, int hex)
{
    const char *at = v9x_find(name);
    DWORD value = 0ul;
    int digits = 0;
    char c;

    if (at == 0) {
        return fallback;
    }
    for (;; ++at) {
        c = *at;
        if (c >= '0' && c <= '9') {
            value = value * (hex ? 16ul : 10ul) + (DWORD)(c - '0');
        } else if (hex && c >= 'a' && c <= 'f') {
            value = value * 16ul + (DWORD)(c - 'a' + 10);
        } else if (hex && c >= 'A' && c <= 'F') {
            value = value * 16ul + (DWORD)(c - 'A' + 10);
        } else {
            break;
        }
        ++digits;
    }
    return digits != 0 ? value : fallback;
}

/* The first 1002:68F9 on buses 0-15, function 0; 0 if none. */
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
                (id >> 16) == V9X_DEVICE_CEDAR) {
                return config;
            }
        }
    }
    return 0ul;
}

static void v9x_add(DWORD kind, DWORD offset, DWORD keep, DWORD set,
                    const char *name)
{
    struct v9x_egae_op *op;

    if (v9x_request.count >= V9X_EGAE_OP_MAX) {
        return;
    }
    v9x_names[v9x_request.count] = name;
    op = &v9x_request.ops[v9x_request.count++];
    op->kind = kind;
    op->offset = offset;
    op->keep = keep;
    op->set = set;
}

static void v9x_read(DWORD offset, const char *name)
{
    v9x_add(V9X_OP_READ, offset, 0xfffffffful, 0ul, name);
}

static void v9x_write(DWORD offset, DWORD value, const char *name)
{
    v9x_add(V9X_OP_RMW, offset, 0ul, value, name);
}

static void v9x_rmw(DWORD offset, DWORD keep, DWORD set, const char *name)
{
    v9x_add(V9X_OP_RMW, offset, keep, set, name);
}

/* One DIOC run of v9x_request. Returns nonzero if the operations ran. */
static int v9x_run(void)
{
    HANDLE device;
    DWORD returned;
    BOOL ok;

    device = CreateFileA(V9X_EGAE_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Report", "Result", "VXD-LOAD-FAILED");
        v9x_key("Report", "LoadError", GetLastError());
        return 0;
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_EGAE_RUN, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_EGAE_MAGIC) {
        v9x_text("Report", "Result", "DIOC-FAILED");
        v9x_key("Report", "Returned", returned);
        return 0;
    }
    v9x_key("Report", "Status", v9x_result.status);
    v9x_number("Report", "MemSizeMiB", v9x_result.memsize);
    if ((v9x_result.status & V9X_ST_OPS_REFUSED) != 0ul) {
        v9x_text("Report", "Result", "OPS-REFUSED");
        v9x_number("Report", "RefusedOp", v9x_result.refused);
        return 0;
    }
    if ((v9x_result.status & V9X_ST_IDENTITY_MATCH) == 0ul ||
        (v9x_result.status & V9X_ST_OPS_RUN) == 0ul) {
        v9x_text("Report", "Result", "NOT-RUN");
        return 0;
    }
    return 1;
}

/* Every operation of the last run under section, as
 * <name>.<offset>=before,after. */
static void v9x_publish(const char *section)
{
    char key[80];
    char text[24];
    DWORD index;

    for (index = 0ul; index < v9x_result.run; ++index) {
        lstrcpyA(key, v9x_names[index]);
        lstrcatA(key, ".");
        v9x_hex(key + lstrlenA(key), v9x_request.ops[index].offset, 5);
        v9x_hex(text, v9x_result.before[index], 8);
        text[8] = ',';
        v9x_hex(text + 9, v9x_result.after[index], 8);
        v9x_text(section, key, text);
    }
}

/* The registers the decision rests on, for the DIG at base (or every
 * DIG's front end when base is all ones, to find the active one). */
static void v9x_build_state(DWORD base)
{
    static const char * const fe_names[V9X_DIG_COUNT] = {
        "DIG0_FE_CNTL", "DIG1_FE_CNTL", "DIG2_FE_CNTL",
        "DIG3_FE_CNTL", "DIG4_FE_CNTL", "DIG5_FE_CNTL"
    };
    DWORD dig;

    v9x_request.count = 0ul;
    v9x_read(V9X_CRTC0_H_TOTAL, "CRTC0_H_TOTAL");
    v9x_read(V9X_CRTC0_V_TOTAL, "CRTC0_V_TOTAL");
    v9x_read(V9X_CRTC0_CONTROL, "CRTC0_CONTROL");
    for (dig = 0ul; dig < V9X_DIG_COUNT; ++dig) {
        v9x_read(V9X_DIG_FE_CNTL + v9x_dig_offsets[dig], fe_names[dig]);
    }
    v9x_read(V9X_DCCG_DTO_SOURCE, "DCCG_AUDIO_DTO_SOURCE");
    v9x_read(V9X_DCCG_DTO0_PHASE, "DCCG_AUDIO_DTO0_PHASE");
    v9x_read(V9X_DCCG_DTO0_MODULE, "DCCG_AUDIO_DTO0_MODULE");
    v9x_read(V9X_DCCG_DTO0_CNTL, "DCCG_AUDIO_DTO0_CNTL");
    v9x_read(V9X_AZ_HOT_PLUG, "AZ_HOT_PLUG_CONTROL");
    v9x_read(V9X_AZ_CHANNEL_SPEAKER, "AZ_CHANNEL_SPEAKER");
    v9x_read(V9X_AZ_DESCRIPTOR0, "AZ_AUDIO_DESCRIPTOR0");
    v9x_read(V9X_AZ_LIPSYNC, "AZ_RESPONSE_LIPSYNC");
    if (base == 0xfffffffful) {
        return;
    }
    v9x_read(V9X_DIG_FE_CNTL + base, "DIG_FE_CNTL");
    v9x_read(V9X_DIG_CLOCK_PATTERN + base, "DIG_CLOCK_PATTERN");
    v9x_read(V9X_TMDS_CNTL + base, "TMDS_CNTL");
    v9x_read(V9X_TMDS_CTL_BITS + base, "TMDS_CTL_BITS");
    v9x_read(V9X_HDMI_CONTROL + base, "HDMI_CONTROL");
    v9x_read(V9X_HDMI_STATUS + base, "HDMI_STATUS");
    v9x_read(V9X_HDMI_AUDIO_PACKET + base, "HDMI_AUDIO_PACKET_CONTROL");
    v9x_read(V9X_HDMI_ACR_PACKET + base, "HDMI_ACR_PACKET_CONTROL");
    v9x_read(V9X_HDMI_VBI_PACKET + base, "HDMI_VBI_PACKET_CONTROL");
    v9x_read(V9X_HDMI_INFOFRAME0 + base, "HDMI_INFOFRAME_CONTROL0");
    v9x_read(V9X_HDMI_INFOFRAME1 + base, "HDMI_INFOFRAME_CONTROL1");
    v9x_read(V9X_HDMI_GC + base, "HDMI_GC");
    v9x_read(V9X_AFMT_PACKET2 + base, "AFMT_AUDIO_PACKET_CONTROL2");
    v9x_read(V9X_AFMT_AVI_INFO0 + base, "AFMT_AVI_INFO0");
    v9x_read(V9X_HDMI_ACR_32_0 + base + 0x10ul, "HDMI_ACR_48_0");
    v9x_read(V9X_HDMI_ACR_32_0 + base + 0x14ul, "HDMI_ACR_48_1");
    v9x_read(V9X_HDMI_ACR_STATUS_0 + base, "HDMI_ACR_STATUS_0");
    v9x_read(V9X_HDMI_ACR_STATUS_1 + base, "HDMI_ACR_STATUS_1");
    v9x_read(V9X_AFMT_STATUS + base, "AFMT_STATUS");
    v9x_read(V9X_AFMT_AUDIO_PACKET + base, "AFMT_AUDIO_PACKET_CONTROL");
    v9x_read(V9X_AFMT_INFOFRAME0 + base, "AFMT_INFOFRAME_CONTROL0");
}

/* The AVI infoframe for an RGB picture of CEA mode vic (CEA-861-D
 * section 6.4; drm_hdmi_avi_infoframe_from_display_mode's fields):
 * header type 82h, version 2, length 13; PB1 A0 (active format present),
 * PB2 picture aspect (4:3 = 1, 16:9 = 2 for VIC 4, 1280x720p60) and
 * active aspect same as picture (8), PB4 the VIC. Packed as evergreen_set_avi_packet packs it: checksum
 * and PB1-PB3 in AVI_INFO0, PB4-PB7 in INFO1, PB8-PB11 in INFO2, PB12,
 * PB13 and the version in INFO3. */
static void v9x_avi(DWORD vic, DWORD *words)
{
    DWORD pb1 = 0x10ul;
    DWORD pb2 = (vic == 4ul) ? 0x28ul : 0x18ul;
    DWORD sum;

    sum = 0x82ul + 0x02ul + 0x0dul + pb1 + pb2 + vic;
    words[0] = ((0x100ul - (sum & 0xfful)) & 0xfful) | (pb1 << 8) |
               (pb2 << 16);
    words[1] = vic;
    words[2] = 0ul;
    words[3] = 0x02ul << 24;
}

/* radeon_audio_hdmi_mode_set + radeon_audio_enable + evergreen_hdmi_enable,
 * for the DIG at base, CRTC0, pixel clock acr->clock kHz. */
static void v9x_build_on(DWORD base, const struct v9x_acr *acr,
                         DWORD speaker, int avi, DWORD vic)
{
    DWORD words[4];
    DWORD ratio;
    DWORD phase;

    v9x_request.count = 0ul;

    /* dce4_set_mute(true). */
    v9x_rmw(V9X_HDMI_GC + base, 0xfffffffful, V9X_HDMI_GC_AVMUTE, "Mute");

    /* dce4_afmt_hdmi_write_speaker_allocation. */
    v9x_rmw(V9X_AZ_CHANNEL_SPEAKER,
            ~(V9X_DP_CONNECTION | V9X_SPEAKER_MASK),
            V9X_HDMI_CONNECTION | (speaker & V9X_SPEAKER_MASK),
            "SpeakerAllocation");

    /* evergreen_hdmi_write_sad_regs: the LPCM descriptor. */
    v9x_write(V9X_AZ_DESCRIPTOR0, V9X_LPCM_DESCRIPTOR, "SadLpcm");

    /* dce4_afmt_write_latency_fields, no latency in the EDID. */
    v9x_write(V9X_AZ_LIPSYNC, V9X_LIPSYNC_UNKNOWN, "Lipsync");

    /* dce4_hdmi_audio_set_dto: max_ratio = clock / 24000. */
    ratio = acr->clock / 24000ul;
    if (ratio >= 8ul) {
        phase = 192000ul;
        ratio = 3ul;
    } else if (ratio >= 4ul) {
        phase = 96000ul;
        ratio = 2ul;
    } else if (ratio >= 2ul) {
        phase = 48000ul;
        ratio = 1ul;
    } else {
        phase = 24000ul;
        ratio = 0ul;
    }
    v9x_rmw(V9X_DCCG_DTO0_CNTL,
            ~(V9X_DTO_WALLCLOCK_MASK | V9X_DTO1_USE_512FBR), ratio,
            "Dto0Cntl");
    v9x_write(V9X_DCCG_DTO_SOURCE, 0ul, "DtoSourceCrtc0Dto0");
    v9x_write(V9X_DCCG_DTO0_PHASE, phase, "Dto0Phase");
    v9x_write(V9X_DCCG_DTO0_MODULE, acr->clock, "Dto0Module");

    /* dce4_set_vbi_packet. */
    v9x_write(V9X_HDMI_VBI_PACKET + base,
              V9X_HDMI_NULL_SEND | V9X_HDMI_GC_SEND | V9X_HDMI_GC_CONT,
              "VbiPacket");

    /* dce4_hdmi_set_color_depth, 8 bpc. */
    v9x_rmw(V9X_HDMI_CONTROL + base,
            ~(V9X_HDMI_DEEP_COLOR_ENABLE | V9X_HDMI_DEEP_COLOR_DEPTH), 0ul,
            "ColorDepth8");

    /* evergreen_hdmi_update_acr, 8 bpc. */
    v9x_write(V9X_HDMI_ACR_PACKET + base,
              V9X_HDMI_ACR_SOURCE | V9X_HDMI_ACR_AUTO_SEND, "AcrPacket");
    v9x_write(V9X_HDMI_ACR_32_0 + base, (acr->cts32 & 0xffffful) << 12,
              "Acr32Cts");
    v9x_write(V9X_HDMI_ACR_32_0 + base + 0x04ul, acr->n32, "Acr32N");
    v9x_write(V9X_HDMI_ACR_32_0 + base + 0x08ul,
              (acr->cts44 & 0xffffful) << 12, "Acr44Cts");
    v9x_write(V9X_HDMI_ACR_32_0 + base + 0x0cul, acr->n44, "Acr44N");
    v9x_write(V9X_HDMI_ACR_32_0 + base + 0x10ul,
              (acr->cts48 & 0xffffful) << 12, "Acr48Cts");
    v9x_write(V9X_HDMI_ACR_32_0 + base + 0x14ul, acr->n48, "Acr48N");

    /* dce4_set_audio_packet. */
    v9x_write(V9X_AFMT_INFOFRAME0 + base, V9X_AFMT_AUDIO_INFO_UPDATE,
              "AfmtInfoframe");
    v9x_write(V9X_AFMT_60958_0 + base, V9X_60958_0_VALUE, "Iec60958_0");
    v9x_write(V9X_AFMT_60958_1 + base, V9X_60958_1_VALUE, "Iec60958_1");
    v9x_write(V9X_AFMT_60958_2 + base, V9X_60958_2_VALUE, "Iec60958_2");
    v9x_write(V9X_AFMT_PACKET2 + base, V9X_PACKET2_VALUE, "ChannelEnable");
    v9x_write(V9X_HDMI_AUDIO_PACKET + base, V9X_HDMI_AUDIO_PACKET_VALUE,
              "HdmiAudioPacket");
    v9x_rmw(V9X_AFMT_AUDIO_PACKET + base, 0xfffffffful,
            V9X_AFMT_RESET_FIFO | V9X_AFMT_60958_CS_UPDATE, "CsUpdate");

    /* evergreen_set_avi_packet. */
    if (avi) {
        v9x_avi(vic, words);
        v9x_write(V9X_AFMT_AVI_INFO0 + base, words[0], "AviInfo0");
        v9x_write(V9X_AFMT_AVI_INFO0 + base + 0x04ul, words[1], "AviInfo1");
        v9x_write(V9X_AFMT_AVI_INFO0 + base + 0x08ul, words[2], "AviInfo2");
        v9x_write(V9X_AFMT_AVI_INFO0 + base + 0x0cul, words[3], "AviInfo3");
        v9x_rmw(V9X_HDMI_INFOFRAME1 + base, ~V9X_HDMI_AVI_LINE_MASK, 2ul,
                "AviLine");
    }

    /* dce4_set_mute(false). */
    v9x_rmw(V9X_HDMI_GC + base, ~V9X_HDMI_GC_AVMUTE, 0ul, "Unmute");

    /* dce4_audio_enable(mask 0Fh). */
    v9x_rmw(V9X_AZ_HOT_PLUG, 0xfffffffful,
            V9X_AZ_AUDIO_ENABLED | V9X_AZ_PIN_AUDIO_ENABLED, "AudioEnabled");

    /* evergreen_hdmi_enable(true), sink with audio. */
    v9x_write(V9X_HDMI_INFOFRAME0 + base,
              V9X_HDMI_AVI_INFO_SEND | V9X_HDMI_AVI_INFO_CONT |
              V9X_HDMI_AUDIO_INFO_SEND | V9X_HDMI_AUDIO_INFO_CONT,
              "HdmiInfoframes");
    v9x_rmw(V9X_AFMT_AUDIO_PACKET + base, 0xfffffffful,
            V9X_AFMT_SAMPLE_SEND, "SampleSend");

    v9x_read(V9X_HDMI_STATUS + base, "HDMI_STATUS");
    v9x_read(V9X_AFMT_STATUS + base, "AFMT_STATUS");
    v9x_read(V9X_HDMI_ACR_STATUS_0 + base, "HDMI_ACR_STATUS_0");
}

/* evergreen_hdmi_enable(false) and dce4_audio_enable(0), plus the null/GC
 * packets back off as the VBIOS left them. */
static void v9x_build_off(DWORD base)
{
    v9x_request.count = 0ul;
    v9x_rmw(V9X_AFMT_AUDIO_PACKET + base, ~V9X_AFMT_SAMPLE_SEND, 0ul,
            "SampleSendOff");
    v9x_write(V9X_HDMI_INFOFRAME0 + base, 0ul, "HdmiInfoframesOff");
    v9x_rmw(V9X_AZ_HOT_PLUG, ~(V9X_AZ_AUDIO_ENABLED | V9X_AZ_PIN_AUDIO_ENABLED),
            0ul, "AudioEnabledOff");
    v9x_write(V9X_HDMI_VBI_PACKET + base, 0ul, "VbiPacketOff");
}

/* test: the audio formatter's own test signal instead of the codec's
 * samples (evergreend.h AFMT_AUDIO_TEST_EN, bit 12 of
 * AFMT_AUDIO_PACKET_CONTROL, and AFMT_RAMP_CONTROL0-3: MAX_COUNT,
 * MIN_COUNT, INC_COUNT, DEC_COUNT, 24 bits each). Linux never uses it,
 * so the waveform is not documented; a ramp from 0 to 200000h in steps of
 * 2000h is meant to give a triangle of a quarter of full scale, 512
 * samples a period (93.75 Hz at 48 kHz), if the counts are 24-bit
 * samples per frame. Any sound at all says the link carries audio
 * packets; silence says it does not, whatever the codec sends. testoff
 * clears the test bit. */
#define V9X_AFMT_RAMP0          0x7110ul
#define V9X_AFMT_AUDIO_TEST_EN  0x00001000ul
#define V9X_RAMP_MAX            0x00200000ul
#define V9X_RAMP_STEP           0x00002000ul

static void v9x_build_test(DWORD base, int enable)
{
    v9x_request.count = 0ul;
    if (!enable) {
        v9x_rmw(V9X_AFMT_AUDIO_PACKET + base, ~V9X_AFMT_AUDIO_TEST_EN, 0ul,
                "TestOff");
        return;
    }
    v9x_write(V9X_AFMT_RAMP0 + base, V9X_RAMP_MAX, "RampMax");
    v9x_write(V9X_AFMT_RAMP0 + base + 0x04ul, 0ul, "RampMin");
    v9x_write(V9X_AFMT_RAMP0 + base + 0x08ul, V9X_RAMP_STEP, "RampInc");
    v9x_write(V9X_AFMT_RAMP0 + base + 0x0cul, V9X_RAMP_STEP, "RampDec");
    v9x_rmw(V9X_AFMT_AUDIO_PACKET + base, 0xfffffffful,
            V9X_AFMT_AUDIO_TEST_EN | V9X_AFMT_SAMPLE_SEND, "TestOn");
    v9x_read(V9X_AFMT_STATUS + base, "AFMT_STATUS");
    v9x_read(V9X_HDMI_STATUS + base, "HDMI_STATUS");
}

/* hdmi / dvi: the encoder-mode writes the VBIOS's DIGxEncoderControl
 * (command table 4, action ATOM_ENCODER_CMD_SETUP, DIG 3, 74.25 MHz, 4
 * lanes, 8 bpc) makes, found by running the table from this card's ROM in
 * docs\probe\oland-clocks-2026-11-18\atom_sim.py with ucEncoderMode 3 and
 * 2 and comparing: DIG_FE_CNTL bits 14:12 take the mode (2 DVI, 3 HDMI),
 * TMDS_CTL_BITS bit 0 is 1 for DVI and 0 for HDMI, DIG_CLOCK_PATTERN gets
 * 1Fh either way, and DIG_FE_CNTL's DIG_START (bit 10) is set last. The
 * VBIOS's own DVI setup left DIG_START clear by the time Windows ran, so
 * it is pulsed (set, then cleared) here. Names: amdgpu dce_6_0_d.h,
 * whose DCE6 layout matches DCE4 at every register both name. */
#define V9X_DIG_MODE_MASK        0x00007000ul
#define V9X_DIG_MODE_DVI         0x00002000ul
#define V9X_DIG_MODE_HDMI        0x00003000ul
#define V9X_DIG_START            0x00000400ul
#define V9X_TMDS_CTL_DVI         0x00000001ul
#define V9X_CLOCK_PATTERN_MASK   0x000003fful
#define V9X_CLOCK_PATTERN_TMDS   0x0000001ful

static void v9x_build_mode(DWORD base, int hdmi)
{
    v9x_request.count = 0ul;
    v9x_rmw(V9X_DIG_FE_CNTL + base, ~V9X_DIG_MODE_MASK,
            hdmi ? V9X_DIG_MODE_HDMI : V9X_DIG_MODE_DVI, "EncoderMode");
    v9x_rmw(V9X_TMDS_CTL_BITS + base, ~V9X_TMDS_CTL_DVI,
            hdmi ? 0ul : V9X_TMDS_CTL_DVI, "TmdsCtlBits");
    v9x_rmw(V9X_DIG_CLOCK_PATTERN + base, ~V9X_CLOCK_PATTERN_MASK,
            V9X_CLOCK_PATTERN_TMDS, "ClockPattern");
    v9x_rmw(V9X_DIG_FE_CNTL + base, 0xfffffffful, V9X_DIG_START, "DigStart");
    v9x_rmw(V9X_DIG_FE_CNTL + base, ~V9X_DIG_START, 0ul, "DigStartClear");
    v9x_read(V9X_TMDS_CNTL + base, "TMDS_CNTL");
    v9x_read(V9X_HDMI_STATUS + base, "HDMI_STATUS");
    v9x_read(V9X_AFMT_STATUS + base, "AFMT_STATUS");
}

/* rate: CRTC0's refresh and pixel clock, measured. The table in
 * display_audio.c knows a timing by its totals, and a VBIOS can drive
 * totals that no standard names (1664x798 under Quake 3's 1024x768 on
 * the HD 5450), so the clock is counted, not assumed: frames in
 * V9X_RATE_WAIT_MS by GetTickCount, times the totals. 600 frames at
 * 60 Hz resolve the clock to about 0.2 %. */
static void v9x_build_rate(void)
{
    v9x_request.count = 0ul;
    v9x_read(V9X_CRTC0_FRAME_COUNT, "CRTC0_STATUS_FRAME_COUNT");
    v9x_read(V9X_CRTC0_H_TOTAL, "CRTC0_H_TOTAL");
    v9x_read(V9X_CRTC0_V_TOTAL, "CRTC0_V_TOTAL");
    v9x_read(V9X_CRTC0_H_BLANK, "CRTC0_H_BLANK_START_END");
    v9x_read(V9X_CRTC0_V_BLANK, "CRTC0_V_BLANK_START_END");
}

/* pll: every dword of 400h-4FCh, read only, under [Pll]. Linux radeon
 * programs the pixel PLLs only through AtomBIOS's SetPixelClock on DCE4
 * and names no divider register for them; r500_reg.h puts the AVIVO
 * P1PLL/P2PLL dividers in this block. Dumped at two measured clocks
 * (74.25 MHz desktop, 79.5 MHz under Quake 3) to find which words hold
 * the reference, feedback and post dividers. */
#define V9X_PLL_FIRST            0x0400ul
#define V9X_PLL_LIMIT            0x0500ul

static void v9x_dump_pll(void)
{
    DWORD offset;

    v9x_request.count = 0ul;
    for (offset = V9X_PLL_FIRST; offset < V9X_PLL_LIMIT; offset += 4ul) {
        v9x_read(offset, "PLL");
    }
    if (!v9x_run()) {
        v9x_finish(2u);
    }
    v9x_publish("Pll");
    v9x_build_rate();
    if (!v9x_run()) {
        v9x_finish(2u);
    }
    v9x_publish("Rate");
    v9x_text("Report", "Result", "COMPLETE");
    v9x_finish(0u);
}

static void v9x_measure_rate(void)
{
    DWORD first_count;
    DWORD first_tick;
    DWORD frames;
    DWORD ms;
    DWORD htotal;
    DWORD vtotal;
    DWORD hblank;
    DWORD vblank;

    v9x_build_rate();
    if (!v9x_run()) {
        v9x_finish(2u);
    }
    first_tick = GetTickCount();
    first_count = v9x_result.after[0];
    Sleep(v9x_option("/ms:", V9X_RATE_WAIT_MS, 0));
    if (!v9x_run()) {
        v9x_finish(2u);
    }
    ms = GetTickCount() - first_tick;
    v9x_publish("Rate");
    frames = (v9x_result.after[0] - first_count) & V9X_FRAME_COUNT_MASK;
    htotal = (v9x_result.after[1] & 0x3ffful) + 1ul;
    vtotal = (v9x_result.after[2] & 0x3ffful) + 1ul;
    hblank = v9x_result.after[3];
    vblank = v9x_result.after[4];

    /* BLANK_START_END: start (first blank) in 13:0, end (first active)
     * in 29:16, as read on the HD 5450 (01400640h: 1600 and 320). */
    v9x_number("Report", "HTotal", htotal);
    v9x_number("Report", "VTotal", vtotal);
    v9x_number("Report", "HActive",
               (hblank & 0x3ffful) - ((hblank >> 16) & 0x3ffful));
    v9x_number("Report", "VActive",
               (vblank & 0x3ffful) - ((vblank >> 16) & 0x3ffful));
    v9x_number("Report", "Frames", frames);
    v9x_number("Report", "Milliseconds", ms);
    if (ms == 0ul) {
        v9x_text("Report", "Result", "NO-TIME");
        v9x_finish(5u);
    }
    v9x_number("Report", "RefreshMilliHz", (frames * 1000000ul) / ms);
    v9x_number("Report", "ClockKHz", (htotal * vtotal / 10ul * frames) /
               (ms / 10ul));
    v9x_text("Report", "Result", "COMPLETE");
    v9x_finish(0u);
}

/* The DIG whose front end has its symbol clock on and scans CRTC0, from a
 * state run; V9X_DIG_COUNT if none or more than one. */
static DWORD v9x_active_dig(void)
{
    DWORD dig;
    DWORD found = V9X_DIG_COUNT;
    DWORD value;

    for (dig = 0ul; dig < V9X_DIG_COUNT; ++dig) {
        value = v9x_result.after[3ul + dig];
        if ((value & V9X_DIG_SYMCLK_FE_ON) != 0ul &&
            (value & V9X_DIG_SOURCE_MASK) == 0ul) {
            if (found != V9X_DIG_COUNT) {
                return V9X_DIG_COUNT;
            }
            found = dig;
        }
    }
    return found;
}

void __stdcall V9xEvergreenAudioEnableEntry(void)
{
    const struct v9x_acr *acr;
    DWORD config;
    DWORD clock;
    DWORD speaker;
    DWORD dig;
    DWORD base;
    DWORD index;
    DWORD htotal;
    DWORD vtotal;
    DWORD vic;
    int on;
    int off;
    int test;
    int testoff;
    int hdmi;
    int dvi;
    int rate;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_EGAE_PATH);
    v9x_text("Report", "Tool", "V9XEGAE");
    v9x_text("Report", "Build", V9X_BUILD_ID);

    on = v9x_find(" on") != 0;
    off = v9x_find(" off") != 0;
    testoff = v9x_find(" testoff") != 0;
    test = !testoff && v9x_find(" test") != 0;
    hdmi = v9x_find(" hdmi") != 0;
    dvi = v9x_find(" dvi") != 0;
    rate = v9x_find(" rate") != 0;
    v9x_text("Report", "Mode", on ? "on" : (off ? "off" :
             (test ? "test" : (testoff ? "testoff" :
             (hdmi ? "hdmi" : (dvi ? "dvi" :
             (rate ? "rate" : "state")))))));

    speaker = v9x_option("/speaker:", 0x01ul, 1);
    v9x_key("Report", "Speaker", speaker);

    config = v9x_find_device();
    if (config == 0ul) {
        v9x_text("Report", "Result", "NO-1002-68F9");
        v9x_finish(1u);
    }
    v9x_key("Report", "Config", config);
    v9x_request.config = config;

    if (rate) {
        v9x_measure_rate();
    }
    if (v9x_find(" pll") != 0) {
        v9x_dump_pll();
    }

    /* Find the encoder. */
    v9x_build_state(0xfffffffful);
    if (!v9x_run()) {
        v9x_finish(2u);
    }
    v9x_publish("Scan");
    dig = v9x_active_dig();
    if (dig == V9X_DIG_COUNT) {
        v9x_text("Report", "Result", "NO-SINGLE-ACTIVE-DIG");
        v9x_finish(3u);
    }
    v9x_number("Report", "Dig", dig);
    base = v9x_dig_offsets[dig];

    /* CEA mode and pixel clock from the CRTC totals (CRTC_H_TOTAL /
     * CRTC_V_TOTAL hold total - 1; CEA-861-D table 3): 800x525 is VIC 1 at
     * 25.175 MHz, 1650x750 VIC 4 (1280x720p60) at 74.25 MHz, which the
     * i5-4570's HD 5450 VBIOS drives under a 640x480 desktop. Other
     * timings get VIC 0 and need /clock. */
    htotal = (v9x_result.after[0] & 0x3ffful) + 1ul;
    vtotal = (v9x_result.after[1] & 0x3ffful) + 1ul;
    v9x_number("Report", "HTotal", htotal);
    v9x_number("Report", "VTotal", vtotal);
    vic = 0ul;
    clock = 0ul;
    if (htotal == 800ul && vtotal == 525ul) {
        vic = 1ul;
        clock = 25175ul;
    } else if (htotal == 1650ul && vtotal == 750ul) {
        vic = 4ul;
        clock = 74250ul;
    }
    clock = v9x_option("/clock:", clock, 0);
    acr = 0;
    for (index = 0ul; index < V9X_ACR_COUNT; ++index) {
        if (v9x_acr_table[index].clock == clock) {
            acr = &v9x_acr_table[index];
        }
    }
    v9x_number("Report", "AviVic", vic);
    v9x_number("Report", "ClockKHz", clock);

    v9x_build_state(base);
    if (!v9x_run()) {
        v9x_finish(2u);
    }
    v9x_publish("Before");

    if (on) {
        if (acr == 0) {
            v9x_text("Report", "Result", "CLOCK-NOT-IN-ACR-TABLE");
            v9x_finish(4u);
        }
        v9x_build_on(base, acr, speaker, v9x_find("/noavi") == 0, vic);
    } else if (off) {
        v9x_build_off(base);
    } else if (test || testoff) {
        v9x_build_test(base, test);
    } else if (hdmi || dvi) {
        v9x_build_mode(base, hdmi);
    }
    if (on || off || test || testoff || hdmi || dvi) {
        if (!v9x_run()) {
            v9x_finish(2u);
        }
        v9x_publish("Ops");
        v9x_build_state(base);
        if (!v9x_run()) {
            v9x_finish(2u);
        }
        v9x_publish("After");
    }
    v9x_text("Report", "Result", "COMPLETE");
    v9x_finish(0u);
}
