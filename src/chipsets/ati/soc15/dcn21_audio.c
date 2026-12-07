/*
 * DisplayPort audio on DCN 2.1: the register list (dcn21_audio.h).
 *
 * Pure: no register access. The list is V9XRNAE's `on 3 mempwr`
 * (tools\diag\renoir_audio_enable_win32.c), which played clean sound on
 * M-VEYK4N (docs\decisions\2026-12-06-cezanne-dp-audio-afmt-memory-
 * power.md); tests\host\test_dcn21_audio.c holds it to the values that
 * run read back.
 */
#include "velocity9x/dcn21_audio.h"

/* Registers, encoder 0's where per encoder. */
#define V9X_DIO_MEM_PWR_CTRL             0x14e78ul
#define V9X_DCCG_AUDIO_DTO_SOURCE        0x005acul
#define V9X_DCCG_AUDIO_DTO1_PHASE        0x005b8ul
#define V9X_DCCG_AUDIO_DTO1_MODULE       0x005bcul
#define V9X_AFMT_AUDIO_PACKET_CONTROL2   0x154f0ul
#define V9X_AFMT_60958_0                 0x15580ul
#define V9X_AFMT_AUDIO_PACKET_CONTROL    0x155a8ul
#define V9X_AFMT_INFOFRAME_CONTROL0      0x155b0ul
#define V9X_AFMT_AUDIO_SRC_CONTROL       0x155b4ul
#define V9X_AFMT_CNTL                    0x15698ul
#define V9X_DP_SEC_CNTL                  0x157acul
#define V9X_DP_SEC_FRAMING4              0x157c0ul
#define V9X_DP_SEC_AUD_N                 0x157c4ul
#define V9X_DP_SEC_TIMESTAMP             0x157d4ul

/* Endpoint indexed registers. */
#define V9X_IX_CHANNEL_SPEAKER           0x25ul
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
#define V9X_AFMT_AUDIO_CLOCK_EN          0x00000001ul
#define V9X_SEC_STREAM_ENABLE            0x00000001ul
#define V9X_SEC_ASP_ENABLE               0x00000010ul
#define V9X_SEC_ATP_ENABLE               0x00000100ul
#define V9X_SEC_AIP_ENABLE               0x00001000ul
#define V9X_HOT_PLUG_CG_DISABLE          0x00000001ul
#define V9X_HOT_PLUG_AUDIO_ENABLED       0x80000000ul
#define V9X_SDP_SPLITTING                0x00000001ul

/* CHANNEL_SPEAKER for DP stereo as dce_aud_az_configure leaves it:
 * SPEAKER_ALLOCATION 6:0 = FL/FR, DP_CONNECTION bit 17 set; the HDMI
 * connection bit, the extra connection info and the LFE level cleared. */
#define V9X_SPEAKER_KEEP                 0xfcfcff80ul
#define V9X_SPEAKER_DP_STEREO            0x00020001ul

/* DTO1 for DP (dce_audio.c get_azalia_clock_info_dp), in 100 Hz units:
 * phase 24 MHz, module the DP reference clock less its spread as Linux
 * wrote it on M-VEYK4N (598,874 kHz). */
#define V9X_DTO1_PHASE                   240000ul
#define V9X_DTO1_MODULE                  5988740ul

/* DP_SEC_AUD_N's default and the auto-calculated timestamp
 * (dcn10_stream_encoder.c). */
#define V9X_DP_SEC_AUD_N_DEFAULT         0x8000ul
#define V9X_DP_SEC_TIMESTAMP_AUTO        1ul

/* FL and FR in AFMT_AUDIO_CHANNEL_ENABLE, as Linux's dump on M-VEYK4N
 * read (0300h). */
#define V9X_CHANNELS_STEREO              0x00000300ul

#define V9X_KEEP_ALL                     0xfffffffful

v9x_u16 V9X_LEAF_FAR v9x_dcn21_audio_pick_encoder(const v9x_u32 *be_cntl,
                                                  const v9x_u32 *be_en_cntl,
                                                  const v9x_u32 *vid_stream)
{
    v9x_u16 encoder;
    v9x_u16 found;
    v9x_u16 matches;

    found = V9X_DCN21_NO_ENCODER;
    matches = 0u;
    for (encoder = 0u; encoder < V9X_DCN21_ENCODER_COUNT; ++encoder) {
        if ((be_en_cntl[encoder] & V9X_DCN21_DIG_ENABLE) != 0ul &&
            (be_cntl[encoder] & V9X_DCN21_DIG_MODE_MASK) == 0ul &&
            (vid_stream[encoder] & V9X_DCN21_VID_STREAM_ENABLE) != 0ul) {
            found = encoder;
            ++matches;
        }
    }
    if (matches != 1u) {
        return V9X_DCN21_NO_ENCODER;
    }
    return found;
}

static v9x_u16 v9x_dcn21_put(struct v9x_dcn21_audio_op *ops, v9x_u16 at,
                             v9x_u32 offset, v9x_u32 index, v9x_u32 keep,
                             v9x_u32 set)
{
    ops[at].offset = offset;
    ops[at].index = index;
    ops[at].keep = keep;
    ops[at].set = set;
    return (v9x_u16)(at + 1u);
}

v9x_u16 V9X_LEAF_FAR v9x_dcn21_audio_build(v9x_u16 encoder,
                                           struct v9x_dcn21_audio_op *ops)
{
    v9x_u32 base;
    v9x_u32 endpoint;
    v9x_u16 at;

    if (encoder >= V9X_DCN21_ENDPOINT_COUNT) {
        return 0u;
    }
    /* Shifts, not multiplies (dcn21_audio.h says why): 400h per encoder,
     * 18h per endpoint. */
    base = (v9x_u32)encoder << V9X_DCN21_ENCODER_SHIFT;
    endpoint = V9X_DCN21_ENDPOINT_INDEX0 + ((v9x_u32)encoder << 4) +
               ((v9x_u32)encoder << 3);
    at = 0u;

    /* dcn10_init_hw: "power AFMT HDMI memory". ReBIOS leaves the AFMT
     * memories forced off (6DB6D800h on M-VEYK4N), and without this the
     * sink hums whatever is played. */
    at = v9x_dcn21_put(ops, at, V9X_DIO_MEM_PWR_CTRL, V9X_DCN21_DIRECT,
                       0ul, 0ul);

    /* dce_aud_wall_dto_setup, DP: DTO1 selected first, then its module
     * and phase, then 512 Fs. */
    at = v9x_dcn21_put(ops, at, V9X_DCCG_AUDIO_DTO_SOURCE, V9X_DCN21_DIRECT,
                       ~V9X_DTO_SEL_MASK, V9X_DTO_SEL_DTO1);
    at = v9x_dcn21_put(ops, at, V9X_DCCG_AUDIO_DTO1_MODULE, V9X_DCN21_DIRECT,
                       0ul, V9X_DTO1_MODULE);
    at = v9x_dcn21_put(ops, at, V9X_DCCG_AUDIO_DTO1_PHASE, V9X_DCN21_DIRECT,
                       0ul, V9X_DTO1_PHASE);
    at = v9x_dcn21_put(ops, at, V9X_DCCG_AUDIO_DTO_SOURCE, V9X_DCN21_DIRECT,
                       V9X_KEEP_ALL, V9X_DTO2_USE_512FBR);

    /* enc1_se_audio_setup: the endpoint feeding this encoder, and the
     * channels. */
    at = v9x_dcn21_put(ops, at, V9X_AFMT_AUDIO_SRC_CONTROL + base,
                       V9X_DCN21_DIRECT, 0ul, (v9x_u32)encoder);
    at = v9x_dcn21_put(ops, at, V9X_AFMT_AUDIO_PACKET_CONTROL2 + base,
                       V9X_DCN21_DIRECT, ~V9X_CHANNEL_ENABLE_MASK,
                       V9X_CHANNELS_STEREO);

    /* dce_aud_az_configure's speaker word: stereo, a DP sink. */
    at = v9x_dcn21_put(ops, at, endpoint, V9X_IX_CHANNEL_SPEAKER,
                       V9X_SPEAKER_KEEP, V9X_SPEAKER_DP_STEREO);

    /* Linux splits secondary data packets for a sink that takes them;
     * the FO48U does, and the measured run had it on. */
    at = v9x_dcn21_put(ops, at, V9X_DP_SEC_FRAMING4 + base, V9X_DCN21_DIRECT,
                       ~V9X_SDP_SPLITTING, V9X_SDP_SPLITTING);

    /* dce_aud_az_enable: AUDIO_ENABLED with clock gating held off, then
     * clock gating allowed again. */
    at = v9x_dcn21_put(ops, at, endpoint, V9X_IX_HOT_PLUG,
                       ~(V9X_HOT_PLUG_CG_DISABLE | V9X_HOT_PLUG_AUDIO_ENABLED),
                       V9X_HOT_PLUG_CG_DISABLE | V9X_HOT_PLUG_AUDIO_ENABLED);
    at = v9x_dcn21_put(ops, at, endpoint, V9X_IX_HOT_PLUG,
                       ~V9X_HOT_PLUG_CG_DISABLE, 0ul);

    /* enc1_se_enable_audio_clock(true), then enc1_se_setup_dp_audio. */
    at = v9x_dcn21_put(ops, at, V9X_AFMT_CNTL + base, V9X_DCN21_DIRECT,
                       ~V9X_AFMT_AUDIO_CLOCK_EN, V9X_AFMT_AUDIO_CLOCK_EN);
    at = v9x_dcn21_put(ops, at, V9X_DP_SEC_AUD_N + base, V9X_DCN21_DIRECT,
                       0ul, V9X_DP_SEC_AUD_N_DEFAULT);
    at = v9x_dcn21_put(ops, at, V9X_DP_SEC_TIMESTAMP + base, V9X_DCN21_DIRECT,
                       0ul, V9X_DP_SEC_TIMESTAMP_AUTO);
    at = v9x_dcn21_put(ops, at, V9X_AFMT_AUDIO_PACKET_CONTROL + base,
                       V9X_DCN21_DIRECT, ~V9X_60958_CS_UPDATE,
                       V9X_60958_CS_UPDATE);
    at = v9x_dcn21_put(ops, at, V9X_AFMT_AUDIO_PACKET_CONTROL2 + base,
                       V9X_DCN21_DIRECT, ~(V9X_LAYOUT_OVRD | V9X_OSF_OVRD),
                       0ul);
    at = v9x_dcn21_put(ops, at, V9X_AFMT_INFOFRAME_CONTROL0 + base,
                       V9X_DCN21_DIRECT, ~V9X_AUDIO_INFO_UPDATE,
                       V9X_AUDIO_INFO_UPDATE);
    at = v9x_dcn21_put(ops, at, V9X_AFMT_60958_0 + base, V9X_DCN21_DIRECT,
                       ~V9X_CS_CLOCK_ACCURACY_MASK, 0ul);

    /* enc1_se_enable_dp_audio: ASP, then ATP and AIP, then the stream
     * enable last. */
    at = v9x_dcn21_put(ops, at, V9X_DP_SEC_CNTL + base, V9X_DCN21_DIRECT,
                       V9X_KEEP_ALL, V9X_SEC_ASP_ENABLE);
    at = v9x_dcn21_put(ops, at, V9X_DP_SEC_CNTL + base, V9X_DCN21_DIRECT,
                       V9X_KEEP_ALL, V9X_SEC_ATP_ENABLE | V9X_SEC_AIP_ENABLE);
    at = v9x_dcn21_put(ops, at, V9X_DP_SEC_CNTL + base, V9X_DCN21_DIRECT,
                       V9X_KEEP_ALL, V9X_SEC_STREAM_ENABLE);

    /* enc1_se_audio_mute_control(false). */
    at = v9x_dcn21_put(ops, at, V9X_AFMT_AUDIO_PACKET_CONTROL + base,
                       V9X_DCN21_DIRECT, ~V9X_AUDIO_SAMPLE_SEND,
                       V9X_AUDIO_SAMPLE_SEND);
    return at;
}
