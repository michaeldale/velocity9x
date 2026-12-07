/*
 * V9XRNAE.EXE: turn DisplayPort audio on (or off) on an AMD Renoir/Cezanne
 * (DCN 2.1) running the vbe package.
 *
 * GitHub 38 / WDMHDA#104, docs\plans\display-audio-hdmi-dp.md Phase 6.
 * docs\decisions\2026-12-02-cezanne-dp-audio-left-off.md measured M-VEYK4N
 * with its DP link live on one stream encoder and everything on the audio
 * side off. This is Linux's DP audio enable, step for step, for that one
 * encoder and one audio endpoint, so that the HD Audio driver's samples
 * reach the monitor. Usage:
 *
 *   V9XRNAE state        read only: which encoder drives DP, endpoint state
 *   V9XRNAE on [n] [nosplit] [nospeaker] [dto600] [chmap] [eld] [mempwr]
 *                        enable, audio endpoint n (0-5, default 3);
 *                        the switches drop one Linux step each
 *   V9XRNAE off [n]      Linux's disable for the same registers
 *
 * Every write goes through RNAE.VXD, which refuses anything outside its
 * register lists and reads each register back. Results go to
 * C:\V9XDIAG\V9XRNAE.INI: the encoder chosen, and for every operation
 * its register, value before and value after.
 *
 * Not done here: the ELD and audio descriptors that Linux's az_configure
 * also writes (WDMHDA reads neither; Drew, GitHub 38). The endpoint's
 * CHANNEL_SPEAKER (speaker allocation and DP connection type), SDP
 * splitting and the spread-adjusted DTO were added after a Linux register
 * dump from M-VEYK4N showed them set there; the first run lacked them and
 * gave noise instead of music.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_RNAE_PATH        V9X_DIAG_PATH("V9XRNAE.INI")
#define V9X_RNAE_VXD         "\\\\.\\RNAE.VXD"
#define V9X_RNAE_MAGIC       0x45414e52ul
#define V9X_RNAE_RUN         1u
#define V9X_RNAE_OP_MAX      48u
#define V9X_RNAE_HEADER      8u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_CEZANNE   0x1638ul

#define V9X_ST_IDENTITY_MATCH 0x00000008ul
#define V9X_ST_OPS_RUN        0x00000020ul

/* Operation kinds, as RNAE.VXD. */
#define V9X_OP_READ     0ul
#define V9X_OP_RMW      1ul
#define V9X_OP_IX_READ  2ul
#define V9X_OP_IX_RMW   3ul

/* Registers (Linux v6.12 dcn_2_1_0_offset.h plus renoir_ip_offset.h
 * DCN_BASE, times four). Encoder registers are encoder 0's; encoder n is
 * n * 400h on. */
#define V9X_DCCG_AUDIO_DTO_SOURCE        0x005acul
#define V9X_DCCG_AUDIO_DTO1_PHASE        0x005b8ul
#define V9X_DCCG_AUDIO_DTO1_MODULE       0x005bcul
#define V9X_AFMT_AUDIO_PACKET_CONTROL2   0x154f0ul
#define V9X_AFMT_60958_0                 0x15580ul
#define V9X_AFMT_AUDIO_PACKET_CONTROL    0x155a8ul
#define V9X_AFMT_INFOFRAME_CONTROL0      0x155b0ul
#define V9X_AFMT_AUDIO_SRC_CONTROL       0x155b4ul
#define V9X_DIG_BE_CNTL                  0x155bcul
#define V9X_DIG_BE_EN_CNTL               0x155c0ul
#define V9X_AFMT_CNTL                    0x15698ul
#define V9X_DP_VID_STREAM_CNTL           0x15730ul
#define V9X_DP_SEC_CNTL                  0x157acul
#define V9X_DP_SEC_AUD_N                 0x157c4ul
#define V9X_DP_SEC_TIMESTAMP             0x157d4ul
#define V9X_ENC_STRIDE                   0x400ul
#define V9X_ENC_COUNT                    5ul
#define V9X_EP_COUNT                     6ul
#define V9X_DP_SEC_FRAMING4              0x157c0ul
#define V9X_IX_PIN_SENSE                 0x23ul
#define V9X_IX_CHANNEL_SPEAKER           0x25ul
#define V9X_IX_MULTICHANNEL              0x36ul
#define V9X_IX_MULTICHANNEL2             0x57ul
#define V9X_IX_MULTICHANNEL_MODE         0x58ul

/* The codec's channel map, as Linux's sound/pci/hda/patch_hdmi.c sets it
 * on a 1002:AA01 codec of revision 3 or later (this one reads 100700h):
 * atihdmi_init writes ATI_VERB_SET_MULTICHANNEL_MODE = single (1), and
 * atihdmi_pin_set_slot_channel maps each slot with (channel << 4) |
 * ATI_OUT_ENABLE, even slots through MULTICHANNEL_01/23/45/67, odd ones
 * through MULTICHANNEL_1/3/5/7. Those verbs land in these endpoint
 * registers (dcn_2_1_0_sh_mask.h: MULTICHANNEL01_ENABLE bit 0,
 * _CHANNEL_ID 7:4, the next slot pair a byte up; ENABLE2 the odd slots).
 * Stereo: slot 0 <- channel 0, slot 1 <- channel 1, the rest off. */
#define V9X_MULTICHANNEL_STEREO          0x00000001ul
#define V9X_MULTICHANNEL2_STEREO         0x00000011ul
#define V9X_MULTICHANNEL_MODE_SINGLE     0x00000001ul
#define V9X_IX_HOT_PLUG                  0x54ul

/* Fields (dcn_2_1_0_sh_mask.h). */
#define V9X_DTO_SEL_MASK                 0x00000030ul
#define V9X_DTO_SEL_DTO1                 0x00000010ul
#define V9X_DTO2_USE_512FBR              0x00100000ul
#define V9X_CHANNEL_ENABLE_MASK          0x0000ff00ul
#define V9X_LAYOUT_OVRD                  0x00000001ul
#define V9X_OSF_OVRD                     0x10000000ul
#define V9X_CS_CLOCK_ACCURACY_MASK       0x30000000ul
#define V9X_AUDIO_SAMPLE_SEND            0x00000001ul
#define V9X_60958_CS_UPDATE              0x04000000ul
#define V9X_AUDIO_INFO_UPDATE            0x00000080ul
#define V9X_DIG_MODE_MASK                0x00070000ul
#define V9X_DIG_ENABLE                   0x00000001ul
#define V9X_AFMT_AUDIO_CLOCK_EN          0x00000001ul
#define V9X_VID_STREAM_ENABLE            0x00000001ul
#define V9X_SEC_STREAM_ENABLE            0x00000001ul
#define V9X_SEC_ASP_ENABLE               0x00000010ul
#define V9X_SEC_ATP_ENABLE               0x00000100ul
#define V9X_SEC_AIP_ENABLE               0x00001000ul
#define V9X_SEC_ACM_ENABLE               0x00010000ul
#define V9X_HOT_PLUG_CG_DISABLE          0x00000001ul
#define V9X_HOT_PLUG_AUDIO_ENABLED       0x80000000ul
#define V9X_SDP_SPLITTING                0x00000001ul

/* CHANNEL_SPEAKER as dce_aud_az_configure leaves it for DP stereo:
 * SPEAKER_ALLOCATION 6:0 = FL/FR (CEA-861 speaker allocation bit 0),
 * LFE_PLAYBACK_LEVEL 25:24, HDMI_CONNECTION 16 and EXTRA_CONNECTION_INFO
 * bit 18 cleared, DP_CONNECTION 17 set. */
#define V9X_SPEAKER_KEEP                 0xfcfcff80ul
#define V9X_SPEAKER_DP_STEREO            0x00020001ul

/* DTO1 for DP (dce_audio.c get_azalia_clock_info_dp): phase 24 MHz and
 * module the DP reference clock, both in 100 Hz units. The module is
 * what Linux wrote on M-VEYK4N (amdgpu_regs dump, GitHub 38,
 * 2026-12-02): 598,874 kHz, the 600 MHz DPREFCLK less its spread
 * (dce_clk_mgr.c dce_adjust_dp_ref_freq_for_ss); the first run used
 * 600,000 kHz. */
#define V9X_DTO1_PHASE                   240000ul
#define V9X_DTO1_MODULE                  5988740ul
#define V9X_DTO1_MODULE_NO_SPREAD        6000000ul

/* DP_SEC_AUD_N default and the auto-calculated timestamp
 * (dcn10_stream_encoder.c DP_SEC_AUD_N__DP_SEC_AUD_N__DEFAULT 0x8000,
 * DP_SEC_TIMESTAMP_MODE__AUTO_CALC 1). */
#define V9X_DP_SEC_AUD_N_DEFAULT         0x8000ul
#define V9X_DP_SEC_TIMESTAMP_AUTO        1ul

/* Channels for stereo: speakers_to_channels sets FL and FR, the
 * channel-enable field's first two bits (assumed; the union's definition
 * was not read). */
#define V9X_CHANNELS_STEREO              0x00000300ul

#define V9X_DEFAULT_ENDPOINT             3ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_rnae_op {
    DWORD kind;
    DWORD offset;
    DWORD index;
    DWORD keep;
    DWORD set;
};

struct v9x_rnae_request {
    DWORD config;
    DWORD count;
    struct v9x_rnae_op ops[V9X_RNAE_OP_MAX];
};

struct v9x_rnae_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar5;
    DWORD run;
    DWORD codec_id;
    DWORD cf8;
    DWORD refused;
    DWORD before[V9X_RNAE_OP_MAX];
    DWORD after[V9X_RNAE_OP_MAX];
};

typedef char v9x_rnae_header_matches[
    offsetof(struct v9x_rnae_result, before) ==
    sizeof(DWORD) * V9X_RNAE_HEADER ? 1 : -1];

static struct v9x_rnae_request v9x_request;
static struct v9x_rnae_result v9x_result;
static const char *v9x_labels[V9X_RNAE_OP_MAX];
static DWORD v9x_batch;

/* "on" switches, to drop one Linux step at a time: nosplit leaves SDP
 * splitting off, nospeaker leaves CHANNEL_SPEAKER at zero. */
static int v9x_split = 1;
static int v9x_speaker = 1;

/* "on" switch dto600: DTO1 module for 600 MHz with no spread, the first
 * run's value. */
static int v9x_dto600 = 0;

/* "on" switch chmap: also write the codec's channel map (see
 * V9X_MULTICHANNEL_STEREO), which WDMHDA does not send. */
static int v9x_chmap = 0;

/* "on" switch eld: write the ELD's sink fields as dce_aud_az_configure
 * does (SINK_INFO0-8), with the values Linux reported for M-VEYK4N's
 * monitor in its ELD (GitHub 38: manufacture_id 0x541C, product_id
 * 0x4800, monitor_name "AORUS FO48U"). AUDIO_DESCRIPTOR0 already holds
 * a stereo LPCM descriptor at reset (07010701h) and is left alone. */
static int v9x_eld = 0;

/* "on" switch mempwr: first write DIO_MEM_PWR_CTRL = 0, as Linux's
 * dcn10_init_hw (DCN 2.1's init_hw) does to "power AFMT HDMI memory".
 * ReBIOS leaves 6DB6D800h (V9XRNAU, boot 56, 2026-12-06); Linux's value
 * was never read. Offset: dcn_2_1_0_offset.h mmDIO_MEM_PWR_CTRL 1EDEh in
 * DCN_BASE segment 2 (34C0h), times four. */
static int v9x_mempwr = 0;
#define V9X_DIO_MEM_PWR_CTRL             0x14e78ul

#define V9X_IX_SINK_INFO0                0x3aul
#define V9X_SINK_COUNT                   9ul
static const DWORD v9x_sink_info[V9X_SINK_COUNT] = {
    0x4800541cul,                  /* SINK_INFO0: product, manufacturer */
    11ul,                          /* SINK_INFO1: description length */
    0ul,                           /* SINK_INFO2: port id 0 */
    0ul,                           /* SINK_INFO3: port id 1 */
    0x55524f41ul,                  /* SINK_INFO4: 'A','O','R','U' */
    0x4f462053ul,                  /* SINK_INFO5: 'S',' ','F','O' */
    0x00553834ul,                  /* SINK_INFO6: '4','8','U',0 */
    0ul,                           /* SINK_INFO7 */
    0ul                            /* SINK_INFO8 */
};
static const char * const v9x_sink_labels[V9X_SINK_COUNT] = {
    "SINK_INFO0 eld", "SINK_INFO1 eld", "SINK_INFO2 eld", "SINK_INFO3 eld",
    "SINK_INFO4 eld", "SINK_INFO5 eld", "SINK_INFO6 eld", "SINK_INFO7 eld",
    "SINK_INFO8 eld"
};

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
    WritePrivateProfileStringA(section, key, value, V9X_RNAE_PATH);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_finish(UINT code)
{
    WritePrivateProfileStringA(0, 0, 0, V9X_RNAE_PATH);
    ExitProcess(code);
}

static void v9x_begin(void)
{
    v9x_request.count = 0ul;
}

static void v9x_op(DWORD kind, DWORD offset, DWORD index, DWORD keep,
                   DWORD set, const char *label)
{
    struct v9x_rnae_op *op;

    op = &v9x_request.ops[v9x_request.count];
    op->kind = kind;
    op->offset = offset;
    op->index = index;
    op->keep = keep;
    op->set = set;
    v9x_labels[v9x_request.count] = label;
    ++v9x_request.count;
}

static void v9x_read(DWORD offset, const char *label)
{
    v9x_op(V9X_OP_READ, offset, 0ul, 0xfffffffful, 0ul, label);
}

static void v9x_rmw(DWORD offset, DWORD keep, DWORD set, const char *label)
{
    v9x_op(V9X_OP_RMW, offset, 0ul, keep, set, label);
}

/* Runs the batch and writes it to [Batch<n>]: Op<i>=label, Before<i>,
 * After<i>. Returns nonzero if every operation ran. */
static int v9x_run(const char *name)
{
    HANDLE device;
    DWORD returned;
    DWORD index;
    BOOL ok;
    char section[16];
    char key[16];

    lstrcpyA(section, "Batch");
    v9x_decimal(section + 5, v9x_batch++);
    v9x_text(section, "Name", name);

    device = CreateFileA(V9X_RNAE_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text(section, "Result", "VXD-LOAD-FAILED");
        v9x_key(section, "LoadError", GetLastError());
        return 0;
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_RNAE_RUN, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_RNAE_MAGIC) {
        v9x_text(section, "Result", "DIOC-FAILED");
        v9x_key(section, "Returned", returned);
        return 0;
    }
    v9x_key(section, "Status", v9x_result.status);
    v9x_key(section, "CodecId", v9x_result.codec_id);
    v9x_key(section, "Refused", v9x_result.refused);
    for (index = 0ul; index < v9x_result.run; ++index) {
        lstrcpyA(key, "Op");
        v9x_decimal(key + 2, index);
        v9x_text(section, key, v9x_labels[index]);
        lstrcpyA(key, "Before");
        v9x_decimal(key + 6, index);
        v9x_key(section, key, v9x_result.before[index]);
        lstrcpyA(key, "After");
        v9x_decimal(key + 5, index);
        v9x_key(section, key, v9x_result.after[index]);
    }
    if ((v9x_result.status & V9X_ST_OPS_RUN) == 0ul ||
        v9x_result.run != v9x_request.count) {
        v9x_text(section, "Result", "NOT-RUN");
        return 0;
    }
    v9x_text(section, "Result", "RUN");
    return 1;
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

/* Reads every encoder's back end and video stream and the endpoints'
 * hot-plug and pin-sense registers. Returns the one encoder that is
 * enabled, in DP mode (DIG_MODE 0) and streaming video, or V9X_ENC_COUNT
 * if not exactly one is. */
static DWORD v9x_find_encoder(void)
{
    static const char * const be_cntl[V9X_ENC_COUNT] = {
        "DIG0_DIG_BE_CNTL", "DIG1_DIG_BE_CNTL", "DIG2_DIG_BE_CNTL",
        "DIG3_DIG_BE_CNTL", "DIG4_DIG_BE_CNTL"
    };
    static const char * const be_en[V9X_ENC_COUNT] = {
        "DIG0_DIG_BE_EN_CNTL", "DIG1_DIG_BE_EN_CNTL", "DIG2_DIG_BE_EN_CNTL",
        "DIG3_DIG_BE_EN_CNTL", "DIG4_DIG_BE_EN_CNTL"
    };
    static const char * const vid[V9X_ENC_COUNT] = {
        "DP0_DP_VID_STREAM_CNTL", "DP1_DP_VID_STREAM_CNTL",
        "DP2_DP_VID_STREAM_CNTL", "DP3_DP_VID_STREAM_CNTL",
        "DP4_DP_VID_STREAM_CNTL"
    };
    static const char * const sec[V9X_ENC_COUNT] = {
        "DP0_DP_SEC_CNTL", "DP1_DP_SEC_CNTL", "DP2_DP_SEC_CNTL",
        "DP3_DP_SEC_CNTL", "DP4_DP_SEC_CNTL"
    };
    static const char * const hot_plug[V9X_EP_COUNT] = {
        "EP0_HOT_PLUG_CONTROL", "EP1_HOT_PLUG_CONTROL", "EP2_HOT_PLUG_CONTROL",
        "EP3_HOT_PLUG_CONTROL", "EP4_HOT_PLUG_CONTROL", "EP5_HOT_PLUG_CONTROL"
    };
    DWORD encoder;
    DWORD endpoint;
    DWORD found;
    DWORD matches;
    DWORD base;
    DWORD at;

    v9x_begin();
    for (encoder = 0ul; encoder < V9X_ENC_COUNT; ++encoder) {
        base = encoder * V9X_ENC_STRIDE;
        v9x_read(V9X_DIG_BE_CNTL + base, be_cntl[encoder]);
        v9x_read(V9X_DIG_BE_EN_CNTL + base, be_en[encoder]);
        v9x_read(V9X_DP_VID_STREAM_CNTL + base, vid[encoder]);
        v9x_read(V9X_DP_SEC_CNTL + base, sec[encoder]);
    }
    for (endpoint = 0ul; endpoint < V9X_EP_COUNT; ++endpoint) {
        v9x_op(V9X_OP_IX_READ, endpoint, V9X_IX_HOT_PLUG, 0xfffffffful, 0ul,
               hot_plug[endpoint]);
    }
    v9x_read(V9X_DCCG_AUDIO_DTO_SOURCE, "DCCG_AUDIO_DTO_SOURCE");
    v9x_read(V9X_DCCG_AUDIO_DTO1_PHASE, "DCCG_AUDIO_DTO1_PHASE");
    v9x_read(V9X_DCCG_AUDIO_DTO1_MODULE, "DCCG_AUDIO_DTO1_MODULE");
    if (!v9x_run("state")) {
        return V9X_ENC_COUNT;
    }

    found = V9X_ENC_COUNT;
    matches = 0ul;
    for (encoder = 0ul; encoder < V9X_ENC_COUNT; ++encoder) {
        at = encoder * 4ul;
        if ((v9x_result.after[at + 1ul] & V9X_DIG_ENABLE) != 0ul &&
            (v9x_result.after[at] & V9X_DIG_MODE_MASK) == 0ul &&
            (v9x_result.after[at + 2ul] & V9X_VID_STREAM_ENABLE) != 0ul) {
            found = encoder;
            ++matches;
        }
    }
    if (matches != 1ul) {
        return V9X_ENC_COUNT;
    }
    return found;
}

/* Linux's DP audio enable for one stream: dce110_hwseq.c builds it as
 * wall_dto_setup (DTO1 for DP), dp_audio_setup (enc1_se_audio_setup: the
 * AFMT source and channels), az_enable, then enable_dio_audio_packet:
 * enc1_se_dp_audio_enable (AFMT clock, enc1_se_setup_dp_audio,
 * enc1_se_enable_dp_audio) and audio_mute_control(false). */
static void v9x_build_on(DWORD encoder, DWORD endpoint)
{
    DWORD base;

    base = encoder * V9X_ENC_STRIDE;
    v9x_begin();

    if (v9x_mempwr) {
        v9x_rmw(V9X_DIO_MEM_PWR_CTRL, 0ul, 0ul, "DIO_MEM_PWR_CTRL=0 (mempwr)");
    }

    /* dce_aud_wall_dto_setup, DP: select DTO1 first, then module and
     * phase, then 512 Fs. */
    v9x_rmw(V9X_DCCG_AUDIO_DTO_SOURCE, ~V9X_DTO_SEL_MASK, V9X_DTO_SEL_DTO1,
            "DTO_SOURCE DTO_SEL=1");
    v9x_rmw(V9X_DCCG_AUDIO_DTO1_MODULE, 0ul,
            v9x_dto600 ? V9X_DTO1_MODULE_NO_SPREAD : V9X_DTO1_MODULE,
            v9x_dto600 ? "DTO1_MODULE=6000000 (dto600)" : "DTO1_MODULE=5988740");
    v9x_rmw(V9X_DCCG_AUDIO_DTO1_PHASE, 0ul, V9X_DTO1_PHASE,
            "DTO1_PHASE=240000");
    v9x_rmw(V9X_DCCG_AUDIO_DTO_SOURCE, 0xfffffffful, V9X_DTO2_USE_512FBR,
            "DTO_SOURCE USE_512FBR=1");

    /* enc1_se_audio_setup: the endpoint feeding this encoder, and the
     * channels. */
    v9x_rmw(V9X_AFMT_AUDIO_SRC_CONTROL + base, 0ul, endpoint,
            "AFMT_AUDIO_SRC_SELECT=endpoint");
    v9x_rmw(V9X_AFMT_AUDIO_PACKET_CONTROL2 + base, ~V9X_CHANNEL_ENABLE_MASK,
            V9X_CHANNELS_STEREO, "AFMT_AUDIO_CHANNEL_ENABLE=FL|FR");

    /* dce_aud_az_configure: the speaker allocation and the connection
     * type, which tells the endpoint the sink is DP. The ELD and audio
     * descriptors it also writes are left out (WDMHDA reads neither). */
    if (v9x_speaker) {
        v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_CHANNEL_SPEAKER,
               V9X_SPEAKER_KEEP, V9X_SPEAKER_DP_STEREO,
               "CHANNEL_SPEAKER FL|FR DP_CONNECTION=1");
    } else {
        v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_CHANNEL_SPEAKER,
               V9X_SPEAKER_KEEP, 0ul, "CHANNEL_SPEAKER cleared (nospeaker)");
    }

    if (v9x_eld) {
        DWORD sink;

        for (sink = 0ul; sink < V9X_SINK_COUNT; ++sink) {
            v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_SINK_INFO0 + sink, 0ul,
                   v9x_sink_info[sink], v9x_sink_labels[sink]);
        }
    }

    if (v9x_chmap) {
        v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_MULTICHANNEL_MODE, 0ul,
               V9X_MULTICHANNEL_MODE_SINGLE, "MULTICHANNEL_MODE=single");
        v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_MULTICHANNEL, 0ul,
               V9X_MULTICHANNEL_STEREO, "MULTICHANNEL slot0<-ch0 enabled");
        v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_MULTICHANNEL2, 0ul,
               V9X_MULTICHANNEL2_STEREO, "MULTICHANNEL2 slot1<-ch1 enabled");
    }

    /* dcn20_stream_encoder.c enc2_stream_encoder_dp_set_stream_attribute:
     * SDP splitting, which Linux turns on for this monitor (the sink
     * reports it can take split SDPs). */
    v9x_rmw(V9X_DP_SEC_FRAMING4 + base, ~V9X_SDP_SPLITTING,
            v9x_split ? V9X_SDP_SPLITTING : 0ul,
            v9x_split ? "DP_SST_SDP_SPLITTING=1" :
                        "DP_SST_SDP_SPLITTING=0 (nosplit)");

    /* dce_aud_az_enable: AUDIO_ENABLED with clock gating held off, then
     * clock gating allowed again. */
    v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_HOT_PLUG,
           ~(V9X_HOT_PLUG_CG_DISABLE | V9X_HOT_PLUG_AUDIO_ENABLED),
           V9X_HOT_PLUG_CG_DISABLE | V9X_HOT_PLUG_AUDIO_ENABLED,
           "HOT_PLUG AUDIO_ENABLED=1 CG_DISABLE=1");
    v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_HOT_PLUG,
           ~V9X_HOT_PLUG_CG_DISABLE, 0ul, "HOT_PLUG CG_DISABLE=0");

    /* enc1_se_enable_audio_clock(true). */
    v9x_rmw(V9X_AFMT_CNTL + base, ~V9X_AFMT_AUDIO_CLOCK_EN,
            V9X_AFMT_AUDIO_CLOCK_EN, "AFMT_AUDIO_CLOCK_EN=1");

    /* enc1_se_setup_dp_audio. */
    v9x_rmw(V9X_DP_SEC_AUD_N + base, 0ul, V9X_DP_SEC_AUD_N_DEFAULT,
            "DP_SEC_AUD_N=8000");
    v9x_rmw(V9X_DP_SEC_TIMESTAMP + base, 0ul, V9X_DP_SEC_TIMESTAMP_AUTO,
            "DP_SEC_TIMESTAMP_MODE=auto");
    v9x_rmw(V9X_AFMT_AUDIO_PACKET_CONTROL + base, ~V9X_60958_CS_UPDATE,
            V9X_60958_CS_UPDATE, "AFMT_60958_CS_UPDATE=1");
    v9x_rmw(V9X_AFMT_AUDIO_PACKET_CONTROL2 + base,
            ~(V9X_LAYOUT_OVRD | V9X_OSF_OVRD), 0ul,
            "AFMT_AUDIO_LAYOUT_OVRD=0 OSF_OVRD=0");
    v9x_rmw(V9X_AFMT_INFOFRAME_CONTROL0 + base, ~V9X_AUDIO_INFO_UPDATE,
            V9X_AUDIO_INFO_UPDATE, "AFMT_AUDIO_INFO_UPDATE=1");
    v9x_rmw(V9X_AFMT_60958_0 + base, ~V9X_CS_CLOCK_ACCURACY_MASK, 0ul,
            "AFMT_60958_CS_CLOCK_ACCURACY=0");

    /* enc1_se_enable_dp_audio: ASP, then ATP and AIP, then the stream
     * enable last. */
    v9x_rmw(V9X_DP_SEC_CNTL + base, 0xfffffffful, V9X_SEC_ASP_ENABLE,
            "DP_SEC_ASP_ENABLE=1");
    v9x_rmw(V9X_DP_SEC_CNTL + base, 0xfffffffful,
            V9X_SEC_ATP_ENABLE | V9X_SEC_AIP_ENABLE,
            "DP_SEC_ATP_ENABLE=1 AIP_ENABLE=1");
    v9x_rmw(V9X_DP_SEC_CNTL + base, 0xfffffffful, V9X_SEC_STREAM_ENABLE,
            "DP_SEC_STREAM_ENABLE=1");

    /* enc1_se_audio_mute_control(false). */
    v9x_rmw(V9X_AFMT_AUDIO_PACKET_CONTROL + base, ~V9X_AUDIO_SAMPLE_SEND,
            V9X_AUDIO_SAMPLE_SEND, "AFMT_AUDIO_SAMPLE_SEND=1");

    v9x_op(V9X_OP_IX_READ, endpoint, V9X_IX_PIN_SENSE, 0xfffffffful, 0ul,
           "PIN_SENSE");
}

/* The reverse: audio_mute_control(true), enc1_se_disable_dp_audio (the
 * stream enable kept only if another packet type is still on: none was
 * before), enc1_se_enable_audio_clock(false), dce_aud_az_disable. The DTO
 * is left as set. */
static void v9x_build_off(DWORD encoder, DWORD endpoint)
{
    DWORD base;

    base = encoder * V9X_ENC_STRIDE;
    v9x_begin();
    v9x_rmw(V9X_AFMT_AUDIO_PACKET_CONTROL + base, ~V9X_AUDIO_SAMPLE_SEND,
            0ul, "AFMT_AUDIO_SAMPLE_SEND=0");
    v9x_rmw(V9X_DP_SEC_CNTL + base,
            ~(V9X_SEC_ASP_ENABLE | V9X_SEC_ATP_ENABLE | V9X_SEC_AIP_ENABLE |
              V9X_SEC_ACM_ENABLE | V9X_SEC_STREAM_ENABLE), 0ul,
            "DP_SEC_CNTL audio and stream off");
    v9x_rmw(V9X_AFMT_CNTL + base, ~V9X_AFMT_AUDIO_CLOCK_EN, 0ul,
            "AFMT_AUDIO_CLOCK_EN=0");
    v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_HOT_PLUG, 0xfffffffful,
           V9X_HOT_PLUG_CG_DISABLE, "HOT_PLUG CG_DISABLE=1");
    v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_HOT_PLUG,
           ~V9X_HOT_PLUG_AUDIO_ENABLED, 0ul, "HOT_PLUG AUDIO_ENABLED=0");
    v9x_op(V9X_OP_IX_RMW, endpoint, V9X_IX_HOT_PLUG,
           ~V9X_HOT_PLUG_CG_DISABLE, 0ul, "HOT_PLUG CG_DISABLE=0");
}

/* Skips the program name and returns the first argument; the second, if
 * any, through *rest. */
static const char *v9x_args(const char **rest)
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
    *rest = at;
    while (**rest != '\0' && **rest != ' ' && **rest != '\t') {
        ++*rest;
    }
    while (**rest == ' ' || **rest == '\t') {
        ++*rest;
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

/* Nonzero if a space-separated word in text equals word (lower case). */
static int v9x_has_word(const char *text, const char *word)
{
    while (*text != '\0') {
        while (*text == ' ' || *text == '\t') {
            ++text;
        }
        if (v9x_word_is(text, word)) {
            return 1;
        }
        while (*text != '\0' && *text != ' ' && *text != '\t') {
            ++text;
        }
    }
    return 0;
}

/*
 * ucode: does SDMA0's microcode address port take a write, or has the PSP
 * blocked direct loading (docs\decisions\2026-12-06-cezanne-register-
 * probe.md: every UCODE_ADDR reads FFFFFFFFh)? Read it, write 0, 10h,
 * then 0 again, each read back. SDMA0 is halted; nothing goes through the
 * DATA port, so no microcode is touched. Does not return.
 */
#define V9X_SDMA0_UCODE_ADDR             0x04980ul
#define V9X_UCODE_TEST_VALUE             0x00000010ul

static void v9x_run_ucode_test(void)
{
    DWORD config;
    int ok;

    v9x_text("Report", "Mode", "ucode");
    config = v9x_find_cezanne();
    if (config == 0ul) {
        v9x_text("Report", "Result", "NO-CEZANNE");
        v9x_finish(1u);
    }
    v9x_key("Report", "Config", config);
    v9x_request.config = config;

    v9x_begin();
    v9x_read(V9X_SDMA0_UCODE_ADDR, "SDMA0_UCODE_ADDR");
    v9x_rmw(V9X_SDMA0_UCODE_ADDR, 0ul, 0ul, "SDMA0_UCODE_ADDR=0");
    v9x_rmw(V9X_SDMA0_UCODE_ADDR, 0ul, V9X_UCODE_TEST_VALUE,
            "SDMA0_UCODE_ADDR=10h");
    v9x_rmw(V9X_SDMA0_UCODE_ADDR, 0ul, 0ul, "SDMA0_UCODE_ADDR=0 again");
    ok = v9x_run("ucode");
    v9x_text("Report", "Result", ok ? "COMPLETE" : "WRITE-BATCH-FAILED");
    v9x_finish(ok ? 0u : 4u);
}

void __stdcall V9xRenoirAudioEnableEntry(void)
{
    const char *mode;
    const char *rest;
    DWORD config;
    DWORD encoder;
    DWORD endpoint;
    int on;
    int off;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_RNAE_PATH);
    v9x_text("Report", "Tool", "V9XRNAE");
    v9x_text("Report", "Build", V9X_BUILD_ID);

    mode = v9x_args(&rest);
    on = v9x_word_is(mode, "on");
    off = v9x_word_is(mode, "off");
    if (v9x_word_is(mode, "ucode")) {
        v9x_run_ucode_test();
    }
    if (!on && !off && !v9x_word_is(mode, "state")) {
        v9x_text("Report", "Result",
                 "USAGE: V9XRNAE state | on [0-5] [nosplit] [nospeaker] [dto600] [chmap] [eld] [mempwr] | off [0-5] | ucode");
        v9x_finish(3u);
    }
    v9x_text("Report", "Mode", on ? "on" : (off ? "off" : "state"));
    endpoint = V9X_DEFAULT_ENDPOINT;
    if (*rest >= '0' && *rest <= '5') {
        endpoint = (DWORD)(*rest - '0');
    }
    v9x_key("Report", "Endpoint", endpoint);
    v9x_split = !v9x_has_word(rest, "nosplit");
    v9x_speaker = !v9x_has_word(rest, "nospeaker");
    v9x_dto600 = v9x_has_word(rest, "dto600");
    v9x_chmap = v9x_has_word(rest, "chmap");
    v9x_eld = v9x_has_word(rest, "eld");
    v9x_mempwr = v9x_has_word(rest, "mempwr");
    v9x_text("Report", "MemPwr", v9x_mempwr ? "written" : "untouched");
    v9x_text("Report", "Eld", v9x_eld ? "written" : "untouched");
    v9x_text("Report", "ChannelMap", v9x_chmap ? "written" : "untouched");
    v9x_text("Report", "Dto1Module", v9x_dto600 ? "6000000" : "5988740");
    v9x_text("Report", "SdpSplitting", v9x_split ? "on" : "off");
    v9x_text("Report", "ChannelSpeaker", v9x_speaker ? "set" : "cleared");

    config = v9x_find_cezanne();
    if (config == 0ul) {
        v9x_text("Report", "Result", "NO-CEZANNE");
        v9x_finish(1u);
    }
    v9x_key("Report", "Config", config);
    v9x_request.config = config;

    encoder = v9x_find_encoder();
    if (encoder == V9X_ENC_COUNT) {
        v9x_text("Report", "Result", "NO-SINGLE-DP-ENCODER");
        v9x_finish(2u);
    }
    v9x_key("Report", "Encoder", encoder);
    if (!on && !off) {
        v9x_text("Report", "Result", "COMPLETE");
        v9x_finish(0u);
    }

    if (on) {
        v9x_build_on(encoder, endpoint);
    } else {
        v9x_build_off(encoder, endpoint);
    }
    if (!v9x_run(on ? "on" : "off")) {
        v9x_text("Report", "Result", "WRITE-BATCH-FAILED");
        v9x_finish(4u);
    }
    (void)v9x_find_encoder();
    v9x_text("Report", "Result", "COMPLETE");
    v9x_finish(0u);
}
