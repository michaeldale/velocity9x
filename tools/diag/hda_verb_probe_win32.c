/*
 * V9XRNHV.EXE: send Linux's AMD channel-map verbs to the 1002:AA01 codec
 * behind a Renoir/Cezanne HD Audio controller (1002:1637).
 *
 * GitHub 38 / WDMHDA#104, docs\plans\display-audio-hdmi-dp.md Phase 6. With
 * DP audio packets on, the stream running and its buffer holding music,
 * the monitor stays silent; the codec's channel-map registers read 0
 * (every output slot off), and Linux's codec driver sets them through AMD
 * vendor verbs WDMHDA does not send
 * (docs\decisions\2026-12-02-cezanne-dp-audio-enabled.md). Usage:
 *
 *   V9XRNHV get    read the AMD verbs and Get Pin Sense (F09h: bit 31
 *                  presence detect, bit 30 ELD valid) on pins 03h-09h
 *   V9XRNHV set    send Linux's stereo setup to those pins, then read back
 *   V9XRNHV rev    read only the codec's vendor and revision IDs
 *                  (1002:AA68 too, the HD 5450's HDMI audio)
 *   V9XRNHV conv   read each converter's stream and channel (F06h),
 *                  digital control (F0Dh) and format (A00h), and pin
 *                  09h's sense
 *   V9XRNHV linux  leave the converters as Linux does while it plays
 *                  (GitHub 38's /proc dump, 2026-12-04): converter 08h's
 *                  digital control 0281h (enabled, generation level,
 *                  category 02h), converters 02h-06h on stream 0; then
 *                  conv. Sent while WDMHDA's stream runs, since WDMHDA
 *                  sets the converters up when a stream starts.
 *   V9XRNHV retag [t]  as linux, but first move WDMHDA's running stream
 *                  from its tag (5) to Linux's (t, default 1): the first
 *                  output descriptor's stream number, then converter 08h
 *                  to stream t (2026-12-06). Sent while the stream runs;
 *                  WDMHDA puts tag 5 back at its next start.
 *
 * The setup, as sound/pci/hda/patch_hdmi.c does it for a codec of
 * revision 3 or later (this one reports 100700h): atihdmi_init sends
 * ATI_VERB_SET_DOWNMIX_INFO (772h) = 0 and ATI_VERB_SET_MULTICHANNEL_MODE
 * (789h) = 1 (single); atihdmi_pin_setup_infoframe sends
 * ATI_VERB_SET_CHANNEL_ALLOCATION (771h) = 0 (FL/FR); and
 * atihdmi_pin_set_slot_channel maps slot 0 <- channel 0 with 777h = 01h
 * and slot 1 <- channel 1 with 785h = 11h ((channel << 4) | ATI_OUT_ENABLE),
 * the other slots (778h-77Ah, 786h-788h) to 0.
 *
 * RNHV.VXD sends through the immediate command interface and accepts only
 * the AMD verbs 770h-789h and their gets, and the converter verbs above,
 * on nodes 02h-0Dh
 * (hda_verb_probe.asm). Results: C:\V9XDIAG\V9XRNHV.INI, per verb its word,
 * flags and response.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_RNHV_PATH        V9X_DIAG_PATH("V9XRNHV.INI")
#define V9X_RNHV_VXD         "\\\\.\\RNHV.VXD"
#define V9X_RNHV_MAGIC       0x56484e52ul
#define V9X_RNHV_RUN         1u
#define V9X_RNHV_HEADER      8u
#define V9X_VERB_MAX         32u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_PCI_FUNCTIONS    8ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_AUDIO     0x1637ul
#define V9X_DEVICE_AUDIO_EG  0xaa68ul

/* AMD vendor verbs (patch_hdmi.c ATI_VERB_*). */
#define V9X_ATI_SET_CHANNEL_ALLOCATION 0x771ul
#define V9X_ATI_SET_DOWNMIX_INFO       0x772ul
#define V9X_ATI_SET_MULTICHANNEL_01    0x777ul
#define V9X_ATI_SET_MULTICHANNEL_23    0x778ul
#define V9X_ATI_SET_MULTICHANNEL_45    0x779ul
#define V9X_ATI_SET_MULTICHANNEL_67    0x77aul
#define V9X_ATI_SET_MULTICHANNEL_1     0x785ul
#define V9X_ATI_SET_MULTICHANNEL_3     0x786ul
#define V9X_ATI_SET_MULTICHANNEL_5     0x787ul
#define V9X_ATI_SET_MULTICHANNEL_7     0x788ul
#define V9X_ATI_SET_MULTICHANNEL_MODE  0x789ul
#define V9X_ATI_GET_OFFSET             0x800ul /* 77xh -> F7xh */
#define V9X_ATI_MULTICHANNEL_SINGLE    0x01ul
#define V9X_ATI_SLOT0_CH0              0x01ul
#define V9X_ATI_SLOT1_CH1              0x11ul

/* The connected digital pins on this codec (Linux codec dump: 03h, 05h,
 * 07h, 09h are [Jack] Digital Out; 0Bh, 0Dh N/A). WDMHDA streams to all
 * four, so each gets the same map. */
#define V9X_PIN_COUNT 4u
static const DWORD v9x_pins[V9X_PIN_COUNT] = { 0x03ul, 0x05ul, 0x07ul, 0x09ul };

/* The gets read back, per pin. */
#define V9X_GET_COUNT 6u
#define V9X_GET_PIN_SENSE              0xf09ul /* HD Audio 7.3.3.15 */
static const DWORD v9x_gets[V9X_GET_COUNT] = {
    V9X_ATI_SET_MULTICHANNEL_MODE, V9X_ATI_SET_MULTICHANNEL_01,
    V9X_ATI_SET_MULTICHANNEL_1, V9X_ATI_SET_MULTICHANNEL_23,
    V9X_ATI_SET_CHANNEL_ALLOCATION, V9X_ATI_SET_DOWNMIX_INFO
};

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_rnhv_request {
    DWORD config;
    DWORD count;
    DWORD verbs[V9X_VERB_MAX];
};

struct v9x_rnhv_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar0;
    DWORD run;
    DWORD ics_before;
    DWORD cf8;
    DWORD refused;
    DWORD verbs[V9X_VERB_MAX];
    DWORD responses[V9X_VERB_MAX];
    DWORD flags[V9X_VERB_MAX];
};

typedef char v9x_rnhv_header_matches[
    offsetof(struct v9x_rnhv_result, verbs) ==
    sizeof(DWORD) * V9X_RNHV_HEADER ? 1 : -1];

static struct v9x_rnhv_request v9x_request;
static struct v9x_rnhv_result v9x_result;
static DWORD v9x_batch;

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
    WritePrivateProfileStringA(section, key, value, V9X_RNHV_PATH);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_finish(UINT code)
{
    WritePrivateProfileStringA(0, 0, 0, V9X_RNHV_PATH);
    ExitProcess(code);
}

static DWORD v9x_verb(DWORD nid, DWORD verb, DWORD payload)
{
    return (nid << 20) | (verb << 8) | (payload & 0xfful);
}

static void v9x_add(DWORD word)
{
    v9x_request.verbs[v9x_request.count++] = word;
}

/* Runs the batch and writes [Batch<n>]: V<i>=word flags response. Returns
 * nonzero if every verb got a response. */
static int v9x_run(HANDLE device, const char *name)
{
    DWORD returned;
    DWORD index;
    BOOL ok;
    char section[16];
    char key[8];
    char line[32];

    lstrcpyA(section, "Batch");
    v9x_decimal(section + 5, v9x_batch++);
    v9x_text(section, "Name", name);
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_RNHV_RUN, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_RNHV_MAGIC) {
        v9x_text(section, "Result", "DIOC-FAILED");
        return 0;
    }
    v9x_key(section, "Status", v9x_result.status);
    v9x_key(section, "IcsBefore", v9x_result.ics_before);
    v9x_key(section, "Refused", v9x_result.refused);
    for (index = 0ul; index < v9x_request.count; ++index) {
        lstrcpyA(key, "V");
        v9x_decimal(key + 1, index);
        v9x_hex(line, v9x_result.verbs[index], 8);
        line[8] = ' ';
        v9x_hex(line + 9, v9x_result.flags[index], 1);
        line[10] = ' ';
        v9x_hex(line + 11, v9x_result.responses[index], 8);
        v9x_text(section, key, line);
    }
    if (v9x_result.run != v9x_request.count) {
        v9x_text(section, "Result", "INCOMPLETE");
        return 0;
    }
    v9x_text(section, "Result", "RUN");
    return 1;
}

static int v9x_run_gets(HANDLE device)
{
    DWORD pin;
    DWORD get;

    v9x_request.count = 0ul;
    for (pin = 0ul; pin < V9X_PIN_COUNT; ++pin) {
        for (get = 0ul; get < V9X_GET_COUNT; ++get) {
            v9x_add(v9x_verb(v9x_pins[pin],
                             v9x_gets[get] + V9X_ATI_GET_OFFSET, 0ul));
        }
        v9x_add(v9x_verb(v9x_pins[pin], V9X_GET_PIN_SENSE, 0ul));
    }
    return v9x_run(device, "get");
}

static int v9x_run_sets(HANDLE device)
{
    DWORD pin;
    DWORD nid;

    v9x_request.count = 0ul;
    for (pin = 0ul; pin < V9X_PIN_COUNT; ++pin) {
        nid = v9x_pins[pin];
        v9x_add(v9x_verb(nid, V9X_ATI_SET_DOWNMIX_INFO, 0ul));
        v9x_add(v9x_verb(nid, V9X_ATI_SET_MULTICHANNEL_MODE,
                         V9X_ATI_MULTICHANNEL_SINGLE));
        v9x_add(v9x_verb(nid, V9X_ATI_SET_CHANNEL_ALLOCATION, 0ul));
        v9x_add(v9x_verb(nid, V9X_ATI_SET_MULTICHANNEL_01, V9X_ATI_SLOT0_CH0));
        v9x_add(v9x_verb(nid, V9X_ATI_SET_MULTICHANNEL_1, V9X_ATI_SLOT1_CH1));
        v9x_add(v9x_verb(nid, V9X_ATI_SET_MULTICHANNEL_23, 0ul));
        v9x_add(v9x_verb(nid, V9X_ATI_SET_MULTICHANNEL_3, 0ul));
        v9x_add(v9x_verb(nid, V9X_ATI_SET_MULTICHANNEL_45, 0ul));
    }
    if (!v9x_run(device, "set-1")) {
        return 0;
    }
    v9x_request.count = 0ul;
    for (pin = 0ul; pin < V9X_PIN_COUNT; ++pin) {
        nid = v9x_pins[pin];
        v9x_add(v9x_verb(nid, V9X_ATI_SET_MULTICHANNEL_5, 0ul));
        v9x_add(v9x_verb(nid, V9X_ATI_SET_MULTICHANNEL_67, 0ul));
        v9x_add(v9x_verb(nid, V9X_ATI_SET_MULTICHANNEL_7, 0ul));
    }
    return v9x_run(device, "set-2");
}

/* conv and linux: the converters feeding pins 03h-09h (each pin's one
 * connection in the Linux dump), and the standard verbs (HD Audio 1.0a
 * 7.3.3.8, 7.3.3.9, 7.3.3.11). */
#define V9X_CONVERTER_COUNT  4u
static const DWORD v9x_converters[V9X_CONVERTER_COUNT] = {
    0x02ul, 0x04ul, 0x06ul, 0x08ul
};
#define V9X_DP_CONVERTER     0x08ul
#define V9X_DP_PIN           0x09ul
#define V9X_SET_STREAM       0x706ul
#define V9X_GET_STREAM       0xf06ul
#define V9X_SET_DIGITAL_1    0x70dul
#define V9X_SET_DIGITAL_2    0x70eul
#define V9X_GET_DIGITAL      0xf0dul
#define V9X_GET_FORMAT       0xa00ul
/* Linux's converter 08h: "Digital: Enabled GenLevel", "Digital category:
 * 0x2" (DigEn bit 0, L bit 7; category in the second byte). */
#define V9X_LINUX_DIGITAL_1  0x81ul
#define V9X_LINUX_CATEGORY   0x02ul

static int v9x_run_converter_gets(HANDLE device)
{
    DWORD index;
    DWORD nid;

    v9x_request.count = 0ul;
    for (index = 0ul; index < V9X_CONVERTER_COUNT; ++index) {
        nid = v9x_converters[index];
        v9x_add(v9x_verb(nid, V9X_GET_STREAM, 0ul));
        v9x_add(v9x_verb(nid, V9X_GET_DIGITAL, 0ul));
        v9x_add(v9x_verb(nid, V9X_GET_FORMAT, 0ul));
    }
    v9x_add(v9x_verb(V9X_DP_PIN, V9X_GET_PIN_SENSE, 0ul));
    return v9x_run(device, "conv");
}

static int v9x_run_linux(HANDLE device)
{
    DWORD index;
    DWORD nid;

    v9x_request.count = 0ul;
    v9x_add(v9x_verb(V9X_DP_CONVERTER, V9X_SET_DIGITAL_1,
                     V9X_LINUX_DIGITAL_1));
    v9x_add(v9x_verb(V9X_DP_CONVERTER, V9X_SET_DIGITAL_2,
                     V9X_LINUX_CATEGORY));
    for (index = 0ul; index < V9X_CONVERTER_COUNT; ++index) {
        nid = v9x_converters[index];
        if (nid != V9X_DP_CONVERTER) {
            v9x_add(v9x_verb(nid, V9X_SET_STREAM, 0ul));
        }
    }
    return v9x_run(device, "linux");
}

/* retag: RNHV.VXD's pseudo-verb E000000th sets the first output stream
 * descriptor's stream number to t (hda_verb_probe.asm). */
#define V9X_RETAG_MARK       0xe0000000ul
#define V9X_RETAG_DEFAULT    1ul
#define V9X_RETAG_MAX        15ul
#define V9X_STREAM_SHIFT     4

static int v9x_run_retag(HANDLE device, DWORD tag)
{
    v9x_request.count = 0ul;
    v9x_add(V9X_RETAG_MARK | tag);
    v9x_add(v9x_verb(V9X_DP_CONVERTER, V9X_SET_STREAM,
                     tag << V9X_STREAM_SHIFT));
    return v9x_run(device, "retag");
}

/* The tag after "retag": one or two decimal digits, default 1; 0 if out
 * of range. */
static DWORD v9x_retag_arg(const char *at)
{
    DWORD tag;

    while (*at != '\0' && *at != ' ' && *at != '\t') {
        ++at;
    }
    while (*at == ' ' || *at == '\t') {
        ++at;
    }
    if (*at < '0' || *at > '9') {
        return V9X_RETAG_DEFAULT;
    }
    tag = 0ul;
    while (*at >= '0' && *at <= '9') {
        tag = tag * 10ul + (DWORD)(*at - '0');
        if (tag > V9X_RETAG_MAX) {
            return 0ul;
        }
        ++at;
    }
    return tag;
}

/* rev: the root node's Vendor ID and Revision ID (Get Parameter F00h,
 * parameters 00h and 02h; HD Audio specification 7.3.4.1-2). Linux's
 * patch_hdmi.c treats codec 1002AA01 as AMD's multichannel-capable kind
 * (and sends the vendor verbs) when revision bits 15:8 are 3 or more;
 * WDMHDA 26D applies the same test. */
#define V9X_ROOT_VENDOR   0x000f0000ul
#define V9X_ROOT_REVISION 0x000f0002ul

static int v9x_run_root(HANDLE device)
{
    v9x_request.count = 0ul;
    v9x_add(V9X_ROOT_VENDOR);
    v9x_add(V9X_ROOT_REVISION);
    return v9x_run(device, "root");
}

/* The first 1002:1637 or 1002:AA68 (the HD 5450's HDMI audio) on buses
 * 0-15, any function; 0 if none. */
static DWORD v9x_find_audio(void)
{
    DWORD bus;
    DWORD slot;
    DWORD function;
    DWORD config;
    DWORD id;

    for (bus = 0ul; bus < V9X_PCI_BUSES; ++bus) {
        for (slot = 0ul; slot < V9X_PCI_DEVICES; ++slot) {
            for (function = 0ul; function < V9X_PCI_FUNCTIONS; ++function) {
                config = V9X_PCI_ENABLE | (bus << 16) | (slot << 11) |
                         (function << 8);
                id = v9x_config_read(config, 0ul);
                if ((id & 0xfffful) == V9X_VENDOR_ATI &&
                    ((id >> 16) == V9X_DEVICE_AUDIO ||
                     (id >> 16) == V9X_DEVICE_AUDIO_EG)) {
                    return config;
                }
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

void __stdcall V9xHdaVerbEntry(void)
{
    const char *mode;
    HANDLE device;
    DWORD config;
    int set;
    int rev;
    int conv;
    int linux_mode;
    int retag;
    DWORD tag;
    int ok;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_RNHV_PATH);
    v9x_text("Report", "Tool", "V9XRNHV");
    v9x_text("Report", "Build", V9X_BUILD_ID);

    mode = v9x_first_arg();
    set = v9x_word_is(mode, "set");
    rev = v9x_word_is(mode, "rev");
    conv = v9x_word_is(mode, "conv");
    linux_mode = v9x_word_is(mode, "linux");
    retag = v9x_word_is(mode, "retag");
    tag = retag ? v9x_retag_arg(mode) : 0ul;
    if ((retag && tag == 0ul) ||
        (!set && !rev && !conv && !linux_mode && !retag &&
         !v9x_word_is(mode, "get"))) {
        v9x_text("Report", "Result",
                 "USAGE: V9XRNHV get | set | rev | conv | linux | retag [1-15]");
        v9x_finish(3u);
    }
    v9x_text("Report", "Mode",
             set ? "set" : (rev ? "rev" : (conv ? "conv" :
                           (linux_mode ? "linux" :
                           (retag ? "retag" : "get")))));
    if (retag) {
        v9x_key("Report", "Tag", tag);
    }

    config = v9x_find_audio();
    if (config == 0ul) {
        v9x_text("Report", "Result", "NO-AMD-HDMI-AUDIO");
        v9x_finish(1u);
    }
    v9x_key("Report", "Config", config);
    v9x_request.config = config;

    device = CreateFileA(V9X_RNHV_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Report", "Result", "VXD-LOAD-FAILED");
        v9x_key("Report", "LoadError", GetLastError());
        v9x_finish(2u);
    }

    if (rev) {
        ok = v9x_run_root(device);
        CloseHandle(device);
        v9x_text("Report", "Result", ok ? "COMPLETE" : "FAILED");
        v9x_finish(ok ? 0u : 4u);
    }
    if (conv || linux_mode || retag) {
        ok = v9x_run_converter_gets(device);
        if (ok && retag) {
            ok = v9x_run_retag(device, tag) && v9x_run_linux(device) &&
                 v9x_run_converter_gets(device);
        } else if (ok && linux_mode) {
            ok = v9x_run_linux(device) && v9x_run_converter_gets(device);
        }
        CloseHandle(device);
        v9x_text("Report", "Result", ok ? "COMPLETE" : "FAILED");
        v9x_finish(ok ? 0u : 4u);
    }
    ok = v9x_run_gets(device);
    if (ok && set) {
        ok = v9x_run_sets(device);
        if (ok) {
            ok = v9x_run_gets(device);
        }
    }
    CloseHandle(device);
    v9x_text("Report", "Result", ok ? "COMPLETE" : "FAILED");
    v9x_finish(ok ? 0u : 4u);
}
